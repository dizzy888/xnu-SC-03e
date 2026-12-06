#ifndef I9100_CAL_ARTWORK_H
#define I9100_CAL_ARTWORK_H
/* At i9100uicanvas=360 (scale=1.0), MobileCal's navigation bar and toolbar
 * call _UIImageWithName directly (bypassing +[UIImage kitImageNamed:]), which
 * triggers hasImagesForScale:0 -> FALSE and renders all-white bars. Hook
 * _UIImageWithName per-task via COW to set preferredSharedImageScale=2.0f
 * before replaying its 8-byte prologue. Only the verified ARM32 MobileCal
 * startup is patched. */
volatile uint32_t i9100_cal_artwork_diag[16]={1};
static volatile UInt32 i9100_cal_artwork_guard;
static void i9100_cal_artwork_mov(uint8_t *out,unsigned reg,uint32_t value)
{
 for(unsigned n=0;n<2;n++){
  unsigned v=(value>>(n*16))&65535U;
  uint16_t pair[2]={(uint16_t)((n?0xf2c0U:0xf240U)|((v>>12)&15U)|(((v>>11)&1U)<<10)),
   (uint16_t)((((v>>8)&7U)<<12)|(reg<<8)|(v&255U))};
  memcpy(out+n*4,pair,4);
 }
}
static int i9100_cal_match_macho_uuid(uint32_t base,uint32_t filetype,const uint8_t expected_uuid[16])
{
 uint32_t mh[7],lc[2];uint8_t image_uuid[16];
 if(base<4096 || (base&4095U) || base>0x40000000U-0x4000U ||
    copyin(base,mh,28) || mh[0]!=0xfeedfaceU || mh[1]!=12 || mh[3]!=filetype ||
    mh[4]>256 || mh[5]<24 || mh[5]>32768)return 0;
 unsigned at=base+28,end=at+mh[5];
 for(unsigned n=0;n<mh[4];n++){
  if(at>end-8 || copyin(at,lc,8) || lc[1]<8 || lc[1]>end-at)return 0;
  if(lc[0]==27 && lc[1]==24){
   if(copyin(at+8,image_uuid,16) || memcmp(image_uuid,expected_uuid,16))return 0;
   return 1;
  }
  at+=lc[1];
 }
 return 0;
}
static void i9100_cal_artwork_code(uint8_t out[112],uint32_t slide)
{
 static const uint8_t bytes[112]={
  0x2d,0xe9,0xff,0x5f,0xef,0xf3,0x00,0x8c,0x82,0xb0,0xcd,0xf8,0x00,0xc0,0x2d,0xed,
  0x10,0x0b,0x6d,0xed,0x20,0x0b,0x82,0xb0,0xf1,0xee,0x10,0xca,0xcd,0xf8,0x00,0xc0,
  0x40,0xf2,0x00,0x00,0xc0,0xf2,0x00,0x00,0x40,0xf2,0x00,0x01,0xc0,0xf2,0x00,0x01,
  0x4f,0xf0,0x80,0x42,0x40,0xf2,0x00,0x0c,0xc0,0xf2,0x00,0x0c,0xe0,0x47,0xdd,0xf8,
  0x00,0xc0,0xe1,0xee,0x10,0xca,0x02,0xb0,0xfd,0xec,0x20,0x0b,0xbd,0xec,0x10,0x0b,
  0xdd,0xf8,0x00,0xc0,0x02,0xb0,0x8c,0xf3,0x00,0x8c,0xbd,0xe8,0xff,0x5f,
  0x90,0xb5,0x04,0x46,0x4a,0xf6,0xca,0x30,
  0x00,0xbf,
  0xdf,0xf8,0x00,0xf0,0,0,0,0};
 memcpy(out,bytes,112);
 i9100_cal_artwork_mov(out+32,0,0x397e78b0U+slide);
 i9100_cal_artwork_mov(out+40,1,0x333ae22cU+slide);
 i9100_cal_artwork_mov(out+52,12,0x3310e9c5U+slide);
 uint32_t target=0x32f4db39U+slide;
 memcpy(out+108,&target,4);
}
static int i9100_cal_artwork_prepare(proc_t p,unsigned pc,unsigned cpsr)
{
 static const uint8_t cal_uuid[16]={
  0xa6,0x2f,0xb3,0xb9,0x7a,0xd5,0x38,0x46,
  0x85,0xd1,0xc4,0x52,0x09,0x42,0x09,0x8e};
 static const uint8_t uikit_uuid[16]={
  0xad,0x8b,0x3a,0xd2,0x3f,0x41,0x31,0x87,
  0xa1,0x78,0x17,0x9d,0xb3,0x9c,0xfa,0x6b};
 static const uint8_t setter_expected[8]={0x10,0x46,0x79,0xf6,0x87,0xbf,0x00,0xbf};
 static const uint8_t site_expected[8]={0x90,0xb5,0x04,0x46,0x4a,0xf6,0xca,0x30};
 int canvas=0,native=0,abi=0;
 if(!p || !p->task || strcmp(p->p_comm,"MobileCal") || memcmp(p->p_uuid,cal_uuid,16) ||
    (cpsr&31U)!=16 || pc<4096 || pc>=0x40000000U ||
    current_task()!=p->task || current_map()!=get_task_map(p->task) || get_task_numacts(p->task)!=1 ||
    ml_at_interrupt_context() || !ml_get_interrupts_enabled() || get_preemption_level()!=0 ||
    !PE_parse_boot_argn("i9100uicanvas",&canvas,4) || canvas!=360 ||
    !PE_parse_boot_argn("i9100setupnative",&native,4) || native==0 ||
    !PE_parse_boot_argn("i9100hidabi",&abi,4) || abi!=6)return 0;
 if(!OSCompareAndSwap(0,1,&i9100_cal_artwork_guard))return 0;
 volatile uint32_t *d=i9100_cal_artwork_diag;
 if(d[2]==(uint32_t)p->p_pid && d[3]==(uint32_t)(uintptr_t)p->task &&
    d[4]==(uint32_t)p->p_idversion){i9100_cal_artwork_guard=0;return 0;}
 d[1]=1;d[2]=p->p_pid;d[3]=(uint32_t)(uintptr_t)p->task;d[4]=p->p_idversion;
 for(unsigned n=5;n<16;n++)d[n]=0;
 uint32_t dyld[21],image[3],header=0,slide=0,site=0,page=0;
 uint8_t original[8],check[8],code[112];char selector[29];
 task_dyld_info_data_t info={0};mach_msg_type_number_t count=TASK_DYLD_INFO_COUNT;
 vm_map_t map=current_map();vm_map_offset_t address=4096;
 unsigned allocated=0,touched=0;int error=0;
 if(task_info(current_task(),TASK_DYLD_INFO,(task_info_t)&info,&count)!=KERN_SUCCESS ||
    count!=TASK_DYLD_INFO_COUNT || info.all_image_info_format!=TASK_DYLD_ALL_IMAGE_INFO_32 ||
    info.all_image_info_addr<4096 || info.all_image_info_addr>0x3fffffacU ||
    info.all_image_info_size<84 || copyin(info.all_image_info_addr,dyld,84) ||
    dyld[0]<12 || dyld[0]>15 || !dyld[1] || dyld[1]>512 || dyld[2]<4096 ||
    dyld[2]>0x3ffffff4U || (dyld[20]&4095U) || dyld[20]>0x0375b000U ||
    copyin(dyld[2],image,sizeof(image))){d[8]=1;goto done;}
 header=image[0];slide=dyld[20];d[5]=header;d[6]=slide;
 if(!i9100_cal_match_macho_uuid(header,2,cal_uuid)){d[8]=2;goto done;}
 if(!i9100_cal_match_macho_uuid(0x32f2f000U+slide,6,uikit_uuid)){d[8]=3;goto done;}
 if(copyin(0x3310e9c4U+slide,check,8) || memcmp(check,setter_expected,8) ||
    copyin(0x333ae22cU+slide,selector,29) || memcmp(selector,"setPreferredSharedImageScale:",29)){
  d[8]=10;goto done;
 }
 site=0x32f4db30U+slide;page=site&~4095U;d[7]=site;
 if(copyin(site,original,8) || memcmp(original,site_expected,8)){d[8]=10;goto done;}
 kern_return_t kr=vm_map_enter(map,&address,4096,0,VM_FLAGS_ANYWHERE,VM_OBJECT_NULL,0,FALSE,
    VM_PROT_READ|VM_PROT_WRITE,VM_PROT_ALL,VM_INHERIT_COPY);
 d[9]=kr;if(kr!=KERN_SUCCESS){d[8]=4;goto done;}allocated=1;
 if(address<4096 || address>0x3ffff000U){d[8]=4;goto done;}
 d[10]=(uint32_t)address;
 i9100_cal_artwork_code(code,slide);
 if(copyout(code,address,sizeof(code))){d[8]=5;goto done;}
 flush_dcache(address,sizeof(code),FALSE);invalidate_icache(address,sizeof(code),FALSE);
 kr=vm_map_protect(map,address,address+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);
 d[9]=kr;if(kr!=KERN_SUCCESS){d[8]=6;goto done;}
 kr=vm_map_protect(map,page,page+4096,VM_PROT_READ|VM_PROT_WRITE|VM_PROT_COPY,FALSE);
 d[9]=kr;if(kr!=KERN_SUCCESS){d[8]=7;goto done;}
 uint32_t branch[2]={0xf000f8dfU,(uint32_t)address+1U};touched=1;
 if(copyout(branch,site,8)){d[8]=8;goto restore;}
 flush_dcache(site,8,FALSE);invalidate_icache(site,8,FALSE);
 kr=vm_map_protect(map,page,page+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);d[9]=kr;
 if(kr!=KERN_SUCCESS){d[8]=9;goto restore;}
 d[11]=1;OSMemoryBarrier();d[1]=2;
 i9100_cal_artwork_guard=0;return 0;
restore:
 if(touched){
  kr=vm_map_protect(map,page,page+4096,VM_PROT_READ|VM_PROT_WRITE|VM_PROT_COPY,FALSE);
  if(kr==KERN_SUCCESS)kr=copyout(original,site,8);
  if(kr==KERN_SUCCESS)touched=0;else{d[12]=kr;error=EIO;}
  flush_dcache(site,8,FALSE);invalidate_icache(site,8,FALSE);
  kr=vm_map_protect(map,page,page+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);
  if(kr!=KERN_SUCCESS){d[12]=kr;error=EIO;}
 }
done:
 if(allocated && !touched)vm_map_remove(map,address,address+4096,0);
 OSMemoryBarrier();d[1]=3;i9100_cal_artwork_guard=0;return error;
}
#endif
