// Link and ABI proof for the hardware leaf libraries. See ffi_probe.blood.
#include <stddef.h>
#include <stdint.h>

#include <gbm.h>
#include <libinput.h>
#include <libseat.h>
#include <libudev.h>
#include <vulkan/vulkan.h>
#include <xf86drm.h>
#include <xkbcommon/xkbcommon.h>

#include "bleed_probe_abi.h"

enum {
    PROBE_VULKAN = 1u << 0,
    PROBE_DRM = 1u << 1,
    PROBE_GBM = 1u << 2,
    PROBE_SEAT = 1u << 3,
    PROBE_INPUT = 1u << 4,
    PROBE_UDEV = 1u << 5,
    PROBE_XKBCOMMON = 1u << 6,
};

int32_t bleed_probe_run(ProbeReport *out);

int32_t bleed_probe_run(ProbeReport *out) {
    if (out == NULL) return -1;
    *out = (ProbeReport){0};

    uint32_t version = 0;
    if (vkEnumerateInstanceVersion(&version) == VK_SUCCESS) {
        out->vulkan_api_version = version;
        out->linked_mask |= PROBE_VULKAN;
    }

    out->drm_available = drmAvailable();
    out->linked_mask |= PROBE_DRM;

    // volatile: a plain `symbol != NULL` folds to true and drops the reference to the library.
    void *volatile gbm_symbol = (void *)gbm_create_device;
    if (gbm_symbol != NULL) out->linked_mask |= PROBE_GBM;

    void *volatile seat_symbol = (void *)libseat_open_seat;
    if (seat_symbol != NULL) {
        libseat_set_log_level(LIBSEAT_LOG_LEVEL_ERROR);
        out->linked_mask |= PROBE_SEAT;
    }

    void *volatile input_symbol = (void *)libinput_udev_create_context;
    if (input_symbol != NULL) out->linked_mask |= PROBE_INPUT;

    struct udev *udev = udev_new();
    if (udev != NULL) {
        udev_unref(udev);
        out->udev_ok = 1;
        out->linked_mask |= PROBE_UDEV;
    }

    struct xkb_context *xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (xkb != NULL) {
        xkb_context_unref(xkb);
        out->xkb_ok = 1;
        out->linked_mask |= PROBE_XKBCOMMON;
    }
    return 0;
}
