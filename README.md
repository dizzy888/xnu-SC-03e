# XNU for Samsung Galaxy S III alpha (SC-03E / Exynos 4412)

Darwin/XNU 2422 (iOS 7.1.2 era) ARMv7 port for the NTT docomo Samsung Galaxy S III alpha (`SC-03E`, `EXYNOS4412_SC03E`, Exynos 4412 Quad Cortex-A9, 2 GiB RAM, 720×1280 HD Super AMOLED S6E8AA0 MIPI-DSI, Mali-400 MP4 GPU), bringing full feature parity with `xnu-S2I9100` (Wave 53B).

## Architecture & Hardware Adaptation

`EXYNOS4412_SC03E` inherits every Cortex-A9 / iOS 7.1.2 kernel ABI, Mach/BSD/IOKit, and Mali GL shim fix from `EXYNOS4210_I9100` (`-DBOARD_CONFIG_EXYNOS4210_I9100=1 -DBOARD_CONFIG_EXYNOS4412_SC03E=1`) and overrides Exynos 4412 / SC-03E hardware paths under `BOARD_CONFIG_EXYNOS4412_SC03E`:

- **Early MMU & Memory Layout (`osfmk/arm/locore.s`, `pexpert/arm/pe_exynos4210_i9100.c`)**: 491 MiB XNU RAM window (`0x40000000..0x5EB00000`), identity-mapped 4 MiB 720×1280 framebuffer (`0x5EC00000..0x5EFFFFFF`) plus retained forensic cell (`0x5F000000`).
- **Display & Compositor (`pe_exynos4210_i9100.c`, `IOS7LeoDisplay.cpp`, `i9100_cache_policy.h`, `pmap.c`)**: Native 720×1280 ARGB8888 (`rowBytes=2880`) over S-Boot's live FIMD0/MIPI-DSIM0 RGB Video Mode window (zero I80 trigger writes, zero LD9040 SPI writes), ARMv7 Normal Non-Cacheable (Write-Combining) framebuffer mapping (`0x5EC00000..0x5EFFFFFF`), dirty-row shadow blitting (`sc03e_copy_frame_dirty`, reducing blit time from `46.6 ms` to `~12 ms`), 15 Hz (`66.7 ms`) single-core VSync pacing, iOS 7 `IOSurfaceCreate` XML support, blank `surface=0` SwapEnd handling, and a 48 MiB display surface budget.
- **Storage & Volatile COW (`sc03e_sdhci.c`, `IOS7I9100SDMMC.cpp`, `IOS7LeoHFSFile.cpp`, `sc03e_hfs_grow.c`)**: Direct SDHCI2 (`0x12530000`) 4-bit 24 MHz + `CMD18` Auto-CMD12 multi-block burst (~5.36 MiB/s with automatic 1-bit/12 MHz fallback) with clean-journal FAT32 HFSX locator (`FL32_ALLOW_CLEAN_JOURNAL`) and 32 MiB volatile RAM-COW free-space growth (`sc03e_hfs_grow`) for 0-free-block `/IOS7/ROOTFS.HFS` images.
- **USB CDC ACM & `FRM2` Live Capture (`pexpert/arm/i9100_usbcdc.c`, `i9100_frame2_rle16.h`)**: Exynos 4412 USB2 PHY init (`SYSREG+0x21C=0`, `PHYCLK=0x5`, `PHYPWR&=~0x29`, `PHYRST=0x7->0`), `I9CTL1` control/forensics protocol, and `frame2` 720×1280 RLE16 capture directly from mapped `i9100_fb_map`.
- **Touch & Buttons (`i9100_power_bus.c`, `i9100_touch_gpio.c`, `i9100_touch.c`, `i9100_home.h`, `IOS7LeoTouchWire.h`, `IOS7LeoHIDTouch.cpp`)**: MAX77686 LDO23/LDO24 rail enable (`3.3V`/`1.8V`) + Melfas MMS114/MMS144 (`slave 0x48`, `GPA1[2:3]` I2C, `GPM2[3]` INT, native `720×1280` digitizer wire + live virtual HID test injection), Home `GPX0(1)`, Power `GPX2(7)`.
- **iOS 7.1.2 (`11D257`) Kernel ABI & Userland Bring-Up (`AppleARMPE.cpp`, `osfmk/kern/ios7lab_read_wire.h`, `osfmk/ipc/mach_msg.c`, `osfmk/arm/trap.c`, `bsd/dev/arm/unix_syscalls.c`, `bsd/kern/proc_info.c`, `osfmk/vm/vm_fault.c`, `bsd/kern/kern_proc.c`)**:
  - `iPhone3,3` / `N92AP` platform identity under `ios7lab_vmabi=1` (keeps `mediaserverd`, `locationd`, and `SpringBoard` alive).
  - 64-bit `mach_vm_read` (MIG 4804) wire adapter for `libxpc`, `PROC_PIDUNIQIDENTIFIERINFO` (17) / `PROC_PIDT_BSDINFOWITHUNIQID` (18), `cs_enforcement_disable=1` + `csops_audittoken` (`CS_OPS_STATUS`/`CS_OPS_CDHASH`), `ENOSYS` fallback for unimplemented syscalls, and `sleh_undef` `udf #254` trap fix.
  - Hardwareless daemon respawn guard (`i9100_respawn_guard.h` for `CommCenter`/`BTServer`/`mDNSResponder`) paired with dead-`launchd`-port XPC drop (`ipc_kmsg_destroy` for stuck `'w00t'` / `0x10000000..0x30000000` messages from `SpringBoard`/`Setup`), booting cleanly into live 720×1280 iOS 7.1.2 UI (`SpringBoard`, `Setup`, status bar, real battery telemetry, and interactive HID touch/home events).
- **Mali-400 MP4 GPU (`i9100_mali.c`, `IOS7I9100Mali.cpp`)**: Exynos 4412 `MPLL_CON0` (`CMU+0x10108`), `CLKSRC_DMC` bit 12, and MAX77686 `BUCK4` (`slave 0x09` on `GPD0[2:3]`) `vdd_g3d` regulator control, supporting GPU31 4-PP self-test, Mali V2 ABI, and Mali GL shim.
- **Power Telemetry (`i9100_power_bus.c`, `i9100_power.c`, `IOS7I9100Power.cpp`)**: Read-only telemetry from MAX17047 fuel gauge (`slave 0x36` on `GPF1[5:4]`) and MAX77693 charger (`slave 0x66` on `GPM2[0:1]`).
- **GIC, PL310 L2 & SMP (`i9100_timer.c`, `i9100_pl310.c`, `i9100_smp.{h,c}`)**: Exynos 4412 `0x4000` GIC per-CPU stride, Non-Secure TrustZone `SMC_CMD_L2X0*` PL310 enablement, and Exynos 4412 NS SYSRAM (`0x0204F020`) + direct `SMC_CMD_CPU1BOOT` (skipping Secure-only `MVBAR` read).
- **Safe Panic Recovery (`pe_exynos4210_i9100.c`)**: Routes panic recovery to `INFORM3=0x12345670` (stock Android `BOOT`) instead of Download mode.

## Build (Linux Host)

```sh
bash tools/build-sc03e.sh
```

Or build both kernel and loader together:

```sh
python3 ../uniloader-SC03E/scripts/build-sc03e.py --xnu . --jobs 6
```
