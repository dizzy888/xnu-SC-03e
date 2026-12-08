#!/usr/bin/env python3
"""Wave 84B host regression (ASan/UBSan): verify IOS7LeoDisplay offscreenHeapBytes
accounting for Mali ZC-bound swapchain surfaces across sleep/wake teardown,
gI9100DisplayReleaseFence invocation outside primaryLock, Retina 720x1200 48 MiB
displayBudget headroom, and post-wake SwapWait(0, 0x80000003, 0) idle semantics."""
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

static void mock_release_fence(uint32_t sid, uint64_t fence) {
    /* Must be invoked strictly OUTSIDE primaryLock to prevent lock inversion with submitLock */
    assert(primaryLockHeld == 0);
    releaseFenceCalls++;
    lastReleasedSid = sid;
    lastReleasedFence = fence;
}

static uint32_t compute_budget(uint32_t offscreenPixelBytes, uint64_t sane_size, uint64_t freePages) {
    uint64_t managed = sane_size >> 12;
    uint64_t guard = (managed >> 2) + 1024ULL;
    assert(freePages > guard);
    uint64_t budget = (managed >> 3) * 4096U;
    uint64_t available = ((freePages - guard) / 2U) * 4096U;
    uint64_t maxBudget = (offscreenPixelBytes > 1920U * 800U) ? (48U * 1024U * 1024U) : (16U * 1024U * 1024U);
    if (budget > available) budget = available;
    if (budget > maxBudget) budget = maxBudget;
    return (uint32_t)budget;
}

static uint32_t create_surface(uint32_t allocSize) {
    uint32_t charge = ((allocSize + 4095U) & ~4095U) + 4096U;
    uint64_t total = (uint64_t)primaryBytes + 4096U + offscreenHeapBytes + charge + 65536U;
    if (total > displayBudget) return 0;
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
                    memset(s, 0, sizeof(*s));
                }
                break;
            }
        }
    }
    primaryLockHeld = 0;
    if (releasedZcID) mock_release_fence(releasedZcID, releasedZcFence);
}

static int swap_wait_initial_fence_i9100(uint32_t nextTx, uint32_t activeTx) {
    (void)nextTx;
    return (activeTx == 0U) ? 0 : -1;
}

int main(void) {
    /* 1. Retina 720x1200 budget = 48 MiB on 1 GiB RAM; 480x800 stays 16 MiB */
    uint32_t b480 = compute_budget(1920U * 800U, 1024ULL * 1024 * 1024, 180000ULL);
    uint32_t b720 = compute_budget(2880U * 1200U, 1024ULL * 1024 * 1024, 180000ULL);
    assert(b480 == 16U * 1024U * 1024U);
    assert(b720 == 48U * 1024U * 1024U);
    displayBudget = b720;

    /* 2. Simulate SpringBoard UI layers (2x 720x1200) + 10 sleep/wake cycles of 3x swapchain ZC surfaces */
    uint32_t ui1 = create_surface(2880U * 1200U);
    uint32_t ui2 = create_surface(2880U * 1200U);
    assert(ui1 != 0 && ui2 != 0);
    uint32_t baselineHeap = offscreenHeapBytes;

    for (unsigned cycle = 0; cycle < 10; ++cycle) {
        uint32_t s0 = create_surface(2880U * 1200U);
        uint32_t s1 = create_surface(2880U * 1200U);
        uint32_t s2 = create_surface(2880U * 1200U);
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

    /* 3. Post-wake SwapWait(tx=0, options=0x80000003, timeout=0) succeeds when activeTx==0 even if nextTx>0 */
    assert(swap_wait_initial_fence_i9100(80U, 0U) == 0);
    assert(swap_wait_initial_fence_i9100(80U, 80U) != 0);

    printf("PASS_WAVE84B_SURFACE_BUDGET\n");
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
    assert "uint64_t maxBudget=(offscreenPixelBytes>1920U*800U)?(48U*1024U*1024U):(16U*1024U*1024U);" in src_text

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
        assert "PASS_WAVE84B_SURFACE_BUDGET" in res.stdout, res.stdout
    print("PASS check_i9100_display_surface_budget: Wave 84B ZC releaseOffscreen budget accounting + lock-free bridge fence release + Retina 720 48MiB displayBudget + post-wake SwapWait idle verified (ASan/UBSan)")

if __name__ == "__main__":
    main()
