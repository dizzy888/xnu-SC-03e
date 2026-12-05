/* SPDX-License-Identifier: BSD-2-Clause
 * Wave 18 Stage 18B-1: Default-OFF boot-arg gated wiring for the GT-I9100
 * Radio power state machine + Bluetooth pure-C stack (UART / H4 / ROM Probe /
 * Boot / ACL / Stream) into the unified mach_kernel.
 *
 * Safety contract:
 * - Default OFF (i9100bt missing or 0): zero GPIO/UART/PMIC/RF access,
 *   zero impact on iOS 6 boot, Mali-400 GPU Stage 3, display_zc, MobileCal F3,
 *   MobileSafari, ALS, Haptic, Inertial Sensors, Audio, or Camera.
 * - Enabled (i9100bt=1): validates the U1 board profile and binds GPIO broker,
 *   Radio power default-OFF gate, Radio survey argument gate, UART-BT +
 *   115200 baud plan, H4 framing, BT ROM probe (PREPARED), and upper-layer
 *   Boot/ACL/Stream default-OFF gates to BOUND using zero-I/O stub callbacks;
 *   NEVER writes GPIO/UART/PMIC hardware, NEVER powers RF, zero heap
 *   allocation, bounded execution, and never panics.
 * - Exposes read-only diagnostic state via global symbol i9100_bt_diag. */
#include "i9100_bt_diag_boot.h"
#include "i9100_peripheral_board.h"
#include "i9100_gpio_broker.h"
#include "i9100_radio_power.h"
#include "i9100_radio_survey.h"
#include "i9100_uart_bluetooth.h"
#include "i9100_bluetooth_h4.h"
#include "i9100_bt_probe.h"
#include "i9100_bt_boot.h"
#include "i9100_bt_acl.h"
#include "i9100_bt_stream.h"
#include <string.h>

#ifdef KERNEL
/* Weak default-OFF PMIC read endpoint so i9100_radio_survey.o links cleanly
 * with N_UNDF == 0 until the shared power provider (i9100_power_shared.cpp)
 * is wired in a later wave. Zero hardware I/O. */
__attribute__((weak))
int i9100_power_read_pmic(struct i9100_power_read_client *client,
                          unsigned reg, uint8_t *out)
{
 (void)client;
 (void)reg;
 (void)out;
 return I9100_SHARED_DISABLED;
}
#endif

struct i9100_bt_diag_io_ctx {
 uint32_t gpio_read_ops;
 uint32_t gpio_write_ops;
 uint32_t uart_read_ops;
 uint32_t uart_write_ops;
 uint32_t h4_write_ops;
 uint32_t h4_quiesce_ops;
 uint32_t probe_read_ops;
 uint32_t supply_ops;
 uint32_t delay_ops;
 uint32_t gpio_lock_depth;
 uint32_t radio_lock_depth;
 uint32_t uart_lock_depth;
 uint32_t h4_lock_depth;
 uint32_t probe_lock_depth;
 uint64_t synthetic_ns;
};

volatile struct i9100_bt_diag_boot_info i9100_bt_diag = {
 I9100_BT_DIAG_BOOT_MAGIC,
 I9100_BT_DIAG_BOOT_VERSION,
 0U, 0U, I9100_BT_DIAG_BOOT_OFF, 0U, 0,
 0U, 0U,
 0U, 0U, 0U, 0U,
 0U, 0U, 0U, 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
 0U
};

static struct i9100_bt_diag_io_ctx bt_io_ctx;
static struct i9100_gpio_broker bt_gpio_broker;
static struct i9100_radio_power bt_radio_power;
static struct i9100_uart_bluetooth bt_uart;
static struct i9100_bt_h4 bt_h4;
static struct i9100_bt_probe bt_probe;
static struct i9100_bt_boot bt_boot_sm;
static struct i9100_bt_acl bt_acl_sm;
static struct i9100_bt_stream bt_stream_sm;
static uint32_t bt_boot_done;

static uint32_t bt_stub_gpio_read32(void *cookie, unsigned region, unsigned offset)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 (void)region;
 (void)offset;
 if (ctx)
  ctx->gpio_read_ops++;
 return 0U;
}

static void bt_stub_gpio_write32(void *cookie, unsigned region, unsigned offset, uint32_t value)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 (void)region;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->gpio_write_ops++;
}

static int bt_stub_gpio_lock(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (!ctx || ctx->gpio_lock_depth)
  return -1;
 ctx->gpio_lock_depth = 1U;
 return 0;
}

static void bt_stub_gpio_unlock(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (ctx && ctx->gpio_lock_depth)
  ctx->gpio_lock_depth = 0U;
}

static int bt_stub_radio_lock(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (!ctx || ctx->radio_lock_depth)
  return -1;
 ctx->radio_lock_depth = 1U;
 return 0;
}

static void bt_stub_radio_unlock(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (ctx && ctx->radio_lock_depth)
  ctx->radio_lock_depth = 0U;
}

static uint64_t bt_stub_now_ns(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (!ctx)
  return 0ULL;
 ctx->synthetic_ns += 1000ULL;
 return ctx->synthetic_ns;
}

static int bt_stub_delay_us(void *cookie, uint32_t us)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 (void)us;
 if (ctx)
  ctx->delay_ops++;
 return I9100_RADIO_DISABLED;
}

static int bt_stub_transports_idle(void *cookie, enum i9100_radio_role role)
{
 (void)cookie;
 (void)role;
 return 0;
}

static int bt_stub_supply_get(void *cookie, unsigned *owned)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (ctx)
  ctx->supply_ops++;
 if (owned)
  *owned = 0U;
 return I9100_RADIO_DISABLED;
}

static int bt_stub_supply_verify(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (ctx)
  ctx->supply_ops++;
 return I9100_RADIO_DISABLED;
}

static int bt_stub_supply_put(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (ctx)
  ctx->supply_ops++;
 return I9100_RADIO_DISABLED;
}

static uint32_t bt_stub_uart_read32(void *cookie, unsigned off)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 (void)off;
 if (ctx)
  ctx->uart_read_ops++;
 return 0U;
}

static uint8_t bt_stub_uart_read8(void *cookie, unsigned off)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 (void)off;
 if (ctx)
  ctx->uart_read_ops++;
 return 0U;
}

static void bt_stub_uart_write32(void *cookie, unsigned off, uint32_t val)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 (void)off;
 (void)val;
 if (ctx)
  ctx->uart_write_ops++;
}

static void bt_stub_uart_write8(void *cookie, unsigned off, uint8_t val)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 (void)off;
 (void)val;
 if (ctx)
  ctx->uart_write_ops++;
}

static int bt_stub_uart_lock(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (!ctx || ctx->uart_lock_depth)
  return -1;
 ctx->uart_lock_depth = 1U;
 return 0;
}

static void bt_stub_uart_unlock(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (ctx && ctx->uart_lock_depth)
  ctx->uart_lock_depth = 0U;
}

static int bt_stub_h4_lock(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (!ctx || ctx->h4_lock_depth)
  return -1;
 ctx->h4_lock_depth = 1U;
 return 0;
}

static void bt_stub_h4_unlock(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (ctx && ctx->h4_lock_depth)
  ctx->h4_lock_depth = 0U;
}

static int bt_stub_probe_lock(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (!ctx || ctx->probe_lock_depth)
  return -1;
 ctx->probe_lock_depth = 1U;
 return 0;
}

static void bt_stub_probe_unlock(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (ctx && ctx->probe_lock_depth)
  ctx->probe_lock_depth = 0U;
}

static int bt_stub_h4_write(void *cookie, const uint8_t *buf, unsigned len, unsigned *sent)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 (void)buf;
 (void)len;
 if (ctx)
  ctx->h4_write_ops++;
 if (sent)
  *sent = 0U;
 return I9100_BT_DISABLED;
}

static int bt_stub_h4_quiesce(void *cookie)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 if (ctx)
  ctx->h4_quiesce_ops++;
 return I9100_BT_DISABLED;
}

static int bt_stub_probe_read(void *cookie, uint8_t *buf, unsigned cap, unsigned *got)
{
 struct i9100_bt_diag_io_ctx *ctx = (struct i9100_bt_diag_io_ctx *)cookie;
 (void)buf;
 (void)cap;
 if (ctx)
  ctx->probe_read_ops++;
 if (got)
  *got = 0U;
 return I9100_BT_BOOT_DISABLED;
}

static int bt_stub_probe_verify_link(void *cookie, uint32_t fresh_generation)
{
 (void)cookie;
 return fresh_generation == 1U ? 0 : I9100_BT_BOOT_OWNER;
}

static void bt_sync_io_counters(void)
{
 i9100_bt_diag.gpio_read_ops = bt_io_ctx.gpio_read_ops;
 i9100_bt_diag.gpio_write_ops = bt_io_ctx.gpio_write_ops;
 i9100_bt_diag.uart_read_ops = bt_io_ctx.uart_read_ops;
 i9100_bt_diag.uart_write_ops = bt_io_ctx.uart_write_ops;
 i9100_bt_diag.h4_write_ops = bt_io_ctx.h4_write_ops;
 i9100_bt_diag.h4_quiesce_ops = bt_io_ctx.h4_quiesce_ops;
 i9100_bt_diag.probe_read_ops = bt_io_ctx.probe_read_ops;
 i9100_bt_diag.supply_ops = bt_io_ctx.supply_ops;
 i9100_bt_diag.delay_ops = bt_io_ctx.delay_ops;
}

int i9100_bt_diag_boot_init(int boot_arg_present, uint32_t boot_arg_value)
{
 struct i9100_gpio_io gpio_io;
 struct i9100_radio_io radio_io;
 struct i9100_uart_io uart_io;
 struct i9100_uart_baud_plan baud_plan;
 struct i9100_bt_io h4_io;
 struct i9100_bt_probe_io probe_io;
 struct i9100_bt_probe_status probe_status;
 int rc;

 i9100_bt_diag.magic = I9100_BT_DIAG_BOOT_MAGIC;
 i9100_bt_diag.version = I9100_BT_DIAG_BOOT_VERSION;
 i9100_bt_diag.init_calls++;

 if (bt_boot_done)
  return i9100_bt_diag.last_error;

 i9100_bt_diag.boot_arg_present = boot_arg_present ? 1U : 0U;
 i9100_bt_diag.boot_arg_value = boot_arg_present ? boot_arg_value : 0U;

 if (!boot_arg_present || boot_arg_value == 0U) {
  i9100_bt_diag.state = I9100_BT_DIAG_BOOT_OFF;
  i9100_bt_diag.stage = 0U;
  i9100_bt_diag.last_error = 0;
  bt_sync_io_counters();
  bt_boot_done = 1U;
  return 0;
 }

 if (boot_arg_value != 1U) {
  i9100_bt_diag.state = I9100_BT_DIAG_BOOT_MALFORMED;
  i9100_bt_diag.stage = 0U;
  i9100_bt_diag.last_error = I9100_BT_DISABLED;
  bt_sync_io_counters();
  bt_boot_done = 1U;
  return I9100_BT_DISABLED;
 }

 memset(&bt_io_ctx, 0, sizeof(bt_io_ctx));
 memset(&bt_gpio_broker, 0, sizeof(bt_gpio_broker));
 memset(&bt_radio_power, 0, sizeof(bt_radio_power));
 memset(&bt_uart, 0, sizeof(bt_uart));
 memset(&bt_h4, 0, sizeof(bt_h4));
 memset(&bt_probe, 0, sizeof(bt_probe));
 memset(&bt_boot_sm, 0, sizeof(bt_boot_sm));
 memset(&bt_acl_sm, 0, sizeof(bt_acl_sm));
 memset(&bt_stream_sm, 0, sizeof(bt_stream_sm));

 /* Stage 1: Validate U1 board peripheral profile */
 i9100_bt_diag.stage = 1U;
 rc = i9100_u1_profile_validate();
 if (rc != 0)
  goto fault;
 i9100_bt_diag.profile_ok = 1U;
 i9100_bt_diag.broker_banks = I9100_BANK_COUNT;

 /* Stage 2: GPIO broker + Radio power default-OFF gate + Radio survey gate */
 i9100_bt_diag.stage = 2U;
 memset(&gpio_io, 0, sizeof(gpio_io));
 gpio_io.cookie = &bt_io_ctx;
 gpio_io.read32 = bt_stub_gpio_read32;
 gpio_io.write32 = bt_stub_gpio_write32;
 gpio_io.lock = bt_stub_gpio_lock;
 gpio_io.unlock = bt_stub_gpio_unlock;
 rc = i9100_gpio_broker_init(&bt_gpio_broker, &gpio_io,
                             i9100_u1_banks, I9100_BANK_COUNT);
 if (rc != 0)
  goto fault;

 memset(&radio_io, 0, sizeof(radio_io));
 radio_io.cookie = &bt_io_ctx;
 radio_io.lock = bt_stub_radio_lock;
 radio_io.unlock = bt_stub_radio_unlock;
 radio_io.now_ns = bt_stub_now_ns;
 radio_io.delay_us = bt_stub_delay_us;
 radio_io.transports_idle = bt_stub_transports_idle;
 radio_io.supply_get = bt_stub_supply_get;
 radio_io.supply_verify = bt_stub_supply_verify;
 radio_io.supply_put = bt_stub_supply_put;
 rc = i9100_radio_power_init(&bt_radio_power, 0, &bt_gpio_broker, &radio_io, 1);
 if (rc != I9100_RADIO_DISABLED)
  goto fault;
 i9100_bt_diag.radio_power_default_off_ok = 1U;
 i9100_bt_diag.radio_power_enabled = bt_radio_power.enabled;
 i9100_bt_diag.radio_power_ready = bt_radio_power.ready;

 rc = i9100_radio_survey_read((struct i9100_power_read_client *)0,
                              (struct i9100_radio_survey *)0);
 if (rc != I9100_SHARED_ARGUMENT)
  goto fault;
 i9100_bt_diag.radio_survey_checked = 1U;

 /* Stage 3: UART0 Bluetooth state machine + 115200 baud plan (pure math) */
 i9100_bt_diag.stage = 3U;
 memset(&uart_io, 0, sizeof(uart_io));
 uart_io.cookie = &bt_io_ctx;
 uart_io.read32 = bt_stub_uart_read32;
 uart_io.read8 = bt_stub_uart_read8;
 uart_io.write32 = bt_stub_uart_write32;
 uart_io.write8 = bt_stub_uart_write8;
 uart_io.lock = bt_stub_uart_lock;
 uart_io.unlock = bt_stub_uart_unlock;
 uart_io.now_ns = bt_stub_now_ns;
 uart_io.delay_us = bt_stub_delay_us;
 rc = i9100_uart_bt_init(&bt_uart, &uart_io);
 if (rc != 0)
  goto fault;
 i9100_bt_diag.uart_initialized = bt_uart.initialized;
 i9100_bt_diag.uart_enabled = bt_uart.enabled;
 i9100_bt_diag.uart_prepared = bt_uart.prepared;
 i9100_bt_diag.uart_fault = bt_uart.fault;

 memset(&baud_plan, 0, sizeof(baud_plan));
 rc = i9100_uart_bt_baud_plan(100000000U, 115200U,
                              I9100_UART_SLOT_PATTERN, &baud_plan);
 if (rc != 0)
  goto fault;
 i9100_bt_diag.uart_baud_plan_ok = 1U;
 i9100_bt_diag.uart_planned_baud = baud_plan.actual_baud;

 /* Stage 4: H4 framing state machine, strictly initialized and disabled */
 i9100_bt_diag.stage = 4U;
 memset(&h4_io, 0, sizeof(h4_io));
 h4_io.cookie = &bt_io_ctx;
 h4_io.lock = bt_stub_h4_lock;
 h4_io.unlock = bt_stub_h4_unlock;
 h4_io.write = bt_stub_h4_write;
 h4_io.quiesce = bt_stub_h4_quiesce;
 h4_io.now_ns = bt_stub_now_ns;
 rc = i9100_bt_init(&bt_h4, &h4_io);
 if (rc != 0)
  goto fault;
 i9100_bt_diag.h4_initialized = bt_h4.initialized;
 i9100_bt_diag.h4_enabled = bt_h4.enabled;
 i9100_bt_diag.h4_fault = bt_h4.fault;

 /* Stage 5: BT ROM Probe PREPARED bind (zero UART/RF I/O) + upper layer
  * Boot / ACL / Stream default-OFF gates */
 i9100_bt_diag.stage = 5U;
 memset(&probe_io, 0, sizeof(probe_io));
 probe_io.h4.cookie = &bt_io_ctx;
 probe_io.h4.lock = bt_stub_probe_lock;
 probe_io.h4.unlock = bt_stub_probe_unlock;
 probe_io.h4.write = bt_stub_h4_write;
 probe_io.h4.quiesce = bt_stub_h4_quiesce;
 probe_io.h4.now_ns = bt_stub_now_ns;
 probe_io.cookie = &bt_io_ctx;
 probe_io.read = bt_stub_probe_read;
 probe_io.verify_link = bt_stub_probe_verify_link;

 rc = i9100_bt_probe_init(&bt_probe, 0, &probe_io, 1U, 5000U);
 if (rc != I9100_BT_BOOT_DISABLED)
  goto fault;
 rc = i9100_bt_probe_init(&bt_probe, 1, &probe_io, 1U, 5000U);
 if (rc != 0)
  goto fault;
 memset(&probe_status, 0, sizeof(probe_status));
 rc = i9100_bt_probe_status(&bt_probe, &probe_status);
 if (rc != 0)
  goto fault;
 i9100_bt_diag.probe_initialized = probe_status.initialized;
 i9100_bt_diag.probe_enabled = probe_status.enabled;
 i9100_bt_diag.probe_phase = probe_status.phase;
 i9100_bt_diag.probe_fault = probe_status.fault;
 i9100_bt_diag.probe_completed = probe_status.completed;

 rc = i9100_bt_boot_init(&bt_boot_sm, 0, (const struct i9100_bt_boot_io *)0,
                         (const struct i9100_bt_boot_profile *)0,
                         (const uint8_t *)0, 0U,
                         (const struct i9100_bt_hcd_record *)0, 0U, 1U);
 if (rc != I9100_BT_BOOT_DISABLED)
  goto fault;
 i9100_bt_diag.boot_default_off_ok = 1U;

 rc = i9100_bt_acl_init(&bt_acl_sm, 0, (const struct i9100_bt_acl_io *)0,
                        (const struct i9100_bt_boot_status *)0);
 if (rc != I9100_BA_DISABLED)
  goto fault;
 i9100_bt_diag.acl_default_off_ok = 1U;

 rc = i9100_bt_stream_init(&bt_stream_sm, 0,
                           (const struct i9100_bt_stream_io *)0, 1U, 115200U);
 if (rc != I9100_BTS_DISABLED)
  goto fault;
 i9100_bt_diag.stream_default_off_ok = 1U;

 /* Stage 6: BOUND complete with zero physical I/O */
 i9100_bt_diag.stage = 6U;
 bt_sync_io_counters();
 i9100_bt_diag.last_error = 0;
 i9100_bt_diag.state = I9100_BT_DIAG_BOOT_BOUND;
 bt_boot_done = 1U;
 return 0;

fault:
 i9100_bt_diag.last_error = rc;
 bt_sync_io_counters();
 i9100_bt_diag.state = I9100_BT_DIAG_BOOT_FAULT;
 bt_boot_done = 1U;
 return rc;
}

#ifndef KERNEL
void i9100_bt_diag_boot_reset_for_test(void)
{
 bt_boot_done = 0U;
 memset(&bt_io_ctx, 0, sizeof(bt_io_ctx));
 memset(&bt_gpio_broker, 0, sizeof(bt_gpio_broker));
 memset(&bt_radio_power, 0, sizeof(bt_radio_power));
 memset(&bt_uart, 0, sizeof(bt_uart));
 memset(&bt_h4, 0, sizeof(bt_h4));
 memset(&bt_probe, 0, sizeof(bt_probe));
 memset(&bt_boot_sm, 0, sizeof(bt_boot_sm));
 memset(&bt_acl_sm, 0, sizeof(bt_acl_sm));
 memset(&bt_stream_sm, 0, sizeof(bt_stream_sm));
 i9100_bt_diag.magic = I9100_BT_DIAG_BOOT_MAGIC;
 i9100_bt_diag.version = I9100_BT_DIAG_BOOT_VERSION;
 i9100_bt_diag.boot_arg_present = 0U;
 i9100_bt_diag.boot_arg_value = 0U;
 i9100_bt_diag.state = I9100_BT_DIAG_BOOT_OFF;
 i9100_bt_diag.stage = 0U;
 i9100_bt_diag.last_error = 0;
 i9100_bt_diag.profile_ok = 0U;
 i9100_bt_diag.broker_banks = 0U;
 i9100_bt_diag.radio_power_default_off_ok = 0U;
 i9100_bt_diag.radio_power_enabled = 0U;
 i9100_bt_diag.radio_power_ready = 0U;
 i9100_bt_diag.radio_survey_checked = 0U;
 i9100_bt_diag.uart_initialized = 0U;
 i9100_bt_diag.uart_enabled = 0U;
 i9100_bt_diag.uart_prepared = 0U;
 i9100_bt_diag.uart_fault = 0U;
 i9100_bt_diag.uart_baud_plan_ok = 0U;
 i9100_bt_diag.uart_planned_baud = 0U;
 i9100_bt_diag.h4_initialized = 0U;
 i9100_bt_diag.h4_enabled = 0U;
 i9100_bt_diag.h4_fault = 0U;
 i9100_bt_diag.probe_initialized = 0U;
 i9100_bt_diag.probe_enabled = 0U;
 i9100_bt_diag.probe_phase = 0U;
 i9100_bt_diag.probe_fault = 0U;
 i9100_bt_diag.probe_completed = 0U;
 i9100_bt_diag.boot_default_off_ok = 0U;
 i9100_bt_diag.acl_default_off_ok = 0U;
 i9100_bt_diag.stream_default_off_ok = 0U;
 i9100_bt_diag.gpio_read_ops = 0U;
 i9100_bt_diag.gpio_write_ops = 0U;
 i9100_bt_diag.uart_read_ops = 0U;
 i9100_bt_diag.uart_write_ops = 0U;
 i9100_bt_diag.h4_write_ops = 0U;
 i9100_bt_diag.h4_quiesce_ops = 0U;
 i9100_bt_diag.probe_read_ops = 0U;
 i9100_bt_diag.supply_ops = 0U;
 i9100_bt_diag.delay_ops = 0U;
 i9100_bt_diag.init_calls = 0U;
}
#endif
