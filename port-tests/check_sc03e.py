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


def run_sc03e_power_test():
    cc = shutil.which("cc") or shutil.which("gcc")
    if not cc:
        print("WARN: no host C compiler for SC-03E power unit tests")
        return
    src = r"""
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define BOARD_CONFIG_EXYNOS4210_I9100 1
#define BOARD_CONFIG_EXYNOS4412_SC03E 1

#include "i9100_power.h"

struct Mock {
    uint8_t pmic[256];
    uint8_t muic[256];
    uint16_t fg[256];
    uint64_t ns;
    unsigned sleeps;
    unsigned sleep_ms_total;
    unsigned in_writes[16];
    unsigned in_write_count;
};

static int pmic_r(void *c, unsigned reg, uint8_t *out) {
    struct Mock *m = (struct Mock *)c;
    if (reg >= 256) return 0;
    *out = m->pmic[reg];
    return 1;
}
static int pmic_w(void *c, unsigned reg, uint8_t v) {
    struct Mock *m = (struct Mock *)c;
    if (reg >= 256) return 0;
    /* Hardware write-protection: ignore CNFG_01..04 writes while locked. */
    if (reg >= 0xb8 && reg <= 0xbb && (m->pmic[0xbd] & 0x0c) != 0x0c) {
        return 1;
    }
    m->pmic[reg] = v;
    if (reg == 0xc0 && m->in_write_count < 16) {
        m->in_writes[m->in_write_count++] = v;
    }
    return 1;
}
static int muic_r(void *c, unsigned reg, uint8_t *out) {
    struct Mock *m = (struct Mock *)c;
    *out = m->muic[reg & 0xff];
    return 1;
}
static int muic_w(void *c, unsigned reg, uint8_t v) {
    struct Mock *m = (struct Mock *)c;
    m->muic[reg & 0xff] = v;
    return 1;
}
static int fg_r(void *c, unsigned reg, uint16_t *out) {
    struct Mock *m = (struct Mock *)c;
    *out = m->fg[reg & 0xff];
    return 1;
}
static int adc_r(void *c, unsigned ch, unsigned *out) { (void)c; (void)ch; *out = 0; return 1; }
static int sub_r(void *c, unsigned *a, unsigned *b) { (void)c; *a = 0; *b = 0; return 1; }
static int sub_e(void *c, unsigned e) { (void)c; (void)e; return 1; }
static uint64_t now_fn(void *c) { return ((struct Mock *)c)->ns; }
static void delay_fn(void *c, unsigned ms) {
    struct Mock *m = (struct Mock *)c;
    m->sleeps++;
    m->sleep_ms_total += ms;
}

static void reset_mock(struct Mock *m) {
    memset(m, 0, sizeof(*m));
    m->ns = 1000000000ULL;
    m->fg[0x21] = 0x0012;       /* MAX17047 version */
    m->fg[0x09] = 49356;        /* ~3856 mV */
    m->fg[0xff] = 52 * 256;     /* 52% */
    m->fg[0x08] = 22 * 256;     /* 22.0 C */
    m->fg[0x0a] = (uint16_t)(-1600); /* -250 mA */
    m->fg[0x0b] = (uint16_t)(-1280); /* -200 mA */
    m->pmic[0xb2] = 0x40;       /* CHGIN_OK=1, DETBAT=0 (present) */
    m->pmic[0xb3] = 0x60;       /* CHGIN_DTLS=GOOD(3) */
    m->pmic[0xb4] = 0x08;       /* CHG_DTLS=OFF(8) */
    m->pmic[0xb7] = 0x04;       /* BUCK only, CHGR off */
    m->pmic[0xbd] = 0x00;       /* LOCKED! */
    m->pmic[0xbb] = 0x00;       /* Invalid CV */
    m->muic[0x05] = 0x41;       /* VBVOLT=1, CHGTYP=1 (USB) */
}

int main(void) {
    struct Mock m;
    struct i9100_power_state s;
    struct i9100_power_io io = {&m, pmic_r, pmic_w, fg_r, adc_r, sub_r, sub_e, muic_r, muic_w, now_fn, delay_fn};

    /* 1. Locked chip with invalid CV gets unlocked, initialized to 4.35V CV, soft-ramped to 460mA, enabled */
    reset_mock(&m);
    assert(i9100_power_init(&s, &io, 0xffffffffU) == 0);
    assert((m.pmic[0xbd] & 0x0c) == 0x0c);
    assert(m.pmic[0xb8] == 0x34);
    assert(m.pmic[0xba] == 0x00);
    assert(m.pmic[0xbb] == 0xdd);
    assert(s.current_ma == -250);
    assert(s.avg_current_ma == -200);
    assert(i9100_sc03e_chg_init[23] == 0x03); /* init_done + was_locked */

    m.in_write_count = 0;
    assert(i9100_power_poll(&s) == 0);
    assert(m.pmic[0xb7] == 0x05); /* BUCK | CHGR */
    assert(m.pmic[0xc0] == 23);   /* 460 mA */
    assert((m.pmic[0xb9] & 0x3f) == 14); /* 466 mA */
    assert(m.in_write_count >= 4 && m.in_writes[0] == 5); /* soft-charge from 100mA */
    /* Simulate hardware entering CC charging */
    m.pmic[0xb4] = 0x01;
    m.fg[0x0a] = 1600; /* +250 mA */
    assert(i9100_power_poll(&s) == 0);
    assert(s.charging == 1 && s.connected == 1 && s.current_ma == 250);

    /* 2. Preserve already-valid 4.20V CV instead of forcing 4.35V */
    reset_mock(&m);
    m.pmic[0xbd] = 0x0c;
    m.pmic[0xbb] = 0xd6; /* 3.6V MINVSYS, 4.20V CV */
    assert(i9100_power_init(&s, &io, 0xffffffffU) == 0);
    assert(m.pmic[0xbb] == 0xd6);
    assert(s.sc03e_cv_reg == 0x16);

    /* 3. TA/CDP cable (CHGTYP=3) configures 1000mA input and 1000mA CC */
    m.muic[0x05] = 0x43;
    assert(i9100_power_poll(&s) == 0);
    assert(m.pmic[0xc0] == 50);          /* 1000 mA */
    assert((m.pmic[0xb9] & 0x3f) == 30); /* 1000 mA */

    /* 4. Soft-regulation backs off input current by 100mA when CHGIN is WEAK,
     *    then steps back up to 1000mA after 6 consecutive GOOD polls. */
    m.pmic[0xb3] = 0x20; /* WEAK */
    m.pmic[0xb4] = 0x01;
    assert(i9100_power_poll(&s) == 0);
    assert(m.pmic[0xc0] == 45); /* 900 mA */
    assert(s.sc03e_soft_reg == 1 && s.sc03e_soft_reg_ma == 900);
    m.pmic[0xb3] = 0x60; /* GOOD */
    for (int g = 0; g < 6; g++) assert(i9100_power_poll(&s) == 0);
    assert(m.pmic[0xc0] == 50); /* recovered to 1000 mA */
    assert(s.sc03e_soft_reg == 0 && s.sc03e_soft_reg_ma == 0);

    /* 5. Over-temperature disables CHGR while keeping BUCK */
    m.fg[0x08] = 48 * 256; /* 48 C */
    assert(i9100_power_poll(&s) == 0);
    assert(s.reason == I9100_POWER_TEMPERATURE && s.charging == 0);
    assert(m.pmic[0xb7] == 0x04);

    /* 6. Disconnect disables CHGR while keeping BUCK */
    m.fg[0x08] = 22 * 256;
    m.pmic[0xb2] = 0x00;
    m.muic[0x05] = 0x00;
    assert(i9100_power_poll(&s) == 0);
    assert(s.connected == 0 && s.charging == 0 && m.pmic[0xb7] == 0x04);

    puts("PASS SC-03E MAX77693 power unit tests");
    return 0;
}
"""
    with tempfile.TemporaryDirectory() as td:
        cfile = Path(td) / "test_sc03e_power.c"
        binfile = Path(td) / "test_sc03e_power"
        cfile.write_text(src)
        subprocess.run([
            cc, "-O2", "-Wall", "-Wextra",
            "-DBOARD_CONFIG_EXYNOS4210_I9100=1",
            "-DBOARD_CONFIG_EXYNOS4412_SC03E=1",
            f"-I{REPO}/iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform",
            str(cfile),
            str(REPO / "iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/i9100_power.c"),
            "-o", str(binfile),
        ], check=True)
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
        "0x3F000000U",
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
    check_text("iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/i9100_mali_v2.c", [
        "BOARD_CONFIG_EXYNOS4412_SC03E",
        "0x10108U",
        "0x10200U",
        "0x26U",
        "0x28U",
        "v2_pmic_set_mask",
    ])
    check_text("pexpert/arm/i9100_cpu_hw_diag.h", [
        "SC03E_MAX77686_BUCK2CTRL1",
        "SC03E_MAX77686_BUCK2DVS1",
        "i9100_sc03e_cpufreq_set_mhz",
        "i9100_sc03e_cpufreq_pick_mhz",
    ])
    check_text("iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/i9100_power_bus.c", [
        "i9100_sc03e_max77686_read",
        "fuel == 1U && writing",
        "0x0a0U",
        "0x1a0U",
        "0x2a0U",
    ])
    check_text("iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/i9100_power.c", [
        "M77693_REG_CHG_CNFG_06",
        "M77693_CHGPROT_UNLOCK",
        "M77693_CV_4_35V",
        "sc03e_decode_fg_current_ma",
        "i9100_sc03e_chg_init",
        "i9100_sc03e_chg_live",
        "sc03e_set_in_ma",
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
        "128U*1024U*1024U",
        "words[67] == 1U && words[68] == 0U",
        "leoWidth==360 && leoHeight==640 && leoRow==1440",
        "IOSleep(2);",
        "selector == 24 && args->scalarInputCount == 2",
        "selector == 17 || selector == 18",
        "vsyncLogs++ < 8",
        "IOS7LabSurfaceSendRightClient",
        "ios7lab_acquire_surface_ref",
        "ios7lab_release_offscreen_ref",
        "I9STUB(IONetworkStack)",
        "IONetworkStackUserClient",
        "i9stub_publish_IONetworkStack(platform);",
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
        "setTimeoutUS(8000)",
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
        "sc03e_sb7_wrapbg_original",
        "0x231a4aU",
        "sc03e_sb7_fixup_original",
        "0x1e67cU",
        "sc03e_prefs7_uuid",
        "0x171f8U",
    ])
    check_text("osfmk/arm/trap.c", [
        "!thread->machine.vfp_enable && instruction != 0xfedeffe7",
    ])
    check_text("osfmk/kern/syscall_subr.c", [
        "SWITCH_OPTION_DISPATCH_CONTENTION",
        "SWITCH_OPTION_OSLOCK_DEPRESS",
        "SWITCH_OPTION_OSLOCK_WAIT",
    ])
    check_text("iokit/Kernel/IOStartIOKit.cpp", [
        "!NO_KEXTD && !defined(BOARD_CONFIG_EXYNOS4412_SC03E)",
    ])
    check_text("iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/IOS7I9100Power.cpp", [
        "class AppleHDQGasGaugeControl : public IOService",
        'setProperty("IOClass","AppleHDQGasGaugeControl");',
        "SC03E POWER published AppleHDQGasGaugeControl",
    ])
    check_text("iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/AppleARMPE.cpp", [
        "iPhone3,3",
        "N92AP",
    ])
    run_c_unit_test()
    run_sc03e_power_test()
    print("PASS all xnu-SC03E host checks")


if __name__ == "__main__":
    main()
