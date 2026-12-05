/* SPDX-License-Identifier: BSD-2-Clause
 * Wave 16 Stage 16B-3b: Default-OFF boot-arg gated wiring for the GT-I9100
 * Inertial Sensors pure-C stack (K3DH + K3G + AK8975 + HID wire/queue) into
 * the unified mach_kernel.
 *
 * Safety contract:
 * - Default OFF (i9100sensors missing or 0): zero I2C/GPIO/PMIC access, zero
 *   impact on iOS 6 boot, Mali-400 GPU Stage 3, MobileCal F3, ALS, or Haptic.
 * - Enabled (i9100sensors=1): validates the U1 board table, initializes the
 *   pure-C K3DH/K3G/AK8975 state machines in inactive BOUND state and verifies
 *   iOS 6 HID usage mappings; NEVER enables sensor hardware, performs zero
 *   I2C/GPIO/PMIC MMIO writes, zero heap allocation, bounded execution, and
 *   never panics.
 * - Exposes read-only diagnostic state via global symbol i9100_sensors_diag. */
#include "i9100_sensors_boot.h"
#include "i9100_peripheral_board.h"
#include "i9100_sensors.h"
#include "i9100_sensor_hid_wire.h"
#include "i9100_sensor_hid_queue.h"
#include <string.h>

struct i9100_sensors_boot_io_ctx {
 uint32_t i2c_io_ops;
 uint32_t claim_ops;
 uint32_t delay_ops;
 uint64_t synthetic_ns;
};

volatile struct i9100_sensors_boot_diag i9100_sensors_diag = {
 I9100_SENSORS_BOOT_DIAG_MAGIC,
 I9100_SENSORS_BOOT_DIAG_VERSION,
 0U, 0U, I9100_SENSORS_BOOT_OFF, 0U, 0,
 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U,
 0U, 0U, 0U,
 0U,
 0U, 0U, 0U,
 0U
};

static struct i9100_sensors_boot_io_ctx sensors_io_ctx;
static struct i9100_sensor sensor_k3dh;
static struct i9100_sensor sensor_k3g;
static struct i9100_sensor sensor_ak8975;
static uint32_t sensors_boot_done;

static int sensors_stub_transfer(void *cookie, const struct i9100_i2c_message *msgs,
                                 unsigned count, unsigned *completed)
{
 struct i9100_sensors_boot_io_ctx *ctx = (struct i9100_sensors_boot_io_ctx *)cookie;
 (void)msgs;
 (void)count;
 if (ctx)
  ctx->i2c_io_ops++;
 if (completed)
  *completed = 0U;
 return I9100_SENSOR_DISABLED;
}

static int sensors_stub_claim(void *cookie)
{
 struct i9100_sensors_boot_io_ctx *ctx = (struct i9100_sensors_boot_io_ctx *)cookie;
 if (ctx)
  ctx->claim_ops++;
 return I9100_SENSOR_DISABLED;
}

static void sensors_stub_release(void *cookie)
{
 (void)cookie;
}

static uint64_t sensors_stub_now_ns(void *cookie)
{
 struct i9100_sensors_boot_io_ctx *ctx = (struct i9100_sensors_boot_io_ctx *)cookie;
 if (!ctx)
  return 0ULL;
 ctx->synthetic_ns += 1000ULL;
 return ctx->synthetic_ns;
}

static int sensors_stub_delay_us(void *cookie, uint32_t us)
{
 struct i9100_sensors_boot_io_ctx *ctx = (struct i9100_sensors_boot_io_ctx *)cookie;
 (void)us;
 if (ctx)
  ctx->delay_ops++;
 return I9100_SENSOR_DISABLED;
}

static void sensors_sync_io_counters(void)
{
 i9100_sensors_diag.i2c_io_ops = sensors_io_ctx.i2c_io_ops;
 i9100_sensors_diag.claim_ops = sensors_io_ctx.claim_ops;
 i9100_sensors_diag.delay_ops = sensors_io_ctx.delay_ops;
}

static void sensors_make_identity_cfg(struct i9100_sensor_config *cfg, enum i9100_sensor_kind kind)
{
 memset(cfg, 0, sizeof(*cfg));
 cfg->kind = kind;
 cfg->axis[0][0] = 1;
 cfg->axis[1][1] = 1;
 cfg->axis[2][2] = 1;
}

int i9100_sensors_boot_init(int boot_arg_present, uint32_t boot_arg_value)
{
 struct i9100_peripheral_i2c io;
 struct i9100_sensor_config cfg;
 uint32_t hid_ok = 0U;
 unsigned kind;
 int rc;

 i9100_sensors_diag.magic = I9100_SENSORS_BOOT_DIAG_MAGIC;
 i9100_sensors_diag.version = I9100_SENSORS_BOOT_DIAG_VERSION;
 i9100_sensors_diag.init_calls++;

 if (sensors_boot_done)
  return i9100_sensors_diag.last_error;

 i9100_sensors_diag.boot_arg_present = boot_arg_present ? 1U : 0U;
 i9100_sensors_diag.boot_arg_value = boot_arg_present ? boot_arg_value : 0U;

 if (!boot_arg_present || boot_arg_value == 0U) {
  i9100_sensors_diag.state = I9100_SENSORS_BOOT_OFF;
  i9100_sensors_diag.stage = 0U;
  i9100_sensors_diag.last_error = 0;
  sensors_sync_io_counters();
  sensors_boot_done = 1U;
  return 0;
 }

 if (boot_arg_value != 1U) {
  i9100_sensors_diag.state = I9100_SENSORS_BOOT_MALFORMED;
  i9100_sensors_diag.stage = 0U;
  i9100_sensors_diag.last_error = I9100_SENSOR_DISABLED;
  sensors_sync_io_counters();
  sensors_boot_done = 1U;
  return I9100_SENSOR_DISABLED;
 }

 memset(&sensors_io_ctx, 0, sizeof(sensors_io_ctx));
 memset(&sensor_k3dh, 0, sizeof(sensor_k3dh));
 memset(&sensor_k3g, 0, sizeof(sensor_k3g));
 memset(&sensor_ak8975, 0, sizeof(sensor_ak8975));

 i9100_sensors_diag.stage = 1U;
 rc = i9100_u1_profile_validate();
 if (rc != 0)
  goto fault;
 i9100_sensors_diag.profile_ok = 1U;

 memset(&io, 0, sizeof(io));
 io.cookie = &sensors_io_ctx;
 io.transfer = sensors_stub_transfer;
 io.claim = sensors_stub_claim;
 io.release = sensors_stub_release;
 io.now_ns = sensors_stub_now_ns;
 io.delay_us = sensors_stub_delay_us;

 i9100_sensors_diag.stage = 2U;
 sensors_make_identity_cfg(&cfg, I9100_SENSOR_K3DH);
 rc = i9100_sensor_init(&sensor_k3dh, &io, &cfg);
 if (rc != 0)
  goto fault;
 i9100_sensors_diag.k3dh_initialized = sensor_k3dh.initialized;
 i9100_sensors_diag.k3dh_active = sensor_k3dh.active;
 i9100_sensors_diag.k3dh_address = sensor_k3dh.address;

 i9100_sensors_diag.stage = 3U;
 sensors_make_identity_cfg(&cfg, I9100_SENSOR_K3G);
 rc = i9100_sensor_init(&sensor_k3g, &io, &cfg);
 if (rc != 0)
  goto fault;
 i9100_sensors_diag.k3g_initialized = sensor_k3g.initialized;
 i9100_sensors_diag.k3g_active = sensor_k3g.active;
 i9100_sensors_diag.k3g_address = sensor_k3g.address;

 i9100_sensors_diag.stage = 4U;
 sensors_make_identity_cfg(&cfg, I9100_SENSOR_AK8975);
 rc = i9100_sensor_init(&sensor_ak8975, &io, &cfg);
 if (rc != 0)
  goto fault;
 i9100_sensors_diag.ak8975_initialized = sensor_ak8975.initialized;
 i9100_sensors_diag.ak8975_active = sensor_ak8975.active;
 i9100_sensors_diag.ak8975_address = sensor_ak8975.address;
 i9100_sensors_diag.sensors_bound = 3U;

 i9100_sensors_diag.stage = 5U;
 for (kind = I9100_SENSOR_K3DH; kind <= I9100_SENSOR_AK8975; kind++) {
  uint32_t event_type = 0U, page = 0U, usage = 0U;
  rc = i9100_sensor_hid_usage(kind, &event_type, &page, &usage);
  if (rc != 0 || page != 0xff00U) {
   if (rc == 0)
    rc = I9100_SH_FAULT;
   goto fault;
  }
  hid_ok++;
 }
 i9100_sensors_diag.hid_usages_ok = hid_ok;

 i9100_sensors_diag.stage = 6U;
 sensors_sync_io_counters();
 i9100_sensors_diag.last_error = 0;
 i9100_sensors_diag.state = I9100_SENSORS_BOOT_BOUND;
 sensors_boot_done = 1U;
 return 0;

fault:
 i9100_sensors_diag.last_error = rc;
 sensors_sync_io_counters();
 i9100_sensors_diag.state = I9100_SENSORS_BOOT_FAULT;
 sensors_boot_done = 1U;
 return rc;
}

#ifndef KERNEL
void i9100_sensors_boot_reset_for_test(void)
{
 sensors_boot_done = 0U;
 memset(&sensors_io_ctx, 0, sizeof(sensors_io_ctx));
 memset(&sensor_k3dh, 0, sizeof(sensor_k3dh));
 memset(&sensor_k3g, 0, sizeof(sensor_k3g));
 memset(&sensor_ak8975, 0, sizeof(sensor_ak8975));
 i9100_sensors_diag.magic = I9100_SENSORS_BOOT_DIAG_MAGIC;
 i9100_sensors_diag.version = I9100_SENSORS_BOOT_DIAG_VERSION;
 i9100_sensors_diag.boot_arg_present = 0U;
 i9100_sensors_diag.boot_arg_value = 0U;
 i9100_sensors_diag.state = I9100_SENSORS_BOOT_OFF;
 i9100_sensors_diag.stage = 0U;
 i9100_sensors_diag.last_error = 0;
 i9100_sensors_diag.profile_ok = 0U;
 i9100_sensors_diag.sensors_bound = 0U;
 i9100_sensors_diag.k3dh_initialized = 0U;
 i9100_sensors_diag.k3dh_active = 0U;
 i9100_sensors_diag.k3dh_address = 0U;
 i9100_sensors_diag.k3g_initialized = 0U;
 i9100_sensors_diag.k3g_active = 0U;
 i9100_sensors_diag.k3g_address = 0U;
 i9100_sensors_diag.ak8975_initialized = 0U;
 i9100_sensors_diag.ak8975_active = 0U;
 i9100_sensors_diag.ak8975_address = 0U;
 i9100_sensors_diag.hid_usages_ok = 0U;
 i9100_sensors_diag.i2c_io_ops = 0U;
 i9100_sensors_diag.claim_ops = 0U;
 i9100_sensors_diag.delay_ops = 0U;
 i9100_sensors_diag.init_calls = 0U;
}
#endif
