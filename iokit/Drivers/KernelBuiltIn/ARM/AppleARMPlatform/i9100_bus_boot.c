/* SPDX-License-Identifier: BSD-2-Clause
 * Wave 19 Stage 19E: Default-OFF boot-arg gated wiring for the last 7
 * GT-I9100 shared bus / IRQ / SysMMU pure-C foundation modules
 * (gpio2_domain / i2c_gpio / i2c_samsung / irq_cascade / irq_registry /
 * irq_router / sysmmu) into the unified mach_kernel.
 *
 * Safety contract:
 * - Default OFF (i9100bus missing or 0): zero MMIO/GPIO/I2C/GIC/SysMMU
 *   hardware access, zero impact on iOS 6 boot, Mali-400 GPU Stage 3,
 *   display_zc, MobileCal F3, MobileSafari, or any other peripheral stack.
 * - Enabled (i9100bus=1): validates the U1 board profile and binds GPIO2
 *   domain, I2C GPIO & Samsung, IRQ cascade/registry/router, and SysMMU
 *   default-OFF gates to BOUND using zero-I/O stub callbacks; NEVER writes
 *   physical MMIO/GPIO/I2C/GIC/SysMMU hardware, zero heap allocation,
 *   bounded execution, and never panics.
 * - Exposes read-only diagnostic state via global symbol i9100_bus_diag. */
#include "i9100_bus_boot.h"
#include "i9100_peripheral_board.h"
#include "i9100_gpio2_domain.h"
#include "i9100_gpio_broker.h"
#include "i9100_i2c_gpio.h"
#include "i9100_i2c_samsung.h"
#include "i9100_irq_cascade.h"
#include "i9100_irq_registry.h"
#include "i9100_irq_router.h"
#include "i9100_sysmmu.h"
#include <string.h>

struct i9100_bus_boot_io_ctx {
 uint64_t synthetic_ns;
 uint32_t gdom_read_ops;
 uint32_t gdom_write_ops;
 uint32_t gpio_read_ops;
 uint32_t gpio_write_ops;
 uint32_t i2c_read_ops;
 uint32_t i2c_write_ops;
 uint32_t cascade_read_ops;
 uint32_t cascade_write_ops;
 uint32_t gic_read_ops;
 uint32_t gic_write_ops;
 uint32_t sysmmu_read_ops;
 uint32_t sysmmu_write_ops;
 uint32_t delay_ops;
 uint32_t barrier_ops;
 uint32_t gdom_lock_depth;
 uint32_t gpio_lock_depth;
 uint32_t i2c_lock_depth;
 uint32_t cascade_irq_depth;
 uint32_t gic_irq_depth;
 uint32_t sysmmu_lock_depth;
};

volatile struct i9100_bus_boot_info i9100_bus_diag = {
 I9100_BUS_BOOT_MAGIC,
 I9100_BUS_BOOT_VERSION,
 0U, 0U, I9100_BUS_BOOT_OFF, 0U, 0,
 0U,
 0U, 0U, 0U, 0U, 0U, 0U,
 0U, 0U,
 0U, 0U, 0U, 0U,
 0U, 0U, 0U, 0U, 0U,
 0U, 0U, 0U,
 0U,
 0U, 0U, 0U, 0U, 0U,
 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
 0U
};

static struct i9100_bus_boot_io_ctx bus_io_ctx;
static struct i9100_gdom_io bus_gdom_io;
static struct i9100_gpio2_domain bus_gdom;
static struct i9100_gpio_broker bus_gpio_broker;
static struct i9100_i2c_gpio bus_i2c_gpio;
static struct i9100_i2c_samsung bus_i2c_samsung;
static struct i9100_irq_cascade bus_cascade_eint;
static struct i9100_irq_cascade bus_cascade_comb;
static struct i9100_irq_registry bus_irq_reg;
static struct i9100_sysmmu bus_sysmmu;
static uint32_t bus_boot_done;

static int bus_stub_gdom_thread_ok(void *cookie)
{
 (void)cookie;
 return 0;
}

static int bus_stub_gdom_lock(void *cookie)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 if (!ctx || ctx->gdom_lock_depth)
  return -1;
 ctx->gdom_lock_depth = 1U;
 return 0;
}

static void bus_stub_gdom_unlock(void *cookie)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 if (ctx && ctx->gdom_lock_depth)
  ctx->gdom_lock_depth = 0U;
}

static uint32_t bus_stub_gdom_read32(void *cookie, unsigned offset)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)offset;
 if (ctx)
  ctx->gdom_read_ops++;
 return 0U;
}

static void bus_stub_gdom_write32(void *cookie, unsigned offset, uint32_t value)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->gdom_write_ops++;
}

static uint32_t bus_stub_gpio_read32(void *cookie, unsigned region, unsigned offset)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)region;
 (void)offset;
 if (ctx)
  ctx->gpio_read_ops++;
 return 0U;
}

static void bus_stub_gpio_write32(void *cookie, unsigned region, unsigned offset, uint32_t value)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)region;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->gpio_write_ops++;
}

static int bus_stub_gpio_lock(void *cookie)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 if (!ctx || ctx->gpio_lock_depth)
  return -1;
 ctx->gpio_lock_depth = 1U;
 return 0;
}

static void bus_stub_gpio_unlock(void *cookie)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 if (ctx && ctx->gpio_lock_depth)
  ctx->gpio_lock_depth = 0U;
}

static uint32_t bus_stub_i2c_read32(void *cookie, unsigned offset)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)offset;
 if (ctx)
  ctx->i2c_read_ops++;
 return 0U;
}

static void bus_stub_i2c_write32(void *cookie, unsigned offset, uint32_t value)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->i2c_write_ops++;
}

static int bus_stub_i2c_lock(void *cookie)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 if (!ctx || ctx->i2c_lock_depth)
  return -1;
 ctx->i2c_lock_depth = 1U;
 return 0;
}

static void bus_stub_i2c_unlock(void *cookie)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 if (ctx && ctx->i2c_lock_depth)
  ctx->i2c_lock_depth = 0U;
}

static uint64_t bus_stub_now_ns(void *cookie)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 if (!ctx)
  return 0ULL;
 ctx->synthetic_ns += 1000ULL;
 return ctx->synthetic_ns;
}

static int bus_stub_delay_us(void *cookie, uint32_t us)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)us;
 if (ctx)
  ctx->delay_ops++;
 return I9100_I2C_IO;
}

static uint32_t bus_stub_cascade_read32(void *cookie, unsigned region, unsigned offset)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)region;
 (void)offset;
 if (ctx)
  ctx->cascade_read_ops++;
 return 0U;
}

static void bus_stub_cascade_write32(void *cookie, unsigned region, unsigned offset, uint32_t value)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)region;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->cascade_write_ops++;
}

static uint32_t bus_stub_cascade_enter(void *cookie)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 if (ctx)
  ctx->cascade_irq_depth++;
 return 1U;
}

static void bus_stub_cascade_leave(void *cookie, uint32_t saved)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)saved;
 if (ctx && ctx->cascade_irq_depth)
  ctx->cascade_irq_depth--;
}

static int bus_stub_cascade_handler(void *cookie, unsigned child)
{
 (void)cookie;
 (void)child;
 return 0;
}

static uint32_t bus_stub_gic_read_dist(void *cookie, unsigned offset)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)offset;
 if (ctx)
  ctx->gic_read_ops++;
 return 0U;
}

static void bus_stub_gic_write_dist(void *cookie, unsigned offset, uint32_t value)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->gic_write_ops++;
}

static uint32_t bus_stub_gic_enter(void *cookie)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 if (ctx)
  ctx->gic_irq_depth++;
 return 1U;
}

static void bus_stub_gic_leave(void *cookie, uint32_t saved)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)saved;
 if (ctx && ctx->gic_irq_depth)
  ctx->gic_irq_depth--;
}

static int bus_stub_irq_handler(void *cookie, uint32_t ack)
{
 (void)cookie;
 (void)ack;
 return 0;
}

static uint32_t bus_stub_sysmmu_read32(void *cookie, unsigned unit, unsigned offset)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)unit;
 (void)offset;
 if (ctx)
  ctx->sysmmu_read_ops++;
 return 0U;
}

static void bus_stub_sysmmu_write32(void *cookie, unsigned unit, unsigned offset, uint32_t value)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 (void)unit;
 (void)offset;
 (void)value;
 if (ctx)
  ctx->sysmmu_write_ops++;
}

static int bus_stub_sysmmu_lock(void *cookie)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 if (!ctx || ctx->sysmmu_lock_depth)
  return -1;
 ctx->sysmmu_lock_depth = 1U;
 return 0;
}

static void bus_stub_sysmmu_unlock(void *cookie)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 if (ctx && ctx->sysmmu_lock_depth)
  ctx->sysmmu_lock_depth = 0U;
}

static int bus_stub_sysmmu_masters_idle(void *cookie)
{
 (void)cookie;
 return 0;
}

static void bus_stub_sysmmu_barrier(void *cookie)
{
 struct i9100_bus_boot_io_ctx *ctx = (struct i9100_bus_boot_io_ctx *)cookie;
 if (ctx)
  ctx->barrier_ops++;
}

static void bus_sync_io_counters(void)
{
 i9100_bus_diag.gdom_read_ops = bus_io_ctx.gdom_read_ops;
 i9100_bus_diag.gdom_write_ops = bus_io_ctx.gdom_write_ops;
 i9100_bus_diag.gpio_read_ops = bus_io_ctx.gpio_read_ops;
 i9100_bus_diag.gpio_write_ops = bus_io_ctx.gpio_write_ops;
 i9100_bus_diag.i2c_read_ops = bus_io_ctx.i2c_read_ops;
 i9100_bus_diag.i2c_write_ops = bus_io_ctx.i2c_write_ops;
 i9100_bus_diag.cascade_read_ops = bus_io_ctx.cascade_read_ops;
 i9100_bus_diag.cascade_write_ops = bus_io_ctx.cascade_write_ops;
 i9100_bus_diag.gic_read_ops = bus_io_ctx.gic_read_ops;
 i9100_bus_diag.gic_write_ops = bus_io_ctx.gic_write_ops;
 i9100_bus_diag.sysmmu_read_ops = bus_io_ctx.sysmmu_read_ops;
 i9100_bus_diag.sysmmu_write_ops = bus_io_ctx.sysmmu_write_ops;
 i9100_bus_diag.delay_ops = bus_io_ctx.delay_ops;
 i9100_bus_diag.barrier_ops = bus_io_ctx.barrier_ops;
}

int i9100_bus_boot_init(int boot_arg_present, uint32_t boot_arg_value)
{
 struct i9100_gdom_eval gdom_eval;
 struct i9100_gdom_status gdom_status;
 struct i9100_gdom_receipt gdom_receipt;
 struct i9100_gpio_io gpio_io;
 struct i9100_gpio_bank_config gpio_bank_cfg;
 struct i9100_i2c_timing i2c_timing;
 struct i9100_i2c_samsung_io samsung_io;
 struct i9100_i2c_message dummy_msg;
 struct i9100_cascade_io cascade_io;
 struct i9100_cascade_lease cascade_lease;
 struct i9100_irq_io irq_io;
 struct i9100_irq_lease irq_lease;
 struct i9100_sysmmu_io sysmmu_io;
 uint32_t irq_allowed[8];
 uint8_t dummy_byte = 0U;
 unsigned completed = 0U;
 int rc;

 i9100_bus_diag.magic = I9100_BUS_BOOT_MAGIC;
 i9100_bus_diag.version = I9100_BUS_BOOT_VERSION;
 i9100_bus_diag.init_calls++;

 if (bus_boot_done)
  return i9100_bus_diag.last_error;

 i9100_bus_diag.boot_arg_present = boot_arg_present ? 1U : 0U;
 i9100_bus_diag.boot_arg_value = boot_arg_present ? boot_arg_value : 0U;

 if (!boot_arg_present || boot_arg_value == 0U) {
  i9100_bus_diag.state = I9100_BUS_BOOT_OFF;
  i9100_bus_diag.stage = 0U;
  i9100_bus_diag.last_error = 0;
  bus_sync_io_counters();
  bus_boot_done = 1U;
  return 0;
 }

 if (boot_arg_value != 1U) {
  i9100_bus_diag.state = I9100_BUS_BOOT_MALFORMED;
  i9100_bus_diag.stage = 0U;
  i9100_bus_diag.last_error = I9100_GDOM_DISABLED;
  bus_sync_io_counters();
  bus_boot_done = 1U;
  return I9100_GDOM_DISABLED;
 }

 memset(&bus_io_ctx, 0, sizeof(bus_io_ctx));
 memset(&bus_gdom_io, 0, sizeof(bus_gdom_io));
 memset(&bus_gdom, 0, sizeof(bus_gdom));
 memset(&bus_gpio_broker, 0, sizeof(bus_gpio_broker));
 memset(&bus_i2c_gpio, 0, sizeof(bus_i2c_gpio));
 memset(&bus_i2c_samsung, 0, sizeof(bus_i2c_samsung));
 memset(&bus_cascade_eint, 0, sizeof(bus_cascade_eint));
 memset(&bus_cascade_comb, 0, sizeof(bus_cascade_comb));
 memset(&bus_irq_reg, 0, sizeof(bus_irq_reg));
 memset(&bus_sysmmu, 0, sizeof(bus_sysmmu));

 /* Stage 1: Validate U1 board peripheral profile */
 i9100_bus_diag.stage = 1U;
 rc = i9100_u1_profile_validate();
 if (rc != 0)
  goto fault;
 i9100_bus_diag.profile_ok = 1U;

 /* Stage 2: GPIO2 shared write-window domain eval + init + default-OFF gate */
 i9100_bus_diag.stage = 2U;
 memset(&gdom_eval, 0, sizeof(gdom_eval));
 rc = i9100_gdom_eval(I9100_GDOM_PROFILE_GT_I9100, I9100_GDOM_BANK_GPK2,
                      I9100_GDOM_W_ALS_PIN2, &gdom_eval);
 if (rc != 0 || gdom_eval.verdict != I9100_GDOM_V_COMPATIBLE ||
     !gdom_eval.peer_external)
  goto fault;
 i9100_bus_diag.gdom_eval_ok = 1U;
 i9100_bus_diag.gdom_eval_verdict = gdom_eval.verdict;
 i9100_bus_diag.gdom_eval_peer_external = gdom_eval.peer_external;

 bus_gdom_io.cookie = &bus_io_ctx;
 bus_gdom_io.thread_ok = bus_stub_gdom_thread_ok;
 bus_gdom_io.lock = bus_stub_gdom_lock;
 bus_gdom_io.unlock = bus_stub_gdom_unlock;
 bus_gdom_io.read32 = bus_stub_gdom_read32;
 bus_gdom_io.write32 = bus_stub_gdom_write32;

 rc = i9100_gpio2_domain_init(&bus_gdom, &bus_gdom_io,
                              &bus_io_ctx, (unsigned)sizeof(bus_io_ctx),
                              I9100_GDOM_EXTENT_BASE,
                              I9100_GDOM_EXTENT_END - I9100_GDOM_EXTENT_BASE,
                              1U);
 if (rc != 0)
  goto fault;

 memset(&gdom_status, 0, sizeof(gdom_status));
 rc = i9100_gpio2_domain_status(&bus_gdom, &gdom_status);
 if (rc != 0 || gdom_status.enabled != 0U || gdom_status.faulted != 0U)
  goto fault;
 i9100_bus_diag.gdom_initialized = 1U;
 i9100_bus_diag.gdom_enabled = gdom_status.enabled;

 memset(&gdom_receipt, 0, sizeof(gdom_receipt));
 rc = i9100_gpio2_domain_field(&bus_gdom, I9100_GDOM_W_ALS_PIN2,
                               I9100_GDOM_BANK_BASE(I9100_GDOM_BANK_GPK2),
                               0x00000f00U, 0U, &gdom_receipt);
 if (rc != I9100_GDOM_DISABLED)
  goto fault;
 i9100_bus_diag.gdom_default_off_ok = 1U;

 /* Stage 3: I2C GPIO bitbang + Samsung native I2C init & default-OFF gates */
 i9100_bus_diag.stage = 3U;
 memset(&gpio_io, 0, sizeof(gpio_io));
 gpio_io.cookie = &bus_io_ctx;
 gpio_io.read32 = bus_stub_gpio_read32;
 gpio_io.write32 = bus_stub_gpio_write32;
 gpio_io.lock = bus_stub_gpio_lock;
 gpio_io.unlock = bus_stub_gpio_unlock;

 memset(&gpio_bank_cfg, 0, sizeof(gpio_bank_cfg));
 gpio_bank_cfg.offset = 0x0080U;
 gpio_bank_cfg.region = 0U;
 gpio_bank_cfg.pins = 8U;
 gpio_bank_cfg.reserved_mask = 0x80U;

 rc = i9100_gpio_broker_init(&bus_gpio_broker, &gpio_io, &gpio_bank_cfg, 1U);
 if (rc != 0)
  goto fault;

 memset(&i2c_timing, 0, sizeof(i2c_timing));
 i2c_timing.cookie = &bus_io_ctx;
 i2c_timing.now_ns = bus_stub_now_ns;
 i2c_timing.delay_us = bus_stub_delay_us;
 i2c_timing.half_us = 5U;
 i2c_timing.poll_bound = 100U;
 i2c_timing.stretch_ns = 1000000ULL;
 i2c_timing.transfer_ns = 10000000ULL;

 rc = i9100_i2c_gpio_init(&bus_i2c_gpio, &bus_gpio_broker, 0U, 0U, 1U, &i2c_timing);
 if (rc != I9100_GPIO_DISABLED)
  goto fault;
 i9100_bus_diag.i2c_gpio_valid = bus_i2c_gpio.valid;
 i9100_bus_diag.i2c_gpio_default_off_ok = 1U;

 memset(&samsung_io, 0, sizeof(samsung_io));
 samsung_io.cookie = &bus_io_ctx;
 samsung_io.read32 = bus_stub_i2c_read32;
 samsung_io.write32 = bus_stub_i2c_write32;
 samsung_io.lock = bus_stub_i2c_lock;
 samsung_io.unlock = bus_stub_i2c_unlock;
 samsung_io.now_ns = bus_stub_now_ns;
 samsung_io.delay_us = bus_stub_delay_us;

 rc = i9100_i2c_samsung_init(&bus_i2c_samsung, &samsung_io, 100000000U, 100000U);
 if (rc != 0 || !bus_i2c_samsung.initialized || bus_i2c_samsung.enabled != 0U)
  goto fault;
 i9100_bus_diag.i2c_samsung_initialized = bus_i2c_samsung.initialized;
 i9100_bus_diag.i2c_samsung_enabled = bus_i2c_samsung.enabled;
 i9100_bus_diag.i2c_samsung_bus_hz = bus_i2c_samsung.bus_hz;

 memset(&dummy_msg, 0, sizeof(dummy_msg));
 dummy_msg.address = 0x10U;
 dummy_msg.read = 0U;
 dummy_msg.length = 1U;
 dummy_msg.bytes = &dummy_byte;
 rc = i9100_i2c_samsung_transfer(&bus_i2c_samsung, &dummy_msg, 1U, &completed);
 if (rc != I9100_I2C_BUS)
  goto fault;
 i9100_bus_diag.i2c_samsung_default_off_ok = 1U;

 /* Stage 4: IRQ cascade + IRQ registry + IRQ router init & default-OFF gates */
 i9100_bus_diag.stage = 4U;
 memset(&cascade_io, 0, sizeof(cascade_io));
 cascade_io.cookie = &bus_io_ctx;
 cascade_io.read32 = bus_stub_cascade_read32;
 cascade_io.write32 = bus_stub_cascade_write32;
 cascade_io.enter = bus_stub_cascade_enter;
 cascade_io.leave = bus_stub_cascade_leave;

 rc = i9100_cascade_init(&bus_cascade_eint, &cascade_io,
                         I9100_CASCADE_EINT, 0U, 0x00000001U);
 if (rc != 0)
  goto fault;
 i9100_bus_diag.cascade_eint_initialized = bus_cascade_eint.initialized;
 i9100_bus_diag.cascade_eint_enabled = bus_cascade_eint.enabled;

 rc = i9100_cascade_init(&bus_cascade_comb, &cascade_io,
                         I9100_CASCADE_COMBINER, 0U, 0x01U);
 if (rc != 0)
  goto fault;
 i9100_bus_diag.cascade_comb_initialized = bus_cascade_comb.initialized;
 i9100_bus_diag.cascade_comb_enabled = bus_cascade_comb.enabled;

 memset(&cascade_lease, 0, sizeof(cascade_lease));
 rc = i9100_cascade_register_masked(&bus_cascade_eint, 0U, 2U,
                                    bus_stub_cascade_handler, &bus_io_ctx,
                                    &cascade_lease);
 if (rc != I9100_CASCADE_DISABLED)
  goto fault;
 i9100_bus_diag.cascade_default_off_ok = 1U;

 memset(&irq_io, 0, sizeof(irq_io));
 irq_io.cookie = &bus_io_ctx;
 irq_io.read_dist = bus_stub_gic_read_dist;
 irq_io.write_dist = bus_stub_gic_write_dist;
 irq_io.enter = bus_stub_gic_enter;
 irq_io.leave = bus_stub_gic_leave;

 memset(irq_allowed, 0, sizeof(irq_allowed));
 irq_allowed[2] = 1U; /* SPI 64 */
 rc = i9100_irq_registry_init(&bus_irq_reg, &irq_io, irq_allowed);
 if (rc != 0)
  goto fault;
 i9100_bus_diag.irq_registry_initialized = 1U;
 i9100_bus_diag.irq_registry_enabled = bus_irq_reg.enabled;

 memset(&irq_lease, 0, sizeof(irq_lease));
 rc = i9100_irq_register_masked(&bus_irq_reg, 64U, 0,
                                bus_stub_irq_handler, &bus_io_ctx,
                                &irq_lease);
 if (rc != I9100_IRQ_DISABLED)
  goto fault;
 i9100_bus_diag.irq_registry_default_off_ok = 1U;

 rc = i9100_irq_router_attach(&bus_irq_reg);
 if (rc != I9100_IRQ_ARGUMENT)
  goto fault;
 i9100_bus_diag.irq_router_default_off_ok = 1U;

 /* Stage 5: SysMMU init & default-OFF gates (zero I/O) */
 i9100_bus_diag.stage = 5U;
 memset(&sysmmu_io, 0, sizeof(sysmmu_io));
 sysmmu_io.cookie = &bus_io_ctx;
 sysmmu_io.read32 = bus_stub_sysmmu_read32;
 sysmmu_io.write32 = bus_stub_sysmmu_write32;
 sysmmu_io.lock = bus_stub_sysmmu_lock;
 sysmmu_io.unlock = bus_stub_sysmmu_unlock;
 sysmmu_io.masters_idle = bus_stub_sysmmu_masters_idle;
 sysmmu_io.barrier = bus_stub_sysmmu_barrier;

 rc = i9100_sysmmu_init(&bus_sysmmu, &sysmmu_io, 2U);
 if (rc != 0)
  goto fault;
 i9100_bus_diag.sysmmu_initialized = bus_sysmmu.initialized;
 i9100_bus_diag.sysmmu_enabled = bus_sysmmu.enabled;
 i9100_bus_diag.sysmmu_units = bus_sysmmu.units;

 rc = i9100_sysmmu_fault(&bus_sysmmu);
 if (rc != I9100_MMU_DISABLED)
  goto fault;
 i9100_bus_diag.sysmmu_default_off_ok = 1U;

 rc = i9100_sysmmu_detach(&bus_sysmmu);
 if (rc != I9100_MMU_DISABLED)
  goto fault;
 i9100_bus_diag.sysmmu_detach_off_ok = 1U;

 /* Stage 6: Bound cleanly with zero hardware I/O */
 i9100_bus_diag.stage = 6U;
 i9100_bus_diag.state = I9100_BUS_BOOT_BOUND;
 i9100_bus_diag.last_error = 0;
 bus_sync_io_counters();
 bus_boot_done = 1U;
 return 0;

fault:
 i9100_bus_diag.state = I9100_BUS_BOOT_FAULT;
 i9100_bus_diag.last_error = rc ? rc : I9100_GDOM_IO;
 bus_sync_io_counters();
 bus_boot_done = 1U;
 return i9100_bus_diag.last_error;
}

#ifndef KERNEL
void i9100_bus_boot_reset_for_test(void)
{
 memset((void *)&i9100_bus_diag, 0, sizeof(i9100_bus_diag));
 i9100_bus_diag.magic = I9100_BUS_BOOT_MAGIC;
 i9100_bus_diag.version = I9100_BUS_BOOT_VERSION;
 i9100_bus_diag.state = I9100_BUS_BOOT_OFF;
 memset(&bus_io_ctx, 0, sizeof(bus_io_ctx));
 memset(&bus_gdom_io, 0, sizeof(bus_gdom_io));
 memset(&bus_gdom, 0, sizeof(bus_gdom));
 memset(&bus_gpio_broker, 0, sizeof(bus_gpio_broker));
 memset(&bus_i2c_gpio, 0, sizeof(bus_i2c_gpio));
 memset(&bus_i2c_samsung, 0, sizeof(bus_i2c_samsung));
 memset(&bus_cascade_eint, 0, sizeof(bus_cascade_eint));
 memset(&bus_cascade_comb, 0, sizeof(bus_cascade_comb));
 memset(&bus_irq_reg, 0, sizeof(bus_irq_reg));
 memset(&bus_sysmmu, 0, sizeof(bus_sysmmu));
 bus_boot_done = 0U;
}
#endif
