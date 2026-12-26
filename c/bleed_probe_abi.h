#ifndef BLEED_PROBE_ABI_H
#define BLEED_PROBE_ABI_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct ProbeReport {
    uint32_t vulkan_api_version;
    int32_t drm_available;
    uint32_t udev_ok;
    uint32_t xkb_ok;
    uint32_t linked_mask;
} ProbeReport;
_Static_assert(sizeof(ProbeReport) == 20, "ProbeReport: size");
_Static_assert(_Alignof(ProbeReport) == 4, "ProbeReport: align");
_Static_assert(offsetof(ProbeReport, vulkan_api_version) == 0, "ProbeReport.vulkan_api_version: offset");
_Static_assert(offsetof(ProbeReport, drm_available) == 4, "ProbeReport.drm_available: offset");
_Static_assert(offsetof(ProbeReport, udev_ok) == 8, "ProbeReport.udev_ok: offset");
_Static_assert(offsetof(ProbeReport, xkb_ok) == 12, "ProbeReport.xkb_ok: offset");
_Static_assert(offsetof(ProbeReport, linked_mask) == 16, "ProbeReport.linked_mask: offset");

#endif
