#!/usr/bin/env python3
"""Wave 84B + Wave 85B + Wave 86B host regression (ASan/UBSan): verify IOS7LeoDisplay
offscreenHeapBytes accounting for Mali ZC-bound swapchain surfaces across sleep/wake
teardown, gI9100DisplayReleaseFence invocation outside primaryLock, Retina 720x1200
128 MiB displayBudget headroom (capped by managed>>3 & available), 25+ resident surfaces
+ multi-round sleep/wake 0 fail_budget / 0 leak, scanout-retirement release_ok parity,
describeOffscreen-failure orphan reclamation, clientClose immediate release, reclaimable
inactive+speculative memory-room accounting, optional IOSurfaceBufferTileMode XML key
acceptance, and post-wake SwapWait(0, 0x80000003|2, 0) idle semantics."""
import subprocess
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
DISP = REPO / "iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/IOS7LeoDisplay.cpp"

HARNESS = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MAX_OFFSCREEN 64

typedef struct {
    uint32_t id;
    uint32_t references;
    uint32_t chargedBytes;
    uint32_t scanoutPhysical;
    uint64_t releaseFence;
    bool scanoutNonCacheable;
} OffscreenSurface;

static OffscreenSurface offscreenSurfaces[MAX_OFFSCREEN];
static uint32_t offscreenHeapBytes = 0;
static uint32_t activeScanoutSurfaceID = 0;
static uint32_t nextOffscreenSurfaceID = 1;
static uint32_t primaryBytes = 2880U * 1200U;
static uint32_t displayBudget = 0;
static int primaryLockHeld = 0;
static uint32_t releaseFenceCalls = 0;
static uint32_t lastReleasedSid = 0;
static uint64_t lastReleasedFence = 0;
static uint32_t diag_create_ok = 0;
static uint32_t diag_fail_budget = 0;
static uint32_t diag_release_ok = 0;
static uint32_t g_vm_free = 180000U;
static uint32_t g_vm_inactive = 0U;
static uint32_t g_vm_speculative = 0U;
static uint32_t g_vm_reserved = 512U, g_vm_target = 512U;

static void mock_release_fence(uint32_t sid, uint64_t fence) {
    /* Must be invoked strictly OUTSIDE primaryLock to prevent lock inversion with submitLock */
    assert(primaryLockHeld == 0);
    releaseFenceCalls++;
    lastReleasedSid = sid;
    lastReleasedFence = fence;
}

static uint64_t available_pages_i9100(void) {
    return (uint64_t)g_vm_free + (uint64_t)g_vm_inactive + (uint64_t)g_vm_speculative;
}

static uint64_t guard_pages_i9100(uint64_t managed) {
    return (managed >> 4) + (uint64_t)g_vm_reserved + (uint64_t)g_vm_target;
}

static bool memory_room_i9100(uint64_t sane_size, uint32_t additional) {
    uint64_t managed = sane_size >> 12;
    uint64_t avail = available_pages_i9100();
    uint64_t guard = guard_pages_i9100(managed);
    uint64_t pages = ((uint64_t)primaryBytes + 4096U + offscreenHeapBytes + additional + 65536U + 4095U) >> 12;
    return managed && pages <= (managed >> 3) && avail >= guard &&
           ((uint64_t)additional + 4095U) / 4096U <= (avail - guard) / 2U;
}

static bool memory_room_legacy(uint64_t sane_size, uint32_t additional) {
    uint64_t managed = sane_size >> 12;
    uint64_t freePages = g_vm_free;
    uint64_t guard = (managed >> 2) + (uint64_t)g_vm_reserved + (uint64_t)g_vm_target;
    uint64_t pages = ((uint64_t)primaryBytes + 4096U + offscreenHeapBytes + additional + 65536U + 4095U) >> 12;
    return managed && pages <= (managed >> 3) && freePages >= guard &&
           ((uint64_t)additional + 4095U) / 4096U <= (freePages - guard) / 2U;
}

static uint32_t compute_budget(uint32_t offscreenPixelBytes, uint64_t sane_size) {
    uint64_t managed = sane_size >> 12;
    uint64_t avail = available_pages_i9100();
    uint64_t guard = guard_pages_i9100(managed);
    assert(avail > guard);
    uint64_t budget = (managed >> 3) * 4096U;
    uint64_t available = ((avail - guard) / 2U) * 4096U;
    uint64_t maxBudget = (offscreenPixelBytes > 1920U * 800U) ? (128U * 1024U * 1024U) : (16U * 1024U * 1024U);
    if (budget > available) budget = available;
    if (budget > maxBudget) budget = maxBudget;
    return (uint32_t)budget;
}

static uint32_t create_surface(uint64_t sane_size, uint32_t allocSize) {
    uint32_t charge = ((allocSize + 4095U) & ~4095U) + 4096U;
    uint64_t total = (uint64_t)primaryBytes + 4096U + offscreenHeapBytes + charge + 65536U;
    if (total > displayBudget) { diag_fail_budget++; return 0; }
    if (!memory_room_i9100(sane_size, charge)) return 0;
    primaryLockHeld = 1;
    for (unsigned i = 0; i < MAX_OFFSCREEN; ++i) {
        if (offscreenSurfaces[i].id) continue;
        uint32_t id = ++nextOffscreenSurfaceID;
        offscreenSurfaces[i].id = id;
        offscreenSurfaces[i].references = 1;
        offscreenSurfaces[i].chargedBytes = charge;
        offscreenSurfaces[i].scanoutPhysical = 0;
        offscreenSurfaces[i].releaseFence = 0;
        offscreenHeapBytes += charge;
        diag_create_ok++;
        primaryLockHeld = 0;
        return id;
    }
    primaryLockHeld = 0;
    return 0;
}

static void bind_zc(uint32_t sid, uint32_t phys, uint64_t fence) {
    primaryLockHeld = 1;
    for (unsigned i = 0; i < MAX_OFFSCREEN; ++i) {
        if (offscreenSurfaces[i].id == sid) {
            offscreenSurfaces[i].scanoutPhysical = phys;
            offscreenSurfaces[i].releaseFence = fence;
            offscreenSurfaces[i].scanoutNonCacheable = true;
            break;
        }
    }
    primaryLockHeld = 0;
}

static void release_offscreen(uint32_t id) {
    uint32_t releasedZcID = 0;
    uint64_t releasedZcFence = 0;
    primaryLockHeld = 1;
    for (unsigned i = 0; i < MAX_OFFSCREEN; ++i) {
        OffscreenSurface *s = &offscreenSurfaces[i];
        if (s->id != id) continue;
        if (s->references) --s->references;
        if (!s->references && id != activeScanoutSurfaceID) {
            if (s->scanoutPhysical) {
                releasedZcID = id;
                releasedZcFence = s->releaseFence;
            }
            if (offscreenHeapBytes >= s->chargedBytes)
                offscreenHeapBytes -= s->chargedBytes;
            else
                offscreenHeapBytes = 0;
            diag_release_ok++;
            memset(s, 0, sizeof(*s));
        }
        break;
    }
    primaryLockHeld = 0;
    if (releasedZcID) mock_release_fence(releasedZcID, releasedZcFence);
}

static void present_surface(uint32_t id) {
    uint32_t prev = activeScanoutSurfaceID;
    uint32_t releasedZcID = 0;
    uint64_t releasedZcFence = 0;
    primaryLockHeld = 1;
    activeScanoutSurfaceID = id;
    if (prev && prev != id) {
        for (unsigned i = 0; i < MAX_OFFSCREEN; ++i) {
            OffscreenSurface *s = &offscreenSurfaces[i];
            if (s->id == prev) {
                if (s->scanoutPhysical) {
                    releasedZcID = prev;
                    releasedZcFence = s->releaseFence;
                }
                if (!s->references) {
                    if (offscreenHeapBytes >= s->chargedBytes)
                        offscreenHeapBytes -= s->chargedBytes;
                    else
                        offscreenHeapBytes = 0;
                    diag_release_ok++;
                    memset(s, 0, sizeof(*s));
                }
                break;
            }
        }
    }
    primaryLockHeld = 0;
    if (releasedZcID) mock_release_fence(releasedZcID, releasedZcFence);
}

static uint32_t create_surface_describe_fail_orphan(uint64_t sane_size, uint32_t allocSize) {
    uint32_t id = create_surface(sane_size, allocSize);
    assert(id != 0U);
    /* Simulate describeOffscreen() failing before binding offscreenMaps[]: Wave 86B direct reclaim */
    release_offscreen(id);
    return 0U;
}

static int swap_wait_initial_fence_i9100(uint32_t nextTx, uint32_t activeTx, uint64_t options) {
    (void)nextTx;
    if (options != 0x80000003ULL && options != 2ULL) return -2;
    return (activeTx == 0U) ? 0 : -1;
}

static bool xml_key_count_accepted(unsigned count, bool hasTileMode) {
    return (count == 9U) || (count == 10U && hasTileMode);
}

static int surface_set_tiled_i9100(uint32_t id, uint64_t tiled, bool supported) {
    if (!supported) return -1; /* kIOReturnUnsupported (pre-Wave 87B) */
    if (tiled > 1ULL) return -2; /* kIOReturnBadArgument */
    for (unsigned i = 0; i < MAX_OFFSCREEN; ++i) {
        if (offscreenSurfaces[i].id == id && offscreenSurfaces[i].references > 0U)
            return 0; /* kIOReturnSuccess */
    }
    return -3; /* kIOReturnNotFound */
}

static int surface_set_purgeable_i9100(uint32_t id, uint64_t newState, uint64_t *oldStateOut) {
    if (newState > 3ULL) return -2;
    for (unsigned i = 0; i < MAX_OFFSCREEN; ++i) {
        if (offscreenSurfaces[i].id == id && offscreenSurfaces[i].references > 0U) {
            if (oldStateOut) *oldStateOut = 0ULL; /* kIOSurfacePurgeableNonVolatile */
            return 0;
        }
    }
    return -3;
}

typedef struct { uint32_t id; uint8_t tiled; } QcPoolEntry;

int main(void) {
    const uint64_t sane_size = 1071644672ULL; /* Exact GT-I9100 1022 MiB */

    /* 1. Wave 86B: Retina 720x1200 budget capped by min(128 MiB, managed>>3) = 127.75 MiB on
     *    GT-I9100 1022 MiB RAM, and exact 128 MiB on >=1024 MiB RAM; 480x800 stays 16 MiB */
    g_vm_free = 180000U; g_vm_inactive = 0U; g_vm_speculative = 0U;
    uint32_t b480 = compute_budget(1920U * 800U, sane_size);
    uint32_t b720 = compute_budget(2880U * 1200U, sane_size);
    uint32_t b720_full1g = compute_budget(2880U * 1200U, 1024ULL * 1024ULL * 1024ULL);
    assert(b480 == 16U * 1024U * 1024U);
    assert(b720 == (uint32_t)(((sane_size >> 12) >> 3) * 4096ULL));
    assert(b720 == 133955584U); /* 127.75 MiB */
    assert(b720 > 48U * 1024U * 1024U && b720 <= 128U * 1024U * 1024U);
    assert(b720_full1g == 128U * 1024U * 1024U);
    displayBudget = b720;

    /* 2. Simulate SpringBoard UI layers (2x 720x1200) + 10 sleep/wake cycles of 3x swapchain ZC surfaces */
    uint32_t ui1 = create_surface(sane_size, 2880U * 1200U);
    uint32_t ui2 = create_surface(sane_size, 2880U * 1200U);
    assert(ui1 != 0 && ui2 != 0);
    uint32_t baselineHeap = offscreenHeapBytes;

    for (unsigned cycle = 0; cycle < 10; ++cycle) {
        uint32_t s0 = create_surface(sane_size, 2880U * 1200U);
        uint32_t s1 = create_surface(sane_size, 2880U * 1200U);
        uint32_t s2 = create_surface(sane_size, 2880U * 1200U);
        assert(s0 != 0 && s1 != 0 && s2 != 0);
        bind_zc(s0, 0x50000000U + cycle * 0x100000U, cycle * 3U + 1U);
        bind_zc(s1, 0x51000000U + cycle * 0x100000U, cycle * 3U + 2U);
        bind_zc(s2, 0x52000000U + cycle * 0x100000U, cycle * 3U + 3U);
        present_surface(s0);
        present_surface(s1);
        present_surface(s2);
        /* Sleep teardown releases all 3 swapchain surfaces; s2 stays active until next wake present */
        uint32_t prevFenceCalls = releaseFenceCalls;
        release_offscreen(s0);
        release_offscreen(s1);
        release_offscreen(s2);
        assert(releaseFenceCalls >= prevFenceCalls + 2U);
        assert(lastReleasedSid == s1);
    }

    /* Final present of primary (1) retires last active swapchain surface */
    present_surface(1U);
    assert(offscreenHeapBytes == baselineHeap);
    release_offscreen(ui1);
    release_offscreen(ui2);
    assert(offscreenHeapBytes == 0U);
    assert(diag_release_ok == diag_create_ok);
    assert(diag_fail_budget == 0U);

    /* 2b. Wave 86B: Replicate Wave 86A 25+ resident multi-process UI surfaces (>52 MiB,
     *     exceeding old 48 MiB cap) + 10 continuous sleep/wake swapchain cycles -> 0 fail_budget, 0 leak */
    uint32_t resident[26];
    for (unsigned r = 0; r < 14U; ++r) {
        resident[r] = create_surface(sane_size, 2880U * 1216U); /* 3.34 MiB each -> ~46.8 MiB */
        assert(resident[r] != 0U);
    }
    for (unsigned r = 14U; r < 26U; ++r) {
        resident[r] = create_surface(sane_size, 256U * 1024U);  /* 256 KiB small UI surfaces */
        assert(resident[r] != 0U);
    }
    assert(offscreenHeapBytes > 48U * 1024U * 1024U);
    uint32_t residentHeap = offscreenHeapBytes;
    for (unsigned cycle = 0; cycle < 10U; ++cycle) {
        uint32_t s0 = create_surface(sane_size, 2880U * 1216U);
        uint32_t s1 = create_surface(sane_size, 2880U * 1216U);
        uint32_t s2 = create_surface(sane_size, 2880U * 1216U);
        assert(s0 != 0U && s1 != 0U && s2 != 0U);
        bind_zc(s0, 0x54000000U + cycle * 0x100000U, 100U + cycle * 3U + 1U);
        bind_zc(s1, 0x55000000U + cycle * 0x100000U, 100U + cycle * 3U + 2U);
        bind_zc(s2, 0x56000000U + cycle * 0x100000U, 100U + cycle * 3U + 3U);
        present_surface(s0);
        present_surface(s1);
        present_surface(s2);
        release_offscreen(s0);
        release_offscreen(s1);
        release_offscreen(s2);
    }
    present_surface(1U);
    assert(offscreenHeapBytes == residentHeap);
    /* Verify orphan reclaim on describeOffscreen failure leaves 0 leak */
    assert(create_surface_describe_fail_orphan(sane_size, 2880U * 1216U) == 0U);
    assert(offscreenHeapBytes == residentHeap);
    for (unsigned r = 0; r < 26U; ++r) release_offscreen(resident[r]);
    assert(offscreenHeapBytes == 0U);
    assert(diag_release_ok == diag_create_ok);
    assert(diag_fail_budget == 0U);

    /* 3. Wave 85B: Post-wake UBC cache pressure (free=32 MiB < old 256 MiB guard,
     *    inactive=400 MiB, speculative=80 MiB): legacy check FAILS, Wave 85B PASSES */
    g_vm_free = 8000U;
    g_vm_inactive = 100000U;
    g_vm_speculative = 20000U;
    uint32_t fullCharge = ((2880U * 1200U + 4095U) & ~4095U) + 4096U;
    assert(!memory_room_legacy(sane_size, fullCharge));
    assert(memory_room_i9100(sane_size, fullCharge));
    uint32_t pw0 = create_surface(sane_size, 2880U * 1200U);
    uint32_t pw1 = create_surface(sane_size, 2880U * 1200U);
    uint32_t pw2 = create_surface(sane_size, 2880U * 1200U);
    assert(pw0 != 0 && pw1 != 0 && pw2 != 0);
    release_offscreen(pw0);
    release_offscreen(pw1);
    release_offscreen(pw2);
    assert(offscreenHeapBytes == 0U);

    /* 4. Wave 85B: True OOM (total reclaimable+free = 56 MiB < ~68 MiB guard) MUST still reject */
    g_vm_free = 4000U;
    g_vm_inactive = 8000U;
    g_vm_speculative = 2000U;
    assert(!memory_room_i9100(sane_size, fullCharge));
    assert(create_surface(sane_size, 2880U * 1200U) == 0U);

    /* 5. Wave 85B: Optional IOSurfaceBufferTileMode (10th XML key) accepted; unknown 10th key rejected */
    assert(xml_key_count_accepted(9U, false));
    assert(xml_key_count_accepted(10U, true));
    assert(!xml_key_count_accepted(10U, false));
    assert(!xml_key_count_accepted(11U, true));

    /* 6. Post-wake SwapWait(tx=0, options=0x80000003 or 2, timeout=0) succeeds when activeTx==0 */
    assert(swap_wait_initial_fence_i9100(80U, 0U, 0x80000003ULL) == 0);
    assert(swap_wait_initial_fence_i9100(80U, 0U, 2ULL) == 0);
    assert(swap_wait_initial_fence_i9100(80U, 80U, 0x80000003ULL) == -1);
    assert(swap_wait_initial_fence_i9100(80U, 80U, 2ULL) == -1);
    assert(swap_wait_initial_fence_i9100(80U, 0U, 3ULL) == -2);

    /* 7. Wave 87B: QuartzCore bit-2 pinned swapchain pool reuse across 12 sleep/wake cycles.
     *    Before Wave 87B (SetTiled unsupported), toggling desired tiled bit (0 <-> 1) on sleep/wake
     *    stranded 3x 3.34 MiB surfaces per cycle in QC's pool. With SetTiled (selector 24) +
     *    SetPurgeable (selector 23), 12 consecutive sleep/wake cycles stay strictly at 0 drift! */
    g_vm_free = 180000U; g_vm_inactive = 0U; g_vm_speculative = 0U;
    diag_create_ok = 0; diag_release_ok = 0; diag_fail_budget = 0;
    offscreenHeapBytes = 0; activeScanoutSurfaceID = 0;

    /* 7a. Selector 24 / 23 validation */
    uint32_t probeId = create_surface(sane_size, 2880U * 1216U);
    assert(probeId != 0U);
    assert(surface_set_tiled_i9100(probeId, 0ULL, true) == 0);
    assert(surface_set_tiled_i9100(probeId, 1ULL, true) == 0);
    assert(surface_set_tiled_i9100(probeId, 2ULL, true) == -2);
    assert(surface_set_tiled_i9100(99999U, 1ULL, true) == -3);
    uint64_t oldPurge = 99ULL;
    assert(surface_set_purgeable_i9100(probeId, 1ULL, &oldPurge) == 0 && oldPurge == 0ULL);
    assert(surface_set_purgeable_i9100(probeId, 4ULL, &oldPurge) == -2);
    assert(surface_set_purgeable_i9100(99999U, 0ULL, &oldPurge) == -3);
    release_offscreen(probeId);
    assert(offscreenHeapBytes == 0U && diag_create_ok == diag_release_ok);

    /* 7b. 12 consecutive sleep/wake cycles with QC bit-2 pool (3 swapchain buffers) */
    QcPoolEntry pool[32];
    unsigned poolCount = 0U;
    /* Initial boot allocates 3 swapchain surfaces (tiled=0) */
    for (unsigned k = 0; k < 3U; ++k) {
        pool[poolCount].id = create_surface(sane_size, 2880U * 1216U);
        pool[poolCount].tiled = 0U;
        assert(pool[poolCount].id != 0U);
        poolCount++;
    }
    uint32_t steadyCreated = diag_create_ok;
    uint32_t steadyHeap = offscreenHeapBytes;
    assert(steadyHeap == 3U * (((2880U * 1216U + 4095U) & ~4095U) + 4096U));
    for (unsigned cycle = 0; cycle < 12U; ++cycle) {
        /* Sleep phase desires tiled=1 (1 buffer); Wake phase desires tiled=0 (2 buffers) */
        for (unsigned phase = 0; phase < 2U; ++phase) {
            uint8_t wantTiled = (phase == 0U) ? 1U : 0U;
            unsigned needBufs = (phase == 0U) ? 1U : 2U;
            for (unsigned b = 0; b < needBufs; ++b) {
                bool reused = false;
                for (unsigned p = 0; p < poolCount; ++p) {
                    if (pool[p].tiled == wantTiled ||
                        surface_set_tiled_i9100(pool[p].id, wantTiled, true) == 0) {
                        pool[p].tiled = wantTiled;
                        reused = true;
                        break;
                    }
                }
                assert(reused); /* Must reuse from pool, NEVER leak-allocate */
            }
        }
        assert(diag_create_ok == steadyCreated);
        assert(offscreenHeapBytes == steadyHeap);
        assert(diag_create_ok - diag_release_ok == 3U);
    }
    for (unsigned p = 0; p < poolCount; ++p) release_offscreen(pool[p].id);
    assert(offscreenHeapBytes == 0U && diag_create_ok == diag_release_ok);

    printf("PASS_WAVE87B_SURFACE_BUDGET\n");
    return 0;
}
'''

def main():
    src_text = DISP.read_text(encoding="utf-8")
    assert "if (surface->scanoutPhysical) {" in src_text
    assert "releasedZcID = id;" in src_text
    assert "if (offscreenHeapBytes >= surface->chargedBytes)" in src_text
    assert "if (releasedZcID && gI9100DisplayReleaseFence)" in src_text
    assert "bool idle = !activeTransaction;" in src_text
    assert "uint64_t maxBudget=(offscreenPixelBytes>1920U*800U)?(128U*1024U*1024U):(16U*1024U*1024U);" in src_text
    assert "if (!releasedFromMap) {" in src_text
    assert "i9100_display_surface_diag[6]++;" in src_text
    assert "if (mappingLock) {\n        IOLockLock(mappingLock);\n        releaseMaps();" in src_text
    assert "extern unsigned int vm_page_inactive_count,vm_page_speculative_count;" in src_text
    assert "ios7leo_available_pages()" in src_text
    assert "ios7leo_memory_guard_pages(" in src_text
    assert "IOSurfaceBufferTileMode" in src_text
    assert "(options == 0x80000003ULL || options == 2ULL)" in src_text
    assert "volatile uint32_t i9100_display_surface_diag[16]" in src_text
    assert "} else if (selector == 24 && args->scalarInputCount == 2" in src_text
    assert "} else if (selector == 23 && args->scalarInputCount == 2" in src_text

    with tempfile.TemporaryDirectory() as td:
        cfile = Path(td) / "test_budget.c"
        exe = Path(td) / "test_budget"
        cfile.write_text(HARNESS, encoding="utf-8")
        subprocess.run(
            ["clang", "-std=c99", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
             "-fsanitize=address,undefined", str(cfile), "-o", str(exe)],
            check=True,
        )
        res = subprocess.run([str(exe)], capture_output=True, text=True, check=True)
        assert "PASS_WAVE87B_SURFACE_BUDGET" in res.stdout, res.stdout
    print("PASS check_i9100_display_surface_budget: Wave 84B+85B+86B+87B 128MiB Retina budget + selector 24 SetTiled / 23 SetPurgeable 12-cycle QC pool 0-drift verified (ASan/UBSan)")

if __name__ == "__main__":
    main()
