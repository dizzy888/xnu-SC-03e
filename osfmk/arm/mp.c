/*
 * Copyright 2013, winocm. <winocm@icloud.com>
 * All rights reserved.
 * 
 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:
 * 
 *   Redistributions of source code must retain the above copyright notice, this
 *   list of conditions and the following disclaimer.
 * 
 *   Redistributions in binary form must reproduce the above copyright notice, this
 *   list of conditions and the following disclaimer in the documentation and/or
 *   other materials provided with the distribution.
 * 
 *   If you are going to use this software in any form that does not involve
 *   releasing the source to this project or improving it, let me know beforehand.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*
 * AST support for ARM
 */

#include <mach/mach_types.h>
#include <kern/debug.h>
#include <kern/processor.h>
#include <kern/ast.h>
#include <arm/cpu_data.h>
#include <arm/machine_cpu.h>
#include <arm/mp.h>
#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
#include <arm/i9100_smp.h>
#endif

unsigned int real_ncpus = 1;

void init_ast_check(processor_t processor)
{
    (void)processor;
}

void cause_ast_check(processor_t processor)
{
#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
    int target_cpu;
    if (!processor || real_ncpus <= 1U || i9100_smp_s3b_active == 0U)
        return;
    target_cpu = processor->cpu_id;
    if (target_cpu < 0 || target_cpu >= MAX_CPUS || target_cpu == cpu_number())
        return;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    if (target_cpu < 4 && sc03e_smp_s3b_active[target_cpu] == 0U)
        return;
#endif
    if (cpu_datap(target_cpu) != NULL) {
        cpu_datap(target_cpu)->cpu_pending_ast |= AST_PREEMPT;
    }
    i9100_smp_send_sgi((uint32_t)target_cpu, I9100_SMP_SGI_AST);
#else
    (void)processor;
#endif
}

int cpu_signal_handler(arm_saved_state_t *regs)
{
    (void)regs;
#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    int ccpu = cpu_number();
    if (ccpu >= 0 && ccpu < 4 && sc03e_smp_s3b_active[ccpu] != 0U) {
        ast_on(AST_PREEMPT);
    }
#else
    if (i9100_smp_s3b_active != 0U) {
        ast_on(AST_PREEMPT);
    }
#endif
#endif
    return 0;
}

#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
void i9100_machine_signal_idle(processor_t processor)
{
    int target_cpu;
    if (!processor || real_ncpus <= 1U || i9100_smp_s3b_active == 0U)
        return;
    target_cpu = processor->cpu_id;
    if (target_cpu < 0 || target_cpu >= MAX_CPUS || target_cpu == cpu_number())
        return;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    if (target_cpu < 4 && sc03e_smp_s3b_active[target_cpu] == 0U)
        return;
#endif
    i9100_smp_send_sgi((uint32_t)target_cpu, I9100_SMP_SGI_IDLE);
}
#endif

/*
 * Not safe to call with interrupts disabled.
 */
kern_return_t ml_interrupt_prewarm(uint64_t deadline)
{
    if (ml_get_interrupts_enabled() == FALSE) {
        panic("%s: Interrupts disabled?\n", __FUNCTION__);
    }
 	return KERN_SUCCESS;
}

