/* SPDX-License-Identifier: BSD-2-Clause */
#include "i9100_audio_boot.h"
#include "i9100_audio_power.h"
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
 CHECK(i9100_audio_diag.mmio_read_ops == 0U);
 CHECK(i9100_audio_diag.mmio_write_ops == 0U);
 CHECK(i9100_audio_diag.i2c_io_ops == 0U);
 CHECK(i9100_audio_diag.claim_ops == 0U);
 CHECK(i9100_audio_diag.delay_ops == 0U);
 CHECK(i9100_audio_diag.dma_sync_ops == 0U);
}

int main(void)
{
 int rc;

 /* 1. Default OFF (boot-arg missing): zero I/O, state=OFF */
 i9100_audio_boot_reset_for_test();
 rc = i9100_audio_boot_init(0, 0U);
 CHECK(rc == 0);
 CHECK(i9100_audio_diag.magic == I9100_AUDIO_BOOT_DIAG_MAGIC);
 CHECK(i9100_audio_diag.version == I9100_AUDIO_BOOT_DIAG_VERSION);
 CHECK(i9100_audio_diag.boot_arg_present == 0U);
 CHECK(i9100_audio_diag.boot_arg_value == 0U);
 CHECK(i9100_audio_diag.state == I9100_AUDIO_BOOT_OFF);
 CHECK(i9100_audio_diag.stage == 0U);
 CHECK(i9100_audio_diag.last_error == 0);
 CHECK(i9100_audio_diag.init_calls == 1U);
 check_zero_hw_io();

 /* 2. Explicit OFF (i9100audio=0): zero I/O, state=OFF */
 i9100_audio_boot_reset_for_test();
 rc = i9100_audio_boot_init(1, 0U);
 CHECK(rc == 0);
 CHECK(i9100_audio_diag.boot_arg_present == 1U);
 CHECK(i9100_audio_diag.boot_arg_value == 0U);
 CHECK(i9100_audio_diag.state == I9100_AUDIO_BOOT_OFF);
 CHECK(i9100_audio_diag.stage == 0U);
 CHECK(i9100_audio_diag.last_error == 0);
 check_zero_hw_io();

 /* 3. Malformed boot-arg (i9100audio=2): bounded rejection, zero I/O */
 i9100_audio_boot_reset_for_test();
 rc = i9100_audio_boot_init(1, 2U);
 CHECK(rc == I9100_AP_DISABLED);
 CHECK(i9100_audio_diag.state == I9100_AUDIO_BOOT_MALFORMED);
 CHECK(i9100_audio_diag.last_error == I9100_AP_DISABLED);
 check_zero_hw_io();

 /* 4. Enabled (i9100audio=1): full stack BOUND strictly silent, 0 HW I/O */
 i9100_audio_boot_reset_for_test();
 rc = i9100_audio_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_audio_diag.state == I9100_AUDIO_BOOT_BOUND);
 CHECK(i9100_audio_diag.stage == 8U);
 CHECK(i9100_audio_diag.last_error == 0);
 CHECK(i9100_audio_diag.profile_ok == 1U);
 CHECK(i9100_audio_diag.mclk_initialized == 1U);
 CHECK(i9100_audio_diag.mclk_enabled == 0U);
 CHECK(i9100_audio_diag.mclk_owned == 0U);
 CHECK(i9100_audio_diag.domain_initialized == 1U);
 CHECK(i9100_audio_diag.domain_enabled == 0U);
 CHECK(i9100_audio_diag.domain_owned == 0U);
 CHECK(i9100_audio_diag.audss_initialized == 1U);
 CHECK(i9100_audio_diag.audss_enabled == 0U);
 CHECK(i9100_audio_diag.audss_active == 0U);
 CHECK(i9100_audio_diag.i2s_initialized == 1U);
 CHECK(i9100_audio_diag.i2s_enabled == 0U);
 CHECK(i9100_audio_diag.i2s_active == 0U);
 CHECK(i9100_audio_diag.pl330_initialized == 1U);
 CHECK(i9100_audio_diag.pl330_enabled == 0U);
 CHECK(i9100_audio_diag.pl330_active == 0U);
 CHECK(i9100_audio_diag.pl330_ring_initialized == 1U);
 CHECK(i9100_audio_diag.pl330_ring_enabled == 0U);
 CHECK(i9100_audio_diag.pl330_ring_active == 0U);
 CHECK(i9100_audio_diag.mc1n2_initialized == 1U);
 CHECK(i9100_audio_diag.mc1n2_enabled == 0U);
 CHECK(i9100_audio_diag.mc1n2_output_powered == 0U);
 CHECK(i9100_audio_diag.dma_buffers_bound == 3U);
 CHECK(i9100_audio_diag.pcm_ring_initialized == 1U);
 CHECK(i9100_audio_diag.pcm_stream_initialized == 1U);
 CHECK(i9100_audio_diag.pcm_stream_enabled == 0U);
 CHECK(i9100_audio_diag.pcm_stream_started == 0U);
 CHECK(i9100_audio_diag.user_session_initialized == 1U);
 CHECK(i9100_audio_diag.user_session_low_output_allowed == 0U);
 check_zero_hw_io();

 /* 5. Idempotent second call does not re-init or perform I/O */
 rc = i9100_audio_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_audio_diag.init_calls == 2U);
 CHECK(i9100_audio_diag.state == I9100_AUDIO_BOOT_BOUND);
 check_zero_hw_io();

 puts("PASS i9100_audio_boot_test (5/5 cases)");
 return 0;
}
