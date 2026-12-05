/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_AUDIO_BOOT_H
#define I9100_AUDIO_BOOT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define I9100_AUDIO_BOOT_DIAG_MAGIC   0x41554431U /* "AUD1" */
#define I9100_AUDIO_BOOT_DIAG_VERSION 1U

enum i9100_audio_boot_state {
 I9100_AUDIO_BOOT_OFF       = 0,
 I9100_AUDIO_BOOT_BOUND     = 1,
 I9100_AUDIO_BOOT_MALFORMED = 2,
 I9100_AUDIO_BOOT_FAULT     = 3
};

struct i9100_audio_boot_diag {
 uint32_t magic;
 uint32_t version;
 uint32_t boot_arg_present;
 uint32_t boot_arg_value;
 uint32_t state;
 uint32_t stage;
 int32_t  last_error;
 uint32_t profile_ok;
 uint32_t mclk_initialized;
 uint32_t mclk_enabled;
 uint32_t mclk_owned;
 uint32_t domain_initialized;
 uint32_t domain_enabled;
 uint32_t domain_owned;
 uint32_t audss_initialized;
 uint32_t audss_enabled;
 uint32_t audss_active;
 uint32_t i2s_initialized;
 uint32_t i2s_enabled;
 uint32_t i2s_active;
 uint32_t pl330_initialized;
 uint32_t pl330_enabled;
 uint32_t pl330_active;
 uint32_t pl330_ring_initialized;
 uint32_t pl330_ring_enabled;
 uint32_t pl330_ring_active;
 uint32_t mc1n2_initialized;
 uint32_t mc1n2_enabled;
 uint32_t mc1n2_output_powered;
 uint32_t dma_buffers_bound;
 uint32_t pcm_ring_initialized;
 uint32_t pcm_stream_initialized;
 uint32_t pcm_stream_enabled;
 uint32_t pcm_stream_started;
 uint32_t user_session_initialized;
 uint32_t user_session_low_output_allowed;
 uint32_t mmio_read_ops;
 uint32_t mmio_write_ops;
 uint32_t i2c_io_ops;
 uint32_t claim_ops;
 uint32_t delay_ops;
 uint32_t dma_sync_ops;
 uint32_t init_calls;
};

extern volatile struct i9100_audio_boot_diag i9100_audio_diag;

/* Default-OFF boot wiring entry for GT-I9100 Audio pure-C core stack
 * (MC1N2 + AUDSS + I2S + PL330 + PL330 ring + DMA guard + PCM ring/stream +
 *  audio power + audio user session, boot-arg: i9100audio=1).
 * - Missing or 0: stays OFF with zero MMIO/I2C/DMA/MCLK access, returns 0.
 * - 1: validates U1 board profile and binds all pure-C state machines to
 *   silent/inactive BOUND state using zero-I/O stub callbacks; NEVER enables
 *   speaker, headphone amp, MCLK, MAUDIO power domain, I2S, or PL330 DMA,
 *   performs zero physical hardware writes, zero heap allocation, bounded
 *   execution, and never panics; populates i9100_audio_diag for read-only
 *   inspection.
 * - Any other value: records MALFORMED with zero hardware access. */
int i9100_audio_boot_init(int boot_arg_present, uint32_t boot_arg_value);

#ifndef KERNEL
void i9100_audio_boot_reset_for_test(void);
#endif

#ifdef __cplusplus
}
#endif
#endif
