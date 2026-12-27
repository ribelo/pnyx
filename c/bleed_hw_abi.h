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

#endif
