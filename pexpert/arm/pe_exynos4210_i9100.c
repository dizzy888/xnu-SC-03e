/* i9100 Exynos4210 PE (Galaxy S2 GT-I9100). HD2-architecture adaptation.
 * Validates loader handoff, maps FB/UART, installs GIC/MCT dispatch,
 * provides direct-FB display backend and fatal reporter.
 * Numeric addresses are factual Exynos 4210 hardware data. */
#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
#include <mach/mach_types.h>
#include <mach/host_info.h>
#include <pexpert/pexpert.h>
#include <pexpert/device_tree.h>
#include <pexpert/arm/boot.h>
#include <pexpert/arm/protos.h>
#include <pexpert/arm/i9100_handoff.h>
#include <pexpert/arm/i9100_entry.h>
#include <IOKit/IOPlatformExpert.h>
#include "i9100_timer.h"
#include "i9100_pmu_reset.h"
#include "i9100_wdt_reset.h"
#include "i9100_framebuffer_copy.h"
#include "i9100_scaled_frame.h"
#include "i9100_irq_pc_sample.h"
#include "../../iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/i9100_home_observation.h"
#include "../../iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/i9100_touch_observation.h"
#include <machine/machine_routines.h>
#include "i9100_panic_context.h"
#include "i9100_previous_boot.h"
#include "i9100_previous_charge_usb.h"
#include "i9100_previous_charge_clock.h"
#include "i9100_boot_source.h"
#include "i9100_cpu_hw_diag.h"
#include "../../iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/i9100_charge_epoch.h"
#include <kern/debug.h>
#include <kern/clock.h>
#include <mach/vm_param.h>

extern int switch_to_serial_console(void);
extern host_t host_self(void);
extern kern_return_t host_statistics64(host_t host, host_flavor_t flavor,
                                       host_info64_t info,
                                       mach_msg_type_number_t *count);
extern uint64_t sane_size;
extern unsigned int vm_page_free_count,vm_page_free_reserved,vm_page_free_target;
#include <vm/pmap.h>
extern vm_offset_t io_map_spec(vm_map_offset_t phys_addr, vm_size_t size, unsigned int flags);
extern void bcopy(const void *src, void *dest, size_t len);
extern void *kalloc(vm_size_t size);
extern int snprintf(char *buffer, size_t size, const char *format, ...);
#include "i9100_process_observation.h"
#include "../../iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/i9100_mali.h"
#define I9100_ABORT_IMPLEMENTATION 1
#include "i9100_abort_observation.h"
#include "i9100_irq_snapshot.h"
extern vm_offset_t pmap_pte(pmap_t map, vm_offset_t address);

#ifndef VM_WIMG_WTHRU
#define VM_WIMG_WTHRU         (VM_MEM_WRITE_THROUGH | VM_MEM_COHERENT | VM_MEM_GUARDED)
#endif

static volatile unsigned int *i9100_pixels;
vm_offset_t i9100_fb_map;
static vm_offset_t i9100_fimd_map;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
#define I9100_PANEL_W         720U
#define I9100_PANEL_H         1280U
#define I9100_PANEL_ROW       2880U
#define I9100_PANEL_BYTES     3686400U
#define I9100_PANEL_COLS      90U
#define I9100_TRACE_CELL_PA   0x5F000000U
#define I9100_HUD_ERR_Y       1216U
#define I9100_HUD_GPU_Y       1232U
#define I9100_HUD_BAT_Y       1248U
#define I9100_HUD_IRQ_Y       1264U
/* SC-03E drives s6e8aa0 in continuous RGB Video Mode over MIPI-DSIM0;
 * never poke the Exynos 4210 I80 command trigger register 0x11C001A4. */
#define I9100_FIMD_TRIGGER()  do { } while (0)
static unsigned int sc03e_active_win;
#else
#define I9100_PANEL_W         480U
#define I9100_PANEL_H         800U
#define I9100_PANEL_ROW       1920U
#define I9100_PANEL_BYTES     1536000U
#define I9100_PANEL_COLS      60U
#define I9100_TRACE_CELL_PA   0x7FFE0000U
#define I9100_HUD_ERR_Y       736U
#define I9100_HUD_GPU_Y       752U
#define I9100_HUD_BAT_Y       768U
#define I9100_HUD_IRQ_Y       784U
#define I9100_FIMD_TRIGGER()  do { if (i9100_fimd_map) *(volatile unsigned int *)(i9100_fimd_map + 0x1A4) = 3; } while (0)
#endif
#include "i9100_display_power.h"
#include "i9100_panel_spi.h"
#include "i9100_panel_sleep.h"
extern void IODelay(unsigned);
extern void IOSleep(unsigned);
extern unsigned int processor_avail_count;
static vm_offset_t i9100_panel_gpio;
static unsigned i9100_panel_sleep_enabled;
static struct i9100_panel_spi i9100_panel_spi;
static struct i9100_panel_sleep i9100_panel_sleep;
volatile uint32_t i9100_panel_sleep_diag[20]={2};
static uint32_t i9100_panel_gpio_read(void *cookie,unsigned off)
{__asm__ volatile("dsb sy" ::: "memory");return *(volatile uint32_t *)((vm_offset_t)cookie+off);}
static void i9100_panel_gpio_write(void *cookie,unsigned off,uint32_t value)
{*(volatile uint32_t *)((vm_offset_t)cookie+off)=value;__asm__ volatile("dsb sy" ::: "memory");}
static void i9100_panel_delay(void *cookie,unsigned us){(void)cookie;IODelay(us);}
static unsigned i9100_panel_enter(void *cookie)
{(void)cookie;return ml_set_interrupts_enabled(FALSE);}
static void i9100_panel_leave(void *cookie,unsigned enabled)
{(void)cookie;ml_set_interrupts_enabled((boolean_t)enabled);}
static int i9100_panel_read_byte(void *cookie,unsigned command,uint8_t *value)
{return i9100_panel_spi_read_byte(cookie,command,value);}
static int i9100_panel_command(void *cookie,unsigned command)
{return i9100_panel_spi_word(cookie,command);}
static uint32_t i9100_panel_scan_read(void *cookie)
{(void)cookie;return *(volatile uint32_t *)i9100_fimd_map;}
static void i9100_panel_scan_write(void *cookie,uint32_t value)
{(void)cookie;*(volatile uint32_t *)i9100_fimd_map=value;__asm__ volatile("dsb sy" ::: "memory");}
static void i9100_panel_wait(void *cookie,unsigned ms){(void)cookie;IOSleep(ms);}
static void i9100_panel_diag_publish(void)
{
 uint32_t fields[18]={i9100_panel_sleep_enabled,i9100_panel_sleep.qualified,i9100_panel_sleep.stage,
  i9100_panel_sleep.error,i9100_panel_sleep.cleanup_error,i9100_panel_sleep.mode,
  i9100_panel_sleep.commands,i9100_panel_sleep.requests,i9100_panel_sleep.saved_scanout,
  i9100_panel_sleep.owned_scanout,i9100_panel_sleep.id[0],i9100_panel_sleep.id[1],i9100_panel_sleep.id[2],i9100_panel_sleep.identity_reads,
  i9100_panel_sleep.recovery_attempts,i9100_panel_sleep.recovery_commands,
  i9100_fimd_map?i9100_panel_scan_read(0):0xffffffffU,0};
 ++i9100_panel_sleep_diag[1];__sync_synchronize();
 for(unsigned n=0;n<18;n++)i9100_panel_sleep_diag[n+2]=fields[n];
 __sync_synchronize();++i9100_panel_sleep_diag[1];__sync_synchronize();
}
volatile uint32_t i9100_display_power_diag[12]={1};
static struct i9100_display_power_state i9100_display_power_state;
static volatile uint32_t i9100_display_power_guard;
static uint32_t i9100_display_map_read(void *cookie)
{return *(volatile uint32_t *)cookie;}
static void i9100_display_map_write(void *cookie,uint32_t value)
{*(volatile uint32_t *)cookie=value;}
static void i9100_display_map_sync(void *cookie)
{
 /* This private callback's cookie is WIN0MAP (FIMD+0x180). I80 keeps its
  * last submitted image until TRIGCON at FIMD+0x1a4 receives its trigger;
  * a barrier and a successful WINMAP readback do not blank or wake it. */
 __asm__ volatile("dsb sy" ::: "memory");
#if !defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 *(volatile uint32_t *)((volatile uint8_t *)cookie+0x24U)=3;
 __asm__ volatile("dsb sy" ::: "memory");
#else
 (void)cookie;
#endif
}
unsigned ios7i9100_display_refresh_blocked(void)
{
 /* Queried under the physical display's shared workloop gate after the
  * hardware request completes. A failed transition can already have
  * blanked or faulted the panel; pacing must remain paused in that case. */
 __sync_synchronize();
 return i9100_display_power_state.blanked ||
  (i9100_panel_sleep_enabled==1 && i9100_panel_sleep.qualified && i9100_panel_sleep.stage==I9P_FAULT);
}
int ios7leo_display_power(uint32_t state)
{
 if(state>2 || !i9100_fimd_map)return 1;
 if(!__sync_bool_compare_and_swap(&i9100_display_power_guard,0,1))return 2;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 uint32_t win_off = (sc03e_active_win < 5U) ? (4U * sc03e_active_win) : 0U;
 struct i9100_display_power_io io={(void *)(i9100_fimd_map+0x180U+win_off),
  i9100_display_map_read,i9100_display_map_write,i9100_display_map_sync};
#else
 struct i9100_display_power_io io={(void *)(i9100_fimd_map+0x180),
  i9100_display_map_read,i9100_display_map_write,i9100_display_map_sync};
#endif
 uint32_t before=io.read(io.cookie);
 int result=0;
 if(i9100_panel_sleep_enabled==1){
  /* Same-core GPIO transactions are excluded for each tiny SPI word, and
   * waits remain ordinary thread sleeps. Never attempt this in IRQ/fatal
   * context or after SMP enable without a common bank ownership gate. */
  if(!i9100_panel_gpio || processor_avail_count!=1 || ml_at_interrupt_context() || !ml_get_interrupts_enabled()){
   result=1;
  }else if(i9100_panel_sleep.stage==I9P_UNQUALIFIED){
   if(i9100_panel_sleep.error || i9100_panel_probe(&i9100_panel_sleep))result=1;
  }
  if(!result){
   if(!state){
    result=i9100_display_power_change(&i9100_display_power_state,&io,0);
    if(!result && i9100_panel_sleep_change(&i9100_panel_sleep,0))result=1;
   }else{
    if(i9100_panel_sleep_change(&i9100_panel_sleep,1))result=1;
    if(!result)result=i9100_display_power_change(&i9100_display_power_state,&io,state);
   }
  }
  i9100_panel_diag_publish();
 }else result=i9100_display_power_change(&i9100_display_power_state,&io,state);
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 if (!result) {
  extern void sc03e_display_power_hook(uint32_t st);
  sc03e_display_power_hook(state);
 }
#endif
 i9100_display_power_diag[2]=state;i9100_display_power_diag[3]=result;
 i9100_display_power_diag[4]=before;i9100_display_power_diag[5]=io.read(io.cookie);
 i9100_display_power_diag[6]=i9100_display_power_state.blanked;
 i9100_display_power_diag[7]=i9100_display_power_state.saved_map;
 __sync_synchronize();i9100_display_power_diag[1]++;
 __sync_synchronize();i9100_display_power_guard=0;return result;
}
unsigned int i9100_fb_physical;
volatile struct I9100CpuHwDiag i9100_cpu_hw_diag = {
    I9100_CPU_HW_DIAG_MAGIC, I9100_CPU_HW_DIAG_VERSION,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U
};
static void i9100_cpu_hw_diag_sample(vm_offset_t pmu_base)
{
    uint32_t err = 0U, valid = 0U;
    vm_offset_t cmu_cpu = ml_io_map(0x10044000U, 0x1000U);
    if (cmu_cpu) {
        __asm__ volatile("dsb sy" ::: "memory");
        uint32_t apll = *(volatile uint32_t *)(cmu_cpu + 0x100U);
        uint32_t src  = *(volatile uint32_t *)(cmu_cpu + 0x200U);
        uint32_t div0 = *(volatile uint32_t *)(cmu_cpu + 0x500U);
        uint32_t apll_mhz = 0U, armclk_mhz = 0U;
        i9100_cpu_hw_calc_clocks(apll, src, div0, &apll_mhz, &armclk_mhz);
        i9100_cpu_hw_diag.apll_con0 = apll;
        i9100_cpu_hw_diag.clk_src_cpu = src;
        i9100_cpu_hw_diag.clk_div_cpu0 = div0;
        i9100_cpu_hw_diag.apll_fout_mhz = apll_mhz;
        i9100_cpu_hw_diag.armclk_mhz = armclk_mhz;
        valid |= I9100_CPU_HW_OK_CMU;
    } else {
        err |= I9100_CPU_HW_ERR_CMU_MAP;
    }
    if (pmu_base) {
        __asm__ volatile("dsb sy" ::: "memory");
        i9100_cpu_hw_diag.arm_core1_status = *(volatile uint32_t *)(pmu_base + 0x2084U);
        valid |= I9100_CPU_HW_OK_PMU;
    } else {
        err |= I9100_CPU_HW_ERR_PMU_MAP;
    }
    vm_offset_t scu = ml_io_map(0x10500000U, 0x1000U);
    if (scu) {
        __asm__ volatile("dsb sy" ::: "memory");
        i9100_cpu_hw_diag.scu_ctrl = *(volatile uint32_t *)(scu + 0x000U);
        i9100_cpu_hw_diag.scu_config = *(volatile uint32_t *)(scu + 0x004U);
        valid |= I9100_CPU_HW_OK_SCU;
    } else {
        err |= I9100_CPU_HW_ERR_SCU_MAP;
    }
    vm_offset_t pl310 = ml_io_map(0x10502000U, 0x1000U);
    if (pl310) {
        __asm__ volatile("dsb sy" ::: "memory");
        i9100_cpu_hw_diag.pl310_cache_id = *(volatile uint32_t *)(pl310 + 0x000U);
        i9100_cpu_hw_diag.pl310_ctrl = *(volatile uint32_t *)(pl310 + 0x100U);
        i9100_cpu_hw_diag.pl310_aux_ctrl = *(volatile uint32_t *)(pl310 + 0x104U);
        valid |= I9100_CPU_HW_OK_PL310;
    } else {
        err |= I9100_CPU_HW_ERR_PL310_MAP;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    i9100_cpu_hw_diag.error_mask = err;
    i9100_cpu_hw_diag.valid_mask = valid;
    __asm__ volatile("dsb sy" ::: "memory");
}
/* Opt-in zero-copy scanout state (display_zc=0 by default: 100% legacy bcopy). */
static unsigned int i9100_display_zc_enabled;
static unsigned int i9100_scanout_pa;
static unsigned int i9100_scanout_stride = I9100_PANEL_ROW;
static volatile unsigned int i9100_zc_quarantined;
static volatile unsigned int i9100_zc_presents;
static volatile unsigned int i9100_zc_fallbacks;
static volatile unsigned int i9100_zc_timeouts;
static volatile uint32_t sc03e_fimd_spinlock;
static inline void sc03e_fimd_lock(void)
{
 while (__sync_lock_test_and_set(&sc03e_fimd_spinlock, 1U))
  __asm__ volatile("yield" ::: "memory");
}
static inline void sc03e_fimd_unlock(void)
{
 __sync_lock_release(&sc03e_fimd_spinlock);
}

static void i9100_fimd_program_win0_unlocked(uint32_t phys_addr, uint32_t stride)
{
 uint32_t offsize = (stride > I9100_PANEL_ROW) ? (stride - I9100_PANEL_ROW) : 0U;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 uint32_t w = sc03e_active_win < 5U ? sc03e_active_win : 0U;
 uint32_t prot = 1U << (10U + w);
 uint32_t ch = 1U << w;
 uint32_t sc = (*(volatile unsigned int *)(i9100_fimd_map + 0x34)) | ch;
 *(volatile unsigned int *)(i9100_fimd_map + 0x34) = sc | prot;
 *(volatile unsigned int *)(i9100_fimd_map + 0xA0 + 8U * w) = phys_addr;
 *(volatile unsigned int *)(i9100_fimd_map + 0xD0 + 8U * w) = phys_addr + stride * I9100_PANEL_H;
 *(volatile unsigned int *)(i9100_fimd_map + 0x100 + 4U * w) = I9100_PANEL_ROW | ((offsize & 0x1FFFU) << 13);
 __asm__ volatile("dsb sy" ::: "memory");
 *(volatile unsigned int *)(i9100_fimd_map + 0x34) = sc & ~prot;
#else
 *(volatile unsigned int *)(i9100_fimd_map + 0x34) = (1U << 10) | 1U;
 *(volatile unsigned int *)(i9100_fimd_map + 0xA0) = phys_addr;
 *(volatile unsigned int *)(i9100_fimd_map + 0xD0) = phys_addr + stride * 800U;
 *(volatile unsigned int *)(i9100_fimd_map + 0x100) = 1920U | ((offsize & 0x1FFFU) << 13);
 __asm__ volatile("dsb sy" ::: "memory");
 *(volatile unsigned int *)(i9100_fimd_map + 0x34) = 1U;
#endif
 __asm__ volatile("dsb sy" ::: "memory");
 i9100_scanout_pa = phys_addr;
 i9100_scanout_stride = stride;
}

static void i9100_fimd_restore_fb_locked(void)
{
 if (!i9100_fimd_map || !i9100_fb_physical) return;
 if (i9100_scanout_pa == i9100_fb_physical && i9100_scanout_stride == I9100_PANEL_ROW) return;
 boolean_t irq = ml_set_interrupts_enabled(FALSE);
 sc03e_fimd_lock();
 i9100_fimd_program_win0_unlocked(i9100_fb_physical, I9100_PANEL_ROW);
 sc03e_fimd_unlock();
 ml_set_interrupts_enabled(irq);
}
static volatile unsigned int i9100_graphics_owner, i9100_fatal_active;
static unsigned int i9100_stage;
static volatile unsigned int i9100_console_count;
static volatile unsigned int i9100_fatal_category;
static volatile unsigned int i9100_fatal_state[8];
static unsigned int i9100f_cx, i9100f_cy;
static int i9100f_remapped, i9100f_wiped;
volatile int i9100_panel_console_enabled = 1;
static unsigned int i9100_panic_text_mode;
static unsigned int i9100_panic_header_frozen, i9100_fatal_callsite;
static unsigned int i9100_panic_text_len, i9100_panic_text_truncated;
static unsigned int i9100_panic_reason, i9100_panic_reason_known;
static char i9100_panic_text[768];

void ios7i9100_fast_putc(char c);
void ios7i9100_panic_text_putc(char c);
void i9100_usbcdc_putc(char c);
void i9100_usbcdc_setmap(void);
static void i9100_puts(const char *s);
static void i9100_puthex(unsigned int v);

/* Independent of USB/printf: PMU INFORM6/7 and a reserved top-DRAM
 * record survive a warm reset. Map once while VM services are usable;
 * fatal paths only write existing mappings and never allocate. */
static vm_offset_t i9100_trace_pmu, i9100_trace_cell;
uint32_t i9100_previous_charge_usb_diag[I9100_PREVIOUS_CHARGE_USB_WORDS]={1};
uint32_t i9100_previous_charge_clock_diag[I9100_PREVIOUS_CHARGE_CLOCK_WORDS]={1};
/* Keep the complete bounded publication distinct from the rest of PE init.
 * It uses only the already mapped page and BSS, never USB/clock/fault recovery. */
static void __attribute__((noinline)) i9100_capture_charge_clock_boot(void)
{
    i9100_previous_charge_clock_capture(i9100_previous_charge_clock_diag,
        (const volatile uint32_t *)i9100_trace_cell);
}
struct I9100PreviousBoot i9100_previous_boot;
struct I9100BootSource i9100_boot_source;
volatile unsigned i9100_copypv_last[8];
void ios7i9100_copypv_observe(unsigned source_low,unsigned source_high,
    unsigned sink_low,unsigned sink_high,unsigned bytes,unsigned flags,unsigned caller)
{
    unsigned mask;
    __asm__ volatile("mrs %0,cpsr\n\tcpsid if" : "=r"(mask) :: "memory");
    unsigned next=i9100_copypv_last[0]+1U;
    i9100_copypv_last[0]=0;
    i9100_copypv_last[1]=source_low;i9100_copypv_last[2]=source_high;
    i9100_copypv_last[3]=sink_low;i9100_copypv_last[4]=sink_high;
    i9100_copypv_last[5]=bytes;i9100_copypv_last[6]=flags;i9100_copypv_last[7]=caller;
    i9100_copypv_last[0]=next ? next : 1U;
    __asm__ volatile("msr cpsr_c,%0" :: "r"(mask) : "memory");
}
static unsigned i9100_panic_recovery_enabled, i9100_recovery_started;
static unsigned i9100_recovery_inside, i9100_recovery_reset;
static uint64_t i9100_recovery_begin_ticks;
void i9100_usbcdc_panic_begin(unsigned,unsigned,unsigned,unsigned,unsigned,
    unsigned,unsigned,unsigned,uint64_t);
void i9100_usbcdc_panic_poll(void);
void i9100_usbcdc_panic_disable(void);
static void i9100_panic_prepare(unsigned category,unsigned callsite,
    unsigned pc,unsigned lr,unsigned far,unsigned fsr,unsigned cpsr)
{
    if (i9100_recovery_started) return;
    i9100_recovery_started = 1;
    i9100_recovery_begin_ticks = I9100_panic_ticks();
    /* Route before formatting, so a later fault/reset cannot warm-boot back
     * into the failed kernel. These are the already validated S-Boot words. */
    if (i9100_panic_recovery_enabled && i9100_trace_pmu) {
        *(volatile unsigned *)(i9100_trace_pmu+0x808) = 0x12345678U;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
        /* SC-03E runs XNU from RECOVERY while stock Android stays untouched in BOOT:
         * return straight to stock Android (0x12345670) on panic recovery. */
        *(volatile unsigned *)(i9100_trace_pmu+0x80c) = 0x12345670U;
#else
        *(volatile unsigned *)(i9100_trace_pmu+0x80c) = 0x12345671U;
#endif
        __asm__ volatile("dsb sy" ::: "memory");
    }
    i9100_usbcdc_panic_begin(category,callsite,pc,lr,far,fsr,cpsr,
        i9100_panic_recovery_enabled ? 180U : 0U,i9100_recovery_begin_ticks);
}
unsigned ios7i9100_panic_seconds_remaining(void)
{
    if (!i9100_panic_recovery_enabled || !i9100_recovery_begin_ticks) return 0;
    uint64_t now = I9100_panic_ticks();
    uint64_t elapsed = now-i9100_recovery_begin_ticks;
    uint64_t limit = (uint64_t)I9100_MCT_HZ*180U;
    return elapsed >= limit ? 0U : 180U-(unsigned)(elapsed/I9100_MCT_HZ);
}
void ios7i9100_wdt_live_kick(uint32_t tick);
void __attribute__((noreturn)) ios7i9100_panic_recovery_wait(void)
{
    __asm__ volatile("cpsid if" ::: "memory");
    i9100_recovery_inside = 1;
    uint64_t last_wdt_kick = I9100_panic_ticks();
    for (;;) {
        uint64_t now_ticks = I9100_panic_ticks();
        if (now_ticks - last_wdt_kick >= I9100_MCT_HZ) {
            ios7i9100_wdt_live_kick((uint32_t)now_ticks);
            last_wdt_kick = now_ticks;
        }
        if (i9100_panic_recovery_enabled && i9100_trace_pmu &&
            (!i9100_recovery_begin_ticks || !ios7i9100_panic_seconds_remaining())) {
            if (!i9100_recovery_reset) {
                i9100_recovery_reset = 1;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
                i9100_pmu_reset_registers(i9100_trace_pmu,0);
#else
                i9100_pmu_reset_registers(i9100_trace_pmu,1);
#endif
            }
            for (;;) __asm__ volatile("nop");
        }
        i9100_usbcdc_panic_poll();
        for (unsigned n=0;n<128;n++) __asm__ volatile("nop");
    }
}
void ios7i9100_panic_safe_putc(char c)
{
    ios7i9100_panic_text_putc(c);
    i9100_usbcdc_putc(c);
    ios7i9100_fast_putc(c);
}
/* Raw frames only. Never symbolic pmap lookup, process locks or Debugger. */
void __attribute__((noreturn)) ios7i9100_panic_finish(void *frame)
{
    unsigned fp = (unsigned)(uintptr_t)frame;
    i9100_puts("\nI9100 PANIC BACKTRACE (raw, no locks)\n");
    for (unsigned n=0;fp && n<24;n++) {
        unsigned words[2];
        if ((fp&3U) || !i9100_irq_snapshot_read((const void *)(uintptr_t)fp,
            words,sizeof(words))) break;
        i9100_puthex(fp); i9100_puts(" : "); i9100_puthex(words[1]); i9100_puts("\n");
        if (words[0]<=fp || words[0]-fp>65536U) break;
        fp=words[0];
    }
    i9100_puts(i9100_panic_recovery_enabled ?
        "I9100 PANIC_WAIT seconds=180 route=DOWNLOAD\n" :
        "I9100 PANIC_WAIT reset=disabled\n");
    ios7i9100_panic_recovery_wait();
}
void __attribute__((noreturn)) ios7i9100_recovery_test_panic(void)
{
    panic("I9100 controlled panic: verify retained log and 180-second Download route");
    ios7i9100_panic_recovery_wait();
}
static int i9100_os_reboot_download;
static int i9100_wdt_reboot_test;
static vm_offset_t i9100_reboot_wdt, i9100_reboot_cmu;
/* version, opt-in, mapped, attempted, arm-result, first/last count, polls.
 * A runtime arm/fallback is also sealed in the existing PMU boot trace. */
volatile uint32_t i9100_wdt_reboot_diag[8]={1};
/* Wave 31A-1 (Elden P1): Runtime hardware WDT watchdog diagnostic (i9100wdtlive=1). */
struct I9100WdtLiveDiag {
    uint32_t enabled;
    uint32_t kicks;
    uint32_t timeout_reload;
    uint32_t last_kick_tick;
};
volatile struct I9100WdtLiveDiag i9100_wdt_live_diag;
void ios7i9100_wdt_live_kick(uint32_t tick)
{
    if (!i9100_wdt_live_diag.enabled || !i9100_reboot_wdt) return;
    *(volatile uint32_t *)(i9100_reboot_wdt + 8U) = i9100_wdt_live_diag.timeout_reload;
    __asm__ volatile("dsb sy" ::: "memory");
    i9100_wdt_live_diag.kicks++;
    i9100_wdt_live_diag.last_kick_tick = tick;
}
static int i9100_lpm_loader_supported;
static vm_offset_t i9100_lpm_gpio;
extern volatile uint32_t i9100_power_connected;
extern volatile uint32_t i9100_charge_epoch_live[I9100_CHARGE_EPOCH_WORDS];
int ios7i9100_wdt_download_test(void);
static int i9100_halt_restart(unsigned int action)
{
    /* OS callers arrive after BSD shutdown/sync. The explicit serial test
     * wrapper reaches only restart after the existing USB ACK grace; it
     * does not introduce syscall/filesystem work in the USB IRQ context. */
    if(!i9100_trace_pmu)return -1;
    if(action==kPEHaltCPU && i9100_lpm_loader_supported){
        (void)ml_set_interrupts_enabled(FALSE);
        if (i9100_wdt_live_diag.enabled && i9100_reboot_wdt) {
            *(volatile uint32_t *)(i9100_reboot_wdt + 0U) = I9100_WDT_CONTROL & ~0x25U;
            __asm__ volatile("dsb sy" ::: "memory");
            i9100_wdt_live_diag.enabled = 0U;
        }
        for(;;){
            unsigned cable=i9100_lpm_gpio?
                !(*(volatile uint32_t*)(i9100_lpm_gpio+0x104)&(1U<<5)):i9100_power_connected;
            if(cable){
                if(i9100_trace_cell){
                    uint32_t checksum=i9100_charge_epoch_seal(
                        (volatile uint32_t *)(i9100_trace_cell+I9100_CHARGE_EPOCH_OFFSET),
                        i9100_charge_epoch_live,mach_absolute_time());
                    *(volatile uint32_t*)(i9100_trace_pmu+0x818)=I9100_CHARGE_EPOCH_MARKER;
                    *(volatile uint32_t*)(i9100_trace_pmu+0x81c)=checksum;
                    __asm__ volatile("dsb sy" ::: "memory");
                }
                *(volatile uint32_t*)(i9100_trace_pmu+0x808)=0;
                *(volatile uint32_t*)(i9100_trace_pmu+0x80c)=0;
                __asm__ volatile("dsb sy" ::: "memory");
                *(volatile uint32_t*)(i9100_trace_pmu+0x400)=1;
                for(;;)__asm__ volatile("wfi");
            }
            if(!i9100_lpm_gpio || (*(volatile uint32_t*)(i9100_lpm_gpio+0xc44)&(1U<<7))){
                *(volatile uint32_t*)(i9100_trace_pmu+0x330c)&=~256U;
                __asm__ volatile("dsb sy" ::: "memory");
            }
            __asm__ volatile("wfi");
        }
    }
    if (action != kPERestartCPU) return -1;
    (void)ml_set_interrupts_enabled(FALSE);
    if (i9100_wdt_reboot_test && i9100_os_reboot_download) {
        unsigned result;
        i9100_wdt_reboot_diag[3]=1;
        *(volatile uint32_t *)(i9100_trace_pmu+0x818)=0x77660000U | I9100_WDT_PENDING_STAGE;
        *(volatile uint32_t *)(i9100_trace_pmu+0x81c)=0x574454ffU;
        __asm__ volatile("dsb sy" ::: "memory");
        result=i9100_wdt_download_arm(i9100_trace_pmu,
            i9100_reboot_cmu,i9100_reboot_wdt,&i9100_wdt_reboot_diag[5]);
        i9100_wdt_reboot_diag[4]=result;
        *(volatile uint32_t *)(i9100_trace_pmu+0x818)=0x77660000U |
            (result ? I9100_WDT_FAILED_STAGE : I9100_WDT_ARMED_STAGE);
        *(volatile uint32_t *)(i9100_trace_pmu+0x81c)=0x57445400U | result;
        __asm__ volatile("dsb sy" ::: "memory");
        if (!result) {
            /* Real hardware should reset while this independent, bounded
             * counter monitor runs. Never claim the software fallback as
             * evidence that the watchdog reset route worked. */
            result=0x80U | i9100_wdt_wait_reset(i9100_reboot_wdt);
            i9100_wdt_reboot_diag[4]=result;
            *(volatile uint32_t *)(i9100_reboot_wdt+0)=I9100_WDT_CONTROL & ~0x25U;
            *(volatile uint32_t *)(i9100_trace_pmu+0x818)=0x77660000U | I9100_WDT_NO_RESET_STAGE;
            *(volatile uint32_t *)(i9100_trace_pmu+0x81c)=0x57445400U | result;
            __asm__ volatile("dsb sy" ::: "memory");
        }
    }
    i9100_pmu_reset_registers(i9100_trace_pmu, i9100_os_reboot_download);
    for (;;) __asm__ volatile("wfi");
}
int ios7i9100_wdt_download_test(void)
{
    /* Serial reboot-download normally resets directly, bypassing the PE
     * OS callback. Use the same qualified opt-in terminal reset body only
     * for that download action; default and normal serial resets retain
     * their established PMU path. An enabled test does not return. */
    if (!i9100_wdt_reboot_test || !i9100_os_reboot_download || !i9100_trace_pmu) return 0;
    (void)i9100_halt_restart(kPERestartCPU);
    return 0;
}
static void i9100_trace(unsigned int stage, unsigned int reason,
    unsigned int pc, unsigned int lr, unsigned int far, unsigned int fsr)
{
    if (i9100_trace_pmu) {
        *(volatile unsigned int *)(i9100_trace_pmu + 0x818) = 0x77660000U | stage;
        *(volatile unsigned int *)(i9100_trace_pmu + 0x81c) = reason;
    }
    if (i9100_trace_cell) {
        volatile unsigned int *cell = (volatile unsigned int *)i9100_trace_cell;
        cell[0] = 0;
        cell[1] = stage; cell[2] = reason; cell[3] = pc;
        cell[4] = lr; cell[5] = far; cell[6] = fsr;
        cell[11]=0;
        if (reason && i9100_copypv_last[0]) {
            /* Last copy arguments, not an attribution unless PC/LR also
             * identify copypv. Keep its flags/caller across Download. */
            cell[7]=i9100_copypv_last[6];cell[8]=i9100_copypv_last[7];
            cell[9]=i9100_copypv_last[1];cell[10]=i9100_copypv_last[3];
            cell[11]=0x43505931U;
        }
        __asm__ volatile("dsb sy" ::: "memory");
        cell[0] = 0xcafebabeU;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

/* A fault in the panic/debugger path must not re-enter VM, printf or Debugger.
 * Keep the primary header and show the first secondary fault below it. Even
 * the emergency output may fault, so close the gate before touching it. */
void ios7i9100_abort_during_fatal(unsigned int pc,unsigned int lr,
    unsigned int far,unsigned int fsr,unsigned int psr,unsigned int type)
{
    static volatile unsigned int entered;
    if(!i9100_fatal_active)return;
    __asm__ volatile("cpsid if" ::: "memory");
    if(!entered){
        entered=1;
        if(i9100_recovery_inside) {
            i9100_usbcdc_panic_disable();
            i9100_pixels=0;
        }
        i9100_puts("\nSECONDARY ABORT; panic output stopped\nPC=");i9100_puthex(pc);
        i9100_puts(" LR=");i9100_puthex(lr);i9100_puts(" TYPE=");i9100_puthex(type);
        i9100_puts("\nFAR=");i9100_puthex(far);i9100_puts(" FSR=");i9100_puthex(fsr);
        i9100_puts(" PSR=");i9100_puthex(psr);i9100_puts("\n");
    }
    ios7i9100_panic_recovery_wait();
}

void __attribute__((noreturn)) ios7i9100_nested_panic_stop(void)
{
    static volatile unsigned int entered;
    __asm__ volatile("cpsid if" ::: "memory");
    if(!entered){
        entered=1;
        i9100_puts("\nSECONDARY PANIC; panic output stopped\n");
    }
    ios7i9100_panic_recovery_wait();
}

void ios7i9100_stage(unsigned int n)
{
    (void)n;
}

static unsigned int i9100_callsite(void *r){ return (((unsigned int)r)&~1U)-4U; }

int ios7i9100_fatal_report(unsigned int cat, unsigned int cs,
    unsigned int pc, unsigned int lr, unsigned int far, unsigned int fsr,
    unsigned int mask, const char *msg)
{
    if(i9100_fatal_active) return 0;
    i9100_fatal_active=1;
    unsigned fatal_mask;
    __asm__ volatile("mrs %0,cpsr\n\tcpsid if" : "=r"(fatal_mask) :: "memory");
    i9100_panic_prepare(cat,cs,pc,lr,far,fsr,pc ? mask : fatal_mask);
    i9100_trace(0x8000U | (i9100_stage & 0xffU), cat, pc ? pc : cs, lr, far, fsr);
    i9100_fatal_callsite=cs;
    /* Reclaim an existing framebuffer before panic_prologue can take locks.
     * No IO mapping, allocation, timebase or IOKit calls on this path. */
    i9100_panel_console_enabled=1;
    i9100f_cx=i9100f_cy=0;i9100f_wiped=1;
    if(i9100_pixels)
        for(unsigned int n=0;n<I9100_PANEL_W*I9100_PANEL_H;n++)i9100_pixels[n]=0xff000000U;
    /* Fatal formatting uses the direct panel/USB sinks below. The normal
     * console switch can acquire a lock held by the interrupted context. */
    i9100_fatal_category=cat;
    i9100_fatal_state[0]=cat; i9100_fatal_state[1]=i9100_stage;
    i9100_fatal_state[2]=mask&15U; i9100_fatal_state[3]=pc;
    i9100_fatal_state[4]=lr; i9100_fatal_state[5]=far; i9100_fatal_state[6]=fsr;

    i9100_puts("\n\n*** KERNEL FATAL: ");
    if (msg) i9100_puts(msg);
    i9100_puts(" ***\nCAT="); i9100_puthex(cat);
    i9100_puts(" CALL="); i9100_puthex(cs);
    i9100_puts(" STAGE="); i9100_puthex(i9100_stage);
    i9100_puts(" PC="); i9100_puthex(pc);
    i9100_puts(" LR="); i9100_puthex(lr);
    i9100_puts(" FAR="); i9100_puthex(far);
    i9100_puts(" FSR="); i9100_puthex(fsr);
    i9100_puts("\n");
    if (i9100_fimd_map && i9100_fb_physical && i9100_scanout_pa != i9100_fb_physical) {
        i9100_fimd_program_win0_unlocked(i9100_fb_physical, I9100_PANEL_ROW);
    }
    I9100_FIMD_TRIGGER();

    return 1;
}

int ios7i9100_fatal_context(unsigned callsite, const void *context, const char *message)
{
    struct I9100PanicContext registers;
    /* ARM trap.c supplies this exact layout. Test the current translation
     * first; an invalid context still records the known callsite/message. */
    if (context && i9100_irq_snapshot_read(context, &registers, sizeof(registers)))
        return ios7i9100_fatal_report(0xf103U,callsite,registers.pc,registers.lr,
            registers.far,registers.fsr,registers.cpsr,message);
    return ios7i9100_fatal_report(0xf103U,callsite,0,0,0,0,0,message);
}

void ios7i9100_panic_fault_registers(const void *context)
{
    struct I9100PanicContext registers;
    static const char *const names[13] = {"r0=","r1=","r2=","r3=","r4=","r5=",
        "r6=","r7=","r8=","r9=","r10=","r11=","r12="};
    if (!context || !i9100_irq_snapshot_read(context,&registers,sizeof(registers))) {
        i9100_puts("\nFAULT REGISTERS unavailable\n");
        return;
    }
    i9100_puts("\nFAULT REGISTERS\n");
    for (unsigned n=0;n<13;n++) {
        i9100_puts(names[n]);i9100_puthex(registers.r[n]);
        i9100_puts((n&3U)==3U ? "\n" : " ");
    }
    i9100_puts("sp=");i9100_puthex(registers.sp);
    i9100_puts(" lr=");i9100_puthex(registers.lr);
    i9100_puts(" pc=");i9100_puthex(registers.pc);
    i9100_puts("\ncpsr=");i9100_puthex(registers.cpsr);
    i9100_puts(" fsr=");i9100_puthex(registers.fsr);
    i9100_puts(" far=");i9100_puthex(registers.far);i9100_puts("\n");
}

void __attribute__((noreturn)) ios7i9100_final_boundary(unsigned int reason)
{
    i9100_puts("\n*** FINAL BOUNDARY: reason=");
    i9100_puthex(reason);
    i9100_puts(" ***\n");
    I9100_FIMD_TRIGGER();
    if(reason) ios7i9100_fatal_report(0xf000U|(reason&0xfffU),
        i9100_callsite(__builtin_return_address(0)),0,0,0,0,0,"ENTRY GUARD");
    __asm__ volatile("cpsid if" ::: "memory");
    ios7i9100_panic_recovery_wait();
}

void ios7i9100_forget_early_maps(void){ i9100_pixels=0; i9100_fb_map=0; }

/* UART S3C: UART2 @0x13820000 (Micro-USB), UART0 @0x13800000 (QEMU / console). */
#define I9100_UART2_PA 0x13820000U
#define I9100_UART0_PA 0x13800000U
static vm_offset_t i9100_uart2_map;
static vm_offset_t i9100_uart0_map;
static int i9100_uart_mode = 0; /* 1 = UART0 (QEMU), 2 = UART2 (Micro-USB) */

static void i9100_check_uart_mode(void)
{
    if (i9100_uart_mode == 0) {
        boot_args *args = (boot_args *)PE_state.bootArgs;
        if (args && args->machineType != 0) {
            i9100_uart_mode = 2; /* Real hardware: always UART2 (Micro-USB) */
            return;
        }
        if (args && args->CommandLine[0]) {
            const char *cmd = args->CommandLine;
            for (const char *p = cmd; *p; p++) {
                if (p[0] == 'i' && p[1] == '9' && p[2] == '1' && p[3] == '0' && p[4] == '0' &&
                    p[5] == 'u' && p[6] == 'a' && p[7] == 'r' && p[8] == 't' && p[9] == '=') {
                    if (p[10] == '2') i9100_uart_mode = 2;
                    else i9100_uart_mode = 1;
                    return;
                }
            }
        }
        i9100_uart_mode = 1; /* Default to UART0 for QEMU */
    }
}

static void i9100_uart_putc_phys(char c)
{
    i9100_check_uart_mode();
    if (i9100_uart_mode == 2) {
        volatile unsigned int *stat = (volatile unsigned int *)(I9100_UART2_PA + 0x10);
        if (!(*stat & 2)) return;
        volatile unsigned int *utxh2 = (volatile unsigned int *)(I9100_UART2_PA + 0x20);
        *utxh2 = (unsigned int)(unsigned char)c;
    } else {
        volatile unsigned int *utxh0 = (volatile unsigned int *)(I9100_UART0_PA + 0x20);
        *utxh0 = (unsigned int)(unsigned char)c;
    }
}

static void i9100_uart_putc_raw(char c)
{
    i9100_check_uart_mode();
    if (i9100_uart_mode == 2) {
        if (i9100_uart2_map >= 0x80000000U) {
            volatile unsigned int *stat = (volatile unsigned int *)(i9100_uart2_map + 0x10);
            if (!(*stat & 2)) return;
            volatile unsigned int *utxh2 = (volatile unsigned int *)(i9100_uart2_map + 0x20);
            *utxh2 = (unsigned int)(unsigned char)c;
        }
    } else {
        if (i9100_uart0_map >= 0x80000000U) {
            volatile unsigned int *utxh0 = (volatile unsigned int *)(i9100_uart0_map + 0x20);
            *utxh0 = (unsigned int)(unsigned char)c;
        }
    }
}

void ios7i9100_debug_putc(char c)
{
    if (i9100_fatal_active) { i9100_usbcdc_putc(c); return; }
    if(i9100_console_count < 1024) i9100_console_count++;
    if((i9100_uart2_map >= 0x80000000U) || (i9100_uart0_map >= 0x80000000U))
        i9100_uart_putc_raw(c);
    else
        i9100_uart_putc_phys(c);
    i9100_usbcdc_putc(c);
}

static void i9100_puts(const char *s)
{
    while(*s) {
        ios7i9100_debug_putc(*s);
        ios7i9100_fast_putc(*s);
        s++;
    }
}

static void i9100_puthex(unsigned int v)
{
    int i; char h[8];
    for(i=0;i<8;i++){ unsigned int n=(v>>((7-i)*4))&15U; h[i]=(char)(n<10?('0'+n):('a'+n-10)); }
    for(i=0;i<8;i++) {
        ios7i9100_debug_putc(h[i]);
        ios7i9100_fast_putc(h[i]);
    }
}

static int i9100_getc(void){ return -1; }
static void i9100_uart_init(void){ }
void ios7i9100_kernel_continuing(void){ }
void ios7i9100_timer_observe(unsigned int t,unsigned int c,unsigned int pc,unsigned int cpsr);
int ios7i9100_panic_text_begin(unsigned int reason,unsigned int known,unsigned int primary)
{
    if(!primary || !i9100_fatal_active || i9100_panic_text_mode)return 0;
    i9100_panic_text_mode=1;i9100_panic_reason=reason;
    i9100_panic_reason_known=known;return 1;
}
void ios7i9100_panic_text_putc(char c)
{
    if(i9100_panic_text_mode!=1)return;
    if(i9100_panic_text_len<sizeof(i9100_panic_text))
        i9100_panic_text[i9100_panic_text_len++]=c;
    else i9100_panic_text_truncated=1;
}
void ios7i9100_panic_text_end(void)
{
    if(i9100_panic_text_mode!=1)return;
    i9100_panic_text_mode=2;
    if(!i9100_pixels)return;
    /* Preserve the primary cause while the normal debugger dumps many pages.
     * The top 256 rows are reserved; only the remaining body may scroll. */
    for(unsigned int n=0;n<I9100_PANEL_W*256U;n++)i9100_pixels[n]=0xff000000U;
    i9100f_cx=i9100f_cy=0;
    i9100_puts("MALI33 CALL=");i9100_puthex(i9100_fatal_callsite);
    i9100_puts(" CAT=");i9100_puthex(i9100_fatal_category);
    i9100_puts("\nFORMATTED PANIC");
    if(i9100_panic_reason_known){
        i9100_puts(" REASON=");i9100_puthex(i9100_panic_reason);
    }
    i9100_puts("\n");
    unsigned int n;
    for(n=0;n<i9100_panic_text_len && i9100f_cy<224U;n++)
        ios7i9100_fast_putc(i9100_panic_text[n]);
    if(n<i9100_panic_text_len || i9100_panic_text_truncated){
        i9100f_cx=0;i9100f_cy=224U;
        i9100_puts("[message truncated; full output on serial]");
    }
    i9100_panic_header_frozen=1;
    i9100f_cx=0;i9100f_cy=256U;
    __asm__ volatile("dsb sy" ::: "memory");
    I9100_FIMD_TRIGGER();
}

/* Compact runtime overlay for GPU, BAT and LIVE IRQ. Enable with i9100perf=1.
 * Keep RAM observations and the working trace/input path independently of
 * what is displayed. Fatal reporting still owns its separate console. */
extern unsigned char iso_font[];
extern volatile uint32_t i9100_perf_sd_kib, i9100_perf_sd_ms;
extern volatile uint32_t i9100_perf_sd_div, i9100_perf_sd_errors;
extern volatile uint32_t i9100_power_valid,i9100_power_percent,i9100_power_mv;
extern volatile uint32_t i9100_power_connected,i9100_power_charging,i9100_power_revision_value;
extern volatile int32_t i9100_power_temp,i9100_power_reason;
static int i9100_perf_strip = 0;
static uint64_t i9100_perf_last_ticks;
static volatile uint32_t i9100_irq_frame_tick,i9100_irq_frame_seen;
static uint32_t i9100_perf_last_irqs;
static volatile uint32_t i9100_live_irq_count, i9100_live_irq_pc;
volatile struct i9100_pc_sample i9100_irq_pc_sample={.version=2,.period=37};
struct I9100FramePerformance {
    uint32_t frames, copy_us, gap_ms, irq_delta, sctlr, ram_cache, fb_cache;
};
volatile struct I9100FramePerformance i9100_frame_performance;
volatile struct I9100ProcessExit i9100_process_exit;
volatile struct I9100ProcessExit i9100_backboard_exit;
volatile struct I9100SignalRequest i9100_signal_pending[3], i9100_signal_exit;

static struct I9100StderrBuffer i9100_pref_stderr_buffer;
void ios7i9100_stderr_bytes(unsigned pid, unsigned task, const char *bytes, unsigned size)
{
    unsigned mask;
    __asm__ volatile("mrs %0,cpsr\n\tcpsid if" : "=r"(mask) :: "memory");
    i9100_stderr_append(pid, task, bytes, size);
    __asm__ volatile("msr cpsr_c,%0" :: "r"(mask) : "memory");
}

void ios7i9100_pref_stderr_bytes(unsigned pid, unsigned task, const char *bytes, unsigned size)
{
    unsigned mask;
    __asm__ volatile("mrs %0,cpsr\n\tcpsid if" : "=r"(mask) :: "memory");
    i9100_stderr_append_to(&i9100_pref_stderr_buffer, pid, task, bytes, size);
    i9100_stderr_append(pid, task, bytes, size);
    __asm__ volatile("msr cpsr_c,%0" :: "r"(mask) : "memory");
}

static unsigned i9100_copy_stderr_buf(char *out, unsigned cap, const char *tag,
                                      const struct I9100StderrBuffer *b)
{
    if (!out || !cap || !b || (!b->used && !b->diagnostic[0])) return 0;
    unsigned pos = 0;
    int n = snprintf(out + pos, cap - pos, "STDERR[%s pid=%u]: ", tag, b->pid);
    if (n > 0) pos += ((unsigned)n < cap - pos) ? (unsigned)n : (cap - pos - 1U);
    if (b->diagnostic[0] && pos + 8U < cap) {
        n = snprintf(out + pos, cap - pos, "diag=\"%s\" | ", b->diagnostic);
        if (n > 0) pos += ((unsigned)n < cap - pos) ? (unsigned)n : (cap - pos - 1U);
    }
    unsigned take = b->used;
    if (take > 256U) take = 256U;
    unsigned start = (b->head + 512U - take) & 511U;
    for (unsigned i = 0; i < take && pos + 2U < cap; i++) {
        char c = b->ring[(start + i) & 511U];
        out[pos++] = (c == '\n') ? ' ' : c;
    }
    if (pos + 1U < cap) out[pos++] = '\n';
    out[pos] = '\0';
    return pos;
}

unsigned ios7i9100_stderr_tail_dump(char *out, unsigned cap)
{
    if (!out || cap < 2U) return 0;
    unsigned mask;
    struct I9100StderrBuffer snap_pref, snap_main;
    __asm__ volatile("mrs %0,cpsr\n\tcpsid if" : "=r"(mask) :: "memory");
    snap_pref = i9100_pref_stderr_buffer;
    snap_main = i9100_stderr_buffer;
    __asm__ volatile("msr cpsr_c,%0" :: "r"(mask) : "memory");
    unsigned used = 0;
    used += i9100_copy_stderr_buf(out + used, cap - used, "Preferences", &snap_pref);
    if (snap_main.pid != snap_pref.pid || snap_main.task != snap_pref.task) {
        used += i9100_copy_stderr_buf(out + used, cap - used, "Main", &snap_main);
    }
    return used;
}

void ios7i9100_abort_publish(const struct I9100AbortTrace *record)
{
    unsigned mask;
    __asm__ volatile("mrs %0,cpsr\n\tcpsid if" : "=r"(mask) :: "memory");
    i9100_abort_store(record);
    __asm__ volatile("msr cpsr_c,%0" :: "r"(mask) : "memory");
}

void ios7i9100_backboard_stderr_bytes(unsigned pid, unsigned task, const char *bytes, unsigned size)
{
    unsigned mask;
    __asm__ volatile("mrs %0,cpsr\n\tcpsid if" : "=r"(mask) :: "memory");
    i9100_stderr_append_to(&i9100_backboard_stderr_buffer, pid, task, bytes, size);
    __asm__ volatile("msr cpsr_c,%0" :: "r"(mask) : "memory");
}

void ios7i9100_backboard_abort_publish(const struct I9100AbortTrace *record)
{
    unsigned mask;
    __asm__ volatile("mrs %0,cpsr\n\tcpsid if" : "=r"(mask) :: "memory");
    i9100_abort_store_to(&i9100_backboard_abort_observation, &i9100_backboard_stderr_buffer, record);
    __asm__ volatile("msr cpsr_c,%0" :: "r"(mask) : "memory");
}

void ios7i9100_signal_request(unsigned pid, unsigned task, unsigned signal,
    unsigned context_pid, const char *name, unsigned pc, unsigned lr,
    unsigned caller_pc, unsigned irq, unsigned flavor)
{
    unsigned mask;
    __asm__ volatile("mrs %0,cpsr\n\tcpsid if" : "=r"(mask) :: "memory");
    i9100_signal_publish(&i9100_signal_pending[signal == 9 ? 1 : signal == 6 ? 2 : 0], pid, task, signal, context_pid,
        name, pc, lr, caller_pc, irq, flavor);
    __asm__ volatile("msr cpsr_c,%0" :: "r"(mask) : "memory");
}

void ios7i9100_process_exit(unsigned role, unsigned pid, unsigned task,
    unsigned signal, unsigned exit_code,
    unsigned known, unsigned exception, unsigned code, unsigned subcode,
    unsigned free_pages)
{
    unsigned mask;
    __asm__ volatile("mrs %0,cpsr\n\tcpsid if" : "=r"(mask) :: "memory");
    if (role == 1) i9100_signal_latch(pid, task, signal);
    i9100_process_publish(role == 1 ? &i9100_process_exit : &i9100_backboard_exit,
                         pid, signal, exit_code, known,
                         exception, code, subcode, free_pages);
    __asm__ volatile("msr cpsr_c,%0" :: "r"(mask) : "memory");
}

static void i9100_perf_text(unsigned y, const char *s)
{
    for (unsigned x = 0; x < I9100_PANEL_COLS; x++) {
        unsigned char ch = *s ? (unsigned char)*s++ : ' ';
        for (unsigned row = 0; row < 16; row++) {
            unsigned char bits = iso_font[ch * 16 + row];
            for (unsigned bit = 0; bit < 8; bit++)
                i9100_pixels[(y + row) * I9100_PANEL_W + x * 8 + bit] =
                    (bits & (1U << bit)) ? 0xffffffffU : 0xff000000U;
        }
    }
}

static void i9100_gpu_text(void)
{
 char line[96];
 snprintf(line,sizeof(line),"GPU S%u E%d R%u C%u P%u J%u X%u A%x M%x G%u U%u/%d",
  i9100_mali_observation.phase,i9100_mali_observation.error,
  i9100_mali_observation.restore,i9100_mali_observation.clock_mhz,
  i9100_mali_observation.pixels,
  i9100_mali_observation.trial,i9100_mali_observation.textures,
  i9100_mali_observation.render_mask,i9100_mali_observation.mmu_fault,
  i9100_mali_observation.guard,i9100_mali_user_completed,i9100_mali_user_error);
 i9100_perf_text(I9100_HUD_GPU_Y,line);
 if(i9100_mali_observation.error){
  snprintf(line,sizeof(line),"GPU B%04x:%08x IRQ%x/%x T%u V%u PP%x",
   i9100_mali_observation.bad_offset,i9100_mali_observation.actual,
   i9100_mali_observation.gp_irq,i9100_mali_observation.pp_irq,
   i9100_mali_observation.triangles,i9100_mali_observation.vertices,
   i9100_mali_observation.pp_mask);
  i9100_perf_text(I9100_HUD_ERR_Y,line);
 }
}

/* Use the same three rows after every present and from the IRQ observer.
 * Otherwise a new UI frame erases LIVE IRQ until the next timer update. */
static unsigned i9100_status_text(void)
{
 /* The IRQ diagnostic must not write or trigger the panel while an owned
  * sleep/blank transition is active. RAM liveness continues independently. */
 if(!i9100_perf_strip || !i9100_pixels || i9100_fatal_active ||
    i9100_display_power_guard || ios7i9100_display_refresh_blocked())return 0;
 char line[96];
 i9100_gpu_text();
 if(i9100_power_valid)
  snprintf(line,sizeof(line),"BAT %u%% %umV T%d/10C USB%u CHG%u R%d REV%u",
   i9100_power_percent,i9100_power_mv,i9100_power_temp,
   i9100_power_connected,i9100_power_charging,i9100_power_reason,i9100_power_revision_value);
 else snprintf(line,sizeof(line),"BAT unknown R%d REV%u (charging status unverified)",
   i9100_power_reason,i9100_power_revision_value);
 i9100_perf_text(I9100_HUD_BAT_Y,line);
 unsigned count=i9100_live_irq_count,pc=i9100_live_irq_pc;
 char live[]="LIVE IRQ 00000000 PC 00000000";
 for(unsigned n=0;n<8;n++){
  live[9+n]="0123456789abcdef"[(count>>((7U-n)*4))&15U];
  live[21+n]="0123456789abcdef"[(pc>>((7U-n)*4))&15U];
 }
 i9100_perf_text(I9100_HUD_IRQ_Y,live);
 return 1;
}
extern volatile int i9100_panel_console_enabled;
/* IRQ progress display: no allocation, I2C, IOKit calls or locks. A UI
 * stall with LIVE IRQ still advancing differs from an IRQ-masked hard hang.
 * Saved PC is the interrupted context, not proof that this PC caused a stall. */
void ios7i9100_timer_observe(unsigned t,unsigned count,unsigned pc,unsigned cpsr)
{
 (void)t;
 if(count%37U==0)i9100_pc_sample_record(&i9100_irq_pc_sample,pc,cpsr);
 if(count%100U)return;
 i9100_live_irq_pc=pc;i9100_live_irq_count=count;
 if(!i9100_perf_strip)return;
 if(!i9100_irq_frame_seen ||
    i9100_panel_console_enabled || !i9100_pixels || i9100_fatal_active)return;
 if(i9100_scanout_pa && i9100_scanout_pa != i9100_fb_physical)return;
 if(!i9100_status_text())return;
 __asm__ volatile("dsb sy" ::: "memory");
 I9100_FIMD_TRIGGER();
}

/* Direct-FB backend: 480x800x32 BGRA CPU copy. */
static uint64_t i9100_graphics_seq = 1;
static void i9100_frame_copy(void *destination,const void *source,uint32_t bytes)
{
    bcopy(source,destination,bytes);
}

int ios7i9100_display_ready(void)
{
    return i9100_pixels && !i9100_fatal_active &&
        PE_state.video.v_width==I9100_PANEL_W && PE_state.video.v_height==I9100_PANEL_H &&
        PE_state.video.v_rowBytes==I9100_PANEL_ROW && PE_state.video.v_depth==32;
}

int ios7i9100_display_render_size(uint32_t *width,uint32_t *height,uint32_t *row)
{
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 if(!width || !height || !row || !ios7i9100_display_ready())return 0;
 static int sc03e_canvas360_cached = -1;
 if (sc03e_canvas360_cached < 0) {
  int c360 = 0;
  if (PE_parse_boot_argn("sc03ecanvas360", &c360, sizeof(c360)) && c360 == 1)
   sc03e_canvas360_cached = 1;
  else
   sc03e_canvas360_cached = 0;
 }
 if (sc03e_canvas360_cached == 1) {
  *width = 360U; *height = 640U; *row = 1440U;
  return 1;
 }
 *width = I9100_PANEL_W; *height = I9100_PANEL_H; *row = I9100_PANEL_ROW;
 return 1;
#else
 extern int i9100_bootargs_uicanvas_value(void);
 if(!width || !height || !row || !ios7i9100_display_ready())return 0;
 /* Wave 35A-1: exact 3:2 320x534 -> 480x800 canvas (default OFF, gated by i9100canvas320=1). */
 static int canvas320_cached = -1;
 if (canvas320_cached < 0) {
  int c320 = 0;
  if (PE_parse_boot_argn("i9100canvas320", &c320, sizeof(c320)) && c320 == 1)
   canvas320_cached = 1;
  else
   canvas320_cached = 0;
 }
 if (canvas320_cached == 1) {
  *width = 320U; *height = 534U; *row = 1280U;
  return 1;
 }
 int canvas=i9100_bootargs_uicanvas_value();
 if (canvas == 720) {
  *width = 720U; *height = 1200U; *row = 2880U;
 } else if (canvas == 640) {
  *width = 640U; *height = 1066U; *row = 2560U;
 } else if (canvas == 360) {
  *width = 360U; *height = 600U; *row = 1440U;
 } else if (canvas == 320) {
  *width = 320U; *height = 534U; *row = 1280U;
 } else {
  *width = 480U; *height = 800U; *row = 1920U;
 }
 return 1;
#endif
}

#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
static uint8_t *sc03e_fb_shadow;
static int sc03e_fb_shadow_valid;
static uint32_t sc03e_brightness_level = 255U;
static int sc03e_display_blanked;
/* [0]=magic 0x42525431, [1]=level(0..255), [2]=dark_alpha, [3]=set_count,
 * [4]=prop_calls, [5]=gamma_calls, [6]=last_raw, [7]=win4_active */
volatile uint32_t sc03e_brightness_diag[8] = { 0x42525431U, 255U, 0U, 0U, 0U, 0U, 255U, 0U };
/* [0]=active_win, [1]=WINCON4, [2]=SHADOWCON, [3]=WINCHMAP2,
 * [4]=VIDOSD4C, [5]=VIDW4ALPHA0, [6]=BLENDCON, [7]=WIN4MAP */
volatile uint32_t sc03e_fimd_bright_regs[8] = { 0U };

static void sc03e_fimd_apply_brightness_unlocked(uint32_t level, int blanked)
{
    if (!i9100_fimd_map || sc03e_active_win >= 4U)
        return;
    /* Exynos 4412 FIMD0 Window 4 sits strictly above active scanout (WIN2):
     * WIN4MAP bit 24 selects hardware solid black (0 DRAM bandwidth), blended
     * via 8-bit VIDW4ALPHA0 (0x023C) + BLENDCON (0x0260=1) + 4-bit VIDOSD4C (0x0088).
     * Do NOT write BLENDEQ4 (0x0250) — not present on Exynos 4412 FIMD v6! */
    const uint32_t c4_en = 1U << 4;
    const uint32_t c4_prot = 1U << 14;
    uint32_t sc = *(volatile unsigned int *)(i9100_fimd_map + 0x34U);

    if (blanked || level >= 255U) {
        *(volatile unsigned int *)(i9100_fimd_map + 0x34U) = sc | c4_prot;
        *(volatile unsigned int *)(i9100_fimd_map + 0x30U) &= ~1U; /* WINCON4 off */
        *(volatile unsigned int *)(i9100_fimd_map + 0x190U) = 0U;  /* WIN4MAP off */
        __asm__ volatile("dsb sy" ::: "memory");
        *(volatile unsigned int *)(i9100_fimd_map + 0x34U) = (sc & ~(c4_en | c4_prot));
        __asm__ volatile("dsb sy" ::: "memory");
        sc03e_brightness_diag[2] = 0U;
        sc03e_brightness_diag[7] = 0U;
        sc03e_fimd_bright_regs[0] = sc03e_active_win;
        sc03e_fimd_bright_regs[1] = *(volatile unsigned int *)(i9100_fimd_map + 0x30U);
        sc03e_fimd_bright_regs[2] = *(volatile unsigned int *)(i9100_fimd_map + 0x34U);
        sc03e_fimd_bright_regs[3] = *(volatile unsigned int *)(i9100_fimd_map + 0x3CU);
        sc03e_fimd_bright_regs[4] = *(volatile unsigned int *)(i9100_fimd_map + 0x88U);
        sc03e_fimd_bright_regs[5] = *(volatile unsigned int *)(i9100_fimd_map + 0x23CU);
        sc03e_fimd_bright_regs[6] = *(volatile unsigned int *)(i9100_fimd_map + 0x260U);
        sc03e_fimd_bright_regs[7] = *(volatile unsigned int *)(i9100_fimd_map + 0x190U);
        return;
    }

    uint32_t eff = 20U + (level * 235U) / 255U; /* 20..255 so slider 0% stays legible */
    uint32_t dark = 255U - eff; /* 0..235 */
    uint32_t a4 = (dark + 8U) >> 4;
    if (a4 > 15U) a4 = 15U;
    uint32_t a4_both = (a4 << 20) | (a4 << 16) | (a4 << 12) | (a4 << 8) | (a4 << 4) | a4;
    uint32_t a8_rgb = (dark << 16) | (dark << 8) | dark;
    uint32_t fb_pa = i9100_fb_physical ? i9100_fb_physical : 0x5EC00000U;

    *(volatile unsigned int *)(i9100_fimd_map + 0x34U) = sc | c4_prot;
    /* Safe DRAM backing address even though WIN4MAP overrides pixel fetch */
    *(volatile unsigned int *)(i9100_fimd_map + 0xC0U) = fb_pa;
    *(volatile unsigned int *)(i9100_fimd_map + 0xF0U) = fb_pa + I9100_PANEL_BYTES;
    *(volatile unsigned int *)(i9100_fimd_map + 0x110U) = I9100_PANEL_ROW;
    /* Full-panel 720x1280 solid black overlay.
     * Exynos 4412 samsung_fimd.h: VIDW4ALPHA0=0x023C, VIDW4ALPHA1=0x0240,
     * BLENDCON=0x0260 (bit 0 = 1 selects 8-bit alpha). */
    *(volatile unsigned int *)(i9100_fimd_map + 0x80U) = 0U;
    *(volatile unsigned int *)(i9100_fimd_map + 0x84U) = ((I9100_PANEL_W - 1U) << 11) | (I9100_PANEL_H - 1U);
    *(volatile unsigned int *)(i9100_fimd_map + 0x88U) = a4_both;
    *(volatile unsigned int *)(i9100_fimd_map + 0x23CU) = a8_rgb;
    *(volatile unsigned int *)(i9100_fimd_map + 0x240U) = a8_rgb;
    *(volatile unsigned int *)(i9100_fimd_map + 0x260U) = 1U;
    *(volatile unsigned int *)(i9100_fimd_map + 0x190U) = (1U << 24); /* WIN4MAP solid black */
    /* WINCON4: 24bpp 888, WSWP=1, BLD_PIX=0 (plane alpha), ALPHA_SEL=0 (ALPHA0), ENWIN_F=1 */
    *(volatile unsigned int *)(i9100_fimd_map + 0x30U) = (11U << 2) | (1U << 15) | 1U;
    __asm__ volatile("dsb sy" ::: "memory");
    *(volatile unsigned int *)(i9100_fimd_map + 0x34U) = (sc | c4_en) & ~c4_prot;
    __asm__ volatile("dsb sy" ::: "memory");
    sc03e_brightness_diag[2] = dark;
    sc03e_brightness_diag[7] = 1U;
    sc03e_fimd_bright_regs[0] = sc03e_active_win;
    sc03e_fimd_bright_regs[1] = *(volatile unsigned int *)(i9100_fimd_map + 0x30U);
    sc03e_fimd_bright_regs[2] = *(volatile unsigned int *)(i9100_fimd_map + 0x34U);
    sc03e_fimd_bright_regs[3] = *(volatile unsigned int *)(i9100_fimd_map + 0x3CU);
    sc03e_fimd_bright_regs[4] = *(volatile unsigned int *)(i9100_fimd_map + 0x88U);
    sc03e_fimd_bright_regs[5] = *(volatile unsigned int *)(i9100_fimd_map + 0x23CU);
    sc03e_fimd_bright_regs[6] = *(volatile unsigned int *)(i9100_fimd_map + 0x260U);
    sc03e_fimd_bright_regs[7] = *(volatile unsigned int *)(i9100_fimd_map + 0x190U);
}

void sc03e_display_set_brightness(uint32_t level_0_255)
{
    if (level_0_255 > 255U) level_0_255 = 255U;
    boolean_t irq = ml_set_interrupts_enabled(FALSE);
    sc03e_fimd_lock();
    sc03e_brightness_level = level_0_255;
    sc03e_brightness_diag[1] = level_0_255;
    sc03e_brightness_diag[3]++;
    sc03e_fimd_apply_brightness_unlocked(sc03e_brightness_level, sc03e_display_blanked);
    sc03e_fimd_unlock();
    ml_set_interrupts_enabled(irq);
}

static void sc03e_blank_fb_black(void)
{
    volatile uint32_t *fb = i9100_pixels;
    /* Keep sc03e_fb_shadow intact so waking restores the last frame immediately
     * even if backboardd does not submit a new swap right after unblank. */
    if (!fb) return;
    for (unsigned i = 0; i < I9100_PANEL_W * I9100_PANEL_H; i++)
        fb[i] = 0xFF000000U;
    __asm__ volatile("dsb sy" ::: "memory");
}

void sc03e_display_power_hook(uint32_t st)
{
    if (st == 0U) {
        boolean_t irq = ml_set_interrupts_enabled(FALSE);
        sc03e_fimd_lock();
        sc03e_display_blanked = 1;
        sc03e_fimd_apply_brightness_unlocked(sc03e_brightness_level, 1);
        sc03e_fimd_unlock();
        ml_set_interrupts_enabled(irq);
        i9100_fimd_restore_fb_locked();
        sc03e_blank_fb_black();
    } else {
        if (sc03e_fb_shadow && sc03e_fb_shadow_valid && i9100_pixels) {
            i9100_frame_copy((void *)(uintptr_t)i9100_pixels, sc03e_fb_shadow, I9100_COPY_FB_BYTES);
            __asm__ volatile("dsb sy" ::: "memory");
        } else {
            sc03e_fb_shadow_valid = 0;
        }
        boolean_t irq = ml_set_interrupts_enabled(FALSE);
        sc03e_fimd_lock();
        sc03e_display_blanked = 0;
        sc03e_fimd_apply_brightness_unlocked(sc03e_brightness_level, 0);
        sc03e_fimd_unlock();
        ml_set_interrupts_enabled(irq);
    }
}

static int sc03e_row_diff_bytes(const uint8_t *a, const uint8_t *b, uint32_t row_bytes)
{
    const uint64_t *pa = (const uint64_t *)a;
    const uint64_t *pb = (const uint64_t *)b;
    uint32_t n = row_bytes / 8U;
    for (unsigned i = 0; i < n; i++) {
        if (pa[i] != pb[i]) return 1;
    }
    return 0;
}

static void sc03e_write_2x_row(uint64_t *dst_row, const uint32_t *src_row)
{
    for (unsigned x = 0; x < 360U; x += 4U) {
        uint32_t p0 = src_row[x];
        uint32_t p1 = src_row[x + 1U];
        uint32_t p2 = src_row[x + 2U];
        uint32_t p3 = src_row[x + 3U];
        dst_row[x]      = (uint64_t)p0 | ((uint64_t)p0 << 32);
        dst_row[x + 1U] = (uint64_t)p1 | ((uint64_t)p1 << 32);
        dst_row[x + 2U] = (uint64_t)p2 | ((uint64_t)p2 << 32);
        dst_row[x + 3U] = (uint64_t)p3 | ((uint64_t)p3 << 32);
    }
}

static int sc03e_expand_360x640_dirty(void *dst, const uint8_t *src, uint32_t bytes, uint32_t stride)
{
    const uint32_t src_row_bytes = 360U * 4U;
    const uint32_t src_h = 640U;
    const uint32_t shadow_bytes = src_row_bytes * src_h;
    if (!dst || !src || stride < src_row_bytes ||
        (uint64_t)stride * (src_h - 1U) + src_row_bytes > bytes)
        return 0;
    if (!sc03e_fb_shadow)
        sc03e_fb_shadow = (uint8_t *)kalloc(shadow_bytes);
    int use_shadow = sc03e_fb_shadow && sc03e_fb_shadow_valid &&
                     !i9100_panel_console_enabled && !((uintptr_t)src & 7U) && !(stride & 7U);
    uint32_t *fb32 = (uint32_t *)dst;
    for (unsigned y = 0; y < src_h; y++) {
        const uint8_t *srow_b = src + (uint64_t)y * stride;
        uint8_t *sh_b = sc03e_fb_shadow ? (sc03e_fb_shadow + (uint64_t)y * src_row_bytes) : 0;
        if (use_shadow && !sc03e_row_diff_bytes(srow_b, sh_b, src_row_bytes))
            continue;
        if (sh_b)
            i9100_frame_copy(sh_b, srow_b, src_row_bytes);
        const uint32_t *srow = (const uint32_t *)srow_b;
        uint64_t *d0 = (uint64_t *)(fb32 + (2U * y) * I9100_PANEL_W);
        uint64_t *d1 = (uint64_t *)(fb32 + (2U * y + 1U) * I9100_PANEL_W);
        sc03e_write_2x_row(d0, srow);
        sc03e_write_2x_row(d1, srow);
    }
    if (sc03e_fb_shadow)
        sc03e_fb_shadow_valid = 1;
    return 1;
}

static void sc03e_diff_copy_span(uint8_t *fb, const uint8_t *src, uint8_t *shadow, uint32_t bytes)
{
    uint32_t chunks = bytes >> 5;
    if (!chunks) return;
#if defined(__arm__)
    /* Single-pass Cortex-A9 diff+copy with 32-byte line prefetch:
     * reads src and shadow once each, writes only changed 16-byte blocks
     * straight from CPU registers into WC framebuffer and shadow. */
    __asm__ volatile(
        "1:\n"
        "pld [%1, #96]\n"
        "pld [%2, #96]\n"
        "ldmia %1!, {r4, r5, r6, r12}\n"
        "ldmia %2!, {r8, r9, r10, r11}\n"
        "eor r8, r8, r4\n"
        "eor r9, r9, r5\n"
        "eor r10, r10, r6\n"
        "eor r11, r11, r12\n"
        "orr r8, r8, r9\n"
        "orr r10, r10, r11\n"
        "orrs r8, r8, r10\n"
        "beq 2f\n"
        "stmia %0, {r4, r5, r6, r12}\n"
        "sub r8, %2, #16\n"
        "stmia r8, {r4, r5, r6, r12}\n"
        "2:\n"
        "add %0, %0, #16\n"
        "ldmia %1!, {r4, r5, r6, r12}\n"
        "ldmia %2!, {r8, r9, r10, r11}\n"
        "eor r8, r8, r4\n"
        "eor r9, r9, r5\n"
        "eor r10, r10, r6\n"
        "eor r11, r11, r12\n"
        "orr r8, r8, r9\n"
        "orr r10, r10, r11\n"
        "orrs r8, r8, r10\n"
        "beq 3f\n"
        "stmia %0, {r4, r5, r6, r12}\n"
        "sub r8, %2, #16\n"
        "stmia r8, {r4, r5, r6, r12}\n"
        "3:\n"
        "add %0, %0, #16\n"
        "subs %3, %3, #1\n"
        "bne 1b\n"
        : "+r"(fb), "+r"(src), "+r"(shadow), "+r"(chunks)
        :
        : "r4", "r5", "r6", "r8", "r9", "r10", "r11", "r12", "cc", "memory"
    );
#else
    const uint64_t *ps = (const uint64_t *)src;
    uint64_t *psh = (uint64_t *)shadow;
    uint64_t *pf = (uint64_t *)fb;
    uint32_t words = bytes >> 3;
    for (uint32_t i = 0; i < words; i++) {
        uint64_t v = ps[i];
        if (v != psh[i]) { psh[i] = v; pf[i] = v; }
    }
#endif
}

static int sc03e_copy_frame_dirty(void *dst, const uint8_t *src, uint32_t bytes, uint32_t stride)
{
    if (!dst || !src || stride < I9100_COPY_ROW_BYTES ||
        (uint64_t)stride * (I9100_COPY_HEIGHT - 1U) + I9100_COPY_ROW_BYTES > bytes)
        return 0;
    if (!sc03e_fb_shadow)
        sc03e_fb_shadow = (uint8_t *)kalloc(I9100_COPY_FB_BYTES);
    if (!sc03e_fb_shadow)
        return i9100_copy_frame(dst, src, bytes, stride, i9100_frame_copy);
    if (!sc03e_fb_shadow_valid || i9100_panel_console_enabled ||
        ((uintptr_t)src & 7U) || ((uintptr_t)dst & 7U) || (stride & 7U) ||
        (I9100_COPY_ROW_BYTES & 31U)) {
        if (!i9100_copy_frame(dst, src, bytes, stride, i9100_frame_copy)) return 0;
        (void)i9100_copy_frame(sc03e_fb_shadow, src, bytes, stride, i9100_frame_copy);
        sc03e_fb_shadow_valid = 1;
        return 1;
    }
    uint8_t *fb = (uint8_t *)dst;
    if (stride == I9100_COPY_ROW_BYTES) {
        sc03e_diff_copy_span(fb, src, sc03e_fb_shadow, I9100_COPY_FB_BYTES);
    } else {
        for (unsigned r = 0; r < I9100_COPY_HEIGHT; r++) {
            uint32_t doff = r * I9100_COPY_ROW_BYTES;
            sc03e_diff_copy_span(fb + doff, src + (uint64_t)r * stride,
                                 sc03e_fb_shadow + doff, I9100_COPY_ROW_BYTES);
        }
    }
    return 1;
}
#endif

int ios7i9100_display_present(const uint8_t *px, uint32_t bytes, uint32_t row,
                             uint32_t fmt, uint64_t *seq)
{
    if(!px||!seq) return 0;
    if(!(fmt==0x42475241U||fmt==0x52474241U)) return 0;
    if(!ios7i9100_display_ready()) return 0;
    uint64_t began = I9100_get_timebase();
    /* Use the ARM burst-copy implementation instead of 1.5M byte iterations
     * in the unoptimized kernel. Validate the full pitched source footprint. */
    uint32_t render_width,render_height,render_row;
    if(!ios7i9100_display_render_size(&render_width,&render_height,&render_row))return 0;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    i9100_expand_canvas_invalidate();
    if (render_width == 360U) {
        if (!sc03e_expand_360x640_dirty((void *)(uintptr_t)i9100_pixels, px, bytes, row)) return 0;
    } else {
        if (!sc03e_copy_frame_dirty((void *)(uintptr_t)i9100_pixels, px, bytes, row)) return 0;
    }
#else
    if(render_width==720){
        if(i9100_panel_console_enabled) i9100_expand_canvas_invalidate();
        if(!i9100_downsample_canvas_720x1200((volatile uint32_t *)i9100_pixels,px,bytes,row))return 0;
    }else if(render_width==640){
        if(i9100_panel_console_enabled) i9100_expand_canvas_invalidate();
        if(!i9100_downsample_canvas_640x1066((volatile uint32_t *)i9100_pixels,px,bytes,row))return 0;
    }else if(render_width==320){
        if(i9100_panel_console_enabled) i9100_expand_canvas_invalidate();
        if(!i9100_expand_canvas_320x534((volatile uint32_t *)i9100_pixels,px,bytes,row))return 0;
    }else if(render_width==360){
        if(i9100_panel_console_enabled) i9100_expand_canvas_invalidate();
        if(!i9100_expand_canvas((volatile uint32_t *)i9100_pixels,px,bytes,row))return 0;
    }else{
        i9100_expand_canvas_invalidate();
        if(!i9100_copy_frame((void *)(uintptr_t)i9100_pixels,px,bytes,row,i9100_frame_copy))return 0;
    }
#endif
    __asm__ volatile("dsb sy" ::: "memory");
    uint64_t ended = I9100_get_timebase();
    struct I9100TimerSnapshot timer;
    I9100_timer_snapshot(&timer);
    i9100_frame_performance.frames++;
    i9100_frame_performance.copy_us = (uint32_t)((ended - began) / 24ULL);
    i9100_frame_performance.gap_ms = i9100_perf_last_ticks ?
        (uint32_t)((began - i9100_perf_last_ticks) / 24000ULL) : 0;
    i9100_frame_performance.irq_delta = i9100_perf_last_ticks ?
        timer.irq_count - i9100_perf_last_irqs : 0;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(i9100_frame_performance.sctlr));
    {
        vm_offset_t ram_pte = pmap_pte(kernel_pmap, (vm_offset_t)px);
        vm_offset_t fb_pte = pmap_pte(kernel_pmap, (vm_offset_t)i9100_pixels);
        i9100_frame_performance.ram_cache = ram_pte ? *(uint32_t *)ram_pte & 0x1ccU : 0;
        i9100_frame_performance.fb_cache = fb_pte ? *(uint32_t *)fb_pte & 0x1ccU : 0;
    }
    i9100_perf_last_ticks = began;
    i9100_irq_frame_tick=(uint32_t)began;i9100_irq_frame_seen=1;
    i9100_perf_last_irqs = timer.irq_count;
    if (i9100_perf_strip) i9100_status_text();
    __asm__ volatile("dsb sy" ::: "memory");
    *seq=i9100_graphics_seq++;
    if(!i9100_graphics_seq) i9100_graphics_seq=1;
    i9100_panel_console_enabled=0;
    i9100_fimd_restore_fb_locked();
    I9100_FIMD_TRIGGER();
    return 1;
}

int ios7i9100_display_completed(uint64_t s){ return s && s<i9100_graphics_seq; }

unsigned ios7i9100_display_zc_enabled(void)
{
    return (i9100_display_zc_enabled == 1U && !i9100_zc_quarantined) ? 1U : 0U;
}

void ios7i9100_display_zc_note_fallback(void)
{
    i9100_zc_fallbacks++;
    i9100_fimd_restore_fb_locked();
}

#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
static struct {
    uint32_t pa;
    vm_offset_t va;
} sc03e_zc_va_cache[16];
static unsigned sc03e_zc_va_count;

static vm_offset_t sc03e_ensure_zc_va(uint32_t phys_addr)
{
    for (unsigned i = 0; i < sc03e_zc_va_count; i++) {
        if (sc03e_zc_va_cache[i].pa == phys_addr)
            return sc03e_zc_va_cache[i].va;
    }
    if (sc03e_zc_va_count >= 16U || !i9100_fb_map)
        return 0;
    vm_offset_t va = io_map_spec((vm_map_offset_t)phys_addr, I9100_PANEL_BYTES, VM_WIMG_WTHRU);
    if (!va)
        va = ml_io_map(phys_addr, I9100_PANEL_BYTES);
    if (va) {
        sc03e_zc_va_cache[sc03e_zc_va_count].pa = phys_addr;
        sc03e_zc_va_cache[sc03e_zc_va_count].va = va;
        __asm__ volatile("dmb ish" ::: "memory");
        sc03e_zc_va_count++;
    }
    return va;
}

vm_offset_t sc03e_active_scanout_va(void)
{
    uint32_t pa = i9100_scanout_pa;
    if (pa && pa != i9100_fb_physical) {
        unsigned n = sc03e_zc_va_count;
        for (unsigned i = 0; i < n && i < 16U; i++) {
            if (sc03e_zc_va_cache[i].pa == pa && sc03e_zc_va_cache[i].va)
                return sc03e_zc_va_cache[i].va;
        }
    }
    return i9100_fb_map;
}
#endif

/* [0]=magic 'FPS1', [1]=ring_idx, [2]=last_fimd_wait_us, [3]=changed_cnt,
 * [4]=unchanged_cnt, [5]=shd_hits, [6]=pend_hits, [7]=timeout_hits,
 * [8..23]=rolling last-16 frame timestamps (us) for exact live FPS calculation */
volatile uint32_t sc03e_fps_diag[24] = { 0x46505331U };

#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
extern volatile uint32_t sc03e_swap_diag[16];
unsigned sc03e_fps_format_diag(char *out, unsigned cap)
{
    if (!out || cap < 64U) return 0U;
    uint32_t ring = sc03e_fps_diag[1];
    uint32_t avg_us = 0U, fps_x10 = 0U, min_us = 0xFFFFFFFFU, max_us = 0U;
    uint32_t n = (ring >= 16U) ? 16U : ring;
    if (n >= 2U) {
        uint32_t prev = sc03e_fps_diag[8U + ((ring - n) & 15U)];
        uint64_t sum = 0ULL;
        for (uint32_t i = 1U; i < n; i++) {
            uint32_t cur = sc03e_fps_diag[8U + ((ring - n + i) & 15U)];
            uint32_t dt = cur - prev;
            if (dt > 0U && dt < 5000000U) {
                sum += dt;
                if (dt < min_us) min_us = dt;
                if (dt > max_us) max_us = dt;
            }
            prev = cur;
        }
        avg_us = (uint32_t)(sum / (uint64_t)(n - 1U));
        if (avg_us) fps_x10 = 10000000U / avg_us;
        if (min_us == 0xFFFFFFFFU) min_us = 0U;
    }
    int m = snprintf(out, cap,
        "FPS avg=%u.%u dt=%uus (min=%u max=%u) wait=%uus chg=%u unchg=%u shd=%u pend=%u to=%u\n"
        "SWAP ok=%u rej=%u noop=%u w33=%u(v=%u) mask=%x,%x surf=%u tx=%u mali_w=%uus fimd=%uus\n"
        "BRIGHT lvl=%u dark=%u sets=%u win4=%u win=%u wc4=%x sc=%x\n",
        fps_x10 / 10U, fps_x10 % 10U, avg_us, min_us, max_us,
        sc03e_fps_diag[2], sc03e_fps_diag[3], sc03e_fps_diag[4],
        sc03e_fps_diag[5], sc03e_fps_diag[6], sc03e_fps_diag[7],
        sc03e_swap_diag[1], sc03e_swap_diag[2], sc03e_swap_diag[3],
        sc03e_swap_diag[4], sc03e_swap_diag[6],
        sc03e_swap_diag[7], sc03e_swap_diag[8],
        sc03e_swap_diag[9], sc03e_swap_diag[10],
        sc03e_swap_diag[11], sc03e_swap_diag[12],
        sc03e_brightness_diag[1], sc03e_brightness_diag[2],
        sc03e_brightness_diag[3], sc03e_brightness_diag[7],
        sc03e_fimd_bright_regs[0], sc03e_fimd_bright_regs[1],
        sc03e_fimd_bright_regs[2]);
    if (m < 0) return 0U;
    return ((unsigned)m >= cap) ? (cap - 1U) : (unsigned)m;
}
#endif

int ios7i9100_display_present_phys(uint32_t phys_addr, uint32_t bytes,
                                   uint32_t stride, uint32_t fmt, uint64_t *seq)
{
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    /* Zero-copy direct FIMD0 RGB Video Mode flip (SHADOWCON protect + VIDW0xADD0B0/1B0/2;
     * NEVER touches I80 trigger FIMD+0x1A4) with hardware VSYNC shadow-latch wait via IOSleep(1). */
    if (!seq || !i9100_fimd_map || !ios7i9100_display_ready()) return 0;
    if (ios7i9100_display_refresh_blocked() || i9100_display_power_guard) return 0;
    if (fmt != 0x42475241U) return 0;
    if (stride != I9100_PANEL_ROW || bytes < I9100_PANEL_BYTES) return 0;
    if ((phys_addr & 0xfffU) != 0U) return 0;
    if (phys_addr < 0x90400000U || (uint64_t)phys_addr + I9100_PANEL_BYTES > 0x9DC00000ULL) return 0;

    uint64_t began = I9100_get_timebase();
    (void)sc03e_ensure_zc_va(phys_addr);
    uint32_t w = sc03e_active_win < 5U ? sc03e_active_win : 0U;
    int changed = (i9100_scanout_pa != phys_addr || i9100_scanout_stride != stride);
    if (changed) {
        boolean_t irq = ml_set_interrupts_enabled(FALSE);
        sc03e_fimd_lock();
        i9100_fimd_program_win0_unlocked(phys_addr, stride);
        *(volatile unsigned int *)(i9100_fimd_map + 0x130U) = (1U << 15) | (1U << 12) | 1U;
        *(volatile unsigned int *)(i9100_fimd_map + 0x134U) = (1U << 1);
        __asm__ volatile("dsb sy" ::: "memory");
        sc03e_fimd_unlock();
        ml_set_interrupts_enabled(irq);
        sc03e_fps_diag[3]++;
    } else {
        sc03e_fps_diag[4]++;
    }
    uint64_t flip_done = I9100_get_timebase();

    /* Wait for FIMD0 to latch the new scanout buffer at VSYNC (~16.67 ms max).
     * With dual-core SMP + 500 Hz (2 ms) Mach tick, return immediately on latch
     * with no artificial post-latch dead sleep. */
    if (changed) {
        int hit_shd = 0, hit_pend = 0;
        for (unsigned iter = 0; iter < 16U; iter++) {
            uint32_t shd = *(volatile unsigned int *)(i9100_fimd_map + 0x40A0U + 8U * w);
            uint32_t pend = *(volatile unsigned int *)(i9100_fimd_map + 0x134U) & (1U << 1);
            if (shd == phys_addr) { hit_shd = 1; break; }
            if (pend) { hit_pend = 1; break; }
            IOSleep(1);
        }
        if (hit_shd) sc03e_fps_diag[5]++;
        else if (hit_pend) sc03e_fps_diag[6]++;
        else sc03e_fps_diag[7]++;
    }
    uint64_t wait_done = I9100_get_timebase();
    sc03e_fps_diag[2] = (uint32_t)((wait_done - flip_done) / 24ULL);
    {
        uint32_t idx = sc03e_fps_diag[1];
        sc03e_fps_diag[8U + (idx & 15U)] = (uint32_t)(wait_done / 24ULL);
        sc03e_fps_diag[1] = idx + 1U;
    }

    struct I9100TimerSnapshot timer;
    I9100_timer_snapshot(&timer);
    i9100_frame_performance.frames++;
    i9100_frame_performance.copy_us = (uint32_t)((flip_done - began) / 24ULL);
    i9100_frame_performance.gap_ms = i9100_perf_last_ticks ?
        (uint32_t)((began - i9100_perf_last_ticks) / 24000ULL) : 0;
    i9100_frame_performance.irq_delta = i9100_perf_last_ticks ?
        timer.irq_count - i9100_perf_last_irqs : 0;
    i9100_perf_last_ticks = began;
    i9100_irq_frame_tick = (uint32_t)began;
    i9100_irq_frame_seen = 1;
    i9100_perf_last_irqs = timer.irq_count;
    i9100_zc_presents++;
    i9100_panel_console_enabled = 0;
    sc03e_fb_shadow_valid = 0;
    *seq = i9100_graphics_seq++;
    if (!i9100_graphics_seq) i9100_graphics_seq = 1;
    return 1;
#else
    uint32_t render_width = 0, render_height = 0, render_row = 0;
    uint64_t footprint, start_ticks, timeout_ticks;
    boolean_t irq;
    int done = 0;

    if (!seq || !i9100_display_zc_enabled || i9100_zc_quarantined) return 0;
    if (!i9100_fimd_map || !ios7i9100_display_ready()) return 0;
    if (ios7i9100_display_refresh_blocked() || i9100_display_power_guard) return 0;
    if (fmt != 0x42475241U) return 0;
    if (!ios7i9100_display_render_size(&render_width, &render_height, &render_row)) return 0;
    if (render_width != 480U || render_height != 800U) return 0;
    if (phys_addr < 0x40000000U || (phys_addr & 63U) != 0U) return 0;
    if (stride < 1920U || (stride & 63U) != 0U || (stride - 1920U) > 8191U) return 0;
    footprint = (uint64_t)stride * 800ULL;
    if ((uint64_t)bytes < footprint) return 0;
    if ((uint64_t)phys_addr + footprint > 0x80000000ULL) return 0;

    irq = ml_set_interrupts_enabled(FALSE);
    i9100_fimd_program_win0_unlocked(phys_addr, stride);
    *(volatile unsigned int *)(i9100_fimd_map + 0x1A4) = 3;
    __asm__ volatile("dsb sy" ::: "memory");
    ml_set_interrupts_enabled(irq);

    /* Bounded poll for I80 SWTRGCMD_I80 completion (50 ms at 24 MHz MCT = 1,200,000 ticks). */
    start_ticks = I9100_get_timebase();
    timeout_ticks = 1200000ULL;
    for (;;) {
        uint32_t trig = *(volatile unsigned int *)(i9100_fimd_map + 0x1A4);
        if ((trig & 1U) == 0U) { done = 1; break; }
        if ((I9100_get_timebase() - start_ticks) >= timeout_ticks) break;
    }
    if (!done) {
        i9100_zc_timeouts++;
        i9100_zc_quarantined = 1U;
        i9100_fimd_restore_fb_locked();
        return 0;
    }

    i9100_zc_presents++;
    i9100_panel_console_enabled = 0;
    *seq = i9100_graphics_seq++;
    if (!i9100_graphics_seq) i9100_graphics_seq = 1;
    return 1;
#endif
}

static int i9100_video_ok(const boot_args *a)
{
    unsigned long long ramend = (unsigned long long)a->physBase + a->memSize;
    return a->Revision==1 && a->Version==2 && a->virtBase==0x80000000U &&
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
        a->physBase==0x40000000U && a->memSize>=0x10000000U && a->memSize<=0x3F000000U &&
#else
        a->physBase==0x40000000U && a->memSize>=0x20000000U &&
#endif
        a->topOfKernelData>=a->physBase && !(a->topOfKernelData&0x3fffU) &&
        (unsigned long long)a->topOfKernelData+0x220000U<=ramend &&
        a->Video.v_width==I9100_PANEL_W && a->Video.v_height==I9100_PANEL_H &&
        a->Video.v_rowBytes==I9100_PANEL_ROW && a->Video.v_depth==32 &&
        !(a->Video.v_baseAddr&3U) &&
        a->Video.v_baseAddr >= 0x40000000U && a->Video.v_baseAddr < 0x80000000U;
}

void ios7i9100_checkpoint(boot_args *a, unsigned int stage)
{
    if(i9100_fatal_active) return;
    if(stage==6){
        if(a->Video.v_baseAddr >= 0x40000000U && a->Video.v_baseAddr < 0x80000000U && !(a->Video.v_baseAddr & 3U)){
            i9100_fb_physical=a->Video.v_baseAddr;
            i9100_pixels=(volatile unsigned int *)i9100_fb_physical;
        }
        if(!i9100_video_ok(a)) ios7i9100_final_boundary(1);
        gPESocDispatch.uart_putc=ios7i9100_debug_putc;
        gPESocDispatch.uart_getc=i9100_getc;
        gPESocDispatch.uart_init=i9100_uart_init;
        i9100_puts("i9100 stage6 video ok\n");
    }
    if(stage!=i9100_stage+1U||stage<6||stage>10){
        if(!(stage==6&&i9100_stage==0)) ios7i9100_final_boundary(3);
    }
    i9100_stage=stage;
    i9100_trace(0x100U | stage, 0, 0, 0, 0, 0);
    if(stage==7) i9100_puts("i9100 stage7\n");
    else if(stage==8) i9100_puts("i9100 stage8\n");
    else if(stage==9) i9100_puts("i9100 stage9\n");
    else if(stage==10) i9100_puts("i9100 stage10\n");
}

void PE_init_SocSupport_stub(void)
{
    DTEntry chosen;
    ios7lab_i9100_handoff *h=0;
    unsigned int size=0;
    boot_args *args=(boot_args *)PE_state.bootArgs;
    vm_offset_t fb;
    static ios7lab_i9100_handoff i9100_default_handoff;
    i9100_trace_pmu=ml_io_map(0x10020000, 0x4000);
    int lpm_loader=0;
    i9100_lpm_loader_supported=PE_parse_boot_argn("i9100lpmloader",&lpm_loader,4) && lpm_loader==1;
    if(i9100_lpm_loader_supported)i9100_lpm_gpio=ml_io_map(0x11000000,4096);
#if !defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    (void)PE_parse_boot_argn("i9100panelsleep",&i9100_panel_sleep_enabled,sizeof(i9100_panel_sleep_enabled));
    if(i9100_panel_sleep_enabled==1){
        i9100_panel_gpio=ml_io_map(0x11000000,4096);
        i9100_panel_spi.io=(struct i9100_panel_spi_io){(void *)i9100_panel_gpio,
            i9100_panel_gpio_read,i9100_panel_gpio_write,i9100_panel_delay,i9100_panel_enter,i9100_panel_leave};
        i9100_panel_sleep.io=(struct i9100_panel_sleep_io){&i9100_panel_spi,
            i9100_panel_read_byte,i9100_panel_command,i9100_panel_scan_read,i9100_panel_scan_write,i9100_panel_wait};
        i9100_panel_diag_publish();
    }
#endif
    i9100_trace_cell=ml_io_map(I9100_TRACE_CELL_PA, 0x1000);
    i9100_previous_charge_usb_capture(i9100_previous_charge_usb_diag,
        (const volatile uint32_t *)i9100_trace_cell);
    i9100_capture_charge_clock_boot();
    i9100_cpu_hw_diag_sample(i9100_trace_pmu);
    int panic_recovery = 0;
    i9100_panic_recovery_enabled =
        PE_parse_boot_argn("i9100panicrecovery", &panic_recovery,
            sizeof(panic_recovery)) && panic_recovery == 1;
    int reboot_download = 0;
    i9100_os_reboot_download =
        PE_parse_boot_argn("i9100rebootdownload", &reboot_download,
            sizeof(reboot_download)) && reboot_download == 1;
    int wdt_test=0;
    i9100_wdt_reboot_test=i9100_os_reboot_download &&
        PE_parse_boot_argn("i9100wdtreboottest",&wdt_test,sizeof(wdt_test)) && wdt_test==1;
    if (i9100_wdt_reboot_test) {
        i9100_reboot_cmu=ml_io_map(0x10030000,0x10000);
        i9100_reboot_wdt=ml_io_map(0x10060000,0x1000);
    }
    i9100_wdt_reboot_diag[1]=i9100_wdt_reboot_test;
    i9100_wdt_reboot_diag[2]=i9100_reboot_cmu && i9100_reboot_wdt;
    int wdt_live = 0;
    if (PE_parse_boot_argn("i9100wdtlive", &wdt_live, sizeof(wdt_live)) && wdt_live == 1) {
        if (!i9100_reboot_cmu) i9100_reboot_cmu = ml_io_map(0x10030000, 0x10000);
        if (!i9100_reboot_wdt) i9100_reboot_wdt = ml_io_map(0x10060000, 0x1000);
        if (i9100_trace_pmu && i9100_reboot_cmu && i9100_reboot_wdt) {
            const uint32_t reload = 45000U; /* ~15-20s at PCLK/256/128 */
            *(volatile uint32_t *)(i9100_trace_pmu + 0x808U) = 0x12345678U;
            *(volatile uint32_t *)(i9100_trace_pmu + 0x80cU) = 0x12345671U;
            __asm__ volatile("dsb sy" ::: "memory");
            *(volatile uint32_t *)(i9100_reboot_cmu + 0xc960U) |= I9100_WDT_GATE;
            __asm__ volatile("dsb sy" ::: "memory");
            *(volatile uint32_t *)(i9100_reboot_wdt + 0U) &= ~0x25U;
            __asm__ volatile("dsb sy" ::: "memory");
            *(volatile uint32_t *)(i9100_reboot_wdt + 4U) = reload;
            *(volatile uint32_t *)(i9100_reboot_wdt + 8U) = reload;
            *(volatile uint32_t *)(i9100_reboot_wdt + 0U) = I9100_WDT_CONTROL;
            __asm__ volatile("dsb sy" ::: "memory");
            i9100_wdt_live_diag.timeout_reload = reload;
            i9100_wdt_live_diag.enabled = 1U;
        }
    }
    PE_halt_restart = i9100_halt_restart;
    if (DTLookupEntry(0,"/chosen",&chosen)==kSuccess) {
        struct I9100PreviousBoot *previous=0;
        unsigned previous_bytes=0;
        if (DTGetProperty(chosen,I9100_PREVIOUS_BOOT_PROPERTY,
                          (void **)&previous,&previous_bytes)==kSuccess &&
            previous && previous_bytes==sizeof(*previous) &&
            previous->magic==I9100_PREVIOUS_BOOT_MAGIC && previous->version==1 &&
            previous->bytes==sizeof(*previous) && !(previous->valid&~7U))
            memcpy(&i9100_previous_boot,previous,sizeof(*previous));
        struct I9100BootSource *source=0;unsigned source_bytes=0;
        if(DTGetProperty(chosen,I9100_BOOT_SOURCE_PROPERTY,(void**)&source,&source_bytes)==kSuccess &&
           source && source_bytes==sizeof(*source) && source->magic==I9100_BOOT_SOURCE_MAGIC &&
           source->version==1 && !(source->flags&~3U))
            memcpy(&i9100_boot_source,source,sizeof(*source));
    }
    i9100_trace(0x108, 0, 0, 0, 0, 0);
    if(!i9100_video_ok(args)) ios7i9100_final_boundary(4);

    if(DTLookupEntry(0,"/chosen",&chosen)==kSuccess &&
       DTGetProperty(chosen,IOS7LAB_I9100_DT_PROPERTY,(void **)&h,&size)==kSuccess &&
       size==128&&h&&h->magic==IOS7LAB_I9100_MAGIC&&h->version==1&&
       h->bytes==128&&h->machine==0x4210U){
        /* loader-provided handoff accepted */
    }else{
        i9100_default_handoff.magic=IOS7LAB_I9100_MAGIC; i9100_default_handoff.version=1;
        i9100_default_handoff.bytes=128; i9100_default_handoff.flags=IOS7LAB_I9100_FLAGS;
        i9100_default_handoff.machine=0x4210U;
        i9100_default_handoff.disp_physical=args->Video.v_baseAddr;
        i9100_default_handoff.dma_address=args->Video.v_baseAddr;
        i9100_default_handoff.dma_stride=I9100_PANEL_ROW; i9100_default_handoff.dma_xy=0;
        i9100_default_handoff.width=I9100_PANEL_W; i9100_default_handoff.height=I9100_PANEL_H;
        i9100_default_handoff.row_bytes=I9100_PANEL_ROW; i9100_default_handoff.pixel_format=0x42475241U;
        i9100_default_handoff.framebuffer_bytes=I9100_PANEL_BYTES;
        i9100_default_handoff.memory_base=args->physBase;
        i9100_default_handoff.memory_bytes=args->memSize;
        i9100_default_handoff.top_of_kernel_data=args->topOfKernelData;
        i9100_default_handoff.checkpoint_count=5;
        h=&i9100_default_handoff;
    }
    (void)h;
    (void)PE_parse_boot_argn("i9100perf", &i9100_perf_strip, sizeof(i9100_perf_strip));
    {
        int zc = 0;
        if (PE_parse_boot_argn("display_zc", &zc, sizeof(zc)) && zc == 1)
            i9100_display_zc_enabled = 1U;
    }
    {
        extern int i9100_als_boot_init(int boot_arg_present, uint32_t boot_arg_value);
        uint32_t als_val = 0U;
        int als_present = PE_parse_boot_argn("i9100als", &als_val, sizeof(als_val)) ? 1 : 0;
        (void)i9100_als_boot_init(als_present, als_val);
    }
    {
        extern int i9100_haptic_boot_init(int boot_arg_present, uint32_t boot_arg_value);
        uint32_t haptic_val = 0U;
        int haptic_present = PE_parse_boot_argn("i9100haptic", &haptic_val, sizeof(haptic_val)) ? 1 : 0;
        (void)i9100_haptic_boot_init(haptic_present, haptic_val);
    }
    {
        extern int i9100_sensors_boot_init(int boot_arg_present, uint32_t boot_arg_value);
        uint32_t sensors_val = 0U;
        int sensors_present = PE_parse_boot_argn("i9100sensors", &sensors_val, sizeof(sensors_val)) ? 1 : 0;
        (void)i9100_sensors_boot_init(sensors_present, sensors_val);
    }
    {
        extern int i9100_audio_boot_init(int boot_arg_present, uint32_t boot_arg_value);
        uint32_t audio_val = 0U;
        int audio_present = PE_parse_boot_argn("i9100audio", &audio_val, sizeof(audio_val)) ? 1 : 0;
        (void)i9100_audio_boot_init(audio_present, audio_val);
    }
    {
        extern int i9100_camera_boot_init(int boot_arg_present, uint32_t boot_arg_value);
        uint32_t camera_val = 0U;
        int camera_present = PE_parse_boot_argn("i9100camera", &camera_val, sizeof(camera_val)) ? 1 : 0;
        (void)i9100_camera_boot_init(camera_present, camera_val);
    }
    {
        extern int i9100_bt_diag_boot_init(int boot_arg_present, uint32_t boot_arg_value);
        uint32_t bt_val = 0U;
        int bt_present = PE_parse_boot_argn("i9100bt", &bt_val, sizeof(bt_val)) ? 1 : 0;
        (void)i9100_bt_diag_boot_init(bt_present, bt_val);
    }
    {
        extern int i9100_mfc_boot_init(int boot_arg_present, uint32_t boot_arg_value);
        uint32_t mfc_val = 0U;
        int mfc_present = PE_parse_boot_argn("i9100mfc", &mfc_val, sizeof(mfc_val)) ? 1 : 0;
        (void)i9100_mfc_boot_init(mfc_present, mfc_val);
    }
    {
        extern int i9100_wifi_boot_init(int boot_arg_present, uint32_t boot_arg_value);
        uint32_t wifi_val = 0U;
        int wifi_present = PE_parse_boot_argn("i9100wifi", &wifi_val, sizeof(wifi_val)) ? 1 : 0;
        (void)i9100_wifi_boot_init(wifi_present, wifi_val);
    }
    {
        extern int i9100_bus_boot_init(int boot_arg_present, uint32_t boot_arg_value);
        uint32_t bus_val = 0U;
        int bus_present = PE_parse_boot_argn("i9100bus", &bus_val, sizeof(bus_val)) ? 1 : 0;
        (void)i9100_bus_boot_init(bus_present, bus_val);
    }

    fb=io_map_spec((vm_map_offset_t)i9100_fb_physical, I9100_PANEL_BYTES, VM_WIMG_WTHRU);
    if(!fb) fb=ml_io_map(i9100_fb_physical, I9100_PANEL_BYTES);
    i9100_uart2_map=ml_io_map(I9100_UART2_PA, 4096);
    i9100_uart0_map=ml_io_map(I9100_UART0_PA, 4096);
    i9100_usbcdc_setmap();
    if(!fb || (!i9100_uart2_map && !i9100_uart0_map)) ios7i9100_final_boundary(5);

    i9100_pixels=(volatile unsigned int *)fb;
    i9100_fb_map=fb;
    PE_state.video.v_baseAddr=fb;
    PE_state.video.v_rowBytes=I9100_PANEL_ROW; PE_state.video.v_width=I9100_PANEL_W;
    PE_state.video.v_height=I9100_PANEL_H; PE_state.video.v_depth=32;

    gPESocDispatch.uart_putc=ios7i9100_debug_putc;
    gPESocDispatch.uart_getc=i9100_getc;
    gPESocDispatch.uart_init=i9100_uart_init;
    gPESocDispatch.interrupt_init=I9100_interrupt_init;
    gPESocDispatch.timebase_init=I9100_timebase_init;
    gPESocDispatch.handle_interrupt=I9100_handle_interrupt;
    gPESocDispatch.get_timebase=I9100_get_timebase;
    gPESocDispatch.timer_value=I9100_timer_value;
    gPESocDispatch.timer_enabled=I9100_timer_enabled;

    {
        PE_Video cv=PE_state.video;
        cv.v_baseAddr=i9100_fb_physical|1U; cv.v_baseAddrHigh=0;
        cv.v_offset=0; cv.v_length=I9100_PANEL_BYTES;
        cv.v_width=I9100_PANEL_W; cv.v_height=I9100_PANEL_H; cv.v_rowBytes=I9100_PANEL_ROW; cv.v_depth=32;
        cv.v_scale=kPEScaleFactor1x;
        initialize_screen(&cv,kPETextMode);
    }
    ios7i9100_checkpoint(args, 9);
    __asm__ volatile("" ::: "memory");

    /* Map FIMD controller */
    i9100_fimd_map = ml_io_map(0x11C00000, 0x10000);
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    /* Adopt-don't-drive: S-Boot leaves FIMD0 -> MIPI-DSIM0 -> s6e8aa0 running
     * continuously in RGB video mode. Identify which window is scanning our
     * adopted buffer without touching DSIM, SYSREG, or WINCON. */
    if (i9100_fimd_map) {
        sc03e_active_win = 0U;
        for (unsigned w = 0U; w < 5U; w++) {
            unsigned wc = *(volatile unsigned int *)(i9100_fimd_map + 0x20U + 4U * w);
            unsigned add = *(volatile unsigned int *)(i9100_fimd_map + 0xA0U + 8U * w);
            if ((wc & 1U) && add == i9100_fb_physical) {
                sc03e_active_win = w;
                break;
            }
        }
        i9100_scanout_pa = i9100_fb_physical;
        i9100_scanout_stride = I9100_PANEL_ROW;
    }
#else
    vm_offset_t sysreg = ml_io_map(0x10010000, 4096);
    if (sysreg) {
        *(volatile unsigned int *)(sysreg + 0x210) |= (1U << 1); /* LCD bypass */
    }

    if (i9100_fimd_map) {
        /* Read live buffers of all windows */
        unsigned int bufs[5];
        bufs[0] = *(volatile unsigned int *)(i9100_fimd_map + 0xA0);
        bufs[1] = *(volatile unsigned int *)(i9100_fimd_map + 0xA8);
        bufs[2] = *(volatile unsigned int *)(i9100_fimd_map + 0xB0);
        bufs[3] = *(volatile unsigned int *)(i9100_fimd_map + 0xB8);
        bufs[4] = *(volatile unsigned int *)(i9100_fimd_map + 0xC0);

        /* Clear any live buffer S-Boot used to black */
        int w;
        for (w = 0; w < 5; w++) {
            if (bufs[w] >= 0x40000000U && bufs[w] < 0x80000000U && bufs[w] != i9100_fb_physical) {
                vm_offset_t mb = ml_io_map(bufs[w], 1536000);
                if (mb) {
                    volatile unsigned int *p = (volatile unsigned int *)mb;
                    unsigned int i;
                    for (i = 0; i < 480 * 800; i++) p[i] = 0xFF000000U;
                }
            }
        }

        /* Disable overlay windows 1, 2, 3, 4 */
        *(volatile unsigned int *)(i9100_fimd_map + 0x24) = 0;
        *(volatile unsigned int *)(i9100_fimd_map + 0x28) = 0;
        *(volatile unsigned int *)(i9100_fimd_map + 0x2C) = 0;
        *(volatile unsigned int *)(i9100_fimd_map + 0x30) = 0;

        /* Clear PRTCON protect */
        *(volatile unsigned int *)(i9100_fimd_map + 0x0C) = 0;

        /* Protect shadow registers during configuration */
        *(volatile unsigned int *)(i9100_fimd_map + 0x34) = (1U << 10) | 1U;

        /* Repoint Window 0 to our framebuffer */
        *(volatile unsigned int *)(i9100_fimd_map + 0xA0) = i9100_fb_physical;
        *(volatile unsigned int *)(i9100_fimd_map + 0xD0) = i9100_fb_physical + 480 * 800 * 4;
        *(volatile unsigned int *)(i9100_fimd_map + 0x100) = (480 * 4) | (0 << 13);
        i9100_scanout_pa = i9100_fb_physical;
        i9100_scanout_stride = 1920U;
        *(volatile unsigned int *)(i9100_fimd_map + 0x40) = 0;
        *(volatile unsigned int *)(i9100_fimd_map + 0x44) = (479U << 11) | 799U;
        *(volatile unsigned int *)(i9100_fimd_map + 0x48) = 480 * 800;

        /* WINCON0: 24bpp 888, word swap, window enable */
        unsigned int orig_w0 = *(volatile unsigned int *)(i9100_fimd_map + 0x20);
        unsigned int new_w0 = (orig_w0 & ~(0xFU << 2)) | (11U << 2) | (1U << 15) | 1U;
        *(volatile unsigned int *)(i9100_fimd_map + 0x20) = new_w0;

        /* Unprotect shadow: allow update at vsync */
        *(volatile unsigned int *)(i9100_fimd_map + 0x34) = 1U;

        /* Enable video output in VIDCON0 */
        *(volatile unsigned int *)(i9100_fimd_map + 0x00) |= 3U;

        /* Forward RGB order */
        *(volatile unsigned int *)(i9100_fimd_map + 0x2020) = 0;

        /* Trigger I80 command */
        *(volatile unsigned int *)(i9100_fimd_map + 0x1A4) = 3;
    }
#endif

    /* Clear framebuffer to black */
    {
        unsigned int i;
        for (i = 0; i < I9100_PANEL_W * I9100_PANEL_H; i++) i9100_pixels[i] = 0xFF000000U;
    }
    i9100f_wiped = 1;
    i9100f_cx = 0;
    i9100f_cy = 0;

    I9100_FIMD_TRIGGER();

    i9100_puts("\n========================================\n");
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    i9100_puts("  Darwin/XNU iOS 7 for Galaxy S III alpha\n");
    i9100_puts("  Exynos 4412 Quad Cortex-A9 (SC-03E)\n");
    i9100_puts("  HD Super AMOLED Console 720x1280 OK!\n");
#else
    i9100_puts("  Darwin/XNU iOS 7 for Samsung Galaxy S2\n");
    i9100_puts("  Exynos 4210 Dual Cortex-A9 (GT-I9100)\n");
    i9100_puts("  AMOLED Display Console 480x800 OK!\n");
#endif
    i9100_puts("========================================\n\n");
}

/* Fast panel console */
#define I9100F_W 8U
#define I9100F_H 16U
#define I9100F_COLS I9100_PANEL_COLS
#define I9100F_ROWS (I9100_PANEL_H / 16U)
#define I9100F_FB_W I9100_PANEL_W
#define I9100F_FB_H I9100_PANEL_H
extern unsigned char iso_font[];
extern boolean_t pmap_initialized;

static void i9100f_blank_line(volatile unsigned int *fb, unsigned int y)
{
    unsigned int x, yy;
    for (yy = 0; yy < 16; yy++) {
        volatile unsigned int *row = fb + (y + yy) * I9100F_FB_W;
        for (x = 0; x < I9100F_FB_W; x += 8) {
            row[x + 0] = 0xFF000000U;
            row[x + 1] = 0xFF000000U;
            row[x + 2] = 0xFF000000U;
            row[x + 3] = 0xFF000000U;
            row[x + 4] = 0xFF000000U;
            row[x + 5] = 0xFF000000U;
            row[x + 6] = 0xFF000000U;
            row[x + 7] = 0xFF000000U;
        }
    }
}

static void i9100f_scroll_up(volatile unsigned int *fb)
{
    /* Scroll up by 4 lines (64 pixels = 4 * 16) at once with burst bcopy */
    const unsigned int scroll_lines = 64U;
    const unsigned int first_row = i9100_panic_header_frozen ? 256U : 0U;
    const unsigned int copy_words = I9100F_FB_W * (I9100F_FB_H - scroll_lines - first_row);

    bcopy((const void *)(uintptr_t)(fb + (I9100F_FB_W * (first_row + scroll_lines))),
          (void *)(uintptr_t)(fb + I9100F_FB_W * first_row),
          copy_words * sizeof(unsigned int));

    /* Blank the bottom 64 lines */
    volatile unsigned int *bottom = fb + I9100F_FB_W * (I9100F_FB_H - scroll_lines);
    unsigned int blank_words = I9100F_FB_W * scroll_lines;
    for (unsigned int i = 0; i < blank_words; i++) {
        bottom[i] = 0xFF000000U;
    }
}

static void i9100f_newline(volatile unsigned int *fb)
{
    i9100f_cx = 0;
    if (i9100f_cy + 16U >= I9100F_FB_H) {
        i9100f_scroll_up(fb);
        i9100f_cy = I9100F_FB_H - 64U;
    } else {
        i9100f_cy += 16U;
        i9100f_blank_line(fb, i9100f_cy);
    }
    I9100_FIMD_TRIGGER();
}

void ios7i9100_fast_putc(char c)
{
    volatile unsigned int *fb = i9100_pixels;
    unsigned int x, y;
    unsigned char uc = (unsigned char)c;
    if (!i9100_panel_console_enabled) return;

    if (!i9100f_remapped && pmap_initialized && !i9100_fatal_active) {
        vm_offset_t nfb = io_map_spec((vm_map_offset_t)i9100_fb_physical, I9100_PANEL_BYTES, VM_WIMG_WTHRU);
        if (!nfb) nfb = ml_io_map(i9100_fb_physical, I9100_PANEL_BYTES);
        if (nfb) { i9100_pixels = (volatile unsigned int *)nfb; fb = i9100_pixels; i9100_fb_map = nfb; }
        vm_offset_t nfimd = ml_io_map(0x11C00000, 0x10000);
        if (nfimd) { i9100_fimd_map = nfimd; }
        i9100f_remapped = 1;
    }
    if (!fb) return;
    if (!i9100f_wiped) {
        unsigned int i, n = I9100F_FB_W * I9100F_FB_H;
        for (i = 0; i < n; i++) fb[i] = 0xFF000000U;
        i9100f_wiped = 1;
        i9100f_cx = 0; i9100f_cy = 0;
    }
    if(i9100_panic_header_frozen && i9100f_cy<256U){
        i9100f_cx=0;i9100f_cy=256U;
    }
    if (c == '\n') {
        i9100f_newline(fb);
    }
    else if (c == '\r') { i9100f_cx = 0; }
    else if (c == '\t') {
        i9100f_cx = (i9100f_cx + 32) & ~31U;
        if (i9100f_cx + 8 > I9100F_FB_W) i9100f_newline(fb);
    }
    else if (uc >= 32 && uc < 127) {
        unsigned char *g = &iso_font[uc * 16];
        for (y = 0; y < 16; y++) {
            unsigned char bits = g[y];
            volatile unsigned int *row =
                fb + (i9100f_cy + y) * I9100F_FB_W + i9100f_cx;
            for (x = 0; x < 8; x++)
                row[x] = (bits & (1U << x)) ? 0xFFFFFFFFU : 0xFF000000U;
        }
        i9100f_cx += 8;
        if (i9100f_cx + 8 > I9100F_FB_W) {
            i9100f_newline(fb);
        }
    }
}
#endif
