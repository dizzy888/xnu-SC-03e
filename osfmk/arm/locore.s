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
 * ARM system startup
 */

#include <arm/arch.h>
#include <arm/asm_help.h>
#include <assym.s>
#include <mach/arm/asm.h>
#include <arm/PlatformConfigs.h>

/*
 * During system initialization, there are two possible methods of
 * initial bootstrap.
 *
 * The old BootKit loader prepared the initial virtual memory mappings
 * for the kernel. When we boot using a shim loader, we don't get this
 * luxury, so we have to do it ourselves. Isn't that quite fun?
 *
 *  - r0 = kernel boot-args structure.
 *
 * The boot-args structure will be updated to then be virtual.
 */

EnterARM(_start)
    /* First, disable interrupts so that the BL doesn't get any. */
    LOAD_ADDR(lr, arm_init)
    cpsid   if

    /* If MMU is initialized, go the quick way. */
    mrc     p15, 0, r4, c1, c0, 0
    and     r4, #0x1
    cmp     r4, #0x1
    beq     mmu_initialized

mmu_reinitialize:
#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
    /* Only on the MMU-off path may these physical registers be used. */
    movw    r1, #0x0818
    movt    r1, #0x1002
    movw    r2, #0x0010
    movt    r2, #0x7766
    str     r2, [r1]
    mov     r2, #0
    str     r2, [r1, #4]
    dsb     sy
#endif
    /*
     * MMU initialization part begins here. -----------------------
     *
     * Basically, all of SDRAM gets remapped to the virtual base.
     */

    /* Adjust DACR register. */
    mov     r4, #0x1

    mcr     p15, 0, r4, c3, c0, 0
#ifdef _ARM_ARCH_7
    isb     sy
#endif

    /* Clean TLB and instruction cache. */
    mov     r4, #0
    mcr     p15, 0, r4, c8, c7, 0
    mcr     p15, 0, r4, c7, c5, 0
    mcr     p15, 0, r4, c2, c0, 2

    /*
     * Create a dumb mapping for right now. This mapping lies
     * at the top of kernel data.
     */
    ldr     r4, [r0, BOOT_ARGS_TOP_OF_KERNEL]
    ldr     r10, [r0, BOOT_ARGS_VIRTBASE]
    ldr     r11, [r0, BOOT_ARGS_PHYSBASE]

    /* Is it bootArgs revision 3? */
    ldrh    r12, [r0, BOOT_ARGS_VERSION]
    cmp     r12, #3

    /* Align the memory size to 1MB for compatibility. */
    ldreq   r5, [r0, BOOT_ARGS_MEMSIZE]
    andeq   r5, r5, #0xFFF000000
    streq   r5, [r0, BOOT_ARGS_MEMSIZE]

    /* Load memory size value after fixup. */
    ldr     r12, [r0, BOOT_ARGS_MEMSIZE]

    /* MMU cacheability value. */
#if BOARD_CONFIG_EXYNOS4210_I9100
    orr     r5, r4, #0x08
#else
    orr     r5, r4, #0x18
#endif

    /* Now, we have to set our TTB to this value. */
    mcr     p15, 0, r5, c2, c0, 0

    /* Make our section mappings now. */
    mov     r6, #0xE            /* This is a section descriptor */
    orr     r6, r6, #0x400      /* Permissions */

    /* Identity map UART for right now */
    LoadConstantToReg((0x7f600000), r7)
    mov     r7, r7, lsr#20
    add     r5, r4, r7, lsl#2
    mov     r7, r7, lsl#20
    orr     r8, r7, r6
    str     r8, [r5]
#if defined(BOARD_CONFIG_EXYNOS3475_J1XLTE) || defined(BOARD_CONFIG_EXYNOS4210_I9100)
    /* Samsung Exynos: identity-map S3C UART (1MB @0x13800000) and panel FB
     * so early physical console/pixels work under the boot tables. */
    LoadConstantToReg(0x13800000, r7)
    mov     r7, r7, lsr#20
    add     r5, r4, r7, lsl#2
    mov     r7, r7, lsl#20
    orr     r8, r7, r6
    str     r8, [r5]
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    /* SC-03E: identity-map 720x1280 FB (0x5EC00000..0x5EF84000, 4 MiB)
     * plus retained forensic/panic cell at 0x5F000000. */
    LoadConstantToReg(0x5EC00000, r7)
    mov     r7, r7, lsr#20
    add     r5, r4, r7, lsl#2
    mov     r7, r7, lsl#20
    orr     r8, r7, r6
    str     r8, [r5]
    LoadConstantToReg(0x5ED00000, r7)
    mov     r7, r7, lsr#20
    add     r5, r4, r7, lsl#2
    mov     r7, r7, lsl#20
    orr     r8, r7, r6
    str     r8, [r5]
    LoadConstantToReg(0x5EE00000, r7)
    mov     r7, r7, lsr#20
    add     r5, r4, r7, lsl#2
    mov     r7, r7, lsl#20
    orr     r8, r7, r6
    str     r8, [r5]
    LoadConstantToReg(0x5EF00000, r7)
    mov     r7, r7, lsr#20
    add     r5, r4, r7, lsl#2
    mov     r7, r7, lsl#20
    orr     r8, r7, r6
    str     r8, [r5]
    LoadConstantToReg(0x5F000000, r7)
    mov     r7, r7, lsr#20
    add     r5, r4, r7, lsl#2
    mov     r7, r7, lsl#20
    orr     r8, r7, r6
    str     r8, [r5]
#elif defined(BOARD_CONFIG_EXYNOS4210_I9100)
    LoadConstantToReg(0x43E00000, r7)
    mov     r7, r7, lsr#20
    add     r5, r4, r7, lsl#2
    mov     r7, r7, lsl#20
    orr     r8, r7, r6
    str     r8, [r5]
    LoadConstantToReg(0x43F00000, r7)
    mov     r7, r7, lsr#20
    add     r5, r4, r7, lsl#2
    mov     r7, r7, lsl#20
    orr     r8, r7, r6
    str     r8, [r5]
#else
    LoadConstantToReg(0x57E00000, r7)
    mov     r7, r7, lsr#20
    add     r5, r4, r7, lsl#2
    mov     r7, r7, lsl#20
    orr     r8, r7, r6
    str     r8, [r5]
    LoadConstantToReg(0x57F00000, r7)
    mov     r7, r7, lsr#20
    add     r5, r4, r7, lsl#2
    mov     r7, r7, lsl#20
    orr     r8, r7, r6
    str     r8, [r5]
#endif
#endif

    mov     r7, pc, lsr#20
    add     r5, r4, r7, lsl#2   /* Make the TTE offset */

    /* God, I hope we're loaded at the beginning of SDRAM. */
    mov     r7, r7, lsl#20
    orr     r8, r7, r6

    /* Store our section mappings. */
    str     r8, [r5]

    /* Get the physical address... */
    mov     r1, r11
    add     r5, r4, r10, lsr#18
map:
    /* Just map all of SDRAM. */
    orr     r8, r1, r6
    str     r8, [r5], #4
    add     r1, r1, #_1MB
    subs    r12, r12, #_1MB
    bne     map

#if BOARD_CONFIG_QSD8250_LEO
    /* Entry-only device identity maps: validated SMI aperture and MDP.
     * Type=section/AP=RW; C/B/TEX=0. No inherited TRE remapping is accepted.
     * Loader zeros all4096 TTB words and checks managedVA disjointness. */
    LoadConstantToReg(0x402, r8)
    LoadConstantToReg(0x03800000, r7)
    mov r9, #3
leo_identity_smi:
    add r5, r4, r7, lsr#18
    orr r2, r7, r8
    str r2, [r5]
    add r7, r7, #_1MB
    subs r9, r9, #1
    bne leo_identity_smi
    LoadConstantToReg(0xaa200000, r7)
    add r5, r4, r7, lsr#18
    orr r2, r7, r8
    str r2, [r5]
#endif

    /* Start MMU. */
    mrc     p15, 0, r3, c1, c0, 0
#if BOARD_CONFIG_EXYNOS4210_I9100
    /* Interpret TEX/C/B directly, independent of S-Boot PRRR/NMRR state. */
    bic     r3, r3, #(1 << 28)
#endif
    orr     r3, r3, #1
    mcr     p15, 0, r3, c1, c0, 0

    /*
     * Hopefully, if we got here, things are looking good and we
     * are running in VM mode.
     */

     /*
      * xxx KASLR: we need to jump to a trampoline.
      * The address in r3 is relative, we convert it to a KVA and jump.
      */
    adr     r3, start_trampoline
    sub     r3, r3, r11
    add     r3, r3, r10
    bx      r3
start_trampoline:
    nop     

fix_boot_args_hack_for_bootkit:
    /* Fix up boot-args */
    sub     r0, r0, r11
    add     r0, r0, r10

    /* Goddamn section offset. */
    LOAD_ADDR(r12, sectionOffset)
    mov     sp, #0
    str     sp, [r12]

#ifdef _ARM_ARCH_7
    /*
     * VBAR Note:
     * The exception vectors are mapped high also at 0xFFFF0000 for compatibility purposes.
     */

    /* Set low vectors. */
    mrc     p15, 0, r4, c1, c0, 0
    bic     r4, r4, #(1 << 13)
    mcr     p15, 0, r4, c1, c0, 0

    /* Set NS-VBAR to ExceptionVectorsBase */
    LOAD_ADDR(r4, ExceptionVectorsBase)
    mcr     p15, 0, r4, c12, c0, 0

#else

    /* Now, the vectors could be mapped low. Fix that. */
    mrc     p15, 0, r4, c1, c0, 0
    orr     r4, r4, #(1 << 13)
    mcr     p15, 0, r4, c1, c0, 0

#endif

    /*
     * MMU initialization end. ------------------------------------
     */

mmu_initialized:
    /*
     * Zero out the frame pointer so that the kernel fp tracer
     * doesn't go farther than it needs to.
     */
    mov     r7, #0

#if __ARM_PROCESSOR_CLASS_CORTEX_A9__ && !defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    /* Enable automatic-clock gating. */
    mrc     p15, 0, r4, c15, c0, 0
    orr     r4, r4, #1
    mcr     p15, 0, r4, c15, c0, 0
#endif

    /* Enable unaligned memory access and caching */
    mrc     p15, 0, r4, c1, c0, 0
    orr     r4, r4, #(1 << 22)  /* Force unaligned accesses, fixes OMAP boot. */
    bic     r4, r4, #(1 << 1)
    orr     r4, r4, #(1 << 23)  /* Unaligned memory access */
    orr     r4, r4, #(1 << 12)  /* Enable I-cache */
    mcr     p15, 0, r4, c1, c0, 0

    /* Invalid Data/Inst TLB */
    mov     r4, #0
    mcr     p15, 0, r4, c8, c7, 0

    /* Invalidate caches */
    mcr     p15, 0, r4, c7, c5, 0

    /* Set CONTEXIDR to 0, kernel ASID. */
    mcr     p15, 0, r4, c13, c0, 1

    /* Set up initial sp. */
    LOAD_ADDR(sp, intstack_top)

    /* Boot to ARM init. */
    bx      lr

/**
 * sleep_test
 */
EnterARM(sleep_test)
    /* Get physical base. */
    ldr     r8, [r1, BOOT_ARGS_PHYSBASE]
    ldr     r9, [r1, BOOT_ARGS_VIRTBASE]
    ldr     r4, [r1, BOOT_ARGS_TOP_OF_KERNEL]

    /* Set new page tables. (kernel bootstrap page table) */
#if BOARD_CONFIG_EXYNOS4210_I9100
    orr     r6, r4, #0x08
#else
    orr     r6, r4, #0x18
#endif
    mcr     p15, 0, r6, c2, c0, 0
    mcr     p15, 0, r6, c2, c0, 1

    sub     r4, r4, r8
    add     r4, r4, r9

    /* Create boot page table entry for trampoline. */
    ldr     r10, [r1, BOOT_ARGS_MEMSIZE]
    mov     r6, #0xE
    mov     r1, #1
    orr     r6, r6, r1, lsl#10
    add     r5, r4, r8, lsr#18
    orr     r11, r8, r6
    str     r11, [r5]

    /* Clear unified TLB */
    mov     r1, #0
    mcr     p15, 0, r1, c8, c7, 0
#ifdef _ARM_ARCH_7
    isb     sy
#endif

    /* Clear MMU-EN bit in SCTLR */
    mrc     p15, 0, r11, c1, c0, 0
    bic     r11, r11, #1
#ifdef _ARM_ARCH_7
    isb     sy
#endif

    /* Jump to physical trampoline. */
    adr     r4, sleep_tramp
    sub     r4, r4, r9
    add     r4, r4, r8
    bx      r4
sleep_tramp:
    cpsid   if, #0x13
    mcr     p15, 0, r11, c1, c0, 0
    nop
    nop
    nop
    nop
    bx      r2

#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
/*
 * Exynos 4210 SMP Stage S3-a: CPU1 physical -> virtual MMU boot trampoline.
 * Entered with MMU OFF, D-cache OFF, r0 = physical address of
 * struct i9100_smp_cpu1_mailbox.
 * Mailbox layout:
 *   +0x14: boot_ttb_pa   (16 KiB aligned, cloned kernel_pmap + identity sections)
 *   +0x18: kernel_ttb_pa (kernel_pmap->pm_l1_phys)
 *   +0x1C: virt_entry    (VA of _i9100_smp_cpu1_virt_entry)
 *   +0x20: svc_stack_top (VA of CPU1 8 KiB SVC stack top)
 *   +0x24: irq_stack_top (VA of CPU1 8 KiB IRQ stack top)
 *   +0x28: vbar          (VA of _ExceptionVectorsBase)
 */
EnterARM(i9100_smp_cpu1_s3a_phys_entry)
    /* 1. Mask IRQ/FIQ/Async Abort and ensure SVC mode (0x13). */
    cpsid   aif, #0x13
    mov     r8, r0

    /* 2. Invalidate local L1 I-Cache, BTAC, and unified TLB. */
    mov     r1, #0
    mcr     p15, 0, r1, c7, c5, 0   /* ICIALLU */
    mcr     p15, 0, r1, c7, c5, 6   /* BPIALL */
    mcr     p15, 0, r1, c8, c7, 0   /* TLBIALL */
    dsb     sy
    isb     sy

    /* 3. Invalidate local L1 D-Cache by Set/Way (DCISW, no writeback). */
    mov     r1, #0
    mcr     p15, 2, r1, c0, c0, 0   /* CSSELR = L1 Data (level 0) */
    isb     sy
    mrc     p15, 1, r1, c0, c0, 0   /* CCSIDR */
    and     r2, r1, #7              /* log2(line_words) - 2 */
    add     r2, r2, #4              /* line_shift */
    ubfx    r3, r1, #3, #10         /* num_ways - 1 */
    clz     r4, r3                  /* way_shift */
    ubfx    r5, r1, #13, #15        /* num_sets - 1 */
i9100_s3a_inv_set_loop:
    mov     r6, r3
i9100_s3a_inv_way_loop:
    lsl     r7, r6, r4
    lsl     r9, r5, r2
    orr     r7, r7, r9
    mcr     p15, 0, r7, c7, c6, 2   /* DCISW */
    subs    r6, r6, #1
    bge     i9100_s3a_inv_way_loop
    subs    r5, r5, #1
    bge     i9100_s3a_inv_set_loop
    dsb     sy
    isb     sy

    /* 4. Enable Cortex-A9 ACTLR.SMP (bit 6) | ACTLR.FW (bit 0) = 0x41. */
    mrc     p15, 0, r1, c1, c0, 1
    orr     r1, r1, #0x41
    mcr     p15, 0, r1, c1, c0, 1
    isb     sy
    dsb     sy

    /* 5. Program DACR=0x55555555, CONTEXTIDR=0, TTBCR=2, TTBR0/1=boot_ttb_pa|0x4A. */
    LoadConstantToReg(0x55555555, r1)
    mcr     p15, 0, r1, c3, c0, 0   /* DACR */
    mov     r1, #0
    mcr     p15, 0, r1, c13, c0, 1  /* CONTEXTIDR = 0 */
    mov     r1, #2
    mcr     p15, 0, r1, c2, c0, 2   /* TTBCR = 2 */
    ldr     r1, [r8, #0x14]         /* boot_ttb_pa */
    orr     r1, r1, #0x4A           /* IRGN=WBWA, RGN=WBWA, S=1 */
    mcr     p15, 0, r1, c2, c0, 0   /* TTBR0 */
    mcr     p15, 0, r1, c2, c0, 1   /* TTBR1 */
    dsb     sy
    isb     sy

    /* Preload virtual entry and post-MMU state from physical mailbox. */
    ldr     r4, [r8, #0x18]         /* kernel_ttb_pa */
    ldr     r5, [r8, #0x1C]         /* virt_entry VA */
    ldr     r6, [r8, #0x20]         /* svc_stack_top VA */
    ldr     r7, [r8, #0x24]         /* irq_stack_top VA */
    ldr     r9, [r8, #0x28]         /* vbar VA (&ExceptionVectorsBase) */

    /* 6. Enable MMU + D-Cache + Branch Prediction + I-Cache (clear TRE, V, A). */
    mrc     p15, 0, r1, c1, c0, 0
    bic     r1, r1, #(1 << 28)      /* clear TRE */
    bic     r1, r1, #(1 << 13)      /* clear V (use VBAR) */
    bic     r1, r1, #(1 << 1)       /* clear A */
    orr     r1, r1, #(1 << 0)       /* M */
    orr     r1, r1, #(1 << 2)       /* C */
    orr     r1, r1, #(1 << 11)      /* Z */
    orr     r1, r1, #(1 << 12)      /* I */
    orr     r1, r1, #(1 << 22)      /* U */
    orr     r1, r1, #(1 << 23)      /* XP */
    mcr     p15, 0, r1, c1, c0, 0
    dsb     sy
    isb     sy

    /* 7. Branch atomically to virtual kernel address. */
    bx      r5

EnterARM(i9100_smp_cpu1_virt_entry)
    /* Switch TTBR0/1 to real kernel_pmap->pm_l1_phys | 0x4A and flush local TLB. */
    orr     r4, r4, #0x4A
    mcr     p15, 0, r4, c2, c0, 0   /* TTBR0 */
    mcr     p15, 0, r4, c2, c0, 1   /* TTBR1 */
    mov     r0, #0
    mcr     p15, 0, r0, c8, c7, 0   /* TLBIALL */
    dsb     sy
    isb     sy

    /* Program VBAR = &ExceptionVectorsBase. */
    mcr     p15, 0, r9, c12, c0, 0  /* VBAR */
    isb     sy

    /* Set CPU1 dedicated IRQ stack, then SVC stack. */
    cpsid   aif, #0x12
    mov     sp, r7
    cpsid   aif, #0x13
    mov     sp, r6
    mov     r7, #0
    mov     lr, #0

    /* Enter Stage S3-a virtual C routine (never returns). */
    bl      _i9100_smp_cpu1_s3a_main
i9100_s3a_hang:
    wfi
    b       i9100_s3a_hang
#endif


/*
 * Initial stack
 */
.data
.align 4
.globl _intstack_top
.globl _intstack
_intstack:
.space (8192), 0
_intstack_top:

/*
 * ARM SMP stack.
 */
.globl _debstack_top
.globl _debstack
_debstack:
.space (8192), 0
_debstack_top:

LOAD_ADDR_GEN_DEF(ExceptionVectorsBase)
LOAD_ADDR_GEN_DEF(arm_init)
LOAD_ADDR_GEN_DEF(intstack_top)
LOAD_ADDR_GEN_DEF(intstack)
LOAD_ADDR_GEN_DEF(sectionOffset)
