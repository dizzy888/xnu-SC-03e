#ifndef I9100_SCALED_FRAME_H
#define I9100_SCALED_FRAME_H
#include <stdint.h>
/* Wave 31A-1: Exact 4/3 output mapping for an integer 360x600 BGRA render canvas.
 * Physical FIMD remains 480x800. Hot SWAR Row-Major scaler + 3-source-row dirty
 * group skipping live in i9100_scaled_frame_fast.c (-O2 -mgeneral-regs-only). */
#ifdef __cplusplus
extern "C" {
#endif
static inline uint32_t i9100_blend4(uint32_t a,uint32_t b,uint32_t c,uint32_t d,
 unsigned wx,unsigned wy)
{
 unsigned wa=(4U-wx)*(4U-wy),wb=wx*(4U-wy),wc=(4U-wx)*wy,wd=wx*wy;
 uint32_t rb=((a&0x00ff00ffU)*wa+(b&0x00ff00ffU)*wb+(c&0x00ff00ffU)*wc+(d&0x00ff00ffU)*wd+0x00080008U);
 uint32_t ga=(((a>>8)&0x00ff00ffU)*wa+((b>>8)&0x00ff00ffU)*wb+((c>>8)&0x00ff00ffU)*wc+((d>>8)&0x00ff00ffU)*wd+0x00080008U);
 return ((rb>>4)&0x00ff00ffU)|((ga<<4)&0xff00ff00U);
}
static inline uint32_t i9100_blend2h(uint32_t a,uint32_t b,unsigned wx)
{
 unsigned wa=(4U-wx)*4U,wb=wx*4U;
 uint32_t rb=((a&0x00ff00ffU)*wa+(b&0x00ff00ffU)*wb+0x00080008U);
 uint32_t ga=(((a>>8)&0x00ff00ffU)*wa+((b>>8)&0x00ff00ffU)*wb+0x00080008U);
 return ((rb>>4)&0x00ff00ffU)|((ga<<4)&0xff00ff00U);
}
/* [0]=frames, [1]=full_frames, [2]=groups_drawn, [3]=groups_skipped */
extern volatile uint32_t i9100_scaled_dirty_diag[4];
void i9100_expand_canvas_invalidate(void);
int i9100_expand_canvas(volatile uint32_t *destination,const uint8_t *source,
 uint32_t bytes,uint32_t stride);
int i9100_expand_canvas_320x534(volatile uint32_t *destination,const uint8_t *source,
 uint32_t bytes,uint32_t stride);
int i9100_downsample_canvas_720x1200(volatile uint32_t *destination,const uint8_t *source,
 uint32_t bytes,uint32_t stride);
int i9100_downsample_canvas_640x1066(volatile uint32_t *destination,const uint8_t *source,
 uint32_t bytes,uint32_t stride);
#ifdef __cplusplus
}
#endif
#endif
