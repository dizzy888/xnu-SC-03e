/* SPDX-License-Identifier: BSD-2-Clause
 * Wave 18 Stage 18A-1: Default-OFF boot-arg gated wiring for the GT-I9100
 * Audio pure-C core stack (MC1N2 + AUDSS + I2S + PL330 + PL330 ring +
 * DMA guard + PCM ring/stream + audio power + user session) into the unified
 * mach_kernel.
 *
 * Safety contract:
 * - Default OFF (i9100audio missing or 0): zero MMIO/I2C/DMA/MCLK access,
 *   zero impact on iOS 6 boot, Mali-400 GPU Stage 3, display_zc, MobileCal F3,
 *   MobileSafari, ALS, Haptic, or Inertial Sensors.
 * - Enabled (i9100audio=1): validates the U1 board table and binds all pure-C
 *   audio state machines to silent/inactive BOUND state using zero-I/O stub
 *   callbacks; NEVER enables speaker, headphone amp, MCLK, MAUDIO, I2S, or
 *   DMA hardware, performs zero physical writes, zero heap allocation, bounded
 *   execution, and never panics.
 * - Exposes read-only diagnostic state via global symbol i9100_audio_diag. */
#include "i9100_audio_boot.h"
#include "i9100_peripheral_board.h"
#include "i9100_dma_guard.h"
#include "i9100_audio_power.h"
#include "i9100_audss.h"
#include "i9100_i2s.h"
#include "i9100_pl330.h"
#include "i9100_pl330_ring.h"
#include "i9100_mc1n2.h"
#include "i9100_pcm_ring.h"
#include "i9100_pcm_stream.h"
#include "i9100_audio_user_session.h"
#include <string.h>

struct i9100_audio_boot_io_ctx {
 uint32_t mmio_read_ops;
 uint32_t mmio_write_ops;
 uint32_t i2c_io_ops;
 uint32_t claim_ops;
 uint32_t delay_ops;
 uint32_t dma_sync_ops;
 uint64_t synthetic_ns;
};

struct i9100_audio_stub_token {
 struct i9100_audio_boot_io_ctx *ctx;
 uint32_t tag;
};

volatile struct i9100_audio_boot_diag i9100_audio_diag = {
 I9100_AUDIO_BOOT_DIAG_MAGIC,
 I9100_AUDIO_BOOT_DIAG_VERSION,
 0U, 0U, I9100_AUDIO_BOOT_OFF, 0U, 0,
 0U,
 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U,
 0U,
 0U, 0U, 0U, 0U,
 0U, 0U,
 0U, 0U, 0U, 0U, 0U, 0U,
 0U
};

static struct i9100_audio_boot_io_ctx audio_io_ctx;
static struct i9100_audio_stub_token audio_tokens[8];
static struct i9100_audio_mclk audio_mclk;
static struct i9100_audio_domain audio_domain;
static struct i9100_audss audio_audss;
static struct i9100_i2s audio_i2s;
static struct i9100_pl330 audio_pl330;
static struct i9100_pl330_ring audio_pl330_ring;
static struct i9100_mc1n2 audio_mc1n2;
static struct i9100_dma_buffer audio_dma_buf[3];
static uint8_t audio_dma_stub_storage[3][64] __attribute__((aligned(64)));
static int16_t audio_pcm_ring_storage[64];
static struct i9100_pcm_ring audio_pcm_ring;
static struct i9100_pcm_stream audio_pcm_stream;
static struct i9100_audio_user_session audio_user_session;
static uint32_t audio_boot_done;

static struct i9100_audio_boot_io_ctx *token_ctx(void *cookie)
{
 struct i9100_audio_stub_token *tok = (struct i9100_audio_stub_token *)cookie;
 return tok ? tok->ctx : (struct i9100_audio_boot_io_ctx *)0;
}

static uint32_t audio_stub_read32(void *cookie, unsigned off)
{
 struct i9100_audio_boot_io_ctx *ctx = token_ctx(cookie);
 (void)off;
 if (ctx)
  ctx->mmio_read_ops++;
 return 0U;
}

static void audio_stub_write32(void *cookie, unsigned off, uint32_t val)
{
 struct i9100_audio_boot_io_ctx *ctx = token_ctx(cookie);
 (void)off;
 (void)val;
 if (ctx)
  ctx->mmio_write_ops++;
}

static int audio_stub_lock(void *cookie)
{
 struct i9100_audio_boot_io_ctx *ctx = token_ctx(cookie);
 if (ctx)
  ctx->claim_ops++;
 return I9100_AP_DISABLED;
}

static void audio_stub_unlock(void *cookie)
{
 (void)cookie;
}

static uint64_t audio_stub_now_ns(void *cookie)
{
 struct i9100_audio_boot_io_ctx *ctx = token_ctx(cookie);
 if (!ctx)
  return 0ULL;
 ctx->synthetic_ns += 1000ULL;
 return ctx->synthetic_ns;
}

static int audio_stub_delay_us(void *cookie, uint32_t us)
{
 struct i9100_audio_boot_io_ctx *ctx = token_ctx(cookie);
 (void)us;
 if (ctx)
  ctx->delay_ops++;
 return I9100_AP_DISABLED;
}

static int audio_stub_deny(void *cookie)
{
 (void)cookie;
 return I9100_AP_DISABLED;
}

static int audio_stub_domain_get(void *cookie, unsigned *owned)
{
 (void)cookie;
 if (owned)
  *owned = 0U;
 return I9100_AUDSS_DISABLED;
}

static int audio_stub_dma_sync(void *cookie, uintptr_t cpu, uint32_t pa,
                               uint32_t bytes, unsigned action)
{
 struct i9100_audio_boot_io_ctx *ctx = token_ctx(cookie);
 (void)cpu;
 (void)pa;
 (void)bytes;
 (void)action;
 if (ctx)
  ctx->dma_sync_ops++;
 return I9100_DMA_DISABLED;
}

static void audio_stub_dma_release(void *cookie, uintptr_t cpu, uint32_t pa,
                                   uint32_t bytes)
{
 (void)cookie;
 (void)cpu;
 (void)pa;
 (void)bytes;
}

static int audio_stub_i2c_transfer(void *cookie, const struct i9100_i2c_message *msgs,
                                   unsigned count, unsigned *completed)
{
 struct i9100_audio_boot_io_ctx *ctx = token_ctx(cookie);
 (void)msgs;
 (void)count;
 if (ctx)
  ctx->i2c_io_ops++;
 if (completed)
  *completed = 0U;
 return I9100_MC_DISABLED;
}

static int audio_stub_user_invoke(void *cookie, uint32_t op, uint32_t arg0,
                                  uint32_t arg1, const int16_t *samples,
                                  uint32_t frames)
{
 (void)cookie;
 (void)op;
 (void)arg0;
 (void)arg1;
 (void)samples;
 (void)frames;
 return I9100_AU_DISABLED;
}

static int audio_stub_user_snapshot(void *cookie, struct i9100_audio_user_reply *reply)
{
 (void)cookie;
 (void)reply;
 return I9100_AU_DISABLED;
}

static void audio_sync_io_counters(void)
{
 i9100_audio_diag.mmio_read_ops = audio_io_ctx.mmio_read_ops;
 i9100_audio_diag.mmio_write_ops = audio_io_ctx.mmio_write_ops;
 i9100_audio_diag.i2c_io_ops = audio_io_ctx.i2c_io_ops;
 i9100_audio_diag.claim_ops = audio_io_ctx.claim_ops;
 i9100_audio_diag.delay_ops = audio_io_ctx.delay_ops;
 i9100_audio_diag.dma_sync_ops = audio_io_ctx.dma_sync_ops;
}

int i9100_audio_boot_init(int boot_arg_present, uint32_t boot_arg_value)
{
 struct i9100_audio_pmu_io pmu_io;
 struct i9100_audss_io audss_io;
 struct i9100_audss_rates audss_rates;
 struct i9100_i2s_io i2s_io;
 struct i9100_pl330_io pl330_io;
 struct i9100_pl330_ring_io ring_io;
 struct i9100_peripheral_i2c mc_io;
 struct i9100_dma_io dma_io;
 struct i9100_pcm_io pcm_io;
 struct i9100_audio_user_io user_io;
 unsigned i;
 int rc;

 i9100_audio_diag.magic = I9100_AUDIO_BOOT_DIAG_MAGIC;
 i9100_audio_diag.version = I9100_AUDIO_BOOT_DIAG_VERSION;
 i9100_audio_diag.init_calls++;

 if (audio_boot_done)
  return i9100_audio_diag.last_error;

 i9100_audio_diag.boot_arg_present = boot_arg_present ? 1U : 0U;
 i9100_audio_diag.boot_arg_value = boot_arg_present ? boot_arg_value : 0U;

 if (!boot_arg_present || boot_arg_value == 0U) {
  i9100_audio_diag.state = I9100_AUDIO_BOOT_OFF;
  i9100_audio_diag.stage = 0U;
  i9100_audio_diag.last_error = 0;
  audio_sync_io_counters();
  audio_boot_done = 1U;
  return 0;
 }

 if (boot_arg_value != 1U) {
  i9100_audio_diag.state = I9100_AUDIO_BOOT_MALFORMED;
  i9100_audio_diag.stage = 0U;
  i9100_audio_diag.last_error = I9100_AP_DISABLED;
  audio_sync_io_counters();
  audio_boot_done = 1U;
  return I9100_AP_DISABLED;
 }

 memset(&audio_io_ctx, 0, sizeof(audio_io_ctx));
 for (i = 0U; i < 8U; i++) {
  audio_tokens[i].ctx = &audio_io_ctx;
  audio_tokens[i].tag = i;
 }
 memset(&audio_mclk, 0, sizeof(audio_mclk));
 memset(&audio_domain, 0, sizeof(audio_domain));
 memset(&audio_audss, 0, sizeof(audio_audss));
 memset(&audio_i2s, 0, sizeof(audio_i2s));
 memset(&audio_pl330, 0, sizeof(audio_pl330));
 memset(&audio_pl330_ring, 0, sizeof(audio_pl330_ring));
 memset(&audio_mc1n2, 0, sizeof(audio_mc1n2));
 memset(audio_dma_buf, 0, sizeof(audio_dma_buf));
 memset(&audio_pcm_ring, 0, sizeof(audio_pcm_ring));
 memset(&audio_pcm_stream, 0, sizeof(audio_pcm_stream));
 memset(&audio_user_session, 0, sizeof(audio_user_session));

 /* Stage 1: Validate U1 board peripheral profile */
 i9100_audio_diag.stage = 1U;
 rc = i9100_u1_profile_validate();
 if (rc != 0)
  goto fault;
 i9100_audio_diag.profile_ok = 1U;

 /* Stage 2: Audio power (MCLK + MAUDIO domain), strictly disabled/unowned */
 i9100_audio_diag.stage = 2U;
 memset(&pmu_io, 0, sizeof(pmu_io));
 pmu_io.cookie = &audio_tokens[0];
 pmu_io.read32 = audio_stub_read32;
 pmu_io.write32 = audio_stub_write32;
 pmu_io.lock = audio_stub_lock;
 pmu_io.unlock = audio_stub_unlock;
 pmu_io.now_ns = audio_stub_now_ns;
 pmu_io.delay_us = audio_stub_delay_us;
 pmu_io.lease_valid = audio_stub_deny;
 pmu_io.consumers_idle = audio_stub_deny;
 pmu_io.temp_clocks_get = audio_stub_deny;
 pmu_io.temp_clocks_put = audio_stub_deny;
 pmu_io.confirm_bus = audio_stub_deny;

 rc = i9100_audio_mclk_init(&audio_mclk, &pmu_io, 24000000U);
 if (rc != 0)
  goto fault;
 i9100_audio_diag.mclk_initialized = audio_mclk.initialized;
 i9100_audio_diag.mclk_enabled = audio_mclk.enabled;
 i9100_audio_diag.mclk_owned = audio_mclk.owned;

 rc = i9100_audio_domain_init(&audio_domain, &pmu_io);
 if (rc != 0)
  goto fault;
 i9100_audio_diag.domain_initialized = audio_domain.initialized;
 i9100_audio_diag.domain_enabled = audio_domain.enabled;
 i9100_audio_diag.domain_owned = audio_domain.owned;

 /* Stage 3: AUDSS clock/gate state machine, strictly disabled/inactive */
 i9100_audio_diag.stage = 3U;
 memset(&audss_io, 0, sizeof(audss_io));
 audss_io.cookie = &audio_tokens[1];
 audss_io.read32 = audio_stub_read32;
 audss_io.write32 = audio_stub_write32;
 audss_io.lock = audio_stub_lock;
 audss_io.unlock = audio_stub_unlock;
 audss_io.domain_get = audio_stub_domain_get;
 audss_io.domain_put = audio_stub_deny;
 audss_io.consumers_idle = audio_stub_deny;
 memset(&audss_rates, 0, sizeof(audss_rates));
 audss_rates.xtal = 24000000U;

 rc = i9100_audss_init(&audio_audss, &audss_io, &audss_rates);
 if (rc != 0)
  goto fault;
 i9100_audio_diag.audss_initialized = audio_audss.initialized;
 i9100_audio_diag.audss_enabled = audio_audss.enabled;
 i9100_audio_diag.audss_active = audio_audss.active;

 /* Stage 4: I2S0 state machine, strictly disabled/inactive */
 i9100_audio_diag.stage = 4U;
 memset(&i2s_io, 0, sizeof(i2s_io));
 i2s_io.cookie = &audio_tokens[2];
 i2s_io.read32 = audio_stub_read32;
 i2s_io.write32 = audio_stub_write32;
 i2s_io.lock = audio_stub_lock;
 i2s_io.unlock = audio_stub_unlock;
 i2s_io.dma_idle = audio_stub_deny;
 i2s_io.dma_stop = audio_stub_deny;
 i2s_io.pads_idle = audio_stub_deny;

 rc = i9100_i2s_init(&audio_i2s, &i2s_io);
 if (rc != 0)
  goto fault;
 i9100_audio_diag.i2s_initialized = audio_i2s.initialized;
 i9100_audio_diag.i2s_enabled = audio_i2s.enabled;
 i9100_audio_diag.i2s_active = audio_i2s.active;

 /* Stage 5: PL330 + PL330 ring + 3 guarded DMA buffers (BOUND only) */
 i9100_audio_diag.stage = 5U;
 memset(&pl330_io, 0, sizeof(pl330_io));
 pl330_io.cookie = &audio_tokens[3];
 pl330_io.read32 = audio_stub_read32;
 pl330_io.write32 = audio_stub_write32;
 pl330_io.lock = audio_stub_lock;
 pl330_io.unlock = audio_stub_unlock;
 pl330_io.now_ns = audio_stub_now_ns;
 pl330_io.delay_us = audio_stub_delay_us;

 rc = i9100_pl330_init(&audio_pl330, &pl330_io, 0U, 3U);
 if (rc != 0)
  goto fault;
 i9100_audio_diag.pl330_initialized = audio_pl330.initialized;
 i9100_audio_diag.pl330_enabled = audio_pl330.enabled;
 i9100_audio_diag.pl330_active = audio_pl330.active;

 memset(&ring_io, 0, sizeof(ring_io));
 ring_io.registers = pl330_io;
 ring_io.registers.cookie = &audio_tokens[4];
 ring_io.requests_cookie = &audio_tokens[4];
 ring_io.quiesce_requests = audio_stub_deny;

 rc = i9100_pl330_ring_init(&audio_pl330_ring, &ring_io);
 if (rc != 0)
  goto fault;
 i9100_audio_diag.pl330_ring_initialized = audio_pl330_ring.initialized;
 i9100_audio_diag.pl330_ring_enabled = audio_pl330_ring.enabled;
 i9100_audio_diag.pl330_ring_active = audio_pl330_ring.active;

 for (i = 0U; i < 3U; i++) {
  memset(&dma_io, 0, sizeof(dma_io));
  dma_io.cookie = &audio_tokens[5];
  dma_io.lock = audio_stub_lock;
  dma_io.unlock = audio_stub_unlock;
  dma_io.sync = audio_stub_dma_sync;
  dma_io.is_idle = audio_stub_deny;
  dma_io.release = audio_stub_dma_release;
  rc = i9100_dma_bind(&audio_dma_buf[i], &dma_io,
                      (uintptr_t)&audio_dma_stub_storage[i][0],
                      0x40000000U + i * 64U, 64U);
  if (rc != 0)
   goto fault;
  i9100_audio_diag.dma_buffers_bound++;
 }

 /* Stage 6: Yamaha MC1N2 codec state machine, strictly disabled/silent */
 i9100_audio_diag.stage = 6U;
 memset(&mc_io, 0, sizeof(mc_io));
 mc_io.cookie = &audio_tokens[6];
 mc_io.transfer = audio_stub_i2c_transfer;
 mc_io.claim = audio_stub_lock;
 mc_io.release = audio_stub_unlock;
 mc_io.now_ns = audio_stub_now_ns;
 mc_io.delay_us = audio_stub_delay_us;

 rc = i9100_mc1n2_init(&audio_mc1n2, &mc_io);
 if (rc != 0)
  goto fault;
 i9100_audio_diag.mc1n2_initialized = audio_mc1n2.initialized;
 i9100_audio_diag.mc1n2_enabled = audio_mc1n2.enabled;
 i9100_audio_diag.mc1n2_output_powered = audio_mc1n2.output_powered;

 /* Stage 7: PCM ring + PCM stream + Audio user session (low_output_allowed=0) */
 i9100_audio_diag.stage = 7U;
 rc = i9100_pcm_ring_init(&audio_pcm_ring, audio_pcm_ring_storage, 32U);
 if (rc != 0)
  goto fault;
 i9100_audio_diag.pcm_ring_initialized = (audio_pcm_ring.capacity == 32U) ? 1U : 0U;

 memset(&pcm_io, 0, sizeof(pcm_io));
 pcm_io.cookie = &audio_tokens[7];
 pcm_io.lock = audio_stub_lock;
 pcm_io.unlock = audio_stub_unlock;
 pcm_io.ensure_muted = audio_stub_deny;

 rc = i9100_pcm_stream_init(&audio_pcm_stream, &pcm_io,
                            &audio_pl330, &audio_i2s,
                            &audio_dma_buf[0], &audio_dma_buf[1], &audio_dma_buf[2]);
 if (rc != 0)
  goto fault;
 i9100_audio_diag.pcm_stream_initialized = audio_pcm_stream.initialized;
 i9100_audio_diag.pcm_stream_enabled = audio_pcm_stream.enabled;
 i9100_audio_diag.pcm_stream_started = audio_pcm_stream.started;

 memset(&user_io, 0, sizeof(user_io));
 user_io.cookie = &audio_tokens[7];
 user_io.invoke = audio_stub_user_invoke;
 user_io.snapshot = audio_stub_user_snapshot;

 rc = i9100_audio_user_session_init(&audio_user_session, 1, &user_io, 1U, 0);
 if (rc != 0)
  goto fault;
 i9100_audio_diag.user_session_initialized = audio_user_session.initialized;
 i9100_audio_diag.user_session_low_output_allowed = audio_user_session.low_output_allowed;

 /* Stage 8: BOUND complete with zero physical I/O */
 i9100_audio_diag.stage = 8U;
 audio_sync_io_counters();
 i9100_audio_diag.last_error = 0;
 i9100_audio_diag.state = I9100_AUDIO_BOOT_BOUND;
 audio_boot_done = 1U;
 return 0;

fault:
 i9100_audio_diag.last_error = rc;
 audio_sync_io_counters();
 i9100_audio_diag.state = I9100_AUDIO_BOOT_FAULT;
 audio_boot_done = 1U;
 return rc;
}

#ifndef KERNEL
void i9100_audio_boot_reset_for_test(void)
{
 audio_boot_done = 0U;
 memset(&audio_io_ctx, 0, sizeof(audio_io_ctx));
 memset(audio_tokens, 0, sizeof(audio_tokens));
 memset(&audio_mclk, 0, sizeof(audio_mclk));
 memset(&audio_domain, 0, sizeof(audio_domain));
 memset(&audio_audss, 0, sizeof(audio_audss));
 memset(&audio_i2s, 0, sizeof(audio_i2s));
 memset(&audio_pl330, 0, sizeof(audio_pl330));
 memset(&audio_pl330_ring, 0, sizeof(audio_pl330_ring));
 memset(&audio_mc1n2, 0, sizeof(audio_mc1n2));
 memset(audio_dma_buf, 0, sizeof(audio_dma_buf));
 memset(&audio_pcm_ring, 0, sizeof(audio_pcm_ring));
 memset(&audio_pcm_stream, 0, sizeof(audio_pcm_stream));
 memset(&audio_user_session, 0, sizeof(audio_user_session));
 i9100_audio_diag.magic = I9100_AUDIO_BOOT_DIAG_MAGIC;
 i9100_audio_diag.version = I9100_AUDIO_BOOT_DIAG_VERSION;
 i9100_audio_diag.boot_arg_present = 0U;
 i9100_audio_diag.boot_arg_value = 0U;
 i9100_audio_diag.state = I9100_AUDIO_BOOT_OFF;
 i9100_audio_diag.stage = 0U;
 i9100_audio_diag.last_error = 0;
 i9100_audio_diag.profile_ok = 0U;
 i9100_audio_diag.mclk_initialized = 0U;
 i9100_audio_diag.mclk_enabled = 0U;
 i9100_audio_diag.mclk_owned = 0U;
 i9100_audio_diag.domain_initialized = 0U;
 i9100_audio_diag.domain_enabled = 0U;
 i9100_audio_diag.domain_owned = 0U;
 i9100_audio_diag.audss_initialized = 0U;
 i9100_audio_diag.audss_enabled = 0U;
 i9100_audio_diag.audss_active = 0U;
 i9100_audio_diag.i2s_initialized = 0U;
 i9100_audio_diag.i2s_enabled = 0U;
 i9100_audio_diag.i2s_active = 0U;
 i9100_audio_diag.pl330_initialized = 0U;
 i9100_audio_diag.pl330_enabled = 0U;
 i9100_audio_diag.pl330_active = 0U;
 i9100_audio_diag.pl330_ring_initialized = 0U;
 i9100_audio_diag.pl330_ring_enabled = 0U;
 i9100_audio_diag.pl330_ring_active = 0U;
 i9100_audio_diag.mc1n2_initialized = 0U;
 i9100_audio_diag.mc1n2_enabled = 0U;
 i9100_audio_diag.mc1n2_output_powered = 0U;
 i9100_audio_diag.dma_buffers_bound = 0U;
 i9100_audio_diag.pcm_ring_initialized = 0U;
 i9100_audio_diag.pcm_stream_initialized = 0U;
 i9100_audio_diag.pcm_stream_enabled = 0U;
 i9100_audio_diag.pcm_stream_started = 0U;
 i9100_audio_diag.user_session_initialized = 0U;
 i9100_audio_diag.user_session_low_output_allowed = 0U;
 i9100_audio_diag.mmio_read_ops = 0U;
 i9100_audio_diag.mmio_write_ops = 0U;
 i9100_audio_diag.i2c_io_ops = 0U;
 i9100_audio_diag.claim_ops = 0U;
 i9100_audio_diag.delay_ops = 0U;
 i9100_audio_diag.dma_sync_ops = 0U;
 i9100_audio_diag.init_calls = 0U;
}
#endif
