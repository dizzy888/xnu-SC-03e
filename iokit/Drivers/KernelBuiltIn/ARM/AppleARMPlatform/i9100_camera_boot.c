/* SPDX-License-Identifier: BSD-2-Clause
 * Wave 18 Stage 18A-2: Default-OFF boot-arg gated wiring for the GT-I9100
 * Camera pure-C protocol and single-slot capture core (M5MO/S5K5BAFX +
 * CSIS + FIMC + Video Layout + DMA guard) into the unified mach_kernel.
 *
 * Safety contract:
 * - Default OFF (i9100camera missing or 0): zero MMIO/I2C/GPIO/DMA access,
 *   zero impact on iOS 6 boot, Mali-400 GPU Stage 3, display_zc, MobileCal F3,
 *   MobileSafari, ALS, Haptic, Inertial Sensors, or Audio.
 * - Enabled (i9100camera=1): validates the U1 board profile and binds M5MO,
 *   S5K5BAFX, CSIS, FIMC, guarded DMA buffer, and YUYV video layout to
 *   disabled/inactive BOUND state using zero-I/O stub callbacks; NEVER powers
 *   camera sensors, NEVER writes Flash/ISP, NEVER touches GPIO/I2C/MMIO,
 *   zero heap allocation, bounded execution, and never panics.
 * - Exposes read-only diagnostic state via global symbol i9100_camera_diag. */
#include "i9100_camera_boot.h"
#include "i9100_peripheral_board.h"
#include "i9100_camera_protocol.h"
#include "i9100_camera_engine_io.h"
#include "i9100_csis.h"
#include "i9100_fimc.h"
#include "i9100_video_layout.h"
#include "i9100_dma_guard.h"
#include <string.h>

struct i9100_camera_boot_io_ctx {
 uint32_t mmio_read_ops;
 uint32_t mmio_write_ops;
 uint32_t i2c_io_ops;
 uint32_t claim_ops;
 uint32_t delay_ops;
 uint32_t barrier_ops;
 uint32_t dma_sync_ops;
 uint64_t synthetic_ns;
};

struct i9100_camera_stub_token {
 struct i9100_camera_boot_io_ctx *ctx;
 uint32_t tag;
};

volatile struct i9100_camera_boot_diag i9100_camera_diag = {
 I9100_CAMERA_BOOT_DIAG_MAGIC,
 I9100_CAMERA_BOOT_DIAG_VERSION,
 0U, 0U, I9100_CAMERA_BOOT_OFF, 0U, 0,
 0U,
 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U, 0U,
 0U, 0U, 0U, 0U,
 0U,
 0U, 0U,
 0U, 0U, 0U, 0U, 0U, 0U, 0U,
 0U
};

static struct i9100_camera_boot_io_ctx camera_io_ctx;
static struct i9100_camera_stub_token camera_tokens[5];
static struct i9100_camera camera_m5mo;
static struct i9100_camera camera_s5k5bafx;
static struct i9100_csis camera_csis;
static struct i9100_fimc camera_fimc;
static struct i9100_dma_buffer camera_dma_buf;
static uint8_t camera_dma_stub_storage[64] __attribute__((aligned(64)));
static struct i9100_video_layout camera_layout;
static uint32_t camera_boot_done;

static struct i9100_camera_boot_io_ctx *cam_token_ctx(void *cookie)
{
 struct i9100_camera_stub_token *tok = (struct i9100_camera_stub_token *)cookie;
 return tok ? tok->ctx : (struct i9100_camera_boot_io_ctx *)0;
}

static uint32_t cam_stub_read32(void *cookie, unsigned off)
{
 struct i9100_camera_boot_io_ctx *ctx = cam_token_ctx(cookie);
 (void)off;
 if (ctx)
  ctx->mmio_read_ops++;
 return 0U;
}

static void cam_stub_write32(void *cookie, unsigned off, uint32_t val)
{
 struct i9100_camera_boot_io_ctx *ctx = cam_token_ctx(cookie);
 (void)off;
 (void)val;
 if (ctx)
  ctx->mmio_write_ops++;
}

static int cam_stub_lock(void *cookie)
{
 struct i9100_camera_boot_io_ctx *ctx = cam_token_ctx(cookie);
 if (ctx)
  ctx->claim_ops++;
 return I9100_CE_DISABLED;
}

static void cam_stub_unlock(void *cookie)
{
 (void)cookie;
}

static void cam_stub_barrier(void *cookie)
{
 struct i9100_camera_boot_io_ctx *ctx = cam_token_ctx(cookie);
 if (ctx)
  ctx->barrier_ops++;
}

static uint64_t cam_stub_now_ns(void *cookie)
{
 struct i9100_camera_boot_io_ctx *ctx = cam_token_ctx(cookie);
 if (!ctx)
  return 0ULL;
 ctx->synthetic_ns += 1000ULL;
 return ctx->synthetic_ns;
}

static int cam_stub_delay_us(void *cookie, uint32_t us)
{
 struct i9100_camera_boot_io_ctx *ctx = cam_token_ctx(cookie);
 (void)us;
 if (ctx)
  ctx->delay_ops++;
 return I9100_CE_DISABLED;
}

static int cam_stub_i2c_transfer(void *cookie, const struct i9100_i2c_message *msgs,
                                 unsigned count, unsigned *completed)
{
 struct i9100_camera_boot_io_ctx *ctx = cam_token_ctx(cookie);
 (void)msgs;
 (void)count;
 if (ctx)
  ctx->i2c_io_ops++;
 if (completed)
  *completed = 0U;
 return I9100_CAM_DISABLED;
}

static int cam_stub_dma_sync(void *cookie, uintptr_t cpu, uint32_t pa,
                             uint32_t bytes, unsigned action)
{
 struct i9100_camera_boot_io_ctx *ctx = cam_token_ctx(cookie);
 (void)cpu;
 (void)pa;
 (void)bytes;
 (void)action;
 if (ctx)
  ctx->dma_sync_ops++;
 return I9100_DMA_DISABLED;
}

static int cam_stub_dma_idle(void *cookie)
{
 (void)cookie;
 return I9100_DMA_DISABLED;
}

static void cam_stub_dma_release(void *cookie, uintptr_t cpu, uint32_t pa,
                                 uint32_t bytes)
{
 (void)cookie;
 (void)cpu;
 (void)pa;
 (void)bytes;
}

static void camera_sync_io_counters(void)
{
 i9100_camera_diag.mmio_read_ops = camera_io_ctx.mmio_read_ops;
 i9100_camera_diag.mmio_write_ops = camera_io_ctx.mmio_write_ops;
 i9100_camera_diag.i2c_io_ops = camera_io_ctx.i2c_io_ops;
 i9100_camera_diag.claim_ops = camera_io_ctx.claim_ops;
 i9100_camera_diag.delay_ops = camera_io_ctx.delay_ops;
 i9100_camera_diag.barrier_ops = camera_io_ctx.barrier_ops;
 i9100_camera_diag.dma_sync_ops = camera_io_ctx.dma_sync_ops;
}

int i9100_camera_boot_init(int boot_arg_present, uint32_t boot_arg_value)
{
 struct i9100_peripheral_i2c i2c_io;
 struct i9100_camera_engine_io ce_io;
 struct i9100_dma_io dma_io;
 unsigned i;
 int rc;

 i9100_camera_diag.magic = I9100_CAMERA_BOOT_DIAG_MAGIC;
 i9100_camera_diag.version = I9100_CAMERA_BOOT_DIAG_VERSION;
 i9100_camera_diag.init_calls++;

 if (camera_boot_done)
  return i9100_camera_diag.last_error;

 i9100_camera_diag.boot_arg_present = boot_arg_present ? 1U : 0U;
 i9100_camera_diag.boot_arg_value = boot_arg_present ? boot_arg_value : 0U;

 if (!boot_arg_present || boot_arg_value == 0U) {
  i9100_camera_diag.state = I9100_CAMERA_BOOT_OFF;
  i9100_camera_diag.stage = 0U;
  i9100_camera_diag.last_error = 0;
  camera_sync_io_counters();
  camera_boot_done = 1U;
  return 0;
 }

 if (boot_arg_value != 1U) {
  i9100_camera_diag.state = I9100_CAMERA_BOOT_MALFORMED;
  i9100_camera_diag.stage = 0U;
  i9100_camera_diag.last_error = I9100_CAM_DISABLED;
  camera_sync_io_counters();
  camera_boot_done = 1U;
  return I9100_CAM_DISABLED;
 }

 memset(&camera_io_ctx, 0, sizeof(camera_io_ctx));
 for (i = 0U; i < 5U; i++) {
  camera_tokens[i].ctx = &camera_io_ctx;
  camera_tokens[i].tag = i;
 }
 memset(&camera_m5mo, 0, sizeof(camera_m5mo));
 memset(&camera_s5k5bafx, 0, sizeof(camera_s5k5bafx));
 memset(&camera_csis, 0, sizeof(camera_csis));
 memset(&camera_fimc, 0, sizeof(camera_fimc));
 memset(&camera_dma_buf, 0, sizeof(camera_dma_buf));
 memset(&camera_layout, 0, sizeof(camera_layout));

 /* Stage 1: Validate U1 board peripheral profile */
 i9100_camera_diag.stage = 1U;
 rc = i9100_u1_profile_validate();
 if (rc != 0)
  goto fault;
 i9100_camera_diag.profile_ok = 1U;

 /* Stage 2: Camera protocol state machines (M5MO rear + S5K5BAFX front),
  * strictly initialized and disabled with zero I2C/power/ISP access. */
 i9100_camera_diag.stage = 2U;
 memset(&i2c_io, 0, sizeof(i2c_io));
 i2c_io.cookie = &camera_tokens[0];
 i2c_io.transfer = cam_stub_i2c_transfer;
 i2c_io.claim = cam_stub_lock;
 i2c_io.release = cam_stub_unlock;
 i2c_io.now_ns = cam_stub_now_ns;
 i2c_io.delay_us = cam_stub_delay_us;

 rc = i9100_camera_init(&camera_m5mo, &i2c_io, I9100_CAMERA_M5MO);
 if (rc != 0)
  goto fault;
 i9100_camera_diag.m5mo_initialized = camera_m5mo.initialized;
 i9100_camera_diag.m5mo_enabled = camera_m5mo.enabled;
 i9100_camera_diag.m5mo_fault = camera_m5mo.fault;

 i2c_io.cookie = &camera_tokens[1];
 rc = i9100_camera_init(&camera_s5k5bafx, &i2c_io, I9100_CAMERA_S5K5BAFX);
 if (rc != 0)
  goto fault;
 i9100_camera_diag.s5k5bafx_initialized = camera_s5k5bafx.initialized;
 i9100_camera_diag.s5k5bafx_enabled = camera_s5k5bafx.enabled;
 i9100_camera_diag.s5k5bafx_fault = camera_s5k5bafx.fault;

 /* Stage 3: MIPI CSIS state machine, strictly disabled/unowned/stopped */
 i9100_camera_diag.stage = 3U;
 memset(&ce_io, 0, sizeof(ce_io));
 ce_io.cookie = &camera_tokens[2];
 ce_io.read32 = cam_stub_read32;
 ce_io.write32 = cam_stub_write32;
 ce_io.lock = cam_stub_lock;
 ce_io.unlock = cam_stub_unlock;
 ce_io.barrier = cam_stub_barrier;
 ce_io.now_ns = cam_stub_now_ns;
 ce_io.delay_us = cam_stub_delay_us;

 rc = i9100_csis_init(&camera_csis, &ce_io);
 if (rc != 0)
  goto fault;
 i9100_camera_diag.csis_initialized = camera_csis.initialized;
 i9100_camera_diag.csis_enabled = camera_csis.enabled;
 i9100_camera_diag.csis_owned = camera_csis.owned;
 i9100_camera_diag.csis_running = camera_csis.running;

 /* Stage 4: FIMC v5.1 single-slot state machine + guarded DMA buffer */
 i9100_camera_diag.stage = 4U;
 ce_io.cookie = &camera_tokens[3];
 rc = i9100_fimc_init(&camera_fimc, &ce_io);
 if (rc != 0)
  goto fault;
 i9100_camera_diag.fimc_initialized = camera_fimc.initialized;
 i9100_camera_diag.fimc_enabled = camera_fimc.enabled;
 i9100_camera_diag.fimc_owned = camera_fimc.owned;
 i9100_camera_diag.fimc_running = camera_fimc.running;

 memset(&dma_io, 0, sizeof(dma_io));
 dma_io.cookie = &camera_tokens[4];
 dma_io.lock = cam_stub_lock;
 dma_io.unlock = cam_stub_unlock;
 dma_io.sync = cam_stub_dma_sync;
 dma_io.is_idle = cam_stub_dma_idle;
 dma_io.release = cam_stub_dma_release;
 rc = i9100_dma_bind(&camera_dma_buf, &dma_io,
                     (uintptr_t)&camera_dma_stub_storage[0],
                     0x41000000U, 64U);
 if (rc != 0)
  goto fault;
 i9100_camera_diag.dma_buffers_bound = 1U;

 /* Stage 5: Video layout geometry self-check (640x480 YUYV, pure math) */
 i9100_camera_diag.stage = 5U;
 rc = i9100_video_layout(I9100_VIDEO_YUYV, 640U, 480U, &camera_layout);
 if (rc != 0)
  goto fault;
 rc = i9100_video_range(&camera_layout, 0U, 0U,
                        camera_layout.total_bytes, camera_layout.total_bytes);
 if (rc != 0)
  goto fault;
 i9100_camera_diag.video_layout_ok = 1U;
 i9100_camera_diag.video_layout_bytes = camera_layout.total_bytes;

 /* Stage 6: BOUND complete with zero physical I/O */
 i9100_camera_diag.stage = 6U;
 camera_sync_io_counters();
 i9100_camera_diag.last_error = 0;
 i9100_camera_diag.state = I9100_CAMERA_BOOT_BOUND;
 camera_boot_done = 1U;
 return 0;

fault:
 i9100_camera_diag.last_error = rc;
 camera_sync_io_counters();
 i9100_camera_diag.state = I9100_CAMERA_BOOT_FAULT;
 camera_boot_done = 1U;
 return rc;
}

#ifndef KERNEL
void i9100_camera_boot_reset_for_test(void)
{
 camera_boot_done = 0U;
 memset(&camera_io_ctx, 0, sizeof(camera_io_ctx));
 memset(camera_tokens, 0, sizeof(camera_tokens));
 memset(&camera_m5mo, 0, sizeof(camera_m5mo));
 memset(&camera_s5k5bafx, 0, sizeof(camera_s5k5bafx));
 memset(&camera_csis, 0, sizeof(camera_csis));
 memset(&camera_fimc, 0, sizeof(camera_fimc));
 memset(&camera_dma_buf, 0, sizeof(camera_dma_buf));
 memset(&camera_layout, 0, sizeof(camera_layout));
 i9100_camera_diag.magic = I9100_CAMERA_BOOT_DIAG_MAGIC;
 i9100_camera_diag.version = I9100_CAMERA_BOOT_DIAG_VERSION;
 i9100_camera_diag.boot_arg_present = 0U;
 i9100_camera_diag.boot_arg_value = 0U;
 i9100_camera_diag.state = I9100_CAMERA_BOOT_OFF;
 i9100_camera_diag.stage = 0U;
 i9100_camera_diag.last_error = 0;
 i9100_camera_diag.profile_ok = 0U;
 i9100_camera_diag.m5mo_initialized = 0U;
 i9100_camera_diag.m5mo_enabled = 0U;
 i9100_camera_diag.m5mo_fault = 0U;
 i9100_camera_diag.s5k5bafx_initialized = 0U;
 i9100_camera_diag.s5k5bafx_enabled = 0U;
 i9100_camera_diag.s5k5bafx_fault = 0U;
 i9100_camera_diag.csis_initialized = 0U;
 i9100_camera_diag.csis_enabled = 0U;
 i9100_camera_diag.csis_owned = 0U;
 i9100_camera_diag.csis_running = 0U;
 i9100_camera_diag.fimc_initialized = 0U;
 i9100_camera_diag.fimc_enabled = 0U;
 i9100_camera_diag.fimc_owned = 0U;
 i9100_camera_diag.fimc_running = 0U;
 i9100_camera_diag.dma_buffers_bound = 0U;
 i9100_camera_diag.video_layout_ok = 0U;
 i9100_camera_diag.video_layout_bytes = 0U;
 i9100_camera_diag.mmio_read_ops = 0U;
 i9100_camera_diag.mmio_write_ops = 0U;
 i9100_camera_diag.i2c_io_ops = 0U;
 i9100_camera_diag.claim_ops = 0U;
 i9100_camera_diag.delay_ops = 0U;
 i9100_camera_diag.barrier_ops = 0U;
 i9100_camera_diag.dma_sync_ops = 0U;
 i9100_camera_diag.init_calls = 0U;
}
#endif
