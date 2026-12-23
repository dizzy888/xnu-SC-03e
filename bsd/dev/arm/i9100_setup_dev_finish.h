#ifndef I9100_SETUP_DEV_FINISH_H
#define I9100_SETUP_DEV_FINISH_H
/* Explicit developer shortcut for the UUID-matched S2/iOS6 Setup image.
 * Preserve run's window/software drawing initialization. Schedule the original
 * _finishBuddy with NSObject's native run-loop timer, after application launch.
 * The timer is not a CPU spin or a proof of setup completion. Native preferences,
 * notification and suspension remain responsible for the transition.
 * No activation certificates, credentials or encrypted keybags are created. */
volatile uint32_t i9100_setup_dev_finish_diag[16];
static uint32_t i9100_setup_dev_finish_pending[4];
static const uint8_t i9100_setup_dev_finish_uuid[16]={
 0x58,0x0d,0xfd,0x1e,0xdb,0xd5,0x3d,0x33,0x84,0x4b,0xca,0x66,0x35,0xc0,0xb3,0xcd};
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
static const uint8_t sc03e_setup7_dev_finish_uuid[16]={
 0xcf,0x6f,0xfe,0x22,0x94,0x37,0x34,0x77,0xae,0x9d,0x92,0x95,0xa0,0xfa,0x48,0x43};
static const uint8_t sc03e_sb7_dev_finish_uuid[16]={
 0x52,0x99,0xe2,0x77,0x56,0x13,0x38,0x06,0xb7,0xbc,0x6e,0x48,0xe9,0x0c,0x9f,0x89};
static const uint8_t sc03e_sb7_bricked_original[8]={
 0x90,0xb5,0x04,0x46,0x42,0xf2,0xaa,0x60};
static const uint8_t sc03e_sb7_state_original[8]={
 0xb0,0xb5,0x42,0xf2,0xfe,0x55,0x04,0x46};
/* -[SBWindowContextHostWrapperView updateBackgroundColor] non-hosting branch @+0x231a4a */
static const uint8_t sc03e_sb7_wrapbg_original[8]={
 0x4f,0xf2,0xe2,0x10,0xc0,0xf2,0x17,0x00};
/* -[SBUIController _switcherFixupIconsViewIfNecessary] @+0x1e67c: always re-insert
 * _iconsView into _contentView at index 0 instead of skipping when topApp != nil. */
static const uint8_t sc03e_sb7_fixup_original[6]={
 0x04,0xf0,0xaa,0xfb,0xd8,0xb9};
/* -[SBWallpaperController _newWallpaperViewForProcedural:orImage:forVariant:] @+0x105cfc:
 * redirect [SBFStaticWallpaperView initWithFrame:wallpaperImage:] to
 * initWithFrame:wallpaperImage:treatWallpaper:NO to avoid CoreImage GL SIGBUS
 * in -[SBFStaticWallpaperView _newTreatedImage] when no GL driver is active. */
static const uint8_t sc03e_sb7_wpinit_original[8]={
 0x09,0x68,0x22,0xf2,0xb8,0xe8,0x06,0x46};
static const uint8_t sc03e_sb7_wpinit_tramp[248]={
 0x09,0x68,0x10,0xb5,0x84,0xb0,0x06,0x9c,0x00,0x94,0x07,0x9c,0x01,0x94,0x08,0x9c,
 0x02,0x94,0xdf,0xf8,0x18,0x40,0x03,0x94,0x00,0xf0,0x0a,0xf8,0x04,0xb0,0xbd,0xe8,
 0x10,0x40,0x06,0x46,0xdf,0xf8,0x00,0xf0,0x44,0x33,0x22,0x11,0x88,0x77,0x66,0x55,
 0x2d,0xe9,0xf0,0x47,0xd0,0xf8,0x00,0xc0,0xdd,0xe9,0x08,0xe4,0xdd,0xe9,0x0a,0x58,
 0xbc,0xf1,0x00,0x0f,0x4f,0xd0,0xdc,0xf8,0x10,0xc0,0x3c,0xf0,0x03,0x0c,0x4a,0xd0,
 0xdc,0xf8,0x00,0x60,0x00,0x2e,0x41,0xdb,0xdc,0xf8,0x14,0xc0,0xbc,0xf1,0x00,0x0f,
 0x41,0xd0,0xdc,0xf8,0x00,0x60,0x26,0xf0,0x03,0x07,0xdc,0xf8,0x04,0x60,0xb9,0x46,
 0xb2,0x46,0x01,0x3e,0xff,0x2e,0x94,0xbf,0x01,0x26,0x00,0x26,0x0b,0x2f,0x98,0xbf,
 0x00,0x26,0x86,0xb3,0x0c,0xf1,0x08,0x0c,0x00,0x27,0x02,0xe0,0xcc,0x44,0xba,0x45,
 0x29,0xd9,0xdc,0xf8,0x00,0x60,0x01,0x37,0x8e,0x42,0xf7,0xd1,0xdc,0xf8,0x08,0xc0,
 0x3c,0xf0,0x01,0x06,0xb1,0x46,0x1e,0xd0,0x36,0x68,0x4b,0xf2,0x90,0x5c,0xca,0xf6,
 0x01,0x7c,0x66,0x45,0x17,0xd1,0xd9,0xf8,0x38,0x60,0x4b,0xf2,0xb0,0x57,0xca,0xf6,
 0x02,0x77,0xbe,0x42,0x0f,0xd1,0xcd,0xe9,0x09,0x45,0x09,0xf1,0x39,0x0c,0x00,0x25,
 0xcd,0xf8,0x20,0xe0,0x0b,0x95,0xbd,0xe8,0xf0,0x47,0x60,0x47,0xdc,0xf8,0x08,0xc0,
 0xbc,0xf1,0x00,0x0f,0xb8,0xd1,0xc4,0x46,0xcd,0xe9,0x09,0x45,0xcd,0xf8,0x20,0xe0,
 0xbd,0xe8,0xf0,0x47,0x60,0x47,0x00,0xbf
};
volatile uint32_t sc03e_sb_wp_diag[4];
/* Preferences (iOS 7.1.2 11D257): force "iconCache@2x" artwork when display-scale=1
 * (--canvas-360); nonexistent "iconCache.artwork" leaves [sp,#36] uninitialized and
 * triggers SIGBUS in CFRelease on the background icon-cache dispatch queue. */
static const uint8_t sc03e_prefs7_uuid[16]={
 0xf0,0x07,0x8e,0xbc,0x3c,0xbb,0x39,0xa3,0x98,0x70,0xde,0x9c,0xaa,0xa6,0x84,0x59};
static const uint8_t sc03e_prefs7_icon_original[8]={
 0x05,0xd5,0x48,0xf6,0xea,0x62,0xc0,0xf2};
volatile uint32_t sc03e_sb_dev_finish_diag[16];
static uint32_t sc03e_sb_dev_finish_pending[4];
volatile uint32_t sc03e_prefs_patch_diag[8];
static uint32_t sc03e_prefs_patch_pending[4];
/* mobileassetd (iOS 7.1.2 11D257): skip preinstalled DictionaryServices (197 MB) +
 * Font (139 MB) .cpio extraction into volatile RAM COW on every boot after ROOTFS.HFS
 * expansion; otherwise mobileassetd exhausts the RAM COW pool and wedges DataMigrator. */
static const uint8_t sc03e_ma7_uuid[16]={
 0x00,0xf2,0x16,0x73,0xa0,0x90,0x39,0x36,0xad,0xaf,0x11,0x7f,0x6b,0x45,0x8a,0x4c};
static const uint8_t sc03e_ma7_preinstall_original[8]={
 0xf0,0xb5,0x03,0xaf,0x2d,0xe9,0x00,0x0d};
volatile uint32_t sc03e_ma_patch_diag[8];
static uint32_t sc03e_ma_patch_pending[4];
#endif
static const uint8_t i9100_setup_run_original[8]={0xf0,0xb5,0x03,0xaf,0x2d,0xe9,0x00,0x0d};
static const uint8_t i9100_setup_finish_original[8]={0xb0,0xb5,0x02,0xaf,0x81,0xb0,0x04,0x46};
static void i9100_setup_finish_mov32(uint8_t *out,unsigned reg,uint32_t value)
{
 for(unsigned n=0;n<2;n++){
  unsigned v=(value>>(n*16))&65535U;
  uint16_t words[2]={(uint16_t)((n?0xf2c0U:0xf240U)|((v>>12)&15U)|(((v>>11)&1U)<<10)),
   (uint16_t)((((v>>8)&7U)<<12)|(reg<<8)|(v&255U))};
  memcpy(out+n*4,words,4);
 }
}
static void i9100_setup_finish_code(uint8_t *out,unsigned header,unsigned sel_perform,
 unsigned sel_finish,unsigned msg_stub,unsigned resume)
{
 /* Matched to port-tests/setup-finish-template.s. objc_msgSend takes the
  * afterDelay double on the aligned ARM32 stack after self/SEL/SEL/id. */
 static const uint8_t code[132]={
  0x2d,0xe9,0xff,0x5f,0xef,0xf3,0x00,0x8c,0x82,0xb0,0xcd,0xf8,0x00,0xc0,0x2d,0xed,
  0x10,0x0b,0x6d,0xed,0x20,0x0b,0x84,0xb0,0xf1,0xee,0x10,0xca,0xcd,0xf8,0x08,0xc0,
  0x40,0xf2,0x00,0x01,0xc0,0xf2,0x00,0x01,0x09,0x68,0x40,0xf2,0x00,0x02,0xc0,0xf2,
  0x00,0x02,0x12,0x68,0x69,0xb1,0x62,0xb1,0x00,0x23,0x00,0x93,0x40,0xf2,0x00,0x0c,
  0xc0,0xf2,0x00,0x0c,0xcd,0xf8,0x04,0xc0,0x40,0xf2,0x00,0x0c,0xc0,0xf2,0x00,0x0c,
  0xe0,0x47,0xdd,0xf8,0x08,0xc0,0xe1,0xee,0x10,0xca,0x04,0xb0,0xfd,0xec,0x20,0x0b,
  0xbd,0xec,0x10,0x0b,0xdd,0xf8,0x00,0xc0,0x02,0xb0,0x8c,0xf3,0x00,0x8c,0xbd,0xe8,
  0xff,0x5f,0x00,0xbf,0,0,0,0,0,0,0,0,0xdf,0xf8,0x00,0xf0,0,0,0,0};
 memcpy(out,code,sizeof(code));
 i9100_setup_finish_mov32(out+32,1,header+sel_perform);
 i9100_setup_finish_mov32(out+42,2,header+sel_finish);
 i9100_setup_finish_mov32(out+60,12,0x40140000U); /* IEEE double 5 seconds, low word zero. */
 i9100_setup_finish_mov32(out+72,12,header+msg_stub); /* Original ARM objc_msgSend stub. */
 memcpy(out+116,i9100_setup_run_original,8);
 unsigned r=header+resume;memcpy(out+128,&r,4);
}
static unsigned i9100_setup_dev_finish_variant(proc_t p)
{
 int enabled=0,abi=0,aks=0;
 PE_parse_boot_argn("i9100setupdevfinish",&enabled,4);
 if(!p || enabled!=1)return 0;
 PE_parse_boot_argn("i9100aksdev",&aks,4);
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 if(!strcmp(p->p_comm,"Setup") && !memcmp(p->p_uuid,sc03e_setup7_dev_finish_uuid,16))return 7;
 if(aks==1 && !strcmp(p->p_comm,"SpringBoard") &&
    !memcmp(p->p_uuid,sc03e_sb7_dev_finish_uuid,16))return 8;
 if(!strcmp(p->p_comm,"Preferences") &&
    !memcmp(p->p_uuid,sc03e_prefs7_uuid,16))return 9;
 if(!strcmp(p->p_comm,"mobileassetd") &&
    !memcmp(p->p_uuid,sc03e_ma7_uuid,16))return 10;
#endif
 if(strcmp(p->p_comm,"Setup"))return 0;
 PE_parse_boot_argn("i9100hidabi",&abi,4);
 if(abi==6 && aks==1 && !memcmp(p->p_uuid,i9100_setup_dev_finish_uuid,16))return 6;
 return 0;
}
static unsigned i9100_setup_dev_finish_enabled(proc_t p)
{return i9100_setup_dev_finish_variant(p)!=0;}
static void i9100_setup_dev_finish_record(proc_t p,unsigned header)
{
 unsigned variant=i9100_setup_dev_finish_variant(p);
 if(!variant || !p->task || header<4096 ||
    header>0x3ff00000U || (header&4095U))return;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 if(variant==8){
  sc03e_sb_dev_finish_pending[0]=p->p_pid;
  sc03e_sb_dev_finish_pending[1]=(uint32_t)(uintptr_t)p->task;
  sc03e_sb_dev_finish_pending[2]=header;
  sc03e_sb_dev_finish_pending[3]=p->p_idversion;
  return;
 }
 if(variant==9){
  sc03e_prefs_patch_pending[0]=p->p_pid;
  sc03e_prefs_patch_pending[1]=(uint32_t)(uintptr_t)p->task;
  sc03e_prefs_patch_pending[2]=header;
  sc03e_prefs_patch_pending[3]=p->p_idversion;
  return;
 }
 if(variant==10){
  sc03e_ma_patch_pending[0]=p->p_pid;
  sc03e_ma_patch_pending[1]=(uint32_t)(uintptr_t)p->task;
  sc03e_ma_patch_pending[2]=header;
  sc03e_ma_patch_pending[3]=p->p_idversion;
  return;
 }
#endif
 i9100_setup_dev_finish_pending[0]=p->p_pid;
 i9100_setup_dev_finish_pending[1]=(uint32_t)(uintptr_t)p->task;
 i9100_setup_dev_finish_pending[2]=header;
 i9100_setup_dev_finish_pending[3]=p->p_idversion;
}
int i9100_setup_dev_finish_bootstrap(proc_t p)
{
 unsigned variant=i9100_setup_dev_finish_variant(p);
 if(!variant || !p->task || current_task()!=p->task ||
    current_map()!=get_task_map(p->task) || get_task_numacts(p->task)!=1 ||
    ml_at_interrupt_context() || !ml_get_interrupts_enabled() || get_preemption_level())return 0;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 if(variant==8){
  uint32_t *sb_pending=sc03e_sb_dev_finish_pending;
  if(sb_pending[0]!=(unsigned)p->p_pid || sb_pending[1]!=(uint32_t)(uintptr_t)p->task ||
     sb_pending[3]!=(unsigned)p->p_idversion)return 0;
  unsigned header=sb_pending[2];memset(sb_pending,0,sizeof(sc03e_sb_dev_finish_pending));
  volatile uint32_t *sd=sc03e_sb_dev_finish_diag;
  sd[0]=8;sd[1]=1;sd[2]=p->p_pid;sd[3]=header;sd[4]=0;sd[5]=0;sd[6]=0;sd[7]=0;
  unsigned site_bricked=header+0x09bf1cU,site_state=header+0x09bfc8U,page=site_bricked&~4095U;
  uint8_t orig_b[8],orig_s[8];
  if((site_state&~4095U)!=page || copyin(site_bricked,orig_b,8) ||
     memcmp(orig_b,sc03e_sb7_bricked_original,8) || copyin(site_state,orig_s,8) ||
     memcmp(orig_s,sc03e_sb7_state_original,8)){
   sd[4]=1;sd[1]=3;return 0;
  }
  vm_map_t map=current_map();
  kern_return_t res=vm_map_protect(map,page,page+4096,
   VM_PROT_READ|VM_PROT_WRITE|VM_PROT_COPY,FALSE);sd[5]=res;
  if(res!=KERN_SUCCESS){sd[1]=3;return 0;}
  /* Thumb: movs r0, #0; bx lr (brickedDevice=NO) and movs r0, #3; bx lr (lockdownState=3). */
  static const uint8_t ret0[4]={0x00,0x20,0x70,0x47};
  static const uint8_t ret3[4]={0x03,0x20,0x70,0x47};
  int e1=copyout(ret0,site_bricked,4),e2=copyout(ret3,site_state,4);
  flush_dcache(site_bricked,4,FALSE);invalidate_icache(site_bricked,4,FALSE);
  flush_dcache(site_state,4,FALSE);invalidate_icache(site_state,4,FALSE);
  kern_return_t rx=vm_map_protect(map,page,page+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);
  sd[6]=(uint32_t)(e1|e2);sd[7]=rx;
  /* Also clear backgroundColor (nil) when SBWindowContextHostWrapperView is not hosting
   * so an exited/empty wrapper never draws an opaque black curtain over the Home Screen. */
  unsigned site_wbg=header+0x231a4aU,wpage=site_wbg&~4095U;
  uint8_t orig_w[8];
  sd[8]=site_wbg;sd[9]=0;sd[10]=0;sd[11]=0;
  if(!copyin(site_wbg,orig_w,8) && !memcmp(orig_w,sc03e_sb7_wrapbg_original,8)){
   kern_return_t wp=vm_map_protect(map,wpage,wpage+4096,
    VM_PROT_READ|VM_PROT_WRITE|VM_PROT_COPY,FALSE);
   if(wp==KERN_SUCCESS){
    /* Thumb: movs r0, #0; b.n +12 (to 0x231a5c: mov r2, r0 -> setBackgroundColor:nil). */
    static const uint8_t clr[4]={0x00,0x20,0x06,0xe0};
    int ew=copyout(clr,site_wbg,4);
    flush_dcache(site_wbg,4,FALSE);invalidate_icache(site_wbg,4,FALSE);
    kern_return_t wrx=vm_map_protect(map,wpage,wpage+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);
    sd[9]=1;sd[10]=(uint32_t)ew;sd[11]=(uint32_t)wrx;
   }else{sd[9]=2;sd[11]=(uint32_t)wp;}
  }else{sd[9]=3;}
  /* Also always re-insert _iconsView into _contentView[0] in _switcherFixupIconsViewIfNecessary
   * so closing the App Switcher while topApp is transiently non-nil cannot orphan _iconsView. */
  unsigned site_fx=header+0x1e67cU,fxpage=site_fx&~4095U;
  uint8_t orig_fx[6];
  sd[12]=site_fx;sd[13]=0;sd[14]=0;sd[15]=0;
  if(!copyin(site_fx,orig_fx,6) && !memcmp(orig_fx,sc03e_sb7_fixup_original,6)){
   kern_return_t fxp=vm_map_protect(map,fxpage,fxpage+4096,
    VM_PROT_READ|VM_PROT_WRITE|VM_PROT_COPY,FALSE);
   if(fxp==KERN_SUCCESS){
    static const uint8_t nops6[6]={0x00,0xbf,0x00,0xbf,0x00,0xbf};
    int ef=copyout(nops6,site_fx,6);
    flush_dcache(site_fx,6,FALSE);invalidate_icache(site_fx,6,FALSE);
    kern_return_t fxrx=vm_map_protect(map,fxpage,fxpage+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);
    sd[13]=1;sd[14]=(uint32_t)ef;sd[15]=(uint32_t)fxrx;
   }else{sd[13]=2;sd[15]=(uint32_t)fxp;}
  }else{sd[13]=3;}
  /* Redirect [SBFStaticWallpaperView initWithFrame:wallpaperImage:] -> treatWallpaper:NO
   * to avoid CoreImage NULL GL context SIGBUS when no hardware GL driver is active. */
  unsigned site_wp=header+0x105cfcU,wppage=site_wp&~4095U;
  uint8_t orig_wp[8];
  sc03e_sb_wp_diag[0]=site_wp;sc03e_sb_wp_diag[1]=0;sc03e_sb_wp_diag[2]=0;sc03e_sb_wp_diag[3]=0;
  if(!copyin(site_wp,orig_wp,8) && !memcmp(orig_wp,sc03e_sb7_wpinit_original,8)){
   vm_map_offset_t wtramp=4096;
   kern_return_t wpr=vm_map_enter(map,&wtramp,4096,0,VM_FLAGS_ANYWHERE,VM_OBJECT_NULL,0,FALSE,
    VM_PROT_READ|VM_PROT_WRITE,VM_PROT_ALL,VM_INHERIT_COPY);
   if(wpr==KERN_SUCCESS && wtramp>=4096 && wtramp<=0x3ffff000U){
    uint8_t wcode[sizeof(sc03e_sb7_wpinit_tramp)];
    memcpy(wcode,sc03e_sb7_wpinit_tramp,sizeof(wcode));
    uint32_t wres=(site_wp+8U)|1U,wstub=header+0x327e70U;
    memcpy(wcode+0x28,&wres,4);memcpy(wcode+0x2c,&wstub,4);
    int ew1=copyout(wcode,wtramp,sizeof(wcode));
    flush_dcache(wtramp,sizeof(wcode),FALSE);invalidate_icache(wtramp,sizeof(wcode),FALSE);
    kern_return_t wrx=vm_map_protect(map,wtramp,wtramp+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);
    if(!ew1 && wrx==KERN_SUCCESS){
     kern_return_t wsp=vm_map_protect(map,wppage,wppage+4096,
      VM_PROT_READ|VM_PROT_WRITE|VM_PROT_COPY,FALSE);
     if(wsp==KERN_SUCCESS){
      uint32_t wbr[2]={0xf000f8dfU,(uint32_t)wtramp|1U};
      int ew2=copyout(wbr,site_wp,8);
      flush_dcache(site_wp,8,FALSE);invalidate_icache(site_wp,8,FALSE);
      kern_return_t wsrx=vm_map_protect(map,wppage,wppage+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);
      sc03e_sb_wp_diag[1]=1;sc03e_sb_wp_diag[2]=(uint32_t)wtramp;sc03e_sb_wp_diag[3]=(uint32_t)(ew2|wsrx);
     }else{sc03e_sb_wp_diag[1]=2;sc03e_sb_wp_diag[3]=(uint32_t)wsp;}
    }else{
     vm_map_remove(map,wtramp,wtramp+4096,0);
     sc03e_sb_wp_diag[1]=4;sc03e_sb_wp_diag[3]=(uint32_t)(ew1|wrx);
    }
   }else{sc03e_sb_wp_diag[1]=5;sc03e_sb_wp_diag[3]=(uint32_t)wpr;}
  }else{sc03e_sb_wp_diag[1]=3;}
  i9100_ui_density_sync_current();
  if(e1 || e2 || rx!=KERN_SUCCESS){sd[1]=3;return 0;}
  OSMemoryBarrier();sd[1]=2;return 0;
 }
 if(variant==9){
  uint32_t *pp=sc03e_prefs_patch_pending;
  if(pp[0]!=(unsigned)p->p_pid || pp[1]!=(uint32_t)(uintptr_t)p->task ||
     pp[3]!=(unsigned)p->p_idversion)return 0;
  unsigned header=pp[2];memset(pp,0,sizeof(sc03e_prefs_patch_pending));
  volatile uint32_t *pd=sc03e_prefs_patch_diag;
  pd[0]=9;pd[1]=1;pd[2]=p->p_pid;pd[3]=header;pd[4]=0;pd[5]=0;pd[6]=0;pd[7]=0;
  unsigned site=header+0x171f8U,page=site&~4095U;
  uint8_t orig[8];
  if(copyin(site,orig,8) || memcmp(orig,sc03e_prefs7_icon_original,8)){
   pd[4]=1;pd[1]=3;return 0;
  }
  vm_map_t map=current_map();
  kern_return_t res=vm_map_protect(map,page,page+4096,
   VM_PROT_READ|VM_PROT_WRITE|VM_PROT_COPY,FALSE);pd[5]=res;
  if(res!=KERN_SUCCESS){pd[1]=3;return 0;}
  /* Thumb: nop (always fall through to "iconCache@2x" artwork). */
  static const uint8_t nop2[2]={0x00,0xbf};
  int ep=copyout(nop2,site,2);
  flush_dcache(site,2,FALSE);invalidate_icache(site,2,FALSE);
  kern_return_t rx=vm_map_protect(map,page,page+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);
  pd[6]=(uint32_t)ep;pd[7]=rx;
  if(ep || rx!=KERN_SUCCESS){pd[1]=3;return 0;}
  OSMemoryBarrier();pd[1]=2;return 0;
 }
 if(variant==10){
  uint32_t *mp=sc03e_ma_patch_pending;
  if(mp[0]!=(unsigned)p->p_pid || mp[1]!=(uint32_t)(uintptr_t)p->task ||
     mp[3]!=(unsigned)p->p_idversion)return 0;
  unsigned header=mp[2];memset(mp,0,sizeof(sc03e_ma_patch_pending));
  volatile uint32_t *md=sc03e_ma_patch_diag;
  md[0]=10;md[1]=1;md[2]=p->p_pid;md[3]=header;md[4]=0;md[5]=0;md[6]=0;md[7]=0;
  unsigned site=header+0x14354U,page=site&~4095U;
  uint8_t orig[8];
  if(copyin(site,orig,8) || memcmp(orig,sc03e_ma7_preinstall_original,8)){
   md[4]=1;md[1]=3;return 0;
  }
  vm_map_t map=current_map();
  kern_return_t res=vm_map_protect(map,page,page+4096,
   VM_PROT_READ|VM_PROT_WRITE|VM_PROT_COPY,FALSE);md[5]=res;
  if(res!=KERN_SUCCESS){md[1]=3;return 0;}
  /* Thumb-2: cbz r1,+6; mov r0,r1; movs r1,#0; ldr r2,[r0,#12]; bx r2; bx lr
   * (immediately invoke completion(0) if non-null and skip .cpio extraction). */
  static const uint8_t skip[12]={
   0x19,0xb1,0x08,0x46,0x00,0x21,0xc2,0x68,0x10,0x47,0x70,0x47};
  int em=copyout(skip,site,sizeof(skip));
  flush_dcache(site,sizeof(skip),FALSE);invalidate_icache(site,sizeof(skip),FALSE);
  kern_return_t rx=vm_map_protect(map,page,page+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);
  md[6]=(uint32_t)em;md[7]=rx;
  if(em || rx!=KERN_SUCCESS){md[1]=3;return 0;}
  OSMemoryBarrier();md[1]=2;return 0;
 }
#endif
 uint32_t *pending=i9100_setup_dev_finish_pending;
 if(pending[0]!=(unsigned)p->p_pid || pending[1]!=(uint32_t)(uintptr_t)p->task ||
    pending[3]!=(unsigned)p->p_idversion)return 0;
 unsigned header=pending[2];memset(pending,0,sizeof(i9100_setup_dev_finish_pending));
 volatile uint32_t *d=i9100_setup_dev_finish_diag;
 d[0]=2;d[1]=1;d[2]=p->p_pid;d[3]=header;d[4]=p->p_idversion;
 for(unsigned n=5;n<16;n++)d[n]=0;
 /* Original __TEXT prefers 0x1000; header is the actual mapped base. */
 unsigned run_off=variant==7?0x3bb4U:0x276cU;
 unsigned finish_off=variant==7?0x3128U:0x1f84U;
 unsigned stub_off=variant==7?0x64efcU:0x53f10U;
 unsigned sel_str_off=variant==7?0x55807U:0x48f4eU;
 unsigned fin_str_off=variant==7?0x4e9daU:0x42e52U;
 unsigned sel_perform=variant==7?0x76d98U:0x60068U;
 unsigned sel_finish=variant==7?0x760a0U:0x5f430U;
 unsigned site=header+run_off,target=header+finish_off,page=site&~4095U;
 uint8_t original[8],finish[8],message[4],selector[sizeof("performSelector:withObject:afterDelay:")];
 uint8_t finish_name[sizeof("_finishBuddy")];
 static const uint8_t original_message6[4]={0x70,0xf2,0x9f,0xe5};
 static const uint8_t original_message7[4]={0xbc,0xf2,0x9f,0xe5};
 const uint8_t *expected_message=variant==7?original_message7:original_message6;
 if(copyin(site,original,8) || memcmp(original,i9100_setup_run_original,8) ||
    copyin(target,finish,8) || memcmp(finish,i9100_setup_finish_original,8) ||
    copyin(header+stub_off,message,4) || memcmp(message,expected_message,4) ||
    copyin(header+sel_str_off,selector,sizeof(selector)) ||
    memcmp(selector,"performSelector:withObject:afterDelay:",sizeof(selector)) ||
    copyin(header+fin_str_off,finish_name,sizeof(finish_name)) ||
    memcmp(finish_name,"_finishBuddy",sizeof(finish_name))){
  d[5]=1;d[1]=3;return 0;
 }
 vm_map_t map=current_map();
 vm_map_offset_t address=4096;uint8_t code[132];int touched=0;
 kern_return_t result=vm_map_enter(map,&address,4096,0,VM_FLAGS_ANYWHERE,VM_OBJECT_NULL,0,FALSE,
  VM_PROT_READ|VM_PROT_WRITE,VM_PROT_ALL,VM_INHERIT_COPY);d[6]=result;
 if(result!=KERN_SUCCESS){d[1]=3;return 0;}
 if(address<4096 || address>0x3ffff000U){d[5]=2;goto failed;}
 d[12]=address;d[13]=sizeof(code);d[14]=header+sel_perform;d[15]=header+sel_finish;
 i9100_setup_finish_code(code,header,sel_perform,sel_finish,stub_off,run_off+9U);
 d[7]=copyout(code,address,sizeof(code));if(d[7])goto failed;
 flush_dcache(address,sizeof(code),FALSE);invalidate_icache(address,sizeof(code),FALSE);
 result=vm_map_protect(map,address,address+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);d[6]=result;
 if(result!=KERN_SUCCESS)goto failed;
 result=vm_map_protect(map,page,page+4096,VM_PROT_READ|VM_PROT_WRITE|VM_PROT_COPY,FALSE);d[6]=result;
 if(result!=KERN_SUCCESS)goto failed;
 uint32_t branch[2]={0xf000f8dfU,(unsigned)address+1U};touched=1;
 d[7]=copyout(branch,site,8);
 flush_dcache(site,8,FALSE);invalidate_icache(site,8,FALSE);
 result=vm_map_protect(map,page,page+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);d[6]=result;
 if(d[7] || result!=KERN_SUCCESS)goto failed;
 i9100_ui_density_sync_current();
 d[10]=site;d[11]=target;OSMemoryBarrier();d[1]=2;return 0;
failed:
 if(touched){
  kern_return_t restored=vm_map_protect(map,page,page+4096,
   VM_PROT_READ|VM_PROT_WRITE|VM_PROT_COPY,FALSE);
  if(restored==KERN_SUCCESS)restored=copyout(original,site,8);
  flush_dcache(site,8,FALSE);invalidate_icache(site,8,FALSE);
  kern_return_t rx=vm_map_protect(map,page,page+4096,VM_PROT_READ|VM_PROT_EXECUTE,FALSE);
  d[8]=restored;d[9]=rx;d[1]=3;
  i9100_ui_density_sync_current();
  if(restored!=KERN_SUCCESS || rx!=KERN_SUCCESS)return EIO;
 }
 vm_map_remove(map,address,address+4096,0);
 d[1]=3;return 0;
}
#endif
