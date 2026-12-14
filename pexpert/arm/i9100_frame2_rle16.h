#ifndef I9100_FRAME2_RLE16_H
#define I9100_FRAME2_RLE16_H

#include <stdint.h>

#define I9100_FRM2_HEADER_BYTES 20U
#define I9100_FRM2_FLAG_RLE16   0x0001U
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
#define I9100_FRM2_FB_W         720U
#define I9100_FRM2_FB_H         1280U
#else
#define I9100_FRM2_FB_W         480U
#define I9100_FRM2_FB_H         800U
#endif

static inline uint16_t
i9100_bgrx32_to_rgb565le(uint32_t p)
{
	uint32_t r = (p >> 16) & 0xFFU;
	uint32_t g = (p >> 8) & 0xFFU;
	uint32_t b = p & 0xFFU;
	return (uint16_t)(((r & 0xF8U) << 8) | ((g & 0xFCU) << 3) | (b >> 3));
}

static inline void
i9100_frm2_put16(uint8_t *dst, uint16_t v)
{
	dst[0] = (uint8_t)(v & 0xFFU);
	dst[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static inline void
i9100_frm2_put32(uint8_t *dst, uint32_t v)
{
	dst[0] = (uint8_t)(v & 0xFFU);
	dst[1] = (uint8_t)((v >> 8) & 0xFFU);
	dst[2] = (uint8_t)((v >> 16) & 0xFFU);
	dst[3] = (uint8_t)((v >> 24) & 0xFFU);
}

/* Encode complete scanlines from y0 into out[0..cap-1] using PackBits-style
 * RLE16 after a 20-byte little-endian FRM2 header.
 *
 * Header (20 B, LE):
 *   [0..3]   magic "FRM2"
 *   [4..5]   u16 width   (480 for scale=1, 240 for scale=2)
 *   [6..7]   u16 height  (800 for scale=1, 400 for scale=2)
 *   [8..9]   u16 y0
 *   [10..11] u16 rows_encoded
 *   [12..13] u16 scale   (1 or 2)
 *   [14..15] u16 flags   (0x0001 = RLE16)
 *   [16..19] u32 payload_bytes
 *
 * Returns total bytes written (20 + payload_bytes), or 0 on invalid arguments.
 */
static inline unsigned
i9100_frame2_encode_band(const uint32_t *fb_bgrx32, unsigned fb_w, unsigned fb_h,
                         unsigned scale, unsigned y0,
                         uint8_t *out, unsigned cap, unsigned *out_rows)
{
	if (!fb_bgrx32 || !out || cap < I9100_FRM2_HEADER_BYTES)
		return 0U;
	if (scale != 1U && scale != 2U)
		return 0U;
	if (fb_w == 0U || fb_h == 0U || (fb_w % scale) != 0U || (fb_h % scale) != 0U)
		return 0U;
	unsigned width = fb_w / scale;
	unsigned height = fb_h / scale;
	if (y0 >= height)
		return 0U;

	unsigned pos = I9100_FRM2_HEADER_BYTES;
	unsigned rows_encoded = 0U;

	for (unsigned y = y0; y < height; y++) {
		unsigned row_start = pos;
		const uint32_t *src_row = fb_bgrx32 + (size_t)(y * scale) * fb_w;
		unsigned x = 0U;
		int fit = 1;

		while (x < width) {
			uint16_t p0 = i9100_bgrx32_to_rgb565le(src_row[x * scale]);
			unsigned run = 1U;
			while (x + run < width && run < 32768U) {
				uint16_t pn = i9100_bgrx32_to_rgb565le(src_row[(x + run) * scale]);
				if (pn != p0)
					break;
				run++;
			}
			if (run >= 2U) {
				if (pos + 4U > cap) {
					fit = 0;
					break;
				}
				uint16_t hdr = (uint16_t)(0x8000U | (run - 1U));
				i9100_frm2_put16(out + pos, hdr);
				i9100_frm2_put16(out + pos + 2U, p0);
				pos += 4U;
				x += run;
			} else {
				/* Literal run: stop before a repeat run of >= 3 identical pixels. */
				unsigned lit_start = x;
				unsigned lit_end = x + 1U;
				while (lit_end < width && (lit_end - lit_start) < 32768U) {
					if (lit_end + 2U < width) {
						uint16_t a = i9100_bgrx32_to_rgb565le(src_row[lit_end * scale]);
						uint16_t b = i9100_bgrx32_to_rgb565le(src_row[(lit_end + 1U) * scale]);
						uint16_t c = i9100_bgrx32_to_rgb565le(src_row[(lit_end + 2U) * scale]);
						if (a == b && b == c)
							break;
					}
					lit_end++;
				}
				unsigned lit_len = lit_end - lit_start;
				unsigned need = 2U + lit_len * 2U;
				if (pos + need > cap) {
					fit = 0;
					break;
				}
				uint16_t hdr = (uint16_t)(lit_len - 1U);
				i9100_frm2_put16(out + pos, hdr);
				pos += 2U;
				for (unsigned k = lit_start; k < lit_end; k++) {
					uint16_t px = i9100_bgrx32_to_rgb565le(src_row[k * scale]);
					i9100_frm2_put16(out + pos, px);
					pos += 2U;
				}
				x = lit_end;
			}
		}

		if (!fit) {
			pos = row_start;
			break;
		}
		rows_encoded++;
	}

	uint32_t payload_bytes = (uint32_t)(pos - I9100_FRM2_HEADER_BYTES);
	out[0] = 'F';
	out[1] = 'R';
	out[2] = 'M';
	out[3] = '2';
	i9100_frm2_put16(out + 4U, (uint16_t)width);
	i9100_frm2_put16(out + 6U, (uint16_t)height);
	i9100_frm2_put16(out + 8U, (uint16_t)y0);
	i9100_frm2_put16(out + 10U, (uint16_t)rows_encoded);
	i9100_frm2_put16(out + 12U, (uint16_t)scale);
	i9100_frm2_put16(out + 14U, (uint16_t)I9100_FRM2_FLAG_RLE16);
	i9100_frm2_put32(out + 16U, payload_bytes);

	if (out_rows)
		*out_rows = rows_encoded;
	return pos;
}

#endif /* I9100_FRAME2_RLE16_H */
