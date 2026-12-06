/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_SWITCHER_FIX_H
#define I9100_SWITCHER_FIX_H
#include <stdint.h>
#include <string.h>

/* Wave 36B-1: Root-cause fix for SpringBoard App Switcher double-Home freeze.
 *
 * Wave 36A-6 live RAM forensics + offline Thumb-2 disassembly of SpringBoard
 * -[SBUIController _revealShowcaseCore:revealMode:duration:fromSystemGesture:revealSetupBlock:]
 * completion block (0x00016da8..0x00016ee2) proved:
 *   1. Completion block enters and executes [showcase setAnimating:NO] (0x16dd6),
 *      [self _resumeEventsIfNecessary] (0x16de8), [self _releaseTransitionOrientationLock] (0x16dfa),
 *      and enters [showcase didAppear] -> -[SBAppSwitcherController viewDidAppear] (0x0f9d80),
 *      where SBNowPlayingBar is allocated (0x1e9136c0).
 *   2. Inside didAppear (SBNowPlayingBar views/warmup), an exception/abort unwinds out of
 *      the completion block BEFORE 0x16ebc (self->_switcherAnimationInProgress = 0) and
 *      0x16ede ([lockAssertion release], balancing alloc retain 2->1 while block dispose_helper
 *      0x16f14 drops 1->0 -> dealloc -> _bumpLockAssertionCount:-1).
 *   3. Consequently _switcherAnimationInProgress stays 1 forever and SBWorkspaceEventQueue
 *      stays permanently locked; every subsequent Home press or backdrop tap enqueues
 *      "DismissShowcase" onto the locked queue and silently drops.
 *
 * Minimal verified per-task COW patch (single page 0x16000 + sb_slide + 1 RX trampoline page):
 *   - Site A (0x16da8 + sb_slide, 8B): jump to trampoline that replays prologue, eagerly clears
 *     self->_switcherAnimationInProgress = 0, calls [showcase setRevealMode:revealMode], clears
 *     [block+32] = 0 (making later dispose_helper a safe no-op), calls [lockAssertion release]
 *     once (balancing alloc/init), and if BLOCK_NEEDS_FREE (0x01000000) is set in block->flags
 *     ([block+4]), calls [lockAssertion release] a second time (balancing copy_helper) so
 *     retainCount drops 2->1->0 immediately and unlocks SBWorkspaceEventQueue._lockCount = 0;
 *     then resumes at 0x16db1 + sb_slide.
 *   - Site B (0x16ede + sb_slide, 4B): replace `b.w 0x1b067c` ([lockAssertion release] tail call)
 *     with `bx lr; nop` (70 47 00 bf) to prevent double-release on normal completion.
 */

#define I9100_SWITCHER_SITE_A_OFF   0x00016da8U
#define I9100_SWITCHER_RESUME_OFF   0x00016db0U
#define I9100_SWITCHER_SITE_B_OFF   0x00016edeU
#define I9100_SWITCHER_IVAR_SW_OFF  0x0026d998U
#define I9100_SWITCHER_IVAR_SC_OFF  0x0026d950U
#define I9100_SWITCHER_SEL_SETRM    0x0024f420U
#define I9100_SWITCHER_SEL_RELEASE  0x0024e82cU
#define I9100_SWITCHER_MSGSEND_STUB 0x00213e24U
#define I9100_SWITCHER_TRAMP_SIZE   120U

static const uint8_t i9100_switcher_sb_uuid[16] = {
    0xbd,0x1d,0x77,0xd1,0x54,0xef,0x3d,0xff,
    0xbb,0x53,0xd8,0x93,0x37,0xc8,0xa0,0x8f
};

static const uint8_t i9100_switcher_orig_a[8] = {
    0xf0,0xb5,0x03,0xaf,0x4d,0xf8,0x04,0x8d
};
static const uint8_t i9100_switcher_orig_b[4] = {
    0x99,0xf1,0xcd,0xbb
};
static const uint8_t i9100_switcher_patch_b[4] = {
    0x70,0x47,0x00,0xbf /* bx lr; nop */
};

static inline void i9100_switcher_put32(uint8_t *buf, unsigned off, uint32_t v)
{
    memcpy(buf + off, &v, 4);
}

static inline void i9100_switcher_fix_build_trampoline(uint8_t out[I9100_SWITCHER_TRAMP_SIZE],
                                                       uint32_t sb_slide)
{
    /* Wave 36E-1: 120B Thumb-2 trampoline assembled with
     * clang -target armv7-linux-gnueabihf -mthumb and verified with llvm-objdump. */
    static const uint8_t tmpl[I9100_SWITCHER_TRAMP_SIZE] = {
        0xf0,0xb5,0x03,0xaf, 0x4d,0xf8,0x04,0x8d, /* push {r4-r7,lr}; add r7,sp,#12; str r8,[sp,#-4]! */
        0x04,0x46,0x0d,0x46, 0x60,0x69,0x18,0xb1, /* mov r4,r0; mov r5,r1; ldr r0,[r4,#20]; cbz +6 */
        0x14,0x49,0x09,0x68, 0x00,0x22,0x42,0x54, /* ldr r1,[pc,#80]; ldr r1,[r1]; movs r2,#0; strb r2,[r0,r1] */
        0x60,0x69,0x48,0xb1, 0x12,0x4a,0x12,0x68, /* ldr r0,[r4,#20]; cbz +18; ldr r2,[pc,#72]; ldr r2,[r2] */
        0x80,0x58,0x28,0xb1, 0x11,0x49,0x09,0x68, /* ldr r0,[r0,r2]; cbz +10; ldr r1,[pc,#68]; ldr r1,[r1] */
        0xa2,0x69,0xdf,0xf8, 0x48,0xc0,0xe0,0x47, /* ldr r2,[r4,#24]; ldr.w r12,[pc,#72]; blx r12 */
        0x26,0x6a,0x8e,0xb1, 0x00,0x22,0x22,0x62, /* ldr r6,[r4,#32]; cbz +34; movs r2,#0; str r2,[r4,#32] */
        0x30,0x46,0x0d,0x49, 0x09,0x68,0xdf,0xf8, /* mov r0,r6; ldr r1,[pc,#52]; ldr r1,[r1]; ldr.w r12,[pc,#52].. */
        0x34,0xc0,0xe0,0x47, 0x62,0x68,0x12,0xf0, /* ..; blx r12; ldr r2,[r4,#4]; tst.w r2,#0x01000000.. */
        0x80,0x7f,0x05,0xd0, 0x30,0x46,0x08,0x49, /* ..; beq +10; mov r0,r6; ldr r1,[pc,#32] */
        0x09,0x68,0xdf,0xf8, 0x20,0xc0,0xe0,0x47, /* ldr r1,[r1]; ldr.w r12,[pc,#32]; blx r12 */
        0x20,0x46,0x29,0x46, 0xdf,0xf8,0x00,0xf0, /* mov r0,r4; mov r1,r5; ldr.w pc,[pc,#0] */
        0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, /* +0x60 ret_addr, +0x64 sw_ivar */
        0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, /* +0x68 sc_ivar,  +0x6c sel_setrm */
        0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00, /* +0x70 sel_rel,  +0x74 msgsend */
    };
    memcpy(out, tmpl, I9100_SWITCHER_TRAMP_SIZE);
    i9100_switcher_put32(out, 0x60U, (I9100_SWITCHER_RESUME_OFF + sb_slide) | 1U);
    i9100_switcher_put32(out, 0x64U, I9100_SWITCHER_IVAR_SW_OFF + sb_slide);
    i9100_switcher_put32(out, 0x68U, I9100_SWITCHER_IVAR_SC_OFF + sb_slide);
    i9100_switcher_put32(out, 0x6cU, I9100_SWITCHER_SEL_SETRM + sb_slide);
    i9100_switcher_put32(out, 0x70U, I9100_SWITCHER_SEL_RELEASE + sb_slide);
    i9100_switcher_put32(out, 0x74U, I9100_SWITCHER_MSGSEND_STUB + sb_slide);
}

struct i9100_switcher_patch_io {
    void *cookie;
    int (*read)(void *, uint32_t, void *, unsigned);
    int (*write)(void *, uint32_t, const void *, unsigned);
};

/* Pure verification/patch logic (host-testable).
 * Returns: 1=patched, 2=already_patched, -1=sig_mismatch, -2=io_error. */
static int i9100_switcher_fix_verify_and_apply(uint32_t sb_slide, uint32_t tramp_va,
                                               const struct i9100_switcher_patch_io *io)
{
    uint8_t cur_a[8], cur_b[4];
    uint32_t branch_a[2];
    uint32_t site_a = I9100_SWITCHER_SITE_A_OFF + sb_slide;
    uint32_t site_b = I9100_SWITCHER_SITE_B_OFF + sb_slide;
    if (!io || !io->read || !io->write || (sb_slide & 4095U) ||
        tramp_va < 4096U || (tramp_va & 3U) || tramp_va > 0x3ffff000U ||
        site_a < 4096U || site_b > 0x3ffffff8U)
        return -2;
    if (io->read(io->cookie, site_a, cur_a, sizeof(cur_a)) ||
        io->read(io->cookie, site_b, cur_b, sizeof(cur_b)))
        return -2;
    branch_a[0] = 0xf000f8dfU; /* ldr.w pc, [pc, #0] */
    branch_a[1] = tramp_va | 1U;
    if (cur_a[0] == 0xdf && cur_a[1] == 0xf8 && cur_a[2] == 0x00 && cur_a[3] == 0xf0 &&
        !memcmp(cur_b, i9100_switcher_patch_b, sizeof(cur_b)))
        return 2;
    if (memcmp(cur_a, i9100_switcher_orig_a, sizeof(cur_a)) ||
        memcmp(cur_b, i9100_switcher_orig_b, sizeof(cur_b)))
        return -1;
    if (io->write(io->cookie, site_a, branch_a, sizeof(branch_a)))
        return -2;
    if (io->write(io->cookie, site_b, i9100_switcher_patch_b, sizeof(i9100_switcher_patch_b))) {
        (void)io->write(io->cookie, site_a, i9100_switcher_orig_a, sizeof(i9100_switcher_orig_a));
        return -2;
    }
    return 1;
}

#ifdef KERNEL
/* [0]=schema(1), [1]=state(0=idle,1=installing,2=ok,3=failed), [2]=pid,
 * [3]=task, [4]=idversion, [5]=header, [6]=sb_slide, [7]=tramp_va,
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
    if (PE_parse_boot_argn("i9100switcherfix", &swfix, 4) && swfix == 0)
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
    uint8_t tramp[I9100_SWITCHER_TRAMP_SIZE];
    task_dyld_info_data_t info = {0};
    mach_msg_type_number_t count = TASK_DYLD_INFO_COUNT;
    vm_map_t map = current_map();
    vm_map_offset_t address = 4096U;
    unsigned allocated = 0;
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

    kern_return_t kr = vm_map_enter(map, &address, 4096U, 0, VM_FLAGS_ANYWHERE,
        VM_OBJECT_NULL, 0, FALSE, VM_PROT_READ | VM_PROT_WRITE, VM_PROT_ALL, VM_INHERIT_COPY);
    d[9] = kr;
    if (kr != KERN_SUCCESS || address < 4096U || address > 0x3ffff000U) { d[8] = 4; goto failed; }
    allocated = 1; d[7] = (uint32_t)address;

    i9100_switcher_fix_build_trampoline(tramp, sb_slide);
    if (copyout(tramp, address, sizeof(tramp))) { d[8] = 5; goto failed; }
    flush_dcache(address, sizeof(tramp), FALSE);
    invalidate_icache(address, sizeof(tramp), FALSE);
    kr = vm_map_protect(map, address, address + 4096U, VM_PROT_READ | VM_PROT_EXECUTE, FALSE);
    d[9] = kr;
    if (kr != KERN_SUCCESS) { d[8] = 6; goto failed; }

    uint32_t page = (I9100_SWITCHER_SITE_A_OFF + sb_slide) & ~4095U;
    kr = vm_map_protect(map, page, page + 4096U,
        VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY, FALSE);
    d[9] = kr;
    if (kr != KERN_SUCCESS) { d[8] = 7; goto failed; }

    const struct i9100_switcher_patch_io io = { map, i9100_switcher_kread, i9100_switcher_kwrite };
    int rc = i9100_switcher_fix_verify_and_apply(sb_slide, (uint32_t)address, &io);
    kern_return_t kr2 = vm_map_protect(map, page, page + 4096U,
        VM_PROT_READ | VM_PROT_EXECUTE, FALSE);
    if (rc == 1) {
        d[10]++;
    } else if (rc == 2) {
        d[11]++;
        vm_map_remove(map, address, address + 4096U, 0);
        allocated = 0;
    } else {
        if (rc == -1) d[12]++;
        d[8] = 8; d[9] = kr2; goto failed;
    }
    if (kr2 != KERN_SUCCESS) { d[8] = 9; d[9] = kr2; goto failed; }
    OSMemoryBarrier();
    d[1] = 2;
    i9100_switcher_fix_guard = 0;
    return 0;
failed:
    if (allocated) vm_map_remove(map, address, address + 4096U, 0);
    OSMemoryBarrier();
    d[1] = 3;
    i9100_switcher_fix_guard = 0;
    return 0;
}
#endif /* KERNEL */
#endif
