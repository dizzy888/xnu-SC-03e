/* SPDX-License-Identifier: BSD-2-Clause */
#include "i9100_audio_provider_bridge.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <machine/machine_routines.h>
#include <string.h>
extern "C" int PE_parse_boot_argn(const char *,void *,int);

struct i9100_audio_provider_bridge_registration {
 uintptr_t self;
 struct i9100_audio_provider_descriptor descriptor;
 struct i9100_audio_board_profile board_profile;
 struct i9100_audio_user_config user_config;
 struct i9100_audio_platform_owner_handle owner_handle;
 uint32_t generation,provider_retained;
 int32_t last_error,provider_release_error;
};

enum {
 ST_REGISTERING=7
};

static volatile uint32_t bridge_state;
static volatile uint32_t bridge_generation;
static volatile uint32_t next_generation;
static volatile struct i9100_audio_provider_bridge_registration *bridge_registration;
static volatile uint32_t admission_holds;
static volatile uint32_t operation_active;

struct i9100_audio_live_diag {
 uint32_t magic;
 uint32_t version;
 uint32_t boot_calls;
 int32_t  boot_rc;
 uint32_t bridge_phase;
 uint32_t owner_phase;
 uint32_t parent_borrowed;
 uint32_t board_owned;
 uint32_t user_device_owned;
 uint32_t service_registered;
 uint32_t board_phase;
 uint32_t board_stage;
 uint32_t codec_id;
 uint32_t codec_enabled;
 uint32_t cold_owned;
 uint32_t clock_owned;
 int32_t  last_error;
 int32_t  owner_error;
 int32_t  board_error;
 uint32_t mc_rst_raw;
 uint32_t mc_ana3_raw;
 uint32_t mc_cd78_raw;
 uint32_t pmu_debug_raw;
 uint32_t pmu_maudio_raw;
};
extern "C" volatile struct i9100_audio_live_diag i9100_audio_live_diag = {
 0x314C5541U, 2U, 0U, 0,
 0U, 0U, 0U, 0U, 0U, 0U,
 0U, 0U, 0U, 0U, 0U, 0U,
 0, 0, 0,
 0U, 0U, 0U, 0U, 0U
};
typedef char i9100_audio_live_diag_size_check[
 sizeof(struct i9100_audio_live_diag) == 96U ? 1 : -1];

static int admission_begin(void)
{
 __sync_add_and_fetch(&admission_holds,1U);
 if(__sync_fetch_and_add(&operation_active,0)){
  __sync_sub_and_fetch(&admission_holds,1U);
  return I9100_AUDIO_BRIDGE_BUSY;
 }
 uint32_t state=__sync_fetch_and_add(&bridge_state,0);
 if(state==I9100_AUDIO_BRIDGE_PHASE_REGISTERED||
    state==I9100_AUDIO_BRIDGE_PHASE_STARTING||
    state==I9100_AUDIO_BRIDGE_PHASE_LIVE||
    state==I9100_AUDIO_BRIDGE_PHASE_FAILED||
    state==I9100_AUDIO_BRIDGE_PHASE_CLOSING||
    state==I9100_AUDIO_BRIDGE_PHASE_UNREGISTERING)return 0;
 __sync_sub_and_fetch(&admission_holds,1U);
 return state==I9100_AUDIO_BRIDGE_PHASE_FREE?
  I9100_AUDIO_BRIDGE_OWNER:I9100_AUDIO_BRIDGE_BUSY;
}
static void admission_end(void)
{__sync_sub_and_fetch(&admission_holds,1U);}

static int operation_enter(void)
{
 if(!__sync_bool_compare_and_swap(&operation_active,0,1U))
  return I9100_AUDIO_BRIDGE_BUSY;
 if(__sync_fetch_and_add(&admission_holds,0)){
  __sync_bool_compare_and_swap(&operation_active,1U,0);
  return I9100_AUDIO_BRIDGE_BUSY;
 }
 return 0;
}
static void operation_exit(void)
{__sync_bool_compare_and_swap(&operation_active,1U,0);}

static struct i9100_audio_provider_bridge_registration *qualify(
 struct i9100_audio_provider_registration *h,int *error)
{
 if(!h||((uintptr_t)h&(_Alignof(struct i9100_audio_provider_registration)-1U))){
  *error=I9100_AUDIO_BRIDGE_ARGUMENT;return 0;}
 if(h->self!=(uintptr_t)h||h->owned!=1||!h->generation||
    h->generation!=__sync_fetch_and_add(&bridge_generation,0)||
    h->registration!=__sync_fetch_and_add(&bridge_registration,0)){
  *error=I9100_AUDIO_BRIDGE_OWNER;return 0;}
 struct i9100_audio_provider_bridge_registration *r=h->registration;
 if(!r||r->self!=(uintptr_t)r||r->generation!=h->generation){
  *error=I9100_AUDIO_BRIDGE_OWNER;return 0;}
 return r;
}

static int validate_descriptor(const struct i9100_audio_provider_descriptor *d)
{
 if(!d||d->abi!=I9100_AUDIO_PROVIDER_BRIDGE_ABI||
    d->size<sizeof(*d)||d->type!=I9100_AUDIO_PROVIDER_CONTRACT_RETAINED_PIN||
    d->ready!=1||!d->board_profile||!d->user_config||!d->cookie||
    !d->provider_retain||!d->evidence_pin||!d->evidence_check||
    !d->evidence_release||!d->provider_release)
  return I9100_AUDIO_BRIDGE_PROVIDER;
 if(d->user_config->approved_low_output!=0)
  return I9100_AUDIO_BRIDGE_PROVIDER;
 return 0;
}

static int bridge_evidence_pin(void *cookie)
{
 struct i9100_audio_provider_bridge_registration *r=
  (struct i9100_audio_provider_bridge_registration *)cookie;
 if(!r||r->self!=(uintptr_t)r||!r->provider_retained)
  return I9100_AUDIO_BRIDGE_PROVIDER;
 return r->descriptor.evidence_pin(r->descriptor.cookie);
}
static int bridge_evidence_check(void *cookie,
 const struct i9100_audio_board_profile *bp,
 const struct i9100_audio_user_config *uc)
{
 struct i9100_audio_provider_bridge_registration *r=
  (struct i9100_audio_provider_bridge_registration *)cookie;
 if(!r||r->self!=(uintptr_t)r||!r->provider_retained)
  return I9100_AUDIO_BRIDGE_PROVIDER;
 return r->descriptor.evidence_check(r->descriptor.cookie,bp,uc);
}
static int bridge_evidence_release(void *cookie)
{
 struct i9100_audio_provider_bridge_registration *r=
  (struct i9100_audio_provider_bridge_registration *)cookie;
 if(!r||r->self!=(uintptr_t)r||!r->provider_retained)
  return I9100_AUDIO_BRIDGE_PROVIDER;
 return r->descriptor.evidence_release(r->descriptor.cookie);
}

static void clear_handle(struct i9100_audio_provider_registration *h)
{
 if(h&&h->self==(uintptr_t)h){h->registration=0;h->generation=0;h->owned=0;h->self=0;}
}

int i9100_audio_provider_bridge_register(int enabled,
 const struct i9100_audio_provider_descriptor *descriptor,
 struct i9100_audio_provider_registration *out)
{
 if(!out||((uintptr_t)out&(_Alignof(struct i9100_audio_provider_registration)-1U)))
  return I9100_AUDIO_BRIDGE_ARGUMENT;
 if(enabled!=1)return I9100_AUDIO_BRIDGE_DISABLED;
 if(!descriptor)return I9100_AUDIO_BRIDGE_PROVIDER;
 struct i9100_audio_provider_descriptor captured=*descriptor;
 int e=validate_descriptor(&captured);
 if(e)return e;
 int oe=operation_enter();
 if(oe)return oe;
 if(out->self||out->registration||out->generation||out->owned){
  operation_exit();return I9100_AUDIO_BRIDGE_BUSY;
 }
 if(__sync_fetch_and_add(&next_generation,0)>=((uint32_t)~0U)){
  operation_exit();return I9100_AUDIO_BRIDGE_GENERATION;
 }
 if(!__sync_bool_compare_and_swap(&bridge_state,
   I9100_AUDIO_BRIDGE_PHASE_FREE,ST_REGISTERING)){
  operation_exit();return I9100_AUDIO_BRIDGE_BUSY;
 }
 struct i9100_audio_provider_bridge_registration *r=
  (struct i9100_audio_provider_bridge_registration *)IOMalloc(sizeof(*r));
 if(!r){
  __sync_bool_compare_and_swap(&bridge_state,ST_REGISTERING,
   I9100_AUDIO_BRIDGE_PHASE_FREE);
  operation_exit();return I9100_AUDIO_BRIDGE_IO;
 }
 memset(r,0,sizeof(*r));r->self=(uintptr_t)r;r->descriptor=captured;
 r->board_profile=*captured.board_profile;
 r->user_config=*captured.user_config;
 e=captured.provider_retain(captured.cookie);
 if(e){
  IOFree(r,sizeof(*r));
  __sync_bool_compare_and_swap(&bridge_state,ST_REGISTERING,
   I9100_AUDIO_BRIDGE_PHASE_FREE);
  operation_exit();return e;
 }
 r->provider_retained=1;
 /* next_generation is only advanced inside this same exclusive creation
  * domain. The in-domain maximum check above therefore makes wrap to zero
  * impossible; no provider_release rollback is needed or attempted here. */
 uint32_t generation=__sync_add_and_fetch(&next_generation,1U);
 r->generation=generation;
 out->self=(uintptr_t)out;out->registration=r;out->generation=generation;out->owned=1;
 __sync_lock_test_and_set(&bridge_registration,r);
 __sync_lock_test_and_set(&bridge_generation,generation);
 __sync_bool_compare_and_swap(&bridge_state,ST_REGISTERING,
  I9100_AUDIO_BRIDGE_PHASE_REGISTERED);
 operation_exit();
 return 0;
}

static int start_locked(struct i9100_audio_provider_bridge_registration *r,
 IOService *platform)
{
 if(__sync_fetch_and_add(&bridge_state,0)!=I9100_AUDIO_BRIDGE_PHASE_REGISTERED)
  return I9100_AUDIO_BRIDGE_BUSY;
 if(!platform||!ml_get_interrupts_enabled()||ml_at_interrupt_context())
  return I9100_AUDIO_BRIDGE_ARGUMENT;
 if(r->user_config.approved_low_output!=0){
  r->last_error=I9100_AUDIO_BRIDGE_PROVIDER;
  return I9100_AUDIO_BRIDGE_PROVIDER;
 }
 struct i9100_audio_platform_evidence evidence;
 memset(&evidence,0,sizeof(evidence));
 evidence.abi=I9100_AUDIO_PLATFORM_OWNER_ABI;evidence.size=sizeof(evidence);
 evidence.ready=1;evidence.board_profile=&r->board_profile;
 evidence.user_config=&r->user_config;evidence.cookie=r;
 evidence.pin=bridge_evidence_pin;evidence.check=bridge_evidence_check;
 evidence.release=bridge_evidence_release;
 __sync_bool_compare_and_swap(&bridge_state,
  I9100_AUDIO_BRIDGE_PHASE_REGISTERED,I9100_AUDIO_BRIDGE_PHASE_STARTING);
 int e=i9100_audio_platform_owner_open(1,platform,&evidence,&r->owner_handle);
 if(e){
  r->last_error=e;
  __sync_bool_compare_and_swap(&bridge_state,I9100_AUDIO_BRIDGE_PHASE_STARTING,
   r->owner_handle.owned?I9100_AUDIO_BRIDGE_PHASE_FAILED:I9100_AUDIO_BRIDGE_PHASE_REGISTERED);
  return e;
 }
 r->last_error=0;
 __sync_bool_compare_and_swap(&bridge_state,I9100_AUDIO_BRIDGE_PHASE_STARTING,
  I9100_AUDIO_BRIDGE_PHASE_LIVE);
 return 0;
}

int i9100_audio_provider_bridge_start(struct i9100_audio_provider_registration *h,
 IOService *platform)
{
 int oe=operation_enter();if(oe)return oe;
 int e=0;struct i9100_audio_provider_bridge_registration *r=qualify(h,&e);
 if(!r){operation_exit();return e;}
 e=start_locked(r,platform);
 operation_exit();
 return e;
}

static int close_owner_locked(struct i9100_audio_provider_bridge_registration *r)
{
 if(!r->owner_handle.owned)return 0;
 int e=i9100_audio_platform_owner_close(&r->owner_handle);
 if(e)r->last_error=e;
 return e;
}

int i9100_audio_provider_bridge_close(struct i9100_audio_provider_registration *h)
{
 int oe=operation_enter();if(oe)return oe;
 int e=0;struct i9100_audio_provider_bridge_registration *r=qualify(h,&e);
 if(!r){operation_exit();return e;}
 uint32_t state=__sync_fetch_and_add(&bridge_state,0);
 if(state==I9100_AUDIO_BRIDGE_PHASE_REGISTERED&&!r->owner_handle.owned){
  operation_exit();return 0;
 }
 if(state!=I9100_AUDIO_BRIDGE_PHASE_LIVE&&state!=I9100_AUDIO_BRIDGE_PHASE_FAILED){
  operation_exit();return I9100_AUDIO_BRIDGE_BUSY;
 }
 __sync_bool_compare_and_swap(&bridge_state,state,I9100_AUDIO_BRIDGE_PHASE_CLOSING);
 e=close_owner_locked(r);
 if(e){
  __sync_bool_compare_and_swap(&bridge_state,I9100_AUDIO_BRIDGE_PHASE_CLOSING,
   I9100_AUDIO_BRIDGE_PHASE_FAILED);
  operation_exit();return e;
 }
 __sync_bool_compare_and_swap(&bridge_state,I9100_AUDIO_BRIDGE_PHASE_CLOSING,
  I9100_AUDIO_BRIDGE_PHASE_REGISTERED);
 operation_exit();
 return 0;
}

int i9100_audio_provider_bridge_unregister(struct i9100_audio_provider_registration *h)
{
 int oe=operation_enter();if(oe)return oe;
 int e=0;struct i9100_audio_provider_bridge_registration *r=qualify(h,&e);
 if(!r){operation_exit();return e;}
 uint32_t state=__sync_fetch_and_add(&bridge_state,0);
 if(state!=I9100_AUDIO_BRIDGE_PHASE_REGISTERED&&
    state!=I9100_AUDIO_BRIDGE_PHASE_LIVE&&
    state!=I9100_AUDIO_BRIDGE_PHASE_FAILED){
  operation_exit();return I9100_AUDIO_BRIDGE_BUSY;
 }
 __sync_bool_compare_and_swap(&bridge_state,state,
  I9100_AUDIO_BRIDGE_PHASE_UNREGISTERING);
 e=close_owner_locked(r);
 if(e){
  __sync_bool_compare_and_swap(&bridge_state,I9100_AUDIO_BRIDGE_PHASE_UNREGISTERING,
   I9100_AUDIO_BRIDGE_PHASE_FAILED);
  operation_exit();return e;
 }
 if(r->provider_retained){
  e=r->descriptor.provider_release(r->descriptor.cookie);
  if(e){
   r->provider_release_error=e;r->last_error=e;
   __sync_bool_compare_and_swap(&bridge_state,I9100_AUDIO_BRIDGE_PHASE_UNREGISTERING,
    I9100_AUDIO_BRIDGE_PHASE_FAILED);
   operation_exit();return e;
  }
  r->provider_retained=0;
 }
 clear_handle(h);
 __sync_lock_test_and_set(&bridge_registration,0);
 __sync_lock_test_and_set(&bridge_generation,0);
 IOFree(r,sizeof(*r));
 __sync_bool_compare_and_swap(&bridge_state,I9100_AUDIO_BRIDGE_PHASE_UNREGISTERING,
  I9100_AUDIO_BRIDGE_PHASE_FREE);
 operation_exit();
 return 0;
}

int i9100_audio_provider_bridge_status(struct i9100_audio_provider_registration *h,
 struct i9100_audio_provider_bridge_status *out)
{
 if(!out)return I9100_AUDIO_BRIDGE_ARGUMENT;
 memset(out,0,sizeof(*out));
 int ae=admission_begin();if(ae)return ae;
 int e=0;struct i9100_audio_provider_bridge_registration *r=qualify(h,&e);
 if(!r){admission_end();return e;}
 out->phase=__sync_fetch_and_add(&bridge_state,0);
 out->generation=r->generation;out->provider_retained=r->provider_retained;
 out->owner_owned=r->owner_handle.owned;out->last_error=r->last_error;
 out->provider_release_error=r->provider_release_error;
 out->approved_low_output=r->user_config.approved_low_output;
 if(r->owner_handle.owned){
  struct i9100_audio_platform_owner_status os;
  memset(&os,0,sizeof(os));
  int oe=i9100_audio_platform_owner_status(&r->owner_handle,&os);
  if(!oe){
   out->owner_phase=os.phase;out->evidence_pinned=os.evidence_pinned;
   out->parent_borrowed=os.parent_borrowed;out->board_owned=os.board_owned;
   out->user_device_owned=os.user_device_owned;out->service_registered=os.service_registered;
   out->owner_close_stage=os.close_stage;out->owner_error=os.error;
   out->owner_cleanup_error=os.cleanup_error;
  }
 }
 admission_end();
 return 0;
}

IOService *i9100_audio_provider_bridge_service_retain(
 struct i9100_audio_provider_registration *h)
{
 int ae=admission_begin();if(ae)return 0;
 int e=0;struct i9100_audio_provider_bridge_registration *r=qualify(h,&e);
 IOService *service=0;
 if(r&&__sync_fetch_and_add(&bridge_state,0)==I9100_AUDIO_BRIDGE_PHASE_LIVE&&
    r->owner_handle.owned)
  service=i9100_audio_platform_owner_service_retain(&r->owner_handle);
 admission_end();
 return service;
}

#ifdef I9100_AUDIO_PROVIDER_BRIDGE_HOST_TEST
extern "C" int i9100_audio_provider_bridge_test_operation_enter(void)
{return operation_enter();}
extern "C" void i9100_audio_provider_bridge_test_operation_exit(void)
{operation_exit();}
extern "C" unsigned i9100_audio_provider_bridge_test_operation_active(void)
{return __sync_fetch_and_add(&operation_active,0);}
extern "C" int i9100_audio_provider_bridge_test_set_next_generation(uint32_t value)
{
 if(__sync_fetch_and_add(&bridge_state,0)!=I9100_AUDIO_BRIDGE_PHASE_FREE||
    __sync_fetch_and_add(&bridge_registration,0)||
    __sync_fetch_and_add(&operation_active,0)||
    __sync_fetch_and_add(&admission_holds,0))
  return I9100_AUDIO_BRIDGE_BUSY;
 __sync_lock_test_and_set(&next_generation,value);
 return 0;
}
#endif

#if defined(KERNEL) && !defined(I9100_AUDIO_OWNER_MODEL_HOOK) && !defined(I9100_AUDIO_PROVIDER_BRIDGE_HOST_TEST)
extern "C" int i9100_audio_board_last_open_snapshot(struct i9100_audio_board_status *out);
#endif

static void audio_live_diag_snapshot(
 struct i9100_audio_provider_bridge_registration *r, int rc)
{
 i9100_audio_live_diag.magic = 0x314C5541U;
 i9100_audio_live_diag.version = 2U;
 i9100_audio_live_diag.boot_rc = (int32_t)rc;
 i9100_audio_live_diag.bridge_phase = __sync_fetch_and_add(&bridge_state, 0);
 if (r && r->owner_handle.owned) {
  struct i9100_audio_platform_owner_status os;
  memset(&os, 0, sizeof(os));
  if (!i9100_audio_platform_owner_status(&r->owner_handle, &os)) {
   i9100_audio_live_diag.owner_phase = os.phase;
   i9100_audio_live_diag.parent_borrowed = os.parent_borrowed;
   i9100_audio_live_diag.board_owned = os.board_owned;
   i9100_audio_live_diag.user_device_owned = os.user_device_owned;
   i9100_audio_live_diag.service_registered = os.service_registered;
   i9100_audio_live_diag.board_phase = os.board_phase;
   i9100_audio_live_diag.board_stage = os.board_stage;
   i9100_audio_live_diag.codec_id = os.codec_id;
   i9100_audio_live_diag.codec_enabled = os.codec_enabled;
   i9100_audio_live_diag.cold_owned = os.cold_owned;
   i9100_audio_live_diag.clock_owned = os.clock_owned;
   i9100_audio_live_diag.owner_error = os.error;
   i9100_audio_live_diag.board_error = os.board_error;
   i9100_audio_live_diag.mc_rst_raw = os.mc_rst_raw;
   i9100_audio_live_diag.mc_ana3_raw = os.mc_ana3_raw;
   i9100_audio_live_diag.mc_cd78_raw = os.mc_cd78_raw;
   i9100_audio_live_diag.pmu_debug_raw = os.pmu_debug_raw;
   i9100_audio_live_diag.pmu_maudio_raw = os.pmu_maudio_raw;
   if (os.board_error) i9100_audio_live_diag.last_error = os.board_error;
   else if (os.error) i9100_audio_live_diag.last_error = os.error;
   else if (r->last_error) i9100_audio_live_diag.last_error = r->last_error;
   else if (rc) i9100_audio_live_diag.last_error = (int32_t)rc;
   else i9100_audio_live_diag.last_error = 0;
   return;
  }
 }
#if defined(KERNEL) && !defined(I9100_AUDIO_OWNER_MODEL_HOOK) && !defined(I9100_AUDIO_PROVIDER_BRIDGE_HOST_TEST)
 {
  struct i9100_audio_board_status fbs;
  if (!i9100_audio_board_last_open_snapshot(&fbs)) {
   i9100_audio_live_diag.board_phase = fbs.phase;
   i9100_audio_live_diag.board_stage = fbs.stage;
   i9100_audio_live_diag.codec_id = fbs.codec_id;
   i9100_audio_live_diag.codec_enabled = fbs.codec_enabled;
   i9100_audio_live_diag.cold_owned = fbs.cold_owned;
   i9100_audio_live_diag.clock_owned = fbs.clock_owned;
   i9100_audio_live_diag.board_error = fbs.error;
   i9100_audio_live_diag.mc_rst_raw = fbs.mc_rst_raw;
   i9100_audio_live_diag.mc_ana3_raw = fbs.mc_ana3_raw;
   i9100_audio_live_diag.mc_cd78_raw = fbs.mc_cd78_raw;
   i9100_audio_live_diag.pmu_debug_raw = fbs.pmu_debug_raw;
   i9100_audio_live_diag.pmu_maudio_raw = fbs.pmu_maudio_raw;
  }
 }
#endif
 if (r && r->last_error) i9100_audio_live_diag.last_error = r->last_error;
 else if (rc && rc != I9100_AUDIO_BRIDGE_DISABLED)
  i9100_audio_live_diag.last_error = (int32_t)rc;
}

#if defined(KERNEL) && !defined(I9100_AUDIO_OWNER_MODEL_HOOK) && !defined(I9100_AUDIO_PROVIDER_BRIDGE_HOST_TEST)
static struct i9100_audio_provider_registration u1_builtin_reg;
static uint32_t u1_builtin_cookie = 0x55314155U; /* "U1AU" */

static const struct i9100_audio_board_profile u1_builtin_board_profile = {
 { 24000000U, 192000000U, 0U, 24000000U, 0U, 0U },
 { 0U, 0U, 0U, 0U, 0U },
 100000000U,
 48000U,
 256U,
 0U,
 1,
 0U
};

static const struct i9100_audio_user_config u1_builtin_user_config = {
 48000U,
 256U,
 48000U * 32U,
 1000U,
 0,
 0,
 0
};

static int u1_provider_retain(void *cookie)
{return cookie == &u1_builtin_cookie ? 0 : -1;}
static int u1_evidence_pin(void *cookie)
{return cookie == &u1_builtin_cookie ? 0 : -1;}
static int u1_evidence_check(void *cookie,
 const struct i9100_audio_board_profile *bp,
 const struct i9100_audio_user_config *uc)
{
 if (cookie != &u1_builtin_cookie || !bp || !uc) return -1;
 if (bp->exclusive_u1_rails_clocks_verified != 1 ||
     bp->verified_rates.xtal != 24000000U ||
     bp->verified_i2c6_pclk_hz != 100000000U ||
     bp->sample_rate != 48000U || bp->period_frames != 256U ||
     bp->use_config != 0U || bp->use_gated_dma != 0U)
  return -1;
 if (uc->sample_rate != 48000U || uc->period_frames != 256U ||
     uc->measured_bclk != 48000U * 32U || uc->poll_us != 1000U ||
     uc->use_irq != 0 || uc->verified_dispatch_hook != 0 ||
     uc->approved_low_output != 0)
  return -1;
 return 0;
}
static int u1_evidence_release(void *cookie)
{return cookie == &u1_builtin_cookie ? 0 : -1;}
static int u1_provider_release(void *cookie)
{return cookie == &u1_builtin_cookie ? 0 : -1;}

static const struct i9100_audio_provider_descriptor u1_builtin_desc = {
 I9100_AUDIO_PROVIDER_BRIDGE_ABI,
 sizeof(struct i9100_audio_provider_descriptor),
 I9100_AUDIO_PROVIDER_CONTRACT_RETAINED_PIN,
 1U,
 &u1_builtin_board_profile,
 &u1_builtin_user_config,
 &u1_builtin_cookie,
 u1_provider_retain,
 u1_evidence_pin,
 u1_evidence_check,
 u1_evidence_release,
 u1_provider_release
};
#endif

int i9100_audio_provider_bridge_boot(IOService *platform)
{
 __sync_add_and_fetch(&i9100_audio_live_diag.boot_calls, 1U);
 if(!platform){
  i9100_audio_live_diag.boot_rc=I9100_AUDIO_BRIDGE_ARGUMENT;
  i9100_audio_live_diag.last_error=I9100_AUDIO_BRIDGE_ARGUMENT;
  return I9100_AUDIO_BRIDGE_ARGUMENT;
 }
 unsigned value=0;
 int present=PE_parse_boot_argn("i9100audio",&value,sizeof(value));
 if(!present||value==0){
  i9100_audio_live_diag.boot_rc=I9100_AUDIO_BRIDGE_DISABLED;
  i9100_audio_live_diag.bridge_phase=0U;
  return I9100_AUDIO_BRIDGE_DISABLED;
 }
 if(value!=1){
  i9100_audio_live_diag.boot_rc=I9100_AUDIO_BRIDGE_BOOT_MALFORMED;
  i9100_audio_live_diag.last_error=I9100_AUDIO_BRIDGE_BOOT_MALFORMED;
  return I9100_AUDIO_BRIDGE_BOOT_MALFORMED;
 }
#if defined(KERNEL) && !defined(I9100_AUDIO_OWNER_MODEL_HOOK) && !defined(I9100_AUDIO_PROVIDER_BRIDGE_HOST_TEST)
 if(!__sync_fetch_and_add(&bridge_registration,0)){
  int rrc=i9100_audio_provider_bridge_register(1,&u1_builtin_desc,&u1_builtin_reg);
  if(rrc&&rrc!=I9100_AUDIO_BRIDGE_BUSY){
   audio_live_diag_snapshot(0,rrc);
   return rrc;
  }
 }
#endif
 int oe=operation_enter();if(oe){audio_live_diag_snapshot(0,oe);return oe;}
 uint32_t state=__sync_fetch_and_add(&bridge_state,0);
 if(state==I9100_AUDIO_BRIDGE_PHASE_FREE){
  operation_exit();audio_live_diag_snapshot(0,I9100_AUDIO_BRIDGE_NO_PROVIDER);
  return I9100_AUDIO_BRIDGE_NO_PROVIDER;
 }
 if(state==I9100_AUDIO_BRIDGE_PHASE_LIVE){
  struct i9100_audio_provider_bridge_registration *lr=
   (struct i9100_audio_provider_bridge_registration *)
   __sync_fetch_and_add(&bridge_registration,0);
  audio_live_diag_snapshot(lr,0);
  operation_exit();return 0;
 }
 if(state!=I9100_AUDIO_BRIDGE_PHASE_REGISTERED){
  operation_exit();audio_live_diag_snapshot(0,I9100_AUDIO_BRIDGE_BUSY);
  return I9100_AUDIO_BRIDGE_BUSY;
 }
 struct i9100_audio_provider_bridge_registration *r=
  (struct i9100_audio_provider_bridge_registration *)
  __sync_fetch_and_add(&bridge_registration,0);
 if(!r||r->self!=(uintptr_t)r||
    r->generation!=__sync_fetch_and_add(&bridge_generation,0)){
  operation_exit();audio_live_diag_snapshot(0,I9100_AUDIO_BRIDGE_OWNER);
  return I9100_AUDIO_BRIDGE_OWNER;
 }
 int e=start_locked(r,platform);
 audio_live_diag_snapshot(r,e);
 operation_exit();
 return e;
}
