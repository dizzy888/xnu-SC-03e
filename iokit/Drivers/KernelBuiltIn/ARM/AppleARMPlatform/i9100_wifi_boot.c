/* SPDX-License-Identifier: BSD-2-Clause
 * Wave 19 Stage 19A: Default-OFF boot-arg gated wiring for the GT-I9100
 * BCM4330 / SDIO / WLAN pure-C core stack (sdio / bcm4330 / chip /
 * core_download / f2 / firmware / firmware_crypto / boot / pump /
 * wlan_control) into the unified mach_kernel.
 *
 * Safety contract:
 * - Default OFF (i9100wifi missing or 0): zero SDIO/GPIO/LDO17/VTF/RF
 *   hardware access, zero external SD power rail impact, zero impact on
 *   iOS 6 boot, Mali-400 GPU Stage 3, display_zc, MobileCal F3,
 *   MobileSafari, ALS, Haptic, Inertial Sensors, Audio, Camera,
 *   Bluetooth, or MFC.
 * - Enabled (i9100wifi=1): validates the U1 board profile and binds SDIO,
 *   F2, BCM4330, chip, core download, firmware layout/NVRAM, boot, WLAN
 *   control, and pump default-OFF gates to BOUND using zero-I/O stub
 *   callbacks; NEVER writes SDIO/GPIO/LDO17/VTF/RF hardware, NEVER loads
 *   or launches firmware, zero heap allocation, bounded execution, and
 *   never panics.
 * - Exposes read-only diagnostic state via global symbol i9100_wifi_diag. */
#include "i9100_wifi_boot.h"
#include "i9100_peripheral_board.h"
#include "i9100_sdio.h"
#include "i9100_bcm4330.h"
#include "i9100_bcm_chip.h"
#include "i9100_bcm_core_download.h"
#include "i9100_bcm_f2.h"
#include "i9100_bcm_firmware.h"
#include "i9100_bcm_boot.h"
#include "i9100_bcm_pump.h"
#include "i9100_wlan_control.h"
#include <string.h>

struct i9100_wifi_boot_io_ctx {
 uint32_t sdio_read_ops;
 uint32_t sdio_write_ops;
 uint32_t delay_ops;
 uint32_t sha256_ops;
 uint32_t ethernet_ops;
 uint32_t sdio_lock_depth;
 uint32_t f2_lock_depth;
 uint32_t wlan_lock_depth;
 uint32_t pump_lock_depth;
 uint64_t synthetic_ns;
};

volatile struct i9100_wifi_boot_info i9100_wifi_diag = {
 I9100_WIFI_BOOT_MAGIC,
 I9100_WIFI_BOOT_VERSION,
 0U, 0U, I9100_WIFI_BOOT_OFF, 0U, 0,
 0U,
 0U, 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U, 0U,
 0U, 0U, 0U, 0U, 0U,
 0U, 0U, 0U, 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U, 0U, 0U,
 0U
};

static struct i9100_wifi_boot_io_ctx wifi_io_ctx;
static struct i9100_sdio wifi_sdio;
static struct i9100_bcm_f2 wifi_f2;
static struct i9100_bcm4330 wifi_bcm;
static struct i9100_bcm_chip wifi_chip;
static struct i9100_bcm_firmware wifi_fw;
static struct i9100_bcm_boot wifi_boot;
static struct i9100_wlan_control wifi_wlan;
static struct i9100_bcm_pump wifi_pump;
static uint32_t wifi_boot_done;

static uint8_t wifi_stub_sdio_read8(void *cookie, unsigned offset)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 (void)offset;
 if (ctx)
  ctx->sdio_read_ops++;
 return 0U;
}

static uint16_t wifi_stub_sdio_read16(void *cookie, unsigned offset)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 (void)offset;
 if (ctx)
  ctx->sdio_read_ops++;
 return 0U;
}

static uint32_t wifi_stub_sdio_read32(void *cookie, unsigned offset)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 (void)offset;
 if (ctx)
  ctx->sdio_read_ops++;
 return 0U;
}

static void wifi_stub_sdio_write8(void *cookie, unsigned offset, uint8_t value)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->sdio_write_ops++;
}

static void wifi_stub_sdio_write16(void *cookie, unsigned offset, uint16_t value)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->sdio_write_ops++;
}

static void wifi_stub_sdio_write32(void *cookie, unsigned offset, uint32_t value)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->sdio_write_ops++;
}

static int wifi_stub_sdio_lock(void *cookie)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 if (!ctx || ctx->sdio_lock_depth)
  return -1;
 ctx->sdio_lock_depth = 1U;
 return 0;
}

static void wifi_stub_sdio_unlock(void *cookie)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 if (ctx && ctx->sdio_lock_depth)
  ctx->sdio_lock_depth = 0U;
}

static int wifi_stub_f2_lock(void *cookie)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 if (!ctx || ctx->f2_lock_depth)
  return -1;
 ctx->f2_lock_depth = 1U;
 return 0;
}

static void wifi_stub_f2_unlock(void *cookie)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 if (ctx && ctx->f2_lock_depth)
  ctx->f2_lock_depth = 0U;
}

static int wifi_stub_wlan_lock(void *cookie)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 if (!ctx || ctx->wlan_lock_depth)
  return -1;
 ctx->wlan_lock_depth = 1U;
 return 0;
}

static void wifi_stub_wlan_unlock(void *cookie)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 if (ctx && ctx->wlan_lock_depth)
  ctx->wlan_lock_depth = 0U;
}

static int wifi_stub_pump_lock(void *cookie)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 if (!ctx || ctx->pump_lock_depth)
  return -1;
 ctx->pump_lock_depth = 1U;
 return 0;
}

static void wifi_stub_pump_unlock(void *cookie)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 if (ctx && ctx->pump_lock_depth)
  ctx->pump_lock_depth = 0U;
}

static uint64_t wifi_stub_now_ns(void *cookie)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 if (!ctx)
  return 0ULL;
 ctx->synthetic_ns += 1000ULL;
 return ctx->synthetic_ns;
}

static int wifi_stub_delay_us(void *cookie, uint32_t us)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 (void)us;
 if (ctx)
  ctx->delay_ops++;
 return I9100_SDIO_DISABLED;
}

static int wifi_stub_sha256(void *cookie, const void *buf, uint32_t bytes, uint8_t digest[32])
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 (void)buf;
 (void)bytes;
 (void)digest;
 if (ctx)
  ctx->sha256_ops++;
 return I9100_BCM_FW_DISABLED;
}

static int wifi_stub_ethernet(void *cookie, const uint8_t *frame, unsigned bytes, unsigned priority)
{
 struct i9100_wifi_boot_io_ctx *ctx = (struct i9100_wifi_boot_io_ctx *)cookie;
 (void)frame;
 (void)bytes;
 (void)priority;
 if (ctx)
  ctx->ethernet_ops++;
 return I9100_PUMP_DISABLED;
}

static void wifi_sync_io_counters(void)
{
 i9100_wifi_diag.sdio_read_ops = wifi_io_ctx.sdio_read_ops;
 i9100_wifi_diag.sdio_write_ops = wifi_io_ctx.sdio_write_ops;
 i9100_wifi_diag.delay_ops = wifi_io_ctx.delay_ops;
 i9100_wifi_diag.sha256_ops = wifi_io_ctx.sha256_ops;
 i9100_wifi_diag.ethernet_ops = wifi_io_ctx.ethernet_ops;
}

int i9100_wifi_boot_init(int boot_arg_present, uint32_t boot_arg_value)
{
 static const uint8_t sample_mac[6] = { 0x02U, 0x00U, 0x00U, 0x00U, 0x91U, 0x00U };
 static const uint8_t sample_nvram[] = "macaddr=02:00:00:00:91:00\0";
 struct i9100_sdio_io sdio_io;
 struct i9100_f2_io f2_io;
 struct i9100_bcm_io bcm_io;
 struct i9100_bcm_fw_layout fw_layout;
 struct i9100_bcm_fw_profile fw_profile;
 struct i9100_bcm_fw_integrity fw_integrity;
 struct i9100_wlan_io wlan_io;
 struct i9100_pump_io pump_io;
 uint8_t dummy_reg = 0U;
 int rc;

 i9100_wifi_diag.magic = I9100_WIFI_BOOT_MAGIC;
 i9100_wifi_diag.version = I9100_WIFI_BOOT_VERSION;
 i9100_wifi_diag.init_calls++;

 if (wifi_boot_done)
  return i9100_wifi_diag.last_error;

 i9100_wifi_diag.boot_arg_present = boot_arg_present ? 1U : 0U;
 i9100_wifi_diag.boot_arg_value = boot_arg_present ? boot_arg_value : 0U;

 if (!boot_arg_present || boot_arg_value == 0U) {
  i9100_wifi_diag.state = I9100_WIFI_BOOT_OFF;
  i9100_wifi_diag.stage = 0U;
  i9100_wifi_diag.last_error = 0;
  wifi_sync_io_counters();
  wifi_boot_done = 1U;
  return 0;
 }

 if (boot_arg_value != 1U) {
  i9100_wifi_diag.state = I9100_WIFI_BOOT_MALFORMED;
  i9100_wifi_diag.stage = 0U;
  i9100_wifi_diag.last_error = I9100_SDIO_DISABLED;
  wifi_sync_io_counters();
  wifi_boot_done = 1U;
  return I9100_SDIO_DISABLED;
 }

 memset(&wifi_io_ctx, 0, sizeof(wifi_io_ctx));
 memset(&wifi_sdio, 0, sizeof(wifi_sdio));
 memset(&wifi_f2, 0, sizeof(wifi_f2));
 memset(&wifi_bcm, 0, sizeof(wifi_bcm));
 memset(&wifi_chip, 0, sizeof(wifi_chip));
 memset(&wifi_fw, 0, sizeof(wifi_fw));
 memset(&wifi_boot, 0, sizeof(wifi_boot));
 memset(&wifi_wlan, 0, sizeof(wifi_wlan));
 memset(&wifi_pump, 0, sizeof(wifi_pump));

 /* Stage 1: Validate U1 board peripheral profile */
 i9100_wifi_diag.stage = 1U;
 rc = i9100_u1_profile_validate();
 if (rc != 0)
  goto fault;
 i9100_wifi_diag.profile_ok = 1U;

 /* Stage 2: SDIO + F2 adapter + BCM4330 transport init & default-OFF gates */
 i9100_wifi_diag.stage = 2U;
 memset(&sdio_io, 0, sizeof(sdio_io));
 sdio_io.cookie = &wifi_io_ctx;
 sdio_io.read8 = wifi_stub_sdio_read8;
 sdio_io.read16 = wifi_stub_sdio_read16;
 sdio_io.read32 = wifi_stub_sdio_read32;
 sdio_io.write8 = wifi_stub_sdio_write8;
 sdio_io.write16 = wifi_stub_sdio_write16;
 sdio_io.write32 = wifi_stub_sdio_write32;
 sdio_io.lock = wifi_stub_sdio_lock;
 sdio_io.unlock = wifi_stub_sdio_unlock;
 sdio_io.now_ns = wifi_stub_now_ns;
 sdio_io.delay_us = wifi_stub_delay_us;

 rc = i9100_sdio_init(&wifi_sdio, &sdio_io, 50000000U);
 if (rc != 0)
  goto fault;
 i9100_wifi_diag.sdio_initialized = wifi_sdio.initialized;
 i9100_wifi_diag.sdio_active = wifi_sdio.active;
 i9100_wifi_diag.sdio_fault = wifi_sdio.fault;

 rc = i9100_sdio_cmd52(&wifi_sdio, 0, 0U, 0U, &dummy_reg);
 if (rc != I9100_SDIO_DISABLED)
  goto fault;
 i9100_wifi_diag.sdio_default_off_ok = 1U;

 memset(&f2_io, 0, sizeof(f2_io));
 f2_io.cookie = &wifi_io_ctx;
 f2_io.lock = wifi_stub_f2_lock;
 f2_io.unlock = wifi_stub_f2_unlock;
 f2_io.now_ns = wifi_stub_now_ns;
 f2_io.delay_us = wifi_stub_delay_us;

 rc = i9100_bcm_f2_init(&wifi_f2, &wifi_sdio, &f2_io);
 if (rc != 0)
  goto fault;
 i9100_wifi_diag.f2_initialized = wifi_f2.initialized;
 i9100_wifi_diag.f2_enabled = wifi_f2.enabled;

 memset(&bcm_io, 0, sizeof(bcm_io));
 rc = i9100_bcm_f2_get_io(&wifi_f2, &bcm_io);
 if (rc != 0)
  goto fault;
 i9100_wifi_diag.f2_io_ok = 1U;

 rc = i9100_bcm_init(&wifi_bcm, &bcm_io);
 if (rc != 0)
  goto fault;
 i9100_wifi_diag.bcm_initialized = wifi_bcm.initialized;
 i9100_wifi_diag.bcm_enabled = wifi_bcm.enabled;
 i9100_wifi_diag.bcm_protocol_ready = wifi_bcm.protocol_ready;

 rc = i9100_bcm_protocol_start(&wifi_bcm, 4U, 1U);
 if (rc != I9100_BCM_DISABLED)
  goto fault;
 i9100_wifi_diag.bcm_default_off_ok = 1U;

 /* Stage 3: BCM4330 chip + core download default-OFF gates (zero I/O) */
 i9100_wifi_diag.stage = 3U;
 rc = i9100_bcm_chip_init(&wifi_chip, &wifi_bcm);
 if (rc != 0)
  goto fault;
 i9100_wifi_diag.chip_initialized = wifi_chip.initialized;
 i9100_wifi_diag.chip_probed = wifi_chip.probed;
 i9100_wifi_diag.chip_ram_ready = wifi_chip.ram_ready;

 rc = i9100_bcm_chip_probe(&wifi_chip, 0, 0);
 if (rc != I9100_BCM_CHIP_DISABLED)
  goto fault;
 i9100_wifi_diag.chip_default_off_ok = 1U;

 rc = i9100_bcm_core_download_prepare(&wifi_chip, 0);
 if (rc != I9100_BCM_CHIP_ARGUMENT)
  goto fault;
 i9100_wifi_diag.core_download_default_off_ok = 1U;

 /* Stage 4: Firmware layout math + NVRAM validation + FW default-OFF gate */
 i9100_wifi_diag.stage = 4U;
 memset(&fw_layout, 0, sizeof(fw_layout));
 rc = i9100_bcm_fw_make_layout(294912U, 7U, 245760U, 1024U, &fw_layout);
 if (rc != 0 || fw_layout.token == 0U || fw_layout.token_address != (294912U - 4U))
  goto fault;
 i9100_wifi_diag.fw_layout_ok = 1U;
 i9100_wifi_diag.fw_nvram_address = fw_layout.nvram_address;
 i9100_wifi_diag.fw_token_address = fw_layout.token_address;
 i9100_wifi_diag.fw_token = fw_layout.token;

 rc = i9100_bcm_nvram_validate(sample_nvram, (uint32_t)sizeof(sample_nvram), sample_mac);
 if (rc != 0)
  goto fault;
 i9100_wifi_diag.nvram_validate_ok = 1U;

 memset(&fw_profile, 0, sizeof(fw_profile));
 memset(&fw_integrity, 0, sizeof(fw_integrity));
 fw_integrity.cookie = &wifi_io_ctx;
 fw_integrity.sha256 = wifi_stub_sha256;
 rc = i9100_bcm_fw_init(&wifi_fw, 0, &wifi_chip, &fw_profile, &fw_integrity);
 if (rc != I9100_BCM_FW_DISABLED)
  goto fault;
 i9100_wifi_diag.fw_default_off_ok = 1U;

 /* Stage 5: BCM boot + WLAN control + pump default-OFF gates (zero I/O) */
 i9100_wifi_diag.stage = 5U;
 rc = i9100_bcm_boot_init(&wifi_boot, 0, &wifi_fw, &wifi_f2, 1U);
 if (rc != I9100_BCM_BOOT_DISABLED)
  goto fault;
 i9100_wifi_diag.bcm_boot_default_off_ok = 1U;

 memset(&wlan_io, 0, sizeof(wlan_io));
 wlan_io.cookie = &wifi_io_ctx;
 wlan_io.lock = wifi_stub_wlan_lock;
 wlan_io.unlock = wifi_stub_wlan_unlock;
 wlan_io.now_ns = wifi_stub_now_ns;
 rc = i9100_wlan_control_init(&wifi_wlan, 0, &wifi_bcm, &wlan_io, 1U);
 if (rc != I9100_WLAN_DISABLED)
  goto fault;
 i9100_wifi_diag.wlan_default_off_ok = 1U;

 memset(&pump_io, 0, sizeof(pump_io));
 pump_io.cookie = &wifi_io_ctx;
 pump_io.lock = wifi_stub_pump_lock;
 pump_io.unlock = wifi_stub_pump_unlock;
 pump_io.ethernet = wifi_stub_ethernet;
 rc = i9100_bcm_pump_init(&wifi_pump, 0, &wifi_boot, &wifi_wlan, &pump_io);
 if (rc != I9100_PUMP_DISABLED)
  goto fault;
 i9100_wifi_diag.pump_default_off_ok = 1U;

 /* Stage 6: Bound cleanly with zero hardware I/O */
 i9100_wifi_diag.stage = 6U;
 i9100_wifi_diag.state = I9100_WIFI_BOOT_BOUND;
 i9100_wifi_diag.last_error = 0;
 wifi_sync_io_counters();
 wifi_boot_done = 1U;
 return 0;

fault:
 i9100_wifi_diag.state = I9100_WIFI_BOOT_FAULT;
 i9100_wifi_diag.last_error = rc ? rc : I9100_SDIO_IO;
 wifi_sync_io_counters();
 wifi_boot_done = 1U;
 return i9100_wifi_diag.last_error;
}

#ifndef KERNEL
void i9100_wifi_boot_reset_for_test(void)
{
 memset((void *)&i9100_wifi_diag, 0, sizeof(i9100_wifi_diag));
 i9100_wifi_diag.magic = I9100_WIFI_BOOT_MAGIC;
 i9100_wifi_diag.version = I9100_WIFI_BOOT_VERSION;
 i9100_wifi_diag.state = I9100_WIFI_BOOT_OFF;
 memset(&wifi_io_ctx, 0, sizeof(wifi_io_ctx));
 memset(&wifi_sdio, 0, sizeof(wifi_sdio));
 memset(&wifi_f2, 0, sizeof(wifi_f2));
 memset(&wifi_bcm, 0, sizeof(wifi_bcm));
 memset(&wifi_chip, 0, sizeof(wifi_chip));
 memset(&wifi_fw, 0, sizeof(wifi_fw));
 memset(&wifi_boot, 0, sizeof(wifi_boot));
 memset(&wifi_wlan, 0, sizeof(wifi_wlan));
 memset(&wifi_pump, 0, sizeof(wifi_pump));
 wifi_boot_done = 0U;
}
#endif
