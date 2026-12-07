/* SPDX-License-Identifier: BSD-2-Clause
 *
 * Wave 40A: iOS 6 IOMobileFramebuffer SwapEnd (0xD8 wire format) layer resolver.
 * Pure freestanding C99 so both IOS7LeoDisplay.cpp and host unit tests execute
 * the exact same validation & blank/no-op commit rules.
 */
#ifndef IOS7_I9100_SWAPMETA_H
#define IOS7_I9100_SWAPMETA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    I9100_SWAPMETA_INVALID = 0,
    I9100_SWAPMETA_PRESENT = 1,
    I9100_SWAPMETA_NOOP    = 2
};

/* Resolve iOS 6 0xD8 client-object SwapEnd slice:
 *   words[0]    = transaction (obj+0x10)
 *   words[1..3] = layer 0..2 IOSurfaceID refs (obj+0x14 + layer*4)
 *   words[46]   = layer-enable bitmask (obj+0xc8, bits 0..2)
 *   words[47]   = flags mask (obj+0xcc)
 *
 * Returns:
 *   I9100_SWAPMETA_PRESENT: enabled layer carries non-zero surface in *out_surface.
 *   I9100_SWAPMETA_NOOP:    valid blank/idle layer commit (e.g. words[46]=1, words[1]=0
 *                           during lock->home transition); caller retains active scanout
 *                           and completes transaction with kIOReturnSuccess instead of
 *                           returning kIOReturnUnsupported (0xe00002c7).
 *                           Bit 31 (0x80000000, e.g. words[46]=0x80000007 on display
 *                           blank/cancel-all-layers) is a valid iOS 6 control flag.
 *   I9100_SWAPMETA_INVALID: unsupported layer mask bits outside 0x80000007.
 */
static inline int i9100_swapmeta_resolve_ios6(const uint32_t *words,
                                              uint32_t *out_surface,
                                              uint32_t *out_mismatch)
{
    uint32_t mask;
    if (!words) {
        if (out_surface) *out_surface = 0U;
        if (out_mismatch) *out_mismatch = 0xffffffffU;
        return I9100_SWAPMETA_INVALID;
    }
    mask = words[46];
    if ((mask & ~0x80000007U) != 0U) {
        if (out_surface) *out_surface = 0U;
        if (out_mismatch) *out_mismatch = mask;
        return I9100_SWAPMETA_INVALID;
    }
    for (unsigned layer = 0U; layer < 3U; ++layer) {
        if ((mask & (1U << layer)) && words[1U + layer] != 0U) {
            if (out_surface) *out_surface = words[1U + layer];
            if (out_mismatch) *out_mismatch = 0xffffffffU;
            return I9100_SWAPMETA_PRESENT;
        }
    }
    if (out_surface) *out_surface = 0U;
    if (out_mismatch) *out_mismatch = 0xffffffffU;
    return I9100_SWAPMETA_NOOP;
}

#ifdef __cplusplus
}
#endif

#endif /* IOS7_I9100_SWAPMETA_H */
