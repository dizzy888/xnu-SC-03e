/* SPDX-License-Identifier: BSD-2-Clause */
#include "i9100_camera_boot.h"
#include "i9100_camera_protocol.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond) do { \
 if (!(cond)) { \
  fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
  exit(1); \
 } \
} while (0)

static void check_zero_hw_io(void)
{
 CHECK(i9100_camera_diag.mmio_read_ops == 0U);
 CHECK(i9100_camera_diag.mmio_write_ops == 0U);
 CHECK(i9100_camera_diag.i2c_io_ops == 0U);
 CHECK(i9100_camera_diag.claim_ops == 0U);
 CHECK(i9100_camera_diag.delay_ops == 0U);
 CHECK(i9100_camera_diag.barrier_ops == 0U);
 CHECK(i9100_camera_diag.dma_sync_ops == 0U);
}

int main(void)
{
 int rc;

 /* 1. Default OFF (boot-arg missing): zero I/O, state=OFF */
 i9100_camera_boot_reset_for_test();
 rc = i9100_camera_boot_init(0, 0U);
 CHECK(rc == 0);
 CHECK(i9100_camera_diag.magic == I9100_CAMERA_BOOT_DIAG_MAGIC);
 CHECK(i9100_camera_diag.version == I9100_CAMERA_BOOT_DIAG_VERSION);
 CHECK(i9100_camera_diag.boot_arg_present == 0U);
 CHECK(i9100_camera_diag.boot_arg_value == 0U);
 CHECK(i9100_camera_diag.state == I9100_CAMERA_BOOT_OFF);
 CHECK(i9100_camera_diag.stage == 0U);
 CHECK(i9100_camera_diag.last_error == 0);
 CHECK(i9100_camera_diag.init_calls == 1U);
 check_zero_hw_io();

 /* 2. Explicit OFF (i9100camera=0): zero I/O, state=OFF */
 i9100_camera_boot_reset_for_test();
 rc = i9100_camera_boot_init(1, 0U);
 CHECK(rc == 0);
 CHECK(i9100_camera_diag.boot_arg_present == 1U);
 CHECK(i9100_camera_diag.boot_arg_value == 0U);
 CHECK(i9100_camera_diag.state == I9100_CAMERA_BOOT_OFF);
 CHECK(i9100_camera_diag.stage == 0U);
 CHECK(i9100_camera_diag.last_error == 0);
 check_zero_hw_io();

 /* 3. Malformed boot-arg (i9100camera=2): bounded rejection, zero I/O */
 i9100_camera_boot_reset_for_test();
 rc = i9100_camera_boot_init(1, 2U);
 CHECK(rc == I9100_CAM_DISABLED);
 CHECK(i9100_camera_diag.state == I9100_CAMERA_BOOT_MALFORMED);
 CHECK(i9100_camera_diag.last_error == I9100_CAM_DISABLED);
 check_zero_hw_io();

 /* 4. Enabled (i9100camera=1): full core BOUND with 0 HW I/O */
 i9100_camera_boot_reset_for_test();
 rc = i9100_camera_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_camera_diag.state == I9100_CAMERA_BOOT_BOUND);
 CHECK(i9100_camera_diag.stage == 6U);
 CHECK(i9100_camera_diag.last_error == 0);
 CHECK(i9100_camera_diag.profile_ok == 1U);
 CHECK(i9100_camera_diag.m5mo_initialized == 1U);
 CHECK(i9100_camera_diag.m5mo_enabled == 0U);
 CHECK(i9100_camera_diag.m5mo_fault == 0U);
 CHECK(i9100_camera_diag.s5k5bafx_initialized == 1U);
 CHECK(i9100_camera_diag.s5k5bafx_enabled == 0U);
 CHECK(i9100_camera_diag.s5k5bafx_fault == 0U);
 CHECK(i9100_camera_diag.csis_initialized == 1U);
 CHECK(i9100_camera_diag.csis_enabled == 0U);
 CHECK(i9100_camera_diag.csis_owned == 0U);
 CHECK(i9100_camera_diag.csis_running == 0U);
 CHECK(i9100_camera_diag.fimc_initialized == 1U);
 CHECK(i9100_camera_diag.fimc_enabled == 0U);
 CHECK(i9100_camera_diag.fimc_owned == 0U);
 CHECK(i9100_camera_diag.fimc_running == 0U);
 CHECK(i9100_camera_diag.dma_buffers_bound == 1U);
 CHECK(i9100_camera_diag.video_layout_ok == 1U);
 CHECK(i9100_camera_diag.video_layout_bytes == 640U * 480U * 2U);
 check_zero_hw_io();

 /* 5. Idempotent second call does not re-init or perform I/O */
 rc = i9100_camera_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_camera_diag.init_calls == 2U);
 CHECK(i9100_camera_diag.state == I9100_CAMERA_BOOT_BOUND);
 check_zero_hw_io();

 puts("PASS i9100_camera_boot_test (5/5 cases)");
 return 0;
}
