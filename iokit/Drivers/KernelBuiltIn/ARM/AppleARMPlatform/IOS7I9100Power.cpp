#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
#include <IOKit/pwr_mgt/IOPMPowerSource.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <pexpert/pexpert.h>
#include <pexpert/arm/boot.h>
#include <pexpert/device_tree.h>
/* Private shared header; object-only rebuilds do not export new headers. */
#include "../../../../../pexpert/arm/i9100_usb_stats.h"
#include "../../../../../pexpert/arm/i9100_cpu_hw_diag.h"
#include "i9100_power.h"
#include "i9100_power_shared.h"
#include "i9100_low_battery.h"
#include "i9100_charge_adopt.h"
#include "i9100_charge_epoch.h"
#include "i9100_charge_diag.h"
#include "i9100_cdc_log.h"
#include "i9100_power_budget_diag.h"
#include "IOS7LeoGraphicsState.h"
extern "C" {
#include <mach/mach_time.h>
#include <mach/processor_info.h>
#include <kern/clock.h>
#include <kern/thread_call.h>
#include <machine/machine_routines.h>
#include "../../../../../bsd/sys/reboot.h"
extern int boot(int,int,char *);
volatile uint32_t i9100_lpm_poweroff_ready,i9100_lpm_poweroff_request;
static thread_call_t i9100_lpm_poweroff_call;
static void i9100_lpm_poweroff_worker(thread_call_param_t unused0,thread_call_param_t unused1)
{
 (void)unused0;(void)unused1;
 int result=boot(0,RB_HALT,0);
 i9100_lpm_poweroff_request=result?4:3;
}
void _disable_preemption(void);
void _enable_preemption(void);
/* Read-only panel diagnostics; one power workloop is the sole writer. */
volatile uint32_t i9100_power_valid,i9100_power_percent,i9100_power_mv;
volatile uint32_t i9100_power_connected,i9100_power_charging;
volatile uint32_t i9100_power_stop_uncertain;
volatile uint32_t i9100_power_revision_value=0xffffffffU;
volatile int32_t i9100_power_temp;
volatile int32_t i9100_power_reason=I9100_POWER_IO;
volatile uint32_t i9100_power_policy[10];
/* One Power start owns this publication; no new USB, timer or MMIO reader. */
volatile uint32_t i9100_charge_adopt_diag[16]={2};
/* The host PageMap reader splits at 4KiB boundaries. Keep one 128-byte
 * epoch within one physical staging request as well as masking its writer. */
volatile uint32_t i9100_charge_epoch_live[I9100_CHARGE_EPOCH_WORDS] __attribute__((aligned(128)));
extern const uint32_t i9100_power_epoch_publication_version=3;
volatile uint32_t i9100_cdc_liveness_diag[I9100_CDC_LOG_DIAG_WORDS]={1,0,I9100_USB_STATS_WORDS};
volatile uint32_t i9100_low_battery_retreat_diag[18]={1};
extern processor_t master_processor;
extern uint32_t processor_avail_count;
extern uint32_t hz_tick_interval;
extern int precise_user_kernel_time;
extern kern_return_t processor_info(processor_t, processor_flavor_t, host_t *,
    processor_info_t, mach_msg_type_number_t *);
volatile uint32_t i9100_cpu_load_diag[I9100_POWER_BUDGET_WORDS] = {
    1, 0, I9100_POWER_BUDGET_STRIDE, I9100_POWER_BUDGET_CAPACITY
};
extern volatile struct I9100CpuHwDiag i9100_cpu_hw_diag;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
extern volatile uint32_t i9100_idle_wait_diag[8];
volatile struct I9100Sc03eCpufreqDiag i9100_sc03e_cpufreq_diag = {
    SC03E_CPUFREQ_DIAG_MAGIC, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U
};
#endif
}

static struct i9100_cdc_log_state i9100_cdc_log_state;
static void i9100_power_epoch_publish(const struct I9100ChargeEpoch *epoch)
{
 boolean_t prior=ml_set_interrupts_enabled(FALSE);
 i9100_charge_epoch_publish(i9100_charge_epoch_live,epoch);
 ml_set_interrupts_enabled(prior);
}

struct i9100_cpu_boost_ctx {
 struct i9100_power_hw *power_hw;
 volatile uint8_t *cmu_cpu;
};
static int i9100_boost_pmic_read(void *c, unsigned reg, uint8_t *val)
{ return i9100_power_pmic_read(((struct i9100_cpu_boost_ctx *)c)->power_hw, reg, val); }
static int i9100_boost_pmic_write(void *c, unsigned reg, uint8_t val)
{ return i9100_power_pmic_write(((struct i9100_cpu_boost_ctx *)c)->power_hw, reg, val); }
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
extern "C" volatile uint8_t sc03e_pmic_clk32_rb;
static int sc03e_dvfs_pmic_read(void *c, unsigned reg, uint8_t *val)
{ return i9100_sc03e_max77686_read(((struct i9100_cpu_boost_ctx *)c)->power_hw, reg, val); }
static int sc03e_dvfs_pmic_write(void *c, unsigned reg, uint8_t val)
{ return i9100_sc03e_max77686_write(((struct i9100_cpu_boost_ctx *)c)->power_hw, reg, val); }
#endif
static uint32_t i9100_boost_cmu_read(void *c, unsigned off)
{
 __asm__ volatile("dsb sy" ::: "memory");
 uint32_t v = *(volatile uint32_t *)(((struct i9100_cpu_boost_ctx *)c)->cmu_cpu + off);
 __asm__ volatile("dsb sy" ::: "memory");
 return v;
}
static void i9100_boost_cmu_write(void *c, unsigned off, uint32_t v)
{
 *(volatile uint32_t *)(((struct i9100_cpu_boost_ctx *)c)->cmu_cpu + off) = v;
 __asm__ volatile("dsb sy" ::: "memory");
}
static void i9100_boost_delay_us(void *, unsigned us) { IODelay(us); }
static uint32_t i9100_boost_irq_disable(void *) { return (uint32_t)ml_set_interrupts_enabled(FALSE); }
static void i9100_boost_irq_restore(void *, uint32_t prev) { (void)ml_set_interrupts_enabled(prev ? TRUE : FALSE); }

extern "C" int i9100_cpu_boost_1200mhz(struct i9100_power_hw *power_hw)
{
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 /* Exynos 4412 S-Boot already clocks Cortex-A9 at 800-1000+ MHz via MAX77686;
  * never send MAX8997 BUCK1 commands to MAX77693. */
 (void)power_hw;
 return 0;
#else
 unsigned enable = 0U;
 if (!PE_parse_boot_argn("i9100cpu1200", &enable, sizeof(enable)) || enable == 0U) {
  i9100_cpu_hw_diag.boost_enabled = 0U;
  return 0;
 }
 i9100_cpu_hw_diag.boost_enabled = 1U;
 if (!power_hw) {
  i9100_cpu_hw_diag.boost_stage = I9100_CPU_BOOST_STAGE_MAP;
  i9100_cpu_hw_diag.boost_rc = I9100_CPU_BOOST_RC_BAD_ARG;
  return (int)I9100_CPU_BOOST_RC_BAD_ARG;
 }
 IOMemoryDescriptor *cmu_desc = IOMemoryDescriptor::withPhysicalAddress(
  I9100_CMU_CPU_PA, 0x1000U, kIODirectionInOut);
 IOMemoryMap *cmu_map = cmu_desc ? cmu_desc->map(kIOMapInhibitCache) : 0;
 if (!cmu_map || !cmu_map->getAddress()) {
  if (cmu_map) cmu_map->release();
  if (cmu_desc) cmu_desc->release();
  i9100_cpu_hw_diag.boost_stage = I9100_CPU_BOOST_STAGE_MAP;
  i9100_cpu_hw_diag.boost_rc = I9100_CPU_BOOST_RC_CMU_MAP_FAIL;
  return (int)I9100_CPU_BOOST_RC_CMU_MAP_FAIL;
 }
 struct i9100_cpu_boost_ctx ctx = { power_hw, (volatile uint8_t *)cmu_map->getAddress() };
 struct I9100CpuBoostIo io = {
  &ctx,
  i9100_boost_pmic_read, i9100_boost_pmic_write,
  i9100_boost_cmu_read, i9100_boost_cmu_write,
  i9100_boost_delay_us,
  i9100_boost_irq_disable, i9100_boost_irq_restore,
  I9100_CPU_BOOST_POLL_LIMIT
 };
 int rc = i9100_cpu_boost_1200mhz_exec(&io, &i9100_cpu_hw_diag);
 cmu_map->release();
 cmu_desc->release();
 IOLog("i9100 CPU boost1200: stage=%u rc=%u buck1=%02x->%02x apll=%08x div0=%08x div1=%08x armclk=%u MHz\n",
  i9100_cpu_hw_diag.boost_stage, i9100_cpu_hw_diag.boost_rc,
  i9100_cpu_hw_diag.buck1_before, i9100_cpu_hw_diag.buck1_after,
  i9100_cpu_hw_diag.apll_after, i9100_cpu_hw_diag.div0_after,
  i9100_cpu_hw_diag.div1_after, i9100_cpu_hw_diag.armclk_after_mhz);
 return rc;
#endif
}
static void i9100_power_cdc_report(void)
{
 unsigned s[I9100_USB_STATS_WORDS];i9100_usbcdc_stats(s);
 uint64_t sampled=mach_absolute_time();
 unsigned reason=i9100_cdc_log_decide(&i9100_cdc_log_state,s,sampled);
 i9100_cdc_log_publish(i9100_cdc_liveness_diag,&i9100_cdc_log_state,s,sampled,reason);
 /* Wave 35A-1: silence routine periodic/state-flap CDC heartbeats in normal/fast-ui
  * mode so animations are not stalled by 180B serial IOLog bursts; keep first/fault/diag. */
 int xpcdiag=0;(void)PE_parse_boot_argn("i9100xpcdiag",&xpcdiag,sizeof(xpcdiag));
 if((reason&(I9CL_FIRST|I9CL_FAULT)) || (reason && xpcdiag==1))
  IOLog("I9100 CDC m=%u in=%u p=%u st=%x rl=%u rx=%u tx=%u b=%u cf=%u h=%u f=%u ul=%u nc=%u gs=%x da=%x dc=%x rc=%u ls=%u oc=%x os=%x ra=%u us=%u ia=%u ig=%x oa=%u re=%u tb=%u\n",
   s[0],s[1],s[2],s[3],s[4],s[5],s[6],s[7],s[8],s[9],s[10],s[11],s[12],s[13],s[14],s[15],s[16],s[17],s[18],s[19],s[20],s[21],s[22],s[23],s[24],s[25],s[26]);
}

/* Ask the native CPU accounting API, including its current-idle adjustment.
 * Do not read private struct offsets or equate a timer IRQ count with load.
 * This reports the master CPU only, with available count retained explicitly. */
static void i9100_cpu_budget_sample(unsigned polls)
{
 processor_t processor=master_processor;
 processor_cpu_load_info_data_t load={0};
 mach_msg_type_number_t count=PROCESSOR_CPU_LOAD_INFO_COUNT;
 host_t host=0;
 kern_return_t result=KERN_FAILURE;
 uint32_t tick=hz_tick_interval,available=processor_avail_count;
 if(processor && tick && available && available<=32)
  result=processor_info(processor,PROCESSOR_CPU_LOAD_INFO,&host,
   (processor_info_t)&load,&count);
 uint64_t now=mach_absolute_time();
 uint32_t words[I9100_POWER_BUDGET_STRIDE-1U]={0};
 words[0]=(uint32_t)now;words[1]=(uint32_t)(now>>32);words[2]=polls;
 words[3]=result==KERN_SUCCESS && count==PROCESSOR_CPU_LOAD_INFO_COUNT;
 words[4]=(uint32_t)result;words[5]=count;words[6]=available;
 words[7]=load.cpu_ticks[CPU_STATE_USER];words[8]=load.cpu_ticks[CPU_STATE_SYSTEM];
 words[9]=load.cpu_ticks[CPU_STATE_IDLE];words[10]=load.cpu_ticks[CPU_STATE_NICE];
 words[11]=tick;words[12]=precise_user_kernel_time!=0;
 words[13]=(uint32_t)(uintptr_t)processor;
 LeoGraphicsState graphics={0};
 if(ios7leo_graphics_snapshot(&graphics)){
  words[14]=1;words[15]=graphics.last_client;
  words[16]=graphics.send_calls;words[17]=graphics.send_success;
  words[18]=(graphics.requested?1U:0U)|(graphics.enabled?2U:0U)|
   (graphics.closed?4U:0U)|(graphics.port_present?8U:0U)|(graphics.callback_present?16U:0U);
 }
 i9100_power_budget_publish(i9100_cpu_load_diag,words);
}

class IOS7I9100Power : public IOPMPowerSource {
 OSDeclareDefaultStructors(IOS7I9100Power)
 IOMemoryDescriptor *device[4];IOMemoryMap *mapping[4];
 volatile uint8_t *regs[4];
 IOWorkLoop *loop;IOTimerEventSource *timer;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 IOTimerEventSource *dvfsTimer;
 IOMemoryDescriptor *dvfsCmuDesc;
 IOMemoryMap *dvfsCmuMap;
 volatile uint8_t *dvfsCmuRegs;
 unsigned dvfsEnabled;
 unsigned dvfsDownStreak;
 uint64_t dvfsLastIdleTicks;
 uint64_t dvfsLastWallNs;
 static void dvfsTick(OSObject *,IOTimerEventSource *);
 void dvfsStep(void);
#endif
 i9100_power_hw hw;i9100_power_state battery;
 unsigned polls;int lastReason;unsigned lastConnected,lastCharging;
 unsigned chargeProbe,chargeTest,chargeTestDone;
 bool supervisionStopped;
 struct i9100_low_battery_state lowBattery;
 uint64_t lastPowerSample;
 static void probeSleep(unsigned ms){IOSleep(ms);}
 static void delayMS(void *,unsigned ms){IOSleep(ms);}
 static uint32_t read32(void *,unsigned,unsigned);
 static void write32(void *,unsigned,unsigned,uint32_t);
 static void delay(void *,unsigned);
 static void enter(void *);static void leave(void *);
 static uint64_t now(void *);
 static void tick(OSObject *,IOTimerEventSource *);
 void sample(void);
 void stopSupervision(const char *,bool);
 void observeLowBattery(void);
public:
 virtual bool init(void);
 virtual bool start(IOService *);
 virtual void stop(IOService *);
 static IOReturn stopShared(OSObject *,void *,void *,void *,void *);
 virtual void free(void);
};
OSDefineMetaClassAndStructors(IOS7I9100Power,IOPMPowerSource)
bool IOS7I9100Power::init(void)
{
 if(!IOPMPowerSource::init())return false;
 bzero(device,sizeof(device));bzero(mapping,sizeof(mapping));bzero(regs,sizeof(regs));
 bzero(&battery,sizeof(battery));loop=0;timer=0;polls=0;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 dvfsTimer=0;dvfsCmuDesc=0;dvfsCmuMap=0;dvfsCmuRegs=0;dvfsEnabled=0;
 dvfsDownStreak=0;dvfsLastIdleTicks=0;dvfsLastWallNs=0;
#endif
 lastReason=999;lastConnected=lastCharging=0xffffffffU;
 chargeProbe=chargeTest=chargeTestDone=0;
 supervisionStopped=false;
 lowBattery=(struct i9100_low_battery_state){0};
 lastPowerSample=0;
 hw.cookie=this;hw.read32=read32;hw.write32=write32;hw.delay_us=delay;
 hw.enter=enter;hw.leave=leave;return true;
}
uint32_t IOS7I9100Power::read32(void *cookie,unsigned region,unsigned off)
{
 IOS7I9100Power *s=(IOS7I9100Power *)cookie;
 if(region>=4 || !s->regs[region] || (off&3U) || off>=(region==2?0x10000U:4096U))return 0xffffffffU;
 __asm__ volatile("dsb sy" ::: "memory");
 uint32_t value=*(volatile uint32_t *)(s->regs[region]+off);
 __asm__ volatile("dsb sy" ::: "memory");return value;
}
void IOS7I9100Power::write32(void *cookie,unsigned region,unsigned off,uint32_t value)
{
 IOS7I9100Power *s=(IOS7I9100Power *)cookie;
 if(region>=4 || !s->regs[region] || (off&3U) || off>=(region==2?0x10000U:4096U))return;
 *(volatile uint32_t *)(s->regs[region]+off)=value;
 __asm__ volatile("dsb sy" ::: "memory");
}
void IOS7I9100Power::delay(void *,unsigned us){IODelay(us);}
extern "C" {
volatile uint32_t sc03e_pmic_bus_lock = 0U;
}
void IOS7I9100Power::enter(void *)
{
 _disable_preemption();
 while(__sync_lock_test_and_set(&sc03e_pmic_bus_lock, 1U))
  __asm__ volatile("yield" ::: "memory");
}
void IOS7I9100Power::leave(void *)
{
 __sync_lock_release(&sc03e_pmic_bus_lock);
 _enable_preemption();
}
uint64_t IOS7I9100Power::now(void *){return mach_absolute_time();}
bool IOS7I9100Power::start(IOService *provider)
{
 if(!IOPMPowerSource::start(provider))return false;
 boot_args *args=(boot_args *)PE_state.bootArgs;
 if(!args || args->machineType!=0xdc4U)return false;
 /* Exynos4210 ADC is 0x13910000, NOT Exynos4412's 0x126c0000. */
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 const uint32_t address[4]={0x11400000U,0x11000000U,0x10030000U,0x126c0000U};
#else
 const uint32_t address[4]={0x11400000U,0x11000000U,0x10030000U,0x13910000U};
#endif
 for(unsigned n=0;n<4;n++){
  device[n]=IOMemoryDescriptor::withPhysicalAddress(address[n],n==2?0x10000U:4096U,kIODirectionInOut);
  mapping[n]=device[n]?device[n]->map(kIOMapInhibitCache):0;
  if(!mapping[n] || !mapping[n]->getAddress())return false;
  regs[n]=(volatile uint8_t *)mapping[n]->getAddress();
 }
 unsigned revision=0xffffffffU;
 if(!PE_parse_boot_argn("i9100rev",&revision,sizeof(revision)))revision=i9100_power_revision(&hw);
 i9100_power_revision_value=revision;
 PE_parse_boot_argn("i9100chargediag",&chargeProbe,sizeof(chargeProbe));
 PE_parse_boot_argn("i9100chargeprobe",&chargeTest,sizeof(chargeTest));
 i9100_power_io io={};
 io.cookie=&hw;io.pmic_read=i9100_power_pmic_read;io.pmic_write=i9100_power_pmic_write;
 io.muic_read=i9100_power_muic_read;io.muic_write=i9100_power_muic_write;
 io.fuel_read=i9100_power_fuel_read;io.adc_read=i9100_power_adc_read;
 io.sub_read=i9100_power_sub_read;io.sub_enable=i9100_power_sub_enable;io.now_ns=now;
 io.delay_ms=delayMS;
 int result=i9100_power_init(&battery,&io,revision);
 i9100_power_reason=result;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 /* Route MAX77693 MUIC D+/D- analog switch to AP_USB (CTRL1=0x09, CTRL2 CPEn=1/LOWPWD=0)
  * so Exynos 4412 DWC2 OTG reaches the host USB port even after non-Download boot. */
 {
  uint8_t c1=0,c2=0,c1a=0,c2a=0;
  int r1=i9100_power_muic_read(&hw,0x0c,&c1);
  int r2=i9100_power_muic_read(&hw,0x0d,&c2);
  if(r1) (void)i9100_power_muic_write(&hw,0x0c,(uint8_t)((c1 & ~0x3fU) | 0x09U));
  if(r2) (void)i9100_power_muic_write(&hw,0x0d,(uint8_t)((c2 & ~0x05U) | 0x04U));
  (void)i9100_power_muic_read(&hw,0x0c,&c1a);
  (void)i9100_power_muic_read(&hw,0x0d,&c2a);
  IOLog("SC03E MUIC AP_USB: CTRL1 %02x->%02x CTRL2 %02x->%02x (ok=%d/%d)\n",c1,c1a,c2,c2a,r1,r2);
 }
 /* Power up Melfas touchscreen rails via MAX77686 LDO23 (3.3V "touch", 0x56) and
  * LDO24 (1.8V "touch_1.8v", 0x57) before IOS7LeoHIDTouch probes 0x48 on GPA1[2:3].
  * Also power WM1811 DBVDD1 (LDO3 1.8V, 0x42=0xd4) and MAX77686 32.768 kHz LPO
  * (0x7f=0x07) required by WM1811 MCLK2 and BCM4334 Wi-Fi/BT! */
 {
  uint8_t l23=0,l24=0,l23a=0,l24a=0,l3=0,clk32=0,r7e=0,l1=0,l4=0,l21=0;
  extern volatile uint8_t sc03e_pmic_diag[8];
  extern volatile uint8_t sc03e_pmic_ldos[26];
  int ok23=i9100_sc03e_max77686_read(&hw,0x56,&l23);
  int ok24=i9100_sc03e_max77686_read(&hw,0x57,&l24);
  if(ok23) (void)i9100_sc03e_max77686_write(&hw,0x56,0xf2U); /* 3.3V ON */
  if(ok24) (void)i9100_sc03e_max77686_write(&hw,0x57,0xd4U); /* 1.8V ON */
  (void)i9100_sc03e_max77686_write(&hw,0x42,0xd4U); /* LDO3 1.8V WM1811 DBVDD1 */
  (void)i9100_sc03e_max77686_write(&hw,0x54,0xe8U); /* LDO21 2.8V matching Stock Android */
  /* Match exact Stock SC-03E Android MAX77686 REG_32KHZ (0x7F) = 0x0F!
   * Bit 3 (0x08) MUST stay set alongside bits 0..2 (AP/CP/PMIC 32.768 kHz LPO),
   * otherwise BCM4334 BT never receives 32kHz LPO and stays dead on BT_EN=1. */
  (void)i9100_sc03e_max77686_write(&hw,0x7f,0x0fU);
  for(unsigned li=0; li<26U; li++){
   uint8_t lv=0;
   if(i9100_sc03e_max77686_read(&hw,0x40U+li,&lv)) sc03e_pmic_ldos[li]=lv;
  }
  (void)i9100_sc03e_max77686_read(&hw,0x56,&l23a);
  (void)i9100_sc03e_max77686_read(&hw,0x57,&l24a);
  (void)i9100_sc03e_max77686_read(&hw,0x42,&l3);
  (void)i9100_sc03e_max77686_read(&hw,0x7f,&clk32);
  (void)i9100_sc03e_max77686_read(&hw,0x7e,&r7e);
  (void)i9100_sc03e_max77686_read(&hw,0x40,&l1);
  (void)i9100_sc03e_max77686_read(&hw,0x43,&l4);
  (void)i9100_sc03e_max77686_read(&hw,0x54,&l21);
  sc03e_pmic_clk32_rb = clk32;
  sc03e_pmic_diag[0] = l1; sc03e_pmic_diag[1] = l3; sc03e_pmic_diag[2] = l4;
  sc03e_pmic_diag[3] = l21; sc03e_pmic_diag[4] = r7e; sc03e_pmic_diag[5] = clk32;
  if(ok23 || ok24) IODelay(150000);
  IOLog("SC03E PMIC LDO: L23 %02x->%02x L24 %02x->%02x L1=%02x L3=%02x L4=%02x L21=%02x 7E=%02x CLK32=%02x\n",
   l23,l23a,l24,l24a,l1,l3,l4,l21,r7e,clk32);
 }
 IOLog("I9100 POWER rev=%u controller=MAX77693+MAX17047 init=%d (SC-03E USB/TA charging enabled)\n",
  revision,result);
 IOLog("SC03E CHG_INIT int_ok=%02x d0=%02x d1=%02x d2=%02x c0=%02x c1=%02x c2=%02x c3=%02x c4=%02x c6=%02x c9=%02x mu=%02x fl=%02x cur=%d avg=%d\n",
  i9100_sc03e_chg_init[2],i9100_sc03e_chg_init[3],i9100_sc03e_chg_init[4],i9100_sc03e_chg_init[5],
  i9100_sc03e_chg_init[7],i9100_sc03e_chg_init[8],i9100_sc03e_chg_init[9],i9100_sc03e_chg_init[10],
  i9100_sc03e_chg_init[11],i9100_sc03e_chg_init[13],i9100_sc03e_chg_init[16],i9100_sc03e_chg_init[22],
  i9100_sc03e_chg_init[23],(int)i9100_sc03e_current_ma,(int)i9100_sc03e_avg_current_ma);
#else
 IOLog("I9100 POWER rev=%u controller=%s init=%d (USB rate, thermal ADC%u)\n",
  revision,battery.use_sub?"MAX8922":"MAX8997",result,battery.use_sub?7:6);
#endif
 if(result)return false;
 (void)i9100_cpu_boost_1200mhz(&hw);
 /* Preserve the same insertion's protected elapsed period across a supervised
  * loader boot. The handoff is evidence, never a substitute for sample(). */
 unsigned adopted=I9100_CHARGE_ADOPT_NONE;
 int lpm_handoff=0;
 if(PE_parse_boot_argn("i9100lpmloader",&lpm_handoff,sizeof(lpm_handoff)) && lpm_handoff==1){
  DTEntry chosen=0;void *record=0;unsigned record_bytes=0;
  if(DTLookupEntry(0,"/chosen",&chosen)==kSuccess &&
     DTGetProperty(chosen,I9100_CHARGE_HANDOFF_PROPERTY,&record,&record_bytes)==kSuccess)
   adopted=i9100_charge_adopt(&battery,record,record_bytes,now(0));
 }
 i9100_charge_adopt_diag[1]=adopted;i9100_charge_adopt_diag[2]=revision;
 i9100_charge_adopt_diag[3]=(uint32_t)battery.charge_start;
 i9100_charge_adopt_diag[4]=(uint32_t)(battery.charge_start>>32);
 i9100_charge_adopt_diag[5]=battery.full;i9100_charge_adopt_diag[6]=battery.timeout;
 i9100_charge_adopt_diag[7]=battery.recharging;
 uint64_t adopted_now=now(0);
 i9100_charge_adopt_diag[8]=(uint32_t)adopted_now;
 i9100_charge_adopt_diag[9]=(uint32_t)(adopted_now>>32);
 i9100_charge_adopt_diag[10]=battery.enabled;
 i9100_charge_adopt_diag[11]=(uint32_t)battery.charge_elapsed_base;
 i9100_charge_adopt_diag[12]=(uint32_t)(battery.charge_elapsed_base>>32);
 __sync_synchronize();i9100_charge_adopt_diag[15]=1;
 if(adopted!=I9100_CHARGE_ADOPT_NONE)
  IOLog("I9100 POWER handoff=%u inherited_full=%u inherited_timeout=%u recharge=%u\n",
   adopted,battery.full,battery.timeout,battery.recharging);
 loop=IOWorkLoop::workLoop();timer=IOTimerEventSource::timerEventSource(this,tick);
 if(!loop || !timer || loop->addEventSource(timer)!=kIOReturnSuccess)return false;
 setName("IOS7I9100Battery");setProperty("Built-In",true);
 setProperty("BatteryHardwareRevision",revision,32);
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 setProperty("ChargerController","MAX77693");
 setProperty("FuelGauge","MAX17047");setProperty("ChargingPolicy","MAX77693 USB/TA soft-ramp; 4.35V CV; thermal and voltage checks");
#else
 setProperty("ChargerController",battery.use_sub?"MAX8922":"MAX8997");
 setProperty("FuelGauge","MAX17042");setProperty("ChargingPolicy","USB rate; 4.2V; thermistor and voltage checks");
#endif
 setMaxCapacity(100);setTimeRemaining(-1);
 sample();
 if(timer->setTimeoutMS(5000)!=kIOReturnSuccess){
  stopSupervision("initial timer arm failed",true);return false;
 }
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 {
  uint8_t b2c=0U, b2d=0U;
  int okc=i9100_sc03e_max77686_read(&hw,SC03E_MAX77686_BUCK2CTRL1,&b2c);
  int okd=i9100_sc03e_max77686_read(&hw,SC03E_MAX77686_BUCK2DVS1,&b2d);
  i9100_sc03e_cpufreq_diag.probed=(okc && okd)?1U:0U;
  i9100_sc03e_cpufreq_diag.buck2_ctrl_boot=b2c;
  i9100_sc03e_cpufreq_diag.buck2_dvs_boot=b2d;
  i9100_sc03e_cpufreq_diag.buck2_dvs_cur=b2d;
  i9100_sc03e_cpufreq_diag.cur_mhz=i9100_cpu_hw_diag.armclk_mhz;
  i9100_sc03e_cpufreq_diag.apll_con0=i9100_cpu_hw_diag.apll_con0;
  i9100_sc03e_cpufreq_diag.clk_div_cpu0=i9100_cpu_hw_diag.clk_div_cpu0;
  dvfsCmuDesc=IOMemoryDescriptor::withPhysicalAddress(I9100_CMU_CPU_PA,0x1000U,kIODirectionInOut);
  dvfsCmuMap=dvfsCmuDesc?dvfsCmuDesc->map(kIOMapInhibitCache):0;
  if(dvfsCmuMap && dvfsCmuMap->getAddress()){
   dvfsCmuRegs=(volatile uint8_t *)dvfsCmuMap->getAddress();
   __asm__ volatile("dsb sy" ::: "memory");
   i9100_sc03e_cpufreq_diag.div1_boot=*(volatile uint32_t *)(dvfsCmuRegs+I9100_CMU_CLK_DIV_CPU1_OFF);
  }
  unsigned req=0U;
  if(PE_parse_boot_argn("sc03ecpufreq",&req,sizeof(req)) && req==1U && okc && okd &&
     dvfsCmuRegs && b2d>=SC03E_MAX77686_BUCK2_MIN_SAFE && b2d<=SC03E_MAX77686_BUCK2_MAX_SAFE){
   dvfsTimer=IOTimerEventSource::timerEventSource(this,dvfsTick);
   if(dvfsTimer && loop->addEventSource(dvfsTimer)==kIOReturnSuccess){
    dvfsEnabled=1U;
    i9100_sc03e_cpufreq_diag.enabled=1U;
    clock_sec_t ds=0; clock_usec_t du=0;
    clock_get_system_microtime(&ds,&du);
    dvfsLastWallNs=(uint64_t)ds*1000000000ULL+(uint64_t)du*1000ULL;
    dvfsLastIdleTicks=(uint64_t)i9100_idle_wait_diag[3] | ((uint64_t)i9100_idle_wait_diag[4]<<32);
    (void)dvfsTimer->setTimeoutMS(400);
   }
  }
  IOLog("SC03E CPUFREQ probe ok=%d/%d BUCK2CTRL1=%02x BUCK2DVS1=%02x (%umV) cur=%uMHz dvfs=%u\n",
   okc,okd,b2c,b2d,600U+(b2d*25U)/2U,i9100_cpu_hw_diag.armclk_mhz,dvfsEnabled);
 }
#endif
 int lpm_supported=0;
 if(PE_parse_boot_argn("i9100lpmloader",&lpm_supported,4) && lpm_supported==1){
  if(!i9100_lpm_poweroff_call)
   i9100_lpm_poweroff_call=thread_call_allocate(i9100_lpm_poweroff_worker,0);
  __sync_synchronize();i9100_lpm_poweroff_ready=i9100_lpm_poweroff_call!=0;
  lowBattery.enabled=1;
 }
 observeLowBattery();
 const i9100_power_haptic_ops haptic={i9100_power_haptic_config_read,i9100_power_haptic_config_write,1};
 return !i9100_power_shared_enabled()||!i9100_power_shared_publish_haptic(this,&hw,&haptic);
}
void IOS7I9100Power::observeLowBattery(void)
{
 uint64_t measured=mach_absolute_time();
 const struct i9100_power_state *fresh=lastPowerSample && measured>=lastPowerSample &&
  measured-lastPowerSample<=7500000000ULL?&battery:0;
 i9100_low_battery_update(&lowBattery,fresh,lastPowerSample);
 if(lowBattery.admitted && !lowBattery.submitted && i9100_lpm_poweroff_ready &&
    OSCompareAndSwap(0,2,&i9100_lpm_poweroff_request)){
  lowBattery.submitted=1;lowBattery.submitted_ns=measured;
  lowBattery.trigger_percent=battery.percent;lowBattery.trigger_mv=battery.millivolts;
  /* Revoke new maintenance halts during this already queued shutdown.
   * An older USB ACK may still finish, but cannot schedule a second worker. */
  i9100_lpm_poweroff_ready=0;
  IOLog("I9100 POWER low battery reserve: soc=%u mv=%u route=NORMAL_HALT\n",
   battery.percent,battery.millivolts);
  /* Use the successful maintenance poweroff path. BSD sync/unmount remains
   * ordinary; connected USB routes its final halt to standalone charging. */
  thread_call_enter(i9100_lpm_poweroff_call);
 }
 i9100_low_battery_publish(i9100_low_battery_retreat_diag,&lowBattery,&battery,
  i9100_lpm_poweroff_request);
}
void IOS7I9100Power::sample(void)
{
 if(i9100_lpm_poweroff_ready && OSCompareAndSwap(1,2,&i9100_lpm_poweroff_request))
  thread_call_enter(i9100_lpm_poweroff_call);
 (void)i9100_power_poll(&battery);polls++;
 lastPowerSample=mach_absolute_time();
 /* Preserve exact policy clocks for a normal halt into the same cable's
  * charger. The final PE hook seals this stable publication without IO. */
 struct I9100ChargeEpoch epoch;
 uint64_t rtc_seconds=0,rtc_began=mach_absolute_time();
 unsigned rtc_valid=i9100_power_rtc_seconds(&hw,&rtc_seconds);
 uint64_t rtc_finished=mach_absolute_time();
 rtc_valid=rtc_valid && rtc_finished>=rtc_began && rtc_finished-rtc_began<=500000000ULL;
 i9100_charge_epoch_encode(&epoch,&battery,rtc_finished,polls,rtc_valid,rtc_seconds);
 i9100_power_epoch_publish(&epoch);
 if(chargeProbe==1 && chargeTest==1 && !chargeTestDone && polls>=90){
  chargeTestDone=1;
  i9100_charge_probe(&battery,&hw,polls,probeSleep);
 }
 if(chargeProbe==1 && (polls==1 || polls%30==0)){
  i9100_charge_snapshot(&battery,&hw,polls,mach_absolute_time());
  i9100_cpu_budget_sample(polls);
 }
 i9100_power_valid=battery.valid;i9100_power_percent=battery.percent;
 i9100_power_mv=battery.millivolts;i9100_power_connected=battery.connected;
 i9100_power_charging=battery.charging;i9100_power_temp=battery.temperature_deci_c;
 i9100_power_reason=battery.reason;
 i9100_power_stop_uncertain=battery.stop_uncertain;
 i9100_power_policy[0]=1;i9100_power_policy[1]=battery.enabled;
 i9100_power_policy[2]=battery.full;i9100_power_policy[3]=battery.timeout;
 i9100_power_policy[4]=battery.recharging;i9100_power_policy[5]=battery.recharge_low_count;
 i9100_power_policy[6]=(uint32_t)battery.charge_start;i9100_power_policy[7]=(uint32_t)(battery.charge_start>>32);
 i9100_power_policy[8]=(uint32_t)battery.charge_refresh;i9100_power_policy[9]=(uint32_t)(battery.charge_refresh>>32);
 setExternalChargeCapable(battery.valid && battery.connected && battery.present);
 setIsCharging(battery.valid && battery.charging);
 if(battery.valid){
  setExternalConnected(battery.connected);setBatteryInstalled(battery.present);
  setCurrentCapacity(battery.percent);setVoltage(battery.millivolts);
  setAtWarnLevel(battery.percent<=15);setAtCriticalLevel(battery.percent<=5);
 }
 setProperty("MeasurementsValid",battery.valid!=0);
 setProperty("TemperatureDeciC",(uint32_t)battery.temperature_deci_c,32);
 setProperty("ThermistorADC",battery.adc,32);
 setProperty("ChargingControlEnabled",battery.enabled!=0);
 setProperty("ChargingStopReason",(uint32_t)battery.reason,32);
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 setProperty("InstantAmperage",(uint32_t)battery.current_ma,32);
 setProperty("AverageAmperage",(uint32_t)battery.avg_current_ma,32);
 setProperty("SoftRegulationActive",battery.sc03e_soft_reg!=0);
#endif
 updateStatus();
 if(polls==1 || battery.reason!=lastReason || battery.connected!=lastConnected ||
  battery.charging!=lastCharging || polls%60==0){
  IOLog("I9100 POWER valid=%u soc=%u mv=%u temp=%d adc=%u cable=%u ct=%u en=%u charging=%u reason=%d errors=%u\n",
   battery.valid,battery.percent,battery.millivolts,battery.temperature_deci_c,battery.adc,
   battery.connected,battery.cable_type,battery.enabled,battery.charging,battery.reason,battery.errors);
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
  IOLog("SC03E CHG int_ok=%02x d0=%02x d1=%02x d2=%02x c0=%02x c1=%02x c2=%02x c3=%02x c4=%02x c6=%02x c9=%02x mu=%02x fl=%02x cur=%d avg=%d soft=%u\n",
   i9100_sc03e_chg_live[2],i9100_sc03e_chg_live[3],i9100_sc03e_chg_live[4],i9100_sc03e_chg_live[5],
   i9100_sc03e_chg_live[7],i9100_sc03e_chg_live[8],i9100_sc03e_chg_live[9],i9100_sc03e_chg_live[10],
   i9100_sc03e_chg_live[11],i9100_sc03e_chg_live[13],i9100_sc03e_chg_live[16],i9100_sc03e_chg_live[22],
   i9100_sc03e_chg_live[23],battery.current_ma,battery.avg_current_ma,battery.sc03e_soft_reg);
#endif
  lastReason=battery.reason;lastConnected=battery.connected;lastCharging=battery.charging;
 }
 /* Keep a full RAM snapshot each sample without logging ordinary traffic
  * progress every second. Connection/fault transitions remain immediate. */
 i9100_power_cdc_report();
}
void IOS7I9100Power::stopSupervision(const char *cause,bool notify)
{
 /* Failed start, timer and departing source revoke the same live evidence.
  * Preserve the first hardware stop result, including uncertain readback,
  * so immediate teardown cannot silently turn it into success. */
 if(supervisionStopped)return;
 supervisionStopped=true;
 (void)i9100_power_stop(&battery);
 battery.valid=0;battery.reason=I9100_POWER_IO;
 i9100_power_valid=0;i9100_power_charging=0;i9100_power_reason=I9100_POWER_IO;
 i9100_power_stop_uncertain=battery.stop_uncertain;i9100_lpm_poweroff_ready=0;
 struct I9100ChargeEpoch epoch;
 i9100_charge_epoch_encode(&epoch,&battery,mach_absolute_time(),polls,0,0);
 i9100_power_epoch_publish(&epoch);
 if(notify){setIsCharging(false);setProperty("MeasurementsValid",false);updateStatus();}
 IOLog("I9100 POWER supervision ended (%s); stop_confirmed=%u, charger supervision unavailable\n",
  cause,battery.stop_uncertain?0U:1U);
}
void IOS7I9100Power::tick(OSObject *owner,IOTimerEventSource *timer)
{
 IOS7I9100Power *s=OSDynamicCast(IOS7I9100Power,owner);
 if(!s || s->supervisionStopped)return;
 s->sample();
 if(timer->setTimeoutMS(5000)!=kIOReturnSuccess){
  s->stopSupervision("timer rearm failed",true);
 }else s->observeLowBattery();
}
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
void IOS7I9100Power::dvfsStep(void)
{
 if(!dvfsEnabled || !dvfsCmuRegs || supervisionStopped)return;
 clock_sec_t ds=0; clock_usec_t du=0;
 clock_get_system_microtime(&ds,&du);
 uint64_t ns=(uint64_t)ds*1000000000ULL+(uint64_t)du*1000ULL;
 uint32_t s0=0,lo=0,hi=0;
 for(unsigned tries=0;tries<4;tries++){
  s0=i9100_idle_wait_diag[1];
  if(s0&1U)continue;
  __sync_synchronize();
  lo=i9100_idle_wait_diag[3];hi=i9100_idle_wait_diag[4];
  __sync_synchronize();
  if(i9100_idle_wait_diag[1]==s0)break;
 }
 if(s0&1U)return;
 uint64_t idle_ticks=(uint64_t)lo | ((uint64_t)hi<<32);
 uint64_t dt_ns=ns>dvfsLastWallNs?ns-dvfsLastWallNs:0ULL;
 uint64_t di_ticks=idle_ticks>=dvfsLastIdleTicks?idle_ticks-dvfsLastIdleTicks:0ULL;
 dvfsLastWallNs=ns; dvfsLastIdleTicks=idle_ticks;
 if(dt_ns<100000000ULL)return;
 /* Convert 24 MHz MCT WFI ticks to nanoseconds without floating point. */
 uint64_t idle_ns=(di_ticks*1000ULL)/24ULL;
 if(idle_ns>dt_ns)idle_ns=dt_ns;
 uint32_t busy_pct=(uint32_t)(((dt_ns-idle_ns)*100ULL)/dt_ns);
 i9100_sc03e_cpufreq_diag.dvfs_ticks++;
 i9100_sc03e_cpufreq_diag.last_busy_pct=busy_pct;
 uint32_t cur_mhz=i9100_sc03e_cpufreq_diag.cur_mhz?i9100_sc03e_cpufreq_diag.cur_mhz:800U;
 uint32_t next_mhz=i9100_sc03e_cpufreq_pick_mhz(busy_pct,cur_mhz);
 /* Scale up immediately; require 5 consecutive idle windows (~2 s at 400 ms)
  * before scaling down to avoid I2C/APLL thrashing on brief pauses. */
 if(next_mhz<cur_mhz){
  dvfsDownStreak++;
  if(dvfsDownStreak<5U)return;
 }
 dvfsDownStreak=0U;
 if(next_mhz!=cur_mhz){
  struct i9100_cpu_boost_ctx ctx={&hw,dvfsCmuRegs};
  struct I9100CpuBoostIo io={
   &ctx,sc03e_dvfs_pmic_read,sc03e_dvfs_pmic_write,
   i9100_boost_cmu_read,i9100_boost_cmu_write,
   i9100_boost_delay_us,i9100_boost_irq_disable,i9100_boost_irq_restore,
   I9100_CPU_BOOST_POLL_LIMIT
  };
  (void)i9100_sc03e_cpufreq_set_mhz(&io,next_mhz,&i9100_sc03e_cpufreq_diag);
 }
}
void IOS7I9100Power::dvfsTick(OSObject *owner,IOTimerEventSource *t)
{
 IOS7I9100Power *s=OSDynamicCast(IOS7I9100Power,owner);
 if(!s || s->supervisionStopped || !s->dvfsEnabled)return;
 s->dvfsStep();
 (void)t->setTimeoutMS(400);
}
#endif
IOReturn IOS7I9100Power::stopShared(OSObject *owner,void *,void *,void *,void *)
{
 IOS7I9100Power *s=(IOS7I9100Power *)owner;
 if(s->timer){s->timer->disable();s->timer->cancelTimeout();}
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 if(s->dvfsTimer){s->dvfsTimer->disable();s->dvfsTimer->cancelTimeout();}
#endif
 if(s->battery.ready)s->stopSupervision("shared provider stopped",true);
 return kIOReturnSuccess;
}
void IOS7I9100Power::stop(IOService *provider)
{
 int revoked=i9100_power_shared_unpublish(this);
 if(revoked&&revoked!=I9100_SHARED_DISABLED)IOLog("I9100 shared power cleanup retained: %d\n",revoked);
 if(loop)(void)loop->runAction(stopShared,this);else (void)stopShared(this,0,0,0,0);
 IOPMPowerSource::stop(provider);
}
void IOS7I9100Power::free(void)
{
 (void)i9100_power_shared_unpublish(this);
 if(timer)timer->cancelTimeout();if(loop && timer)loop->removeEventSource(timer);
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 if(dvfsTimer)dvfsTimer->cancelTimeout();
 if(loop && dvfsTimer)loop->removeEventSource(dvfsTimer);
 if(dvfsTimer)dvfsTimer->release();
 if(dvfsCmuMap)dvfsCmuMap->release();
 if(dvfsCmuDesc)dvfsCmuDesc->release();
#endif
 if(battery.ready)stopSupervision("power source removed",false);
 if(timer)timer->release();if(loop)loop->release();
 for(unsigned n=0;n<4;n++){if(mapping[n])mapping[n]->release();if(device[n])device[n]->release();}
 IOPMPowerSource::free();
}
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
/* iOS 7.1.2 libMobileGestalt derives "gas-gauge-battery" from the presence
 * of AppleHDQGasGaugeControl in IORegistry. SC-03E has a live MAX17047 fuel
 * gauge published via IOS7I9100Power; expose the matching service so
 * Settings -> General -> Usage shows the Battery Percentage toggle and
 * SpringBoard can render numeric battery percentage. */
class AppleHDQGasGaugeControl : public IOService {
 OSDeclareDefaultStructors(AppleHDQGasGaugeControl)
public:
 virtual bool start(IOService *provider) {
  if(!IOService::start(provider))return false;
  setProperty("IOClass","AppleHDQGasGaugeControl");
  setProperty("FuelGauge","MAX17047");
  registerService();
  return true;
 }
};
OSDefineMetaClassAndStructors(AppleHDQGasGaugeControl,IOService)
#endif

void ios7i9100_register_power(IOService *platform)
{
 int enabled=1;
 (void)PE_parse_boot_argn("i9100power",&enabled,sizeof(enabled));
 if(!enabled){IOLog("I9100 POWER disabled by boot argument; no kernel charger control\n");return;}
 IOS7I9100Power *s=new IOS7I9100Power;if(!s)return;
 bool attached=s->init() && s->attach(platform);
 if(attached && s->start(platform)){
  s->registerService();
  IOLog("I9100 POWER published IOPMPowerSource\n");
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
  AppleHDQGasGaugeControl *gg=new AppleHDQGasGaugeControl;
  if(gg){
   if(gg->init() && gg->attach(s)){
    if(gg->start(s))IOLog("SC03E POWER published AppleHDQGasGaugeControl\n");
    else gg->detach(s);
   }
   gg->release();
  }
#endif
 }
 else if(attached){s->detach(platform);IOLog("I9100 POWER unavailable; check revision/bus diagnostics\n");}
 s->release();
}
#endif
