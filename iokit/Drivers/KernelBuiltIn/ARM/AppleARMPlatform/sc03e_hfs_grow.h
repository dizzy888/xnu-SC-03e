#ifndef SC03E_HFS_GROW_H
#define SC03E_HFS_GROW_H
#include "leo_cow.h"
#ifdef __cplusplus
extern "C" {
#endif
enum sc03e_hfs_grow_result {
 SC03E_HFS_GROW_OK=0, SC03E_HFS_GROW_LAYOUT=1,
 SC03E_HFS_GROW_BUDGET=2, SC03E_HFS_GROW_IO=3
};
typedef struct {
 uint32_t source_blocks,virtual_blocks,free_blocks,block_bytes,metadata_sectors;
 uint64_t source_sectors,virtual_sectors;
} sc03e_hfs_growth;
/* Must run before publication on a fresh COW. The base callback must return
 * zeroes in [source_sectors,cow->sectors), without reading or writing SD. */
int sc03e_hfs_grow(leo_cow *,uint64_t,uint32_t,sc03e_hfs_growth *);
#ifdef __cplusplus
}
#endif
#endif
