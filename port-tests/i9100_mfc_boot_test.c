/* SPDX-License-Identifier: BSD-2-Clause */
#include "i9100_mfc_boot.h"
#include "i9100_mfc.h"
#include "i9100_mfc_power.h"
#include "i9100_mfc_irq.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond) do { \
 if (!(cond)) { \
  fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
  exit(1); \
 } \
} while (0)

/* Host stubs for C++ board IRQ provider (mirrors KERNEL weak stubs). */
int i9100_mfc_board_irq_acquire(struct i9100_mfc_board *b, void (*n)(void *), void *c, struct i9100_mfc_board_irq_token *t)
{ (void)b; (void)n; (void)c; (void)t; return I9100_MP_DISABLED; }
int i9100_mfc_board_irq_mask(struct i9100_mfc_board *b, const struct i9100_mfc_board_irq_token *t)
{ (void)b; (void)t; return I9100_MP_DISABLED; }
int i9100_mfc_board_irq_unmask(struct i9100_mfc_board *b, const struct i9100_mfc_board_irq_token *t)
{ (void)b; (void)t; return I9100_MP_DISABLED; }
int i9100_mfc_board_irq_line(struct i9100_mfc_board *b, const struct i9100_mfc_board_irq_token *t, unsigned *e, unsigned *a, unsigned *d)
{ (void)b; (void)t; if (e) *e = 0U; if (a) *a = 0U; if (d) *d = 0U; return I9100_MP_DISABLED; }
int i9100_mfc_board_irq_ack(struct i9100_mfc_board *b, const struct i9100_mfc_board_irq_token *t)
{ (void)b; (void)t; return I9100_MP_DISABLED; }
int i9100_mfc_board_irq_release(struct i9100_mfc_board *b, struct i9100_mfc_board_irq_token *t)
{ (void)b; (void)t; return I9100_MP_DISABLED; }
int i9100_mfc_board_irq_fault(struct i9100_mfc_board *b, const struct i9100_mfc_board_irq_token *t, int *code)
{ (void)b; (void)t; if (code) *code = 0; return I9100_MP_DISABLED; }
int i9100_mfc_board_irq_repair(struct i9100_mfc_board *b, struct i9100_mfc_board_irq_token *t)
{ (void)b; (void)t; return I9100_MP_DISABLED; }
int i9100_mfc_board_irq_cleanup(struct i9100_mfc_board *b, struct i9100_mfc_board_irq_token *t)
{ (void)b; (void)t; return I9100_MP_DISABLED; }

static void check_zero_hw_io(void)
{
 CHECK(i9100_mfc_diag.power_read_ops == 0U);
 CHECK(i9100_mfc_diag.power_write_ops == 0U);
 CHECK(i9100_mfc_diag.mfc_read_ops == 0U);
 CHECK(i9100_mfc_diag.mfc_write_ops == 0U);
 CHECK(i9100_mfc_diag.sha256_ops == 0U);
 CHECK(i9100_mfc_diag.delay_ops == 0U);
 CHECK(i9100_mfc_diag.normal_nc_ops == 0U);
}

int main(void)
{
 int rc;

 /* 1. Default OFF (boot-arg missing): zero I/O, state=OFF */
 i9100_mfc_boot_reset_for_test();
 rc = i9100_mfc_boot_init(0, 0U);
 CHECK(rc == 0);
 CHECK(i9100_mfc_diag.magic == I9100_MFC_BOOT_MAGIC);
 CHECK(i9100_mfc_diag.version == I9100_MFC_BOOT_VERSION);
 CHECK(i9100_mfc_diag.boot_arg_present == 0U);
 CHECK(i9100_mfc_diag.boot_arg_value == 0U);
 CHECK(i9100_mfc_diag.state == I9100_MFC_BOOT_OFF);
 CHECK(i9100_mfc_diag.stage == 0U);
 CHECK(i9100_mfc_diag.last_error == 0);
 CHECK(i9100_mfc_diag.init_calls == 1U);
 check_zero_hw_io();

 /* 2. Explicit OFF (i9100mfc=0): zero I/O, state=OFF */
 i9100_mfc_boot_reset_for_test();
 rc = i9100_mfc_boot_init(1, 0U);
 CHECK(rc == 0);
 CHECK(i9100_mfc_diag.boot_arg_present == 1U);
 CHECK(i9100_mfc_diag.boot_arg_value == 0U);
 CHECK(i9100_mfc_diag.state == I9100_MFC_BOOT_OFF);
 CHECK(i9100_mfc_diag.stage == 0U);
 CHECK(i9100_mfc_diag.last_error == 0);
 check_zero_hw_io();

 /* 3. Malformed boot-arg (i9100mfc=2): bounded rejection, zero I/O */
 i9100_mfc_boot_reset_for_test();
 rc = i9100_mfc_boot_init(1, 2U);
 CHECK(rc == I9100_MFC_DISABLED);
 CHECK(i9100_mfc_diag.state == I9100_MFC_BOOT_MALFORMED);
 CHECK(i9100_mfc_diag.last_error == I9100_MFC_DISABLED);
 check_zero_hw_io();

 /* 4. Enabled (i9100mfc=1): full MFC pure-C stack BOUND with 0 HW I/O */
 i9100_mfc_boot_reset_for_test();
 rc = i9100_mfc_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_mfc_diag.state == I9100_MFC_BOOT_BOUND);
 CHECK(i9100_mfc_diag.stage == 6U);
 CHECK(i9100_mfc_diag.last_error == 0);
 CHECK(i9100_mfc_diag.profile_ok == 1U);
 CHECK(i9100_mfc_diag.power_initialized == 1U);
 CHECK(i9100_mfc_diag.power_enabled == 0U);
 CHECK(i9100_mfc_diag.power_owned == 0U);
 CHECK(i9100_mfc_diag.power_ready == 0U);
 CHECK(i9100_mfc_diag.power_default_off_ok == 1U);
 CHECK(i9100_mfc_diag.power_parent_hz == 24000000U);
 CHECK(i9100_mfc_diag.power_divider == 1U);
 CHECK(i9100_mfc_diag.power_clock_hz == 24000000U);
 CHECK(i9100_mfc_diag.layout_ok == 1U);
 CHECK(i9100_mfc_diag.dpb_layout_ok == 1U);
 CHECK(i9100_mfc_diag.dpb_count == 4U);
 CHECK(i9100_mfc_diag.plan_end_offset > 0U);
 CHECK(i9100_mfc_diag.host_lease_ok == 1U);
 CHECK(i9100_mfc_diag.host_generation >= 1U);
 CHECK(i9100_mfc_diag.mfc_initialized == 1U);
 CHECK(i9100_mfc_diag.mfc_enabled == 0U);
 CHECK(i9100_mfc_diag.mfc_risc_running == 0U);
 CHECK(i9100_mfc_diag.mfc_fault == 0U);
 CHECK(i9100_mfc_diag.mfc_boot_default_off_ok == 1U);
 CHECK(i9100_mfc_diag.decode_default_off_ok == 1U);
 CHECK(i9100_mfc_diag.irq_storage_bytes > 0U);
 CHECK(i9100_mfc_diag.irq_default_off_ok == 1U);
 check_zero_hw_io();

 /* 5. Idempotent second call does not re-init or perform I/O */
 rc = i9100_mfc_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_mfc_diag.init_calls == 2U);
 CHECK(i9100_mfc_diag.state == I9100_MFC_BOOT_BOUND);
 check_zero_hw_io();

 puts("PASS i9100_mfc_boot_test (5/5 cases)");
 return 0;
}
