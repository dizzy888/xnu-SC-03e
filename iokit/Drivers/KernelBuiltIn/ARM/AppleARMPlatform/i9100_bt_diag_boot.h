/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_BT_DIAG_BOOT_H
#define I9100_BT_DIAG_BOOT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define I9100_BT_DIAG_BOOT_MAGIC   0x42543130U /* "BT10" */
#define I9100_BT_DIAG_BOOT_VERSION 1U

enum i9100_bt_diag_boot_state {
 I9100_BT_DIAG_BOOT_OFF       = 0,
 I9100_BT_DIAG_BOOT_BOUND     = 1,
 I9100_BT_DIAG_BOOT_MALFORMED = 2,
 I9100_BT_DIAG_BOOT_FAULT     = 3
};

struct i9100_bt_diag_boot_info {
 uint32_t magic;
 uint32_t version;
 uint32_t boot_arg_present;
 uint32_t boot_arg_value;
 uint32_t state;
 uint32_t stage;
 int32_t  last_error;
 uint32_t profile_ok;
 uint32_t broker_banks;
 uint32_t radio_power_default_off_ok;
 uint32_t radio_power_enabled;
 uint32_t radio_power_ready;
 uint32_t radio_survey_checked;
 uint32_t uart_initialized;
 uint32_t uart_enabled;
 uint32_t uart_prepared;
 uint32_t uart_fault;
 uint32_t uart_baud_plan_ok;
 uint32_t uart_planned_baud;
 uint32_t h4_initialized;
 uint32_t h4_enabled;
 uint32_t h4_fault;
 uint32_t probe_initialized;
 uint32_t probe_enabled;
 uint32_t probe_phase;
 uint32_t probe_fault;
 uint32_t probe_completed;
 uint32_t boot_default_off_ok;
 uint32_t acl_default_off_ok;
 uint32_t stream_default_off_ok;
 uint32_t gpio_read_ops;
 uint32_t gpio_write_ops;
 uint32_t uart_read_ops;
 uint32_t uart_write_ops;
 uint32_t h4_write_ops;
 uint32_t h4_quiesce_ops;
 uint32_t probe_read_ops;
 uint32_t supply_ops;
 uint32_t delay_ops;
 uint32_t init_calls;
};

extern volatile struct i9100_bt_diag_boot_info i9100_bt_diag;

/* Default-OFF boot wiring entry for GT-I9100 Radio Power + Bluetooth pure-C
 * stack (UART / H4 / ROM Probe / Boot / ACL / Stream, boot-arg: i9100bt=1).
 * - Missing or 0: stays OFF with zero GPIO/UART/PMIC/RF access, returns 0.
 * - 1: validates U1 board profile and binds GPIO broker, Radio Power
 *   default-OFF gate, UART-BT + 115200 baud plan, H4 framing, and BT ROM
 *   Probe state machines to BOUND using zero-I/O stub callbacks; NEVER
 *   writes GPIO/UART/PMIC hardware registers and NEVER powers or transmits
 *   on RF; populates i9100_bt_diag for read-only inspection.
 * - Any other value: records MALFORMED with zero hardware access. */
int i9100_bt_diag_boot_init(int boot_arg_present, uint32_t boot_arg_value);

#ifndef KERNEL
void i9100_bt_diag_boot_reset_for_test(void);
#endif

#ifdef __cplusplus
}
#endif
#endif
