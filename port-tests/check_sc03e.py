#!/usr/bin/env python3
"""Host-side unit & invariant verification suite for xnu-SC03E (Exynos 4412 / SC-03E)."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

REPO = Path(__file__).resolve().parents[1]


def check_text(rel: str, required: list[str], forbidden: list[str] = ()):
    text = (REPO / rel).read_text(encoding="utf-8", errors="replace")
    for needle in required:
        assert needle in text, f"{rel}: missing required snippet: {needle!r}"
    for bad in forbidden:
        assert bad not in text, f"{rel}: contains forbidden snippet: {bad!r}"


def run_c_unit_test():
    cxx = shutil.which("c++") or shutil.which("g++")
    if not cxx:
        print("WARN: no host C++ compiler for unit tests")
        return
    src = r"""
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define BOARD_CONFIG_EXYNOS4210_I9100 1
#define BOARD_CONFIG_EXYNOS4412_SC03E 1

#include "pexpert/arm/i9100_frame2_rle16.h"
#include "pexpert/arm/i9100_framebuffer_copy.h"
#include "iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/I9100InputTest.h"
#include "iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/IOS7LeoTouchWire.h"
#include "iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/i9100_home.h"

static size_t copied_bytes = 0;
static void mock_copy(void *dst, const void *src, uint32_t n) {
    memcpy(dst, src, n);
    copied_bytes += n;
}

int main(void) {
    /* 1. FRM2 dimensions must be 720x1280 on SC-03E */
    assert(I9100_FRM2_FB_W == 720U);
    assert(I9100_FRM2_FB_H == 1280U);

    /* 2. Framebuffer burst copy must be 720x1280x4 = 3,686,400 bytes */
    assert(I9100_COPY_ROW_BYTES == 2880U);
    assert(I9100_COPY_HEIGHT == 1280U);
    assert(I9100_COPY_FB_BYTES == 3686400U);
    static uint8_t src[3686400];
    static uint8_t dst[3686400];
    memset(src, 0x5A, sizeof(src));
    assert(i9100_copy_frame(dst, src, sizeof(src), 2880U, mock_copy) == 1);
    assert(copied_bytes == 3686400U);
    assert(dst[0] == 0x5A && dst[sizeof(dst) - 1] == 0x5A);
    assert(i9100_copy_frame(dst, src, 1536000U, 1920U, mock_copy) == 0);

    /* 3. Input test bounds accept full 720x1280 and reject >=720 / >=1280 */
    assert(i9100_input_valid(0, 0, 719, 1279, 200) == 1);
    assert(i9100_input_valid(720, 0, 100, 100, 200) == 0);
    assert(i9100_input_valid(0, 1280, 100, 100, 200) == 0);

    /* 4. HID Touch wire normalizes 719 -> 65536 and 1279 -> 65536 */
    struct LeoHIDPacket pkt;
    assert(leo_touch_make_hid_packet(719U, 1279U, 1U, 0, 1000ULL, 1ULL, &pkt) == 1);
    assert(pkt.hand.x == 65536 && pkt.hand.y == 65536);
    assert(leo_touch_make_hid_packet(720U, 1279U, 1U, 0, 1000ULL, 1ULL, &pkt) == 0);

    /* 5. SC-03E Home key is GPX0(1) @0xC00 bit 1; Power key is GPX2(7) @0xC40 bit 7 */
    assert(I9100_HOME_CON == 0xc00U);
    assert(I9100_HOME_DAT == 0xc04U);
    assert(i9100_home_down(0U) == 1U);
    assert(i9100_home_down(1U << 1) == 0U);
    assert(i9100_power_key_down(0U) == 1U);
    assert(i9100_power_key_down(1U << 7) == 0U);

    puts("PASS SC-03E C unit tests");
    return 0;
}
"""
    with tempfile.TemporaryDirectory() as td:
        cfile = Path(td) / "test_sc03e.cpp"
        binfile = Path(td) / "test_sc03e"
        cfile.write_text(src)
        subprocess.run([cxx, "-O2", "-Wall", "-Wextra", f"-I{REPO}", str(cfile), "-o", str(binfile)], check=True)
        subprocess.run([str(binfile)], check=True)


def main():
    check_text("makedefs/MakeInc.def", [
        "EXYNOS4412_SC03E",
        "ARCH_FLAGS_ARM_EXYNOS4412_SC03E = --target=armv7-apple-darwin -mthumb -DBOARD_CONFIG_EXYNOS4210_I9100=1",
    ])
    check_text("osfmk/arm/locore.s", ["0x5EC00000", "0x5ED00000", "0x5EE00000", "0x5EF00000", "0x5F000000"])
    check_text("osfmk/arm/i9100_pl310.c", ["BOARD_CONFIG_EXYNOS4412_SC03E", "smc #0"])
    check_text("osfmk/arm/i9100_smp.h", ["0x0204F000U", "0x00000020U"])
    check_text("osfmk/arm/i9100_smp.c", ["BOARD_CONFIG_EXYNOS4412_SC03E", "smp_exynos_smc(I9100_SMC_CMD_CPU1BOOT"])
    check_text("pexpert/arm/i9100_timer.c", ["BOARD_CONFIG_EXYNOS4412_SC03E", "I9100_GIC_CPU_PERCPU_OFFSET 0x4000U"])
    check_text("pexpert/arm/i9100_usbcdc.c", ["I9100_SYSREG_PA", "i9100_fb_map", "'S',0,'C',0,'0',0,'3',0,'E'"])
    check_text("pexpert/arm/pe_exynos4210_i9100.c", [
        "I9100_PANEL_W         720U",
        "I9100_PANEL_H         1280U",
        "I9100_TRACE_CELL_PA   0x5F000000U",
        "0x1EB00000U",
        "0x12345670U",
    ])
    check_text("iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/IOS7LeoHFSFile.cpp", [
        "sc03e_hfs_grow.h",
        "FL32_ALLOW_CLEAN_JOURNAL",
        "sc03e_hfs_grow(&cow",
    ])
    check_text("iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/IOS7I9100SDMMC.cpp", [
        "BOARD_CONFIG_EXYNOS4412_SC03E",
        "probeCardOnce",
    ])
    check_text("iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/i9100_mali.c", [
        "0x10108",
        "0x10200",
        "0x26",
        "0x28",
    ])
    check_text("iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/i9100_power_bus.c", [
        "i9100_sc03e_max77686_read",
        "fuel == 1U && writing",
        "0x0a0U",
        "0x1a0U",
        "0x2a0U",
    ])
    check_text("osfmk/vm/vm_fault.c", [
        "defined(BOARD_CONFIG_EXYNOS4412_SC03E)",
        'PE_parse_boot_argn("cs_enforcement_disable"',
    ])
    check_text("bsd/kern/kern_proc.c", [
        "CS_OPS_STATUS",
        "CS_OPS_CDHASH",
    ])
    check_text("bsd/kern/proc_info.c", [
        "PROC_PIDUNIQIDENTIFIERINFO",
        "PROC_PIDT_BSDINFOWITHUNIQID",
    ])
    check_text("osfmk/kern/ipc_kobject.c", [
        "ios7lab_read_wire.h",
    ])
    check_text("osfmk/ipc/mach_msg.c", [
        "0x1c2e00U",
        "0x0fa300U",
        "0x0007e0U",
        "0x002400U",
        "0x0028ffU",
        "ip_destination",
        "sc03e_port_held_by_launchd",
        "sc03e_fail_xpc_dest",
        "sc03e_dead_launchd_ports",
        "0x77303074U",
        "ipc_kmsg_destroy",
    ])
    check_text("iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/IOS7LeoDisplay.cpp", [
        "ios6NoopCommit = true;",
        "surface == 0 &&",
        "IOSurfacePlaneInfo",
        "48U*1024U*1024U",
        "leoWidth==360 && leoHeight==640 && leoRow==1440",
        "IOSleep(25);",
    ])
    check_text("pexpert/arm/pe_exynos4210_i9100.c", [
        "sc03e_copy_frame_dirty",
        "sc03e_expand_360x640_dirty",
        "sc03e_display_power_hook",
        "sc03ecanvas360",
    ])
    check_text("iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/IOS7LeoHIDTouch.cpp", [
        'setProperty("PrimaryUsagePage",13,32);setProperty("PrimaryUsage",12,32);',
        'removeProperty("ReportInterval");',
        "setTimeoutMS(16)",
    ])
    check_text("osfmk/arm/i9100_cache_policy.h", [
        "0x5EC00000U",
        "I9100_L2_NORMAL_NC",
    ])
    check_text("osfmk/arm/pmap.c", [
        "0x5EC00000U",
        "I9100_L2_NORMAL_NC",
    ])
    check_text("bsd/dev/arm/unix_syscalls.c", [
        "SC03E nosys->ENOSYS",
        "code >= NUM_SYSENT",
    ])
    check_text("bsd/dev/arm/i9100_setup_dev_finish.h", [
        "sc03e_setup7_dev_finish_uuid",
        "sc03e_sb7_dev_finish_uuid",
        "0x3bb4U",
        "0x3128U",
        "0x64efcU",
        "0x76d98U",
        "0x760a0U",
        "0x09bf1cU",
        "0x09bfc8U",
    ])
    check_text("osfmk/arm/trap.c", [
        "!thread->machine.vfp_enable && instruction != 0xfedeffe7",
    ])
    check_text("osfmk/kern/syscall_subr.c", [
        "SWITCH_OPTION_DISPATCH_CONTENTION",
        "SWITCH_OPTION_OSLOCK_DEPRESS",
        "SWITCH_OPTION_OSLOCK_WAIT",
    ])
    check_text("iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/AppleARMPE.cpp", [
        "iPhone3,3",
        "N92AP",
    ])
    run_c_unit_test()
    print("PASS all xnu-SC03E host checks")


if __name__ == "__main__":
    main()
