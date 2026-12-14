/* Bounded panel RAM framebuffer copy; callback supplies platform bcopy. */
#ifndef I9100_FRAMEBUFFER_COPY_H
#define I9100_FRAMEBUFFER_COPY_H
#include <stdint.h>
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
#define I9100_COPY_ROW_BYTES  2880U
#define I9100_COPY_HEIGHT     1280U
#define I9100_COPY_FB_BYTES   3686400U
#else
#define I9100_COPY_ROW_BYTES  1920U
#define I9100_COPY_HEIGHT     800U
#define I9100_COPY_FB_BYTES   1536000U
#endif
typedef void (*i9100_frame_copy_fn)(void *,const void *,uint32_t);
static inline int i9100_copy_frame(void *destination,const uint8_t *source,
 uint32_t bytes,uint32_t stride,i9100_frame_copy_fn copy)
{
 unsigned y;
 if(!destination || !source || !copy || stride<I9100_COPY_ROW_BYTES ||
    (uint64_t)stride*(I9100_COPY_HEIGHT-1U)+I9100_COPY_ROW_BYTES>bytes)return 0;
 if(stride==I9100_COPY_ROW_BYTES)copy(destination,source,I9100_COPY_FB_BYTES);
 else for(y=0;y<I9100_COPY_HEIGHT;y++)copy((uint8_t *)destination+y*I9100_COPY_ROW_BYTES,source+(uint64_t)y*stride,I9100_COPY_ROW_BYTES);
 return 1;
}
#endif
