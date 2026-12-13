#ifndef IOS7_LEO_DISPLAY_BACKEND_H
#define IOS7_LEO_DISPLAY_BACKEND_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Genuine mapped PE backend, no arbitrary physical address argument. */
int ios7leo_display_ready(void);
int ios7leo_display_present(const uint8_t *pixels,uint32_t bytes,uint32_t row,
                           uint32_t format,uint64_t *completed_sequence);
int ios7leo_display_completed(uint64_t sequence);
#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
int ios7leo_display_power(uint32_t state);
#if defined(__cplusplus)
extern "C" {
#endif
unsigned ios7i9100_display_zc_enabled(void);
int ios7i9100_display_present_phys(uint32_t phys_addr, uint32_t bytes,
                                   uint32_t stride, uint32_t fmt,
                                   uint64_t *completed_sequence);
void ios7i9100_display_zc_note_fallback(void);
uint32_t ios7i9100_display_fb_physical(void);
void *ios7i9100_display_fb_kva(void);
uint64_t ios7i9100_display_timebase(void);
int ios7i9100_display_commit_hw_scaled(uint64_t began_ticks,
                                       uint32_t fb_phys_addr,
                                       uint32_t *out_i80_wait_us,
                                       uint32_t *out_i80_was_busy,
                                       uint64_t *completed_sequence);
int ios7i9100_mali_scale_present_to_fimd(uint32_t src_phys,
                                         uint32_t src_w,
                                         uint32_t src_h,
                                         uint32_t src_stride,
                                         uint32_t *out_fb_phys,
                                         void **out_fb_kva);
void ios7i9100_gpu_flight_record(uint32_t surface_id,
                                 uint32_t fb_pa,
                                 const uint8_t *fb_kva,
                                 uint32_t copy_us,
                                 uint32_t i80_wait_us,
                                 uint32_t flags);
void ios7i9100_mali_on_display_blank(void);
#if defined(__cplusplus)
}
#endif
typedef int (*ios7i9100_mali_fence_wait_fn)(uint64_t fence_seq, uint32_t timeout_ms);
typedef int (*ios7i9100_mali_quarantine_fn)(void);
typedef void (*ios7i9100_display_release_fn)(uint32_t surface_id, uint64_t release_fence);
void ios7i9100_display_register_fence_hooks(ios7i9100_mali_fence_wait_fn wait_fn,
                                            ios7i9100_mali_quarantine_fn quarantined_fn,
                                            ios7i9100_display_release_fn release_fn);
int ios7i9100_display_set_surface_zc(uint32_t surface_id, uint32_t phys_addr,
                                     uint64_t acquire_fence, uint64_t release_fence,
                                     uint32_t is_non_cacheable);
int ios7i9100_display_lookup_surface_pages(uint32_t surface_id,
                                           uint32_t mark_scanout_nc,
                                           uint32_t *out_page_pas,
                                           uint32_t max_pages,
                                           uint32_t *out_page_count,
                                           uint32_t *out_width,
                                           uint32_t *out_height,
                                           uint32_t *out_stride,
                                           uint32_t *out_alloc_bytes,
                                           uint32_t *out_phys_base,
                                           void **out_retained_desc);
uint32_t ios7i9100_display_active_scanout_surface_id(uint32_t *out_width,
                                                     uint32_t *out_height,
                                                     uint32_t *out_stride);
#endif
#ifdef __cplusplus
}
#endif
#endif
