#ifndef BLEED_HW_ABI_H
#define BLEED_HW_ABI_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct HwGpuC {
    uint32_t domain;
    uint32_t bus;
    uint32_t dev;
    uint32_t func;
    uint32_t primary_major;
    uint32_t primary_minor;
    uint32_t render_major;
    uint32_t render_minor;
    uint32_t path_len;
} HwGpuC;
_Static_assert(sizeof(HwGpuC) == 36, "HwGpuC: size");
_Static_assert(_Alignof(HwGpuC) == 4, "HwGpuC: align");
_Static_assert(offsetof(HwGpuC, domain) == 0, "HwGpuC.domain: offset");
_Static_assert(offsetof(HwGpuC, bus) == 4, "HwGpuC.bus: offset");
_Static_assert(offsetof(HwGpuC, dev) == 8, "HwGpuC.dev: offset");
_Static_assert(offsetof(HwGpuC, func) == 12, "HwGpuC.func: offset");
_Static_assert(offsetof(HwGpuC, primary_major) == 16, "HwGpuC.primary_major: offset");
_Static_assert(offsetof(HwGpuC, primary_minor) == 20, "HwGpuC.primary_minor: offset");
_Static_assert(offsetof(HwGpuC, render_major) == 24, "HwGpuC.render_major: offset");
_Static_assert(offsetof(HwGpuC, render_minor) == 28, "HwGpuC.render_minor: offset");
_Static_assert(offsetof(HwGpuC, path_len) == 32, "HwGpuC.path_len: offset");

typedef struct HwConnectorC {
    uint32_t connector_id;
    uint32_t crtc_id;
    uint32_t primary_plane_id;
    uint32_t cursor_plane_id;
    uint32_t connected;
    uint32_t name_at;
    uint32_t name_len;
    uint32_t edid_len;
    uint32_t mode_at;
    uint32_t mode_count;
    uint32_t mod_at;
    uint32_t mod_count;
} HwConnectorC;
_Static_assert(sizeof(HwConnectorC) == 48, "HwConnectorC: size");
_Static_assert(_Alignof(HwConnectorC) == 4, "HwConnectorC: align");
_Static_assert(offsetof(HwConnectorC, connector_id) == 0, "HwConnectorC.connector_id: offset");
_Static_assert(offsetof(HwConnectorC, crtc_id) == 4, "HwConnectorC.crtc_id: offset");
_Static_assert(offsetof(HwConnectorC, primary_plane_id) == 8, "HwConnectorC.primary_plane_id: offset");
_Static_assert(offsetof(HwConnectorC, cursor_plane_id) == 12, "HwConnectorC.cursor_plane_id: offset");
_Static_assert(offsetof(HwConnectorC, connected) == 16, "HwConnectorC.connected: offset");
_Static_assert(offsetof(HwConnectorC, name_at) == 20, "HwConnectorC.name_at: offset");
_Static_assert(offsetof(HwConnectorC, name_len) == 24, "HwConnectorC.name_len: offset");
_Static_assert(offsetof(HwConnectorC, edid_len) == 28, "HwConnectorC.edid_len: offset");
_Static_assert(offsetof(HwConnectorC, mode_at) == 32, "HwConnectorC.mode_at: offset");
_Static_assert(offsetof(HwConnectorC, mode_count) == 36, "HwConnectorC.mode_count: offset");
_Static_assert(offsetof(HwConnectorC, mod_at) == 40, "HwConnectorC.mod_at: offset");
_Static_assert(offsetof(HwConnectorC, mod_count) == 44, "HwConnectorC.mod_count: offset");

typedef struct HwModeC {
    uint32_t width;
    uint32_t height;
    uint32_t refresh_mhz;
    uint32_t preferred;
} HwModeC;
_Static_assert(sizeof(HwModeC) == 16, "HwModeC: size");
_Static_assert(_Alignof(HwModeC) == 4, "HwModeC: align");
_Static_assert(offsetof(HwModeC, width) == 0, "HwModeC.width: offset");
_Static_assert(offsetof(HwModeC, height) == 4, "HwModeC.height: offset");
_Static_assert(offsetof(HwModeC, refresh_mhz) == 8, "HwModeC.refresh_mhz: offset");
_Static_assert(offsetof(HwModeC, preferred) == 12, "HwModeC.preferred: offset");

typedef struct HwInputEventC {
    uint64_t device;
    uint64_t time_us;
    double x;
    double y;
    double scale;
    double rotation;
    uint32_t kind;
    uint32_t detail;
    uint32_t pressed;
} HwInputEventC;
_Static_assert(sizeof(HwInputEventC) == 64, "HwInputEventC: size");
_Static_assert(_Alignof(HwInputEventC) == 8, "HwInputEventC: align");
_Static_assert(offsetof(HwInputEventC, device) == 0, "HwInputEventC.device: offset");
_Static_assert(offsetof(HwInputEventC, time_us) == 8, "HwInputEventC.time_us: offset");
_Static_assert(offsetof(HwInputEventC, x) == 16, "HwInputEventC.x: offset");
_Static_assert(offsetof(HwInputEventC, y) == 24, "HwInputEventC.y: offset");
_Static_assert(offsetof(HwInputEventC, scale) == 32, "HwInputEventC.scale: offset");
_Static_assert(offsetof(HwInputEventC, rotation) == 40, "HwInputEventC.rotation: offset");
_Static_assert(offsetof(HwInputEventC, kind) == 48, "HwInputEventC.kind: offset");
_Static_assert(offsetof(HwInputEventC, detail) == 52, "HwInputEventC.detail: offset");
_Static_assert(offsetof(HwInputEventC, pressed) == 56, "HwInputEventC.pressed: offset");

typedef struct HwColorC {
    uint64_t bt2020_rgb_enum;
    uint32_t hdr_capable;
    uint32_t bt2020_capable;
    uint32_t pq_capable;
    uint32_t hlg_capable;
    uint32_t edid_max_nits;
    uint32_t edid_min_nits_x10000;
    uint32_t vrr_capable;
    uint32_t gamma_lut_size;
    uint32_t has_hdr_metadata;
    uint32_t has_colorspace;
    uint32_t has_max_bpc;
    uint32_t has_vrr_enabled;
    uint32_t edid_bpc;
} HwColorC;
_Static_assert(sizeof(HwColorC) == 64, "HwColorC: size");
_Static_assert(_Alignof(HwColorC) == 8, "HwColorC: align");
_Static_assert(offsetof(HwColorC, bt2020_rgb_enum) == 0, "HwColorC.bt2020_rgb_enum: offset");
_Static_assert(offsetof(HwColorC, hdr_capable) == 8, "HwColorC.hdr_capable: offset");
_Static_assert(offsetof(HwColorC, bt2020_capable) == 12, "HwColorC.bt2020_capable: offset");
_Static_assert(offsetof(HwColorC, pq_capable) == 16, "HwColorC.pq_capable: offset");
_Static_assert(offsetof(HwColorC, hlg_capable) == 20, "HwColorC.hlg_capable: offset");
_Static_assert(offsetof(HwColorC, edid_max_nits) == 24, "HwColorC.edid_max_nits: offset");
_Static_assert(offsetof(HwColorC, edid_min_nits_x10000) == 28, "HwColorC.edid_min_nits_x10000: offset");
_Static_assert(offsetof(HwColorC, vrr_capable) == 32, "HwColorC.vrr_capable: offset");
_Static_assert(offsetof(HwColorC, gamma_lut_size) == 36, "HwColorC.gamma_lut_size: offset");
_Static_assert(offsetof(HwColorC, has_hdr_metadata) == 40, "HwColorC.has_hdr_metadata: offset");
_Static_assert(offsetof(HwColorC, has_colorspace) == 44, "HwColorC.has_colorspace: offset");
_Static_assert(offsetof(HwColorC, has_max_bpc) == 48, "HwColorC.has_max_bpc: offset");
_Static_assert(offsetof(HwColorC, has_vrr_enabled) == 52, "HwColorC.has_vrr_enabled: offset");
_Static_assert(offsetof(HwColorC, edid_bpc) == 56, "HwColorC.edid_bpc: offset");

typedef struct HwAtomicC {
    uint64_t colorspace;
    uint32_t set_colorspace;
    uint32_t set_hdr;
    uint32_t set_vrr;
    uint32_t vrr;
    uint32_t max_bpc;
    uint32_t test_only;
    uint32_t clear_hdr;
    uint32_t eotf;
    uint16_t rx;
    uint16_t ry;
    uint16_t gx;
    uint16_t gy;
    uint16_t bx;
    uint16_t by;
    uint16_t wx;
    uint16_t wy;
    uint16_t max_luminance;
    uint16_t min_luminance;
    uint16_t max_cll;
    uint16_t max_fall;
} HwAtomicC;
_Static_assert(sizeof(HwAtomicC) == 64, "HwAtomicC: size");
_Static_assert(_Alignof(HwAtomicC) == 8, "HwAtomicC: align");
_Static_assert(offsetof(HwAtomicC, colorspace) == 0, "HwAtomicC.colorspace: offset");
_Static_assert(offsetof(HwAtomicC, set_colorspace) == 8, "HwAtomicC.set_colorspace: offset");
_Static_assert(offsetof(HwAtomicC, set_hdr) == 12, "HwAtomicC.set_hdr: offset");
_Static_assert(offsetof(HwAtomicC, set_vrr) == 16, "HwAtomicC.set_vrr: offset");
_Static_assert(offsetof(HwAtomicC, vrr) == 20, "HwAtomicC.vrr: offset");
_Static_assert(offsetof(HwAtomicC, max_bpc) == 24, "HwAtomicC.max_bpc: offset");
_Static_assert(offsetof(HwAtomicC, test_only) == 28, "HwAtomicC.test_only: offset");
_Static_assert(offsetof(HwAtomicC, clear_hdr) == 32, "HwAtomicC.clear_hdr: offset");
_Static_assert(offsetof(HwAtomicC, eotf) == 36, "HwAtomicC.eotf: offset");
_Static_assert(offsetof(HwAtomicC, rx) == 40, "HwAtomicC.rx: offset");
_Static_assert(offsetof(HwAtomicC, ry) == 42, "HwAtomicC.ry: offset");
_Static_assert(offsetof(HwAtomicC, gx) == 44, "HwAtomicC.gx: offset");
_Static_assert(offsetof(HwAtomicC, gy) == 46, "HwAtomicC.gy: offset");
_Static_assert(offsetof(HwAtomicC, bx) == 48, "HwAtomicC.bx: offset");
_Static_assert(offsetof(HwAtomicC, by) == 50, "HwAtomicC.by: offset");
_Static_assert(offsetof(HwAtomicC, wx) == 52, "HwAtomicC.wx: offset");
_Static_assert(offsetof(HwAtomicC, wy) == 54, "HwAtomicC.wy: offset");
_Static_assert(offsetof(HwAtomicC, max_luminance) == 56, "HwAtomicC.max_luminance: offset");
_Static_assert(offsetof(HwAtomicC, min_luminance) == 58, "HwAtomicC.min_luminance: offset");
_Static_assert(offsetof(HwAtomicC, max_cll) == 60, "HwAtomicC.max_cll: offset");
_Static_assert(offsetof(HwAtomicC, max_fall) == 62, "HwAtomicC.max_fall: offset");

typedef struct GammaLutEntry {
    uint16_t red;
    uint16_t green;
    uint16_t blue;
} GammaLutEntry;
_Static_assert(sizeof(GammaLutEntry) == 6, "GammaLutEntry: size");
_Static_assert(_Alignof(GammaLutEntry) == 2, "GammaLutEntry: align");
_Static_assert(offsetof(GammaLutEntry, red) == 0, "GammaLutEntry.red: offset");
_Static_assert(offsetof(GammaLutEntry, green) == 2, "GammaLutEntry.green: offset");
_Static_assert(offsetof(GammaLutEntry, blue) == 4, "GammaLutEntry.blue: offset");

#endif
