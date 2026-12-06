#!/usr/bin/env python3
"""Host ASan/UBSan verification for osfmk/arm/status.c VFP csave/catt & FPSCR sanitization."""
from datetime import datetime
from pathlib import Path
import re
import subprocess

REPO = Path(__file__).resolve().parents[1]
STATUS_C = REPO / "osfmk" / "arm" / "status.c"
OUT = REPO / "out" / ("arm-vfp-csave-" + datetime.now().strftime("%Y%m%d-%H%M%S"))
OUT.mkdir(parents=True, exist_ok=True)

src = STATUS_C.read_text(encoding="utf-8")

# 1. Static source invariants directly on osfmk/arm/status.c
m_csave = re.search(r"void\s*\*act_thread_csave\(void\)\s*\{(.*?)\n\}", src, re.S)
assert m_csave, "act_thread_csave not found in osfmk/arm/status.c"
csave_body = m_csave.group(1)
assert "bzero(ic, sizeof(struct arm_act_context));" in csave_body, "act_thread_csave must zero ic"
assert "machine_thread_get_state(thr_act, ARM_VFP_STATE, (thread_state_t) &ic->fs, &val)" in csave_body, (
    "act_thread_csave must request ARM_VFP_STATE for ic->fs"
)
assert "machine_thread_get_state(thr_act, ARM_THREAD_STATE, (thread_state_t) &ic->fs, &val)" not in csave_body, (
    "act_thread_csave must not pass ARM_THREAD_STATE for ic->fs"
)
assert "#define ARM_FPSCR_SHORTVEC_MASK 0x00370000U" in src, "FPSCR short-vector mask missing"
assert "new_state->fpscr & ~ARM_FPSCR_SHORTVEC_MASK" in src, "FPSCR sanitization missing in set_state"

# 2. Behavioral C test exercising the exact csave/catt + get/set VFP state logic under ASan/UBSan
m_catt = re.search(r"void\s+act_thread_catt\(void\s*\*ctx\)\s*\{(.*?)\n\}", src, re.S)
assert m_catt, "act_thread_catt not found in osfmk/arm/status.c"

harness = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KERN_SUCCESS 0
#define KERN_INVALID_ARGUMENT 4
#define TRUE 1
#define FALSE 0
#define ARM_THREAD_STATE 1
#define ARM_VFP_STATE 2
#define ARM_THREAD_STATE_COUNT 17
#define ARM_VFP_STATE_COUNT 65
#define ARM_FPSCR_SHORTVEC_MASK 0x00370000U

typedef int kern_return_t;
typedef unsigned int mach_msg_type_number_t;
typedef uint32_t *thread_state_t;
typedef struct { uint32_t r[13], sp, lr, pc, cpsr; } arm_saved_state_t;
typedef struct arm_vfp_state { uint32_t r[64]; uint32_t fpscr; } arm_vfp_state_t;
struct arm_act_context { arm_saved_state_t ss; arm_vfp_state_t fs; };

struct thread {
    struct {
        arm_saved_state_t *uss;
        arm_vfp_state_t *uvfp;
        arm_saved_state_t user_regs;
        int vfp_dirty;
        int vfp_enable;
        arm_vfp_state_t vfp_regs;
    } machine;
};
typedef struct thread *thread_t;

static struct thread g_thr;
static arm_vfp_state_t g_hw_vfp;
static int g_vfp_saves, g_vfp_disables, g_kallocs, g_kfrees;

static thread_t current_thread(void) { return &g_thr; }
static void vfp_context_save(struct arm_vfp_state *s) { g_vfp_saves++; *s = g_hw_vfp; }
static uint32_t vfp_enable_exception(int en) { if (!en) g_vfp_disables++; return 0; }
static void *kalloc(size_t sz) {
    g_kallocs++;
    void *p = malloc(sz);
    /* Poison with the exact live Wave 27D-2 FPSCR corruption pattern (Len=6, Stride=3). */
    uint32_t *w = (uint32_t *)p;
    for (size_t i = 0; i < sz / 4; i++) w[i] = 0xf836008eU;
    return p;
}
static void kfree(void *p, size_t sz) { (void)sz; g_kfrees++; free(p); }
static void bzero(void *p, size_t n) { memset(p, 0, n); }

static kern_return_t machine_thread_get_state(thread_t thr_act, int flavor,
    thread_state_t tstate, mach_msg_type_number_t *count)
{
    if (flavor == ARM_THREAD_STATE) {
        if (*count < ARM_THREAD_STATE_COUNT) return KERN_INVALID_ARGUMENT;
        memcpy(tstate, thr_act->machine.uss, sizeof(arm_saved_state_t));
        *count = ARM_THREAD_STATE_COUNT;
        return KERN_SUCCESS;
    }
    if (flavor == ARM_VFP_STATE) {
        if (*count < ARM_VFP_STATE_COUNT) return KERN_INVALID_ARGUMENT;
        if (thr_act == current_thread() && thr_act->machine.vfp_enable && !thr_act->machine.vfp_dirty)
            vfp_context_save(thr_act->machine.uvfp);
        memcpy(tstate, &thr_act->machine.vfp_regs, sizeof(arm_vfp_state_t));
        *count = ARM_VFP_STATE_COUNT;
        return KERN_SUCCESS;
    }
    return KERN_INVALID_ARGUMENT;
}

static kern_return_t machine_thread_set_state(thread_t thread, int flavor,
    thread_state_t tstate, mach_msg_type_number_t count)
{
    if (flavor == ARM_THREAD_STATE) {
        if (count < ARM_THREAD_STATE_COUNT) return KERN_INVALID_ARGUMENT;
        memcpy(thread->machine.uss, tstate, sizeof(arm_saved_state_t));
        return KERN_SUCCESS;
    }
    if (flavor == ARM_VFP_STATE) {
        if (count < ARM_VFP_STATE_COUNT) return KERN_INVALID_ARGUMENT;
        if (thread == current_thread() && thread->machine.vfp_enable) {
            vfp_enable_exception(FALSE);
            thread->machine.vfp_enable = FALSE;
        }
        const arm_vfp_state_t *ns = (const arm_vfp_state_t *)tstate;
        for (int i = 0; i < 64; i++) thread->machine.vfp_regs.r[i] = ns->r[i];
        thread->machine.vfp_regs.fpscr = ns->fpscr & ~ARM_FPSCR_SHORTVEC_MASK;
        return KERN_SUCCESS;
    }
    return KERN_INVALID_ARGUMENT;
}
''' + "\nvoid *act_thread_csave(void)\n{" + m_csave.group(1) + "\n}\n" + \
    "\nvoid act_thread_catt(void *ctx)\n{" + m_catt.group(1) + "\n}\n" + r'''
int main(void) {
    memset(&g_thr, 0, sizeof(g_thr));
    g_thr.machine.uss = &g_thr.machine.user_regs;
    g_thr.machine.uvfp = &g_thr.machine.vfp_regs;
    g_thr.machine.user_regs.sp = 0x2fd5e858U;
    g_thr.machine.user_regs.pc = 0x3938acd0U;
    g_thr.machine.user_regs.cpsr = 0x40000010U;
    /* Active VFP state with valid FPSCR=0x01000000 (Flush-to-Zero, Len=0, Stride=0). */
    memset(&g_hw_vfp, 0, sizeof(g_hw_vfp));
    g_hw_vfp.r[16] = 0x11223344U;
    g_hw_vfp.fpscr = 0x01000000U;
    g_thr.machine.vfp_enable = TRUE;

    void *saved = act_thread_csave();
    assert(saved != NULL);
    assert(g_vfp_saves == 1);

    /* Clobber thread regs as vfork child would, then restore via act_thread_catt. */
    memset(&g_thr.machine.user_regs, 0xaa, sizeof(arm_saved_state_t));
    memset(&g_thr.machine.vfp_regs, 0x55, sizeof(arm_vfp_state_t));
    act_thread_catt(saved);
    assert(g_vfp_disables == 1);
    assert(g_thr.machine.vfp_enable == FALSE);
    assert(g_thr.machine.user_regs.pc == 0x3938acd0U);
    assert(g_thr.machine.vfp_regs.r[16] == 0x11223344U);
    assert(g_thr.machine.vfp_regs.r[15] == 0U);
    assert(g_thr.machine.vfp_regs.fpscr == 0x01000000U);
    assert(g_kallocs == 1 && g_kfrees == 1);

    /* Verify FPSCR short-vector sanitization against 0xf836008e (Len=6, Stride=3). */
    arm_vfp_state_t bad;
    memset(&bad, 0, sizeof(bad));
    bad.fpscr = 0xf836008eU;
    assert(machine_thread_set_state(&g_thr, ARM_VFP_STATE, (thread_state_t)&bad, ARM_VFP_STATE_COUNT) == KERN_SUCCESS);
    assert((g_thr.machine.vfp_regs.fpscr & ARM_FPSCR_SHORTVEC_MASK) == 0U);
    assert(g_thr.machine.vfp_regs.fpscr == (0xf836008eU & ~ARM_FPSCR_SHORTVEC_MASK));

    printf("PASS: check_arm_vfp_csave (static + ASan/UBSan round-trip + FPSCR sanitize)\n");
    return 0;
}
'''

cfile = OUT / "check_arm_vfp_csave.c"
exe = OUT / "check_arm_vfp_csave"
cfile.write_text(harness, encoding="utf-8")
subprocess.run(
    ["clang", "-std=c99", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
     "-Wno-unused-variable", "-fno-pie", "-no-pie",
     "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
     str(cfile), "-o", str(exe)],
    check=True,
)
subprocess.run([str(exe)], check=True)
