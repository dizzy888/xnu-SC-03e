/* SPDX-License-Identifier: BSD-2-Clause
 * Wave 16 Stage 16B-2: Default-OFF boot-arg gated wiring for the GT-I9100
 * Haptic platform ownership / safety state machine stack into the unified
 * mach_kernel.
 *
 * Safety contract:
 * - Default OFF (i9100haptic missing or 0): zero GPIO/CMU/PWM/PMIC/motor
 *   access, zero impact on iOS 6 boot, Mali-400 GPU Stage 3, or MobileCal F3.
 * - Enabled (i9100haptic=1): validates the U1 board table and initializes the
 *   pure-C ownership stack (gpio_broker -> clock_gates -> pwm_haptic ->
 *   vibrator) to BOUND with EUR period 38022ns, NEVER energizes the motor,
 *   NEVER enables PWM/rail, performs zero GPIO/CMU/PWM/PMIC MMIO writes,
 *   zero heap allocation, bounded execution, and never panics.
 * - Exposes read-only diagnostic state via global symbol i9100_haptic_diag. */
#include "i9100_haptic_boot.h"
#include "i9100_peripheral_board.h"
#include "i9100_gpio_broker.h"
#include "i9100_clock_gates.h"
#include "i9100_pwm_haptic.h"
#include "i9100_vibrator.h"
#include <string.h>

struct i9100_haptic_boot_io_ctx {
 uint32_t gpio_io_ops;
 uint32_t clock_io_ops;
 uint32_t pwm_io_ops;
 uint32_t motor_io_ops;
 uint32_t rail_ops;
 uint32_t gpio_lock_depth;
 uint32_t clock_lock_depth;
 uint32_t pwm_lock_depth;
 uint32_t vib_lock_depth;
 uint64_t synthetic_ns;
};

volatile struct i9100_haptic_boot_diag i9100_haptic_diag = {
 I9100_HAPTIC_BOOT_DIAG_MAGIC,
 I9100_HAPTIC_BOOT_DIAG_VERSION,
 0U, 0U, I9100_HAPTIC_BOOT_OFF, 0U, 0,
 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U, 0U,
 0U, 0U, 0U, 0U, 0U,
 0U
};

static struct i9100_haptic_boot_io_ctx haptic_io_ctx;
static struct i9100_gpio_broker haptic_broker;
static struct i9100_clock_gates haptic_clocks;
static struct i9100_pwm_haptic haptic_pwm;
static struct i9100_vibrator haptic_vib;
static uint32_t haptic_boot_done;

static uint32_t haptic_gpio_read32(void *cookie, unsigned region, unsigned offset)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 (void)region;
 (void)offset;
 if (ctx)
  ctx->gpio_io_ops++;
 return 0U;
}

static void haptic_gpio_write32(void *cookie, unsigned region, unsigned offset, uint32_t value)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 (void)region;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->gpio_io_ops++;
}

static int haptic_gpio_lock(void *cookie)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 if (!ctx || ctx->gpio_lock_depth)
  return -1;
 ctx->gpio_lock_depth = 1U;
 return 0;
}

static void haptic_gpio_unlock(void *cookie)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 if (ctx && ctx->gpio_lock_depth)
  ctx->gpio_lock_depth = 0U;
}

static uint32_t haptic_clock_read32(void *cookie, unsigned offset)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 (void)offset;
 if (ctx)
  ctx->clock_io_ops++;
 return 0U;
}

static void haptic_clock_write32(void *cookie, unsigned offset, uint32_t value)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->clock_io_ops++;
}

static int haptic_clock_lock(void *cookie)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 if (!ctx || ctx->clock_lock_depth)
  return -1;
 ctx->clock_lock_depth = 1U;
 return 0;
}

static void haptic_clock_unlock(void *cookie)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 if (ctx && ctx->clock_lock_depth)
  ctx->clock_lock_depth = 0U;
}

static uint32_t haptic_pwm_read32(void *cookie, unsigned offset)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 (void)offset;
 if (ctx)
  ctx->pwm_io_ops++;
 return 0U;
}

static void haptic_pwm_write32(void *cookie, unsigned offset, uint32_t value)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->pwm_io_ops++;
}

static int haptic_pwm_lock(void *cookie)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 if (!ctx || ctx->pwm_lock_depth)
  return -1;
 ctx->pwm_lock_depth = 1U;
 return 0;
}

static void haptic_pwm_unlock(void *cookie)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 if (ctx && ctx->pwm_lock_depth)
  ctx->pwm_lock_depth = 0U;
}

static int haptic_vib_lock(void *cookie)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 if (!ctx || ctx->vib_lock_depth)
  return -1;
 ctx->vib_lock_depth = 1U;
 return 0;
}

static void haptic_vib_unlock(void *cookie)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 if (ctx && ctx->vib_lock_depth)
  ctx->vib_lock_depth = 0U;
}

static int haptic_vib_read(void *cookie, uint8_t reg, uint8_t *val)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 (void)reg;
 if (ctx)
  ctx->motor_io_ops++;
 if (val)
  *val = 0U;
 return I9100_VIB_DISABLED;
}

static int haptic_vib_write(void *cookie, uint8_t reg, uint8_t val)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 (void)reg;
 (void)val;
 if (ctx)
  ctx->motor_io_ops++;
 return I9100_VIB_DISABLED;
}

static int haptic_vib_rail(void *cookie, int enabled)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 (void)enabled;
 if (ctx)
  ctx->rail_ops++;
 return I9100_VIB_DISABLED;
}

static int haptic_vib_pwm_config(void *cookie, uint32_t period_ns, uint32_t duty_ns)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 (void)period_ns;
 (void)duty_ns;
 if (ctx)
  ctx->pwm_io_ops++;
 return I9100_VIB_DISABLED;
}

static int haptic_vib_pwm_enable(void *cookie, int enabled)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 (void)enabled;
 if (ctx)
  ctx->pwm_io_ops++;
 return I9100_VIB_DISABLED;
}

static int haptic_vib_arm_timeout(void *cookie, uint32_t ms)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 (void)ms;
 if (ctx)
  ctx->motor_io_ops++;
 return I9100_VIB_DISABLED;
}

static void haptic_vib_cancel_timeout(void *cookie)
{
 (void)cookie;
}

static uint64_t haptic_vib_now_ns(void *cookie)
{
 struct i9100_haptic_boot_io_ctx *ctx = (struct i9100_haptic_boot_io_ctx *)cookie;
 if (!ctx)
  return 0ULL;
 ctx->synthetic_ns += 1000ULL;
 return ctx->synthetic_ns;
}

static void haptic_sync_io_counters(void)
{
 i9100_haptic_diag.gpio_io_ops = haptic_io_ctx.gpio_io_ops;
 i9100_haptic_diag.clock_io_ops = haptic_io_ctx.clock_io_ops;
 i9100_haptic_diag.pwm_io_ops = haptic_io_ctx.pwm_io_ops;
 i9100_haptic_diag.motor_io_ops = haptic_io_ctx.motor_io_ops;
 i9100_haptic_diag.rail_ops = haptic_io_ctx.rail_ops;
}

int i9100_haptic_boot_init(int boot_arg_present, uint32_t boot_arg_value)
{
 struct i9100_gpio_io gpio_io;
 struct i9100_clock_io clock_io;
 struct i9100_pwm_io pwm_io;
 struct i9100_vibrator_io vib_io;
 int rc;

 i9100_haptic_diag.magic = I9100_HAPTIC_BOOT_DIAG_MAGIC;
 i9100_haptic_diag.version = I9100_HAPTIC_BOOT_DIAG_VERSION;
 i9100_haptic_diag.init_calls++;

 if (haptic_boot_done)
  return i9100_haptic_diag.last_error;

 i9100_haptic_diag.boot_arg_present = boot_arg_present ? 1U : 0U;
 i9100_haptic_diag.boot_arg_value = boot_arg_present ? boot_arg_value : 0U;

 if (!boot_arg_present || boot_arg_value == 0U) {
  i9100_haptic_diag.state = I9100_HAPTIC_BOOT_OFF;
  i9100_haptic_diag.stage = 0U;
  i9100_haptic_diag.last_error = 0;
  haptic_sync_io_counters();
  haptic_boot_done = 1U;
  return 0;
 }

 if (boot_arg_value != 1U) {
  i9100_haptic_diag.state = I9100_HAPTIC_BOOT_MALFORMED;
  i9100_haptic_diag.stage = 0U;
  i9100_haptic_diag.last_error = I9100_VIB_DISABLED;
  haptic_sync_io_counters();
  haptic_boot_done = 1U;
  return I9100_VIB_DISABLED;
 }

 memset(&haptic_io_ctx, 0, sizeof(haptic_io_ctx));
 memset(&haptic_broker, 0, sizeof(haptic_broker));
 memset(&haptic_clocks, 0, sizeof(haptic_clocks));
 memset(&haptic_pwm, 0, sizeof(haptic_pwm));
 memset(&haptic_vib, 0, sizeof(haptic_vib));

 i9100_haptic_diag.stage = 1U;
 rc = i9100_u1_profile_validate();
 if (rc != 0)
  goto fault;
 i9100_haptic_diag.profile_ok = 1U;
 i9100_haptic_diag.broker_banks = I9100_BANK_COUNT;

 i9100_haptic_diag.stage = 2U;
 memset(&gpio_io, 0, sizeof(gpio_io));
 gpio_io.cookie = &haptic_io_ctx;
 gpio_io.read32 = haptic_gpio_read32;
 gpio_io.write32 = haptic_gpio_write32;
 gpio_io.lock = haptic_gpio_lock;
 gpio_io.unlock = haptic_gpio_unlock;
 rc = i9100_gpio_broker_init(&haptic_broker, &gpio_io, i9100_u1_banks, I9100_BANK_COUNT);
 if (rc != 0)
  goto fault;

 i9100_haptic_diag.stage = 3U;
 memset(&clock_io, 0, sizeof(clock_io));
 clock_io.cookie = &haptic_io_ctx;
 clock_io.read32 = haptic_clock_read32;
 clock_io.write32 = haptic_clock_write32;
 clock_io.lock = haptic_clock_lock;
 clock_io.unlock = haptic_clock_unlock;
 rc = i9100_clock_init(&haptic_clocks, &clock_io, i9100_u1_gates, I9100_GATE_COUNT);
 if (rc != 0)
  goto fault;
 i9100_haptic_diag.clock_gates = I9100_GATE_COUNT;

 i9100_haptic_diag.stage = 4U;
 memset(&pwm_io, 0, sizeof(pwm_io));
 pwm_io.cookie = &haptic_io_ctx;
 pwm_io.read32 = haptic_pwm_read32;
 pwm_io.write32 = haptic_pwm_write32;
 pwm_io.lock = haptic_pwm_lock;
 pwm_io.unlock = haptic_pwm_unlock;
 rc = i9100_pwm_haptic_init(&haptic_pwm, &pwm_io, I9100_HAPTIC_BOOT_PCLK_HZ);
 if (rc != 0)
  goto fault;

 i9100_haptic_diag.stage = 5U;
 memset(&vib_io, 0, sizeof(vib_io));
 vib_io.cookie = &haptic_io_ctx;
 vib_io.lock = haptic_vib_lock;
 vib_io.unlock = haptic_vib_unlock;
 vib_io.haptic_read = haptic_vib_read;
 vib_io.haptic_write = haptic_vib_write;
 vib_io.rail = haptic_vib_rail;
 vib_io.pwm_config = haptic_vib_pwm_config;
 vib_io.pwm_enable = haptic_vib_pwm_enable;
 vib_io.arm_timeout = haptic_vib_arm_timeout;
 vib_io.cancel_timeout = haptic_vib_cancel_timeout;
 vib_io.now_ns = haptic_vib_now_ns;
 rc = i9100_vibrator_init(&haptic_vib, &vib_io, I9100_HAPTIC_BOOT_EUR_PERIOD_NS);
 if (rc != 0)
  goto fault;

 i9100_haptic_diag.stage = 6U;
 i9100_haptic_diag.pwm_initialized = haptic_pwm.initialized;
 i9100_haptic_diag.pwm_enabled = haptic_pwm.enabled;
 i9100_haptic_diag.pwm_running = haptic_pwm.running;
 i9100_haptic_diag.vibrator_initialized = haptic_vib.initialized;
 i9100_haptic_diag.vibrator_enabled = haptic_vib.enabled;
 i9100_haptic_diag.vibrator_active = haptic_vib.active;
 i9100_haptic_diag.vibrator_period_ns = haptic_vib.period_ns;
 haptic_sync_io_counters();
 i9100_haptic_diag.last_error = 0;
 i9100_haptic_diag.state = I9100_HAPTIC_BOOT_BOUND;
 haptic_boot_done = 1U;
 return 0;

fault:
 i9100_haptic_diag.last_error = rc;
 haptic_sync_io_counters();
 i9100_haptic_diag.state = I9100_HAPTIC_BOOT_FAULT;
 haptic_boot_done = 1U;
 return rc;
}

#ifndef KERNEL
void i9100_haptic_boot_reset_for_test(void)
{
 haptic_boot_done = 0U;
 memset(&haptic_io_ctx, 0, sizeof(haptic_io_ctx));
 memset(&haptic_broker, 0, sizeof(haptic_broker));
 memset(&haptic_clocks, 0, sizeof(haptic_clocks));
 memset(&haptic_pwm, 0, sizeof(haptic_pwm));
 memset(&haptic_vib, 0, sizeof(haptic_vib));
 i9100_haptic_diag.magic = I9100_HAPTIC_BOOT_DIAG_MAGIC;
 i9100_haptic_diag.version = I9100_HAPTIC_BOOT_DIAG_VERSION;
 i9100_haptic_diag.boot_arg_present = 0U;
 i9100_haptic_diag.boot_arg_value = 0U;
 i9100_haptic_diag.state = I9100_HAPTIC_BOOT_OFF;
 i9100_haptic_diag.stage = 0U;
 i9100_haptic_diag.last_error = 0;
 i9100_haptic_diag.profile_ok = 0U;
 i9100_haptic_diag.broker_banks = 0U;
 i9100_haptic_diag.clock_gates = 0U;
 i9100_haptic_diag.pwm_initialized = 0U;
 i9100_haptic_diag.pwm_enabled = 0U;
 i9100_haptic_diag.pwm_running = 0U;
 i9100_haptic_diag.vibrator_initialized = 0U;
 i9100_haptic_diag.vibrator_enabled = 0U;
 i9100_haptic_diag.vibrator_active = 0U;
 i9100_haptic_diag.vibrator_period_ns = 0U;
 i9100_haptic_diag.gpio_io_ops = 0U;
 i9100_haptic_diag.clock_io_ops = 0U;
 i9100_haptic_diag.pwm_io_ops = 0U;
 i9100_haptic_diag.motor_io_ops = 0U;
 i9100_haptic_diag.rail_ops = 0U;
 i9100_haptic_diag.init_calls = 0U;
}
#endif
