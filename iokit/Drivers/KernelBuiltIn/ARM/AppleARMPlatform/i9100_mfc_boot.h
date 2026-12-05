/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_MFC_BOOT_H
#define I9100_MFC_BOOT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define I9100_MFC_BOOT_MAGIC   0x4d464331U /* "MFC1" */
#define I9100_MFC_BOOT_VERSION 1U

enum i9100_mfc_boot_state {
 I9100_MFC_BOOT_OFF       = 0,
 I9100_MFC_BOOT_BOUND     = 1,
 I9100_MFC_BOOT_MALFORMED = 2,
 I9100_MFC_BOOT_FAULT     = 3
};

struct i9100_mfc_boot_info {
 uint32_t magic;
 uint32_t version;
 uint32_t boot_arg_present;
 uint32_t boot_arg_value;
 uint32_t state;
 uint32_t stage;
 int32_t  last_error;
 uint32_t profile_ok;
 uint32_t power_initialized;
 uint32_t power_enabled;
 uint32_t power_owned;
 uint32_t power_ready;
 uint32_t power_default_off_ok;
 uint32_t power_parent_hz;
 uint32_t power_divider;
 uint32_t power_clock_hz;
 uint32_t layout_ok;
 uint32_t dpb_layout_ok;
 uint32_t dpb_count;
 uint32_t plan_end_offset;
 uint32_t host_lease_ok;
 uint32_t host_generation;
 uint32_t mfc_initialized;
 uint32_t mfc_enabled;
 uint32_t mfc_risc_running;
 uint32_t mfc_fault;
 uint32_t mfc_boot_default_off_ok;
 uint32_t decode_default_off_ok;
 uint32_t irq_storage_bytes;
 uint32_t irq_default_off_ok;
 uint32_t power_read_ops;
 uint32_t power_write_ops;
 uint32_t mfc_read_ops;
 uint32_t mfc_write_ops;
 uint32_t sha256_ops;
 uint32_t delay_ops;
 uint32_t normal_nc_ops;
 uint32_t init_calls;
};

extern volatile struct i9100_mfc_boot_info i9100_mfc_diag;

/* Default-OFF boot wiring entry for GT-I9100 MFCv5.1 pure-C video codec core
 * stack (power / layout / host / core / decode / irq, boot-arg: i9100mfc=1).
 * - Missing or 0: stays OFF with zero PMU/CMU/MFC MMIO or firmware access,
 *   returns 0.
 * - 1: validates U1 board profile and binds MFC power, H.264/DPB layout,
 *   host root/child lease, MFC core, decoder default-OFF gate, and IRQ
 *   default-OFF gate to BOUND using zero-I/O stub callbacks; NEVER writes
 *   PMU/CMU/MFC hardware registers and NEVER loads or launches firmware;
 *   populates i9100_mfc_diag for read-only inspection.
 * - Any other value: records MALFORMED with zero hardware access. */
int i9100_mfc_boot_init(int boot_arg_present, uint32_t boot_arg_value);

#ifndef KERNEL
void i9100_mfc_boot_reset_for_test(void);
#endif

#ifdef __cplusplus
}
#endif
#endif
