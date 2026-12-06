/* SPDX-License-Identifier: BSD-2-Clause */
#include "i9100_mfc_provider_bridge.h"
#include "i9100_peripheral_parent.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <string.h>

extern "C" int PE_parse_boot_argn(const char *, void *, int);

extern "C" volatile struct i9100_mfc_live_diag i9100_mfc_live_diag = {
 I9100_MFC_LIVE_DIAG_MAGIC,
 I9100_MFC_LIVE_DIAG_VERSION,
 0U, 0,
 0U, 0U, 0U, 0U,
 0U, 0U, 0U, 0U, 0U,
 0, 0, 0,
 { 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U },
 { 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U }
};

#if defined(KERNEL) || defined(I9100_MFC_PROVIDER_BRIDGE_HOST_TEST)
static volatile uint32_t mfc_bridge_state = I9100_MFC_BRIDGE_PHASE_FREE;
static struct i9100_native_parent_hold mfc_parent_hold;
static struct i9100_mfc_board *mfc_board;

static const struct i9100_mfc_power_config u1_mfc_cfg = {
 1U,
 24000000U,
 200000000U
};

static void mfc_live_diag_copy_status(const struct i9100_mfc_board_status *st)
{
 if (!st) return;
 i9100_mfc_live_diag.ready = st->ready;
 i9100_mfc_live_diag.parent_hz = st->parent_hz;
 i9100_mfc_live_diag.clock_hz = st->clock_hz;
 i9100_mfc_live_diag.divider = st->divider;
 i9100_mfc_live_diag.reset_val = st->reset;
 i9100_mfc_live_diag.mc_val = st->mc;
 i9100_mfc_live_diag.board_error = (int32_t)st->error;
 i9100_mfc_live_diag.cleanup_error = (int32_t)st->cleanup_error;
 for (unsigned i = 0; i < MP_FIELD_COUNT; i++) {
  i9100_mfc_live_diag.before[i] = st->before[i];
  i9100_mfc_live_diag.after[i] = st->after[i];
 }
}
#endif

int i9100_mfc_provider_bridge_boot(IOService *platform)
{
 __sync_add_and_fetch(&i9100_mfc_live_diag.boot_calls, 1U);
 if (!platform) {
  i9100_mfc_live_diag.boot_rc = I9100_MFC_BRIDGE_ARGUMENT;
  i9100_mfc_live_diag.last_error = I9100_MFC_BRIDGE_ARGUMENT;
  return I9100_MFC_BRIDGE_ARGUMENT;
 }
 unsigned value = 0;
 int present = PE_parse_boot_argn("i9100mfc", &value, sizeof(value));
 if (!present || value == 0U) {
  i9100_mfc_live_diag.boot_rc = I9100_MFC_BRIDGE_DISABLED;
  i9100_mfc_live_diag.bridge_phase = I9100_MFC_BRIDGE_PHASE_FREE;
  return I9100_MFC_BRIDGE_DISABLED;
 }
 if (value != 1U) {
  i9100_mfc_live_diag.boot_rc = I9100_MFC_BRIDGE_BOOT_MALFORMED;
  i9100_mfc_live_diag.last_error = I9100_MFC_BRIDGE_BOOT_MALFORMED;
  return I9100_MFC_BRIDGE_BOOT_MALFORMED;
 }
#if defined(KERNEL) || defined(I9100_MFC_PROVIDER_BRIDGE_HOST_TEST)
 if (!__sync_bool_compare_and_swap(&mfc_bridge_state,
                                   I9100_MFC_BRIDGE_PHASE_FREE,
                                   I9100_MFC_BRIDGE_PHASE_STARTING)) {
  uint32_t cur = __sync_fetch_and_add(&mfc_bridge_state, 0U);
  i9100_mfc_live_diag.bridge_phase = cur;
  if (cur == I9100_MFC_BRIDGE_PHASE_LIVE && mfc_board) {
   struct i9100_mfc_board_status st;
   memset(&st, 0, sizeof(st));
   if (!i9100_mfc_board_status(mfc_board, &st))
    mfc_live_diag_copy_status(&st);
   i9100_mfc_live_diag.boot_rc = 0;
   return 0;
  }
  i9100_mfc_live_diag.boot_rc = I9100_MFC_BRIDGE_BUSY;
  i9100_mfc_live_diag.last_error = I9100_MFC_BRIDGE_BUSY;
  return I9100_MFC_BRIDGE_BUSY;
 }

 i9100_mfc_live_diag.magic = I9100_MFC_LIVE_DIAG_MAGIC;
 i9100_mfc_live_diag.version = I9100_MFC_LIVE_DIAG_VERSION;
 i9100_mfc_live_diag.bridge_phase = I9100_MFC_BRIDGE_PHASE_STARTING;

 memset(&mfc_parent_hold, 0, sizeof(mfc_parent_hold));
 int pe = i9100_peripheral_parent_borrow(&mfc_parent_hold);
 if (pe || !mfc_parent_hold.context) {
  int rc = pe ? pe : I9100_MFC_BRIDGE_NO_PARENT;
  __sync_lock_test_and_set(&mfc_bridge_state, I9100_MFC_BRIDGE_PHASE_FAILED);
  i9100_mfc_live_diag.bridge_phase = I9100_MFC_BRIDGE_PHASE_FAILED;
  i9100_mfc_live_diag.parent_borrowed = 0U;
  i9100_mfc_live_diag.board_owned = 0U;
  i9100_mfc_live_diag.boot_rc = (int32_t)rc;
  i9100_mfc_live_diag.last_error = (int32_t)rc;
  return rc;
 }
 i9100_mfc_live_diag.parent_borrowed = 1U;

 struct i9100_mfc_board *board = 0;
 int be = i9100_mfc_board_open(1, mfc_parent_hold.context, &u1_mfc_cfg, &board);
 struct i9100_mfc_board_status st;
 memset(&st, 0, sizeof(st));
 if (!be && board) {
  mfc_board = board;
  i9100_mfc_live_diag.board_owned = 1U;
  if (!i9100_mfc_board_status(board, &st))
   mfc_live_diag_copy_status(&st);
  __sync_lock_test_and_set(&mfc_bridge_state, I9100_MFC_BRIDGE_PHASE_LIVE);
  i9100_mfc_live_diag.bridge_phase = I9100_MFC_BRIDGE_PHASE_LIVE;
  i9100_mfc_live_diag.boot_rc = 0;
  i9100_mfc_live_diag.last_error = 0;
  return 0;
 }

 if (board) {
  mfc_board = board;
  i9100_mfc_live_diag.board_owned = 1U;
  if (!i9100_mfc_board_status(board, &st))
   mfc_live_diag_copy_status(&st);
 } else {
  i9100_mfc_live_diag.board_owned = 0U;
  if (!i9100_mfc_board_last_open_snapshot(&st))
   mfc_live_diag_copy_status(&st);
  else
   i9100_mfc_live_diag.board_error = (int32_t)be;
  int re = i9100_peripheral_parent_release(&mfc_parent_hold);
  if (!re) {
   i9100_mfc_live_diag.parent_borrowed = 0U;
  } else if (!i9100_mfc_live_diag.cleanup_error) {
   i9100_mfc_live_diag.cleanup_error = (int32_t)re;
  }
 }
 __sync_lock_test_and_set(&mfc_bridge_state, I9100_MFC_BRIDGE_PHASE_FAILED);
 i9100_mfc_live_diag.bridge_phase = I9100_MFC_BRIDGE_PHASE_FAILED;
 i9100_mfc_live_diag.boot_rc = (int32_t)be;
 i9100_mfc_live_diag.last_error = (int32_t)(st.error ? st.error : be);
 return be;
#else
 i9100_mfc_live_diag.boot_rc = I9100_MFC_BRIDGE_DISABLED;
 i9100_mfc_live_diag.bridge_phase = I9100_MFC_BRIDGE_PHASE_FREE;
 return I9100_MFC_BRIDGE_DISABLED;
#endif
}
