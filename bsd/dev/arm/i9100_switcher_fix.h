/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_SWITCHER_FIX_H
#define I9100_SWITCHER_FIX_H
#include <stdint.h>
#include <string.h>

/* Wave 37C-1: Ultimate 4-byte single-site COW root-cause fix for SpringBoard
 * App Switcher double-Home freeze (0 trampoline pages).
 *
 * Wave 36F-1 live verification + offline Thumb-2 disassembly of SpringBoard
 * (LC_UUID BD1D77D1-54EF-3DFF-BB53-D89337C8A08F) proved that bypassing
 * -[SBAppSwitcherController viewDidAppear] at offset 0x000f9d80 prevents the
 * SBNowPlayingBar abort/freeze cleanly with zero trampoline overhead:
 *   - Page:   0x000f9000 + sb_slide (single 4 KB COW page)
 *   - Offset: 0x000f9d80 + sb_slide (4 bytes)
 *   - Orig:   f0 b5 03 af  (Thumb-2: push {r4-r7, lr}; add r7, sp, #12)
 *   - Patch:  70 47 00 bf  (Thumb-2: bx lr; nop)
 */

#define I9100_SWITCHER_VIEWDIDAPPEAR_OFF 0x000f9d80U

static const uint8_t i9100_switcher_sb_uuid[16] = {
    0xbd,0x1d,0x77,0xd1,0x54,0xef,0x3d,0xff,
    0xbb,0x53,0xd8,0x93,0x37,0xc8,0xa0,0x8f
};

static const uint8_t i9100_switcher_orig_bytes[4] = {
    0xf0,0xb5,0x03,0xaf /* push {r4-r7, lr}; add r7, sp, #12 */
};
static const uint8_t i9100_switcher_patch_bytes[4] = {
    0x70,0x47,0x00,0xbf /* bx lr; nop */
};

static inline int i9100_switcher_fix_gate_enabled(int has_swfix_arg, int swfix_val)
{
    return !(has_swfix_arg && swfix_val == 0);
}

struct i9100_switcher_patch_io {
    void *cookie;
    int (*read)(void *, uint32_t, void *, unsigned);
    int (*write)(void *, uint32_t, const void *, unsigned);
};

/* Pure verification/patch logic (host-testable).
 * Returns: 1=patched, 2=already_patched, -1=sig_mismatch, -2=io_error. */
static int i9100_switcher_fix_verify_and_apply(uint32_t sb_slide,
                                               const struct i9100_switcher_patch_io *io)
{
    uint8_t cur[4];
    if (!io || !io->read || !io->write || (sb_slide & 4095U) ||
        sb_slide > 0x3ffffffcU - I9100_SWITCHER_VIEWDIDAPPEAR_OFF)
        return -2;
    uint32_t site = I9100_SWITCHER_VIEWDIDAPPEAR_OFF + sb_slide;
    if (site < 4096U || site > 0x3ffffffcU)
        return -2;
    if (io->read(io->cookie, site, cur, sizeof(cur)))
        return -2;
    if (!memcmp(cur, i9100_switcher_patch_bytes, sizeof(cur)))
        return 2;
    if (memcmp(cur, i9100_switcher_orig_bytes, sizeof(cur)))
        return -1;
    if (io->write(io->cookie, site, i9100_switcher_patch_bytes, sizeof(i9100_switcher_patch_bytes)))
        return -2;
    return 1;
}

#ifdef KERNEL
/* [0]=schema(1), [1]=state(0=idle,1=installing,2=ok,3=failed), [2]=pid,
 * [3]=task, [4]=idversion, [5]=header, [6]=sb_slide, [7]=site_va,
 * [8]=fail_step, [9]=kern_return, [10]=installed, [11]=already, [12]=sig_mismatch */
volatile uint32_t i9100_switcher_fix_diag[16] = {1};
static volatile UInt32 i9100_switcher_fix_guard;

static int i9100_switcher_match_uuid(uint32_t base)
{
    uint32_t mh[7], lc[2];
    uint8_t image_uuid[16];
    if (base < 4096U || (base & 4095U) || base > 0x40000000U - 0x4000U ||
        copyin(base, mh, 28) || mh[0] != 0xfeedfaceU || mh[1] != 12 || mh[3] != 2 ||
        mh[4] > 256 || mh[5] < 24 || mh[5] > 32768)
        return 0;
    unsigned at = base + 28, end = at + mh[5];
    for (unsigned n = 0; n < mh[4]; n++) {
        if (at > end - 8 || copyin(at, lc, 8) || lc[1] < 8 || lc[1] > end - at)
            return 0;
        if (lc[0] == 27 && lc[1] == 24) {
            if (copyin(at + 8, image_uuid, 16) || memcmp(image_uuid, i9100_switcher_sb_uuid, 16))
                return 0;
            return 1;
        }
        at += lc[1];
    }
    return 0;
}

static int i9100_switcher_kread(void *cookie, uint32_t addr, void *out, unsigned bytes)
{
    (void)cookie;
    return copyin((user_addr_t)addr, out, bytes);
}

static int i9100_switcher_kwrite(void *cookie, uint32_t addr, const void *in, unsigned bytes)
{
    (void)cookie;
    if (copyout(in, (user_addr_t)addr, bytes))
        return -1;
    flush_dcache(addr, bytes, FALSE);
    invalidate_icache(addr, bytes, FALSE);
    return 0;
}

static int i9100_switcher_fix_prepare(proc_t p, unsigned pc, unsigned cpsr)
{
    int abi = 0, swfix = 1;
    if (!p || !p->task || strcmp(p->p_comm, "SpringBoard") ||
        memcmp(p->p_uuid, i9100_switcher_sb_uuid, 16) ||
        (cpsr & 31U) != 16 || pc < 4096U || pc >= 0x40000000U ||
        current_task() != p->task || current_map() != get_task_map(p->task) ||
        get_task_numacts(p->task) != 1 || ml_at_interrupt_context() ||
        !ml_get_interrupts_enabled() || get_preemption_level() != 0 ||
        !PE_parse_boot_argn("i9100hidabi", &abi, 4) || abi != 6)
        return 0;
    int has_swfix = PE_parse_boot_argn("i9100switcherfix", &swfix, 4);
    if (!i9100_switcher_fix_gate_enabled(has_swfix, swfix))
        return 0;
    if (!OSCompareAndSwap(0, 1, &i9100_switcher_fix_guard))
        return 0;
    volatile uint32_t *d = i9100_switcher_fix_diag;
    if (d[2] == (uint32_t)p->p_pid && d[3] == (uint32_t)(uintptr_t)p->task &&
        d[4] == (uint32_t)p->p_idversion) {
        i9100_switcher_fix_guard = 0;
        return 0;
    }
    d[1] = 1; d[2] = (uint32_t)p->p_pid; d[3] = (uint32_t)(uintptr_t)p->task;
    d[4] = (uint32_t)p->p_idversion;
    d[5] = d[6] = d[7] = d[8] = d[9] = 0;

    uint32_t dyld[21], image[3];
    task_dyld_info_data_t info = {0};
    mach_msg_type_number_t count = TASK_DYLD_INFO_COUNT;
    vm_map_t map = current_map();
    if (task_info(current_task(), TASK_DYLD_INFO, (task_info_t)&info, &count) != KERN_SUCCESS ||
        count != TASK_DYLD_INFO_COUNT ||
        info.all_image_info_format != TASK_DYLD_ALL_IMAGE_INFO_32 ||
        info.all_image_info_addr < 4096U || info.all_image_info_addr > 0x3fffffacU ||
        info.all_image_info_size < 84 || copyin(info.all_image_info_addr, dyld, 84) ||
        dyld[0] < 12 || dyld[0] > 15 || !dyld[1] || dyld[1] > 512 ||
        dyld[2] < 4096U || dyld[2] > 0x3ffffff4U || copyin(dyld[2], image, sizeof(image))) {
        d[8] = 1; goto failed;
    }
    uint32_t header = image[0];
    if (header < 0x1000U || (header & 4095U)) { d[8] = 2; goto failed; }
    uint32_t sb_slide = header - 0x1000U;
    d[5] = header; d[6] = sb_slide;
    if (!i9100_switcher_match_uuid(header)) { d[8] = 3; goto failed; }

    if (sb_slide > 0x3ffffffcU - I9100_SWITCHER_VIEWDIDAPPEAR_OFF) { d[8] = 4; goto failed; }
    uint32_t site = I9100_SWITCHER_VIEWDIDAPPEAR_OFF + sb_slide;
    uint32_t page = site & ~4095U;
    d[7] = site;
    kern_return_t kr = vm_map_protect(map, page, page + 4096U,
        VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY, FALSE);
    d[9] = kr;
    if (kr != KERN_SUCCESS) { d[8] = 4; goto failed; }

    const struct i9100_switcher_patch_io io = { map, i9100_switcher_kread, i9100_switcher_kwrite };
    int rc = i9100_switcher_fix_verify_and_apply(sb_slide, &io);
    kern_return_t kr2 = vm_map_protect(map, page, page + 4096U,
        VM_PROT_READ | VM_PROT_EXECUTE, FALSE);
    if (rc == 1) {
        d[10]++;
    } else if (rc == 2) {
        d[11]++;
    } else {
        if (rc == -1) d[12]++;
        d[8] = 5; d[9] = kr2; goto failed;
    }
    if (kr2 != KERN_SUCCESS) { d[8] = 6; d[9] = kr2; goto failed; }
    OSMemoryBarrier();
    d[1] = 2;
    i9100_switcher_fix_guard = 0;
    return 0;
failed:
    OSMemoryBarrier();
    d[1] = 3;
    i9100_switcher_fix_guard = 0;
    return 0;
}
#endif /* KERNEL */
#endif
