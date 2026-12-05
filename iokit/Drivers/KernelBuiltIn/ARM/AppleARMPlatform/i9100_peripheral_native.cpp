/* SPDX-License-Identifier: BSD-2-Clause */
#include "i9100_peripheral_native.h"
#include "i9100_gpio_view_native.h"
#include "i9100_i2c_samsung.h"
#include "i9100_gpio2_shared.h"
#include "i9100_peripheral_parent.h"
#include "i9100_peripheral_parent_boot.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <machine/machine_routines.h>
#include <kern/thread.h>
#include <string.h>
#undef absolutetime_to_nanoseconds /* C++ AbsoluteTime wrapper is a struct; our callback uses raw uint64. */
extern "C" {
#include <mach/mach_time.h>
void absolutetime_to_nanoseconds(uint64_t,uint64_t *);
extern int PE_parse_boot_argn(const char *,void *,int);
}
enum {I9100_GSH_PART_NATIVE_BROKER=1};
enum {I9100_GOP_IDLE,I9100_GOP_ACQ,I9100_GOP_HELD,I9100_GOP_RETIRING};
/* Shared GPIO2 common-gate opt-in: one boot decision shared with the
 * SD2 setup path. Boot-arg parse is strict: a missing or 0
 * i9100gpio2shared keeps the gate legacy-off, 1 opts in, ANY other
 * value is ARGUMENT with zero MMIO - a typo can never silently pick
 * a mode. The prepare result is propagated, never discarded:
 * BUSY/STATE/FAILED return directly and an explicit enable on an
 * already-pinned LEGACY_OFF gate fails instead of leaking pads
 * through the unguarded path. Decided once, before the first real
 * broker call can reach gpio_lock - broker_enable itself enters the
 * gate through gpio_lock, so the decision must exist first. The
 * common gate is kernel-lifetime; dispose never frees it. */
static int gpio2_shared_decide(void)
{
 unsigned value=0;int enable=0;
 if(PE_parse_boot_argn("i9100gpio2shared",&value,sizeof(value))){
  if(value==1U)enable=1;
  else if(value)return I9100_GPIO_ARGUMENT;
 }
 return i9100_gpio2_shared_prepare(enable);
}
/* Single-authority native parent opt-in (i9100gpio2single, default
 * OFF). A missing or 0 value keeps the R115 multiple-parent legacy
 * semantics; 1 requires the strict shared=1 decision path and a
 * REAL ON gate - any other value, a missing shared=1 or a failed
 * prepare is a permanent FAILED decision with zero allocations and
 * no fallback. The once-decision runs inside create(enabled=1)
 * BEFORE this context's first IOMalloc/map/lock callback; a sibling
 * decide in flight or a callback reentry returns BUSY rather than
 * proceeding half-decided. create(enabled!=1) never decides and
 * allocates nothing.
 *
 * The decision is a REAL latch, not a one-shot flag: every later
 * valid create re-runs the strict PE_parse and compares against the
 * latched encoding (absent/0/1). The identical configuration is
 * idempotent; a reversed value (OFF-after-ON, ON-after-OFF), an
 * illegal value or a changed required-shared parse is a permanent
 * FAILED with no fallback and no output/owner touch.
 *
 * single_op is the real creation reservation: FREE->CREATING is
 * CAS-taken before the parent's first allocation so two
 * constructors can never interleave. The ACTUAL context pointer -
 * not a bool/count - is published through an atomic CAS before
 * CREATING->LIVE; every reader/writer of single_owner, single_build,
 * single_state, single_op, single_latch and single_failure goes
 * through __sync RMW/CAS so publication, revocation and the failure
 * word carry real ordering (volatile alone is not synchronization).
 * LIVE rejects every new create with zero alloc/map/MMIO; RETIRING
 * spans the whole disable/dispose callback sequence so
 * allocator/free/retire reentries still see BUSY, and the owner
 * cell is cleared atomically only as the LAST teardown step after
 * dispose returned. This registers the boot-qualified parent
 * authority; a per-operation GPIO ticket is never an owner.
 *
 * single_build is the atomic handle to the object under CREATING so
 * output-parameter span checks can reject overlap with a
 * constructing parent too; it is cleared on publish/abort.
 *
 * The authority LIFECYCLE is independent of later config errors: a
 * FAILED decision record (drifted flags) rejects future creates but
 * can never degrade an acquired authority. destroy determines the
 * authority path from the actual reservation (single_op != FREE) -
 * never from the decision state - so a registered owner under a
 * recorded error still completes the real atomic
 * LIVE->RETIRING->dispose->revoke->FREE sequence; single_active()
 * names only the armed-create mode, never the lifecycle. */
enum {I9100_GSO_NEW,I9100_GSO_DECIDING,I9100_GSO_LEGACY,
      I9100_GSO_SINGLE,I9100_GSO_FAILED};
enum {I9100_GSOP_FREE,I9100_GSOP_CREATING,I9100_GSOP_LIVE,
      I9100_GSOP_RETIRING,I9100_GSOP_BORROWING};
static volatile uint32_t single_state;
static volatile uint32_t single_op;
static volatile i9100_peripheral_native *single_owner;
static volatile i9100_peripheral_native *single_build;
static volatile uint32_t single_latch;
static volatile int single_failure;
/* R123 kernel-lifetime parent bootstrap (i9100parent, default OFF).
 * The root pin is a REAL typed hold owned by the kernel itself:
 * single_root_hold lives in a kernel-private cell, is filled by the
 * actual hold_get BEFORE the owner is published and can never be
 * returned through parent_release - a root-pinned parent keeps
 * children>=1 forever, so every legal destroy is BUSY. single_root
 * marks the LIVE owner as pinned; idempotent bootstrap requires it
 * because an unpinned published owner can never be retrofitted.
 * boot_state/boot_latch/boot_failure are the i9100parent decision
 * record - the same strict real-latch discipline as the single gate:
 * missing/0 is OFF (no-op, zero alloc), 1 requires the strict
 * shared=1/single=1 real-ON path, any other value or a drifted flag
 * is a permanent FAILED. A FAILED boot record rejects future
 * bootstraps but never erases an already registered authority. */
enum {I9100_GB_NEW,I9100_GB_DECIDING,I9100_GB_OFF,I9100_GB_ON,
      I9100_GB_FAILED};
static volatile uint32_t single_root;
static volatile uint32_t boot_state;
static volatile uint32_t boot_latch;
static volatile int boot_failure;
static i9100_native_parent_hold single_root_hold;
struct i9100_parent_boot_diag {
 uint32_t magic;
 uint32_t version;
 uint32_t boot_calls;
 int32_t  boot_rc;
 uint32_t boot_state;
 uint32_t single_state;
 uint32_t single_op;
 uint32_t single_root;
 uint32_t gpio2_shared_state;
 uint32_t owner_nonnull;
 int32_t  last_error;
};
extern "C" volatile struct i9100_parent_boot_diag i9100_parent_diag = {
 0x31524150U, 1U, 0U, 0, 0U, 0U, 0U, 0U, 0U, 0U, 0
};
static int parent_diag_snapshot(int rc)
{
 i9100_parent_diag.magic = 0x31524150U;
 i9100_parent_diag.version = 1U;
 i9100_parent_diag.boot_rc = (int32_t)rc;
 i9100_parent_diag.boot_state = __sync_fetch_and_add(&boot_state, 0);
 i9100_parent_diag.single_state = __sync_fetch_and_add(&single_state, 0);
 i9100_parent_diag.single_op = __sync_fetch_and_add(&single_op, 0);
 i9100_parent_diag.single_root = __sync_fetch_and_add(&single_root, 0);
 i9100_parent_diag.gpio2_shared_state = (uint32_t)i9100_gpio2_shared_state();
 i9100_parent_diag.owner_nonnull =
  __sync_fetch_and_add(&single_owner, 0) ? 1U : 0U;
 if (rc && rc != I9100_GPIO_DISABLED) i9100_parent_diag.last_error = (int32_t)rc;
 return rc;
}
/* Defined after struct i9100_peripheral_native: the registered /
 * constructing parent-domain span checks need its full sizeof. */
static int single_out_ok(i9100_peripheral_native **out);
static int create_body(int single,int kernel_pin,
                       i9100_peripheral_native **result);
static int single_fail(int rc)
{
 __sync_lock_test_and_set(&single_failure,rc);
 __sync_lock_test_and_set(&single_state,I9100_GSO_FAILED);
 return rc;
}
static int single_decide(void)
{
 uint32_t s=__sync_fetch_and_add(&single_state,0);
 if(s==I9100_GSO_DECIDING)return I9100_GSH_BUSY;
 if(s==I9100_GSO_FAILED)
  return __sync_fetch_and_add(&single_failure,0);
 if(s==I9100_GSO_SINGLE||s==I9100_GSO_LEGACY){
  /* Latched configuration: re-run the strict parse on EVERY valid
   * request - an absent boot arg cannot appear, a present byte must
   * equal the latched encoding, and a SINGLE authority additionally
   * requires the strict shared=1 parse to still hold ON. */
  unsigned value=0;
  int present=PE_parse_boot_argn("i9100gpio2single",&value,
                                 sizeof(value));
  uint32_t enc=present?value+1U:0U;
  if(enc!=__sync_fetch_and_add(&single_latch,0)||value>1U)
   return single_fail(I9100_GPIO_ARGUMENT);
  if(s==I9100_GSO_SINGLE){
   unsigned shared=0;
   if(!PE_parse_boot_argn("i9100gpio2shared",&shared,sizeof(shared))||
      shared!=1U||i9100_gpio2_shared_state()!=I9100_GSH_ON)
    return single_fail(I9100_GPIO_ARGUMENT);
  }
  return 0;
 }
 if(!__sync_bool_compare_and_swap(&single_state,I9100_GSO_NEW,
                                  I9100_GSO_DECIDING))return I9100_GSH_BUSY;
 int rc=0;unsigned value=0;
 if(PE_parse_boot_argn("i9100gpio2single",&value,sizeof(value))){
  __sync_lock_test_and_set(&single_latch,value+1U);
  if(value==1U){
   rc=gpio2_shared_decide(); /* strict shared=1 parse + real prepare */
   if(!rc&&i9100_gpio2_shared_state()!=I9100_GSH_ON)rc=I9100_GPIO_ARGUMENT;
   if(rc==I9100_GSH_BUSY){__sync_bool_compare_and_swap(&single_state,
                          I9100_GSO_DECIDING,I9100_GSO_NEW);return rc;}
  }else if(value)rc=I9100_GPIO_ARGUMENT;
 }else __sync_lock_test_and_set(&single_latch,0);
 uint32_t next=rc?I9100_GSO_FAILED:(value==1U?I9100_GSO_SINGLE:I9100_GSO_LEGACY);
 __sync_lock_test_and_set(&single_failure,rc);
 __sync_bool_compare_and_swap(&single_state,I9100_GSO_DECIDING,next);
 return rc;
}
static int single_active(void)
{return __sync_fetch_and_add(&single_state,0)==I9100_GSO_SINGLE;}
static int parent_fail(int rc)
{
 __sync_lock_test_and_set(&boot_failure,rc);
 __sync_lock_test_and_set(&boot_state,I9100_GB_FAILED);
 return rc;
}
/* The i9100parent decision is a REAL latch like single_decide: once
 * recorded every later bootstrap re-runs the strict PE_parse and
 * compares the encoding. OFF is a no-op returning DISABLED; ON
 * re-verifies the full shared=1/single=1 real-gate path EVERY call
 * through single_decide + single_active, so a drifting or reversed
 * flag is a permanent FAILED with no fallback. A transient sibling
 * decide propagates BUSY without recording. */
static int parent_decide(void)
{
 uint32_t s=__sync_fetch_and_add(&boot_state,0);
 if(s==I9100_GB_DECIDING)return I9100_GSH_BUSY;
 if(s==I9100_GB_FAILED)
  return __sync_fetch_and_add(&boot_failure,0);
 if(s==I9100_GB_OFF||s==I9100_GB_ON){
  unsigned value=0;
  int present=PE_parse_boot_argn("i9100parent",&value,sizeof(value));
  uint32_t enc=present?value+1U:0U;
  if(enc!=__sync_fetch_and_add(&boot_latch,0)||value>1U)
   return parent_fail(I9100_GPIO_ARGUMENT);
  if(s==I9100_GB_OFF)return I9100_GPIO_DISABLED;
  {int derr=single_decide();if(derr)return parent_fail(derr);}
  if(!single_active())return parent_fail(I9100_GPIO_ARGUMENT);
  return 0;
 }
 if(!__sync_bool_compare_and_swap(&boot_state,I9100_GB_NEW,
                                  I9100_GB_DECIDING))return I9100_GSH_BUSY;
 int rc=0;unsigned value=0;
 if(PE_parse_boot_argn("i9100parent",&value,sizeof(value))){
  __sync_lock_test_and_set(&boot_latch,value+1U);
  if(value==1U){
   rc=single_decide(); /* strict shared=1 + single=1 + real ON */
   if(rc==I9100_GSH_BUSY){__sync_bool_compare_and_swap(&boot_state,
                          I9100_GB_DECIDING,I9100_GB_NEW);return rc;}
   if(!rc&&!single_active())rc=I9100_GPIO_ARGUMENT;
  }else if(value)rc=I9100_GPIO_ARGUMENT;
 }else __sync_lock_test_and_set(&boot_latch,0);
 uint32_t next=rc?I9100_GB_FAILED:(value==1U?I9100_GB_ON:I9100_GB_OFF);
 __sync_lock_test_and_set(&boot_failure,rc);
 __sync_bool_compare_and_swap(&boot_state,I9100_GB_DECIDING,next);
 return value==1U?rc:(rc?rc:I9100_GPIO_DISABLED);
}
/* Reservation return paths are only reached AFTER dispose() fully
 * returned, so allocator/lock-free callbacks inside the unwind still
 * observe CREATING and a reentrant create keeps seeing BUSY. */
static int single_abort_create(int single,i9100_peripheral_native *c,int rc)
{
 if(single){
  if(c)__sync_bool_compare_and_swap(&single_build,c,
       (i9100_peripheral_native *)0);
  __sync_bool_compare_and_swap(&single_op,I9100_GSOP_CREATING,
                               I9100_GSOP_FREE);
 }
 return rc;
}
/* A bootstrap winner that actually STARTED construction records the
 * substantive failure while it still holds the CREATING reservation:
 * parent_fail lands before the reservation is released, so a later
 * bootstrap can never reopen construction on a deterministic FAILED
 * record. The rc name is never trusted - a construction BUSY is a
 * real failure like any other. A normal create (pin==0) never touches
 * the boot latch, and a competitor that never acquired the
 * reservation keeps its transient BUSY with no failure record. */
static int create_abort(int single,int pin,i9100_peripheral_native *c,int rc)
{
 if(single&&pin)parent_fail(rc);
 return single_abort_create(single,c,rc);
}
static int single_unretire(int single,int rc)
{
 if(single)__sync_bool_compare_and_swap(&single_op,I9100_GSOP_RETIRING,
                                        I9100_GSOP_LIVE);
 return rc;
}
enum {MAP_GPIO0,MAP_GPIO1,MAP_GPZ,MAP_CMU,MAP_GIC,MAP_I2C1,MAP_I2C6,MAP_I2C7,MAP_UART0,MAP_SDIO3,MAP_COUNT};
struct native_i2c {
 struct i9100_peripheral_native *context;unsigned index,live;
 i9100_native_transport_lease *owner;uint32_t generation,closing,borrowers;
 IOLock *outer,*controller;
 i9100_i2c_samsung bus;i9100_gpio_lease pins;i9100_clock_lease gate;
};
struct native_uart {
 struct i9100_peripheral_native *context;unsigned live;
 i9100_native_transport_lease *owner,*allowed_owner;uint32_t generation,closing,borrowers;
 IOLock *outer,*controller;i9100_uart_bluetooth port;i9100_gpio_lease pins;i9100_clock_lease gate;
};
struct native_sdio {
 struct i9100_peripheral_native *context;unsigned live;
 i9100_native_transport_lease *owner,*allowed_owner;uint32_t generation,closing,borrowers;
 IOLock *outer,*controller;i9100_sdio card;i9100_gpio_lease pins;
 i9100_clock_lease ip_gate,source_gate;
};
struct i9100_peripheral_native {
 IOMemoryDescriptor *memory[MAP_COUNT];IOMemoryMap *mapping[MAP_COUNT];
 volatile uint8_t *regs[MAP_COUNT];
 IOLock *gpio_lock,*clock_lock;IOSimpleLock *irq_lock;
 i9100_gpio_broker gpio;i9100_clock_gates clocks;i9100_irq_registry irqs;
 i9100_irq_cascade eint;
 native_i2c buses[3];
 native_uart uart;
 native_sdio sdio;
 volatile uint32_t children;
 /* Bounded per-context operation window serializing the private GPIO
  * owner lock + common-gate ticket lifecycle:
  *   IDLE      no operation in flight, ticket dead
  *   ACQUIRING registered atomically BEFORE the first private-lock
  *             callback, so a callback in flight provably pins this
  *             context alive for destroy; bound to the caller thread
  *   HELD      private lock owned by op_thread; op_mode records the
  *             real enter result (0 guarded, 1 legacy-bypass)
  *   RETIRING  held from the legal owner's CAS until BOTH the
  *             shared-leave and the private-unlock callback returned
  * Every adapter entry validates the atomic phase (plus the owner
  * thread on unlock) before any callback: a wrong thread or an
  * in-flight window gets zero callbacks and zero ticket bytes. */
 volatile uint32_t gpio2_op;
 volatile uintptr_t gpio2_op_thread;
 volatile uint32_t gpio2_op_mode;
 /* One self/owner-bound common-gate ticket per parent, entered only
  * while the private gpio_lock is held so it can never be copied into
  * a second writer. */
 struct i9100_gpio2_shared_ticket gpio2_ticket;
};
static int thread_lock(IOLock *lock)
{if(!ml_get_interrupts_enabled())return -1;return IOLockTryLock(lock)?0:-1;}
static uint32_t read_mmio(i9100_peripheral_native *c,unsigned map,unsigned offset)
{OSSynchronizeIO();uint32_t value=*(volatile uint32_t *)(c->regs[map]+offset);OSSynchronizeIO();return value;}
static void write_mmio(i9100_peripheral_native *c,unsigned map,unsigned offset,uint32_t value)
{OSSynchronizeIO();*(volatile uint32_t *)(c->regs[map]+offset)=value;OSSynchronizeIO();}
static uint32_t gpio_read(void *cookie,unsigned region,unsigned off)
{return read_mmio((i9100_peripheral_native *)cookie,region,off);}
static void gpio_write(void *cookie,unsigned region,unsigned off,uint32_t value)
{write_mmio((i9100_peripheral_native *)cookie,region,off,value);}
/* Lock order: private GPIO owner lock first, then the common gate;
 * release is the reverse. The atomic op window registers ACQUIRING
 * before the first private-lock callback, so any callback in flight
 * (try/leave/unlock) provably pins the context alive for destroy.
 * A private-busy return performs zero common-gate attempts; a
 * common-gate rejection releases the private lock first so no broker
 * MMIO ever runs half-guarded. IRQ-off or ISR rejects before any
 * callback or ticket byte. */
static int gpio_lock(void *cookie)
{
 i9100_peripheral_native *c=(i9100_peripheral_native *)cookie;
 int e=-1;
 if(!ml_get_interrupts_enabled())return -1;
 if(ml_at_interrupt_context())return I9100_GPIO_BUSY;
 if(!__sync_bool_compare_and_swap(&c->gpio2_op,I9100_GOP_IDLE,
                                  I9100_GOP_ACQ))
  return I9100_GPIO_BUSY;
 if(!__sync_bool_compare_and_swap(&c->gpio2_op_thread,0,
                                  (uintptr_t)current_thread())){
  /* window words only move atomically: never a torn or stale owner */
  __sync_bool_compare_and_swap(&c->gpio2_op,I9100_GOP_ACQ,
                               I9100_GOP_IDLE);
  return I9100_GPIO_BUSY;
 }
 if(!thread_lock(c->gpio_lock)){
  e=i9100_gpio2_shared_enter(&c->gpio2_ticket,I9100_GSH_MODE_PARENT,
                             I9100_GSH_PART_NATIVE_BROKER);
  if(e>=0){
   c->gpio2_op_mode=(uint32_t)e;
   if(__sync_bool_compare_and_swap(&c->gpio2_op,I9100_GOP_ACQ,
                                   I9100_GOP_HELD))
    return 0;
   /* exclusive ownership violated: retire the live ticket honestly */
   if(!e)(void)i9100_gpio2_shared_leave(&c->gpio2_ticket);
   e=I9100_GPIO_BUSY;
  }
  IOLockUnlock(c->gpio_lock);
 }
 __sync_bool_compare_and_swap(&c->gpio2_op_thread,
                              (uintptr_t)current_thread(),0);
 __sync_bool_compare_and_swap(&c->gpio2_op,I9100_GOP_ACQ,
                              I9100_GOP_IDLE);
 return e;
}
/* Void unlock: a wrong thread, IRQ-off/ISR or an in-flight window
 * (ACQUIRING/RETIRING, or IDLE without a held ticket) returns with
 * zero callbacks and zero ticket reads or writes - the legal owner's
 * resources stay intact. The legal owner CASes HELD->RETIRING and
 * keeps the window until BOTH callbacks returned; a guarded leave
 * that is not legal reverts to HELD (private never released while a
 * ticket is still busy) so the owner may finish later. A legacy
 * bypass (+1, op_mode 1) never had a common lock - it releases the
 * private lock explicitly without a shared-leave call. */
static void gpio_unlock(void *cookie)
{
 i9100_peripheral_native *c=(i9100_peripheral_native *)cookie;
 if(!ml_get_interrupts_enabled())return;
 if(ml_at_interrupt_context())return;
 if(__sync_fetch_and_add(&c->gpio2_op,0)!=(uint32_t)I9100_GOP_HELD)
  return;
 if(__sync_fetch_and_add(&c->gpio2_op_thread,0)
    !=(uintptr_t)current_thread())
  return;
 if(!__sync_bool_compare_and_swap(&c->gpio2_op,I9100_GOP_HELD,
                                  I9100_GOP_RETIRING))
  return;
 if(!c->gpio2_op_mode&&
    i9100_gpio2_shared_leave(&c->gpio2_ticket)){
  __sync_bool_compare_and_swap(&c->gpio2_op,I9100_GOP_RETIRING,
                               I9100_GOP_HELD);
  return;
 }
 IOLockUnlock(c->gpio_lock);
 __sync_bool_compare_and_swap(&c->gpio2_op_thread,
                              (uintptr_t)current_thread(),0);
 __sync_bool_compare_and_swap(&c->gpio2_op,I9100_GOP_RETIRING,
                              I9100_GOP_IDLE);
}
static uint32_t clock_read(void *cookie,unsigned off){return read_mmio((i9100_peripheral_native *)cookie,MAP_CMU,off);}
static void clock_write(void *cookie,unsigned off,uint32_t value){write_mmio((i9100_peripheral_native *)cookie,MAP_CMU,off,value);}
static int clock_lock(void *cookie){return thread_lock(((i9100_peripheral_native *)cookie)->clock_lock);}
static void clock_unlock(void *cookie){IOLockUnlock(((i9100_peripheral_native *)cookie)->clock_lock);}
static uint32_t irq_read(void *cookie,unsigned off){return read_mmio((i9100_peripheral_native *)cookie,MAP_GIC,off);}
static void irq_write(void *cookie,unsigned off,uint32_t value){write_mmio((i9100_peripheral_native *)cookie,MAP_GIC,off,value);}
static uint32_t irq_enter(void *cookie)
{return (uint32_t)IOSimpleLockLockDisableInterrupt(((i9100_peripheral_native *)cookie)->irq_lock);}
static void irq_leave(void *cookie,uint32_t saved)
{IOSimpleLockUnlockEnableInterrupt(((i9100_peripheral_native *)cookie)->irq_lock,(IOInterruptState)saved);}
static uint32_t eint_read(void *cookie,unsigned region,unsigned off)
{return region?0:read_mmio((i9100_peripheral_native *)cookie,MAP_GPIO1,off);}
static void eint_write(void *cookie,unsigned region,unsigned off,uint32_t value)
{if(!region)write_mmio((i9100_peripheral_native *)cookie,MAP_GPIO1,off,value);}
static uint64_t time_ns(void *){uint64_t result=0;absolutetime_to_nanoseconds(mach_absolute_time(),&result);return result;}
static int pause_us(void *,uint32_t microseconds)
{if(!ml_get_interrupts_enabled()||microseconds>100000U)return -1;IODelay(microseconds);return 0;}
static uint32_t i2c_read(void *cookie,unsigned off)
{native_i2c *b=(native_i2c *)cookie;return read_mmio(b->context,MAP_I2C1+b->index,off);}
static void i2c_write(void *cookie,unsigned off,uint32_t value)
{native_i2c *b=(native_i2c *)cookie;write_mmio(b->context,MAP_I2C1+b->index,off,value);}
static int i2c_lock(void *cookie){return thread_lock(((native_i2c *)cookie)->controller);}
static void i2c_unlock(void *cookie){IOLockUnlock(((native_i2c *)cookie)->controller);}
static int window_lock(void *cookie){return thread_lock(((native_i2c *)cookie)->outer);}
static void window_unlock(void *cookie){IOLockUnlock(((native_i2c *)cookie)->outer);}
static int legacy_i2c_claim(void *cookie)
{native_i2c *b=(native_i2c *)cookie;int e=window_lock(b);
 if(!e&&(!b->live||b->owner||b->closing)){window_unlock(b);e=-1;}return e;}
static int i2c_transfer(void *cookie,const i9100_i2c_message *messages,unsigned count,unsigned *completed)
{native_i2c *b=(native_i2c *)cookie;
 if(!b->live||b->owner||b->closing){if(completed)*completed=0;return I9100_I2C_BUSY;}
 return i9100_i2c_samsung_transfer(&b->bus,messages,count,completed);}
static uint32_t uart_read32(void *cookie,unsigned off)
{native_uart *u=(native_uart *)cookie;return read_mmio(u->context,MAP_UART0,off);}
static uint8_t uart_read8(void *cookie,unsigned off)
{native_uart *u=(native_uart *)cookie;OSSynchronizeIO();uint8_t value=u->context->regs[MAP_UART0][off];OSSynchronizeIO();return value;}
static void uart_write32(void *cookie,unsigned off,uint32_t value)
{native_uart *u=(native_uart *)cookie;write_mmio(u->context,MAP_UART0,off,value);}
static void uart_write8(void *cookie,unsigned off,uint8_t value)
{native_uart *u=(native_uart *)cookie;OSSynchronizeIO();u->context->regs[MAP_UART0][off]=value;OSSynchronizeIO();}
static int uart_lock(void *cookie){return thread_lock(((native_uart *)cookie)->controller);}
static void uart_unlock(void *cookie){IOLockUnlock(((native_uart *)cookie)->controller);}
static int uart_control_lock(native_uart *u){return thread_lock(u->outer);}
static int h4_lock(void *cookie)
{native_uart *u=(native_uart *)cookie;int e=uart_control_lock(u);if(!e&&(u->owner||u->allowed_owner||u->closing)){IOLockUnlock(u->outer);e=-1;}return e;}
static void h4_unlock(void *cookie){IOLockUnlock(((native_uart *)cookie)->outer);}
static int h4_write(void *cookie,const uint8_t *bytes,unsigned count,unsigned *sent)
{return i9100_uart_bt_write(&((native_uart *)cookie)->port,bytes,count,sent);}
static int h4_quiesce(void *cookie){return i9100_uart_bt_stop(&((native_uart *)cookie)->port);}
static uint32_t sdio_read32(void *cookie,unsigned off)
{native_sdio *s=(native_sdio *)cookie;return read_mmio(s->context,MAP_SDIO3,off);}
static uint16_t sdio_read16(void *cookie,unsigned off)
{native_sdio *s=(native_sdio *)cookie;OSSynchronizeIO();uint16_t v=*(volatile uint16_t *)(s->context->regs[MAP_SDIO3]+off);OSSynchronizeIO();return v;}
static uint8_t sdio_read8(void *cookie,unsigned off)
{native_sdio *s=(native_sdio *)cookie;OSSynchronizeIO();uint8_t v=s->context->regs[MAP_SDIO3][off];OSSynchronizeIO();return v;}
static void sdio_write32(void *cookie,unsigned off,uint32_t value)
{native_sdio *s=(native_sdio *)cookie;write_mmio(s->context,MAP_SDIO3,off,value);}
static void sdio_write16(void *cookie,unsigned off,uint16_t value)
{native_sdio *s=(native_sdio *)cookie;OSSynchronizeIO();*(volatile uint16_t *)(s->context->regs[MAP_SDIO3]+off)=value;OSSynchronizeIO();}
static void sdio_write8(void *cookie,unsigned off,uint8_t value)
{native_sdio *s=(native_sdio *)cookie;OSSynchronizeIO();s->context->regs[MAP_SDIO3][off]=value;OSSynchronizeIO();}
static int sdio_lock(void *cookie){return thread_lock(((native_sdio *)cookie)->controller);}
static void sdio_unlock(void *cookie){IOLockUnlock(((native_sdio *)cookie)->controller);}
static int sdio_control_lock(native_sdio *s){return thread_lock(s->outer);}
static int packet_lock(void *cookie)
{native_sdio *s=(native_sdio *)cookie;int e=sdio_control_lock(s);if(!e&&(s->owner||s->allowed_owner||s->closing)){IOLockUnlock(s->outer);e=-1;}return e;}
static void packet_unlock(void *cookie){IOLockUnlock(((native_sdio *)cookie)->outer);}
static bool lease_valid(i9100_native_transport_lease *l,unsigned kind)
{return l&&l->owned&&l->self==(uintptr_t)l&&l->context&&l->kind==kind;}
static bool i2c_kind(unsigned kind){return kind>=I9100_NATIVE_I2C1&&kind<=I9100_NATIVE_I2C7;}
static int owned_lock(void *cookie,unsigned kind)
{
 i9100_native_transport_lease *l=(i9100_native_transport_lease *)cookie;if(!lease_valid(l,kind))return -1;
 if(kind==I9100_NATIVE_UART){
  native_uart *u=&l->context->uart;int e=uart_control_lock(u);
  if(!e&&(!u->live||u->closing||u->owner!=l||u->generation!=l->generation)){IOLockUnlock(u->outer);e=-1;}return e;
 }
 if(i2c_kind(kind)){
  native_i2c *b=&l->context->buses[kind-I9100_NATIVE_I2C1];int e=window_lock(b);
  if(!e&&(!b->live||b->closing||b->owner!=l||b->generation!=l->generation)){window_unlock(b);e=-1;}return e;
 }
 if(kind!=I9100_NATIVE_SDIO)return -1;
 native_sdio *s=&l->context->sdio;int e=sdio_control_lock(s);
 if(!e&&(!s->live||s->closing||s->owner!=l||s->generation!=l->generation)){IOLockUnlock(s->outer);e=-1;}return e;
}
static int owned_uart_lock(void *cookie){return owned_lock(cookie,I9100_NATIVE_UART);}
static void owned_uart_unlock(void *cookie){IOLockUnlock(((i9100_native_transport_lease *)cookie)->context->uart.outer);}
static int owned_uart_write(void *cookie,const uint8_t *bytes,unsigned n,unsigned *sent)
{i9100_native_transport_lease *l=(i9100_native_transport_lease *)cookie;return i9100_uart_bt_write(&l->context->uart.port,bytes,n,sent);}
static int owned_uart_quiesce(void *cookie)
{return i9100_uart_bt_stop(&((i9100_native_transport_lease *)cookie)->context->uart.port);}
static int owned_sdio_lock(void *cookie){return owned_lock(cookie,I9100_NATIVE_SDIO);}
static void owned_sdio_unlock(void *cookie){IOLockUnlock(((i9100_native_transport_lease *)cookie)->context->sdio.outer);}
static bool new_lease(i9100_native_transport_lease *l)
{return l&&!l->owned&&(!l->self||l->self==(uintptr_t)l);}
static bool ranges_overlap(uintptr_t a,size_t an,uintptr_t b,size_t bn)
{return a>~(uintptr_t)0-an||b>~(uintptr_t)0-bn||(a+an>b&&b+bn>a);}
/* Output-slot qualification shared by create(result) and
 * destroy(owner): real pointer alignment, an exclusive end that
 * cannot wrap, never a control-cell alias, and no byte overlap with
 * a registered live/retiring (single_owner) or constructing
 * (single_build) parent domain. Any failure rejects BEFORE the
 * first dereference - misaligned reads never reach the CPU. */
static int single_out_ok(i9100_peripheral_native **out)
{
 uintptr_t a=(uintptr_t)out;
 if(a&(alignof(i9100_peripheral_native *)-1))return 0;
 if(a>~(uintptr_t)0-sizeof(*out))return 0;
 if(ranges_overlap(a,sizeof(*out),(uintptr_t)&single_state,
                   sizeof(single_state))||
    ranges_overlap(a,sizeof(*out),(uintptr_t)&single_op,
                   sizeof(single_op))||
    ranges_overlap(a,sizeof(*out),(uintptr_t)&single_owner,
                   sizeof(single_owner))||
    ranges_overlap(a,sizeof(*out),(uintptr_t)&single_build,
                   sizeof(single_build))||
    ranges_overlap(a,sizeof(*out),(uintptr_t)&single_latch,
                   sizeof(single_latch))||
    ranges_overlap(a,sizeof(*out),(uintptr_t)&single_failure,
                   sizeof(single_failure)))return 0;
 i9100_peripheral_native *o=(i9100_peripheral_native *)
    __sync_fetch_and_add(&single_owner,0);
 if(o&&ranges_overlap(a,sizeof(*out),(uintptr_t)o,sizeof(*o)))return 0;
 i9100_peripheral_native *b=(i9100_peripheral_native *)
    __sync_fetch_and_add(&single_build,0);
 if(b&&ranges_overlap(a,sizeof(*out),(uintptr_t)b,sizeof(*b)))return 0;
 if(ranges_overlap(a,sizeof(*out),(uintptr_t)&single_root,
                   sizeof(single_root))||
    ranges_overlap(a,sizeof(*out),(uintptr_t)&boot_state,
                   sizeof(boot_state))||
    ranges_overlap(a,sizeof(*out),(uintptr_t)&boot_latch,
                   sizeof(boot_latch))||
    ranges_overlap(a,sizeof(*out),(uintptr_t)&boot_failure,
                   sizeof(boot_failure))||
    ranges_overlap(a,sizeof(*out),(uintptr_t)&single_root_hold,
                   sizeof(single_root_hold))||
    ranges_overlap(a,sizeof(*out),(uintptr_t)&i9100_parent_diag,
                   sizeof(i9100_parent_diag)))return 0;
 return 1;
}
static bool lease_outputs_valid(i9100_peripheral_native *c,i9100_native_transport_lease *l,const void *out,size_t size)
{return c&&l&&out&&!ranges_overlap((uintptr_t)l,sizeof(*l),(uintptr_t)c,sizeof(*c))&&
 !ranges_overlap((uintptr_t)l,sizeof(*l),(uintptr_t)out,size)&&
 !ranges_overlap((uintptr_t)c,sizeof(*c),(uintptr_t)out,size);}
static int owned_i2c_claim(void *cookie)
{i9100_native_transport_lease *l=(i9100_native_transport_lease *)cookie;
 return l&&i2c_kind(l->kind)?owned_lock(l,l->kind):-1;}
static void owned_i2c_release(void *cookie)
{i9100_native_transport_lease *l=(i9100_native_transport_lease *)cookie;
 window_unlock(&l->context->buses[l->kind-I9100_NATIVE_I2C1]);}
static int owned_i2c_transfer(void *cookie,const i9100_i2c_message *messages,unsigned count,unsigned *completed)
{
 i9100_native_transport_lease *l=(i9100_native_transport_lease *)cookie;
 if(!l||!completed||!i2c_kind(l->kind)||!lease_valid(l,l->kind))return I9100_I2C_ARGUMENT;
 if(!lease_outputs_valid(l->context,l,completed,sizeof(*completed)))return I9100_I2C_ARGUMENT;
 if(!messages||!count||count>8U||!lease_outputs_valid(l->context,l,messages,count*sizeof(*messages))||
    ranges_overlap((uintptr_t)messages,count*sizeof(*messages),(uintptr_t)completed,sizeof(*completed)))return I9100_I2C_ARGUMENT;
 for(unsigned n=0;n<count;n++)if(!messages[n].bytes||!messages[n].length||
    !lease_outputs_valid(l->context,l,messages[n].bytes,messages[n].length)||
    ranges_overlap((uintptr_t)messages[n].bytes,messages[n].length,(uintptr_t)completed,sizeof(*completed)))return I9100_I2C_ARGUMENT;
 *completed=0;native_i2c *b=&l->context->buses[l->kind-I9100_NATIVE_I2C1];
 if(!b->live||b->closing||b->owner!=l||b->generation!=l->generation)return I9100_I2C_BUSY;
 return i9100_i2c_samsung_transfer(&b->bus,messages,count,completed);
}
static void bind_lease(i9100_native_transport_lease *l,i9100_peripheral_native *c,unsigned kind,uint32_t generation)
{if(l){memset(l,0,sizeof(*l));l->context=c;l->self=(uintptr_t)l;l->kind=kind;l->generation=generation;l->owned=1;}}
static bool map(i9100_peripheral_native *c,unsigned index,uint32_t physical,uint32_t bytes)
{
 c->memory[index]=IOMemoryDescriptor::withPhysicalAddress(physical,bytes,kIODirectionInOut);
 c->mapping[index]=c->memory[index]?c->memory[index]->map(kIOMapInhibitCache):0;
 c->regs[index]=c->mapping[index]?(volatile uint8_t *)c->mapping[index]->getAddress():0;return c->regs[index]!=0;
}
static void dispose(i9100_peripheral_native *c)
{
 for(unsigned n=0;n<MAP_COUNT;n++){if(c->mapping[n])c->mapping[n]->release();if(c->memory[n])c->memory[n]->release();}
 for(unsigned n=0;n<3;n++){if(c->buses[n].outer)IOLockFree(c->buses[n].outer);if(c->buses[n].controller)IOLockFree(c->buses[n].controller);}
 if(c->uart.outer)IOLockFree(c->uart.outer);if(c->uart.controller)IOLockFree(c->uart.controller);
 if(c->sdio.outer)IOLockFree(c->sdio.outer);if(c->sdio.controller)IOLockFree(c->sdio.controller);
 if(c->irq_lock)IOSimpleLockFree(c->irq_lock);if(c->gpio_lock)IOLockFree(c->gpio_lock);if(c->clock_lock)IOLockFree(c->clock_lock);
 IOFree(c,sizeof(*c));
}
int i9100_peripheral_native_create(int enabled,i9100_peripheral_native **result)
{
 /* The output slot is qualified BEFORE its first dereference: real
  * alignment, exclusive end, no control-cell alias and no overlap
  * with a registered live/constructing/retiring parent domain. A
  * non-empty valid slot is refused without being overwritten - the
  * same standard for the disabled, IRQ-off, invalid and decide-
  * failure exits, so a live owner entry can never be clobbered. */
 if(!result||!single_out_ok(result))return I9100_GPIO_ARGUMENT;
 if(*result)return I9100_GPIO_ARGUMENT;
 if(enabled!=1)return I9100_GPIO_DISABLED; /* create(0): no decision, zero alloc */
 if(!ml_get_interrupts_enabled()||i9100_u1_profile_validate())return I9100_GPIO_ARGUMENT;
 {int derr=single_decide();if(derr)return derr;}
 int single=single_active();
 if(single){
  if(ml_at_interrupt_context())return I9100_GPIO_ARGUMENT;
  if(!__sync_bool_compare_and_swap(&single_op,I9100_GSOP_FREE,
                                   I9100_GSOP_CREATING))return I9100_GPIO_BUSY;
 }
 return create_body(single,0,result);
}
/* The shared construction body: identical allocation/lock/map/gate
 * sequence for a normal create and a bootstrap winner. kernel_pin
 * adds the kernel-lifetime qualification strictly BETWEEN the last
 * successful init and the atomic owner publication - a REAL typed
 * hold into the kernel-private single_root_hold, then the single_root
 * mark, so no observer can ever see a published root owner without
 * its permanent children debt. Rollback paths above never reach the
 * pin, so a failed bootstrap leaves no pin and no map debt. */
static int create_body(int single,int kernel_pin,
                       i9100_peripheral_native **result)
{
 i9100_peripheral_native *c=(i9100_peripheral_native *)IOMalloc(sizeof(*c));if(!c)return create_abort(single,kernel_pin,0,I9100_GPIO_BUSY);
 if(single)__sync_bool_compare_and_swap(&single_build,
   (i9100_peripheral_native *)0,c); /* constructing span now visible to
   * output-slot qualification until publish/abort clears it */
 memset(c,0,sizeof(*c));c->gpio_lock=IOLockAlloc();c->clock_lock=IOLockAlloc();c->irq_lock=IOSimpleLockAlloc();
 if(!c->gpio_lock||!c->clock_lock||!c->irq_lock){dispose(c);return create_abort(single,kernel_pin,c,I9100_GPIO_BUSY);}
 const uint32_t addresses[MAP_COUNT]={0x11400000U,0x11000000U,0x03860000U,0x10030000U,0x10490000U,0x13870000U,0x138c0000U,0x138d0000U,0x13800000U,0x12540000U};
 for(unsigned n=0;n<MAP_COUNT;n++)if(!map(c,n,addresses[n],n==MAP_CMU?65536U:4096U)){dispose(c);return create_abort(single,kernel_pin,c,I9100_GPIO_BUSY);}
 i9100_gpio_io gpio={c,gpio_read,gpio_write,gpio_lock,gpio_unlock};
 i9100_clock_io clocks={c,clock_read,clock_write,clock_lock,clock_unlock};
 i9100_irq_io irqs={c,irq_read,irq_write,irq_enter,irq_leave};uint32_t allowed[8];i9100_u1_irq_whitelist(allowed);
 i9100_cascade_io eint={c,eint_read,eint_write,irq_enter,irq_leave};
 if(i9100_gpio_broker_init(&c->gpio,&gpio,i9100_u1_banks,I9100_BANK_COUNT)||
    i9100_clock_init(&c->clocks,&clocks,i9100_u1_gates,I9100_GATE_COUNT)||
    i9100_irq_registry_init(&c->irqs,&irqs,allowed)||
    i9100_cascade_init(&c->eint,&eint,I9100_CASCADE_EINT,0,(1U<<21)|(1U<<22))){dispose(c);return create_abort(single,kernel_pin,c,I9100_GPIO_ARGUMENT);}
 for(unsigned n=0;n<3;n++){
  native_i2c *b=&c->buses[n];b->context=c;b->index=n;b->outer=IOLockAlloc();b->controller=IOLockAlloc();
  if(!b->outer||!b->controller){dispose(c);return create_abort(single,kernel_pin,c,I9100_GPIO_BUSY);}
 }
 c->uart.context=c;c->uart.outer=IOLockAlloc();c->uart.controller=IOLockAlloc();
 if(!c->uart.outer||!c->uart.controller){dispose(c);return create_abort(single,kernel_pin,c,I9100_GPIO_BUSY);}
 c->sdio.context=c;c->sdio.outer=IOLockAlloc();c->sdio.controller=IOLockAlloc();
 if(!c->sdio.outer||!c->sdio.controller){dispose(c);return create_abort(single,kernel_pin,c,I9100_GPIO_BUSY);}
 {int derr=gpio2_shared_decide();if(derr){dispose(c);return create_abort(single,kernel_pin,c,derr);}}
 if (i9100_gpio2_shared_state() == I9100_GSH_ON) {
  c->gpio.banks[I9100_GPK2].config.reserved_mask = 0x7bU; /* release GPK2.2 (ALS SDA) under shared lock; keep SD2 pins {0,1,3,4,5,6} reserved */
 }
 if(i9100_gpio_broker_enable(&c->gpio,1)||i9100_clock_enable(&c->clocks,1)||i9100_irq_registry_enable(&c->irqs,1)||i9100_cascade_enable(&c->eint,1))
  {dispose(c);return create_abort(single,kernel_pin,c,I9100_GPIO_BUSY);}
 if(single){
  if(kernel_pin){
   /* The kernel-lifetime debt is REAL and precedes publication: the
    * actual hold_get writes the kernel-private typed hold - its
    * children debt is visible before the owner can ever be seen, so
    * no window exists where a published root parent is destroyable.
    * hold_get failure still aborts with zero pin/debt leaked. */
   if(i9100_peripheral_native_hold_get(c,&single_root_hold))
    {dispose(c);return create_abort(single,kernel_pin,c,I9100_GPIO_BUSY);}
  }
  /* publish the ACTUAL context pointer atomically before flipping
   * LIVE - CAS is a full barrier so the owner store is ordered
   * before any observer can see LIVE */
  __sync_bool_compare_and_swap(&single_owner,
    (i9100_peripheral_native *)0,c);
  if(kernel_pin)__sync_lock_test_and_set(&single_root,1U);
  __sync_bool_compare_and_swap(&single_build,c,
    (i9100_peripheral_native *)0);
  __sync_bool_compare_and_swap(&single_op,I9100_GSOP_CREATING,I9100_GSOP_LIVE);}
 *result=c;return 0;
}
int i9100_peripheral_parent_bootstrap(i9100_peripheral_native **out)
{
 __sync_add_and_fetch(&i9100_parent_diag.boot_calls, 1U);
 /* The optional output slot is qualified before its first
  * dereference by the same standard as create(result): alignment,
  * exclusive end, no control-cell alias (including the new
  * root/boot cells and the kernel-private root hold) and no overlap
  * with a registered live/constructing parent domain; a non-empty
  * slot is refused without being overwritten. */
 if(out){
  if(!single_out_ok(out))return parent_diag_snapshot(I9100_GPIO_ARGUMENT);
  if(*out)return parent_diag_snapshot(I9100_GPIO_ARGUMENT);
 }
 if(!ml_get_interrupts_enabled()||i9100_u1_profile_validate()||
    ml_at_interrupt_context())return parent_diag_snapshot(I9100_GPIO_ARGUMENT);
 {int derr=parent_decide();if(derr)return parent_diag_snapshot(derr);}
 /* ON: the door is the identical FREE->CREATING CAS reservation -
  * a concurrent create/destroy/borrow/bootstrap meets the same
  * zero-callback BUSY. An already-LIVE owner is idempotent ONLY
  * when it carries the kernel-lifetime root pin; a published
  * unpinned owner can never be retrofitted into an indestructible
  * one - BUSY, never a second instance. */
 uint32_t op=__sync_fetch_and_add(&single_op,0);
 if(op==I9100_GSOP_LIVE){
  if(!__sync_fetch_and_add(&single_root,0))return parent_diag_snapshot(I9100_GPIO_BUSY);
  i9100_peripheral_native *o=(i9100_peripheral_native *)
     __sync_fetch_and_add(&single_owner,0);
  if(!o)return parent_diag_snapshot(I9100_GPIO_BUSY);
  if(out)*out=o;
  return parent_diag_snapshot(0);
 }
 if(op!=I9100_GSOP_FREE)return parent_diag_snapshot(I9100_GPIO_BUSY);
 if(!__sync_bool_compare_and_swap(&single_op,I9100_GSOP_FREE,
                                  I9100_GSOP_CREATING))return parent_diag_snapshot(I9100_GPIO_BUSY);
 /* A competitor that read ON before a real construction failure must
  * re-qualify after winning the reservation and before ANY new
  * allocation: a FAILED record that landed while it waited closes
  * this bootstrap permanently - the reservation is returned with
  * zero allocation and the recorded failure is replayed, never a
  * reopen. */
 if(__sync_fetch_and_add(&boot_state,0)==I9100_GB_FAILED){
  int ferr=__sync_fetch_and_add(&boot_failure,0);
  single_abort_create(1,(i9100_peripheral_native *)0,
                      ferr?ferr:I9100_GPIO_BUSY);
  return parent_diag_snapshot(ferr?ferr:I9100_GPIO_BUSY);}
 i9100_peripheral_native *c=0;
 int rc=create_body(1,1,&c);
 if(!rc&&out)*out=c;
 return parent_diag_snapshot(rc);
}
int i9100_peripheral_native_destroy(i9100_peripheral_native **owner)
{
 /* Same output-slot qualification as create: an owner slot that is
  * misaligned, wrapping, a control-cell alias or inside a registered
  * parent domain is refused before its first dereference - and a
  * slot living inside the object it names can never reach dispose,
  * so *owner=0 can never write into freed memory. */
 if(!owner||!single_out_ok(owner))return I9100_GPIO_ARGUMENT;
 i9100_peripheral_native *c=*owner;if(!c)return I9100_GPIO_ARGUMENT;
 if(ranges_overlap((uintptr_t)owner,sizeof(*owner),(uintptr_t)c,
                   sizeof(*c)))return I9100_GPIO_ARGUMENT;
 /* The authority lifecycle exists while the reservation is held -
   * CREATING/LIVE/RETIRING - regardless of any later FAILED decision
   * record: a registered owner must always finish the real atomic
   * teardown (never silently demoted to the legacy branch by a
   * config error). */
 int single=__sync_fetch_and_add(&single_op,0)!=I9100_GSOP_FREE;
 if(single){
  /* RETIRING atomically pins the whole teardown: the caller must be
   * the ACTUAL registered owner and the slot must be LIVE. Any
   * allocator/free/retire callback inside the sequence still rejects
   * a new create. A pointer that is not the registered owner fails
   * here; forged lookalike pointers remain the caller-serialized /
   * UAF responsibility documented on the API. */
  if((i9100_peripheral_native *)__sync_fetch_and_add(&single_owner,0)!=c||
     !__sync_bool_compare_and_swap(&single_op,I9100_GSOP_LIVE,
                                   I9100_GSOP_RETIRING))return I9100_GPIO_BUSY;
 }
 if(__sync_fetch_and_add(&c->gpio2_op,0)!=(uint32_t)I9100_GOP_IDLE)
  return single_unretire(single,I9100_GPIO_BUSY);
 if(__sync_fetch_and_add(&c->children,0))return single_unretire(single,I9100_GPIO_BUSY);
 if(c->uart.live||c->uart.allowed_owner)return single_unretire(single,I9100_GPIO_BUSY);
 if(c->sdio.live||c->sdio.allowed_owner)return single_unretire(single,I9100_GPIO_BUSY);
 for(unsigned n=0;n<3;n++)if(c->buses[n].live)return single_unretire(single,I9100_GPIO_BUSY);
 if(c->gpio2_ticket.magic)return single_unretire(single,I9100_GPIO_BUSY);
 int e=i9100_cascade_enable(&c->eint,0);if(e)return single_unretire(single,e);
 e=i9100_irq_registry_enable(&c->irqs,0);if(e){(void)i9100_cascade_enable(&c->eint,1);return single_unretire(single,e);}
 e=i9100_gpio_broker_enable(&c->gpio,0);if(!e)e=i9100_clock_enable(&c->clocks,0);
 if(e){(void)i9100_cascade_enable(&c->eint,1);(void)i9100_irq_registry_enable(&c->irqs,1);(void)i9100_gpio_broker_enable(&c->gpio,1);return single_unretire(single,e);}
 dispose(c);*owner=0;
 if(single){
  /* LAST step: the owner cell is revoked atomically only after the
   * complete disable/dispose - the CAS publishes FREE only after the
   * context is unreachable */
  __sync_bool_compare_and_swap(&single_owner,c,
    (i9100_peripheral_native *)0);
  __sync_bool_compare_and_swap(&single_op,I9100_GSOP_RETIRING,I9100_GSOP_FREE);}
 return 0;
}
struct i9100_gpio_broker *i9100_peripheral_native_gpio(i9100_peripheral_native *c){return c?&c->gpio:0;}
struct i9100_clock_gates *i9100_peripheral_native_clocks(i9100_peripheral_native *c){return c?&c->clocks:0;}
struct i9100_irq_registry *i9100_peripheral_native_irqs(i9100_peripheral_native *c){return c?&c->irqs:0;}
struct i9100_irq_cascade *i9100_peripheral_native_eint(i9100_peripheral_native *c){return c?&c->eint:0;}
int i9100_peripheral_native_hold_get(i9100_peripheral_native *c,i9100_native_parent_hold *hold)
{
 if(!c||!hold||!ml_get_interrupts_enabled()||hold->owned||(hold->self&&hold->self!=(uintptr_t)hold)||
    ranges_overlap((uintptr_t)c,sizeof(*c),(uintptr_t)hold,sizeof(*hold)))return I9100_GPIO_ARGUMENT;
 for(unsigned n=0;n<1000;n++){uint32_t old=__sync_fetch_and_add(&c->children,0);if(old==0xffffffffU)return I9100_GPIO_EXHAUSTED;
  if(__sync_bool_compare_and_swap(&c->children,old,old+1U)){hold->context=c;hold->self=(uintptr_t)hold;hold->owned=1;return 0;}}
 return I9100_GPIO_BUSY;
}
int i9100_peripheral_native_hold_put(i9100_native_parent_hold *hold)
{
 if(!hold||!hold->owned||hold->self!=(uintptr_t)hold||!hold->context||!ml_get_interrupts_enabled())return I9100_GPIO_OWNER;
 i9100_peripheral_native *c=hold->context;
 if(!__sync_fetch_and_add(&c->children,0))return I9100_GPIO_OWNER;
 /* The exact live hold guarantees at least its own reference. Atomic put
  * cannot fail from contention and touches no parent after the drop. */
 hold->owned=0;__sync_fetch_and_sub(&c->children,1U);return 0;
}
/* R121 safe borrow (F12): the global owner lookup runs under a REAL
 * lifecycle interlock. The authority reservation is CASed
 * LIVE->BORROWING before the pointee single_owner names is ever
 * dereferenced, so a concurrent create/destroy/borrow meets the same
 * zero-callback BUSY door as any other reservation holder. Only the
 * window winner then reads the registered owner and runs the REAL
 * hold_get: the typed children debt is published strictly before the
 * window returns to LIVE, so a destroy that runs afterwards provably
 * sees it. hold_get failure restores LIVE with no debt and the
 * output untouched. BORROWING keeps its own value - FREE/CREATING/
 * LIVE/RETIRING are unchanged. */
int i9100_peripheral_parent_borrow(i9100_native_parent_hold *out)
{
 if(!out)return I9100_GPIO_ARGUMENT;
 if(((uintptr_t)out&(_Alignof(i9100_native_parent_hold)-1U))||
    (uintptr_t)out>~(uintptr_t)0-sizeof(*out))return I9100_GPIO_ARGUMENT;
 if(ranges_overlap((uintptr_t)out,sizeof(*out),(uintptr_t)&single_owner,sizeof(single_owner))||
    ranges_overlap((uintptr_t)out,sizeof(*out),(uintptr_t)&single_build,sizeof(single_build))||
    ranges_overlap((uintptr_t)out,sizeof(*out),(uintptr_t)&single_state,sizeof(single_state))||
    ranges_overlap((uintptr_t)out,sizeof(*out),(uintptr_t)&single_op,sizeof(single_op))||
    ranges_overlap((uintptr_t)out,sizeof(*out),(uintptr_t)&single_latch,sizeof(single_latch))||
    ranges_overlap((uintptr_t)out,sizeof(*out),(uintptr_t)&single_failure,sizeof(single_failure))||
    ranges_overlap((uintptr_t)out,sizeof(*out),(uintptr_t)&single_root,sizeof(single_root))||
    ranges_overlap((uintptr_t)out,sizeof(*out),(uintptr_t)&single_root_hold,sizeof(single_root_hold))||
    ranges_overlap((uintptr_t)out,sizeof(*out),(uintptr_t)&boot_state,sizeof(boot_state))||
    ranges_overlap((uintptr_t)out,sizeof(*out),(uintptr_t)&boot_latch,sizeof(boot_latch))||
    ranges_overlap((uintptr_t)out,sizeof(*out),(uintptr_t)&boot_failure,sizeof(boot_failure)))return I9100_GPIO_ARGUMENT;
 /* The owner VALUE is read atomically here only to prove the output
  * slot cannot live inside the registered parent domain; the object
  * itself is still untouched. */
 uintptr_t owner=(uintptr_t)__sync_fetch_and_add(&single_owner,0);
 if(owner&&ranges_overlap((uintptr_t)out,sizeof(*out),owner,
                          sizeof(i9100_peripheral_native)))return I9100_GPIO_ARGUMENT;
 /* a non-empty slot is never a candidate: borrowed/self/copy marks
  * are real state, not something to overwrite - read only AFTER the
  * slot was proven outside every authority domain it could alias */
 if(out->context||out->self||out->owned)return I9100_GPIO_ARGUMENT;
 if(!ml_get_interrupts_enabled()||ml_at_interrupt_context())return I9100_GPIO_ARGUMENT;
 /* Pin the lifecycle before any owner dereference: the CAS is the
  * only door into BORROWING. No authority exists while the
  * reservation is FREE; a held window is BUSY. */
 if(!__sync_bool_compare_and_swap(&single_op,I9100_GSOP_LIVE,
                                  I9100_GSOP_BORROWING)){
  uint32_t op=__sync_fetch_and_add(&single_op,0);
  return op==I9100_GSOP_FREE?I9100_GPIO_OWNER:I9100_GPIO_BUSY;
 }
 int rc=I9100_GPIO_OWNER;
 owner=(uintptr_t)__sync_fetch_and_add(&single_owner,0);
 if(owner)rc=i9100_peripheral_native_hold_get((i9100_peripheral_native *)owner,out);
 /* A successful hold_get already made the real children debt
  * visible; a destroy running after this window provably sees it.
  * The CAS back to LIVE cannot fail - the winner alone owns
  * BORROWING. */
 __sync_bool_compare_and_swap(&single_op,I9100_GSOP_BORROWING,
                              I9100_GSOP_LIVE);
 return rc;
}
int i9100_peripheral_parent_release(i9100_native_parent_hold *hold)
{
 if(!hold)return I9100_GPIO_ARGUMENT;
 if(((uintptr_t)hold&(_Alignof(i9100_native_parent_hold)-1U))||
    (uintptr_t)hold>~(uintptr_t)0-sizeof(*hold))return I9100_GPIO_ARGUMENT;
 /* the returned slot must not live inside the authority cells or the
  * registered parent domain - hold_put's owned-clearing write must
  * provably land in the caller's own memory */
 if(ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)&single_owner,sizeof(single_owner))||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)&single_build,sizeof(single_build))||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)&single_state,sizeof(single_state))||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)&single_op,sizeof(single_op))||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)&single_latch,sizeof(single_latch))||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)&single_failure,sizeof(single_failure))||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)&single_root,sizeof(single_root))||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)&single_root_hold,sizeof(single_root_hold))||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)&boot_state,sizeof(boot_state))||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)&boot_latch,sizeof(boot_latch))||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)&boot_failure,sizeof(boot_failure)))return I9100_GPIO_ARGUMENT;
 uintptr_t downer=(uintptr_t)__sync_fetch_and_add(&single_owner,0);
 if(downer&&ranges_overlap((uintptr_t)hold,sizeof(*hold),downer,
                           sizeof(i9100_peripheral_native)))return I9100_GPIO_ARGUMENT;
 /* a copied slot's self names the original; a double return carries
  * no owned debt - neither is a successful drop */
 if(hold->self!=(uintptr_t)hold||!hold->owned||!hold->context)return I9100_GPIO_ARGUMENT;
 if(!ml_get_interrupts_enabled()||ml_at_interrupt_context())return I9100_GPIO_ARGUMENT;
 /* real hold_put: the owned debt is preserved on every error and
  * no parent is touched after the final drop */
 return i9100_peripheral_native_hold_put(hold);
}
int i9100_gpio_view_native_export(const i9100_native_parent_hold *hold,i9100_gpio_view *out)
{
 if(!hold||!out||!ml_get_interrupts_enabled())return I9100_GPIO_ARGUMENT;
 if(((uintptr_t)hold&(_Alignof(i9100_native_parent_hold)-1U))||
    ((uintptr_t)out&(_Alignof(i9100_gpio_view)-1U))||
    (uintptr_t)hold>~(uintptr_t)0-sizeof(*hold)||
    (uintptr_t)out>~(uintptr_t)0-sizeof(*out)||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)out,sizeof(*out)))return I9100_GPIO_ARGUMENT;
 if(hold->self!=(uintptr_t)hold||!hold->owned||!hold->context)return I9100_GPIO_ARGUMENT;
 /* Only a structurally valid hold may reach into the private context; a
  * live hold guarantees at least its own children reference. */
 i9100_peripheral_native *c=hold->context;
 /* The declared context is not touched at all until its own natural
  * alignment and exclusive end are verified; a forged or corrupted
  * pointer cannot reach the children read below. */
 if(((uintptr_t)c&(_Alignof(i9100_peripheral_native)-1U))||
    (uintptr_t)c>~(uintptr_t)0-sizeof(*c))return I9100_GPIO_ARGUMENT;
 if(ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)c,sizeof(*c))||
    ranges_overlap((uintptr_t)out,sizeof(*out),(uintptr_t)c,sizeof(*c)))return I9100_GPIO_ARGUMENT;
 if(!__sync_fetch_and_add(&c->children,0))return I9100_GPIO_OWNER;
 out->broker=&c->gpio;out->broker_base=(uintptr_t)&c->gpio;out->broker_bytes=sizeof(c->gpio);
 out->broker_io_base=(uintptr_t)c;out->broker_io_bytes=sizeof(*c);
 out->cookie=c;out->cookie_base=(uintptr_t)c;out->cookie_bytes=sizeof(*c);
 out->now_ns=time_ns;out->delay_us=pause_us;
 return 0;
}
/* Pure span preflight: the private domain is only truthfully sized in
 * this TU, so callers that must prove an arg lives outside it before
 * creating any debt ask here. Zero allocation/hold/MMIO/callback/output. */
int i9100_peripheral_native_span_check(i9100_peripheral_native *c,const void *base,uint32_t bytes)
{
 if(!c||!base||!bytes||!ml_get_interrupts_enabled())return I9100_GPIO_ARGUMENT;
 if(((uintptr_t)c&(_Alignof(i9100_peripheral_native)-1U))||
    (uintptr_t)c>~(uintptr_t)0-sizeof(*c)||
    (uintptr_t)base>~(uintptr_t)0-bytes)return I9100_GPIO_ARGUMENT;
 if(ranges_overlap((uintptr_t)base,bytes,(uintptr_t)c,sizeof(*c)))return I9100_GPIO_ARGUMENT;
 return 0;
}
int i9100_peripheral_native_irq_is_enabled(i9100_peripheral_native *c,unsigned source,unsigned *out)
{
 if(!c||!out||source<32U||source>=256U||ranges_overlap((uintptr_t)c,sizeof(*c),(uintptr_t)out,sizeof(*out)))return I9100_IRQ_ARGUMENT;
 uint32_t saved=irq_enter(c);unsigned enabled=!!(read_mmio(c,MAP_GIC,0x100U+(source/32U)*4U)&(1U<<(source%32U)));
 irq_leave(c,saved);*out=enabled;return 0;
}
static int i2c_close_for(i9100_peripheral_native *c,unsigned index,i9100_native_transport_lease *owner)
{
 if(!c||index>=3U)return I9100_I2C_ARGUMENT;native_i2c *b=&c->buses[index];
 if(!b->live)return I9100_I2C_ARGUMENT;if(window_lock(b))return I9100_I2C_BUSY;
 if(b->owner!=owner||(owner&&b->generation!=owner->generation)||b->borrowers){window_unlock(b);return I9100_I2C_BUSY;}
 b->closing=1;
 int e=0;
 if(b->bus.enabled)e=i9100_i2c_samsung_enable(&b->bus,0,1);
 if(!e&&b->pins.active)e=i9100_gpio_release(&b->pins,I9100_GPIO_RESTORE);
 if(!e&&b->gate.active)e=i9100_clock_release(&b->gate);
 if(!e){b->live=b->closing=0;b->owner=0;if(owner)owner->owned=0;memset(&b->bus,0,sizeof(b->bus));}
 window_unlock(b);return e;
}
int i9100_peripheral_native_i2c_close(i9100_peripheral_native *c,unsigned index)
{return i2c_close_for(c,index,0);}
static int i2c_open_for(i9100_peripheral_native *c,i9100_native_transport_lease *owner,unsigned index,uint32_t pclk,i9100_peripheral_i2c *output)
{
 if(!c||index>=3U||!output)return I9100_I2C_ARGUMENT;memset(output,0,sizeof(*output));
 native_i2c *b=&c->buses[index];if(window_lock(b))return I9100_I2C_BUSY;
 int e=0,started=0;
 const i9100_i2c_board_bus *profile=&i9100_u1_i2c[index];
 i9100_i2c_samsung_io io={b,i2c_read,i2c_write,i2c_lock,i2c_unlock,time_ns,pause_us};
 if(b->live||b->owner||b->generation==0xffffffffU){e=I9100_I2C_BUSY;goto done;}
 /* Polling IRQPEND requires IRQEN in the I2C block, but GIC remains masked.
  * Refuse a source already enabled by another driver; don't steal its IRQ. */
 if(read_mmio(c,MAP_GIC,0x100U+(profile->irq/32U)*4U)&(1U<<(profile->irq%32U)))
  {e=I9100_I2C_BUSY;goto done;}
 e=i9100_i2c_samsung_init(&b->bus,&io,pclk,100000);if(e)goto done;
 b->generation++;b->owner=owner;b->closing=0;bind_lease(owner,c,I9100_NATIVE_I2C1+index,b->generation);
 b->live=1;started=1;e=i9100_clock_acquire(&c->clocks,profile->gate,&b->gate);
 if(!e)e=i9100_gpio_claim(&c->gpio,profile->bank,(1U<<profile->sda)|(1U<<profile->scl),&b->pins);
 if(!e)e=i9100_gpio_pull(&b->pins,profile->sda,3);
 if(!e)e=i9100_gpio_pull(&b->pins,profile->scl,3);
 if(!e)e=i9100_gpio_function(&b->pins,profile->sda,profile->function);
 if(!e)e=i9100_gpio_function(&b->pins,profile->scl,profile->function);
 if(!e)e=i9100_i2c_samsung_enable(&b->bus,1,1);
done:
 window_unlock(b);
 if(e&&started){int close=i2c_close_for(c,index,owner);if(close){output->cookie=owner?(void *)owner:(void *)b;return e;}}
 if(!e){output->cookie=owner?(void *)owner:(void *)b;output->transfer=owner?owned_i2c_transfer:i2c_transfer;
  output->claim=owner?owned_i2c_claim:legacy_i2c_claim;output->release=owner?owned_i2c_release:window_unlock;
  output->now_ns=time_ns;output->delay_us=pause_us;}
 return e;
}
int i9100_peripheral_native_i2c_open(i9100_peripheral_native *c,unsigned index,uint32_t pclk,i9100_peripheral_i2c *output)
{return i2c_open_for(c,0,index,pclk,output);}
int i9100_peripheral_native_i2c_open_owned(i9100_peripheral_native *c,i9100_native_transport_lease *owner,unsigned index,uint32_t pclk,i9100_peripheral_i2c *output)
{return new_lease(owner)&&lease_outputs_valid(c,owner,output,sizeof(*output))?
 i2c_open_for(c,owner,index,pclk,output):I9100_I2C_ARGUMENT;}
int i9100_peripheral_native_i2c_recover_owned(i9100_native_transport_lease *owner)
{
 if(!owner||!i2c_kind(owner->kind)||!lease_valid(owner,owner->kind))return I9100_I2C_ARGUMENT;
 if(owned_i2c_claim(owner))return I9100_I2C_BUSY;
 native_i2c *b=&owner->context->buses[owner->kind-I9100_NATIVE_I2C1];
 const i9100_i2c_board_bus *profile=&i9100_u1_i2c[b->index];
 int e=0;unsigned sda=0,scl=0;
 if(!b->bus.fault&&b->bus.enabled)e=I9100_I2C_ARGUMENT;
 else if(!b->pins.active||!b->gate.active||
         (read_mmio(owner->context,MAP_GIC,0x100U+(profile->irq/32U)*4U)&(1U<<(profile->irq%32U))))e=I9100_I2C_BUSY;
 if(!e)e=i9100_gpio_level(&b->pins,profile->sda,&sda);
 if(!e)e=i9100_gpio_level(&b->pins,profile->scl,&scl);
 if(!e&&(!sda||!scl))e=I9100_I2C_BUS;
 if(!e&&b->bus.enabled)e=i9100_i2c_samsung_enable(&b->bus,0,1);
 if(!e)e=i9100_i2c_samsung_enable(&b->bus,1,1);
 if(e&&e!=I9100_I2C_ARGUMENT)b->bus.fault=1;
 owned_i2c_release(owner);return e;
}
static int uart_close_for(i9100_peripheral_native *c,i9100_native_transport_lease *owner)
{
 if(!c)return I9100_UART_ARGUMENT;native_uart *u=&c->uart;
 if(uart_control_lock(u))return I9100_UART_BUSY;
 if(!u->live){h4_unlock(u);return I9100_UART_DISABLED;}
 if(u->owner!=owner||(owner&&u->generation!=owner->generation)){h4_unlock(u);return I9100_UART_BUSY;}
 if(u->borrowers){h4_unlock(u);return I9100_UART_BUSY;}
 u->closing=1;
 int e=0;if(u->port.prepared)e=i9100_uart_bt_stop(&u->port);
 if(!e&&u->pins.active)e=i9100_gpio_release(&u->pins,I9100_GPIO_RESTORE);
 if(!e&&u->gate.active)e=i9100_clock_release(&u->gate);
 if(!e){u->live=u->closing=0;u->owner=0;if(owner)owner->owned=0;memset(&u->port,0,sizeof(u->port));}
 h4_unlock(u);return e;
}
int i9100_peripheral_native_uart_close(i9100_peripheral_native *c){return uart_close_for(c,0);}
static int uart_open_for(i9100_peripheral_native *c,i9100_native_transport_lease *owner,uint32_t clock,uint32_t baud,enum i9100_uart_fraction fraction,int verified,i9100_bt_io *output)
{
 if(!c||!output||verified!=1)return I9100_UART_ARGUMENT;memset(output,0,sizeof(*output));
 native_uart *u=&c->uart;if(uart_control_lock(u))return I9100_UART_BUSY;
 int e=0,started=0;
 i9100_uart_io io={u,uart_read32,uart_read8,uart_write32,uart_write8,uart_lock,uart_unlock,time_ns,pause_us};
 if(u->live||u->owner||(u->allowed_owner&&u->allowed_owner!=owner)||u->generation==0xffffffffU){e=I9100_UART_BUSY;goto done;}
 e=i9100_uart_bt_init(&u->port,&io);if(e)goto done;
 /* Validate the production baud/fraction calculations before any clock/pin
  * acquisition. The disabled configure path performs no UART IO. */
 e=i9100_uart_bt_configure(&u->port,clock,baud,fraction,verified);
 if(e!=I9100_UART_DISABLED){memset(&u->port,0,sizeof(u->port));goto done;}e=0;
 if(read_mmio(c,MAP_GIC,0x108U)&(1U<<20)){e=I9100_UART_BUSY;memset(&u->port,0,sizeof(u->port));goto done;}
 u->generation++;u->owner=owner;u->closing=0;bind_lease(owner,c,I9100_NATIVE_UART,u->generation);
 u->live=1;started=1;e=i9100_clock_acquire(&c->clocks,I9100_GATE_UART0,&u->gate);
 if(!e)e=i9100_gpio_claim(&c->gpio,I9100_GPA0,15U,&u->pins);
 for(unsigned n=0;n<4U&&!e;n++){e=i9100_gpio_pull(&u->pins,n,0);if(!e)e=i9100_gpio_function(&u->pins,n,2);}
 if(!e)e=i9100_uart_bt_enable(&u->port,1);
 if(!e)e=i9100_uart_bt_configure(&u->port,clock,baud,fraction,verified);
done:
 h4_unlock(u);
 if(e&&started){int close=uart_close_for(c,owner);if(close){output->cookie=owner?(void *)owner:(void *)u;return e;}}
 if(!e){output->cookie=owner?(void *)owner:(void *)u;output->lock=owner?owned_uart_lock:h4_lock;
  output->unlock=owner?owned_uart_unlock:h4_unlock;output->write=owner?owned_uart_write:h4_write;
  output->quiesce=owner?owned_uart_quiesce:h4_quiesce;output->now_ns=time_ns;}
 return e;
}
int i9100_peripheral_native_uart_open(i9100_peripheral_native *c,uint32_t clock,uint32_t baud,enum i9100_uart_fraction fraction,int verified,i9100_bt_io *output)
{return uart_open_for(c,0,clock,baud,fraction,verified,output);}
int i9100_peripheral_native_uart_open_owned(i9100_peripheral_native *c,i9100_native_transport_lease *owner,uint32_t clock,uint32_t baud,enum i9100_uart_fraction fraction,int verified,i9100_bt_io *output)
{return new_lease(owner)&&lease_outputs_valid(c,owner,output,sizeof(*output))?
 uart_open_for(c,owner,clock,baud,fraction,verified,output):I9100_UART_ARGUMENT;}
int i9100_peripheral_native_uart_read(i9100_peripheral_native *c,uint8_t *bytes,unsigned capacity,unsigned *received)
{
 if(received)*received=0;if(!c)return I9100_UART_DISABLED;
 native_uart *u=&c->uart;if(h4_lock(u))return I9100_UART_BUSY;
 if(!u->live){h4_unlock(u);return I9100_UART_DISABLED;}
 int e=i9100_uart_bt_read(&u->port,bytes,capacity,received);h4_unlock(u);return e;
}
int i9100_peripheral_native_uart_read_owned(i9100_native_transport_lease *owner,uint8_t *bytes,unsigned capacity,unsigned *received)
{if(!lease_valid(owner,I9100_NATIVE_UART)||!bytes||!capacity||capacity>4096U||!received||
 !lease_outputs_valid(owner->context,owner,bytes,capacity)||!lease_outputs_valid(owner->context,owner,received,sizeof(*received))||
 ranges_overlap((uintptr_t)bytes,capacity,(uintptr_t)received,sizeof(*received)))return I9100_UART_ARGUMENT;
 *received=0;if(owned_uart_lock(owner))return I9100_UART_BUSY;
 int e=i9100_uart_bt_read(&owner->context->uart.port,bytes,capacity,received);owned_uart_unlock(owner);return e;}
int i9100_peripheral_native_uart_validate_baud_owned(i9100_native_transport_lease *owner,uint32_t expected,uint32_t target)
{
 if(!lease_valid(owner,I9100_NATIVE_UART))return I9100_UART_ARGUMENT;
 if(owned_uart_lock(owner))return I9100_UART_BUSY;
 int e=i9100_uart_bt_validate_baud(&owner->context->uart.port,expected,target);owned_uart_unlock(owner);return e;
}
int i9100_peripheral_native_uart_change_baud_owned(i9100_native_transport_lease *owner,uint32_t expected,uint32_t target,int verified)
{
 if(!lease_valid(owner,I9100_NATIVE_UART)||verified!=1)return I9100_UART_ARGUMENT;
 if(owned_uart_lock(owner))return I9100_UART_BUSY;
 int e=i9100_uart_bt_change_baud(&owner->context->uart.port,expected,target,verified);owned_uart_unlock(owner);return e;
}
static int sdio_close_for(i9100_peripheral_native *c,i9100_native_transport_lease *owner)
{
 if(!c)return I9100_SDIO_ARGUMENT;native_sdio *s=&c->sdio;
 if(sdio_control_lock(s))return I9100_SDIO_BUSY;
 if(!s->live){packet_unlock(s);return I9100_SDIO_DISABLED;}
 if(s->owner!=owner||(owner&&s->generation!=owner->generation)){packet_unlock(s);return I9100_SDIO_BUSY;}
 if(s->borrowers){packet_unlock(s);return I9100_SDIO_BUSY;}
 s->closing=1;
 int e=0;if(s->card.active)e=i9100_sdio_enable(&s->card,0,1);
 if(!e&&s->card.host_owned)e=i9100_sdio_release_host(&s->card);
 if(!e&&s->pins.active)e=i9100_gpio_release(&s->pins,I9100_GPIO_RESTORE);
 if(!e&&s->source_gate.active)e=i9100_clock_release(&s->source_gate);
 if(!e&&s->ip_gate.active)e=i9100_clock_release(&s->ip_gate);
 if(!e){s->live=s->closing=0;s->owner=0;if(owner)owner->owned=0;memset(&s->card,0,sizeof(s->card));}
 packet_unlock(s);return e;
}
int i9100_peripheral_native_sdio_close(i9100_peripheral_native *c){return sdio_close_for(c,0);}
static int sdio_open_for(i9100_peripheral_native *c,i9100_native_transport_lease *owner,uint32_t clock,int verified,i9100_sdio **card,i9100_f2_io *output)
{
 if(card)*card=0;
 if(!c||!card||!output||verified!=1)return I9100_SDIO_ARGUMENT;memset(output,0,sizeof(*output));
 native_sdio *s=&c->sdio;if(sdio_control_lock(s))return I9100_SDIO_BUSY;
 int e=0,started=0;
 i9100_sdio_io io={s,sdio_read8,sdio_read16,sdio_read32,sdio_write8,sdio_write16,sdio_write32,sdio_lock,sdio_unlock,time_ns,pause_us};
 if(s->live||s->owner||(s->allowed_owner&&s->allowed_owner!=owner)||s->generation==0xffffffffU){e=I9100_SDIO_BUSY;goto done;}
 if(read_mmio(c,MAP_GIC,0x10cU)&(1U<<12)){e=I9100_SDIO_BUSY;goto done;}
 e=i9100_sdio_init(&s->card,&io,clock);if(e)goto done;
 s->generation++;s->owner=owner;s->closing=0;bind_lease(owner,c,I9100_NATIVE_SDIO,s->generation);
 s->live=1;started=1;e=i9100_clock_acquire(&c->clocks,I9100_GATE_HSMMC3,&s->ip_gate);
 if(!e)e=i9100_clock_acquire(&c->clocks,I9100_GATE_SCLK_MMC3,&s->source_gate);
 if(!e)e=i9100_gpio_claim(&c->gpio,I9100_GPK3,0x7bU,&s->pins);
 for(unsigned pin=0;pin<7U&&!e;pin++)if(pin!=2U){
  e=i9100_gpio_pull(&s->pins,pin,0);if(!e)e=i9100_gpio_drive(&s->pins,pin,2);if(!e)e=i9100_gpio_function(&s->pins,pin,2);
 }
 if(!e)e=i9100_sdio_enable(&s->card,1,verified);
 if(!e)e=i9100_sdio_function(&s->card,1,1); /* F2 remains off until authenticated firmware runs. */
done:
 packet_unlock(s);
 if(e&&started){int close=sdio_close_for(c,owner);if(close){*card=&s->card;return e;}}
 if(!e){*card=&s->card;output->cookie=owner?(void *)owner:(void *)s;output->lock=owner?owned_sdio_lock:packet_lock;
  output->unlock=owner?owned_sdio_unlock:packet_unlock;output->now_ns=time_ns;output->delay_us=pause_us;}
 return e;
}
int i9100_peripheral_native_sdio_open(i9100_peripheral_native *c,uint32_t clock,int verified,i9100_sdio **card,i9100_f2_io *output)
{return sdio_open_for(c,0,clock,verified,card,output);}
int i9100_peripheral_native_sdio_open_owned(i9100_peripheral_native *c,i9100_native_transport_lease *owner,uint32_t clock,int verified,i9100_sdio **card,i9100_f2_io *output)
{return new_lease(owner)&&card&&lease_outputs_valid(c,owner,output,sizeof(*output))&&
 lease_outputs_valid(c,owner,card,sizeof(*card))&&!ranges_overlap((uintptr_t)card,sizeof(*card),(uintptr_t)output,sizeof(*output))?
 sdio_open_for(c,owner,clock,verified,card,output):I9100_SDIO_ARGUMENT;}
int i9100_peripheral_native_transport_close(i9100_native_transport_lease *owner)
{
 if(!owner||!owner->owned||owner->self!=(uintptr_t)owner||!owner->context)return I9100_GPIO_OWNER;
 if(i2c_kind(owner->kind))return i2c_close_for(owner->context,owner->kind-I9100_NATIVE_I2C1,owner);
 return owner->kind==I9100_NATIVE_UART?uart_close_for(owner->context,owner):owner->kind==I9100_NATIVE_SDIO?
        sdio_close_for(owner->context,owner):I9100_GPIO_ARGUMENT;
}
static int transport_hold(i9100_native_transport_hold *hold,i9100_native_transport_lease *lease,unsigned operation)
{
 if(!hold||!lease||!lease_valid(lease,lease->kind)||
    (lease->kind!=I9100_NATIVE_UART&&lease->kind!=I9100_NATIVE_SDIO&&!i2c_kind(lease->kind))||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)lease,sizeof(*lease))||
    ranges_overlap((uintptr_t)hold,sizeof(*hold),(uintptr_t)lease->context,sizeof(*lease->context)))return I9100_GPIO_ARGUMENT;
 if(operation==0U){if(hold->owned||(hold->self&&hold->self!=(uintptr_t)hold))return I9100_GPIO_OWNER;}
 else if(!hold->owned||hold->self!=(uintptr_t)hold||hold->lease!=lease||hold->kind!=lease->kind||hold->generation!=lease->generation)
  return I9100_GPIO_OWNER;
 i9100_peripheral_native *c=lease->context;native_i2c *bus=i2c_kind(lease->kind)?&c->buses[lease->kind-I9100_NATIVE_I2C1]:0;
 IOLock *lock=bus?bus->outer:(lease->kind==I9100_NATIVE_UART?c->uart.outer:c->sdio.outer);
 if(thread_lock(lock))return I9100_GPIO_BUSY;
 bool uart=lease->kind==I9100_NATIVE_UART;
 uint32_t *count=bus?&bus->borrowers:(uart?&c->uart.borrowers:&c->sdio.borrowers);
 bool matches=bus?(bus->live&&bus->owner==lease&&bus->generation==lease->generation):uart?(c->uart.live&&c->uart.owner==lease&&c->uart.generation==lease->generation):
  (c->sdio.live&&c->sdio.owner==lease&&c->sdio.generation==lease->generation);
 bool ready=bus?(!bus->closing&&bus->bus.enabled&&bus->bus.exclusive&&!bus->bus.fault):uart?(!c->uart.closing&&c->uart.port.prepared&&!c->uart.port.fault):
  (!c->sdio.closing&&c->sdio.card.active&&!c->sdio.card.fault);
 int e=0;
 if(!matches)e=I9100_GPIO_OWNER;
 else if(operation==0U){
  if(!ready||*count==0xffffffffU)e=I9100_GPIO_BUSY;
  else{(*count)++;memset(hold,0,sizeof(*hold));hold->lease=lease;hold->self=(uintptr_t)hold;
   hold->kind=lease->kind;hold->generation=lease->generation;hold->owned=1;}
 }else if(!*count)e=I9100_GPIO_OWNER;
 else if(operation==1U){if(!ready)e=I9100_GPIO_IO;}
 else{(*count)--;hold->owned=0;}
 IOLockUnlock(lock);return e;
}
int i9100_peripheral_native_transport_hold_get(i9100_native_transport_lease *lease,i9100_native_transport_hold *hold)
{return transport_hold(hold,lease,0);}
int i9100_peripheral_native_transport_hold_check(i9100_native_transport_hold *hold)
{return hold?transport_hold(hold,hold->lease,1):I9100_GPIO_ARGUMENT;}
int i9100_peripheral_native_transport_hold_put(i9100_native_transport_hold *hold)
{return hold?transport_hold(hold,hold->lease,2):I9100_GPIO_ARGUMENT;}
int i9100_peripheral_native_transport_idle(i9100_peripheral_native *c,enum i9100_native_transport_kind kind)
{
 if(!c)return I9100_GPIO_ARGUMENT;
 if(kind==I9100_NATIVE_UART){native_uart *u=&c->uart;if(uart_control_lock(u))return I9100_GPIO_BUSY;
  int e=u->live||u->owner?I9100_GPIO_BUSY:0;h4_unlock(u);return e;}
 if(kind==I9100_NATIVE_SDIO){native_sdio *s=&c->sdio;if(sdio_control_lock(s))return I9100_GPIO_BUSY;
  int e=s->live||s->owner?I9100_GPIO_BUSY:0;packet_unlock(s);return e;}
 if(i2c_kind(kind)){native_i2c *b=&c->buses[kind-I9100_NATIVE_I2C1];if(window_lock(b))return I9100_GPIO_BUSY;
  int e=b->live||b->owner?I9100_GPIO_BUSY:0;window_unlock(b);return e;}
 return I9100_GPIO_ARGUMENT;
}
int i9100_peripheral_native_radio_bind(i9100_peripheral_native *c,i9100_native_transport_lease *uart_owner,i9100_native_transport_lease *sdio_owner)
{
 if(!new_lease(uart_owner)||!new_lease(sdio_owner)||!lease_outputs_valid(c,uart_owner,sdio_owner,sizeof(*sdio_owner)))return I9100_GPIO_ARGUMENT;
 if(uart_control_lock(&c->uart))return I9100_GPIO_BUSY;
 if(sdio_control_lock(&c->sdio)){h4_unlock(&c->uart);return I9100_GPIO_BUSY;}
 int e=c->uart.live||c->sdio.live||c->uart.owner||c->sdio.owner||c->uart.allowed_owner||c->sdio.allowed_owner?I9100_GPIO_BUSY:0;
 if(!e){c->uart.allowed_owner=uart_owner;c->sdio.allowed_owner=sdio_owner;}
 packet_unlock(&c->sdio);h4_unlock(&c->uart);return e;
}
int i9100_peripheral_native_radio_unbind(i9100_peripheral_native *c,i9100_native_transport_lease *uart_owner,i9100_native_transport_lease *sdio_owner)
{
 if(!c||!uart_owner||!sdio_owner)return I9100_GPIO_ARGUMENT;
 if(uart_control_lock(&c->uart))return I9100_GPIO_BUSY;
 if(sdio_control_lock(&c->sdio)){h4_unlock(&c->uart);return I9100_GPIO_BUSY;}
 int e=c->uart.allowed_owner!=uart_owner||c->sdio.allowed_owner!=sdio_owner?I9100_GPIO_OWNER:
       c->uart.live||c->sdio.live||c->uart.owner||c->sdio.owner?I9100_GPIO_BUSY:0;
 if(!e){c->uart.allowed_owner=0;c->sdio.allowed_owner=0;}
 packet_unlock(&c->sdio);h4_unlock(&c->uart);return e;
}
