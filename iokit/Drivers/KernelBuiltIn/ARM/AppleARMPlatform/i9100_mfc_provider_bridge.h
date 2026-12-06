/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_MFC_PROVIDER_BRIDGE_H
#define I9100_MFC_PROVIDER_BRIDGE_H
#include "i9100_mfc_board_native.h"
#ifdef __cplusplus
class IOService;
extern "C" {
#else
typedef struct IOService IOService;
#endif

#define I9100_MFC_LIVE_DIAG_MAGIC 0x314C464DU /* "MFL1" */
#define I9100_MFC_LIVE_DIAG_VERSION 1U

enum i9100_mfc_provider_bridge_error {
 I9100_MFC_BRIDGE_ARGUMENT = -2900,
 I9100_MFC_BRIDGE_DISABLED = -2901,
 I9100_MFC_BRIDGE_BUSY = -2902,
 I9100_MFC_BRIDGE_OWNER = -2903,
 I9100_MFC_BRIDGE_NO_PARENT = -2904,
 I9100_MFC_BRIDGE_IO = -2905,
 I9100_MFC_BRIDGE_BOOT_MALFORMED = -2906
};

enum i9100_mfc_provider_bridge_phase {
 I9100_MFC_BRIDGE_PHASE_FREE = 0,
 I9100_MFC_BRIDGE_PHASE_STARTING = 1,
 I9100_MFC_BRIDGE_PHASE_LIVE = 2,
 I9100_MFC_BRIDGE_PHASE_FAILED = 3,
 I9100_MFC_BRIDGE_PHASE_CLOSING = 4
};

struct i9100_mfc_live_diag {
 uint32_t magic;
 uint32_t version;
 uint32_t boot_calls;
 int32_t  boot_rc;
 uint32_t bridge_phase;
 uint32_t parent_borrowed;
 uint32_t board_owned;
 uint32_t ready;
 uint32_t parent_hz;
 uint32_t clock_hz;
 uint32_t divider;
 uint32_t reset_val;
 uint32_t mc_val;
 int32_t  last_error;
 int32_t  board_error;
 int32_t  cleanup_error;
 uint32_t before[MP_FIELD_COUNT];
 uint32_t after[MP_FIELD_COUNT];
};

#if defined(__cplusplus) && __cplusplus >= 201103L
static_assert(MP_FIELD_COUNT == 12U, "MP_FIELD_COUNT must be 12");
static_assert(sizeof(struct i9100_mfc_live_diag) == 160U,
              "i9100_mfc_live_diag must be 160 bytes");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(MP_FIELD_COUNT == 12U, "MP_FIELD_COUNT must be 12");
_Static_assert(sizeof(struct i9100_mfc_live_diag) == 160U,
               "i9100_mfc_live_diag must be 160 bytes");
#else
typedef char i9100_mfc_live_diag_field_count_check[
 MP_FIELD_COUNT == 12U ? 1 : -1];
typedef char i9100_mfc_live_diag_size_check[
 sizeof(struct i9100_mfc_live_diag) == 160U ? 1 : -1];
#endif

extern volatile struct i9100_mfc_live_diag i9100_mfc_live_diag;

/* Default-OFF MFC v5.1 firmwareless U1 built-in provider boot entry.
 * - Missing i9100mfc or i9100mfc=0: increments boot_calls, writes
 *   boot_rc=I9100_MFC_BRIDGE_DISABLED and bridge_phase=0, returns immediately
 *   with zero allocation, zero lock, and zero MMIO.
 * - i9100mfc=1: borrows i9100_peripheral_parent, opens i9100_mfc_board with
 *   U1 config {1, 24000000U, 200000000U} (no firmware load, no RISC start),
 *   and snapshots status + before[12]/after[12] into i9100_mfc_live_diag
 *   on both success and failure. */
int i9100_mfc_provider_bridge_boot(IOService *platform);

#ifdef __cplusplus
}
#endif
#endif
