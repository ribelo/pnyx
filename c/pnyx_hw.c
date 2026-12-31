#define _GNU_SOURCE
#include "pnyx_hw_abi.h"
#include <errno.h>
#include <dirent.h>
#include <poll.h>
#include <signal.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>
#include <libinput.h>
#include <libseat.h>
#include <libudev.h>
#include <xkbcommon/xkbcommon.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
#include <gbm.h>

// Only the main loop controls the watchdog. Its borrowed fd must be cleared
// before closing a card (the fd number may immediately be recycled).
void pnyx_hw_kms_log(const uint8_t *message, size_t len) {
    fprintf(stderr, "pnyx KMS: %.*s\n", (int)(len > INT_MAX ? INT_MAX : len), (const char *)message);
}

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static pthread_t guard;
static uint32_t timeout;
static int master = -1;
static struct timespec deadline;
static void renew(void) {
    clock_gettime(CLOCK_MONOTONIC, &deadline);
    deadline.tv_nsec += (timeout % 1000) * 1000000L;
    deadline.tv_sec += timeout / 1000 + deadline.tv_nsec / 1000000000L;
    deadline.tv_nsec %= 1000000000L;
}
static void *watch(void *unused) {
    (void)unused;
    pthread_mutex_lock(&lock);
    while (timeout) {
        struct timespec until = deadline;
        int rc = pthread_cond_clockwait(&wake, &lock, CLOCK_MONOTONIC, &until);
        if (rc == ETIMEDOUT && timeout && deadline.tv_sec == until.tv_sec &&
            deadline.tv_nsec == until.tv_nsec) {
            if (master >= 0)
                drmDropMaster(master);
            _exit(124);
        }
    }
    pthread_mutex_unlock(&lock);
    return NULL;
}
int pnyx_hw_watchdog_start(uint32_t ms, int fd) {
    if (!ms)
        return -EINVAL;
    if (timeout)
        return -EBUSY;
    timeout = ms;
    master = fd;
    renew();
    int rc = pthread_create(&guard, NULL, watch, NULL);
    if (rc)
        timeout = 0;
    return -rc;
}
void pnyx_hw_watchdog_set_drm_fd(int fd) {
    pthread_mutex_lock(&lock);
    master = fd;
    pthread_mutex_unlock(&lock);
}
void pnyx_hw_watchdog_kick(void) {
    pthread_mutex_lock(&lock);
    renew();
    pthread_mutex_unlock(&lock);
}
void pnyx_hw_watchdog_stop(void) {
    if (!timeout)
        return;
    pthread_mutex_lock(&lock);
    timeout = 0;
    master = -1;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    pthread_join(guard, NULL);
}
// Exercise the fatal path without forking into the Blood runtime.
int pnyx_hw_watchdog_child(bool heartbeat) {
    if (timeout)
        return -EBUSY;
    pid_t pid = fork();
    if (pid < 0)
        return -errno;
    if (!pid) {
        // The healthy poll loop must survive beyond the initial deadline.
        alarm(3);
        if (pnyx_hw_watchdog_start(heartbeat ? 300 : 100, -1))
            _exit(125);
        if (!heartbeat) {
            for (;;)
                pause();
        }
        int fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC);
        struct itimerspec pulse = {.it_interval.tv_nsec = 50000000, .it_value.tv_nsec = 50000000};
        if (fd < 0 || timerfd_settime(fd, 0, &pulse, NULL))
            _exit(126);
        for (int i = 0; i < 8; i++) {
            uint64_t ticks;
            if (read(fd, &ticks, sizeof ticks) != sizeof ticks)
                _exit(127);
            pnyx_hw_watchdog_kick();
        }
        pnyx_hw_watchdog_stop();
        _exit(0);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR)
            return -errno;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -EINTR;
}
static rlim_t saved;
static bool raised;
int pnyx_hw_raise_nofile(void) {
    struct rlimit lim;
    if (getrlimit(RLIMIT_NOFILE, &lim))
        return -errno;
    rlim_t orig = lim.rlim_cur;
    if (lim.rlim_max == RLIM_INFINITY) {
        FILE *f = fopen("/proc/sys/fs/nr_open", "re");
        if (!f)
            return -errno;
        unsigned long n;
        int ok = fscanf(f, "%lu", &n);
        fclose(f);
        if (ok != 1)
            return -EINVAL;
        if (n > orig)
            lim.rlim_cur = n;
    } else
        lim.rlim_cur = lim.rlim_max;
    if (setrlimit(RLIMIT_NOFILE, &lim))
        return -errno;
    if (!raised)
        saved = orig;
    raised = true;
    return 0;
}
int pnyx_hw_child_restore_nofile(void) {
    if (!raised)
        return 0;
    struct rlimit lim;
    if (getrlimit(RLIMIT_NOFILE, &lim))
        return -errno;
    lim.rlim_cur = saved;
    if (setrlimit(RLIMIT_NOFILE, &lim))
        return -errno;
    raised = false;
    return 0;
}
int pnyx_hw_nofile(uint64_t *soft, uint64_t *hard) {
    struct rlimit lim;
    if (getrlimit(RLIMIT_NOFILE, &lim))
        return -errno;
    *soft = lim.rlim_cur;
    *hard = lim.rlim_max;
    return 0;
}
static char *text(const uint8_t *s, size_t len) {
    if (!len || memchr(s, 0, len)) {
        errno = EINVAL;
        return NULL;
    }
    return strndup((const char *)s, len);
}

// Session and libinput share this table. libseat_close_device releases
// the server's device ID, not our descriptor. Keep both until release.
struct device {
    int id, fd;
    struct device *next;
};
struct seat {
    struct libseat *handle;
    struct device *devices;
    int events[32];
    unsigned first, count, refs;
    bool ack, overflow;
};
static void enqueue(struct seat *s, int kind) {
    if (s->count == 32)
        s->overflow = true;
    else
        s->events[(s->first + s->count++) % 32] = kind;
}
static void enable(struct libseat *seat, void *data) {
    (void)seat;
    enqueue(data, 1);
}
static void disable(struct libseat *seat, void *data) {
    (void)seat;
    enqueue(data, 2);
}
static const struct libseat_seat_listener listener = {enable, disable};
struct seat *pnyx_hw_seat_open(int *status) {
    struct seat *s = calloc(1, sizeof *s);
    if (!s) {
        *status = -ENOMEM;
        return NULL;
    }
    s->refs = 1;
    s->handle = libseat_open_seat(&listener, s);
    if (!s->handle) {
        *status = -errno;
        free(s);
        return NULL;
    }
    *status = 0;
    return s;
}
static int acquire(struct seat *s, const char *path, int *id, int *fd) {
    struct device *d = calloc(1, sizeof *d);
    if (!d)
        return -ENOMEM;
    d->id = libseat_open_device(s->handle, path, &d->fd);
    if (d->id < 0) {
        int err = errno;
        free(d);
        return -err;
    }
    d->next = s->devices;
    s->devices = d;
    *id = d->id;
    *fd = d->fd;
    return 0;
}
int pnyx_hw_seat_open_device(struct seat *s, const uint8_t *path, size_t len, int *id, int *fd) {
    char *p = text(path, len);
    if (!p)
        return -errno;
    int rc = acquire(s, p, id, fd);
    free(p);
    return rc;
}
static void forget_card(int fd);
int pnyx_hw_seat_close_device(struct seat *s, int id) {
    struct device **p = &s->devices;
    while (*p && (*p)->id != id)
        p = &(*p)->next;
    if (!*p)
        return -ENOENT;
    struct device *d = *p;
    *p = d->next;
    int rc = libseat_close_device(s->handle, id) < 0 ? -errno : 0;
    forget_card(d->fd);
    close(d->fd);
    free(d);
    return rc;
}
void pnyx_hw_seat_close(struct seat *s) {
    if (--s->refs)
        return;
    while (s->devices)
        pnyx_hw_seat_close_device(s, s->devices->id);
    libseat_close_seat(s->handle);
    free(s);
}
int pnyx_hw_seat_fd(struct seat *s) { return libseat_get_fd(s->handle); }
int pnyx_hw_seat_switch_vt(struct seat *s, uint32_t vt) {
    if (!vt || vt > INT_MAX)
        return -EINVAL;
    return libseat_switch_session(s->handle, vt) < 0 ? -errno : 0;
}
int pnyx_hw_seat_dispatch(struct seat *s, int *event) {
    // Give the caller one iteration to suspend input and release devices.
    if (s->ack && libseat_disable_seat(s->handle) < 0)
        return -errno;
    s->ack = false;
    if (!s->count && libseat_dispatch(s->handle, 0) < 0)
        return -errno;
    if (s->overflow)
        return -EOVERFLOW;
    if (!s->count)
        return 0;
    *event = s->events[s->first];
    s->first = (s->first + 1) % 32;
    s->count--;
    s->ack = *event == 2;
    return 1;
}

// DisplayError codes. libdrm mixes -errno with -1/errno.
enum { DENIED = 1, BUSY, MODESET, ASYNC_UNSUPPORTED, LOST, INVALID };
static int display_error(int rc, bool async) {
    if (rc >= 0)
        return 0;
    int e = rc == -1 ? errno : -rc;
    switch (e) {
    case EPERM:
    case EACCES:
        return DENIED;
    case EAGAIN:
    case EBUSY:
        return BUSY;
    case ENODEV:
    case ENXIO:
    case EIO:
    case EBADF:
        return LOST;
    case EINVAL:
    case EOPNOTSUPP:
        return async ? ASYNC_UNSUPPORTED : INVALID;
    default:
        return MODESET;
    }
}
int pnyx_hw_find_drm_device_by_pci(uint32_t domain, uint32_t bus, uint32_t dev, uint32_t func, uint8_t *path,
                                    size_t cap, HwGpuC *gpu) {
    drmDevicePtr list[64];
    int n = drmGetDevices2(0, list, 64);
    if (n < 0)
        return display_error(n, false);
    int status = LOST;
    for (int i = 0; i < n; i++) {
        drmDevicePtr d = list[i];
        if (d->bustype != DRM_BUS_PCI || !(d->available_nodes & (1 << DRM_NODE_PRIMARY)) ||
            !(d->available_nodes & (1 << DRM_NODE_RENDER)))
            continue;
        drmPciBusInfoPtr p = d->businfo.pci;
        if (p->domain != domain || p->bus != bus || p->dev != dev || p->func != func)
            continue;
        const char *card = d->nodes[DRM_NODE_PRIMARY];
        struct stat a, b;
        if (stat(card, &a) || stat(d->nodes[DRM_NODE_RENDER], &b)) {
            status = display_error(-1, false);
            break;
        }
        if (strlen(card) > cap) {
            status = INVALID;
            break;
        }
        memcpy(path, card, strlen(card));
        *gpu = (HwGpuC){
            domain,           bus,         dev, func, major(a.st_rdev), minor(a.st_rdev), major(b.st_rdev),
            minor(b.st_rdev), strlen(card)};
        status = 0;
        break;
    }
    drmFreeDevices(list, n);
    return status;
}
int pnyx_hw_open_drm_readonly(const uint8_t *path, size_t len) {
    char *p = text(path, len);
    if (!p)
        return -EINVAL;
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    int rc = fd < 0 ? -errno : fd;
    free(p);
    return rc;
}
int pnyx_hw_drm_cursor_caps(int fd, uint32_t *width, uint32_t *height) {
    uint64_t w, h;
    int rc = drmGetCap(fd, DRM_CAP_CURSOR_WIDTH, &w);
    if (!rc)
        rc = drmGetCap(fd, DRM_CAP_CURSOR_HEIGHT, &h);
    if (rc)
        return display_error(rc, false);
    *width = w;
    *height = h;
    return 0;
}
int pnyx_hw_drm_has_cap(int fd, uint64_t cap) {
    uint64_t v = 0;
    int rc = drmGetCap(fd, cap, &v);
    return rc < 0 ? -display_error(rc, false) : v != 0;
}

// Cache property IDs at enumeration, not in the pageflip hot path. One
// snapshot per open file; replaced after hotplug, freed before fd reuse.
struct plane {
    uint32_t id, fb, crtc, in_fence, x, y, w, h, sx, sy, sw, sh, formats;
};
struct route {
    uint32_t connector, link, crtc, mode, active, out_fence;
    uint32_t hdr, space, bpc, gamma, vrr;
    struct plane primary, cursor;
    uint64_t seq;
};
struct fb_bo {
    uint32_t fb;
    struct gbm_bo *bo;
    struct fb_bo *next;
};
struct card {
    int fd;
    unsigned n;
    struct card *next;
    struct gbm_device *gbm;
    struct fb_bo *bos;
    struct route routes[32];
};
static struct card *cards;
static struct card *find_card(int fd) {
    for (struct card *c = cards; c; c = c->next)
        if (c->fd == fd)
            return c;
    return NULL;
}
static struct card *ensure_card(int fd) {
    struct card *c = find_card(fd);
    if (c)
        return c;
    c = calloc(1, sizeof *c);
    if (!c)
        return NULL;
    c->fd = fd;
    c->next = cards;
    cards = c;
    return c;
}
static struct route *lookup(int fd, uint32_t crtc) {
    struct card *c = find_card(fd);
    if (!c)
        return NULL;
    for (unsigned i = 0; i < c->n; i++)
        if (c->routes[i].crtc == crtc)
            return &c->routes[i];
    return NULL;
}
static void forget_fb_bo(int fd, uint32_t fb) {
    struct card *c = find_card(fd);
    if (!c || !fb)
        return;
    struct fb_bo **p = &c->bos;
    while (*p && (*p)->fb != fb)
        p = &(*p)->next;
    if (*p) {
        struct fb_bo *b = *p;
        *p = b->next;
        if (b->bo)
            gbm_bo_destroy(b->bo);
        free(b);
    }
}
static void forget_card(int fd) {
    struct card **p = &cards;
    while (*p && (*p)->fd != fd)
        p = &(*p)->next;
    if (*p) {
        struct card *c = *p;
        *p = c->next;
        while (c->bos) {
            struct fb_bo *b = c->bos;
            c->bos = b->next;
            if (b->bo)
                gbm_bo_destroy(b->bo);
            free(b);
        }
        if (c->gbm)
            gbm_device_destroy(c->gbm);
        free(c);
    }
}
void pnyx_hw_drm_close(int fd) {
    forget_card(fd);
    close(fd);
}
static uint32_t prop(int fd, uint32_t obj, uint32_t type, const char *name, uint64_t *value) {
    drmModeObjectPropertiesPtr ps = drmModeObjectGetProperties(fd, obj, type);
    if (!ps)
        return 0;
    uint32_t id = 0;
    for (unsigned i = 0; i < ps->count_props; i++) {
        drmModePropertyPtr p = drmModeGetProperty(fd, ps->props[i]);
        if (!p)
            continue;
        if (!strcmp(p->name, name)) {
            id = p->prop_id;
            if (value)
                *value = ps->prop_values[i];
        }
        drmModeFreeProperty(p);
        if (id)
            break;
    }
    drmModeFreeObjectProperties(ps);
    return id;
}
static struct plane read_plane(int fd, uint32_t id) {
    uint64_t formats = 0;
    prop(fd, id, DRM_MODE_OBJECT_PLANE, "IN_FORMATS", &formats);
#define PL(name) prop(fd, id, DRM_MODE_OBJECT_PLANE, name, NULL)
    return (struct plane){id,           PL("FB_ID"),  PL("CRTC_ID"), PL("IN_FENCE_FD"), PL("CRTC_X"),
                          PL("CRTC_Y"), PL("CRTC_W"), PL("CRTC_H"),  PL("SRC_X"),       PL("SRC_Y"),
                          PL("SRC_W"),  PL("SRC_H"),  formats};
#undef PL
}
static HwModeC mode_info(const drmModeModeInfo *m) {
    uint64_t num = (uint64_t)m->clock * 1000000, den = (uint64_t)m->htotal * m->vtotal;
    if (m->flags & DRM_MODE_FLAG_INTERLACE)
        num *= 2;
    if (m->flags & DRM_MODE_FLAG_DBLSCAN)
        den *= 2;
    if (m->vscan > 1)
        den *= m->vscan;
    return (HwModeC){m->hdisplay, m->vdisplay, den ? (num + den / 2) / den : 0,
                     !!(m->type & DRM_MODE_TYPE_PREFERRED)};
}
// The makers of monitors by their PNP ID, in the words of hwdata. Any other goes by "PNP(XYZ)".
static const struct {
    char id[4];
    const char *name;
} makers[] = {
    {"ACI", "Ancor Communications Inc"}, {"ACR", "Acer Technologies"},
    {"APP", "Apple Computer Inc"},       {"AUO", "AU Optronics"},
    {"AUS", "ASUSTek COMPUTER INC"},     {"BOE", "BOE"},
    {"CMN", "Chimei Innolux Corporation"}, {"DEL", "Dell Inc."},
    {"ENC", "Eizo Nanao Corporation"},   {"FUS", "Fujitsu Siemens Computers GmbH"},
    {"GBT", "GIGA-BYTE TECHNOLOGY CO., LTD."}, {"GSM", "LG Electronics"},
    {"HKC", "HKC OVERSEAS LIMITED"},     {"HPN", "HP Inc."},
    {"HWP", "Hewlett Packard"},          {"IOD", "I-O Data Device Inc"},
    {"IVM", "iiyama Corporation"},       {"LEN", "Lenovo Group Limited"},
    {"LGD", "LG Display"},               {"MEI", "Panasonic Industry Company"},
    {"MSI", "Microstep"},                {"NEC", "NEC Corporation"},
    {"PHL", "Philips Consumer Electronics Company"}, {"SAM", "Samsung Electric Company"},
    {"SDC", "Samsung Display Corp."},    {"SHP", "Sharp Corporation"},
    {"SNY", "Sony"},                     {"VIZ", "VIZIO, Inc"},
    {"VSC", "ViewSonic Corporation"},    {"WAC", "Wacom Tech"},
    {"XMI", "Xiaomi Corporation"},
};
// The text of the first display descriptor of this kind, without the padding around it.
static void edid_text(const uint8_t *p, uint8_t kind, char out[14]) {
    for (unsigned d = 54; d < 126; d += 18) {
        if (p[d] || p[d + 1] || p[d + 2] || p[d + 3] != kind)
            continue;
        unsigned n = 0;
        for (unsigned i = d + 5; i < d + 18 && p[i] && p[i] != '\n'; i++)
            if (p[i] > ' ' ? p[i] < 127 : p[i] == ' ' && n)
                out[n++] = (char)p[i];
        while (n && out[n - 1] == ' ')
            n--;
        out[n] = 0;
        return;
    }
}
// Make, model and serial number on a line each, as libdisplay-info has them. Without a descriptor the
// numbers of the header stand in. Returns the length, or 0 when the block says nothing.
int pnyx_hw_edid_identity(const uint8_t *p, size_t n, uint8_t *out, size_t cap) {
    static const uint8_t magic[8] = {0, 255, 255, 255, 255, 255, 255, 0};
    if (n < 128 || memcmp(p, magic, sizeof magic))
        return 0;
    char id[4] = {'@' + ((p[8] >> 2) & 31), '@' + ((p[8] & 3) << 3 | p[9] >> 5), '@' + (p[9] & 31), 0};
    char make[12] = "", model[14] = "", serial[14] = "";
    if (id[0] >= 'A' && id[0] <= 'Z' && id[1] >= 'A' && id[1] <= 'Z' && id[2] >= 'A' && id[2] <= 'Z')
        snprintf(make, sizeof make, "PNP(%s)", id);
    const char *maker = make;
    for (unsigned i = 0; i < sizeof makers / sizeof *makers; i++)
        if (!strcmp(makers[i].id, id))
            maker = makers[i].name;
    edid_text(p, 0xfc, model);
    if (!*model)
        snprintf(model, sizeof model, "0x%04X", (unsigned)(p[10] | p[11] << 8));
    edid_text(p, 0xff, serial);
    uint32_t number = p[12] | p[13] << 8 | p[14] << 16 | (uint32_t)p[15] << 24;
    if (!*serial && number)
        snprintf(serial, sizeof serial, "0x%08X", number);
    int len = snprintf((char *)out, cap, "%s\n%s\n%s", maker, model, serial);
    return len > 0 && (size_t)len < cap ? len : 0;
}
// The identity follows the key and always ends with a NUL. "said" counts both.
static uint32_t edid_key(int fd, uint32_t id, char *out, size_t cap, uint32_t *said) {
    uint64_t blob = 0;
    prop(fd, id, DRM_MODE_OBJECT_CONNECTOR, "EDID", &blob);
    drmModePropertyBlobPtr b = blob ? drmModeGetPropertyBlob(fd, blob) : NULL;
    // EDID bytes 8..15: manufacturer, product code and serial, in wire order.
    uint32_t n = b && b->length >= 16 ? 16 : 0;
    for (uint32_t j = 0; j < n / 2; j++)
        sprintf(out + 2 * j, "%02x", ((uint8_t *)b->data)[8 + j]);
    int len = b ? pnyx_hw_edid_identity(b->data, b->length, (uint8_t *)out + n, cap - n) : 0;
    out[n + len] = 0;
    *said = len + 1;
    if (b)
        drmModeFreePropertyBlob(b);
    return n;
}
static int scanout_formats(int fd, uint32_t blob, uint32_t fourcc, uint64_t *mods, size_t cap, uint32_t *count) {
    if (!blob)
        return 0;
    drmModePropertyBlobPtr b = drmModeGetPropertyBlob(fd, blob);
    if (!b)
        return MODESET;
    drmModeFormatModifierIterator it = {0};
    int rc = 0;
    while (drmModeFormatModifierBlobIterNext(b, &it)) {
        if (it.fmt != fourcc || it.mod == DRM_FORMAT_MOD_INVALID)
            continue;
        if (*count >= cap) {
            rc = INVALID;
            break;
        }
        mods[(*count)++] = it.mod;
    }
    drmModeFreePropertyBlob(b);
    return rc;
}
int pnyx_hw_drm_plane_modifiers(int fd, uint32_t plane, uint32_t fourcc, uint64_t *mods, size_t cap,
                                 uint32_t *count) {
    uint64_t blob = 0;
    *count = 0;
    prop(fd, plane, DRM_MODE_OBJECT_PLANE, "IN_FORMATS", &blob);
    return scanout_formats(fd, blob, fourcc, mods, cap, count);
}

static bool edid_checksum(const uint8_t *p) {
    uint8_t sum = 0;
    for (unsigned i = 0; i < 128; i++)
        sum += p[i];
    return !sum;
}
static void parse_edid(const uint8_t *p, size_t n, HwColorC *c) {
    if (n < 128 || !edid_checksum(p))
        return;
    unsigned depth = (p[20] >> 4) & 7;
    if (p[19] >= 4 && (p[20] & 128) && depth && depth < 7)
        c->edid_bpc = 4 + 2 * depth;
    for (unsigned block = 1; block <= p[126] && 128 * (block + 1) <= n; block++) {
        const uint8_t *ext = p + 128 * block;
        if (ext[0] != 2 || ext[1] < 3 || !edid_checksum(ext) || ext[2] > 127)
            continue;
        for (unsigned at = 4; at < ext[2];) {
            unsigned header = ext[at++], len = header & 31;
            const uint8_t *db = ext + at;
            at += len;
            if (at > ext[2])
                break;
            if ((header >> 5) != 7 || len < 2)
                continue;
            if (db[0] == 5)
                c->bt2020_capable |= !!(db[1] & 0xe0);
            if (db[0] != 6 || len < 3)
                continue;
            c->pq_capable |= !!(db[1] & 4);
            c->hlg_capable |= !!(db[1] & 8);
            if (len >= 4 && db[3]) {
                double max = 50;
                for (unsigned i = 0; i < db[3]; i++)
                    max *= 1.0218971486541166; // 2^(1/32)
                c->edid_max_nits = max + 0.5;
                if (len >= 6)
                    c->edid_min_nits_x10000 = max * 100 * db[5] * db[5] / (255 * 255) + 0.5;
            }
        }
    }
}
void pnyx_hw_drm_color_caps(int fd, uint32_t id, uint32_t crtc, HwColorC *c) {
    *c = (HwColorC){0};
    uint64_t edid = 0, vrr = 0, size = 0;
    prop(fd, id, DRM_MODE_OBJECT_CONNECTOR, "EDID", &edid);
    drmModePropertyBlobPtr b = edid ? drmModeGetPropertyBlob(fd, edid) : NULL;
    if (b) {
        parse_edid(b->data, b->length, c);
        drmModeFreePropertyBlob(b);
    }
    prop(fd, id, DRM_MODE_OBJECT_CONNECTOR, "vrr_capable", &vrr);
    c->vrr_capable = !!vrr;
    struct route *r = lookup(fd, crtc);
    if (!r || r->connector != id)
        return;
    prop(fd, crtc, DRM_MODE_OBJECT_CRTC, "GAMMA_LUT_SIZE", &size);
    c->gamma_lut_size = r->gamma ? size : 0;
    c->has_hdr_metadata = !!r->hdr;
    c->has_max_bpc = !!r->bpc;
    c->has_vrr_enabled = !!r->vrr;
    c->has_colorspace = !!r->space;
    drmModePropertyPtr space = r->space ? drmModeGetProperty(fd, r->space) : NULL;
    if (space) {
        for (int i = 0; i < space->count_enums; i++)
            if (!strcmp(space->enums[i].name, "BT2020_RGB"))
                c->bt2020_rgb_enum = space->enums[i].value;
        drmModeFreeProperty(space);
    }
    c->hdr_capable = c->pq_capable && c->bt2020_capable && c->has_hdr_metadata && c->has_colorspace && c->bt2020_rgb_enum;
}
static bool plane_used(struct card *c, uint32_t id) {
    for (unsigned i = 0; i < c->n; i++)
        if (c->routes[i].primary.id == id || c->routes[i].cursor.id == id)
            return true;
    return false;
}
static void planes_for(struct card *c, struct route *r, drmModePlaneResPtr planes, unsigned index) {
    for (unsigned j = 0; j < planes->count_planes; j++) {
        uint32_t id = planes->planes[j];
        if (plane_used(c, id))
            continue;
        drmModePlanePtr pl = drmModeGetPlane(c->fd, id);
        if (!pl)
            continue;
        bool possible = (pl->possible_crtcs & (1u << index)) && (!pl->crtc_id || pl->crtc_id == r->crtc);
        bool bound = pl->crtc_id == r->crtc;
        drmModeFreePlane(pl);
        uint64_t type;
        if (!possible || !prop(c->fd, id, DRM_MODE_OBJECT_PLANE, "type", &type))
            continue;
        if (type == DRM_PLANE_TYPE_PRIMARY && (bound || !r->primary.id))
            r->primary = read_plane(c->fd, id);
        if (type == DRM_PLANE_TYPE_CURSOR && (bound || !r->cursor.id))
            r->cursor = read_plane(c->fd, id);
    }
}
int pnyx_hw_drm_enumerate(int fd, uint32_t maj, uint32_t min, HwConnectorC *rows, size_t rowcap,
                           HwModeC *modes, size_t modecap, uint64_t *mods, size_t modcap, uint8_t *names,
                           size_t namecap, uint32_t *n) {
    struct stat st;
    if (fstat(fd, &st))
        return LOST;
    if (major(st.st_rdev) != maj || minor(st.st_rdev) != min)
        return INVALID;
    int rc = 0;
    for (int i = 0; i < 2; i++) {
        int ret = drmSetClientCap(fd, i ? DRM_CLIENT_CAP_ATOMIC : DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
        if (ret < 0 && (rc = display_error(ret, false)) != DENIED)
            return rc;
    }
    drmModeResPtr res = drmModeGetResources(fd);
    if (!res)
        return display_error(-1, false);
    drmModePlaneResPtr planes = drmModeGetPlaneResources(fd);
    struct card *existing = find_card(fd);
    struct card *card = calloc(1, sizeof *card);
    drmModeConnectorPtr *conn = calloc(res->count_connectors, sizeof *conn);
    uint32_t possible[32] = {0}, taken = 0, mode_at = 0, mod_at = 0, name_at = 0;
    rc = MODESET;
    if (!planes || !card || !conn || res->count_crtcs > 32 || (size_t)res->count_connectors > rowcap ||
        res->count_connectors > 32)
        goto done;
    card->fd = fd;
    // Reserve all active encoder bindings before assigning inactive connectors.
    // Reuse cached kernel state on periodic reprobes to avoid blocking DDC/EDID I2C stalls.
    for (int i = 0; i < res->count_connectors; i++) {
        drmModeConnectorPtr p = existing ? drmModeGetConnectorCurrent(fd, res->connectors[i])
                                         : drmModeGetConnector(fd, res->connectors[i]);
        if (existing && p && p->connection == DRM_MODE_CONNECTED && p->count_modes == 0) {
            drmModeFreeConnector(p);
            p = drmModeGetConnector(fd, res->connectors[i]);
        }
        conn[i] = p;
        // A name of 45 bytes, the key, and the longest identity: 36 and twice 13 with two line ends and a NUL.
        if (!p || namecap - name_at < 160 || (size_t)p->count_modes > modecap - mode_at)
            goto done;
        HwConnectorC *a = &rows[i];
        *a = (HwConnectorC){.connector_id = p->connector_id,
                            .connected = p->connection == DRM_MODE_CONNECTED,
                            .mode_at = mode_at,
                            .mode_count = p->count_modes,
                            .name_at = name_at};
        const char *type = drmModeGetConnectorTypeName(p->connector_type);
        a->name_len =
            snprintf((char *)names + name_at, 46, "%s-%u", type ? type : "Unknown", p->connector_type_id);
        if (a->name_len >= 46)
            goto done;
        name_at += a->name_len;
        uint32_t said = 0;
        a->edid_len = edid_key(fd, p->connector_id, (char *)names + name_at, namecap - name_at, &said);
        name_at += a->edid_len + said;
        for (int j = 0; j < p->count_modes; j++)
            modes[mode_at++] = mode_info(&p->modes[j]);
        if (!a->connected)
            continue;
        for (int j = 0; j < p->count_encoders; j++) {
            drmModeEncoderPtr e = drmModeGetEncoder(fd, p->encoders[j]);
            if (!e)
                continue;
            possible[i] |= e->possible_crtcs;
            if (e->encoder_id == p->encoder_id)
                for (int k = 0; k < res->count_crtcs; k++) {
                    if (e->crtc_id == res->crtcs[k] && !(taken & (1u << k))) {
                        taken |= 1u << k;
                        a->crtc_id = e->crtc_id;
                        break;
                    }
                }
            drmModeFreeEncoder(e);
        }
    }
    for (int i = 0; i < res->count_connectors; i++) {
        HwConnectorC *a = &rows[i];
        if (!a->connected)
            continue;
        for (int k = 0; k < res->count_crtcs; k++) {
            if (a->crtc_id ? a->crtc_id != res->crtcs[k] : !(possible[i] & ~taken & (1u << k)))
                continue;
            struct route *r = &card->routes[card->n++];
            r->crtc = a->crtc_id = res->crtcs[k];
            taken |= 1u << k;
            r->connector = a->connector_id;
            r->link = prop(fd, r->connector, DRM_MODE_OBJECT_CONNECTOR, "CRTC_ID", NULL);
            r->active = prop(fd, r->crtc, DRM_MODE_OBJECT_CRTC, "ACTIVE", NULL);
            r->mode = prop(fd, r->crtc, DRM_MODE_OBJECT_CRTC, "MODE_ID", NULL);
            r->out_fence = prop(fd, r->crtc, DRM_MODE_OBJECT_CRTC, "OUT_FENCE_PTR", NULL);
            r->hdr = prop(fd, r->connector, DRM_MODE_OBJECT_CONNECTOR, "HDR_OUTPUT_METADATA", NULL);
            r->space = prop(fd, r->connector, DRM_MODE_OBJECT_CONNECTOR, "Colorspace", NULL);
            r->bpc = prop(fd, r->connector, DRM_MODE_OBJECT_CONNECTOR, "max bpc", NULL);
            r->vrr = prop(fd, r->crtc, DRM_MODE_OBJECT_CRTC, "VRR_ENABLED", NULL);
            r->gamma = prop(fd, r->crtc, DRM_MODE_OBJECT_CRTC, "GAMMA_LUT", NULL);
            struct route *old = lookup(fd, r->crtc);
            if (old)
                r->seq = old->seq;
            planes_for(card, r, planes, k);
            a->primary_plane_id = r->primary.id;
            a->cursor_plane_id = r->cursor.id;
            a->mod_at = mod_at;
            if (scanout_formats(fd, r->primary.formats, DRM_FORMAT_XRGB8888, mods, modcap, &mod_at))
                goto done;
            a->mod_count = mod_at - a->mod_at;
            break;
        }
    }
    *n = res->count_connectors;
    if (existing) {
        existing->n = card->n;
        memcpy(existing->routes, card->routes, sizeof existing->routes);
    } else {
        card->next = cards;
        cards = card;
        card = NULL;
    }
    rc = 0;
done:
    if (conn)
        for (int i = 0; i < res->count_connectors; i++)
            if (conn[i])
                drmModeFreeConnector(conn[i]);
    free(conn);
    free(card);
    if (planes)
        drmModeFreePlaneResources(planes);
    drmModeFreeResources(res);
    return rc;
}
int pnyx_hw_drm_add_fb2(int fd, uint32_t w, uint32_t h, uint32_t format, uint64_t modifier, int dma,
                         uint32_t stride, uint32_t offset, uint32_t *fb) {
    if (modifier == DRM_FORMAT_MOD_INVALID || !stride || !w || !h)
        return INVALID;
    uint32_t handles[4] = {0}, strides[4] = {stride}, offsets[4] = {offset};
    uint64_t mods[4] = {modifier};
    int rc = drmPrimeFDToHandle(fd, dma, handles);
    if (rc)
        return display_error(rc, false);
    rc = display_error(drmModeAddFB2WithModifiers(fd, w, h, format, handles, strides, offsets, mods, fb,
                                                  DRM_MODE_FB_MODIFIERS),
                       false);
    drmCloseBufferHandle(fd, handles[0]);
    return rc;
}
int pnyx_hw_gbm_alloc_scanout(int fd, uint32_t w, uint32_t h, uint32_t fourcc, const uint64_t *mods,
                               size_t mod_count, bool cursor, uint64_t *out_mod, uint32_t *out_stride,
                               uint32_t *out_offset, uint64_t *out_bytes, int *out_fd, uint32_t *out_fb) {
    *out_mod = DRM_FORMAT_MOD_INVALID;
    *out_stride = 0;
    *out_offset = 0;
    *out_bytes = 0;
    *out_fd = -1;
    *out_fb = 0;
    if (!w || !h)
        return INVALID;
    struct card *c = ensure_card(fd);
    if (!c)
        return MODESET;
    if (!c->gbm) {
        c->gbm = gbm_create_device(fd);
        if (!c->gbm)
            return INVALID;
    }
    struct gbm_bo *bo = NULL;
    if (cursor) {
        bo = gbm_bo_create(c->gbm, w, h, fourcc, GBM_BO_USE_CURSOR | GBM_BO_USE_WRITE);
        if (!bo && mods && mod_count)
            bo = gbm_bo_create_with_modifiers2(c->gbm, w, h, fourcc, mods, (unsigned int)mod_count,
                                               GBM_BO_USE_SCANOUT | GBM_BO_USE_LINEAR);
    } else if (mods && mod_count) {
        bo = gbm_bo_create_with_modifiers2(c->gbm, w, h, fourcc, mods, (unsigned int)mod_count,
                                           GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
    } else {
        bo = gbm_bo_create(c->gbm, w, h, fourcc, GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
    }
    if (!bo)
        return INVALID;
    uint64_t mod = gbm_bo_get_modifier(bo);
    uint32_t stride = gbm_bo_get_stride_for_plane(bo, 0);
    uint32_t offset = gbm_bo_get_offset(bo, 0);
    int dma = gbm_bo_get_fd(bo);
    if (dma < 0 || !stride) {
        if (dma >= 0)
            close(dma);
        gbm_bo_destroy(bo);
        return INVALID;
    }
    struct stat st = {0};
    uint64_t bytes = fstat(dma, &st) == 0 && st.st_size > 0 ? (uint64_t)st.st_size : 0;
    uint32_t handles[4] = {0}, strides[4] = {stride}, offsets[4] = {offset};
    uint64_t fmods[4] = {mod};
    uint32_t fb = 0;
    int rc = drmPrimeFDToHandle(fd, dma, handles);
    if (rc) {
        rc = display_error(rc, false);
        close(dma);
        gbm_bo_destroy(bo);
        return rc;
    }
    if (mod != DRM_FORMAT_MOD_INVALID) {
        rc = display_error(drmModeAddFB2WithModifiers(fd, w, h, fourcc, handles, strides, offsets, fmods, &fb,
                                                      DRM_MODE_FB_MODIFIERS),
                           false);
    } else {
        rc = display_error(drmModeAddFB2(fd, w, h, fourcc, handles, strides, offsets, &fb, 0), false);
    }
    drmCloseBufferHandle(fd, handles[0]);
    if (rc || !fb) {
        close(dma);
        gbm_bo_destroy(bo);
        return rc ? rc : MODESET;
    }
    struct fb_bo *entry = calloc(1, sizeof *entry);
    if (!entry) {
        drmModeRmFB(fd, fb);
        close(dma);
        gbm_bo_destroy(bo);
        return MODESET;
    }
    entry->fb = fb;
    entry->bo = bo;
    entry->next = c->bos;
    c->bos = entry;
    *out_mod = mod;
    *out_stride = stride;
    *out_offset = offset;
    *out_bytes = bytes;
    *out_fd = dma;
    *out_fb = fb;
    return 0;
}
int pnyx_hw_drm_rm_fb(int fd, uint32_t fb) {
    int rc = display_error(drmModeRmFB(fd, fb), false);
    forget_fb_bo(fd, fb);
    return rc;
}
int pnyx_hw_drm_drop_master(int fd) { return display_error(drmDropMaster(fd), false); }
static bool add(drmModeAtomicReqPtr q, uint32_t obj, uint32_t id, uint64_t value) {
    return id && drmModeAtomicAddProperty(q, obj, id, value) >= 0;
}
static bool place(drmModeAtomicReqPtr q, const struct plane *p, uint32_t crtc, int x, int y, uint32_t w,
                  uint32_t h) {
    return w && h && add(q, p->id, p->crtc, crtc) && add(q, p->id, p->x, (int64_t)x) &&
           add(q, p->id, p->y, (int64_t)y) && add(q, p->id, p->w, w) && add(q, p->id, p->h, h) &&
           add(q, p->id, p->sx, 0) && add(q, p->id, p->sy, 0) && add(q, p->id, p->sw, (uint64_t)w << 16) &&
           add(q, p->id, p->sh, (uint64_t)h << 16);
}
static int create_mode(int fd, uint32_t connector, const HwModeC *want, uint32_t *blob) {
    drmModeConnectorPtr c = drmModeGetConnectorCurrent(fd, connector);
    if (!c)
        return display_error(-1, false);
    int rc = INVALID;
    for (int i = 0; i < c->count_modes; i++) {
        HwModeC m = mode_info(&c->modes[i]);
        if (want->width == m.width && want->height == m.height && want->refresh_mhz == m.refresh_mhz &&
            (!want->preferred || m.preferred)) {
            rc = display_error(drmModeCreatePropertyBlob(fd, &c->modes[i], sizeof c->modes[i], blob), false);
            break;
        }
    }
    drmModeFreeConnector(c);
    return rc;
}
int pnyx_hw_drm_set_dpms(int fd, uint32_t crtc, bool on) {
    struct route *r = lookup(fd, crtc);
    if (!r)
        return INVALID;
    drmModeAtomicReqPtr q = drmModeAtomicAlloc();
    if (!q)
        return MODESET;
    int rc = MODESET;
    if (add(q, crtc, r->active, on))
        rc = display_error(drmModeAtomicCommit(fd, q, DRM_MODE_ATOMIC_ALLOW_MODESET, NULL), false);
    drmModeAtomicFree(q);
    return rc;
}
void pnyx_hw_drm_plane_ids(int fd, uint32_t crtc, uint32_t *primary, uint32_t *cursor) {
    struct route *r = lookup(fd, crtc);
    *primary = r ? r->primary.id : 0;
    *cursor = r ? r->cursor.id : 0;
}
int pnyx_hw_drm_set_gamma_lut(int fd, uint32_t crtc, const GammaLutEntry *entries, size_t count) {
    struct route *r = lookup(fd, crtc);
    if (!r || !r->gamma || count > UINT32_MAX / sizeof(struct drm_color_lut))
        return INVALID;
    uint32_t blob = 0;
    if (count) {
        uint64_t size = 0;
        prop(fd, crtc, DRM_MODE_OBJECT_CRTC, "GAMMA_LUT_SIZE", &size);
        if (count != size)
            return INVALID;
        struct drm_color_lut *lut = calloc(count, sizeof *lut);
        if (!lut)
            return MODESET;
        for (size_t i = 0; i < count; i++) {
            lut[i].red = entries[i].red;
            lut[i].green = entries[i].green;
            lut[i].blue = entries[i].blue;
        }
        int rc = display_error(drmModeCreatePropertyBlob(fd, lut, count * sizeof *lut, &blob), false);
        free(lut);
        if (rc)
            return rc;
    }
    drmModeAtomicReqPtr q = drmModeAtomicAlloc();
    int rc = MODESET;
    if (q) {
        if (add(q, crtc, r->gamma, blob))
            rc = display_error(drmModeAtomicCommit(fd, q, 0, NULL), false);
        drmModeAtomicFree(q);
    }
    if (blob)
        drmModeDestroyPropertyBlob(fd, blob);
    return rc;
}
int pnyx_hw_drm_create_lease(int fd, const uint32_t *objects, size_t count, uint32_t *lessee) {
    *lessee = 0;
    return count && count <= INT_MAX ? drmModeCreateLease(fd, objects, count, O_CLOEXEC, lessee) : -EINVAL;
}
int pnyx_hw_drm_revoke_lease(int fd, uint32_t lessee) {
    return display_error(drmModeRevokeLease(fd, lessee), false);
}
int pnyx_hw_drm_commit_crtc(int fd, uint32_t crtc, uint32_t primary, uint32_t cursor, uint32_t fb, int fence,
                             const HwModeC *mode, uint32_t cursor_fb, int x, int y, uint32_t w, uint32_t h,
                             bool async, bool on, const HwAtomicC *c, int *out, uint64_t *seq) {
    *out = -1;
    struct route *r = lookup(fd, crtc);
    if (!r || !primary || primary != r->primary.id || cursor != r->cursor.id || (on && !fb) ||
        (!async && cursor_fb && !cursor))
        return INVALID;
    if (async && (mode || !on))
        return ASYNC_UNSUPPORTED;
    drmModeAtomicReqPtr q = drmModeAtomicAlloc();
    if (!q)
        return MODESET;
    const bool flip = !c->test_only && on && !mode;
    uint32_t blob = 0, hdr = 0, flags = c->test_only ? DRM_MODE_ATOMIC_TEST_ONLY : 0;
    if (flip)
        flags |= DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT;
    int rc = MODESET;
    if (c->set_hdr) {
        struct hdr_output_metadata meta = {.hdmi_metadata_type1 = {
            .eotf = c->eotf, .display_primaries = {{c->rx, c->ry}, {c->gx, c->gy}, {c->bx, c->by}},
            .white_point = {c->wx, c->wy}, .max_display_mastering_luminance = c->max_luminance,
            .min_display_mastering_luminance = c->min_luminance, .max_cll = c->max_cll, .max_fall = c->max_fall}};
        if (!r->hdr || c->clear_hdr || drmModeCreatePropertyBlob(fd, &meta, sizeof meta, &hdr))
            goto done;
    }
    if (((c->clear_hdr || hdr) && !add(q, r->connector, r->hdr, hdr)) ||
        (c->set_colorspace && !add(q, r->connector, r->space, c->colorspace)) ||
        (c->max_bpc && r->bpc && !add(q, r->connector, r->bpc, c->max_bpc)) ||
        (c->set_vrr && !add(q, crtc, r->vrr, c->vrr)))
        goto done;
    if (flip && r->out_fence && !add(q, crtc, r->out_fence, (uintptr_t)out))
        goto done;
    if (mode || !on) {
        flags |= DRM_MODE_ATOMIC_ALLOW_MODESET;
        if (!add(q, crtc, r->active, on))
            goto done;
    }
    if (mode) {
        rc = create_mode(fd, r->connector, mode, &blob);
        if (rc)
            goto done;
        rc = MODESET;
        if (!add(q, crtc, r->mode, blob) || !add(q, r->connector, r->link, crtc) ||
            !place(q, &r->primary, crtc, 0, 0, mode->width, mode->height))
            goto done;
    }
    if (on &&
        (!add(q, primary, r->primary.fb, fb) || (fence >= 0 && !add(q, primary, r->primary.in_fence, fence))))
        goto done;
    // The caller clears the hardware cursor on the last synchronous flip.
    if (async)
        flags |= DRM_MODE_PAGE_FLIP_ASYNC;
    else if (cursor && on) {
        if (!add(q, cursor, r->cursor.fb, cursor_fb))
            goto done;
        if (cursor_fb ? !place(q, &r->cursor, crtc, x, y, w, h) : !add(q, cursor, r->cursor.crtc, 0))
            goto done;
    }
    rc = display_error(drmModeAtomicCommit(fd, q, flags, flip ? (void *)(uintptr_t)crtc : NULL), async);
    if (!rc)
        *seq = c->test_only ? r->seq : ++r->seq; // submission cookie, not a vblank timestamp
    else if (*out >= 0) {
        close(*out);
        *out = -1;
    }
done:
    if (hdr)
        drmModeDestroyPropertyBlob(fd, hdr);
    if (blob)
        drmModeDestroyPropertyBlob(fd, blob);
    drmModeAtomicFree(q);
    return rc;
}

// drmHandleEvent synchronously calls back with the commit cookie, not a drain
// context. Keep the output slice only for the duration of this call.
typedef struct {
    uint32_t crtc_id, seq, tv_sec, tv_nsec;
} HwPageFlipC;
struct flip_batch {
    HwPageFlipC *out;
    size_t cap, count;
};
static _Thread_local struct flip_batch *draining;
static void record_flip(int fd, unsigned seq, unsigned sec, unsigned usec, unsigned crtc, void *cookie) {
    (void)fd;
    struct flip_batch *b = draining;
    if (b && b->count < b->cap)
        b->out[b->count++] = (HwPageFlipC){crtc ? crtc : (uint32_t)(uintptr_t)cookie, seq, sec, usec * 1000};
}
int pnyx_hw_drm_handle_events(int fd, HwPageFlipC *out, size_t cap, uint32_t *count) {
    // libdrm reads at most 4096 bytes in one call. Leave space for a full
    // batch even when more than one poll succeeds. Only this loop reads fd.
    const size_t batch = 4096 / sizeof(struct drm_event_vblank);
    *count = 0;
    if (fd < 0 || !out || cap < batch || cap > UINT32_MAX)
        return INVALID;
    struct flip_batch b = {out, cap, 0};
    struct pollfd p = {.fd = fd, .events = POLLIN};
    drmEventContext ctx = {.version = 3, .page_flip_handler2 = record_flip};
    while (cap - b.count >= batch) {
        int ready = poll(&p, 1, 0);
        if (ready < 0 && errno == EINTR)
            continue;
        if (!ready)
            break;
        if (ready < 0 || !(p.revents & POLLIN))
            return LOST;
        draining = &b;
        int rc = drmHandleEvent(fd, &ctx);
        draining = NULL;
        if (rc && (errno == EAGAIN || errno == EINTR))
            break;
        if (rc)
            return LOST;
        *count = (uint32_t)b.count;
    }
    return 0;
}

// Device IDs never reuse a removed libinput pointer. Device refs are held
// until DEVICE_REMOVED, even while the application drains queued events.
struct source {
    struct libinput_device *dev;
    uint64_t id;
    struct source *next;
};
struct input {
    struct libinput *li;
    char *pending_seat;
    struct seat *seat;
    struct source *sources;
    uint64_t next;
};
static int restricted(const char *path, int flags, void *data) {
    struct input *ctx = data;
    int fd, id;
    if (!ctx->seat) {
        fd = open(path, flags | O_CLOEXEC);
        return fd < 0 ? -errno : fd;
    }
    int rc = acquire(ctx->seat, path, &id, &fd);
    if (rc)
        return rc;
    int old = fcntl(fd, F_GETFL);
    if (old < 0 || fcntl(fd, F_SETFL, (old & ~O_NONBLOCK) | (flags & O_NONBLOCK)) < 0 ||
        fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) {
        rc = -errno;
        pnyx_hw_seat_close_device(ctx->seat, id);
        return rc;
    }
    return fd;
}
static void release(int fd, void *data) {
    struct input *ctx = data;
    if (!ctx->seat) {
        close(fd);
        return;
    }
    for (struct device *d = ctx->seat->devices; d; d = d->next)
        if (d->fd == fd) {
            pnyx_hw_seat_close_device(ctx->seat, d->id);
            return;
        }
}
static const struct libinput_interface iface = {restricted, release};
static void remove_source(struct source **p) {
    struct source *s = *p;
    *p = s->next;
    libinput_device_unref(s->dev);
    free(s);
}
void pnyx_hw_input_close(struct input *ctx) {
    free(ctx->pending_seat);
    while (ctx->sources)
        remove_source(&ctx->sources);
    if (ctx->li)
        libinput_unref(ctx->li);
    if (ctx->seat)
        pnyx_hw_seat_close(ctx->seat);
    free(ctx);
}
struct input *pnyx_hw_input_open_udev(struct seat *s, const uint8_t *name, size_t len) {
    struct input *ctx = calloc(1, sizeof *ctx);
    if (!ctx)
        return NULL;
    ctx->seat = s;
    if (s)
        s->refs++;
    struct udev *u = udev_new();
    if (u) {
        ctx->li = libinput_udev_create_context(&iface, ctx, u);
        udev_unref(u);
    }
    // The context's poll fd is stable, but assigning the seat opens devices
    // immediately. Wait for libseat's first enable before doing that.
    ctx->pending_seat = text(name, len);
    if (!ctx->li || !ctx->pending_seat) {
        pnyx_hw_input_close(ctx);
        return NULL;
    }
    return ctx;
}
struct input *pnyx_hw_input_open_path(void) {
    struct input *ctx = calloc(1, sizeof *ctx);
    if (!ctx)
        return NULL;
    ctx->li = libinput_path_create_context(&iface, ctx);
    if (!ctx->li) {
        free(ctx);
        return NULL;
    }
    return ctx;
}
int pnyx_hw_input_fd(struct input *ctx) { return libinput_get_fd(ctx->li); }
void pnyx_hw_input_suspend(struct input *ctx) {
    if (!ctx->pending_seat)
        libinput_suspend(ctx->li);
}
int pnyx_hw_input_resume(struct input *ctx) {
    if (!ctx->pending_seat)
        return libinput_resume(ctx->li);
    int rc = libinput_udev_assign_seat(ctx->li, ctx->pending_seat);
    free(ctx->pending_seat);
    ctx->pending_seat = NULL;
    return rc;
}
static int translate(struct input *ctx, struct libinput_event *e, HwInputEventC *out) {
    enum libinput_event_type type = libinput_event_get_type(e);
    struct libinput_device *dev = libinput_event_get_device(e);
    struct source **p = &ctx->sources;
    while (*p && (*p)->dev != dev)
        p = &(*p)->next;
    if (type == LIBINPUT_EVENT_DEVICE_ADDED && !*p) {
        *p = calloc(1, sizeof **p);
        if (!*p)
            return -ENOMEM;
        (*p)->dev = libinput_device_ref(dev);
        (*p)->id = ++ctx->next;
    }
    if (!*p)
        return 0;
    *out = (HwInputEventC){.device = (*p)->id};
    switch (type) {
    case LIBINPUT_EVENT_DEVICE_ADDED:
        out->kind = 1;
        if (libinput_device_config_tap_get_finger_count(dev) > 0)
            out->detail = 2;
        else if (libinput_device_has_capability(dev, LIBINPUT_DEVICE_CAP_POINTER))
            out->detail = 1;
        else if (libinput_device_has_capability(dev, LIBINPUT_DEVICE_CAP_TOUCH))
            out->detail = 3;
        break;
    case LIBINPUT_EVENT_DEVICE_REMOVED:
        out->kind = 2;
        remove_source(p);
        break;
    case LIBINPUT_EVENT_KEYBOARD_KEY: {
        struct libinput_event_keyboard *k = libinput_event_get_keyboard_event(e);
        out->kind = 3;
        out->time_us = libinput_event_keyboard_get_time_usec(k);
        out->detail = libinput_event_keyboard_get_key(k);
        out->pressed = libinput_event_keyboard_get_key_state(k) == LIBINPUT_KEY_STATE_PRESSED;
        break;
    }
    case LIBINPUT_EVENT_POINTER_MOTION:
    case LIBINPUT_EVENT_POINTER_MOTION_ABSOLUTE:
    case LIBINPUT_EVENT_POINTER_BUTTON:
    case LIBINPUT_EVENT_POINTER_AXIS: {
        struct libinput_event_pointer *m = libinput_event_get_pointer_event(e);
        out->time_us = libinput_event_pointer_get_time_usec(m);
        if (type == LIBINPUT_EVENT_POINTER_MOTION) {
            out->kind = 4;
            out->x = libinput_event_pointer_get_dx(m);
            out->y = libinput_event_pointer_get_dy(m);
        } else if (type == LIBINPUT_EVENT_POINTER_MOTION_ABSOLUTE) {
            out->kind = 5;
            out->x = libinput_event_pointer_get_absolute_x_transformed(m, 1);
            out->y = libinput_event_pointer_get_absolute_y_transformed(m, 1);
        } else if (type == LIBINPUT_EVENT_POINTER_BUTTON) {
            out->kind = 6;
            out->detail = libinput_event_pointer_get_button(m);
            out->pressed = libinput_event_pointer_get_button_state(m) == LIBINPUT_BUTTON_STATE_PRESSED;
        } else {
            // AXIS is also emitted for modern SCROLL_* events. Decode once.
            out->kind = 7;
            if (libinput_event_pointer_has_axis(m, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL))
                out->x = libinput_event_pointer_get_axis_value(m, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL);
            if (libinput_event_pointer_has_axis(m, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL))
                out->y = libinput_event_pointer_get_axis_value(m, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL);
        }
        break;
    }
    case LIBINPUT_EVENT_GESTURE_SWIPE_BEGIN:
    case LIBINPUT_EVENT_GESTURE_SWIPE_UPDATE:
    case LIBINPUT_EVENT_GESTURE_SWIPE_END:
    case LIBINPUT_EVENT_GESTURE_PINCH_BEGIN:
    case LIBINPUT_EVENT_GESTURE_PINCH_UPDATE:
    case LIBINPUT_EVENT_GESTURE_PINCH_END: {
        struct libinput_event_gesture *g = libinput_event_get_gesture_event(e);
        int fingers = libinput_event_gesture_get_finger_count(g);
        bool pinch = type == LIBINPUT_EVENT_GESTURE_PINCH_BEGIN || type == LIBINPUT_EVENT_GESTURE_PINCH_UPDATE ||
                     type == LIBINPUT_EVENT_GESTURE_PINCH_END;
        if (pinch ? fingers < 2 : fingers != 3 && fingers != 4)
            return 0;
        out->time_us = libinput_event_gesture_get_time_usec(g);
        if (type == LIBINPUT_EVENT_GESTURE_PINCH_BEGIN && fingers != 3 && fingers != 4) {
            // No bind has a name for these, so they carry their finger count.
            out->kind = 11;
            out->detail = fingers;
        } else if (type == LIBINPUT_EVENT_GESTURE_SWIPE_BEGIN || type == LIBINPUT_EVENT_GESTURE_PINCH_BEGIN) {
            out->kind = 8;
            out->detail = fingers - 3 + (type == LIBINPUT_EVENT_GESTURE_PINCH_BEGIN ? 2 : 0);
        } else if (type == LIBINPUT_EVENT_GESTURE_SWIPE_UPDATE ||
                   type == LIBINPUT_EVENT_GESTURE_PINCH_UPDATE) {
            out->kind = 9;
            out->x = libinput_event_gesture_get_dx(g);
            out->y = libinput_event_gesture_get_dy(g);
            out->scale = 1;
            if (type == LIBINPUT_EVENT_GESTURE_PINCH_UPDATE) {
                out->scale = libinput_event_gesture_get_scale(g);
                out->rotation = libinput_event_gesture_get_angle_delta(g);
            }
        } else {
            out->kind = 10;
            out->pressed = libinput_event_gesture_get_cancelled(g);
        }
        break;
    }
    case LIBINPUT_EVENT_GESTURE_HOLD_BEGIN:
    case LIBINPUT_EVENT_GESTURE_HOLD_END: {
        struct libinput_event_gesture *g = libinput_event_get_gesture_event(e);
        out->time_us = libinput_event_gesture_get_time_usec(g);
        if (type == LIBINPUT_EVENT_GESTURE_HOLD_BEGIN) {
            out->kind = 12;
            out->detail = libinput_event_gesture_get_finger_count(g);
        } else {
            out->kind = 13;
            out->pressed = libinput_event_gesture_get_cancelled(g);
        }
        break;
    }
    default:
        return 0;
    }
    return 1;
}
int pnyx_hw_input_next_event(struct input *ctx, HwInputEventC *out) {
    if (libinput_next_event_type(ctx->li) == LIBINPUT_EVENT_NONE) {
        int rc = libinput_dispatch(ctx->li);
        if (rc < 0)
            return rc;
    }
    struct libinput_event *e;
    while ((e = libinput_get_event(ctx->li))) {
        int rc = translate(ctx, e, out);
        libinput_event_destroy(e);
        if (rc)
            return rc;
    }
    return 0;
}
// A touchpad without a keyboard beside it, or one that cannot tap, does without "dwt" and "middle".
int pnyx_hw_input_apply_device_config(struct input *ctx, uint64_t id, double accel, int natural, int tap, int dwt,
                                       int middle) {
    struct source *s = ctx->sources;
    while (s && s->id != id)
        s = s->next;
    if (!s)
        return 1;
    struct libinput_device *d = s->dev;
    if (accel != 2 && !(accel >= -1 && accel <= 1))
        return 2;
    if ((accel != 2 && !libinput_device_config_accel_is_available(d)) ||
        (natural >= 0 && !libinput_device_config_scroll_has_natural_scroll(d)) ||
        (tap >= 0 && !libinput_device_config_tap_get_finger_count(d)))
        return 3;
    if (accel != 2 && libinput_device_config_accel_set_speed(d, accel))
        return 2;
    if (natural >= 0 && libinput_device_config_scroll_set_natural_scroll_enabled(d, natural))
        return 2;
    if (tap >= 0 && libinput_device_config_tap_set_enabled(d, tap ? LIBINPUT_CONFIG_TAP_ENABLED
                                                                  : LIBINPUT_CONFIG_TAP_DISABLED))
        return 2;
    if (dwt >= 0 && libinput_device_config_dwt_is_available(d) &&
        libinput_device_config_dwt_set_enabled(d, dwt ? LIBINPUT_CONFIG_DWT_ENABLED : LIBINPUT_CONFIG_DWT_DISABLED))
        return 2;
    if (middle >= 0 && libinput_device_config_tap_get_finger_count(d) &&
        libinput_device_config_tap_set_button_map(d, middle ? LIBINPUT_CONFIG_TAP_MAP_LMR : LIBINPUT_CONFIG_TAP_MAP_LRM))
        return 2;
    return 0;
}
// Rules, model, layout, variant and options, each with its NUL. A keymap needs a layout.
static bool rule_names(const uint8_t *text, size_t n, struct xkb_rule_names *out) {
    const char *part[5], *at = (const char *)text, *end = at + n;
    for (int i = 0; i < 5; i++) {
        const char *stop = at < end ? memchr(at, 0, end - at) : NULL;
        if (!stop)
            return false;
        part[i] = at;
        at = stop + 1;
    }
    *out = (struct xkb_rule_names){part[0], part[1], part[2], part[3], part[4]};
    return at == end && *part[2];
}
static struct xkb_keymap *compile_keymap(const struct xkb_rule_names *names) {
    struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    struct xkb_keymap *map = ctx ? xkb_keymap_new_from_names(ctx, names, XKB_KEYMAP_COMPILE_NO_FLAGS) : NULL;
    if (ctx)
        xkb_context_unref(ctx);
    return map;
}
static xkb_keysym_t base_sym(struct xkb_keymap *map, uint32_t code) {
    const xkb_keysym_t *syms;
    return xkb_keymap_key_get_syms_by_level(map, code + 8, 0, 0, &syms) == 1 ? syms[0] : XKB_KEY_NoSymbol;
}
// The keys that the options turn into another key of the keyboard, as pairs of evdev codes: with caps:escape
// that is 58 and 1. Returns how many pairs there are.
int pnyx_hw_xkb_remaps(const uint8_t *text, size_t n, uint32_t *pairs, size_t cap) {
    struct xkb_rule_names names, plain;
    if (!rule_names(text, n, &names))
        return -EINVAL;
    plain = names;
    plain.options = "";
    struct xkb_keymap *map = compile_keymap(&names), *before = compile_keymap(&plain);
    int count = map && before ? 0 : -EINVAL;
    for (uint32_t code = 1; count >= 0 && code < 248; code++) {
        xkb_keysym_t now = base_sym(map, code);
        if (now == XKB_KEY_NoSymbol || now == base_sym(before, code))
            continue;
        for (uint32_t to = 1; to < 248 && (size_t)(2 * count + 2) <= cap; to++)
            if (base_sym(before, to) == now) {
                pairs[2 * count] = code;
                pairs[2 * count++ + 1] = to;
                break;
            }
    }
    if (map)
        xkb_keymap_unref(map);
    if (before)
        xkb_keymap_unref(before);
    return count;
}
int64_t pnyx_hw_xkb_keymap(const uint8_t *text, size_t n, uint8_t *out, size_t cap) {
    struct xkb_rule_names names;
    if (!rule_names(text, n, &names))
        return -EINVAL;
    struct xkb_keymap *map = compile_keymap(&names);
    char *keymap = map ? xkb_keymap_get_as_string(map, XKB_KEYMAP_FORMAT_TEXT_V1) : NULL;
    if (map)
        xkb_keymap_unref(map);
    if (!keymap)
        return -EINVAL;
    size_t len = strlen(keymap);
    if (len <= cap)
        memcpy(out, keymap, len);
    free(keymap);
    return (int64_t)len;
}

// What the keys of a seat do to its modifiers and layout. mods4 takes what wl_keyboard.modifiers says: the depressed,
// latched and locked modifiers, and the layout in use.
static void write_mods(struct xkb_state *st, uint32_t *mods4) {
    mods4[0] = xkb_state_serialize_mods(st, XKB_STATE_MODS_DEPRESSED);
    mods4[1] = xkb_state_serialize_mods(st, XKB_STATE_MODS_LATCHED);
    mods4[2] = xkb_state_serialize_mods(st, XKB_STATE_MODS_LOCKED);
    mods4[3] = xkb_state_serialize_layout(st, XKB_STATE_LAYOUT_EFFECTIVE);
}
uint64_t pnyx_hw_xkb_state_open(const uint8_t *text, size_t n) {
    struct xkb_rule_names names;
    if (!rule_names(text, n, &names))
        return 0;
    struct xkb_keymap *map = compile_keymap(&names);
    struct xkb_state *st = map ? xkb_state_new(map) : NULL;
    if (map)
        xkb_keymap_unref(map);
    return (uint64_t)(uintptr_t)st;
}
void pnyx_hw_xkb_state_close(uint64_t handle) {
    if (handle)
        xkb_state_unref((struct xkb_state *)(uintptr_t)handle);
}
// Returns 1 if the key changed anything.
int pnyx_hw_xkb_state_key(uint64_t handle, uint32_t evdev_code, int pressed, uint32_t *mods4, size_t cap) {
    struct xkb_state *st = (struct xkb_state *)(uintptr_t)handle;
    if (!st || !mods4 || cap < 4)
        return -EINVAL;
    enum xkb_state_component changed = xkb_state_update_key(st, evdev_code + 8, pressed ? XKB_KEY_DOWN : XKB_KEY_UP);
    write_mods(st, mods4);
    return changed != 0 ? 1 : 0;
}
int pnyx_hw_xkb_state_set_mask(uint64_t handle, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group,
                                uint32_t *mods4, size_t cap) {
    struct xkb_state *st = (struct xkb_state *)(uintptr_t)handle;
    if (!st || !mods4 || cap < 4)
        return -EINVAL;
    xkb_state_update_mask(st, depressed, latched, locked, 0, 0, group);
    write_mods(st, mods4);
    return 0;
}

int pnyx_hw_inotify_open(const uint8_t *parent, size_t len) {
    char *dir = text(parent, len);
    if (!dir) return -1;
    int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (fd >= 0 && inotify_add_watch(fd, dir, IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE |
                                     IN_DELETE | IN_ATTRIB | IN_ONLYDIR) < 0) {
        close(fd);
        fd = -1;
    }
    free(dir);
    return fd;
}

int pnyx_hw_inotify_drain(int fd) {
    _Alignas(struct inotify_event) unsigned char buf[4096];
    int count = 0;
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) return count;
        if (n <= 0) return -1;
        for (size_t i = 0; i < (size_t)n;) {
            const struct inotify_event *ev = (const void *)(buf + i);
            if (count < INT_MAX) count++;
            i += sizeof(*ev) + ev->len;
        }
    }
}

void pnyx_hw_inotify_close(int fd) { if (fd >= 0) close(fd); }

// Only the listener copy passed to -listenfd may survive exec.
int pnyx_hw_listener_dup(int fd) { return fcntl(fd, F_DUPFD, 3); }
void pnyx_hw_listener_close(int fd) { if (fd >= 0) close(fd); }

// Match the PCI render node by kernel device identity, never a card number.
int pnyx_hw_open_render_node(uint32_t maj, uint32_t min) {
    DIR *dir = opendir("/dev/dri/by-path");
    if (!dir) return -1;
    int fd = -1;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        const char *name = entry->d_name;
        if (strncmp(name, "pci-", 4) || !strstr(name, "-render")) continue;
        struct stat st;
        if (fstatat(dirfd(dir), name, &st, 0) || st.st_rdev != makedev(maj, min)) continue;
        fd = openat(dirfd(dir), name, O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        if (!fstat(fd, &st) && st.st_rdev == makedev(maj, min)) break;
        close(fd);
        fd = -1;
    }
    closedir(dir);
    return fd;
}

uint64_t pnyx_hw_fd_rdev(int fd) {
    struct stat s;
    return fd >= 0 && !fstat(fd, &s) ? s.st_rdev : 0;
}

uint64_t pnyx_hw_fd_size(int fd) {
    struct stat s;
    return fd >= 0 && !fstat(fd, &s) && s.st_size > 0 ? (uint64_t)s.st_size : 0;
}

int pnyx_hw_fd_dup_cloexec(int fd) { return fcntl(fd, F_DUPFD_CLOEXEC, 0); }
void pnyx_hw_fd_close(int fd) { if (fd >= 0) close(fd); }
void pnyx_hw_block_signals(void) {
    sigset_t all;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, NULL);
}
int pnyx_hw_eventfd_new(void) { return eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK); }
void pnyx_hw_eventfd_signal(int fd, uint64_t value) {
    while (write(fd, &value, sizeof(value)) < 0 && errno == EINTR) {}
}
int pnyx_hw_memfd_new(void) { return memfd_create("pnyx-rgba8", MFD_CLOEXEC | MFD_ALLOW_SEALING); }
bool pnyx_hw_memfd_write_seal(int fd, const uint8_t *bytes, size_t len) {
    size_t n=0;
    while (n<len) {
        ssize_t written=pwrite(fd,bytes+n,len-n,n);
        if (written<0 && errno==EINTR) continue;
        if (written<=0) return false;
        n+=written;
    }
    return fcntl(fd,F_ADD_SEALS,F_SEAL_WRITE|F_SEAL_SHRINK|F_SEAL_GROW|F_SEAL_SEAL)==0;
}

bool pnyx_hw_fd_poll(int fd, int timeout_ms) {
    struct pollfd p={.fd=fd,.events=POLLIN};
    return poll(&p,1,timeout_ms)==1 && (p.revents&POLLIN) && !(p.revents&POLLERR);
}

int pnyx_hw_fd_seals(int fd) { return fcntl(fd,F_GET_SEALS); }

int pnyx_hw_fd_read_exact(int fd, uint8_t *bytes, size_t len) {
    int seals=pnyx_hw_fd_seals(fd), required=F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK;
    if (seals<0 || (seals&required)!=required) return -1;
    size_t n=0;
    while (n<len) {
        ssize_t count=pread(fd,bytes+n,len-n,n);
        if (count<0 && errno==EINTR) continue;
        if (count<=0) return -1;
        n+=count;
    }
    return 0;
}

// The kernel keeps the point alive past handle destruction. Input fds are borrowed.
int pnyx_hw_syncobj_arm_eventfd(int fd, int timeline, uint64_t point) {
    uint32_t obj;
    if (fd<0) return -1;
    if (drmSyncobjFDToHandle(fd,timeline,&obj)) return -2;
    int ev=eventfd(0,EFD_NONBLOCK|EFD_CLOEXEC);
    if (ev>=0 && drmSyncobjEventfd(fd,obj,point,ev,0)) { close(ev); ev=-1; }
    drmSyncobjDestroy(fd,obj);
    return ev;
}

int pnyx_hw_syncobj_signal_from_syncfd(int fd, int timeline, uint64_t point, int sync_fd) {
    int rc=-1;
    uint32_t dst, src;
    if (fd<0) return -1;
    if (drmSyncobjFDToHandle(fd,timeline,&dst)) return -2;
    if (sync_fd<0) rc=drmSyncobjTimelineSignal(fd,&dst,&point,1);
    else if (!drmSyncobjCreate(fd,0,&src)) {
        if (!drmSyncobjImportSyncFile(fd,src,sync_fd)) rc=drmSyncobjTransfer(fd,dst,point,src,0,0);
        drmSyncobjDestroy(fd,src);
    }
    if (rc && sync_fd>=0) {
        // A failed sync_file is terminal too. Only an unfinished fence needs
        // another tick; never wait here behind the GPU on the input thread.
        struct pollfd fence={.fd=sync_fd,.events=POLLIN};
        int ready=poll(&fence,1,0);
        if (!ready || (ready<0 && errno==EINTR)) {
            drmSyncobjDestroy(fd,dst);
            return -3;
        }
        if (ready==1 && (fence.revents&(POLLIN|POLLERR|POLLHUP)))
            rc=drmSyncobjTimelineSignal(fd,&dst,&point,1);
    }
    drmSyncobjDestroy(fd,dst);
    return rc ? -1 : 0;
}

// A child inherits exactly the worker channel above stderr. Avoid fork hooks
// and process-wide CLOEXEC toggles in the threaded Vulkan host.
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
int pnyx_hw_worker_pair(int *hub, int *worker) {
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, pair)) return -errno;
    *hub = pair[0];
    *worker = pair[1];
    return 0;
}
int pnyx_hw_worker_spawn(const uint8_t *path, size_t n, int fd, uint64_t epoch) {
    if (!n || n >= PATH_MAX || path[0] != '/' || memchr(path, 0, n)) return -EINVAL;
    char exe[PATH_MAX], number[32];
    memcpy(exe, path, n);
    exe[n] = 0;
    snprintf(number, sizeof(number), "%llu", (unsigned long long)epoch);
    char *args[] = {exe, "--worker", number, NULL};
    posix_spawn_file_actions_t actions;
    int err = posix_spawn_file_actions_init(&actions);
    if (err) return -err;
    pid_t pid = 0;
    err = posix_spawn_file_actions_adddup2(&actions, fd, 3);
    if (!err) err = posix_spawn_file_actions_addclosefrom_np(&actions, 4);
    if (!err) err = posix_spawn(&pid, exe, &actions, NULL, args, environ);
    posix_spawn_file_actions_destroy(&actions);
    return err ? -err : pid;
}
int pnyx_hw_worker_status(int pid, bool wait) {
    if (pid <= 0) return -EINVAL;
    int status;
    pid_t rc;
    do { rc = waitpid(pid, &status, wait ? 0 : WNOHANG); } while (rc < 0 && errno == EINTR);
    if (rc < 0) return -errno;
    if (!rc) return 256;
    return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status);
}
bool pnyx_hw_worker_sealed(int fd) {
    const int seals = F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
    int got = fcntl(fd, F_GET_SEALS);
    return got >= 0 && (got & seals) == seals;
}
bool pnyx_hw_worker_adopt(int fd) {
    int type = 0;
    socklen_t len = sizeof(type);
    return !getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) && type == SOCK_SEQPACKET &&
        !fcntl(fd, F_SETFD, FD_CLOEXEC);
}

// Snapshot the executable in a *child*, never on the display thread. The
// loader only runs on a private launch channel; enforce executable permission
// before copying, since memfd execution would otherwise bypass it.
#include <sys/sendfile.h>
#include <sys/prctl.h>
int pnyx_hw_worker_load(const uint8_t *path, size_t n, uint64_t epoch) {
    if (!n || n >= PATH_MAX || path[0] != '/' || memchr(path, 0, n)) return -EINVAL;
    char exe[PATH_MAX], number[32];
    memcpy(exe, path, n);
    exe[n] = 0;
    int src = open(exe, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (src < 0) return -errno;
    struct stat st;
    int dst = -1;
    unsigned char magic[4];
    if (fstat(src, &st) || !S_ISREG(st.st_mode) || st.st_size < 64 || st.st_size > 512*1024*1024 ||
        faccessat(src, "", X_OK, AT_EMPTY_PATH | AT_EACCESS) || pread(src, magic, 4, 0) != 4 || memcmp(magic, "\177ELF", 4)) goto failed;
    dst = memfd_create("pnyx-worker", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (dst < 0) goto failed;
    for (off_t pos = 0; pos < st.st_size;) {
        ssize_t sent = sendfile(dst, src, NULL, (size_t)(st.st_size-pos));
        if (sent < 0 && errno == EINTR) continue;
        if (sent <= 0) goto failed;
        pos += sent;
    }
    if (fcntl(dst, F_ADD_SEALS, F_SEAL_SHRINK|F_SEAL_GROW|F_SEAL_WRITE|F_SEAL_SEAL)) goto failed;
    snprintf(number, sizeof(number), "%llu", (unsigned long long)epoch);
    char *args[] = {exe, "--worker", number, NULL};
    fexecve(dst, args, environ);
failed:
    close(src);
    if (dst >= 0) close(dst);
    return -ENOEXEC;
}
int pnyx_hw_worker_pin(int pid) {
    if (pid <= 0) return -EINVAL;
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/exe", pid);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -errno;
    if (pnyx_hw_worker_sealed(fd)) return fd;
    close(fd);
    return -EPERM;
}
int pnyx_hw_worker_start(const uint8_t *path, size_t n, int fd, uint64_t epoch, int pin) {
    if (!n || n >= PATH_MAX || path[0] != '/' || memchr(path, 0, n)) return -EINVAL;
    char exe[PATH_MAX], number[32];
    memcpy(exe, path, n);
    exe[n] = 0;
    snprintf(number, sizeof(number), "%llu", (unsigned long long)epoch);
    char *args[] = {"pnyx", "--worker-load", number, exe, NULL};
    posix_spawn_file_actions_t actions;
    int err = posix_spawn_file_actions_init(&actions);
    if (err) return -err;
    pid_t pid = 0;
    int saved = pin < 0 ? -1 : fcntl(pin, F_DUPFD_CLOEXEC, 5);
    if (pin >= 0 && saved < 0) err = errno;
    if (!err) err = posix_spawn_file_actions_adddup2(&actions, fd, 3);
    if (!err && saved >= 0) {
        err = posix_spawn_file_actions_adddup2(&actions, saved, 4);
        args[1] = "--worker-pinned";
        args[3] = NULL;
    }
    if (!err) err = posix_spawn_file_actions_addclosefrom_np(&actions, saved >= 0 ? 5 : 4);
    if (!err) err = posix_spawn(&pid, saved >= 0 ? "/proc/self/fd/4" : "/proc/self/exe", &actions, NULL, args, environ);
    if (saved >= 0) close(saved);
    posix_spawn_file_actions_destroy(&actions);
    return err ? -err : pid;
}

/* Worker process only: retain the packet and borrowed rights until writable. */
bool pnyx_hw_worker_writable(int fd) {
    struct pollfd p = { .fd = fd, .events = POLLOUT };
    int n;
    do { n = poll(&p, 1, -1); } while (n < 0 && errno == EINTR);
    return n == 1 && (p.revents & POLLOUT) != 0;
}
