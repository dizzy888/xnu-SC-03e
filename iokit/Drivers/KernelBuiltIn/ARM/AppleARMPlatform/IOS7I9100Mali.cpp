#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOLib.h>
#include <pexpert/pexpert.h>
#include <pexpert/arm/boot.h>
#include "i9100_mali.h"
#include "i9100_mali_v2.h"
#include "i9100_mali_pm.h"
#include "i9100_mali_shaders.h"
#include "i9100_mali_quad.h"
#include "i9100_mali_f32int.h"
#include "i9100_mali_user_v2.h"
#include "i9100_mali_display_bridge.h"
#include "IOS7LeoDisplayBackend.h"
#include "i9100_power.h"
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
#include "sc03e_lima.h"
extern "C" {
#include <kern/thread.h>
#include <kern/task.h>
void proc_selfname(char *buf, int size);
extern ppnum_t pmap_find_phys(pmap_t pmap, addr64_t va);
extern void flush_dcache(vm_offset_t va, unsigned length, boolean_t phys);
extern void i9100_pl310_sync(void);
/* [0]=magic 'MLP1', [1]=gp_jobs, [2]=pp_jobs, [3]=gp_us, [4]=pp_us,
 * [5]=zc_hits, [6]=zc_creates, [7]=zc_fails */
volatile uint32_t sc03e_mali_perf[8] = { 0x4D4C5031U };
volatile uint32_t sc03e_mali_prof[12] = { 0U }; /* 0..3:num_pp 4:rst_us 5:l2_us 6:gt2ms 7:gt5ms 8:max_us 9:gpp 10:pponly 11:gp_no_pp */
static struct { uint32_t dt, wb1, wb2, wb4, f1; } sc03e_mali_gt2[6];
static volatile uint32_t sc03e_mali_gt2_idx;
static uint32_t sc03e_mali_cur_wb1, sc03e_mali_cur_wb2, sc03e_mali_cur_wb4, sc03e_mali_cur_f1;
}
#endif
extern "C" {
#include <kern/clock.h>
#include <vm/pmap.h>
/* Built-in board driver; this ARM internal is deliberately not a public KPI. */
vm_offset_t pmap_pte(pmap_t,vm_offset_t);
void pmap_set_cache_attributes(ppnum_t,unsigned int);
}
extern "C" void _disable_preemption(void);
extern "C" void _enable_preemption(void);

class IOS7I9100Mali : public IOService {
 OSDeclareDefaultStructors(IOS7I9100Mali)
 IOMemoryDescriptor *device[4]; IOMemoryMap *mapping[4];
 volatile uint8_t *regs[4];
 IOBufferMemoryDescriptor *arena;
 IOWorkLoop *loop; IOTimerEventSource *timer;
 i9100_power_hw pmic;
 IOLock *submitLock; bool usable; unsigned submissions;
 bool v2Enabled; bool v2Ready;
 IOBufferMemoryDescriptor *v2PageTableArena;
 IOBufferMemoryDescriptor *v2CmdArena;
 uint32_t v2CmdArenaPa;
 struct i9100_mali_vm v2Vm;
 struct i9100_mali_bo_table v2BoTable;
 i9100_mali_pm_t v2Pm;
 struct i9100_mali_display_bridge v2Bridge;
 IOBufferMemoryDescriptor *v2BoDescs[I9100_MALI_MAX_BOS];
 uint32_t v2BoHandles[I9100_MALI_MAX_BOS];
 uint32_t v2BoWidths[I9100_MALI_MAX_BOS];
 uint32_t v2BoHeights[I9100_MALI_MAX_BOS];
 uint32_t v2BoStrides[I9100_MALI_MAX_BOS];
 uint32_t v2BoPhys[I9100_MALI_MAX_BOS];
 uint32_t v2BoGpuVas[I9100_MALI_MAX_BOS];
 uint32_t v2BoSurfaceIds[I9100_MALI_MAX_BOS];
 bool v2BoImported[I9100_MALI_MAX_BOS];
 uint32_t v2NextGpuVa;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 IOLock *limaLock;
 IOMemoryDescriptor *limaWorkDesc; IOMemoryMap *limaWorkMap;
 IOMemoryDescriptor *limaStatusDesc; IOMemoryMap *limaStatusMap;
 volatile uint32_t *limaStatusVa;
 struct mali_env limaEnv;
 bool limaReady;
 bool limaWorkerStarted;
 int limaLastErr;
 int limaGpResetPending;
 int limaPpNeedsHardReset;
 volatile int limaPpInFlight;
 unsigned limaPpInFlightN;
 uint64_t limaPpInFlightT0;
 volatile uint32_t limaEnqSeq;
 volatile uint32_t limaPpCurSeq;
 volatile uint32_t limaPpDoneSeq;
 volatile uint32_t limaQHead;
 volatile uint32_t limaQTail;
 volatile uint32_t limaQBusy;
 volatile uint32_t limaQWaiters;
 volatile uint32_t limaIdleWaiters;
 volatile uint32_t limaSeqWaiters;
 struct {
  uint8_t is_gpp;
  uint32_t seq;
  struct sc03e_mali_gp_pp_submit req;
 } limaQ[16];
 struct { void *uc; uint32_t pa; uint32_t size; } limaClients[SC03E_MALI_MAX_CLIENTS];
#define SC03E_LIMA_DIRECT_FB_SLOTS 64U
 struct { uint32_t surface_id; uint32_t pa; uint32_t stride; uint32_t seq; uint32_t last_used; } limaDirectFb[SC03E_LIMA_DIRECT_FB_SLOTS];
 uint32_t limaDirectFbUseSeq;
#define SC03E_MALI_ZC_SLOTS       8U
#define SC03E_MALI_ZC_BASE        0x80000000U
#define SC03E_MALI_ZC_SLOT_STRIDE 0x00800000U
#define SC03E_MALI_ZC_MAX_SIZE    0x00500000U
 struct { uint32_t pa0; uint32_t pam; uint32_t pae; uint32_t sz; uint32_t lru; } limaZcSlots[SC03E_MALI_ZC_SLOTS];
 volatile uint32_t limaZcActive;
 uint32_t limaZcLruClock;
 static void limaUdelay(unsigned us);
 static void limaFlush(void *p, uint32_t len);
 static int limaPmicRead(void *c, unsigned r, uint8_t *v);
 static int limaPmicWrite(void *c, unsigned r, uint8_t v);
 static void limaWorkerEntry(void *arg, wait_result_t wr);
 void limaWorkerLoop(void);
 int limaEnsureInit(void);
 int limaClientPoolLocked(void *uc, uint32_t *out_pa, uint32_t *out_size);
 int limaSubmitGpLocked(const uint32_t gp_regs[6]);
 int limaStartPpLocked(const struct sc03e_mali_pp_submit *req, int need_l2_flush, int pp_reset_started);
 int limaWaitPpLocked(void);
 int limaDrainIdleLocked(void);
 void limaPublishDoneLocked(uint32_t seq);
 void limaEnsureWorkerLocked(void);
 int limaPpSoftResetParallel(unsigned n);
 int limaPpHardResetParallel(unsigned n);
 void limaPpSoftResetBegin(unsigned n);
 int limaPpSoftResetFinish(unsigned n);
 void limaRunBootDiag(void);
#endif
 static uint32_t read(void *,unsigned,unsigned);
 static void write(void *,unsigned,unsigned,uint32_t);
 static uint32_t busRead(void *,unsigned,unsigned);
 static void busWrite(void *,unsigned,unsigned,uint32_t);
 static int pmicRead(void *,unsigned,uint8_t *);
 static int pmicWrite(void *,unsigned,uint8_t);
 static void delay(void *,unsigned);
 static void barrier(void *);
 static void enter(void *);static void leave(void *);
 static int pmPowerOn(void *);
 static int pmStopBus(void *);
 static int pmPowerOff(void *);
 static int pmWaitInflight(void *,uint32_t);
 static uint64_t bridgeNowTicks(void *);
 static void bridgeYield(void *);
 static void tick(OSObject *,IOTimerEventSource *);
 void run(void);
 void initV2Locked(void);
 int findV2BoSlotLocked(uint32_t handle) const;
public:
 virtual bool init(void);
 virtual bool start(IOService *);
 virtual void free(void);
 virtual IOReturn newUserClient(task_t,void *,UInt32,OSDictionary *,IOUserClient **);
 IOReturn draw(const i9100_mali_request *,i9100_mali_reply *);
 bool isV2Enabled(void) const { return v2Enabled; }
 IOReturn handleV2BoOp(const i9100_mali_v2_bo_req_t *,i9100_mali_v2_bo_reply_t *);
 IOReturn handleV2Submit(const i9100_mali_v2_submit_req_t *,i9100_mali_v2_submit_reply_t *);
 IOReturn handleV2QueryFence(const i9100_mali_v2_query_fence_req_t *,i9100_mali_v2_query_fence_reply_t *);
 IOReturn handleV2BindScanout(const i9100_mali_v2_bind_scanout_req_t *,i9100_mali_v2_bind_scanout_reply_t *);
 IOReturn handleV2GlProbe(const i9100_mali_v2_gl_probe_req_t *,i9100_mali_v2_gl_probe_reply_t *);
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 IOReturn limaExternalMethod(void *uc, uint32_t selector, IOExternalMethodArguments *a);
 IOReturn limaClientMemory(void *uc, UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory);
 void limaClientClose(void *uc);
 unsigned limaFormatLiveDiag(char *out, unsigned cap);
 int limaDirectScanoutLookup(uint32_t surface_id, uint32_t *out_pa, uint32_t *out_stride, uint32_t *out_seq);
 void limaDirectScanoutInvalidate(uint32_t surface_id);
 void limaWaitSeqGlobal(uint32_t target_seq);
#endif
};
OSDefineMetaClassAndStructors(IOS7I9100Mali,IOService)
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
static IOS7I9100Mali *sc03e_lima_singleton = 0;
#endif
bool IOS7I9100Mali::init(void)
{
 if(!IOService::init())return false;
 bzero(device,sizeof(device));bzero(mapping,sizeof(mapping));bzero(regs,sizeof(regs));
 bzero(&pmic,sizeof(pmic));arena=0;loop=0;timer=0;usable=false;submissions=0;
 v2Enabled=false;v2Ready=false;v2PageTableArena=0;v2CmdArena=0;v2CmdArenaPa=0;v2NextGpuVa=0x02000000U;
 bzero(&v2Vm,sizeof(v2Vm));bzero(&v2BoTable,sizeof(v2BoTable));
 bzero(&v2Pm,sizeof(v2Pm));bzero(&v2Bridge,sizeof(v2Bridge));
 bzero(v2BoDescs,sizeof(v2BoDescs));bzero(v2BoHandles,sizeof(v2BoHandles));
 bzero(v2BoWidths,sizeof(v2BoWidths));bzero(v2BoHeights,sizeof(v2BoHeights));
 bzero(v2BoStrides,sizeof(v2BoStrides));bzero(v2BoPhys,sizeof(v2BoPhys));
 bzero(v2BoGpuVas,sizeof(v2BoGpuVas));bzero(v2BoSurfaceIds,sizeof(v2BoSurfaceIds));
 bzero(v2BoImported,sizeof(v2BoImported));
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 limaLock=IOLockAlloc();
 bzero(limaDirectFb,sizeof(limaDirectFb));
 bzero(limaZcSlots,sizeof(limaZcSlots));
 limaZcActive=0;limaZcLruClock=0;
 limaWorkDesc=0;limaWorkMap=0;limaStatusDesc=0;limaStatusMap=0;limaStatusVa=0;
 bzero(&limaEnv,sizeof(limaEnv));
 limaReady=false;limaWorkerStarted=false;limaLastErr=0;
 limaGpResetPending=0;limaPpNeedsHardReset=1;limaPpInFlight=0;limaPpInFlightN=0;limaPpInFlightT0=0;
 limaEnqSeq=0;limaPpCurSeq=0;limaPpDoneSeq=0;
 limaQHead=0;limaQTail=0;limaQBusy=0;limaQWaiters=0;limaIdleWaiters=0;limaSeqWaiters=0;
 bzero(limaQ,sizeof(limaQ));bzero(limaClients,sizeof(limaClients));
#endif
 submitLock=IOLockAlloc();return submitLock!=0;
}
uint32_t IOS7I9100Mali::read(void *cookie,unsigned region,unsigned offset)
{
 IOS7I9100Mali *s=(IOS7I9100Mali *)cookie;
 unsigned bytes=region==1?0x18000U:region==3?0x1000U:0x10000U;
 if(region>=4 || !s->regs[region] || (offset&3) || offset>=bytes)return 0xffffffffU;
 __asm__ volatile("dsb sy" ::: "memory");
 uint32_t value=*(volatile uint32_t *)(s->regs[region]+offset);
 __asm__ volatile("dsb sy" ::: "memory");return value;
}
void IOS7I9100Mali::write(void *cookie,unsigned region,unsigned offset,uint32_t value)
{
 IOS7I9100Mali *s=(IOS7I9100Mali *)cookie;
 unsigned bytes=region==1?0x18000U:region==3?0x1000U:0x10000U;
 if(region>=4 || !s->regs[region] || (offset&3) || offset>=bytes)return;
 *(volatile uint32_t *)(s->regs[region]+offset)=value;
 __asm__ volatile("dsb sy" ::: "memory");
}
uint32_t IOS7I9100Mali::busRead(void *c,unsigned r,unsigned o)
{return r==0?read(c,3,o):0xffffffffU;}
void IOS7I9100Mali::busWrite(void *c,unsigned r,unsigned o,uint32_t v)
{if(r==0)write(c,3,o,v);}
int IOS7I9100Mali::pmicRead(void *c,unsigned r,uint8_t *v)
{
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 return i9100_sc03e_max77686_read(&((IOS7I9100Mali *)c)->pmic,r,v);
#else
 return i9100_power_pmic_read(&((IOS7I9100Mali *)c)->pmic,r,v);
#endif
}
int IOS7I9100Mali::pmicWrite(void *c,unsigned r,uint8_t v)
{
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 return i9100_sc03e_max77686_write(&((IOS7I9100Mali *)c)->pmic,r,v);
#else
 return i9100_power_pmic_write(&((IOS7I9100Mali *)c)->pmic,r,v);
#endif
}
void IOS7I9100Mali::delay(void *,unsigned us){IODelay(us);}
void IOS7I9100Mali::barrier(void *){__asm__ volatile("dsb sy" ::: "memory");}
/* Cross-CPU exclusion for shared GPIO I2C PMIC bus (Power + Mali). */
extern "C" volatile uint32_t sc03e_pmic_bus_lock;
void IOS7I9100Mali::enter(void *)
{
 _disable_preemption();
 while(__sync_lock_test_and_set(&sc03e_pmic_bus_lock, 1U))
  __asm__ volatile("yield" ::: "memory");
}
void IOS7I9100Mali::leave(void *)
{
 __sync_lock_release(&sc03e_pmic_bus_lock);
 _enable_preemption();
}
int IOS7I9100Mali::pmPowerOn(void *){return I9100_MALI_PM_OK;}
int IOS7I9100Mali::pmStopBus(void *){return I9100_MALI_PM_OK;}
int IOS7I9100Mali::pmPowerOff(void *){return I9100_MALI_PM_OK;}
int IOS7I9100Mali::pmWaitInflight(void *,uint32_t){return I9100_MALI_PM_OK;}
uint64_t IOS7I9100Mali::bridgeNowTicks(void *)
{
 clock_sec_t secs=0; clock_usec_t usecs=0;
 clock_get_system_microtime(&secs,&usecs);
 return (uint64_t)secs*1000ULL+(uint64_t)((uint32_t)usecs/1000U);
}
void IOS7I9100Mali::bridgeYield(void *){IODelay(100);}
int IOS7I9100Mali::findV2BoSlotLocked(uint32_t handle) const
{
 if(!handle)return -1;
 for(unsigned i=0;i<I9100_MALI_MAX_BOS;i++){
  if(v2BoHandles[i]==handle && (v2BoDescs[i] || v2BoImported[i]))return (int)i;
 }
 return -1;
}
bool IOS7I9100Mali::start(IOService *provider)
{
 if(!IOService::start(provider))return false;
 boot_args *args=(boot_args *)PE_state.bootArgs;
 if(!args || args->machineType!=0xdc4U)return false;
 unsigned enabled=1;
 PE_parse_boot_argn("i9100gpu",&enabled,sizeof(enabled));
 unsigned v2=0;
 PE_parse_boot_argn("mali_v2",&v2,sizeof(v2));
 unsigned glShim=0;
 PE_parse_boot_argn("mali_gl_shim",&glShim,sizeof(glShim));
 v2Enabled=(v2==1U || glShim==1U);
 unsigned mali267=0;
 PE_parse_boot_argn("i9100mali267",&mali267,sizeof(mali267));
 i9100_mali_267_enabled=(mali267==1U)?1U:0U;
 setName("IOS7I9100Mali");
 setProperty("GPUModel","ARM Mali-400 MP4");
 setProperty("DriverStage","bounded userspace16x16 draws + boot4PP test; no iOS GL backend");
 setProperty("MaliV2Enabled",v2Enabled);
 setProperty("Mali267Enabled",i9100_mali_267_enabled!=0U);
 setProperty("UserABIV2",(unsigned long long)I9100_MALI_ABI_V2_VERSION,32);
 if(!enabled) { setProperty("SelfTestEnabled",false);registerService();return true; }
 i9100_mali_observation.phase=1;
 const uint32_t address[4]={0x13000000U,0x10030000U,0x10020000U,0x11400000U};
 const unsigned length[4]={0x10000U,0x18000U,0x10000U,0x1000U};
 for(unsigned n=0;n<4;n++) {
  device[n]=IOMemoryDescriptor::withPhysicalAddress(address[n],length[n],kIODirectionInOut);
  mapping[n]=device[n]?device[n]->map(kIOMapInhibitCache):0;
  if(!mapping[n] || !mapping[n]->getAddress()) { i9100_mali_observation.error=-1;return false; }
  regs[n]=(volatile uint8_t *)mapping[n]->getAddress();
 }
 pmic.cookie=this;pmic.read32=busRead;pmic.write32=busWrite;
 pmic.delay_us=delay;pmic.enter=enter;pmic.leave=leave;
 loop=IOWorkLoop::workLoop();timer=IOTimerEventSource::timerEventSource(this,tick);
 if(!loop || !timer || loop->addEventSource(timer)!=kIOReturnSuccess) {
  i9100_mali_observation.error=-1;return false;
 }
 setProperty("SelfTestEnabled",true);registerService();
 timer->setTimeoutMS(20);return true;
}
void IOS7I9100Mali::tick(OSObject *owner,IOTimerEventSource *)
{((IOS7I9100Mali *)owner)->run();}
void IOS7I9100Mali::run(void)
{
 IOLockLock(submitLock);
 /* NC attributes on all CPU aliases are set by the existing pmap/IOKit path.
  * No user mapping, scanout allocation, shader compiler or global cache trap. */
 arena=IOBufferMemoryDescriptor::withOptions(kIODirectionInOut|
        kIOMemoryPhysicallyContiguous|kIOMapInhibitCache,I9100_MALI_BYTES,4096);
 bool prepared=arena && arena->prepare(kIODirectionInOut)==kIOReturnSuccess;
 IOByteCount bytes=0;
 addr64_t pa=prepared?arena->getPhysicalSegment(0,&bytes):0;
 void *memory=arena?arena->getBytesNoCopy():0;
 int error=-1;
 if(memory && pa && pa<=0xffffffffULL && bytes>=I9100_MALI_BYTES) {
  bool nc=true;
  for(unsigned off=0;off<I9100_MALI_BYTES;off+=4096) {
   /* Explicitly set and verify Normal-NC CPU aliases. The named-memory entry
    * alone is not used as proof of DMA coherence on this port. */
   pmap_set_cache_attributes((ppnum_t)((pa+off)>>12),
       VM_MEM_COHERENT|VM_MEM_NOT_CACHEABLE|VM_MEM_GUARDED);
   vm_offset_t ptep=pmap_pte(kernel_pmap,(vm_offset_t)memory+off);
   unsigned value=ptep?*(volatile unsigned *)ptep:0;
   if(!(value&2U) || (value&0xfffff000U)!=(uint32_t)(pa+off) || (value&0x1ccU)!=0x40U)nc=false;
  }
  if(nc) {
   i9100_mali_io io;
   io.cookie=this;io.read=read;io.write=write;io.delay_us=delay;
   io.barrier=barrier;io.pmic_read=pmicRead;io.pmic_write=pmicWrite;
   error=i9100_mali_selftest(&io,(volatile uint32_t *)memory,(uint32_t)pa,
                            I9100_MALI_BYTES,&i9100_mali_observation);
  } else error=-16;
 }
 i9100_mali_observation.error=error;
 usable=error==0 && i9100_mali_observation.restore==1;
 setProperty("UserABI",(unsigned long long)I9100_MALI_USER_ABI,32);
 setProperty("UserFixedRenderReady",usable);
 setProperty("SelfTestResult",(unsigned long long)(uint32_t)error,32);
 setProperty("VerifiedPixels",(unsigned long long)i9100_mali_observation.pixels,32);
 setProperty("VerifiedVertices",(unsigned long long)i9100_mali_observation.vertices,32);
 setProperty("VerifiedTriangles",(unsigned long long)i9100_mali_observation.triangles,32);
 setProperty("VerifiedTexturePasses",(unsigned long long)i9100_mali_observation.textures,32);
 setProperty("VerifiedBlendPasses",(unsigned long long)i9100_mali_observation.blends,32);
 setProperty("RenderedPPMask",(unsigned long long)i9100_mali_observation.render_mask,32);
 setProperty("GPVersion",(unsigned long long)i9100_mali_observation.gp_version,32);
 setProperty("PPVersion",(unsigned long long)i9100_mali_observation.pp_version,32);
 setProperty("PPMask",(unsigned long long)i9100_mali_observation.pp_mask,32);
 setProperty("ClockMHz",(unsigned long long)i9100_mali_observation.clock_mhz,32);
 IOLog("I9100 Mali GPU31 phase=%u error=%d restore=%u clk=%uMHz GP=%08x PP=%08x cores=%x verified=%u/4096 guards=%u vertices=%u triangles=%u trial=%u textures=%u blends=%u rendered=%x\n",
  i9100_mali_observation.phase,error,i9100_mali_observation.restore,
  i9100_mali_observation.clock_mhz,
  i9100_mali_observation.gp_version,i9100_mali_observation.pp_version,
  i9100_mali_observation.pp_mask,i9100_mali_observation.pixels,i9100_mali_observation.guard,
  i9100_mali_observation.vertices,i9100_mali_observation.triangles,i9100_mali_observation.trial,
  i9100_mali_observation.textures,i9100_mali_observation.blends,i9100_mali_observation.render_mask);
 if(usable && v2Enabled)initV2Locked();
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 sc03e_lima_singleton=this;
 limaRunBootDiag();
#endif
 IOLockUnlock(submitLock);
}
#define V2_CMD_ARENA_VA     0x01000000U
#define V2_CMD_ARENA_BYTES  0x00080000U /* 512 KiB (128 pages) */
#define V2_OFF_CLEAR_RSW    0x00000U
#define V2_OFF_CLEAR_SHADER 0x00040U
#define V2_OFF_VS_UV_SHADER 0x00080U
#define V2_OFF_FS_TEX_SHADER 0x000C0U
#define V2_OFF_UNIF_ZERO    0x00100U
#define V2_OFF_ATTR_IN      0x00140U
#define V2_OFF_ATTR_OUT     0x00160U
#define V2_OFF_TEX_LIST     0x00200U
#define V2_OFF_TEX_DESCS    0x00400U
#define V2_OFF_QUAD_RSWS    0x00800U
#define V2_OFF_POS_IN       0x01000U
#define V2_OFF_UV_IN        0x01800U
#define V2_OFF_POS_OUT      0x02000U
#define V2_OFF_UV_OUT       0x02800U
#define V2_OFF_VS_CMD       0x03000U
#define V2_OFF_PLBU_CMD     0x03100U
#define V2_OFF_PP_STREAMS   0x04000U /* 64 KiB: up to 720x1200 4-PP Hilbert */
#define V2_OFF_GP_STREAM    0x14000U /* 16 KiB: up to 512 PLB ptrs */
#define V2_OFF_GP_HEAP      0x18000U /* 64 KiB */
#define V2_OFF_PP_STACK0    0x28000U /* 4 * 4 KiB = 16 KiB */
#define V2_OFF_PLB_BASE     0x2C000U /* 256 KiB: 512 * 512B */

void IOS7I9100Mali::initV2Locked(void)
{
 const unsigned kPtSlots=16U;
 const unsigned kArenaBytes=(1U+kPtSlots)*I9100_MALI_PAGE_SIZE;
 v2PageTableArena=IOBufferMemoryDescriptor::withOptions(
  kIODirectionInOut|kIOMemoryPhysicallyContiguous|kIOMapInhibitCache,
  kArenaBytes,I9100_MALI_PAGE_SIZE);
 if(!v2PageTableArena || v2PageTableArena->prepare(kIODirectionInOut)!=kIOReturnSuccess)return;
 IOByteCount bytes=0;
 addr64_t pa=v2PageTableArena->getPhysicalSegment(0,&bytes);
 uint8_t *base=(uint8_t *)v2PageTableArena->getBytesNoCopy();
 if(!base || !pa || pa>0xffffffffULL || bytes<kArenaBytes)return;
 for(unsigned off=0;off<kArenaBytes;off+=I9100_MALI_PAGE_SIZE){
  pmap_set_cache_attributes((ppnum_t)((pa+off)>>12),
   VM_MEM_COHERENT|VM_MEM_NOT_CACHEABLE|VM_MEM_GUARDED);
 }
 volatile uint32_t *ptCpus[16];
 uint32_t ptPas[16];
 for(unsigned i=0;i<kPtSlots;i++){
  ptCpus[i]=(volatile uint32_t *)(base+(1U+i)*I9100_MALI_PAGE_SIZE);
  ptPas[i]=(uint32_t)(pa+(1U+i)*I9100_MALI_PAGE_SIZE);
 }
 if(i9100_mali_vm_init(&v2Vm,(volatile uint32_t *)base,(uint32_t)pa,ptCpus,ptPas,kPtSlots)!=I9100_MALI_OK)return;
 v2CmdArena=IOBufferMemoryDescriptor::withOptions(
  kIODirectionInOut|kIOMemoryPhysicallyContiguous|kIOMapInhibitCache,
  V2_CMD_ARENA_BYTES,I9100_MALI_PAGE_SIZE);
 if(!v2CmdArena || v2CmdArena->prepare(kIODirectionInOut)!=kIOReturnSuccess)return;
 IOByteCount cmdBytes=0;
 addr64_t cmdPa=v2CmdArena->getPhysicalSegment(0,&cmdBytes);
 uint8_t *cmdBase=(uint8_t *)v2CmdArena->getBytesNoCopy();
 if(!cmdBase || !cmdPa || cmdPa>0xffffffffULL || cmdBytes<V2_CMD_ARENA_BYTES)return;
 bzero(cmdBase,V2_CMD_ARENA_BYTES);
 uint32_t cmdPageCount=V2_CMD_ARENA_BYTES/I9100_MALI_PAGE_SIZE;
 uint32_t *cmdPagePas=(uint32_t *)IOMalloc(cmdPageCount*sizeof(uint32_t));
 if(!cmdPagePas)return;
 for(uint32_t p=0;p<cmdPageCount;p++){
  uint32_t pPa=(uint32_t)(cmdPa+(uint64_t)p*I9100_MALI_PAGE_SIZE);
  pmap_set_cache_attributes((ppnum_t)(pPa>>12),VM_MEM_COHERENT|VM_MEM_NOT_CACHEABLE|VM_MEM_GUARDED);
  cmdPagePas[p]=pPa;
 }
 int mrc=i9100_mali_vm_map_pages(&v2Vm,V2_CMD_ARENA_VA,cmdPagePas,cmdPageCount,I9100_MALI_VM_RW_UNCACHED);
 IOFree(cmdPagePas,cmdPageCount*sizeof(uint32_t));
 if(mrc!=I9100_MALI_OK)return;
 v2CmdArenaPa=(uint32_t)cmdPa;
 /* Populate static shaders and clear RSW into v2CmdArena */
 static const uint32_t kClearShader[8]={0x00020425U,0x0000000cU,0x01e007cfU,0xb0000000U,0x000005f5U,0U,0U,0U};
 memcpy(cmdBase+V2_OFF_CLEAR_SHADER,kClearShader,sizeof(kClearShader));
 memcpy(cmdBase+V2_OFF_VS_UV_SHADER,gpu30_vs_uv,sizeof(gpu30_vs_uv));
 memcpy(cmdBase+V2_OFF_FS_TEX_SHADER,gpu30_fs_texture,sizeof(gpu30_fs_texture));
 (void)i9100_mali_pack_rsw_clear(V2_CMD_ARENA_VA+V2_OFF_CLEAR_SHADER,(uint32_t *)(cmdBase+V2_OFF_CLEAR_RSW));
 i9100_mali_bo_table_init(&v2BoTable);
 i9100_mali_pm_hw_ops_t pmOps={pmPowerOn,pmStopBus,pmPowerOff,pmWaitInflight};
 if(i9100_mali_pm_init(&v2Pm,&pmOps,this,I9100_MALI_PM_DEFAULT_IDLE_TIMEOUT_MS)!=I9100_MALI_PM_OK)return;
 unsigned bridgeReady=0U;
 if(ios7i9100_display_zc_enabled()){
  struct i9100_mali_bridge_config bcfg;
  bzero(&bcfg,sizeof(bcfg));
  bcfg.bo_table=&v2BoTable;
  bcfg.vm=&v2Vm;
  bcfg.cookie=this;
  bcfg.now_ticks=bridgeNowTicks;
  bcfg.ticks_per_ms=1ULL;
  bcfg.yield_cb=bridgeYield;
  bcfg.set_surface_zc=ios7i9100_display_set_surface_zc;
  bcfg.register_fence_hooks=ios7i9100_display_register_fence_hooks;
  if(i9100_mali_bridge_init(&v2Bridge,&bcfg)==I9100_MALI_BRIDGE_OK)bridgeReady=1U;
 }
 v2Ready=true;
 setProperty("MaliV2Ready",true);
 setProperty("MaliV2DisplayBridge",bridgeReady!=0U);
 IOLog("I9100 Mali v2 ready pt_slots=%u display_bridge=%u\n",kPtSlots,bridgeReady);
}
void IOS7I9100Mali::free(void)
{
 if(v2Bridge.initialized)i9100_mali_bridge_detach(&v2Bridge);
 if(!v2BoTable.quarantined && !i9100_mali_pm_is_quarantined(&v2Pm)){
  for(unsigned i=0;i<I9100_MALI_MAX_BOS;i++){
   if(v2BoDescs[i]){
    if(!v2BoImported[i])v2BoDescs[i]->complete(kIODirectionInOut);
    v2BoDescs[i]->release();
    v2BoDescs[i]=0;
   }
   v2BoImported[i]=false;v2BoHandles[i]=0;v2BoSurfaceIds[i]=0;
  }
  if(v2CmdArena){
   v2CmdArena->complete(kIODirectionInOut);
   v2CmdArena->release();
   v2CmdArena=0;
  }
  if(v2PageTableArena){
   v2PageTableArena->complete(kIODirectionInOut);
   v2PageTableArena->release();
   v2PageTableArena=0;
  }
 }
 if(timer) { timer->cancelTimeout();if(loop)loop->removeEventSource(timer);timer->release(); }
 if(loop)loop->release();
 if(submitLock)IOLockFree(submitLock);
 /* The isolated64KiB arena is deliberately retained for the boot lifetime.
  * A failed GPU reset/power transition must never turn into DMA-after-free. */
 for(unsigned n=0;n<4;n++) { if(mapping[n])mapping[n]->release();if(device[n])device[n]->release(); }
 IOService::free();
}
/* The userspace ABI contains values only, never a GPU VA/PA or command stream.
 * Serialize with boot tests and quarantine the retained arena after any error. */
IOReturn IOS7I9100Mali::draw(const i9100_mali_request *request,i9100_mali_reply *reply)
{
 if(!i9100_mali_request_valid(request) || !reply)return kIOReturnBadArgument;
 IOLockLock(submitLock);
 if(!usable){IOLockUnlock(submitLock);return kIOReturnNotReady;}
 bzero(reply,sizeof(*reply));reply->version=I9100_MALI_USER_ABI;
 IOByteCount bytes=0;addr64_t pa=arena->getPhysicalSegment(0,&bytes);
 if(!pa || pa>0xffffffffULL || bytes<I9100_MALI_BYTES){
  reply->error=-1;i9100_mali_user_error=-1;usable=false;
  setProperty("UserFixedRenderReady",false);IOLockUnlock(submitLock);return kIOReturnSuccess;
 }
 i9100_mali_status status;bzero(&status,sizeof(status));
 i9100_mali_io io={this,read,write,delay,barrier,pmicRead,pmicWrite};
 int error=i9100_mali_render_request(&io,(volatile uint32_t *)arena->getBytesNoCopy(),
  (uint32_t)pa,(unsigned)bytes,&status,request);
 if(!error && (status.restore!=1 || status.guard!=1 || status.pixels!=256))error=-19;
 reply->error=error;reply->restore=status.restore;reply->pixels=status.pixels;
 i9100_mali_user_error=error;
 if(!error && status.restore==1 && status.guard==1){
  volatile uint32_t *pixels=(volatile uint32_t *)arena->getBytesNoCopy()+0x8080/4;
  for(unsigned n=0;n<256;n++)reply->output[n]=pixels[n];
  i9100_mali_user_completed=++submissions;
  setProperty("UserCompletedSubmissions",(unsigned long long)submissions,32);
 }else{
  usable=false;setProperty("UserFixedRenderReady",false);
 }
 IOLockUnlock(submitLock);
 return kIOReturnSuccess; /* Device error is explicit in reply, not hidden. */
}
IOReturn IOS7I9100Mali::handleV2BoOp(const i9100_mali_v2_bo_req_t *req,i9100_mali_v2_bo_reply_t *rep)
{
 if(!req || !rep)return kIOReturnBadArgument;
 bzero(rep,sizeof(*rep));
 rep->version=I9100_MALI_ABI_V2_VERSION;
 uint64_t resolvedBytes=0;
 int vrc=i9100_mali_v2_validate_bo_req(req,&resolvedBytes);
 if(vrc!=I9100_MALI_V2_OK){rep->status=vrc;return kIOReturnSuccess;}
 IOLockLock(submitLock);
 if(!v2Ready){rep->status=I9100_MALI_V2_ERR_HW_FAIL;IOLockUnlock(submitLock);return kIOReturnSuccess;}
 if(v2BoTable.quarantined || i9100_mali_pm_is_quarantined(&v2Pm)){
  rep->status=I9100_MALI_V2_ERR_QUARANTINED;IOLockUnlock(submitLock);return kIOReturnSuccess;
 }
 if(req->op==I9100_MALI_BO_OP_CREATE){
  int slot=-1;
  for(unsigned i=0;i<I9100_MALI_MAX_BOS;i++){
   if(!v2BoHandles[i]){slot=(int)i;break;}
  }
  if(slot<0){rep->status=I9100_MALI_V2_ERR_TOO_LARGE;IOLockUnlock(submitLock);return kIOReturnSuccess;}
  uint32_t allocBytes=(uint32_t)((resolvedBytes+I9100_MALI_PAGE_SIZE-1U)&~(uint64_t)(I9100_MALI_PAGE_SIZE-1U));
  uint32_t pageCount=allocBytes/I9100_MALI_PAGE_SIZE;
  if(pageCount==0U || pageCount>4096U){rep->status=I9100_MALI_V2_ERR_TOO_LARGE;IOLockUnlock(submitLock);return kIOReturnSuccess;}
  IOBufferMemoryDescriptor *desc=IOBufferMemoryDescriptor::withOptions(
   kIODirectionInOut|kIOMemoryPhysicallyContiguous|kIOMapInhibitCache,allocBytes,I9100_MALI_PAGE_SIZE);
  if(!desc || desc->prepare(kIODirectionInOut)!=kIOReturnSuccess){
   if(desc)desc->release();
   rep->status=I9100_MALI_V2_ERR_HW_FAIL;IOLockUnlock(submitLock);return kIOReturnSuccess;
  }
  IOByteCount segLen=0;
  addr64_t pa=desc->getPhysicalSegment(0,&segLen);
  if(!pa || pa>0xffffffffULL || segLen<allocBytes){
   desc->complete(kIODirectionInOut);desc->release();
   rep->status=I9100_MALI_V2_ERR_HW_FAIL;IOLockUnlock(submitLock);return kIOReturnSuccess;
  }
  uint32_t *pagePas=(uint32_t *)IOMalloc(pageCount*sizeof(uint32_t));
  if(!pagePas){
   desc->complete(kIODirectionInOut);desc->release();
   rep->status=I9100_MALI_V2_ERR_HW_FAIL;IOLockUnlock(submitLock);return kIOReturnSuccess;
  }
  for(uint32_t p=0;p<pageCount;p++){
   uint32_t pagePa=(uint32_t)(pa+p*I9100_MALI_PAGE_SIZE);
   pmap_set_cache_attributes((ppnum_t)(pagePa>>12),VM_MEM_COHERENT|VM_MEM_NOT_CACHEABLE|VM_MEM_GUARDED);
   pagePas[p]=pagePa;
  }
  uint32_t gpuVa=v2NextGpuVa;
  uint32_t handle=0;
  int rc=i9100_mali_bo_register(&v2BoTable,&v2Vm,gpuVa,pagePas,pageCount,I9100_MALI_VM_RW_UNCACHED,&handle);
  IOFree(pagePas,pageCount*sizeof(uint32_t));
  if(rc!=I9100_MALI_OK){
   desc->complete(kIODirectionInOut);desc->release();
   rep->status=I9100_MALI_V2_ERR_HW_FAIL;IOLockUnlock(submitLock);return kIOReturnSuccess;
  }
  v2NextGpuVa=gpuVa+allocBytes+I9100_MALI_PAGE_SIZE;
  v2BoDescs[slot]=desc;v2BoHandles[slot]=handle;
  v2BoWidths[slot]=req->width;v2BoHeights[slot]=req->height;
  v2BoStrides[slot]=req->stride;v2BoPhys[slot]=(uint32_t)pa;v2BoGpuVas[slot]=gpuVa;
  v2BoSurfaceIds[slot]=0U;v2BoImported[slot]=false;
  rep->status=I9100_MALI_V2_OK;rep->bo_handle=handle;
  i9100_mali_gl_shim_diag.bo_create_ok++;
  rep->stride=req->stride;rep->size_bytes=allocBytes;
 }else if(req->op==I9100_MALI_BO_OP_IMPORT_IOSURFACE){
  /* Reuse already-imported IOSurface BO slot to avoid exhausting the 64-BO table
   * across double/triple-buffered frames. */
  for(unsigned i=0;i<I9100_MALI_MAX_BOS;i++){
   if(v2BoImported[i] && v2BoHandles[i] && v2BoSurfaceIds[i]==req->bo_handle &&
      v2BoWidths[i]==req->width && v2BoHeights[i]==req->height && v2BoStrides[i]==req->stride){
    i9100_mali_gl_shim_diag.import_ok++;
    rep->status=I9100_MALI_V2_OK;rep->bo_handle=v2BoHandles[i];
    rep->stride=v2BoStrides[i];rep->size_bytes=resolvedBytes;
    rep->reserved0=(uint64_t)v2BoPhys[i];
    IOLockUnlock(submitLock);
    return kIOReturnSuccess;
   }
  }
  int slot=-1;
  for(unsigned i=0;i<I9100_MALI_MAX_BOS;i++){
   if(!v2BoHandles[i]){slot=(int)i;break;}
  }
  if(slot<0){rep->status=I9100_MALI_V2_ERR_TOO_LARGE;i9100_mali_gl_shim_diag.bo_import_last_err=rep->status;IOLockUnlock(submitLock);return kIOReturnSuccess;}
  const uint32_t kMaxImportPages=4096U;
  uint32_t *pagePas=(uint32_t *)IOMalloc(kMaxImportPages*sizeof(uint32_t));
  if(!pagePas){rep->status=I9100_MALI_V2_ERR_HW_FAIL;i9100_mali_gl_shim_diag.bo_import_last_err=rep->status;IOLockUnlock(submitLock);return kIOReturnSuccess;}
  uint32_t pageCount=0,surfW=0,surfH=0,surfStride=0,surfBytes=0,physBase=0;
  void *retainedDesc=0;
  uint32_t markScanoutNc=(req->flags & I9100_MALI_BO_FLAG_IOSURFACE_SCANOUT)?1U:0U;
  int found=ios7i9100_display_lookup_surface_pages(req->bo_handle,markScanoutNc,
   pagePas,kMaxImportPages,&pageCount,&surfW,&surfH,&surfStride,&surfBytes,&physBase,&retainedDesc);
  if(!found || pageCount==0U){
   IOFree(pagePas,kMaxImportPages*sizeof(uint32_t));
   rep->status=I9100_MALI_V2_ERR_BAD_SURFACE_ID;i9100_mali_gl_shim_diag.bo_import_last_err=rep->status;IOLockUnlock(submitLock);return kIOReturnSuccess;
  }
  uint32_t allocBytes=pageCount*I9100_MALI_PAGE_SIZE;
  if(allocBytes<resolvedBytes){
   IOFree(pagePas,kMaxImportPages*sizeof(uint32_t));
   if(retainedDesc)((IOMemoryDescriptor *)retainedDesc)->release();
   rep->status=I9100_MALI_V2_ERR_BAD_SIZE;i9100_mali_gl_shim_diag.bo_import_last_err=rep->status;IOLockUnlock(submitLock);return kIOReturnSuccess;
  }
  uint32_t gpuVa=v2NextGpuVa;
  uint32_t handle=0;
  int rc=i9100_mali_bo_register(&v2BoTable,&v2Vm,gpuVa,pagePas,pageCount,I9100_MALI_VM_RW_UNCACHED,&handle);
  IOFree(pagePas,kMaxImportPages*sizeof(uint32_t));
  if(rc!=I9100_MALI_OK){
   if(retainedDesc)((IOMemoryDescriptor *)retainedDesc)->release();
   rep->status=I9100_MALI_V2_ERR_HW_FAIL;i9100_mali_gl_shim_diag.bo_import_last_err=rep->status;IOLockUnlock(submitLock);return kIOReturnSuccess;
  }
  v2NextGpuVa=gpuVa+allocBytes+I9100_MALI_PAGE_SIZE;
  v2BoDescs[slot]=(IOBufferMemoryDescriptor *)retainedDesc;
  v2BoHandles[slot]=handle;
  v2BoWidths[slot]=req->width;v2BoHeights[slot]=req->height;
  v2BoStrides[slot]=req->stride;v2BoPhys[slot]=physBase;v2BoGpuVas[slot]=gpuVa;
  v2BoSurfaceIds[slot]=req->bo_handle;v2BoImported[slot]=true;
  i9100_mali_gl_shim_diag.import_ok++;
  rep->status=I9100_MALI_V2_OK;rep->bo_handle=handle;
  rep->stride=req->stride;rep->size_bytes=allocBytes;
  rep->reserved0=(uint64_t)physBase;
 }else{
  int slot=findV2BoSlotLocked(req->bo_handle);
  if(slot<0){rep->status=I9100_MALI_V2_ERR_BAD_HANDLE;IOLockUnlock(submitLock);return kIOReturnSuccess;}
  int freedNow=0;
  int rc=i9100_mali_bo_release(&v2BoTable,&v2Vm,req->bo_handle,&freedNow);
  if(rc!=I9100_MALI_OK){rep->status=I9100_MALI_V2_ERR_BAD_HANDLE;IOLockUnlock(submitLock);return kIOReturnSuccess;}
  if(freedNow){
   if(v2BoDescs[slot]){
    if(!v2BoImported[slot])v2BoDescs[slot]->complete(kIODirectionInOut);
    v2BoDescs[slot]->release();
    v2BoDescs[slot]=0;
   }
   v2BoHandles[slot]=0;v2BoWidths[slot]=0;v2BoHeights[slot]=0;
   v2BoStrides[slot]=0;v2BoPhys[slot]=0;v2BoGpuVas[slot]=0;
   v2BoSurfaceIds[slot]=0;v2BoImported[slot]=false;
  }
  rep->status=I9100_MALI_V2_OK;rep->bo_handle=req->bo_handle;
 }
 IOLockUnlock(submitLock);
 return kIOReturnSuccess;
}
IOReturn IOS7I9100Mali::handleV2Submit(const i9100_mali_v2_submit_req_t *req,i9100_mali_v2_submit_reply_t *rep)
{
 if(!req || !rep)return kIOReturnBadArgument;
 bzero(rep,sizeof(*rep));
 rep->version=I9100_MALI_ABI_V2_VERSION;
 int vrc=i9100_mali_v2_validate_submit_req(req);
 if(vrc!=I9100_MALI_V2_OK){rep->status=vrc;i9100_mali_gl_shim_diag.submit_last_err=vrc;return kIOReturnSuccess;}
 IOLockLock(submitLock);
 if(!v2Ready){rep->status=I9100_MALI_V2_ERR_HW_FAIL;i9100_mali_gl_shim_diag.submit_last_err=rep->status;IOLockUnlock(submitLock);return kIOReturnSuccess;}
 uint64_t nowMs=bridgeNowTicks(this);
 int pmrc=i9100_mali_pm_acquire_job(&v2Pm,nowMs);
 if(pmrc!=I9100_MALI_PM_OK){
  rep->status=(pmrc==I9100_MALI_PM_ERR_QUARANTINED)?I9100_MALI_V2_ERR_QUARANTINED:I9100_MALI_V2_ERR_SUSPENDED;
  rep->pm_state=(uint32_t)i9100_mali_pm_get_state(&v2Pm);
  IOLockUnlock(submitLock);return kIOReturnSuccess;
 }
 int dstSlot=findV2BoSlotLocked(req->dst_bo_handle);
 if(dstSlot<0){
  i9100_mali_pm_release_job(&v2Pm,nowMs);
  rep->status=I9100_MALI_V2_ERR_BAD_HANDLE;
  rep->pm_state=(uint32_t)i9100_mali_pm_get_state(&v2Pm);
  IOLockUnlock(submitLock);return kIOReturnSuccess;
 }
 struct i9100_mali_fb_info fb;
 if(i9100_mali_calc_fb_info(v2BoWidths[dstSlot],v2BoHeights[dstSlot],v2BoStrides[dstSlot],
                            I9100_MALI_PLB_MAX_BLK,&fb)!=I9100_MALI_OK){
  i9100_mali_pm_release_job(&v2Pm,nowMs);
  rep->status=I9100_MALI_V2_ERR_BAD_DIM;
  rep->pm_state=(uint32_t)i9100_mali_pm_get_state(&v2Pm);
  IOLockUnlock(submitLock);return kIOReturnSuccess;
 }
 uint32_t jobHandles[I9100_MALI_MAX_JOB_BOS];
 uint32_t jobCount=0;
 jobHandles[jobCount++]=req->dst_bo_handle;
 for(uint32_t i=0;i<req->quad_count;i++){
  int s=findV2BoSlotLocked(req->quads[i].src_bo_handle);
  if(s<0){
   i9100_mali_pm_release_job(&v2Pm,nowMs);
   rep->status=I9100_MALI_V2_ERR_BAD_HANDLE;
   rep->pm_state=(uint32_t)i9100_mali_pm_get_state(&v2Pm);
   IOLockUnlock(submitLock);return kIOReturnSuccess;
  }
  if(jobCount<I9100_MALI_MAX_JOB_BOS)jobHandles[jobCount++]=req->quads[i].src_bo_handle;
 }
 if(!v2CmdArena || !v2CmdArena->getBytesNoCopy()){
  i9100_mali_pm_release_job(&v2Pm,nowMs);
  rep->status=I9100_MALI_V2_ERR_HW_FAIL;
  rep->pm_state=(uint32_t)i9100_mali_pm_get_state(&v2Pm);
  IOLockUnlock(submitLock);return kIOReturnSuccess;
 }
 uint8_t *cmdBase=(uint8_t *)v2CmdArena->getBytesNoCopy();
 /* Build GP PLB pointer table & 4-PP Hilbert tile streams */
 uint32_t *gpStream=(uint32_t *)(cmdBase+V2_OFF_GP_STREAM);
 for(uint32_t b=0;b<fb.block_num;b++)
  gpStream[b]=V2_CMD_ARENA_VA+V2_OFF_PLB_BASE+b*I9100_MALI_PLB_BLK_SIZE;
 bzero(cmdBase+V2_OFF_PLB_BASE,fb.plb_bytes);
 uint32_t ppOffsets[I9100_MALI_MAX_PP]={0};
 uint32_t ppWords[I9100_MALI_MAX_PP]={0};
 if(i9100_mali_build_pp_streams(&fb,I9100_MALI_MAX_PP,V2_CMD_ARENA_VA+V2_OFF_PLB_BASE,
                                (uint32_t *)(cmdBase+V2_OFF_PP_STREAMS),0x10000U,
                                ppOffsets,ppWords)!=I9100_MALI_OK){
  i9100_mali_pm_release_job(&v2Pm,nowMs);
  rep->status=I9100_MALI_V2_ERR_TOO_LARGE;
  rep->pm_state=(uint32_t)i9100_mali_pm_get_state(&v2Pm);
  IOLockUnlock(submitLock);return kIOReturnSuccess;
 }
 uint32_t *plbuCmd=(uint32_t *)(cmdBase+V2_OFF_PLBU_CMD);
 uint32_t plbuHeadWords=0;
 if(i9100_mali_build_plbu_head(&fb,V2_CMD_ARENA_VA+V2_OFF_GP_STREAM,
                               plbuCmd,16U,&plbuHeadWords)!=I9100_MALI_OK){
  i9100_mali_pm_release_job(&v2Pm,nowMs);
  rep->status=I9100_MALI_V2_ERR_HW_FAIL;
  rep->pm_state=(uint32_t)i9100_mali_pm_get_state(&v2Pm);
  IOLockUnlock(submitLock);return kIOReturnSuccess;
 }
 uint32_t vsCmdWords=0U;
 uint32_t plbuTotalWords=plbuHeadWords;
 if(req->quad_count>0U){
  struct i9100_mali_quad_desc qds[I9100_MALI_V2_MAX_QUADS];
  bzero(qds,sizeof(qds));
  for(uint32_t i=0;i<req->quad_count;i++){
   int s=findV2BoSlotLocked(req->quads[i].src_bo_handle);
   struct i9100_mali_tex_params tp;
   tp.width=v2BoWidths[s];tp.height=v2BoHeights[s];tp.stride=v2BoStrides[s];
   tp.texel_va=v2BoGpuVas[s];tp.filter=I9100_MALI_TEX_FILTER_NEAREST;
   tp.unnorm_coords=0;tp.wrap_s=I9100_MALI_TEX_WRAP_CLAMP_TO_EDGE;tp.wrap_t=I9100_MALI_TEX_WRAP_CLAMP_TO_EDGE;
   uint32_t *texDesc=(uint32_t *)(cmdBase+V2_OFF_TEX_DESCS+i*64U);
   uint32_t *texList=(uint32_t *)(cmdBase+V2_OFF_TEX_LIST+i*4U);
   uint32_t *rsw=(uint32_t *)(cmdBase+V2_OFF_QUAD_RSWS+i*64U);
   if(i9100_mali_pack_tex_desc_bgra8888(&tp,texDesc)!=I9100_MALI_QUAD_OK){
    i9100_mali_pm_release_job(&v2Pm,nowMs);
    rep->status=I9100_MALI_V2_ERR_BAD_STRIDE;
    rep->pm_state=(uint32_t)i9100_mali_pm_get_state(&v2Pm);
    IOLockUnlock(submitLock);return kIOReturnSuccess;
   }
   *texList=V2_CMD_ARENA_VA+V2_OFF_TEX_DESCS+i*64U;
   (void)i9100_mali_pack_rsw_quad(V2_CMD_ARENA_VA+V2_OFF_FS_TEX_SHADER,
                                  V2_CMD_ARENA_VA+V2_OFF_TEX_LIST+i*4U,
                                  V2_CMD_ARENA_VA+V2_OFF_UV_OUT,
                                  req->quads[i].blend_mode!=I9100_MALI_BLEND_SRC_COPY?1U:0U,rsw);
   union{float f;uint32_t u;}cx,cy,cw,ch,cu0,cv0,cu1,cv1;
   cx.u=u32_to_f32_bits(req->quads[i].dst_rect.x);cy.u=u32_to_f32_bits(req->quads[i].dst_rect.y);
   cw.u=u32_to_f32_bits(req->quads[i].dst_rect.w);ch.u=u32_to_f32_bits(req->quads[i].dst_rect.h);
   cu0.u=u32_to_f32_bits(req->quads[i].src_rect.x);cv0.u=u32_to_f32_bits(req->quads[i].src_rect.y);
   cu1.u=u32_to_f32_bits(req->quads[i].src_rect.x+req->quads[i].src_rect.w);
   cv1.u=u32_to_f32_bits(req->quads[i].src_rect.y+req->quads[i].src_rect.h);
   qds[i].dst_x=cx.f;qds[i].dst_y=cy.f;qds[i].dst_w=cw.f;qds[i].dst_h=ch.f;
   qds[i].u0=cu0.f;qds[i].v0=cv0.f;qds[i].u1=cu1.f;qds[i].v1=cv1.f;
   qds[i].tex_width=v2BoWidths[s];qds[i].tex_height=v2BoHeights[s];
   qds[i].uv_in_pixels=1U;
   qds[i].rsw_va=V2_CMD_ARENA_VA+V2_OFF_QUAD_RSWS+i*64U;
   if(req->flags & I9100_MALI_BATCH_FLAG_SCISSOR){
    qds[i].has_scissor=1U;
    qds[i].scissor_minx=req->scissor.x;qds[i].scissor_miny=req->scissor.y;
    qds[i].scissor_maxx=req->scissor.x+req->scissor.w;
    qds[i].scissor_maxy=req->scissor.y+req->scissor.h;
   }
  }
  struct i9100_mali_quad_batch_addrs addrs={
   V2_CMD_ARENA_VA+V2_OFF_UNIF_ZERO,V2_CMD_ARENA_VA+V2_OFF_VS_UV_SHADER,
   V2_CMD_ARENA_VA+V2_OFF_POS_IN,V2_CMD_ARENA_VA+V2_OFF_UV_IN,
   V2_CMD_ARENA_VA+V2_OFF_POS_OUT,V2_CMD_ARENA_VA+V2_OFF_UV_OUT,
   V2_CMD_ARENA_VA+V2_OFF_ATTR_IN,V2_CMD_ARENA_VA+V2_OFF_ATTR_OUT
  };
  struct i9100_mali_quad_batch_out qout;
  bzero(&qout,sizeof(qout));
  qout.pos_in=(float *)(cmdBase+V2_OFF_POS_IN);qout.pos_in_cap=I9100_MALI_V2_MAX_QUADS*24U;
  qout.uv_in=(float *)(cmdBase+V2_OFF_UV_IN);qout.uv_in_cap=I9100_MALI_V2_MAX_QUADS*24U;
  qout.attr_in=(uint32_t *)(cmdBase+V2_OFF_ATTR_IN);
  qout.attr_out=(uint32_t *)(cmdBase+V2_OFF_ATTR_OUT);
  qout.vs_cmd=(uint32_t *)(cmdBase+V2_OFF_VS_CMD);qout.vs_cmd_cap=64U;
  qout.plbu_cmd=plbuCmd+plbuHeadWords;qout.plbu_cmd_cap=900U;
  if(i9100_mali_emit_quad_batch(fb.width,fb.height,qds,req->quad_count,&addrs,&qout)!=I9100_MALI_QUAD_OK){
   i9100_mali_pm_release_job(&v2Pm,nowMs);
   rep->status=I9100_MALI_V2_ERR_BAD_RECT;
   rep->pm_state=(uint32_t)i9100_mali_pm_get_state(&v2Pm);
   IOLockUnlock(submitLock);return kIOReturnSuccess;
  }
  vsCmdWords=qout.vs_cmd_words;
  plbuTotalWords=plbuHeadWords+qout.plbu_cmd_words;
 }else{
  plbuCmd[plbuTotalWords++]=0U;
  plbuCmd[plbuTotalWords++]=0x50000000U;
 }
 uint64_t fenceSeq=0;
 int rc=i9100_mali_job_begin(&v2BoTable,jobHandles,jobCount,&fenceSeq);
 if(rc!=I9100_MALI_OK){
  i9100_mali_pm_release_job(&v2Pm,nowMs);
  rep->status=I9100_MALI_V2_ERR_HW_FAIL;
  rep->pm_state=(uint32_t)i9100_mali_pm_get_state(&v2Pm);
  IOLockUnlock(submitLock);return kIOReturnSuccess;
 }
 struct i9100_mali_v2_exec_params ep;
 bzero(&ep,sizeof(ep));
 ep.pd_pa=v2Vm.pd_pa;
 ep.has_vs=(req->quad_count>0U)?1U:0U;
 ep.vs_start_va=V2_CMD_ARENA_VA+V2_OFF_VS_CMD;
 ep.vs_end_va=ep.vs_start_va+vsCmdWords*4U;
 ep.plbu_start_va=V2_CMD_ARENA_VA+V2_OFF_PLBU_CMD;
 ep.plbu_end_va=ep.plbu_start_va+plbuTotalWords*4U;
 ep.heap_start_va=V2_CMD_ARENA_VA+V2_OFF_GP_HEAP;
 ep.heap_end_va=ep.heap_start_va+0x10000U;
 for(unsigned c=0;c<I9100_MALI_MAX_PP;c++){
  ep.pp_stream_va[c]=V2_CMD_ARENA_VA+V2_OFF_PP_STREAMS+ppOffsets[c];
  ep.pp_stack_va[c]=V2_CMD_ARENA_VA+V2_OFF_PP_STACK0+c*I9100_MALI_PAGE_SIZE;
 }
 ep.clear_rsw_va=V2_CMD_ARENA_VA+V2_OFF_CLEAR_RSW;
 ep.pp_stack_size=I9100_MALI_PAGE_SIZE;
 ep.clear_bgra=(req->flags & I9100_MALI_BATCH_FLAG_CLEAR)?req->clear_bgra:0xFF000000U;
 ep.target_va=v2BoGpuVas[dstSlot];
 ep.use_267_mhz=i9100_mali_267_enabled;
 ep.fb=fb;
 i9100_mali_io io={this,read,write,delay,barrier,pmicRead,pmicWrite};
 struct i9100_mali_v2_exec_result eres;
 int hwErr=i9100_mali_v2_exec_4pp(&io,&ep,&eres);
 if(eres.gp_irq)i9100_mali_observation.gp_irq++;
 if(eres.pp_done_mask)i9100_mali_observation.pp_irq++;
 if(eres.mmu_fault_mask)i9100_mali_observation.mmu_fault|=eres.mmu_fault_mask;
 uint32_t freedCount=0;
 (void)i9100_mali_job_complete(&v2BoTable,&v2Vm,fenceSeq,eres.stop_bus_failed?1:0,&freedCount);
 i9100_mali_pm_release_job(&v2Pm,nowMs);
 if(hwErr==I9100_MALI_OK){
  i9100_mali_gl_shim_diag.submit_ok++;
  i9100_mali_user_completed=++submissions;
  rep->status=I9100_MALI_V2_OK;
  rep->fence_seq=fenceSeq;
 }else{
  i9100_mali_user_error=hwErr;
  rep->status=eres.stop_bus_failed?I9100_MALI_V2_ERR_QUARANTINED:
              (hwErr==-11 || hwErr==-12)?I9100_MALI_V2_ERR_TIMEOUT:I9100_MALI_V2_ERR_HW_FAIL;
  i9100_mali_gl_shim_diag.submit_last_err=rep->status;
  rep->fence_seq=0ULL;
 }
 rep->pm_state=(uint32_t)i9100_mali_pm_get_state(&v2Pm);
 IOLockUnlock(submitLock);
 return kIOReturnSuccess;
}
IOReturn IOS7I9100Mali::handleV2QueryFence(const i9100_mali_v2_query_fence_req_t *req,i9100_mali_v2_query_fence_reply_t *rep)
{
 if(!req || !rep)return kIOReturnBadArgument;
 bzero(rep,sizeof(*rep));
 rep->version=I9100_MALI_ABI_V2_VERSION;
 int vrc=i9100_mali_v2_validate_query_fence_req(req);
 if(vrc!=I9100_MALI_V2_OK){rep->status=vrc;return kIOReturnSuccess;}
 IOLockLock(submitLock);
 rep->status=I9100_MALI_V2_OK;
 rep->completed_fence=v2BoTable.completed_fence;
 rep->signaled=(req->fence_seq<=v2BoTable.completed_fence)?1U:0U;
 rep->pm_state=(uint32_t)i9100_mali_pm_get_state(&v2Pm);
 rep->quarantined=(v2BoTable.quarantined || i9100_mali_pm_is_quarantined(&v2Pm))?1U:0U;
 rep->error_count=v2Pm.error_count;
 IOLockUnlock(submitLock);
 return kIOReturnSuccess;
}
IOReturn IOS7I9100Mali::handleV2BindScanout(const i9100_mali_v2_bind_scanout_req_t *req,
                                            i9100_mali_v2_bind_scanout_reply_t *rep)
{
 if(!req || !rep)return kIOReturnBadArgument;
 bzero(rep,sizeof(*rep));
 rep->version=I9100_MALI_ABI_V2_VERSION;
 int vrc=i9100_mali_v2_validate_bind_scanout_req(req);
 if(vrc!=I9100_MALI_V2_OK){rep->status=vrc;i9100_mali_gl_shim_diag.bind_last_err=vrc;return kIOReturnSuccess;}
 IOLockLock(submitLock);
 if(!v2Ready || !v2Bridge.initialized){
  rep->status=I9100_MALI_V2_ERR_HW_FAIL;
  i9100_mali_gl_shim_diag.bind_last_err=rep->status;
  IOLockUnlock(submitLock);return kIOReturnSuccess;
 }
 int dstSlot=findV2BoSlotLocked(req->dst_bo_handle);
 if(dstSlot<0){
  rep->status=I9100_MALI_V2_ERR_BAD_HANDLE;
  i9100_mali_gl_shim_diag.bind_last_err=rep->status;
  IOLockUnlock(submitLock);return kIOReturnSuccess;
 }
 uint32_t phys=v2BoPhys[dstSlot];
 uint32_t isNc=(req->flags & I9100_MALI_BIND_SCANOUT_FLAG_NONCACHEABLE)?1U:0U;
 int brc=i9100_mali_bridge_bind_scanout(&v2Bridge,req->surface_id,req->dst_bo_handle,
                                        phys,req->acquire_fence,req->acquire_fence,isNc);
 if(brc==I9100_MALI_BRIDGE_OK){
  i9100_mali_gl_shim_diag.bind_ok++;
  rep->status=I9100_MALI_V2_OK;
  rep->bound_phys=(uint64_t)phys;
 }else if(brc==I9100_MALI_BRIDGE_ERR_QUARANTINED){
  rep->status=I9100_MALI_V2_ERR_QUARANTINED;
 }else if(brc==I9100_MALI_BRIDGE_ERR_NOT_FOUND){
  rep->status=I9100_MALI_V2_ERR_BAD_HANDLE;
 }else{
  rep->status=I9100_MALI_V2_ERR_HW_FAIL;
 }
 if(rep->status!=I9100_MALI_V2_OK)i9100_mali_gl_shim_diag.bind_last_err=rep->status;
 IOLockUnlock(submitLock);
 return kIOReturnSuccess;
}
IOReturn IOS7I9100Mali::handleV2GlProbe(const i9100_mali_v2_gl_probe_req_t *req,
                                        i9100_mali_v2_gl_probe_reply_t *rep)
{
 if(!req || !rep)return kIOReturnBadArgument;
 bzero(rep,sizeof(*rep));
 rep->version=I9100_MALI_ABI_V2_VERSION;
 if(req->version!=I9100_MALI_ABI_V2_VERSION){
  rep->status=I9100_MALI_V2_ERR_BAD_VERSION;
  return kIOReturnSuccess;
 }
 i9100_mali_gl_shim_diag.probe_calls++;
 i9100_mali_gl_shim_diag.probe_flags |= req->flags;
 if(req->create_dev_hits>i9100_mali_gl_shim_diag.probe_create_dev)i9100_mali_gl_shim_diag.probe_create_dev=req->create_dev_hits;
 if(req->create_ctx_hits>i9100_mali_gl_shim_diag.probe_create_ctx)i9100_mali_gl_shim_diag.probe_create_ctx=req->create_ctx_hits;
 if(req->load_tex_hits>i9100_mali_gl_shim_diag.probe_load_tex)i9100_mali_gl_shim_diag.probe_load_tex=req->load_tex_hits;
 if(req->load_fb_hits>i9100_mali_gl_shim_diag.probe_load_fb)i9100_mali_gl_shim_diag.probe_load_fb=req->load_fb_hits;
 if(req->set_int_707_hits>i9100_mali_gl_shim_diag.probe_set_int_707)i9100_mali_gl_shim_diag.probe_set_int_707=req->set_int_707_hits;
 if(req->set_int_910_hits>i9100_mali_gl_shim_diag.probe_set_int_910)i9100_mali_gl_shim_diag.probe_set_int_910=req->set_int_910_hits;
 if(req->flush_hits>i9100_mali_gl_shim_diag.probe_flush)i9100_mali_gl_shim_diag.probe_flush=req->flush_hits;
 if(req->draw_hits>i9100_mali_gl_shim_diag.probe_draw)i9100_mali_gl_shim_diag.probe_draw=req->draw_hits;
 if(req->last_set_int_pname)i9100_mali_gl_shim_diag.probe_last_pname=req->last_set_int_pname;
 if(req->last_surf_id)i9100_mali_gl_shim_diag.probe_last_surf_id=req->last_surf_id;
 i9100_mali_gl_shim_diag.probe_open_kr=req->open_kr;
 if(req->first_unknown_get_int_pname && !i9100_mali_gl_shim_diag.probe_get_int_unknown_pname){
  i9100_mali_gl_shim_diag.probe_get_int_unknown_pname=req->first_unknown_get_int_pname;
  i9100_mali_gl_shim_diag.probe_get_int_fail_rc=req->get_int_fail_rc;
 }
 rep->status=I9100_MALI_V2_OK;
 rep->probe_calls=i9100_mali_gl_shim_diag.probe_calls;
 return kIOReturnSuccess;
}
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
static char sc03e_lima_diag_buf[256] = "LIMA pending\n";
static unsigned sc03e_lima_diag_len = 13;

unsigned IOS7I9100Mali::limaFormatLiveDiag(char *out, unsigned cap)
{
 unsigned cl=0;
 for(unsigned i=0;i<SC03E_MALI_MAX_CLIENTS;i++)
  if(limaClients[i].uc)cl++;
 int m=snprintf(out,cap,
  "LIVE open=%u/%u cl=%u enq=%u done=%u infl=%u q=%u/%u err=%d last=%08x gp=%u/%uus pp=%u/%uus zc=%u/%u/%u\n",
  (unsigned)i9100_mali_gl_shim_diag.uc_open_ok,
  (unsigned)i9100_mali_gl_shim_diag.uc_open_fail,
  cl,(unsigned)limaEnqSeq,(unsigned)limaPpDoneSeq,
  (unsigned)limaPpInFlight,(unsigned)limaQHead,(unsigned)limaQTail,
  limaLastErr,sc03e_mali_last_status,
  (unsigned)sc03e_mali_perf[1],(unsigned)sc03e_mali_perf[3],
  (unsigned)sc03e_mali_perf[2],(unsigned)sc03e_mali_perf[4],
  (unsigned)sc03e_mali_perf[5],(unsigned)sc03e_mali_perf[6],(unsigned)sc03e_mali_perf[7]);
 int n=(m>0 && (unsigned)m<cap)?m:(m>0?(int)cap-1:0);
 if((unsigned)n+128U<cap){
  int m2=snprintf(out+n,cap-(unsigned)n,
   "PROF npp=%u/%u/%u/%u rst=%uus l2=%uus gt2=%u gt5=%u max=%uus gpp=%u ppo=%u\n",
   (unsigned)sc03e_mali_prof[0],(unsigned)sc03e_mali_prof[1],
   (unsigned)sc03e_mali_prof[2],(unsigned)sc03e_mali_prof[3],
   (unsigned)sc03e_mali_prof[4],(unsigned)sc03e_mali_prof[5],
   (unsigned)sc03e_mali_prof[6],(unsigned)sc03e_mali_prof[7],
   (unsigned)sc03e_mali_prof[8],(unsigned)sc03e_mali_prof[9],
   (unsigned)sc03e_mali_prof[10]);
  if(m2>0)n+=((unsigned)m2<cap-(unsigned)n)?m2:(int)(cap-(unsigned)n-1U);
 }
 {
  uint32_t gcnt=sc03e_mali_gt2_idx<6U?sc03e_mali_gt2_idx:6U;
  for(uint32_t i=0;i<gcnt && (unsigned)n+64U<cap;i++){
   uint32_t k=(sc03e_mali_gt2_idx-gcnt+i)%6U;
   int m3=snprintf(out+n,cap-(unsigned)n,"  GT2 dt=%u pa=%08x f=%08x p=%u rsw=%08x\n",
    sc03e_mali_gt2[k].dt,sc03e_mali_gt2[k].wb1,sc03e_mali_gt2[k].wb2,
    sc03e_mali_gt2[k].wb4,sc03e_mali_gt2[k].f1);
   if(m3>0)n+=((unsigned)m3<cap-(unsigned)n)?m3:(int)(cap-(unsigned)n-1U);
  }
 }
 return (unsigned)n;
}

extern "C" unsigned sc03e_lima_run_diag(char *out, unsigned cap)
{
 if(!out || !cap)return 0;
 unsigned n=sc03e_lima_diag_len;
 if(n>=cap)n=cap-1;
 memcpy(out,sc03e_lima_diag_buf,n);
 if(sc03e_lima_singleton && n+1<cap)
  n+=sc03e_lima_singleton->limaFormatLiveDiag(out+n,cap-n);
 out[n]='\0';
 return n;
}

int IOS7I9100Mali::limaDirectScanoutLookup(uint32_t surface_id, uint32_t *out_pa,
                                           uint32_t *out_stride, uint32_t *out_seq)
{
 if(!surface_id || !limaLock || !limaReady)return 0;
 int found=0;
 IOLockLock(limaLock);
 for(unsigned i=0;i<SC03E_LIMA_DIRECT_FB_SLOTS;i++){
  if(limaDirectFb[i].surface_id==surface_id && limaDirectFb[i].pa){
   if(out_pa)*out_pa=limaDirectFb[i].pa;
   if(out_stride)*out_stride=limaDirectFb[i].stride;
   if(out_seq)*out_seq=limaDirectFb[i].seq;
   limaDirectFb[i].last_used=++limaDirectFbUseSeq;
   found=1;break;
  }
 }
 IOLockUnlock(limaLock);
 return found;
}

void IOS7I9100Mali::limaDirectScanoutInvalidate(uint32_t surface_id)
{
 if(!surface_id || !limaLock)return;
 IOLockLock(limaLock);
 for(unsigned i=0;i<SC03E_LIMA_DIRECT_FB_SLOTS;i++){
  if(limaDirectFb[i].surface_id==surface_id){
   limaDirectFb[i].surface_id=0;limaDirectFb[i].pa=0;
   limaDirectFb[i].stride=0;limaDirectFb[i].seq=0;
   limaDirectFb[i].last_used=0;
  }
 }
 IOLockUnlock(limaLock);
}

void IOS7I9100Mali::limaWaitSeqGlobal(uint32_t target_seq)
{
 if(!target_seq || !limaLock || !limaReady)return;
 if((int32_t)(limaPpDoneSeq-target_seq)>=0){__asm__ volatile("dmb ish" ::: "memory");return;}
 IOLockLock(limaLock);
 while((int32_t)(limaPpDoneSeq-target_seq)<0){
  if(!limaQBusy && limaQHead==limaQTail && !limaPpInFlight)break;
  limaSeqWaiters=1;IOLockSleep(limaLock,(void *)&limaPpDoneSeq,THREAD_UNINT);
 }
 IOLockUnlock(limaLock);
 __asm__ volatile("dmb ish" ::: "memory");
}

extern "C" int sc03e_direct_scanout_lookup(uint32_t surface_id, uint32_t *out_pa,
                                           uint32_t *out_stride, uint32_t *out_seq)
{
 return sc03e_lima_singleton ? sc03e_lima_singleton->limaDirectScanoutLookup(surface_id,out_pa,out_stride,out_seq) : 0;
}
extern "C" void sc03e_direct_scanout_invalidate(uint32_t surface_id)
{
 if(sc03e_lima_singleton)sc03e_lima_singleton->limaDirectScanoutInvalidate(surface_id);
}
extern "C" void sc03e_lima_wait_seq_global(uint32_t target_seq)
{
 if(sc03e_lima_singleton)sc03e_lima_singleton->limaWaitSeqGlobal(target_seq);
}
extern "C" int sc03e_direct_scanout_readback_pa(uint32_t direct_pa, void *dst_va, uint32_t dst_bytes)
{
 if(!direct_pa || !dst_va || !dst_bytes)return 0;
 if((direct_pa & 0xfffU)!=0U)return 0;
 if(direct_pa<SC03E_MALI_POOL_BASE_PA || (uint64_t)direct_pa+dst_bytes>SC03E_MALI_POOL_END_PA)return 0;
 IOMemoryDescriptor *md=IOMemoryDescriptor::withPhysicalAddress((IOPhysicalAddress)direct_pa,(IOByteCount)dst_bytes,kIODirectionIn);
 if(!md)return 0;
 IOMemoryMap *mm=md->createMappingInTask(kernel_task,0,kIOMapAnywhere|kIOMapWriteCombineCache);
 if(!mm){md->release();return 0;}
 const void *src=(const void *)mm->getAddress();
 int ok=0;
 if(src){
  __asm__ volatile("dmb ish" ::: "memory");
  memcpy(dst_va,src,dst_bytes);
  __asm__ volatile("dsb sy" ::: "memory");
  ok=1;
 }
 mm->release();
 md->release();
 return ok;
}

static inline uint32_t sc03e_rd(uintptr_t a){return *(volatile uint32_t *)a;}
static inline void sc03e_wr(uintptr_t a,uint32_t v){*(volatile uint32_t *)a=v;}
static uint64_t sc03e_now_us(void)
{
 clock_sec_t s=0;clock_usec_t u=0;
 clock_get_system_microtime(&s,&u);
 return (uint64_t)s*1000000ULL+(uint64_t)(uint32_t)u;
}
static int sc03e_poll(uintptr_t a,uint32_t mask,uint32_t want,unsigned us)
{
 uint64_t t0=sc03e_now_us();
 for(;;){
  uint32_t v=sc03e_rd(a);
  if((v&mask)==want)return 0;
  if(sc03e_now_us()-t0>(uint64_t)us){sc03e_mali_last_status=v;return -1;}
  IODelay(1);
 }
}
void IOS7I9100Mali::limaUdelay(unsigned us){IODelay(us);}
void IOS7I9100Mali::limaFlush(void *,uint32_t){__asm__ volatile("dsb sy" ::: "memory");}
int IOS7I9100Mali::limaPmicRead(void *c,unsigned r,uint8_t *v)
{return i9100_sc03e_max77686_read(&((IOS7I9100Mali *)c)->pmic,r,v);}
int IOS7I9100Mali::limaPmicWrite(void *c,unsigned r,uint8_t v)
{return i9100_sc03e_max77686_write(&((IOS7I9100Mali *)c)->pmic,r,v);}

int IOS7I9100Mali::limaEnsureInit(void)
{
 if(limaReady)return MALI_OK;
 if(!limaLock)return MALI_ERR_POWER;
 IOLockLock(limaLock);
 if(limaReady){IOLockUnlock(limaLock);return MALI_OK;}
 if(!limaWorkDesc){
  limaWorkDesc=IOMemoryDescriptor::withPhysicalAddress(SC03E_MALI_WORK_PA,MALI_MEM_SIZE,kIODirectionInOut);
  limaWorkMap=limaWorkDesc?limaWorkDesc->map(kIOMapWriteCombineCache):0;
 }
 if(!limaStatusDesc){
  limaStatusDesc=IOMemoryDescriptor::withPhysicalAddress(SC03E_MALI_STATUS_PA,0x1000U,kIODirectionInOut);
  limaStatusMap=limaStatusDesc?limaStatusDesc->map(kIOMapWriteCombineCache):0;
  if(limaStatusMap && limaStatusMap->getAddress()){
   limaStatusVa=(volatile uint32_t *)limaStatusMap->getAddress();
   limaStatusVa[0]=0U;
  }
 }
 if(!limaWorkMap || !limaWorkMap->getAddress() || !regs[0] || !regs[1] || !regs[2]){
  IOLockUnlock(limaLock);
  return MALI_ERR_POWER;
 }
 limaEnv.gpu=(uintptr_t)regs[0];
 limaEnv.cmu=(uintptr_t)regs[1];
 limaEnv.pmu=(uintptr_t)regs[2];
 limaEnv.mem=(uint8_t *)limaWorkMap->getAddress();
 limaEnv.mem_pa=SC03E_MALI_WORK_PA;
 limaEnv.pmic_cookie=this;
 limaEnv.pmic_read=limaPmicRead;
 limaEnv.pmic_write=limaPmicWrite;
 limaEnv.udelay=limaUdelay;
 limaEnv.flush=limaFlush;
 int r=sc03e_mali_init(&limaEnv);
 if(r==MALI_OK){
  if(sc03e_mali_map_va(&limaEnv,SC03E_MALI_FB_PA,SC03E_MALI_FB_PA,0x00400000U)==MALI_OK){
   for(unsigned i=0;i<5U;i++)
    sc03e_wr(limaEnv.gpu+M_MMU(i)+MMU_COMMAND,MMU_CMD_ZAP_CACHE);
   (void)sc03e_mali_l2_flush(&limaEnv);
  }
  __asm__ volatile("dmb ish" ::: "memory");
  limaReady=true;
 }
 IOLockUnlock(limaLock);
 return r;
}

void IOS7I9100Mali::limaRunBootDiag(void)
{
 int initErr=limaEnsureInit();
 int clearErr=-99,triErr=-99;
 uint32_t badPx=0,triPx=0;
 uint64_t t0=sc03e_now_us();
 int diagRc=-1;
 if(initErr==MALI_OK){
  IOMemoryDescriptor *sd=IOMemoryDescriptor::withPhysicalAddress(SC03E_MALI_POOL_BASE_PA,0x00400000U,kIODirectionInOut);
  IOMemoryMap *sm=sd?sd->map(kIOMapWriteCombineCache):0;
  if(sm && sm->getAddress()){
   diagRc=sc03e_mali_run_tri_test(&limaEnv,SC03E_MALI_POOL_BASE_PA,(uint8_t *)sm->getAddress(),
                                  &badPx,&triPx,&clearErr,&triErr);
  }
  if(sm)sm->release();
  if(sd)sd->release();
 }
 uint32_t dtUs=(uint32_t)(sc03e_now_us()-t0);
 int n=snprintf(sc03e_lima_diag_buf,sizeof(sc03e_lima_diag_buf),
  "LIMA init=%d clk=%uMHz GP=%08x PP=%08x clear=%d bad=%u tri=%d tri_px=%u dt_us=%u stat=%08x ok=%d\n",
  initErr,sc03e_mali_clock_mhz,sc03e_mali_gp_ver,sc03e_mali_pp_ver,
  clearErr,badPx,triErr,triPx,dtUs,sc03e_mali_last_status,diagRc==MALI_OK?1:0);
 sc03e_lima_diag_len=(n>0 && (unsigned)n<sizeof(sc03e_lima_diag_buf))?(unsigned)n:(sizeof(sc03e_lima_diag_buf)-1);
 setProperty("LimaReady",limaReady);
 setProperty("LimaClockMHz",(unsigned long long)sc03e_mali_clock_mhz,32);
 setProperty("LimaTriOK",diagRc==MALI_OK);
 IOLog("%s",sc03e_lima_diag_buf);
}

int IOS7I9100Mali::limaClientPoolLocked(void *uc,uint32_t *out_pa,uint32_t *out_size)
{
 for(unsigned i=0;i<SC03E_MALI_MAX_CLIENTS;i++){
  if(limaClients[i].uc==uc && limaClients[i].pa){
   *out_pa=limaClients[i].pa;*out_size=limaClients[i].size;return 0;
  }
 }
 char pname[20];bzero(pname,sizeof(pname));
 proc_selfname(pname,(int)sizeof(pname));
 unsigned slot=SC03E_MALI_MAX_CLIENTS;
 uint32_t pa=0,sz=0;
 if(strcmp(pname,"backboardd")==0){
  slot=0U;pa=SC03E_MALI_POOL_BASE_PA;sz=SC03E_MALI_BB_POOL_SIZE;
 }else if(strcmp(pname,"SpringBoard")==0){
  slot=1U;pa=SC03E_MALI_POOL_BASE_PA+SC03E_MALI_BB_POOL_SIZE;sz=SC03E_MALI_SB_POOL_SIZE;
 }else{
  for(unsigned i=2U;i<SC03E_MALI_MAX_CLIENTS;i++){
   if(!limaClients[i].uc){slot=i;break;}
  }
  if(slot==SC03E_MALI_MAX_CLIENTS)return -1;
  pa=SC03E_MALI_POOL_BASE_PA+SC03E_MALI_BB_POOL_SIZE+SC03E_MALI_SB_POOL_SIZE+(slot-2U)*SC03E_MALI_APP_POOL_SIZE;
  sz=SC03E_MALI_APP_POOL_SIZE;
 }
 limaClients[slot].uc=uc;limaClients[slot].pa=pa;limaClients[slot].size=sz;
 *out_pa=pa;*out_size=sz;return 0;
}

int IOS7I9100Mali::limaPpHardResetParallel(unsigned n)
{
 for(unsigned i=0;i<n;i++){
  uintptr_t pp=limaEnv.gpu+M_PP(i);
  sc03e_wr(pp+PP_PERF_CNT_0_LIMIT,0xc0ffe000U);
  sc03e_wr(pp+PP_INT_MASK,0U);
  sc03e_wr(pp+PP_CTRL,PP_CTRL_STOP_BUS);
 }
 uint64_t t0=sc03e_now_us();
 bool stop_ok=true;
 for(uint32_t ok=0,want=(1U<<n)-1U;ok!=want;){
  for(unsigned i=0;i<n;i++)
   if(!(ok&(1U<<i)) && (sc03e_rd(limaEnv.gpu+M_PP(i)+PP_STATUS)&(1U<<4)))ok|=(1U<<i);
  if(sc03e_now_us()-t0>1000ULL){stop_ok=false;break;}
 }
 if(!stop_ok){
  /* Recover any stalled PP MMUs before issuing FORCE_RESET so a page fault
   * never wedges Mali PP permanently in MALI_ERR_RESET (-5). */
  for(unsigned i=0;i<n;i++){
   uintptr_t mmu=limaEnv.gpu+M_MMU(1U+i);
   sc03e_wr(mmu+0x18U,3U);
   (void)sc03e_mali_mmu_init(&limaEnv,mmu);
  }
 }
 for(unsigned i=0;i<n;i++)sc03e_wr(limaEnv.gpu+M_PP(i)+PP_CTRL,PP_CTRL_FORCE_RESET);
 t0=sc03e_now_us();
 for(uint32_t ok=0,want=(1U<<n)-1U;ok!=want;){
  for(unsigned i=0;i<n;i++){
   if(ok&(1U<<i))continue;
   uintptr_t pp=limaEnv.gpu+M_PP(i);
   sc03e_wr(pp+PP_PERF_CNT_0_LIMIT,0xc01a0000U);
   if(sc03e_rd(pp+PP_PERF_CNT_0_LIMIT)==0xc01a0000U){
    sc03e_wr(pp+PP_PERF_CNT_0_LIMIT,0U);
    sc03e_wr(pp+PP_INT_CLEAR,PP_IRQ_ALL);
    ok|=(1U<<i);
   }
  }
  if(sc03e_now_us()-t0>2000ULL)return MALI_ERR_RESET;
 }
 return MALI_OK;
}
void IOS7I9100Mali::limaPpSoftResetBegin(unsigned n)
{
 for(unsigned i=0;i<n;i++){
  uintptr_t pp=limaEnv.gpu+M_PP(i);
  sc03e_wr(pp+PP_INT_MASK,0U);
  sc03e_wr(pp+PP_INT_CLEAR,PP_IRQ_ALL);
  sc03e_wr(pp+PP_CTRL,PP_CTRL_SOFT_RESET);
 }
}
int IOS7I9100Mali::limaPpSoftResetFinish(unsigned n)
{
 uint64_t t0=sc03e_now_us();
 for(uint32_t ok=0,want=(1U<<n)-1U;ok!=want;){
  for(unsigned i=0;i<n;i++){
   if(ok&(1U<<i))continue;
   uintptr_t pp=limaEnv.gpu+M_PP(i);
   if(sc03e_rd(pp+PP_INT_RAWSTAT)&PP_IRQ_RESET_DONE){
    sc03e_wr(pp+PP_INT_CLEAR,PP_IRQ_ALL);
    ok|=(1U<<i);
   }
  }
  if(sc03e_now_us()-t0>200ULL)return limaPpHardResetParallel(n);
 }
 return MALI_OK;
}
int IOS7I9100Mali::limaPpSoftResetParallel(unsigned n)
{limaPpSoftResetBegin(n);return limaPpSoftResetFinish(n);}

int IOS7I9100Mali::limaSubmitGpLocked(const uint32_t gp_regs[6])
{
 uintptr_t gp=limaEnv.gpu;
 uint32_t cmd=0,want=0;
 if(gp_regs[0]!=gp_regs[1]){cmd|=GP_CMD_START_VS;want|=GP_IRQ_VS_END;}
 if(gp_regs[2]!=gp_regs[3]){cmd|=GP_CMD_START_PLBU;want|=GP_IRQ_PLBU_END;}
 if(!cmd)return MALI_OK;
 __asm__ volatile("dsb sy" ::: "memory");
 sc03e_wr(gp+M_L2+L2_COMMAND,1U);
 if(!limaGpResetPending){
  sc03e_wr(gp+GP_INT_MASK,0U);
  sc03e_wr(gp+GP_INT_CLEAR,GP_IRQ_RESET_DONE);
  sc03e_wr(gp+GP_CMD,GP_CMD_SOFT_RESET);
 }
 if(sc03e_poll(gp+M_L2+L2_STATUS,1U,0U,1000U)){limaGpResetPending=0;return MALI_ERR_L2;}
 if(sc03e_poll(gp+GP_INT_RAWSTAT,GP_IRQ_RESET_DONE,GP_IRQ_RESET_DONE,1000U)){limaGpResetPending=0;return MALI_ERR_RESET;}
 limaGpResetPending=0;
 sc03e_wr(gp+GP_INT_MASK,0U);
 sc03e_wr(gp+GP_INT_CLEAR,GP_IRQ_ALL);
 for(unsigned i=0;i<6U;i++)sc03e_wr(gp+GP_FRAME+4U*i,gp_regs[i]);
 sc03e_wr(gp+GP_CMD,GP_CMD_UPDATE_ALLOC);
 sc03e_wr(gp+GP_CMD,cmd);
 uint64_t t0=sc03e_now_us();
 int err=MALI_OK;
 for(unsigned sleeps=0;;){
  uint32_t s=sc03e_rd(gp+GP_INT_RAWSTAT);
  sc03e_mali_last_status=s;
  if(s&GP_IRQ_ERROR){err=MALI_ERR_JOB;break;}
  if((s&want)==want)break;
  uint64_t dt=sc03e_now_us()-t0;
  if(dt<200ULL){for(unsigned d=0;d<64;d++)__asm__ volatile("nop");continue;}
  if(dt<1500ULL){IODelay(10);continue;}
  if(++sleeps>2000U){err=MALI_ERR_TIMEOUT;break;}
  IOSleep(1);
 }
 sc03e_mali_perf[1]++;
 sc03e_mali_perf[3]+=(uint32_t)(sc03e_now_us()-t0);
 sc03e_wr(gp+GP_INT_CLEAR,GP_IRQ_ALL);
 if(err!=MALI_OK){
  uintptr_t mmu=gp+M_MMU(0);
  if(sc03e_rd(mmu+0x14U)){sc03e_wr(mmu+0x18U,3U);(void)sc03e_mali_mmu_init(&limaEnv,mmu);}
  sc03e_wr(gp+GP_CMD,GP_CMD_SOFT_RESET);
  limaGpResetPending=1;
  return err;
 }
 sc03e_wr(gp+GP_CMD,GP_CMD_SOFT_RESET);
 limaGpResetPending=1;
 return MALI_OK;
}

int IOS7I9100Mali::limaWaitPpLocked(void)
{
 if(!limaPpInFlight)return MALI_OK;
 unsigned n=limaPpInFlightN;
 uint32_t want=(1U<<n)-1U,done=0;
 int err=MALI_OK;unsigned err_pp=0;
 uint64_t t0=limaPpInFlightT0;
 for(unsigned sleeps=0;;){
  for(unsigned i=0;i<n;i++){
   if(done&(1U<<i))continue;
   uintptr_t pp=limaEnv.gpu+M_PP(i);
   uint32_t s=sc03e_rd(pp+PP_INT_RAWSTAT);
   sc03e_mali_last_status=s;
   if(s&PP_IRQ_ERROR){err=MALI_ERR_JOB;err_pp=i;break;}
   if(s&PP_IRQ_END_OF_FRAME){sc03e_wr(pp+PP_INT_CLEAR,PP_IRQ_ALL);done|=(1U<<i);}
  }
  if(err!=MALI_OK || done==want)break;
  uint64_t dt=sc03e_now_us()-t0;
  if(dt<400ULL){for(unsigned d=0;d<64;d++)__asm__ volatile("nop");continue;}
  if(dt<2500ULL){IODelay(10);continue;}
  if(++sleeps>2000U){err=MALI_ERR_TIMEOUT;for(unsigned i=0;i<n;i++)if(!(done&(1U<<i))){err_pp=i;break;}break;}
  IOSleep(1);
 }
 uint32_t pp_dt=(uint32_t)(sc03e_now_us()-t0);
 sc03e_mali_perf[2]++;
 sc03e_mali_perf[4]+=pp_dt;
 if(pp_dt>2000U){
  sc03e_mali_prof[6]++;
  uint32_t k=sc03e_mali_gt2_idx++%6U;
  sc03e_mali_gt2[k].dt=pp_dt;
  sc03e_mali_gt2[k].wb1=sc03e_mali_cur_wb1;
  sc03e_mali_gt2[k].wb2=sc03e_mali_cur_wb2;
  sc03e_mali_gt2[k].wb4=sc03e_mali_cur_wb4;
  sc03e_mali_gt2[k].f1=sc03e_mali_cur_f1;
 }
 if(pp_dt>5000U)sc03e_mali_prof[7]++;
 if(pp_dt>sc03e_mali_prof[8])sc03e_mali_prof[8]=pp_dt;
 limaPpInFlight=0;
 if(err!=MALI_OK){
  limaPpNeedsHardReset=1;
  uintptr_t mmu=limaEnv.gpu+M_MMU(1U+err_pp);
  if(sc03e_rd(mmu+0x14U)){sc03e_wr(mmu+0x18U,3U);(void)sc03e_mali_mmu_init(&limaEnv,mmu);}
  return err;
 }
 return MALI_OK;
}

int IOS7I9100Mali::limaStartPpLocked(const struct sc03e_mali_pp_submit *req,int need_l2_flush,int pp_reset_started)
{
 uint32_t f[MALI_PP_FRAME_REGS];
 unsigned n=req->num_pp;
 if(!n || n>4U)return MALI_ERR_MAP;
 sc03e_mali_prof[n-1U]++;
 (void)limaWaitPpLocked();
 uint64_t tr0=sc03e_now_us();
 if(need_l2_flush){
  __asm__ volatile("dsb sy" ::: "memory");
  sc03e_wr(limaEnv.gpu+M_L2+L2_COMMAND,1U);
 }
 for(unsigned i=0;i<MALI_PP_FRAME_REGS;i++)f[i]=req->frame[i];
 int rerr=limaPpNeedsHardReset?limaPpHardResetParallel(4U)
          :(pp_reset_started?limaPpSoftResetFinish(n):limaPpSoftResetParallel(n));
 uint64_t tr1=sc03e_now_us();
 sc03e_mali_prof[4]+=(uint32_t)(tr1-tr0);
 if(need_l2_flush && sc03e_poll(limaEnv.gpu+M_L2+L2_STATUS,1U,0U,1000U)){limaPpNeedsHardReset=1;return MALI_ERR_L2;}
 sc03e_mali_prof[5]+=(uint32_t)(sc03e_now_us()-tr1);
 if(rerr!=MALI_OK){limaPpNeedsHardReset=1;return MALI_ERR_RESET;}
 limaPpNeedsHardReset=0;limaPpInFlightN=n;
 sc03e_mali_cur_wb1=req->wb[1];sc03e_mali_cur_wb2=req->wb[2];
 sc03e_mali_cur_wb4=req->wb[4];sc03e_mali_cur_f1=req->frame[1];
 for(unsigned i=0;i<n;i++){
  uintptr_t pp=limaEnv.gpu+M_PP(i);
  f[0]=req->plbu[i];f[12]=req->stack[i];
  sc03e_wr(pp+PP_INT_MASK,0U);
  sc03e_mali_pp_start(pp,f,req->wb);
 }
 limaPpInFlightT0=sc03e_now_us();
 limaPpInFlight=1;
 return MALI_OK;
}

void IOS7I9100Mali::limaPublishDoneLocked(uint32_t seq)
{
 if(!seq)return;
 if((int32_t)(seq-limaPpDoneSeq)>0){
  __asm__ volatile("dmb ish" ::: "memory");
  limaPpDoneSeq=seq;
  if(limaStatusVa)limaStatusVa[0]=seq;
  if(limaSeqWaiters){limaSeqWaiters=0;IOLockWakeup(limaLock,(void *)&limaPpDoneSeq,false);}
 }
}

void IOS7I9100Mali::limaWorkerEntry(void *arg,wait_result_t)
{((IOS7I9100Mali *)arg)->limaWorkerLoop();}

void IOS7I9100Mali::limaWorkerLoop(void)
{
 for(;;){
  IOLockLock(limaLock);
  for(;;){
   if(limaQHead!=limaQTail){
    uint8_t is_gpp=limaQ[limaQTail&15U].is_gpp;
    uint32_t seq=limaQ[limaQTail&15U].seq;
    struct sc03e_mali_gp_pp_submit req=limaQ[limaQTail&15U].req;
    limaQTail++;
    if(limaQWaiters){limaQWaiters=0;IOLockWakeup(limaLock,(void *)&limaQTail,false);}
    limaQBusy=1;
    IOLockUnlock(limaLock);
    (void)limaWaitPpLocked();
    if(limaPpCurSeq){
     uint32_t ds=limaPpCurSeq;limaPpCurSeq=0;
     IOLockLock(limaLock);limaPublishDoneLocked(ds);IOLockUnlock(limaLock);
    }
    int err=MALI_OK;
    if(is_gpp){
     sc03e_mali_prof[9]++;
     int has_gp=(req.gp[0]!=req.gp[1] || req.gp[2]!=req.gp[3]);
     int pre=(!limaPpNeedsHardReset && req.pp.num_pp>=1U && req.pp.num_pp<=4U);
     if(pre)limaPpSoftResetBegin(req.pp.num_pp);
     err=has_gp?limaSubmitGpLocked(req.gp):MALI_OK;
     if(err==MALI_OK)err=limaStartPpLocked(&req.pp,has_gp?0:1,pre);
    }else{
     sc03e_mali_prof[10]++;
     err=limaStartPpLocked(&req.pp,1,0);
    }
    limaLastErr=err;
    IOLockLock(limaLock);
    if(err==MALI_OK)limaPpCurSeq=seq;
    else limaPublishDoneLocked(seq);
    continue;
   }
   if(limaPpInFlight){
    IOLockUnlock(limaLock);
    (void)limaWaitPpLocked();
    IOLockLock(limaLock);
    if(limaPpCurSeq){uint32_t ds=limaPpCurSeq;limaPpCurSeq=0;limaPublishDoneLocked(ds);}
    continue;
   }
   limaQBusy=0;
   if(limaIdleWaiters){limaIdleWaiters=0;IOLockWakeup(limaLock,(void *)&limaQBusy,false);}
   if(limaSeqWaiters){limaSeqWaiters=0;IOLockWakeup(limaLock,(void *)&limaPpDoneSeq,false);}
   IOLockSleep(limaLock,(void *)&limaQHead,THREAD_UNINT);
  }
 }
}

void IOS7I9100Mali::limaEnsureWorkerLocked(void)
{
 if(!limaWorkerStarted){
  thread_t th=THREAD_NULL;
  if(kernel_thread_start(limaWorkerEntry,this,&th)==KERN_SUCCESS){
   limaWorkerStarted=true;
   thread_deallocate(th);
  }
 }
}

int IOS7I9100Mali::limaDrainIdleLocked(void)
{
 while(limaQHead!=limaQTail || limaQBusy){
  limaIdleWaiters=1;
  IOLockSleep(limaLock,(void *)&limaQBusy,THREAD_UNINT);
 }
 int err=limaWaitPpLocked();
 return (err!=MALI_OK)?err:limaLastErr;
}

IOReturn IOS7I9100Mali::limaExternalMethod(void *uc,uint32_t selector,IOExternalMethodArguments *a)
{
 if(limaEnsureInit()!=MALI_OK)return kIOReturnIOError;
 switch(selector){
 case SC03E_MALI_CMD_INFO: {
  if(!a->scalarOutput || a->scalarOutputCount<4)return kIOReturnBadArgument;
  uint32_t cpa=0,csz=0;
  IOLockLock(limaLock);
  if(limaClientPoolLocked(uc,&cpa,&csz)!=0){IOLockUnlock(limaLock);return kIOReturnNoMemory;}
  a->scalarOutput[0]=0x0400ULL;a->scalarOutput[1]=4ULL;
  a->scalarOutput[2]=(uint64_t)cpa;a->scalarOutput[3]=(uint64_t)csz;
  a->scalarOutputCount=4;
  IOLockUnlock(limaLock);
  return kIOReturnSuccess;
 }
 case SC03E_MALI_CMD_CLEAR: {
  if(!a->scalarInput || a->scalarInputCount<5)return kIOReturnBadArgument;
  struct mali_fb fb={(uint32_t)a->scalarInput[0],(uint32_t)a->scalarInput[1],
                      (uint32_t)a->scalarInput[2],(uint32_t)a->scalarInput[3]};
  if(!fb.width || !fb.height || fb.width>4096U || fb.height>4096U ||
     fb.stride<fb.width*4U || fb.stride>16384U || (fb.stride&7U) || (fb.pa&0xfffU))
   return kIOReturnBadArgument;
  uint64_t fb_end=(uint64_t)fb.pa+(uint64_t)fb.stride*(uint64_t)fb.height;
  uint32_t cpa=0,csz=0;
  IOLockLock(limaLock);
  if(limaClientPoolLocked(uc,&cpa,&csz)!=0){IOLockUnlock(limaLock);return kIOReturnNoMemory;}
  bool in_pool=(fb.pa>=cpa && fb_end<=(uint64_t)cpa+(uint64_t)csz);
  bool in_fb=(fb.pa>=SC03E_MALI_FB_PA && fb_end<=(uint64_t)SC03E_MALI_FB_PA+0x00400000ULL);
  if(!in_pool && !in_fb){IOLockUnlock(limaLock);return kIOReturnBadArgument;}
  (void)limaDrainIdleLocked();
  int err=sc03e_mali_pp_clear(&limaEnv,&fb,(uint32_t)a->scalarInput[4]);
  IOLockUnlock(limaLock);
  return err==MALI_OK?kIOReturnSuccess:kIOReturnIOError;
 }
 case SC03E_MALI_CMD_MAP_VA: {
  if(!a->scalarInput || a->scalarInputCount<3)return kIOReturnBadArgument;
  uint32_t va=(uint32_t)a->scalarInput[0];
  uint32_t pa=(uint32_t)a->scalarInput[1];
  uint32_t sz=(uint32_t)a->scalarInput[2];
  if(!sz || (va&0xfffU) || (pa&0xfffU) || (sz&0xfffU) || pa+sz<=pa || va+sz<=va)
   return kIOReturnBadArgument;
  uint32_t cpa=0,csz=0;
  IOLockLock(limaLock);
  if(limaClientPoolLocked(uc,&cpa,&csz)!=0){IOLockUnlock(limaLock);return kIOReturnNoMemory;}
  if(pa<cpa || pa+sz>cpa+csz || va!=0x04000000U+(pa-SC03E_MALI_POOL_BASE_PA)){
   IOLockUnlock(limaLock);return kIOReturnBadArgument;
  }
  (void)limaDrainIdleLocked();
  int err=sc03e_mali_map_va(&limaEnv,va,pa,sz);
  if(err){IOLockUnlock(limaLock);return kIOReturnIOError;}
  for(unsigned i=0;i<5U;i++)sc03e_wr(limaEnv.gpu+M_MMU(i)+MMU_COMMAND,MMU_CMD_ZAP_CACHE);
  err=sc03e_mali_l2_flush(&limaEnv);
  IOLockUnlock(limaLock);
  return err==MALI_OK?kIOReturnSuccess:kIOReturnIOError;
 }
 case SC03E_MALI_CMD_SUBMIT_GP: {
  if(!a->structureInput || a->structureInputSize!=6U*sizeof(uint32_t))return kIOReturnBadArgument;
  __asm__ volatile("dsb sy" ::: "memory");
  i9100_pl310_sync();
  IOLockLock(limaLock);
  (void)limaDrainIdleLocked();
  int err=limaSubmitGpLocked((const uint32_t *)a->structureInput);
  IOLockUnlock(limaLock);
  return err==MALI_OK?kIOReturnSuccess:kIOReturnIOError;
 }
 case SC03E_MALI_CMD_SUBMIT_PP:
 case SC03E_MALI_CMD_SUBMIT_GP_PP: {
  bool is_gpp=(selector==SC03E_MALI_CMD_SUBMIT_GP_PP);
  size_t need=is_gpp?sizeof(struct sc03e_mali_gp_pp_submit):sizeof(struct sc03e_mali_pp_submit);
  if(!a->structureInput || a->structureInputSize!=need)return kIOReturnBadArgument;
  const struct sc03e_mali_pp_submit *pp=is_gpp
   ?&((const struct sc03e_mali_gp_pp_submit *)a->structureInput)->pp
   :(const struct sc03e_mali_pp_submit *)a->structureInput;
  if(!pp->num_pp || pp->num_pp>4U)return kIOReturnBadArgument;
  /* Drain this submitting CPU's Cortex-A9 write-combine buffer and PL310
   * non-cacheable outer store buffer before waking limaWorkerLoop on another
   * SMP core, so Mali-400 GP/PP never reads stale/half-written command streams,
   * RSWs, texture descriptors, vertices, uniforms, or uploaded textures. */
  __asm__ volatile("dsb sy" ::: "memory");
  i9100_pl310_sync();
  IOLockLock(limaLock);
  limaEnsureWorkerLocked();
  while(limaQHead-limaQTail>=16U){limaQWaiters=1;IOLockSleep(limaLock,(void *)&limaQTail,THREAD_UNINT);}
  uint32_t seq=++limaEnqSeq;if(!seq)seq=++limaEnqSeq;
  unsigned idx=limaQHead&15U;
  limaQ[idx].is_gpp=is_gpp?1U:0U;limaQ[idx].seq=seq;
  if(is_gpp)memcpy(limaQ[idx].req.gp,((const struct sc03e_mali_gp_pp_submit *)a->structureInput)->gp,6U*sizeof(uint32_t));
  memcpy(&limaQ[idx].req.pp,pp,sizeof(*pp));
  limaQHead++;
  bool wake=!limaQBusy;limaQBusy=1;
  if(wake)IOLockWakeup(limaLock,(void *)&limaQHead,true);
  uint32_t done=limaPpDoneSeq;
  IOLockUnlock(limaLock);
  if(a->structureOutput && a->structureOutputSize>=8U){
   uint32_t *o=(uint32_t *)a->structureOutput;o[0]=seq;o[1]=done;a->structureOutputSize=8U;
  }
  return kIOReturnSuccess;
 }
 case SC03E_MALI_CMD_WAIT_IDLE: {
  IOLockLock(limaLock);
  int err=limaDrainIdleLocked();
  IOLockUnlock(limaLock);
  return err==MALI_OK?kIOReturnSuccess:kIOReturnIOError;
 }
 case SC03E_MALI_CMD_MAP_IOSURF: {
  /* Disabled on SC-03E: iOS 7 apps (e.g. VoiceMemos) create >8 IOSurfaces;
   * LRU eviction of an active 0x80000000 ZC VA triggers a PP MMU fault/stall.
   * Return 0 cleanly so apps use their dedicated 20 MiB Mali pool BOs safely. */
  if(!a->scalarOutput || a->scalarOutputCount<1)
   return kIOReturnBadArgument;
  a->scalarOutput[0]=0ULL;
  a->scalarOutputCount=1;
  return kIOReturnSuccess;
 }
 case SC03E_MALI_CMD_WAIT_SEQ: {
  if(!a->scalarInput || a->scalarInputCount<1)return kIOReturnBadArgument;
  uint32_t target=(uint32_t)a->scalarInput[0];
  if(!target)return kIOReturnSuccess;
  if((int32_t)(limaPpDoneSeq-target)>=0){__asm__ volatile("dmb ish" ::: "memory");return kIOReturnSuccess;}
  IOLockLock(limaLock);
  while((int32_t)(limaPpDoneSeq-target)<0){
   if(!limaQBusy && limaQHead==limaQTail && !limaPpInFlight)break;
   limaSeqWaiters=1;IOLockSleep(limaLock,(void *)&limaPpDoneSeq,THREAD_UNINT);
  }
  IOLockUnlock(limaLock);
  __asm__ volatile("dmb ish" ::: "memory");
  return kIOReturnSuccess;
 }
 case SC03E_MALI_CMD_BIND_SCANOUT: {
  if(!a->scalarInput || a->scalarInputCount<2)return kIOReturnBadArgument;
  uint32_t sid=(uint32_t)a->scalarInput[0];
  uint32_t direct_pa=(uint32_t)a->scalarInput[1];
  uint32_t stride=(a->scalarInputCount>=3 && a->scalarInput[2])?(uint32_t)a->scalarInput[2]:2880U;
  if(!sid || stride!=2880U || (direct_pa&0xfffU))return kIOReturnBadArgument;
  uint32_t cpa=0,csz=0;
  IOLockLock(limaLock);
  if(limaClientPoolLocked(uc,&cpa,&csz)!=0){IOLockUnlock(limaLock);return kIOReturnNoMemory;}
  if(direct_pa<cpa || (uint64_t)direct_pa+3686400ULL>(uint64_t)cpa+(uint64_t)csz){
   IOLockUnlock(limaLock);return kIOReturnBadArgument;
  }
  int slot=-1;
  uint32_t oldest_use=0xffffffffU;
  int oldest_slot=0;
  for(unsigned i=0;i<SC03E_LIMA_DIRECT_FB_SLOTS;i++){
   if(limaDirectFb[i].surface_id==sid){slot=(int)i;break;}
   if(!limaDirectFb[i].surface_id && slot<0)slot=(int)i;
   if(limaDirectFb[i].last_used<oldest_use){
    oldest_use=limaDirectFb[i].last_used;
    oldest_slot=(int)i;
   }
  }
  if(slot<0)slot=oldest_slot;
  limaDirectFb[slot].surface_id=sid;
  limaDirectFb[slot].pa=direct_pa;
  limaDirectFb[slot].stride=stride;
  limaDirectFb[slot].seq=limaEnqSeq;
  limaDirectFb[slot].last_used=++limaDirectFbUseSeq;
  IOLockUnlock(limaLock);
  if(a->scalarOutput && a->scalarOutputCount>=1){
   a->scalarOutput[0]=(uint64_t)direct_pa;a->scalarOutputCount=1;
  }
  return kIOReturnSuccess;
 }
 case 106U: { /* SC03E_MALI_CMD_KLOG: userspace diagnostic string -> IOLog */
  if(a->structureInput && a->structureInputSize>0 && a->structureInputSize<=160U){
   char buf[161];
   size_t n=a->structureInputSize;
   memcpy(buf,a->structureInput,n);buf[n]='\0';
   IOLog("[LIMA-UM] %s",buf);
  }
  return kIOReturnSuccess;
 }
 default: return kIOReturnUnsupported;
 }
}

IOReturn IOS7I9100Mali::limaClientMemory(void *uc,UInt32 type,IOOptionBits *options,IOMemoryDescriptor **memory)
{
 if(!memory)return kIOReturnBadArgument;
 if(limaEnsureInit()!=MALI_OK)return kIOReturnIOError;
 uint32_t pa=0,sz=0;
 if(type==0U){
  IOLockLock(limaLock);
  int rc=limaClientPoolLocked(uc,&pa,&sz);
  IOLockUnlock(limaLock);
  if(rc!=0)return kIOReturnNoMemory;
 }else if(type==1U){
  pa=SC03E_MALI_FB_PA;sz=720U*1280U*4U;
 }else if(type==2U){
  pa=SC03E_MALI_STATUS_PA;sz=0x1000U;
 }else return kIOReturnBadArgument;
 IOMemoryDescriptor *md=IOMemoryDescriptor::withPhysicalAddress(pa,sz,kIODirectionInOut);
 if(!md)return kIOReturnNoMemory;
 if(options)*options=kIOMapWriteCombineCache;
 *memory=md;
 return kIOReturnSuccess;
}

void IOS7I9100Mali::limaClientClose(void *uc)
{
 if(!limaLock)return;
 bool restore_fb=false;
 IOLockLock(limaLock);
 for(unsigned i=0;i<SC03E_MALI_MAX_CLIENTS;i++){
  if(limaClients[i].uc==uc){
   uint32_t pa=limaClients[i].pa,sz=limaClients[i].size;
   if(limaReady)(void)limaDrainIdleLocked();
   for(unsigned k=0;k<SC03E_LIMA_DIRECT_FB_SLOTS;k++){
    if(limaDirectFb[k].pa && limaDirectFb[k].pa>=pa && limaDirectFb[k].pa<pa+sz){
     limaDirectFb[k].surface_id=0;limaDirectFb[k].pa=0;
     limaDirectFb[k].stride=0;limaDirectFb[k].seq=0;
     limaDirectFb[k].last_used=0;
     restore_fb=true;
    }
   }
   limaClients[i].uc=0;limaClients[i].pa=0;limaClients[i].size=0;
   if(i>=2U && limaReady && pa>=SC03E_MALI_POOL_BASE_PA && sz){
    sc03e_mali_unmap_va(&limaEnv,0x04000000U+(pa-SC03E_MALI_POOL_BASE_PA),sz);
    for(unsigned m=0;m<5U;m++)sc03e_wr(limaEnv.gpu+M_MMU(m)+MMU_COMMAND,MMU_CMD_ZAP_CACHE);
    (void)sc03e_mali_l2_flush(&limaEnv);
   }
   break;
  }
 }
 IOLockUnlock(limaLock);
 if(restore_fb)ios7i9100_display_zc_note_fallback();
}
#endif

class IOS7I9100MaliClient : public IOUserClient {
 OSDeclareDefaultStructors(IOS7I9100MaliClient)
public:
 virtual IOReturn clientClose(void){
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
  IOS7I9100Mali *gpu=OSDynamicCast(IOS7I9100Mali,getProvider());
  if(gpu)gpu->limaClientClose(this);
#endif
  terminate();return kIOReturnSuccess;
 }
 virtual IOReturn clientMemoryForType(UInt32 type,IOOptionBits *options,IOMemoryDescriptor **memory);
 virtual IOReturn externalMethod(uint32_t selector,IOExternalMethodArguments *args,
   IOExternalMethodDispatch *,OSObject *,void *);
};
OSDefineMetaClassAndStructors(IOS7I9100MaliClient,IOUserClient)
IOReturn IOS7I9100MaliClient::clientMemoryForType(UInt32 type,IOOptionBits *options,IOMemoryDescriptor **memory)
{
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 IOS7I9100Mali *gpu=OSDynamicCast(IOS7I9100Mali,getProvider());
 if(!gpu)return kIOReturnNotAttached;
 return gpu->limaClientMemory(this,type,options,memory);
#else
 (void)type;(void)options;(void)memory;
 return kIOReturnUnsupported;
#endif
}
IOReturn IOS7I9100MaliClient::externalMethod(uint32_t selector,IOExternalMethodArguments *a,
 IOExternalMethodDispatch *,OSObject *,void *)
{
 if(!a)return kIOReturnBadArgument;
 IOS7I9100Mali *gpu=OSDynamicCast(IOS7I9100Mali,getProvider());
 if(!gpu)return kIOReturnNotAttached;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 if(selector>=100U)return gpu->limaExternalMethod(this,selector,a);
#endif
 if(selector==I9100_MALI_SELECTOR_V1_LEGACY){
  if(a->scalarInputCount || a->scalarOutputCount ||
     a->structureInputDescriptor || a->structureOutputDescriptor ||
     !a->structureInput || !a->structureOutput)return kIOReturnBadArgument;
  if(a->structureInputSize!=sizeof(i9100_mali_request) ||
     a->structureOutputSize!=sizeof(i9100_mali_reply))return kIOReturnBadArgument;
  i9100_mali_request request;memcpy(&request,a->structureInput,sizeof(request));
  if(!i9100_mali_request_valid(&request))return kIOReturnBadArgument;
  return gpu->draw(&request,(i9100_mali_reply *)a->structureOutput);
 }
 if(!gpu->isV2Enabled())return kIOReturnUnsupported;
 if(selector==I9100_MALI_SELECTOR_BO_OP){
  if(a->scalarInputCount || a->scalarOutputCount ||
     a->structureInputDescriptor || a->structureOutputDescriptor ||
     !a->structureInput || !a->structureOutput)return kIOReturnBadArgument;
  if(a->structureInputSize!=sizeof(i9100_mali_v2_bo_req_t) ||
     a->structureOutputSize!=sizeof(i9100_mali_v2_bo_reply_t))return kIOReturnBadArgument;
  return gpu->handleV2BoOp((const i9100_mali_v2_bo_req_t *)a->structureInput,
                           (i9100_mali_v2_bo_reply_t *)a->structureOutput);
 }
 if(selector==I9100_MALI_SELECTOR_SUBMIT_BATCH){
  if(a->scalarInputCount || a->scalarOutputCount ||
     a->structureInputDescriptor || a->structureOutputDescriptor ||
     !a->structureInput || !a->structureOutput)return kIOReturnBadArgument;
  if(a->structureInputSize!=sizeof(i9100_mali_v2_submit_req_t) ||
     a->structureOutputSize!=sizeof(i9100_mali_v2_submit_reply_t))return kIOReturnBadArgument;
  return gpu->handleV2Submit((const i9100_mali_v2_submit_req_t *)a->structureInput,
                             (i9100_mali_v2_submit_reply_t *)a->structureOutput);
 }
 if(selector==I9100_MALI_SELECTOR_QUERY_FENCE){
  if(a->scalarInputCount || a->scalarOutputCount ||
     a->structureInputDescriptor || a->structureOutputDescriptor ||
     !a->structureInput || !a->structureOutput)return kIOReturnBadArgument;
  if(a->structureInputSize!=sizeof(i9100_mali_v2_query_fence_req_t) ||
     a->structureOutputSize!=sizeof(i9100_mali_v2_query_fence_reply_t))return kIOReturnBadArgument;
  return gpu->handleV2QueryFence((const i9100_mali_v2_query_fence_req_t *)a->structureInput,
                                 (i9100_mali_v2_query_fence_reply_t *)a->structureOutput);
 }
 if(selector==I9100_MALI_SELECTOR_BIND_SCANOUT){
  if(a->scalarInputCount || a->scalarOutputCount ||
     a->structureInputDescriptor || a->structureOutputDescriptor ||
     !a->structureInput || !a->structureOutput)return kIOReturnBadArgument;
  if(a->structureInputSize!=sizeof(i9100_mali_v2_bind_scanout_req_t) ||
     a->structureOutputSize!=sizeof(i9100_mali_v2_bind_scanout_reply_t))return kIOReturnBadArgument;
  return gpu->handleV2BindScanout((const i9100_mali_v2_bind_scanout_req_t *)a->structureInput,
                                  (i9100_mali_v2_bind_scanout_reply_t *)a->structureOutput);
 }
 if(selector==I9100_MALI_SELECTOR_GL_PROBE){
  if(a->scalarInputCount || a->scalarOutputCount ||
     a->structureInputDescriptor || a->structureOutputDescriptor ||
     !a->structureInput || !a->structureOutput)return kIOReturnBadArgument;
  if(a->structureInputSize!=sizeof(i9100_mali_v2_gl_probe_req_t) ||
     a->structureOutputSize!=sizeof(i9100_mali_v2_gl_probe_reply_t))return kIOReturnBadArgument;
  return gpu->handleV2GlProbe((const i9100_mali_v2_gl_probe_req_t *)a->structureInput,
                              (i9100_mali_v2_gl_probe_reply_t *)a->structureOutput);
 }
 return kIOReturnUnsupported;
}
IOReturn IOS7I9100Mali::newUserClient(task_t task,void *security,UInt32 type,
 OSDictionary *properties,IOUserClient **handler)
{
 if(!task || !handler || type){
  i9100_mali_gl_shim_diag.uc_open_fail++;
  return kIOReturnBadArgument;
 }
 *handler=0;
 IOS7I9100MaliClient *client=new IOS7I9100MaliClient;
 if(!client){i9100_mali_gl_shim_diag.uc_open_fail++;return kIOReturnNoMemory;}
 if(!client->initWithTask(task,security,type,properties)){client->release();i9100_mali_gl_shim_diag.uc_open_fail++;return kIOReturnError;}
 if(!client->attach(this)){client->release();i9100_mali_gl_shim_diag.uc_open_fail++;return kIOReturnError;}
 if(!client->start(this)){client->detach(this);client->release();i9100_mali_gl_shim_diag.uc_open_fail++;return kIOReturnError;}
 *handler=client;
 i9100_mali_gl_shim_diag.uc_open_ok++;
 if(i9100_mali_gl_shim_diag.uc_open_ok<=4U){
  IOLog("IOS7I9100Mali: newUserClient ok=%u v2Enabled=%u v2Ready=%u\n",
        (unsigned)i9100_mali_gl_shim_diag.uc_open_ok,(unsigned)v2Enabled,(unsigned)v2Ready);
 }
 return kIOReturnSuccess;
}
void ios7i9100_register_mali(IOService *platform)
{
 IOS7I9100Mali *gpu=new IOS7I9100Mali;
 if(gpu && (!gpu->init() || !gpu->attach(platform) || !gpu->start(platform)))gpu->release();
}
#endif
