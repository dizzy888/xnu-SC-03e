/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_CAMERA_BOOT_H
#define I9100_CAMERA_BOOT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define I9100_CAMERA_BOOT_DIAG_MAGIC   0x43414d31U /* "CAM1" */
#define I9100_CAMERA_BOOT_DIAG_VERSION 1U

enum i9100_camera_boot_state {
 I9100_CAMERA_BOOT_OFF       = 0,
 I9100_CAMERA_BOOT_BOUND     = 1,
 I9100_CAMERA_BOOT_MALFORMED = 2,
 I9100_CAMERA_BOOT_FAULT     = 3
};

struct i9100_camera_boot_diag {
 uint32_t magic;
 uint32_t version;
 uint32_t boot_arg_present;
 uint32_t boot_arg_value;
 uint32_t state;
 uint32_t stage;
 int32_t  last_error;
 uint32_t profile_ok;
 uint32_t m5mo_initialized;
 uint32_t m5mo_enabled;
 uint32_t m5mo_fault;
 uint32_t s5k5bafx_initialized;
 uint32_t s5k5bafx_enabled;
 uint32_t s5k5bafx_fault;
 uint32_t csis_initialized;
 uint32_t csis_enabled;
 uint32_t csis_owned;
 uint32_t csis_running;
 uint32_t fimc_initialized;
 uint32_t fimc_enabled;
 uint32_t fimc_owned;
 uint32_t fimc_running;
 uint32_t dma_buffers_bound;
 uint32_t video_layout_ok;
 uint32_t video_layout_bytes;
 uint32_t mmio_read_ops;
 uint32_t mmio_write_ops;
 uint32_t i2c_io_ops;
 uint32_t claim_ops;
 uint32_t delay_ops;
 uint32_t barrier_ops;
 uint32_t dma_sync_ops;
 uint32_t init_calls;
};

extern volatile struct i9100_camera_boot_diag i9100_camera_diag;

/* Default-OFF boot wiring entry for GT-I9100 Camera pure-C protocol and
 * single-slot capture core (M5MO + S5K5BAFX + CSIS + FIMC + Video Layout +
 * DMA guard, boot-arg: i9100camera=1).
 * - Missing or 0: stays OFF with zero MMIO/I2C/GPIO/Flash/ISP/DMA access,
 *   returns 0.
 * - 1: validates U1 board profile and binds all pure-C camera state machines
 *   and YUYV layout geometry to disabled/inactive BOUND state using zero-I/O
 *   stub callbacks; NEVER powers sensors, writes ISP/Flash, toggles GPIO,
 *   or performs I2C/MMIO/DMA I/O; populates i9100_camera_diag for read-only
 *   inspection.
 * - Any other value: records MALFORMED with zero hardware access. */
int i9100_camera_boot_init(int boot_arg_present, uint32_t boot_arg_value);

#ifndef KERNEL
void i9100_camera_boot_reset_for_test(void);
#endif

#ifdef __cplusplus
}
#endif
#endif
