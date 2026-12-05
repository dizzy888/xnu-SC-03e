/* SPDX-License-Identifier: BSD-2-Clause
 * Wave 18 Stage 18B-2: Default-OFF boot-arg gated wiring for the GT-I9100
 * MFCv5.1 video codec pure-C core stack (power / layout / host / core /
 * decode / irq) into the unified mach_kernel.
 *
 * Safety contract:
 * - Default OFF (i9100mfc missing or 0): zero PMU/CMU/MFC MMIO access,
 *   zero firmware load/launch, zero impact on iOS 6 boot, Mali-400 GPU
 *   Stage 3, display_zc, MobileCal F3, MobileSafari, ALS, Haptic, Inertial
 *   Sensors, Audio, Camera, or Bluetooth.
 * - Enabled (i9100mfc=1): validates the U1 board profile and binds MFC
 *   power, H.264/DPB layout, host root/child lease, MFC core, decoder
 *   default-OFF gate, and IRQ default-OFF gate to BOUND using zero-I/O
 *   stub callbacks; NEVER writes PMU/CMU/MFC hardware, NEVER loads or
 *   launches firmware, zero heap allocation, bounded execution, and never
 *   panics.
 * - Exposes read-only diagnostic state via global symbol i9100_mfc_diag. */
#include "i9100_mfc_boot.h"
#include "i9100_peripheral_board.h"
#include "i9100_mfc_power.h"
#include "i9100_mfc_layout.h"
#include "i9100_mfc_host.h"
#include "i9100_mfc.h"
#include "i9100_mfc_decode.h"
#include "i9100_mfc_irq.h"
#include <string.h>

#ifdef KERNEL
/* Weak default-OFF board IRQ provider endpoints so i9100_mfc_irq.o links
 * cleanly with N_UNDF == 0 until the C++ board native provider
 * (i9100_mfc_board_native.cpp) is wired in a later wave. Zero hardware I/O. */
__attribute__((weak))
int i9100_mfc_board_irq_acquire(struct i9100_mfc_board *board,
                                void (*notify)(void *), void *cookie,
                                struct i9100_mfc_board_irq_token *token)
{
 (void)board;
 (void)notify;
 (void)cookie;
 (void)token;
 return I9100_MP_DISABLED;
}

__attribute__((weak))
int i9100_mfc_board_irq_mask(struct i9100_mfc_board *board,
                             const struct i9100_mfc_board_irq_token *token)
{
 (void)board;
 (void)token;
 return I9100_MP_DISABLED;
}

__attribute__((weak))
int i9100_mfc_board_irq_unmask(struct i9100_mfc_board *board,
                               const struct i9100_mfc_board_irq_token *token)
{
 (void)board;
 (void)token;
 return I9100_MP_DISABLED;
}

__attribute__((weak))
int i9100_mfc_board_irq_line(struct i9100_mfc_board *board,
                             const struct i9100_mfc_board_irq_token *token,
                             unsigned *enabled, unsigned *active,
                             unsigned *dispatch)
{
 (void)board;
 (void)token;
 if (enabled)
  *enabled = 0U;
 if (active)
  *active = 0U;
 if (dispatch)
  *dispatch = 0U;
 return I9100_MP_DISABLED;
}

__attribute__((weak))
int i9100_mfc_board_irq_ack(struct i9100_mfc_board *board,
                            const struct i9100_mfc_board_irq_token *token)
{
 (void)board;
 (void)token;
 return I9100_MP_DISABLED;
}

__attribute__((weak))
int i9100_mfc_board_irq_release(struct i9100_mfc_board *board,
                                struct i9100_mfc_board_irq_token *token)
{
 (void)board;
 (void)token;
 return I9100_MP_DISABLED;
}

__attribute__((weak))
int i9100_mfc_board_irq_fault(struct i9100_mfc_board *board,
                              const struct i9100_mfc_board_irq_token *token,
                              int *code)
{
 (void)board;
 (void)token;
 if (code)
  *code = 0;
 return I9100_MP_DISABLED;
}

__attribute__((weak))
int i9100_mfc_board_irq_repair(struct i9100_mfc_board *board,
                               struct i9100_mfc_board_irq_token *token)
{
 (void)board;
 (void)token;
 return I9100_MP_DISABLED;
}

__attribute__((weak))
int i9100_mfc_board_irq_cleanup(struct i9100_mfc_board *board,
                                struct i9100_mfc_board_irq_token *token)
{
 (void)board;
 (void)token;
 return I9100_MP_DISABLED;
}
#endif

struct i9100_mfc_boot_io_ctx {
 uint32_t power_read_ops;
 uint32_t power_write_ops;
 uint32_t mfc_read_ops;
 uint32_t mfc_write_ops;
 uint32_t sha256_ops;
 uint32_t delay_ops;
 uint32_t normal_nc_ops;
 uint32_t power_lock_depth;
 uint32_t mfc_lock_depth;
 uint64_t synthetic_ns;
};

volatile struct i9100_mfc_boot_info i9100_mfc_diag = {
 I9100_MFC_BOOT_MAGIC,
 I9100_MFC_BOOT_VERSION,
 0U, 0U, I9100_MFC_BOOT_OFF, 0U, 0,
 0U,
 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
 0U, 0U, 0U, 0U,
 0U, 0U,
 0U, 0U, 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U, 0U, 0U, 0U, 0U,
 0U
};

static struct i9100_mfc_boot_io_ctx mfc_io_ctx;
static struct i9100_mfc_power mfc_power;
static struct i9100_mfc mfc_engine;
static struct i9100_mfc_decoder mfc_decoder;
static uint32_t mfc_boot_done;

static uint32_t mfc_stub_power_read32(void *cookie, unsigned region, unsigned offset)
{
 struct i9100_mfc_boot_io_ctx *ctx = (struct i9100_mfc_boot_io_ctx *)cookie;
 (void)region;
 (void)offset;
 if (ctx)
  ctx->power_read_ops++;
 return 0U;
}

static void mfc_stub_power_write32(void *cookie, unsigned region, unsigned offset, uint32_t value)
{
 struct i9100_mfc_boot_io_ctx *ctx = (struct i9100_mfc_boot_io_ctx *)cookie;
 (void)region;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->power_write_ops++;
}

static int mfc_stub_power_lock(void *cookie)
{
 struct i9100_mfc_boot_io_ctx *ctx = (struct i9100_mfc_boot_io_ctx *)cookie;
 if (!ctx || ctx->power_lock_depth)
  return -1;
 ctx->power_lock_depth = 1U;
 return 0;
}

static void mfc_stub_power_unlock(void *cookie)
{
 struct i9100_mfc_boot_io_ctx *ctx = (struct i9100_mfc_boot_io_ctx *)cookie;
 if (ctx && ctx->power_lock_depth)
  ctx->power_lock_depth = 0U;
}

static uint64_t mfc_stub_now_ns(void *cookie)
{
 struct i9100_mfc_boot_io_ctx *ctx = (struct i9100_mfc_boot_io_ctx *)cookie;
 if (!ctx)
  return 0ULL;
 ctx->synthetic_ns += 1000ULL;
 return ctx->synthetic_ns;
}

static int mfc_stub_delay_us(void *cookie, uint32_t us)
{
 struct i9100_mfc_boot_io_ctx *ctx = (struct i9100_mfc_boot_io_ctx *)cookie;
 (void)us;
 if (ctx)
  ctx->delay_ops++;
 return I9100_MP_DISABLED;
}

static void mfc_stub_barrier(void *cookie)
{
 (void)cookie;
}

static int mfc_stub_exclusive(void *cookie)
{
 (void)cookie;
 return I9100_MP_DISABLED;
}

static int mfc_stub_consumers_idle(void *cookie)
{
 (void)cookie;
 return 0;
}

static int mfc_stub_irq_owned(void *cookie)
{
 (void)cookie;
 return 0;
}

static uint32_t mfc_stub_read32(void *cookie, unsigned offset)
{
 struct i9100_mfc_boot_io_ctx *ctx = (struct i9100_mfc_boot_io_ctx *)cookie;
 (void)offset;
 if (ctx)
  ctx->mfc_read_ops++;
 return 0U;
}

static void mfc_stub_write32(void *cookie, unsigned offset, uint32_t value)
{
 struct i9100_mfc_boot_io_ctx *ctx = (struct i9100_mfc_boot_io_ctx *)cookie;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->mfc_write_ops++;
}

static int mfc_stub_lock(void *cookie)
{
 struct i9100_mfc_boot_io_ctx *ctx = (struct i9100_mfc_boot_io_ctx *)cookie;
 if (!ctx || ctx->mfc_lock_depth)
  return -1;
 ctx->mfc_lock_depth = 1U;
 return 0;
}

static void mfc_stub_unlock(void *cookie)
{
 struct i9100_mfc_boot_io_ctx *ctx = (struct i9100_mfc_boot_io_ctx *)cookie;
 if (ctx && ctx->mfc_lock_depth)
  ctx->mfc_lock_depth = 0U;
}

static int mfc_stub_sha256(void *cookie, const void *buf, uint32_t bytes, uint8_t out[32])
{
 struct i9100_mfc_boot_io_ctx *ctx = (struct i9100_mfc_boot_io_ctx *)cookie;
 (void)buf;
 (void)bytes;
 (void)out;
 if (ctx)
  ctx->sha256_ops++;
 return I9100_MFC_DISABLED;
}

static int mfc_stub_normal_nc(void *cookie, const struct i9100_dma_buffer *a,
                              const struct i9100_dma_buffer *b)
{
 struct i9100_mfc_boot_io_ctx *ctx = (struct i9100_mfc_boot_io_ctx *)cookie;
 (void)a;
 (void)b;
 if (ctx)
  ctx->normal_nc_ops++;
 return I9100_MFC_DISABLED;
}

static void mfc_sync_io_counters(void)
{
 i9100_mfc_diag.power_read_ops = mfc_io_ctx.power_read_ops;
 i9100_mfc_diag.power_write_ops = mfc_io_ctx.power_write_ops;
 i9100_mfc_diag.mfc_read_ops = mfc_io_ctx.mfc_read_ops;
 i9100_mfc_diag.mfc_write_ops = mfc_io_ctx.mfc_write_ops;
 i9100_mfc_diag.sha256_ops = mfc_io_ctx.sha256_ops;
 i9100_mfc_diag.delay_ops = mfc_io_ctx.delay_ops;
 i9100_mfc_diag.normal_nc_ops = mfc_io_ctx.normal_nc_ops;
}

int i9100_mfc_boot_init(int boot_arg_present, uint32_t boot_arg_value)
{
 struct i9100_mfc_power_io power_io;
 struct i9100_mfc_power_config power_cfg;
 struct i9100_mfc_h264_plan h264_plan;
 struct i9100_mfc_h264_sizes h264_sizes;
 struct i9100_mfc_dpb_layout dpb_layout;
 struct i9100_mfc_host_lease root_lease;
 struct i9100_mfc_host_lease child_lease;
 struct i9100_mfc_io mfc_io;
 struct i9100_mfc_decode_io decode_io;
 struct i9100_mfc_irq *irq_ptr;
 uint32_t parent_hz = 0U;
 uint32_t divider = 0U;
 uint32_t clock_hz = 0U;
 unsigned long irq_bytes = 0UL;
 int rc;

 i9100_mfc_diag.magic = I9100_MFC_BOOT_MAGIC;
 i9100_mfc_diag.version = I9100_MFC_BOOT_VERSION;
 i9100_mfc_diag.init_calls++;

 if (mfc_boot_done)
  return i9100_mfc_diag.last_error;

 i9100_mfc_diag.boot_arg_present = boot_arg_present ? 1U : 0U;
 i9100_mfc_diag.boot_arg_value = boot_arg_present ? boot_arg_value : 0U;

 if (!boot_arg_present || boot_arg_value == 0U) {
  i9100_mfc_diag.state = I9100_MFC_BOOT_OFF;
  i9100_mfc_diag.stage = 0U;
  i9100_mfc_diag.last_error = 0;
  mfc_sync_io_counters();
  mfc_boot_done = 1U;
  return 0;
 }

 if (boot_arg_value != 1U) {
  i9100_mfc_diag.state = I9100_MFC_BOOT_MALFORMED;
  i9100_mfc_diag.stage = 0U;
  i9100_mfc_diag.last_error = I9100_MFC_DISABLED;
  mfc_sync_io_counters();
  mfc_boot_done = 1U;
  return I9100_MFC_DISABLED;
 }

 memset(&mfc_io_ctx, 0, sizeof(mfc_io_ctx));
 memset(&mfc_power, 0, sizeof(mfc_power));
 memset(&mfc_engine, 0, sizeof(mfc_engine));
 memset(&mfc_decoder, 0, sizeof(mfc_decoder));

 /* Stage 1: Validate U1 board peripheral profile */
 i9100_mfc_diag.stage = 1U;
 rc = i9100_u1_profile_validate();
 if (rc != 0)
  goto fault;
 i9100_mfc_diag.profile_ok = 1U;

 /* Stage 2: MFC power state machine + pure-math parent clock + default-OFF gate */
 i9100_mfc_diag.stage = 2U;
 memset(&power_io, 0, sizeof(power_io));
 power_io.cookie = &mfc_io_ctx;
 power_io.read32 = mfc_stub_power_read32;
 power_io.write32 = mfc_stub_power_write32;
 power_io.lock = mfc_stub_power_lock;
 power_io.unlock = mfc_stub_power_unlock;
 power_io.now_ns = mfc_stub_now_ns;
 power_io.delay_us = mfc_stub_delay_us;
 power_io.barrier = mfc_stub_barrier;
 power_io.exclusive = mfc_stub_exclusive;
 power_io.consumers_idle = mfc_stub_consumers_idle;
 power_io.irq_owned = mfc_stub_irq_owned;

 memset(&power_cfg, 0, sizeof(power_cfg));
 power_cfg.board_data_reviewed = 1U;
 power_cfg.xxti_hz = 24000000U;
 power_cfg.maximum_clock_hz = 200000000U;

 rc = i9100_mfc_power_init(&mfc_power, &power_io, &power_cfg);
 if (rc != 0)
  goto fault;
 i9100_mfc_diag.power_initialized = mfc_power.initialized;
 i9100_mfc_diag.power_enabled = mfc_power.enabled;
 i9100_mfc_diag.power_owned = mfc_power.owned;
 i9100_mfc_diag.power_ready = mfc_power.ready;

 rc = i9100_mfc_power_parent(24000000U, 0U, 0U, 200000000U,
                             &parent_hz, &divider, &clock_hz);
 if (rc != 0)
  goto fault;
 i9100_mfc_diag.power_parent_hz = parent_hz;
 i9100_mfc_diag.power_divider = divider;
 i9100_mfc_diag.power_clock_hz = clock_hz;

 rc = i9100_mfc_power_acquire(&mfc_power);
 if (rc != I9100_MP_DISABLED)
  goto fault;
 i9100_mfc_diag.power_default_off_ok = 1U;

 /* Stage 3: MFC H.264 layout + DPB layout (pure math, zero I/O) */
 i9100_mfc_diag.stage = 3U;
 memset(&h264_plan, 0, sizeof(h264_plan));
 memset(&h264_sizes, 0, sizeof(h264_sizes));
 memset(&dpb_layout, 0, sizeof(dpb_layout));

 rc = i9100_mfc_h264_plan(0x60000U, 16U * 1024U * 1024U, 4096U, &h264_plan);
 if (rc != 0)
  goto fault;
 rc = i9100_mfc_h264_sizes(1280U, 720U, 4U, &h264_sizes);
 if (rc != 0)
  goto fault;
 i9100_mfc_diag.layout_ok = 1U;
 i9100_mfc_diag.plan_end_offset = h264_plan.end_offset;

 rc = i9100_mfc_dpb_layout(&h264_plan, &h264_sizes,
                           16U * 1024U * 1024U, 16U * 1024U * 1024U,
                           &dpb_layout);
 if (rc != 0)
  goto fault;
 i9100_mfc_diag.dpb_layout_ok = 1U;
 i9100_mfc_diag.dpb_count = dpb_layout.count;

 /* Stage 4: MFC host exclusive root/child lease round-trip (zero MMIO) */
 i9100_mfc_diag.stage = 4U;
 memset(&root_lease, 0, sizeof(root_lease));
 memset(&child_lease, 0, sizeof(child_lease));
 rc = i9100_mfc_host_acquire((const struct i9100_mfc_host_lease *)0, &root_lease);
 if (rc != 0)
  goto fault;
 rc = i9100_mfc_host_check(&root_lease);
 if (rc != 0) {
  (void)i9100_mfc_host_release(&root_lease, 1);
  goto fault;
 }
 rc = i9100_mfc_host_acquire(&root_lease, &child_lease);
 if (rc != 0) {
  (void)i9100_mfc_host_release(&root_lease, 1);
  goto fault;
 }
 rc = i9100_mfc_host_has_child(&root_lease);
 if (rc != 1) {
  (void)i9100_mfc_host_release(&child_lease, 1);
  (void)i9100_mfc_host_release(&root_lease, 1);
  rc = I9100_MP_OWNER;
  goto fault;
 }
 rc = i9100_mfc_host_release(&child_lease, 1);
 if (rc != 0) {
  (void)i9100_mfc_host_release(&root_lease, 1);
  goto fault;
 }
 rc = i9100_mfc_host_begin_close(&root_lease);
 if (rc != 0) {
  (void)i9100_mfc_host_release(&root_lease, 1);
  goto fault;
 }
 rc = i9100_mfc_host_release(&root_lease, 1);
 if (rc != 0)
  goto fault;
 i9100_mfc_diag.host_lease_ok = 1U;
 i9100_mfc_diag.host_generation = root_lease.generation;

 /* Stage 5: MFC core + decode default-OFF gate + IRQ storage & gate */
 i9100_mfc_diag.stage = 5U;
 memset(&mfc_io, 0, sizeof(mfc_io));
 mfc_io.cookie = &mfc_io_ctx;
 mfc_io.read32 = mfc_stub_read32;
 mfc_io.write32 = mfc_stub_write32;
 mfc_io.lock = mfc_stub_lock;
 mfc_io.unlock = mfc_stub_unlock;
 mfc_io.now_ns = mfc_stub_now_ns;
 mfc_io.delay_us = mfc_stub_delay_us;
 mfc_io.barrier = mfc_stub_barrier;
 mfc_io.sha256 = mfc_stub_sha256;

 rc = i9100_mfc_init(&mfc_engine, &mfc_io);
 if (rc != 0)
  goto fault;
 i9100_mfc_diag.mfc_initialized = mfc_engine.initialized;
 i9100_mfc_diag.mfc_enabled = mfc_engine.enabled;
 i9100_mfc_diag.mfc_risc_running = mfc_engine.risc_running;
 i9100_mfc_diag.mfc_fault = mfc_engine.fault;

 rc = i9100_mfc_boot(&mfc_engine);
 if (rc != I9100_MFC_DISABLED)
  goto fault;
 i9100_mfc_diag.mfc_boot_default_off_ok = 1U;

 memset(&decode_io, 0, sizeof(decode_io));
 decode_io.cookie = &mfc_io_ctx;
 decode_io.normal_nc = mfc_stub_normal_nc;
 rc = i9100_mfc_decoder_bind(0, &mfc_engine, &mfc_decoder, &decode_io);
 if (rc != I9100_MFC_DISABLED)
  goto fault;
 i9100_mfc_diag.decode_default_off_ok = 1U;

 irq_bytes = i9100_mfc_irq_storage();
 if (irq_bytes == 0UL) {
  rc = I9100_MFC_ARGUMENT;
  goto fault;
 }
 i9100_mfc_diag.irq_storage_bytes = (uint32_t)irq_bytes;
 irq_ptr = (struct i9100_mfc_irq *)0;
 rc = i9100_mfc_irq_open(0, (struct i9100_mfc_board *)0,
                         (void *)0, 0UL, &irq_ptr);
 if (rc != I9100_MFC_ARGUMENT || irq_ptr != (struct i9100_mfc_irq *)0)
  goto fault;
 i9100_mfc_diag.irq_default_off_ok = 1U;

 /* Stage 6: BOUND complete with zero physical I/O */
 i9100_mfc_diag.stage = 6U;
 mfc_sync_io_counters();
 i9100_mfc_diag.last_error = 0;
 i9100_mfc_diag.state = I9100_MFC_BOOT_BOUND;
 mfc_boot_done = 1U;
 return 0;

fault:
 i9100_mfc_diag.last_error = rc;
 mfc_sync_io_counters();
 i9100_mfc_diag.state = I9100_MFC_BOOT_FAULT;
 mfc_boot_done = 1U;
 return rc;
}

#ifndef KERNEL
void i9100_mfc_boot_reset_for_test(void)
{
 mfc_boot_done = 0U;
 memset(&mfc_io_ctx, 0, sizeof(mfc_io_ctx));
 memset(&mfc_power, 0, sizeof(mfc_power));
 memset(&mfc_engine, 0, sizeof(mfc_engine));
 memset(&mfc_decoder, 0, sizeof(mfc_decoder));
 i9100_mfc_diag.magic = I9100_MFC_BOOT_MAGIC;
 i9100_mfc_diag.version = I9100_MFC_BOOT_VERSION;
 i9100_mfc_diag.boot_arg_present = 0U;
 i9100_mfc_diag.boot_arg_value = 0U;
 i9100_mfc_diag.state = I9100_MFC_BOOT_OFF;
 i9100_mfc_diag.stage = 0U;
 i9100_mfc_diag.last_error = 0;
 i9100_mfc_diag.profile_ok = 0U;
 i9100_mfc_diag.power_initialized = 0U;
 i9100_mfc_diag.power_enabled = 0U;
 i9100_mfc_diag.power_owned = 0U;
 i9100_mfc_diag.power_ready = 0U;
 i9100_mfc_diag.power_default_off_ok = 0U;
 i9100_mfc_diag.power_parent_hz = 0U;
 i9100_mfc_diag.power_divider = 0U;
 i9100_mfc_diag.power_clock_hz = 0U;
 i9100_mfc_diag.layout_ok = 0U;
 i9100_mfc_diag.dpb_layout_ok = 0U;
 i9100_mfc_diag.dpb_count = 0U;
 i9100_mfc_diag.plan_end_offset = 0U;
 i9100_mfc_diag.host_lease_ok = 0U;
 i9100_mfc_diag.host_generation = 0U;
 i9100_mfc_diag.mfc_initialized = 0U;
 i9100_mfc_diag.mfc_enabled = 0U;
 i9100_mfc_diag.mfc_risc_running = 0U;
 i9100_mfc_diag.mfc_fault = 0U;
 i9100_mfc_diag.mfc_boot_default_off_ok = 0U;
 i9100_mfc_diag.decode_default_off_ok = 0U;
 i9100_mfc_diag.irq_storage_bytes = 0U;
 i9100_mfc_diag.irq_default_off_ok = 0U;
 i9100_mfc_diag.power_read_ops = 0U;
 i9100_mfc_diag.power_write_ops = 0U;
 i9100_mfc_diag.mfc_read_ops = 0U;
 i9100_mfc_diag.mfc_write_ops = 0U;
 i9100_mfc_diag.sha256_ops = 0U;
 i9100_mfc_diag.delay_ops = 0U;
 i9100_mfc_diag.normal_nc_ops = 0U;
 i9100_mfc_diag.init_calls = 0U;
}
#endif
