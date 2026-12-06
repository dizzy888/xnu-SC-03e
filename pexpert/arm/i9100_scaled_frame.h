#ifndef I9100_SCALED_FRAME_H
#define I9100_SCALED_FRAME_H
#include <stdint.h>
/* Wave 30B: Exact 4/3 output mapping for an integer 360x600 BGRA render canvas.
 * Physical FIMD remains 480x800. 100% pure-integer ARMv7 GPR SWAR (zero VFP/NEON):
 * separable 90->120 horizontal tile cache (x4 unshifted packed rb/ga lanes) +
 * branch-free 3->4 vertical SWAR blend with 4-word burst stores.
 * Bit-exact (0 LSB error) with the scalar 16-weight bilinear i9100_blend4 oracle. */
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

/* Horizontally expand 90 source pixels into 120 unshifted x4 SWAR sums:
 * each 16-bit lane holds 0..1020 (no cross-lane overflow), zero multiplies. */
static inline void i9100_swar_expand_h90(const uint32_t *src, unsigned is_last_tile,
 uint32_t *h_rb, uint32_t *h_ga)
{
 const uint32_t M = 0x00ff00ffU;
 uint32_t p0 = src[0];
 uint32_t rb0 = p0 & M, ga0 = (p0 >> 8) & M;
 unsigned groups = is_last_tile ? 29U : 30U;
 for (unsigned g = 0; g < groups; g++) {
  const uint32_t *sp = src + g * 3U;
  uint32_t p1 = sp[1], p2 = sp[2], p3 = sp[3];
  uint32_t rb1 = p1 & M, ga1 = (p1 >> 8) & M;
  uint32_t rb2 = p2 & M, ga2 = (p2 >> 8) & M;
  uint32_t rb3 = p3 & M, ga3 = (p3 >> 8) & M;
  unsigned d = g * 4U;
  h_rb[d]      = rb0 << 2;
  h_ga[d]      = ga0 << 2;
  h_rb[d + 1U] = rb0 + rb1 + (rb1 << 1);
  h_ga[d + 1U] = ga0 + ga1 + (ga1 << 1);
  h_rb[d + 2U] = (rb1 + rb2) << 1;
  h_ga[d + 2U] = (ga1 + ga2) << 1;
  h_rb[d + 3U] = rb2 + (rb2 << 1) + rb3;
  h_ga[d + 3U] = ga2 + (ga2 << 1) + ga3;
  rb0 = rb3;
  ga0 = ga3;
 }
 if (is_last_tile) {
  uint32_t p1 = src[88], p2 = src[89];
  uint32_t rb1 = p1 & M, ga1 = (p1 >> 8) & M;
  uint32_t rb2 = p2 & M, ga2 = (p2 >> 8) & M;
  h_rb[116] = rb0 << 2;
  h_ga[116] = ga0 << 2;
  h_rb[117] = rb0 + rb1 + (rb1 << 1);
  h_ga[117] = ga0 + ga1 + (ga1 << 1);
  h_rb[118] = (rb1 + rb2) << 1;
  h_ga[118] = (ga1 + ga2) << 1;
  h_rb[119] = rb2 << 2;
  h_ga[119] = ga2 << 2;
 }
}

static inline void i9100_swar_emit_w0(uint32_t *dst, const uint32_t *h_rb, const uint32_t *h_ga)
{
 const uint32_t M = 0x00ff00ffU, N = 0xff00ff00U, R2 = 0x00020002U;
 for (unsigned i = 0; i < 120U; i += 4U) {
  uint32_t v0 = (((h_rb[i]      + R2) >> 2) & M) | (((h_ga[i]      + R2) << 6) & N);
  uint32_t v1 = (((h_rb[i + 1U] + R2) >> 2) & M) | (((h_ga[i + 1U] + R2) << 6) & N);
  uint32_t v2 = (((h_rb[i + 2U] + R2) >> 2) & M) | (((h_ga[i + 2U] + R2) << 6) & N);
  uint32_t v3 = (((h_rb[i + 3U] + R2) >> 2) & M) | (((h_ga[i + 3U] + R2) << 6) & N);
  dst[i] = v0; dst[i + 1U] = v1; dst[i + 2U] = v2; dst[i + 3U] = v3;
 }
}

/* wy=3: (1*a + 3*b + 8) >> 4 */
static inline void i9100_swar_emit_w13(uint32_t *dst,
 const uint32_t *a_rb, const uint32_t *a_ga,
 const uint32_t *b_rb, const uint32_t *b_ga)
{
 const uint32_t M = 0x00ff00ffU, N = 0xff00ff00U, R8 = 0x00080008U;
 for (unsigned i = 0; i < 120U; i += 4U) {
  uint32_t b0r = b_rb[i],      b0g = b_ga[i];
  uint32_t b1r = b_rb[i + 1U], b1g = b_ga[i + 1U];
  uint32_t b2r = b_rb[i + 2U], b2g = b_ga[i + 2U];
  uint32_t b3r = b_rb[i + 3U], b3g = b_ga[i + 3U];
  uint32_t v0 = (((a_rb[i]      + b0r + (b0r << 1) + R8) >> 4) & M) |
                (((a_ga[i]      + b0g + (b0g << 1) + R8) << 4) & N);
  uint32_t v1 = (((a_rb[i + 1U] + b1r + (b1r << 1) + R8) >> 4) & M) |
                (((a_ga[i + 1U] + b1g + (b1g << 1) + R8) << 4) & N);
  uint32_t v2 = (((a_rb[i + 2U] + b2r + (b2r << 1) + R8) >> 4) & M) |
                (((a_ga[i + 2U] + b2g + (b2g << 1) + R8) << 4) & N);
  uint32_t v3 = (((a_rb[i + 3U] + b3r + (b3r << 1) + R8) >> 4) & M) |
                (((a_ga[i + 3U] + b3g + (b3g << 1) + R8) << 4) & N);
  dst[i] = v0; dst[i + 1U] = v1; dst[i + 2U] = v2; dst[i + 3U] = v3;
 }
}

/* wy=2: (2*a + 2*b + 8) >> 4 == (a + b + 4) >> 3 */
static inline void i9100_swar_emit_w22(uint32_t *dst,
 const uint32_t *a_rb, const uint32_t *a_ga,
 const uint32_t *b_rb, const uint32_t *b_ga)
{
 const uint32_t M = 0x00ff00ffU, N = 0xff00ff00U, R4 = 0x00040004U;
 for (unsigned i = 0; i < 120U; i += 4U) {
  uint32_t v0 = (((a_rb[i]      + b_rb[i]      + R4) >> 3) & M) |
                (((a_ga[i]      + b_ga[i]      + R4) << 5) & N);
  uint32_t v1 = (((a_rb[i + 1U] + b_rb[i + 1U] + R4) >> 3) & M) |
                (((a_ga[i + 1U] + b_ga[i + 1U] + R4) << 5) & N);
  uint32_t v2 = (((a_rb[i + 2U] + b_rb[i + 2U] + R4) >> 3) & M) |
                (((a_ga[i + 2U] + b_ga[i + 2U] + R4) << 5) & N);
  uint32_t v3 = (((a_rb[i + 3U] + b_rb[i + 3U] + R4) >> 3) & M) |
                (((a_ga[i + 3U] + b_ga[i + 3U] + R4) << 5) & N);
  dst[i] = v0; dst[i + 1U] = v1; dst[i + 2U] = v2; dst[i + 3U] = v3;
 }
}

/* wy=1: (3*a + 1*b + 8) >> 4 == emit_w13(dst, b, a) */
static inline void i9100_swar_emit_w31(uint32_t *dst,
 const uint32_t *a_rb, const uint32_t *a_ga,
 const uint32_t *b_rb, const uint32_t *b_ga)
{
 i9100_swar_emit_w13(dst, b_rb, b_ga, a_rb, a_ga);
}

static inline void i9100_swar_flush120(volatile uint32_t *destination, uint32_t line[120])
{
 __builtin_memcpy((void *)(uintptr_t)destination, line, 120U * sizeof(uint32_t));
}

static inline int i9100_expand_canvas(volatile uint32_t *destination,const uint8_t *source,
 uint32_t bytes,uint32_t stride)
{
 if(!destination || !source || (((uintptr_t)destination|(uintptr_t)source)&3U) || stride<1440U || (stride&3U) ||
    (uint64_t)stride*599U+1440U>bytes)return 0;
 uintptr_t dest=(uintptr_t)destination,src=(uintptr_t)source;
 uint64_t span=(uint64_t)stride*599U+1440U;
 if(span>UINTPTR_MAX-src || 1536000U>UINTPTR_MAX-dest ||
    (src<dest+1536000U && dest<src+span))return 0;
 /* Four 90->120 horizontal tiles keep stack footprint small (2400 B) and hot
  * in L1D while horizontally expanding each of the 600 source rows only once. */
 uint32_t hA_rb[120], hA_ga[120], hB_rb[120], hB_ga[120], line[120];
 const uint32_t stride_w = stride >> 2;
 for (unsigned tile = 0; tile < 4U; tile++) {
  const unsigned sx0 = tile * 90U;
  const unsigned dx0 = tile * 120U;
  const unsigned is_last = (tile == 3U);
  const uint32_t *srow = (const uint32_t *)source + sx0;
  uint32_t *cur_rb = hA_rb, *cur_ga = hA_ga;
  uint32_t *nxt_rb = hB_rb, *nxt_ga = hB_ga;
  i9100_swar_expand_h90(srow, is_last, cur_rb, cur_ga);
  for (unsigned g = 0; g < 200U; g++) {
   unsigned dy = g * 4U;
   volatile uint32_t *drow = destination + dy * 480U + dx0;
   /* y = 4g+0 (sy = 3g+0, wy = 0) */
   i9100_swar_emit_w0(line, cur_rb, cur_ga);
   i9100_swar_flush120(drow, line);
   /* y = 4g+1 (sy = 3g+0 & 3g+1, wy = 3) */
   srow += stride_w;
   i9100_swar_expand_h90(srow, is_last, nxt_rb, nxt_ga);
   i9100_swar_emit_w13(line, cur_rb, cur_ga, nxt_rb, nxt_ga);
   i9100_swar_flush120(drow + 480U, line);
   /* y = 4g+2 (sy = 3g+1 & 3g+2, wy = 2) */
   srow += stride_w;
   i9100_swar_expand_h90(srow, is_last, cur_rb, cur_ga);
   i9100_swar_emit_w22(line, nxt_rb, nxt_ga, cur_rb, cur_ga);
   i9100_swar_flush120(drow + 960U, line);
   /* y = 4g+3 (sy = 3g+2 & 3g+3, wy = 1; clamp at last row 599) */
   if (g < 199U) {
    srow += stride_w;
    i9100_swar_expand_h90(srow, is_last, nxt_rb, nxt_ga);
    i9100_swar_emit_w31(line, cur_rb, cur_ga, nxt_rb, nxt_ga);
    i9100_swar_flush120(drow + 1440U, line);
    /* nxt holds H(3g+3) == H(3*(g+1)+0); swap into cur for next group */
    uint32_t *tr = cur_rb; cur_rb = nxt_rb; nxt_rb = tr;
    uint32_t *tg = cur_ga; cur_ga = nxt_ga; nxt_ga = tg;
   } else {
    i9100_swar_emit_w0(line, cur_rb, cur_ga);
    i9100_swar_flush120(drow + 1440U, line);
   }
  }
 }
 return 1;
}
#endif
