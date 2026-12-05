/* SPDX-License-Identifier: BSD-2-Clause
 * Wave 16 Stage 16B-1: Default-OFF boot-arg gated wiring for the CM3663 ALS
 * protocol/bus/poll stack into the unified GT-I9100 mach_kernel.
 *
 * Safety contract:
 * - Default OFF (i9100als missing or 0): zero GPIO/I2C access, zero impact on
 *   iOS 6 boot, Mali-400 GPU Stage 3, or MobileCal F3.
 * - Enabled (i9100als=1): validates the U1 board table and initializes the
 *   five-module pure-C stack (gpio_broker -> i2c_gpio_split -> cm3663_bus ->
 *   cm3663 -> als_poll) to BOUND using GPK2.2/GPK3.2 wiring with zero GPIO
 *   MMIO writes, zero heap allocation, bounded execution, and never panics.
 * - Exposes read-only diagnostic state via global symbol i9100_als_diag. */
#include "i9100_als_boot.h"
#include "i9100_peripheral_board.h"
#include "i9100_gpio_broker.h"
#include "i9100_i2c_gpio_split.h"
#include "i9100_cm3663_bus.h"
#include "i9100_als_poll.h"
#include <string.h>

struct i9100_als_boot_io_ctx {
 uint32_t io_ops;
 uint32_t lock_depth;
 uint64_t synthetic_ns;
};

struct i9100_als_boot_serial_ctx {
 uint32_t lock_depth;
};

volatile struct i9100_als_boot_diag i9100_als_diag = {
 I9100_ALS_BOOT_DIAG_MAGIC,
 I9100_ALS_BOOT_DIAG_VERSION,
 0U, 0U, I9100_ALS_BOOT_OFF, 0U, 0, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U
};

static struct i9100_als_boot_io_ctx als_io_ctx;
static struct i9100_als_boot_serial_ctx als_serial_ctx;
static struct i9100_gpio_broker als_broker;
static struct i9100_i2c_gpio_split als_split;
static struct i9100_cm3663_bus als_bus;
static struct i9100_cm3663_io als_cm_io;
static struct i9100_als_poll als_poll;
static uint32_t als_boot_done;

static uint32_t als_noop_read32(void *cookie, unsigned region, unsigned offset)
{
 struct i9100_als_boot_io_ctx *ctx = (struct i9100_als_boot_io_ctx *)cookie;
 (void)region;
 (void)offset;
 if (ctx)
  ctx->io_ops++;
 return 0U;
}

static void als_noop_write32(void *cookie, unsigned region, unsigned offset, uint32_t value)
{
 struct i9100_als_boot_io_ctx *ctx = (struct i9100_als_boot_io_ctx *)cookie;
 (void)region;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->io_ops++;
}

static int als_io_lock(void *cookie)
{
 struct i9100_als_boot_io_ctx *ctx = (struct i9100_als_boot_io_ctx *)cookie;
 if (!ctx || ctx->lock_depth)
  return -1;
 ctx->lock_depth = 1U;
 return 0;
}

static void als_io_unlock(void *cookie)
{
 struct i9100_als_boot_io_ctx *ctx = (struct i9100_als_boot_io_ctx *)cookie;
 if (ctx && ctx->lock_depth)
  ctx->lock_depth = 0U;
}

static uint64_t als_now_ns(void *cookie)
{
 struct i9100_als_boot_io_ctx *ctx = (struct i9100_als_boot_io_ctx *)cookie;
 if (!ctx)
  return 0ULL;
 ctx->synthetic_ns += 1000ULL;
 return ctx->synthetic_ns;
}

static int als_delay_us(void *cookie, uint32_t us)
{
 struct i9100_als_boot_io_ctx *ctx = (struct i9100_als_boot_io_ctx *)cookie;
 if (!ctx || us > 100000U)
  return -1;
 ctx->synthetic_ns += (uint64_t)us * 1000ULL;
 return 0;
}

static int als_serial_lock(void *cookie)
{
 struct i9100_als_boot_serial_ctx *ctx = (struct i9100_als_boot_serial_ctx *)cookie;
 if (!ctx || ctx->lock_depth)
  return -1;
 ctx->lock_depth = 1U;
 return 0;
}

static void als_serial_unlock(void *cookie)
{
 struct i9100_als_boot_serial_ctx *ctx = (struct i9100_als_boot_serial_ctx *)cookie;
 if (ctx && ctx->lock_depth)
  ctx->lock_depth = 0U;
}

int i9100_als_boot_init(int boot_arg_present, uint32_t boot_arg_value)
{
 struct i9100_gpio_io gpio_io;
 struct i9100_i2c_split_pins pins;
 struct i9100_i2c_timing timing;
 struct i9100_i2c_split_extent sextent;
 struct i9100_cm3663_bus_serial serial;
 struct i9100_cm3663_profile profile;
 struct i9100_als_poll_config poll_cfg;
 struct i9100_i2c_split_status split_st;
 struct i9100_cm3663_bus_status bus_st;
 struct i9100_als_poll_status poll_st;
 int rc;

 i9100_als_diag.magic = I9100_ALS_BOOT_DIAG_MAGIC;
 i9100_als_diag.version = I9100_ALS_BOOT_DIAG_VERSION;
 i9100_als_diag.init_calls++;

 if (als_boot_done)
  return i9100_als_diag.last_error;

 i9100_als_diag.boot_arg_present = boot_arg_present ? 1U : 0U;
 i9100_als_diag.boot_arg_value = boot_arg_present ? boot_arg_value : 0U;

 if (!boot_arg_present || boot_arg_value == 0U) {
  i9100_als_diag.state = I9100_ALS_BOOT_OFF;
  i9100_als_diag.stage = 0U;
  i9100_als_diag.last_error = 0;
  i9100_als_diag.gpio_io_ops = als_io_ctx.io_ops;
  als_boot_done = 1U;
  return 0;
 }

 if (boot_arg_value != 1U) {
  i9100_als_diag.state = I9100_ALS_BOOT_MALFORMED;
  i9100_als_diag.stage = 0U;
  i9100_als_diag.last_error = I9100_ALS_POLL_DISABLED;
  i9100_als_diag.gpio_io_ops = als_io_ctx.io_ops;
  als_boot_done = 1U;
  return I9100_ALS_POLL_DISABLED;
 }

 memset(&als_io_ctx, 0, sizeof(als_io_ctx));
 memset(&als_serial_ctx, 0, sizeof(als_serial_ctx));
 memset(&als_broker, 0, sizeof(als_broker));
 memset(&als_split, 0, sizeof(als_split));
 memset(&als_bus, 0, sizeof(als_bus));
 memset(&als_cm_io, 0, sizeof(als_cm_io));
 memset(&als_poll, 0, sizeof(als_poll));

 i9100_als_diag.stage = 1U;
 rc = i9100_u1_profile_validate();
 if (rc != 0)
  goto fault;
 i9100_als_diag.profile_ok = 1U;
 i9100_als_diag.broker_banks = I9100_BANK_COUNT;

 i9100_als_diag.stage = 2U;
 memset(&gpio_io, 0, sizeof(gpio_io));
 gpio_io.cookie = &als_io_ctx;
 gpio_io.read32 = als_noop_read32;
 gpio_io.write32 = als_noop_write32;
 gpio_io.lock = als_io_lock;
 gpio_io.unlock = als_io_unlock;
 rc = i9100_gpio_broker_init(&als_broker, &gpio_io, i9100_u1_banks, I9100_BANK_COUNT);
 if (rc != 0)
  goto fault;

 i9100_als_diag.stage = 3U;
 pins.sda_bank = I9100_GPK2;
 pins.sda_pin = 2U;
 pins.scl_bank = I9100_GPK3;
 pins.scl_pin = 2U;
 memset(&timing, 0, sizeof(timing));
 timing.cookie = &als_io_ctx;
 timing.now_ns = als_now_ns;
 timing.delay_us = als_delay_us;
 timing.half_us = 5U;
 timing.poll_bound = 16U;
 timing.stretch_ns = 500000ULL;
 timing.transfer_ns = 5000000ULL;
 memset(&sextent, 0, sizeof(sextent));
 sextent.broker_base = (uintptr_t)&als_broker;
 sextent.broker_bytes = sizeof(als_broker);
 sextent.broker_io_base = (uintptr_t)&als_io_ctx;
 sextent.broker_io_bytes = sizeof(als_io_ctx);
 sextent.cookie_base = (uintptr_t)&als_io_ctx;
 sextent.cookie_bytes = sizeof(als_io_ctx);
 rc = i9100_i2c_split_init(&als_split, &als_broker, &pins, &timing, &sextent);
 if (rc != 0)
  goto fault;

 i9100_als_diag.stage = 4U;
 memset(&serial, 0, sizeof(serial));
 serial.cookie = &als_serial_ctx;
 serial.lock = als_serial_lock;
 serial.unlock = als_serial_unlock;
 serial.parent_base = (uintptr_t)&als_serial_ctx;
 serial.parent_bytes = (uint32_t)sizeof(als_serial_ctx);
 als_cm_io.parent_base = (uintptr_t)&als_bus;
 als_cm_io.parent_bytes = (uint32_t)sizeof(als_bus);
 rc = i9100_cm3663_bus_init(&als_bus, &als_split, &serial, &timing, &als_cm_io);
 if (rc != 0)
  goto fault;

 i9100_als_diag.stage = 5U;
 profile.schema = I9100_CM3663_SCHEMA;
 profile.variant = I9100_CM3663_U1_PROFILE;
 poll_cfg.schema = I9100_ALS_POLL_SCHEMA;
 poll_cfg.stall_max = 0U;
 poll_cfg.stall_ns = 0ULL;
 rc = i9100_als_poll_init(&als_poll, &als_cm_io, &profile, &poll_cfg);
 if (rc != 0)
  goto fault;

 i9100_als_diag.stage = 6U;
 memset(&split_st, 0, sizeof(split_st));
 memset(&bus_st, 0, sizeof(bus_st));
 memset(&poll_st, 0, sizeof(poll_st));
 rc = i9100_i2c_split_status(&als_split, &split_st);
 if (rc != 0)
  goto fault;
 rc = i9100_cm3663_bus_status(&als_bus, &bus_st);
 if (rc != 0)
  goto fault;
 rc = i9100_als_poll_status(&als_poll, &poll_st);
 if (rc != 0)
  goto fault;

 i9100_als_diag.split_state = split_st.state;
 i9100_als_diag.bus_state = bus_st.state;
 i9100_als_diag.poll_state = poll_st.state;
 i9100_als_diag.poll_device_state = poll_st.device_state;
 i9100_als_diag.poll_queue_depth = poll_st.queue_depth;
 i9100_als_diag.gpio_io_ops = als_io_ctx.io_ops;
 i9100_als_diag.last_error = 0;
 i9100_als_diag.state = I9100_ALS_BOOT_BOUND;
 als_boot_done = 1U;
 return 0;

fault:
 i9100_als_diag.last_error = rc;
 i9100_als_diag.gpio_io_ops = als_io_ctx.io_ops;
 i9100_als_diag.state = I9100_ALS_BOOT_FAULT;
 als_boot_done = 1U;
 return rc;
}

#ifndef KERNEL
void i9100_als_boot_reset_for_test(void)
{
 als_boot_done = 0U;
 memset(&als_io_ctx, 0, sizeof(als_io_ctx));
 memset(&als_serial_ctx, 0, sizeof(als_serial_ctx));
 memset(&als_broker, 0, sizeof(als_broker));
 memset(&als_split, 0, sizeof(als_split));
 memset(&als_bus, 0, sizeof(als_bus));
 memset(&als_cm_io, 0, sizeof(als_cm_io));
 memset(&als_poll, 0, sizeof(als_poll));
 i9100_als_diag.magic = I9100_ALS_BOOT_DIAG_MAGIC;
 i9100_als_diag.version = I9100_ALS_BOOT_DIAG_VERSION;
 i9100_als_diag.boot_arg_present = 0U;
 i9100_als_diag.boot_arg_value = 0U;
 i9100_als_diag.state = I9100_ALS_BOOT_OFF;
 i9100_als_diag.stage = 0U;
 i9100_als_diag.last_error = 0;
 i9100_als_diag.profile_ok = 0U;
 i9100_als_diag.broker_banks = 0U;
 i9100_als_diag.split_state = 0U;
 i9100_als_diag.bus_state = 0U;
 i9100_als_diag.poll_state = 0U;
 i9100_als_diag.poll_device_state = 0U;
 i9100_als_diag.poll_queue_depth = 0U;
 i9100_als_diag.gpio_io_ops = 0U;
 i9100_als_diag.init_calls = 0U;
}
#endif
