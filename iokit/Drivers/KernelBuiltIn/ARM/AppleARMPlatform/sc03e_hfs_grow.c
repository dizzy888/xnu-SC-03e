#include "sc03e_hfs_grow.h"
#include <string.h>

static uint32_t be32(const uint8_t *p)
{return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static uint64_t be64(const uint8_t *p)
{return ((uint64_t)be32(p)<<32)|be32(p+4);}
static void put32(uint8_t *p,uint32_t value)
{p[0]=(uint8_t)(value>>24);p[1]=(uint8_t)(value>>16);p[2]=(uint8_t)(value>>8);p[3]=(uint8_t)value;}
static int store(leo_cow *cow,uint64_t sector,const uint8_t data[512])
{
 int rc=leo_cow_prepare_write(cow,sector,1);
 if(rc!=LEO_COW_OK)return SC03E_HFS_GROW_IO;
 return leo_cow_write_prepared_sector(cow,sector,data)==LEO_COW_OK?
        SC03E_HFS_GROW_OK:SC03E_HFS_GROW_IO;
}

int sc03e_hfs_grow(leo_cow *cow,uint64_t source_sectors,uint32_t limit_blocks,sc03e_hfs_growth *result)
{
 uint8_t header[512],alternate[512],bits[512];
 uint32_t old_blocks,block_bytes,added,new_blocks,first,last,s,i,bitmap_blocks,bitmap_start;
 uint64_t bitmap_bytes,bitmap_sectors,virtual_sectors;
 if(result)memset(result,0,sizeof(*result));
 if(!cow||!result||!cow->read512||cow->used||cow->dirty||cow->sectors!=source_sectors)
  return SC03E_HFS_GROW_LAYOUT;
 if(source_sectors<8||cow->read512(cow->cookie,2,header)||
    cow->read512(cow->cookie,source_sectors-2,alternate))return SC03E_HFS_GROW_IO;
 old_blocks=be32(header+44);block_bytes=be32(header+40);
 /* This candidate supports only the already audited 11D257 HFSX geometry.
  * Never guess at another image or grow the bitmap fork. Only the reserved
  * old alternate-VH allocation block may be released when the VH moves. */
 if(be32(header)!=0x48580005U||block_bytes!=8192U||old_blocks!=194936U||
    source_sectors!=(uint64_t)old_blocks*16U||be32(header+48)!=0||
    (be32(header+4)&0x4100U)!=0x100U||memcmp(header,alternate,4)||
    memcmp(header+40,alternate+40,12)||memcmp(header+112,alternate+112,80))
  return SC03E_HFS_GROW_LAYOUT;
 bitmap_bytes=be64(header+112);bitmap_blocks=be32(header+124);
 bitmap_start=be32(header+128);
 if(bitmap_bytes!=65536U||bitmap_blocks!=8U||bitmap_start!=1U||be32(header+132)!=8U)
  return SC03E_HFS_GROW_LAYOUT;
 for(i=136;i<192;i++)if(header[i])return SC03E_HFS_GROW_LAYOUT;
 /* New file data can occupy at most half the pre-reserved COW payload.
  * Leave the other half for journal/catalog/original-page modifications. */
 added=cow->capacity/4U;
 if(added>limit_blocks)added=limit_blocks;
 if(added>4096U)added=4096U;
 if(added<64U)return SC03E_HFS_GROW_BUDGET;
 new_blocks=old_blocks+added;
 if(new_blocks>(bitmap_bytes*8U))return SC03E_HFS_GROW_LAYOUT;
 bitmap_sectors=(uint64_t)bitmap_start*16U;
 /* Confirm the advertised zero free blocks against all existing bitmap bits.
  * This is read-only validation before changing the COW or virtual capacity. */
 for(s=0;s<((old_blocks+4095U)/4096U);s++){
  uint32_t count=old_blocks-s*4096U;if(count>4096U)count=4096U;
  if(cow->read512(cow->cookie,bitmap_sectors+s,bits))return SC03E_HFS_GROW_IO;
  for(i=0;i<count;i++)if(!(bits[i>>3]&(0x80U>>(i&7U))))return SC03E_HFS_GROW_LAYOUT;
 }
 virtual_sectors=(uint64_t)new_blocks*16U;
 cow->sectors=virtual_sectors;
 first=(old_blocks-1U)/4096U;last=(new_blocks-1U)/4096U;
 for(s=first;s<=last;s++){
  if(cow->read512(cow->cookie,bitmap_sectors+s,bits))return SC03E_HFS_GROW_IO;
  for(i=0;i<4096U;i++){
   uint32_t block=s*4096U+i;
   if(block>=old_blocks-1U&&block<new_blocks-1U)bits[i>>3]&=(uint8_t)~(0x80U>>(i&7U));
   if(block==new_blocks-1U)bits[i>>3]|=(uint8_t)(0x80U>>(i&7U));
  }
  if(store(cow,bitmap_sectors+s,bits))return SC03E_HFS_GROW_IO;
  result->metadata_sectors++;
 }
 /* Move the alternate-VH reservation to the final new allocation block.
  * Its old block becomes free only in the COW bitmap; no base bytes are erased.
  * Retaining that old reservation would create an orphan according to fsck. */
 put32(header+44,new_blocks);put32(header+48,added);put32(header+52,old_blocks-1U);
 if(store(cow,2,header)||store(cow,virtual_sectors-2,header))return SC03E_HFS_GROW_IO;
 result->metadata_sectors+=2;
 result->source_blocks=old_blocks;result->virtual_blocks=new_blocks;
 result->free_blocks=added;result->block_bytes=block_bytes;
 result->source_sectors=source_sectors;result->virtual_sectors=virtual_sectors;
 return SC03E_HFS_GROW_OK;
}
