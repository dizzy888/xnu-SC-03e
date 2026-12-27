/* GT-I9100 U1 EUR charging policy. Hardware definitions follow Samsung's
 * max8997_charger_u1.c, max8922_charger_u1.c and sec_battery_u1.c.
 * USB-rate charging only; no AC-current programming pulses. */
#include "i9100_power.h"
#include "i9100_battery_temperature.h"

/* Published by the actual linked policy for host readback qualification. */
const uint32_t i9100_power_muic_route_version=1;
const uint32_t i9100_power_cycle_policy_version=2;

static int update(struct i9100_power_state *s,unsigned reg,uint8_t mask,uint8_t value)
{
 uint8_t old,check;
 if(!s->io.pmic_read(s->io.cookie,reg,&old))return 0;
 uint8_t next=(old&~mask)|(value&mask);
 if(next!=old && !s->io.pmic_write(s->io.cookie,reg,next))return 0;
 return s->io.pmic_read(s->io.cookie,reg,&check) && (check&mask)==(next&mask);
}

#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
/* MAX77693 charger + MUIC + MAX17047 fuel gauge constants (Samsung SC-03E / M3). */
#define M77693_REG_CHG_INT_OK    0xb2U
#define M77693_REG_CHG_DTLS_00   0xb3U
#define M77693_REG_CHG_DTLS_01   0xb4U
#define M77693_REG_CHG_DTLS_02   0xb5U
#define M77693_REG_CHG_CNFG_00   0xb7U
#define M77693_REG_CHG_CNFG_01   0xb8U
#define M77693_REG_CHG_CNFG_02   0xb9U
#define M77693_REG_CHG_CNFG_03   0xbaU
#define M77693_REG_CHG_CNFG_04   0xbbU
#define M77693_REG_CHG_CNFG_06   0xbdU
#define M77693_REG_CHG_CNFG_09   0xc0U
#define M77693_MODE_CHGR         0x01U
#define M77693_MODE_OTG          0x02U
#define M77693_MODE_BUCK         0x04U
#define M77693_MODE_BOOST        0x08U
#define M77693_CHGPROT_MASK      0x0cU
#define M77693_CHGPROT_UNLOCK    0x0cU
#define M77693_CV_4_20V          0x16U
#define M77693_CV_4_35V          0x1dU
#define M77693_MINVSYS_3_6V      0xc0U /* 0x06 << 5 */
#define M77693_SOFT_START_MA     100U
#define M77693_SOFT_STEP_MA      100U
#define M77693_SOFT_MIN_MA       100U
#define M77693_USB_IN_MA         460U  /* matches vendor 475/20 = 23 -> 460mA */
#define M77693_USB_CC_MA         475U  /* matches vendor chg_curr_usb=475 -> 475*3/100 = 14 (0x0e, ~466mA) */
#define M77693_TA_IN_MA          1000U
#define M77693_TA_CC_MA          1000U
#define M77693_SPECIAL_IN_MA     500U
#define M77693_SPECIAL_CC_MA     500U

volatile uint8_t i9100_sc03e_chg_init[24];
volatile uint8_t i9100_sc03e_chg_live[24];
volatile int32_t i9100_sc03e_current_ma;
volatile int32_t i9100_sc03e_avg_current_ma;

static int sc03e_decode_fg_current_ma(uint16_t raw)
{
 /* 1.5625 uV / 0.01 Ohm (Rsense) = 156.25 uA per LSB; positive = charging. */
 int neg=(raw&0x8000U)!=0;
 uint32_t mag=neg?(uint32_t)((~raw&0xffffU)+1U):(uint32_t)raw;
 int ma=(int)((mag*15625U)/100000U);
 return neg?-ma:ma;
}
static void sc03e_snapshot_regs(struct i9100_power_state *s,volatile uint8_t out[24],unsigned flags)
{
 for(unsigned i=0;i<22U;i++){
  uint8_t v=0;
  out[i]=s->io.pmic_read(s->io.cookie,0xb0U+i,&v)?v:0xffU;
 }
 uint8_t st2=0xffU;
 if(s->io.muic_read)(void)s->io.muic_read(s->io.cookie,0x05U,&st2);
 out[22]=st2;
 out[23]=(uint8_t)flags;
}
static void sc03e_sleep_ms(const struct i9100_power_state *s,unsigned ms)
{
 if(s->io.delay_ms)s->io.delay_ms(s->io.cookie,ms);
}
static int sc03e_unlock(struct i9100_power_state *s,int *was_locked)
{
 uint8_t val=0;
 if(was_locked)*was_locked=0;
 if(!s->io.pmic_read(s->io.cookie,M77693_REG_CHG_CNFG_06,&val))return 0;
 if((val&M77693_CHGPROT_MASK)==M77693_CHGPROT_UNLOCK)return 1;
 if(was_locked)*was_locked=1;
 for(unsigned tries=0;tries<3U;tries++){
  uint8_t next=(uint8_t)((val&~M77693_CHGPROT_MASK)|M77693_CHGPROT_UNLOCK);
  if(s->io.pmic_write(s->io.cookie,M77693_REG_CHG_CNFG_06,next) &&
     s->io.pmic_read(s->io.cookie,M77693_REG_CHG_CNFG_06,&val) &&
     (val&M77693_CHGPROT_MASK)==M77693_CHGPROT_UNLOCK)
   return 1;
  sc03e_sleep_ms(s,20U);
 }
 return 0;
}
static int sc03e_reg_init(struct i9100_power_state *s,int force_init)
{
 int was_locked=0;
 if(!sc03e_unlock(s,&was_locked))return 0;
 int do_init=force_init || was_locked;
 uint8_t c1=0,c3=0,c4=0;
 if(!s->io.pmic_read(s->io.cookie,M77693_REG_CHG_CNFG_01,&c1) ||
    !s->io.pmic_read(s->io.cookie,M77693_REG_CHG_CNFG_03,&c3) ||
    !s->io.pmic_read(s->io.cookie,M77693_REG_CHG_CNFG_04,&c4))return 0;
 /* CHG_CNFG_01: 10h fast-charge timer (0x04), restart threshold disabled (0x03<<4). */
 if(do_init || (c1&0x07U)==0U){
  if(!update(s,M77693_REG_CHG_CNFG_01,0xffU,0x34U))return 0;
 }
 /* CHG_CNFG_03: 100mA top-off, 0min top-off timer (M0/C1/M3 vendor default). */
 if(do_init){
  if(!update(s,M77693_REG_CHG_CNFG_03,0xffU,0x00U))return 0;
 }
 /* CHG_CNFG_04: preserve valid CV in [4.20V, 4.35V]; otherwise set 3.6V MINVSYS / 4.35V CV
  * per Samsung mach-midas.c (voltage_max = 4350000 for SC-03E / M3). */
 unsigned cv=c4&0x1fU;
 if(cv<M77693_CV_4_20V || cv>M77693_CV_4_35V){
  uint8_t target=(uint8_t)(M77693_MINVSYS_3_6V|M77693_CV_4_35V);
  if(!update(s,M77693_REG_CHG_CNFG_04,0xffU,target))return 0;
  cv=M77693_CV_4_35V;
 }
 s->sc03e_cv_reg=cv;
 return 1;
}
static int sc03e_set_cc_ma(struct i9100_power_state *s,unsigned ma)
{
 unsigned code=(ma*3U)/100U;
 if(code>0x3fU)code=0x3fU;
 /* Preserve bit 7 (OTG 900mA limit), update CHG_CC[5:0]. */
 uint8_t cur=0;
 if(!s->io.pmic_read(s->io.cookie,M77693_REG_CHG_CNFG_02,&cur))return 0;
 uint8_t want=(uint8_t)((cur&0xc0U)|0x80U|code);
 if(cur==want)return 1;
 if(!s->io.pmic_write(s->io.cookie,M77693_REG_CHG_CNFG_02,want))return 0;
 uint8_t chk=0;
 return s->io.pmic_read(s->io.cookie,M77693_REG_CHG_CNFG_02,&chk) && (chk&0x3fU)==code;
}
static int sc03e_set_in_ma(struct i9100_power_state *s,unsigned target_ma,int force_ramp)
{
 uint8_t cur_reg=0;
 if(!s->io.pmic_read(s->io.cookie,M77693_REG_CHG_CNFG_09,&cur_reg))return 0;
 cur_reg&=0x7fU;
 unsigned target_reg=target_ma/20U;
 if(target_reg>0x7fU)target_reg=0x7fU;
 if(!force_ramp && cur_reg==target_reg)return 1;
 if(target_reg==0U){
  return update(s,M77693_REG_CHG_CNFG_09,0x7fU,0U);
 }
 /* Vendor soft-charge ramp: start at 100mA (5) for 100ms, then +100mA every 20ms. */
 unsigned start_reg=(!force_ramp && cur_reg>(M77693_SOFT_START_MA/20U) && cur_reg<target_reg)
                    ? cur_reg : (M77693_SOFT_START_MA/20U);
 if(cur_reg>target_reg){
  /* Stepping down (e.g. soft-reg): apply directly without dropping to 100mA. */
  return update(s,M77693_REG_CHG_CNFG_09,0x7fU,(uint8_t)target_reg);
 }
 if(!s->io.pmic_write(s->io.cookie,M77693_REG_CHG_CNFG_09,(uint8_t)start_reg))return 0;
 sc03e_sleep_ms(s,100U);
 unsigned now_reg=start_reg;
 unsigned step_reg=M77693_SOFT_STEP_MA/20U;
 while(now_reg<target_reg){
  now_reg+=step_reg;
  if(now_reg>target_reg)now_reg=target_reg;
  if(!s->io.pmic_write(s->io.cookie,M77693_REG_CHG_CNFG_09,(uint8_t)now_reg))return 0;
  if(now_reg<target_reg)sc03e_sleep_ms(s,20U);
 }
 uint8_t chk=0;
 return s->io.pmic_read(s->io.cookie,M77693_REG_CHG_CNFG_09,&chk) && (chk&0x7fU)==target_reg;
}
static int sc03e_set_mode(struct i9100_power_state *s,int chg_enable)
{
 uint8_t mask=M77693_MODE_CHGR|M77693_MODE_OTG|M77693_MODE_BUCK|M77693_MODE_BOOST;
 uint8_t val=M77693_MODE_BUCK|(chg_enable?M77693_MODE_CHGR:0U);
 return update(s,M77693_REG_CHG_CNFG_00,mask,val);
}
static void sc03e_cable_limits(unsigned chgtyp,unsigned *in_ma,unsigned *cc_ma)
{
 /* Match Samsung mach-midas.c M3/SC-03E limits. */
 if(chgtyp==2U || chgtyp==3U || chgtyp==5U){
  *in_ma=M77693_TA_IN_MA;*cc_ma=M77693_TA_CC_MA;
 }else if(chgtyp==4U || chgtyp==6U){
  *in_ma=M77693_SPECIAL_IN_MA;*cc_ma=M77693_SPECIAL_CC_MA;
 }else{
  *in_ma=M77693_USB_IN_MA;*cc_ma=M77693_USB_CC_MA;
 }
}
#endif

#if !defined(BOARD_CONFIG_EXYNOS4412_SC03E)
static int muic_attach(struct i9100_power_state *s)
{
 /* MAX8997 CONTROL2: LowPwr=bit0, CPEn=bit2, ACCDET=bit5.
  * Match extcon-max8997's attached USB path, preserving accessory detection
  * and all other fields. CPEn controls the MUIC switch charge pump; it is
  * not evidence of battery current. Never treat an ACK as a verified route. */
 if(!s->io.muic_read && !s->io.muic_write)return 1;
 if(!s->io.muic_read || !s->io.muic_write)return 0;
 uint8_t old,check;
 if(!s->io.muic_read(s->io.cookie,0x0d,&old))return 0;
 uint8_t next=(uint8_t)((old&~0x05U)|0x04U);
 if(next!=old && !s->io.muic_write(s->io.cookie,0x0d,next))return 0;
 return s->io.muic_read(s->io.cookie,0x0d,&check) && (check&0x05U)==0x04U;
}
#endif
int i9100_power_temperature(unsigned channel,unsigned adc,int *temperature)
{
 const struct i9100_temp_point *table=channel==7?i9100_temp_adc7:i9100_temp_adc6;
 unsigned count=channel==7?sizeof(i9100_temp_adc7)/sizeof(*table):sizeof(i9100_temp_adc6)/sizeof(*table);
 if(!temperature || (channel!=6 && channel!=7) || adc<table[0].adc || adc>table[count-1].adc)return 0;
 for(unsigned n=1;n<count;n++)if(adc<=table[n].adc){
  int span=(int)table[n].adc-table[n-1].adc;
  *temperature=table[n-1].temperature+
   ((int)adc-(int)table[n-1].adc)*(table[n].temperature-table[n-1].temperature)/span;
  return 1;
 }
 return 0;
}
int i9100_power_stop(struct i9100_power_state *s)
{
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 int ok=1;
 if(s && s->ready && s->io.pmic_read && s->io.pmic_write){
  ok=sc03e_set_mode(s,0);
 }
 if(s){s->enabled=0;s->charging=0;s->stop_uncertain=!ok;}
 return ok;
#else
 int ok=1;
 if(s->use_sub && !s->io.sub_enable(s->io.cookie,0))ok=0;
 if(!update(s,0x51,0xc0,0))ok=0; /* Never leave both chargers enabled. */
 s->enabled=0;s->charging=0;
 s->stop_uncertain=!ok;
 return ok;
#endif
}
int i9100_power_init(struct i9100_power_state *s,const struct i9100_power_io *io,unsigned revision)
{
 if(!s || !io || !io->pmic_read || !io->pmic_write || !io->fuel_read ||
  !io->adc_read || !io->sub_read || !io->sub_enable || !io->now_ns)return I9100_POWER_IO;
 s->io=*io;s->revision=revision;s->use_sub=revision>=8 && revision<=15;
 s->ready=s->enabled=s->valid=s->connected=s->present=s->charging=0;
 s->stop_uncertain=1;
 s->millivolts=s->percent=s->adc=s->full=s->timeout=s->thermal_block=s->errors=0;
 s->recharging=s->recharge_low_count=s->cable_type=0;s->charge_refresh=0;
 s->temperature_deci_c=0;s->charge_start=0;s->charge_elapsed_base=s->refresh_elapsed_base=0;s->reason=I9100_POWER_REVISION;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 /* Probe MAX17047 fuel gauge (@0x36) + snapshot initial MAX77693 (@0x66) state before writes. */
 uint16_t fg_ver=0;
 s->current_ma=s->avg_current_ma=0;
 s->sc03e_soft_reg=s->sc03e_soft_reg_ma=s->sc03e_soft_reg_good=0;
 s->sc03e_last_cable=7;s->sc03e_cv_reg=M77693_CV_4_35V;
 if(!io->fuel_read(io->cookie,0x21,&fg_ver) || !fg_ver || fg_ver==0xffffU)goto failure;
 uint8_t c6_before=0;
 int got_c6=io->pmic_read(io->cookie,M77693_REG_CHG_CNFG_06,&c6_before);
 int was_locked=got_c6 && (c6_before&M77693_CHGPROT_MASK)!=M77693_CHGPROT_UNLOCK;
 sc03e_snapshot_regs(s,i9100_sc03e_chg_init,(1U)|(was_locked?2U:0U));
 uint16_t raw_cur=0,raw_avg=0;
 if(io->fuel_read(io->cookie,0x0a,&raw_cur))s->current_ma=sc03e_decode_fg_current_ma(raw_cur);
 if(io->fuel_read(io->cookie,0x0b,&raw_avg))s->avg_current_ma=sc03e_decode_fg_current_ma(raw_avg);
 i9100_sc03e_current_ma=s->current_ma;i9100_sc03e_avg_current_ma=s->avg_current_ma;
 (void)sc03e_reg_init(s,0);
 s->use_sub=0;s->stop_uncertain=0;s->cable_type=7;s->ready=1;s->reason=I9100_POWER_OFFLINE;
 return 0;
#else
 if(revision>15)return s->reason;
 uint8_t id,again;
 if(!io->pmic_read(io->cookie,0,&id) || id==0xff ||
  !io->pmic_read(io->cookie,0,&again) || id!=again)goto failure;
 if(!i9100_power_stop(s))goto failure;
 /* Main charger, per Samsung max8997_charger_u1.c: MBCCV=0 -> 4.2V CV,
  * MBCICHFC=5 -> 450mA USB rate (TA types get 9 = 650mA at enable),
  * ITOPOFF=5 -> 100mA, AUTOSTOP disabled (vendor relies on software
  * monitoring like our timeout below), five-hour hardware TFCH kept as
  * a safety net vendor lacks. */
 if(!s->use_sub && (!update(s,0x50,0x70,0x20) || !update(s,0x52,0x0f,0) ||
  !update(s,0x53,0x0f,5) || !update(s,0x54,0x0f,5) || !update(s,0x55,0x20,0)))goto failure;
 /* Keep the existing AP-USB SAFEOUT1 selection from mach-u1. That supply
  * selection alone does not prove current reaches the battery. */
 if(!s->use_sub && !update(s,0x5a,0x40,0x40))goto failure;
 s->cable_type=7;s->ready=1;s->reason=I9100_POWER_OFFLINE;return 0;
#endif
failure:
 (void)i9100_power_stop(s);s->errors++;s->reason=I9100_POWER_IO;return s->reason;
}
int i9100_power_poll(struct i9100_power_state *s)
{
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 uint16_t voltage=0,soc=0,raw_temp=0,raw_cur=0,raw_avg=0;
 uint8_t int_ok=0,dtls00=0,dtls01=0,dtls02=0,mu_st2=0,cnfg00=0,cnfg09=0;
 int temp_valid=0,stop_failed=0;
 if(!s || !s->ready)return I9100_POWER_REVISION;
 s->valid=0;s->charging=0;
 if(!s->io.fuel_read(s->io.cookie,0x09,&voltage) ||
    !s->io.fuel_read(s->io.cookie,0xff,&soc) || soc>105U*256U)goto sc_fail;
 s->millivolts=(uint32_t)voltage*625U/8000U;
 s->percent=soc>=100U*256U?100U:soc/256U;
 if(s->millivolts<2500U || s->millivolts>4450U)goto sc_fail;
 if(s->io.fuel_read(s->io.cookie,0x08,&raw_temp)){
  int16_t st=(int16_t)raw_temp;
  s->temperature_deci_c=((int)st*10)/256;
  temp_valid=1;
 }
 if(s->io.fuel_read(s->io.cookie,0x0a,&raw_cur))s->current_ma=sc03e_decode_fg_current_ma(raw_cur);
 if(s->io.fuel_read(s->io.cookie,0x0b,&raw_avg))s->avg_current_ma=sc03e_decode_fg_current_ma(raw_avg);
 i9100_sc03e_current_ma=s->current_ma;i9100_sc03e_avg_current_ma=s->avg_current_ma;
 if(!s->io.pmic_read(s->io.cookie,M77693_REG_CHG_INT_OK,&int_ok) ||
    !s->io.pmic_read(s->io.cookie,M77693_REG_CHG_DTLS_00,&dtls00) ||
    !s->io.pmic_read(s->io.cookie,M77693_REG_CHG_DTLS_01,&dtls01) ||
    !s->io.pmic_read(s->io.cookie,M77693_REG_CHG_DTLS_02,&dtls02))goto sc_fail;
 unsigned vbvolt=0,chgtyp=7;
 if(s->io.muic_read && s->io.muic_read(s->io.cookie,0x05U,&mu_st2)){
  vbvolt=(mu_st2>>6)&1U;
  chgtyp=mu_st2&7U;
 }
 s->cable_type=chgtyp;
 s->present=!(int_ok&(1U<<7)); /* DETBAT: 0=present, 1=absent */
 unsigned chgin_dtls=(dtls00>>5)&3U;
 unsigned chg_dtls=dtls01&0x0fU;
 unsigned byp_dtls=dtls02&0x0fU;
 s->connected=((int_ok&(1U<<6)) || vbvolt)?1U:0U;
 s->valid=1;

 if(!s->connected){
  s->full=s->timeout=s->thermal_block=0;
  s->recharging=s->recharge_low_count=0;
  s->sc03e_soft_reg=s->sc03e_soft_reg_ma=s->sc03e_soft_reg_good=0;
  s->sc03e_last_cable=7;
  s->charge_start=s->charge_refresh=0;
  s->charge_elapsed_base=s->refresh_elapsed_base=0;
  s->reason=I9100_POWER_OFFLINE;
  if(!sc03e_set_mode(s,0)){stop_failed=1;goto sc_fail;}
  s->enabled=0;s->charging=0;s->stop_uncertain=0;
  sc03e_snapshot_regs(s,i9100_sc03e_chg_live,temp_valid?8U:0U);
  return 0;
 }
 if(!s->present){s->reason=I9100_POWER_NO_BATTERY;goto sc_stop;}
 if(!temp_valid){s->reason=I9100_POWER_TEMPERATURE;goto sc_stop;}
 if(s->temperature_deci_c<=0 || s->temperature_deci_c>=450)s->thermal_block=1;
 else if(s->temperature_deci_c>=50 && s->temperature_deci_c<=400)s->thermal_block=0;
 if(s->thermal_block){s->reason=I9100_POWER_TEMPERATURE;goto sc_stop;}

 /* Recharge hysteresis after hardware DONE (4.25V for 4.35V CV, 4.13V for 4.20V CV). */
 unsigned recharge_mv=(s->sc03e_cv_reg>=M77693_CV_4_35V)?4250U:4130U;
 if(s->full && !s->timeout && s->millivolts<recharge_mv &&
    s->temperature_deci_c>=50 && s->temperature_deci_c<=400){
  if(++s->recharge_low_count>=2U){
   s->full=0;s->recharging=1;s->recharge_low_count=0;
   s->charge_start=s->charge_refresh=0;
   s->charge_elapsed_base=s->refresh_elapsed_base=0;
  }
 }else{
  s->recharge_low_count=0;
 }
 if(chg_dtls==4U){
  s->full=1;s->recharging=0;
  s->charge_start=s->charge_refresh=0;
  s->charge_elapsed_base=s->refresh_elapsed_base=0;
 }
 if(s->full){s->reason=I9100_POWER_FULL;goto sc_stop;}

 uint64_t now=s->io.now_ns(s->io.cookie);
 if(!now)goto sc_fail;
 uint64_t limit=(s->recharging?5400ULL:36000ULL)*1000000000ULL;
 uint64_t elapsed=i9100_power_elapsed(s->charge_start,s->charge_elapsed_base,now);
 if(!s->timeout && elapsed>=limit && elapsed!=~(uint64_t)0){
  if(!sc03e_set_mode(s,0)){stop_failed=1;goto sc_fail;}
  s->enabled=0;s->charging=0;s->full=1;s->recharging=s->recharge_low_count=0;
  s->charge_start=s->charge_refresh=0;
  s->charge_elapsed_base=s->refresh_elapsed_base=0;
  s->reason=I9100_POWER_FULL;
  sc03e_snapshot_regs(s,i9100_sc03e_chg_live,temp_valid?8U:0U);
  return 0;
 }
 if(elapsed>=limit)s->timeout=1;
 if(s->timeout){s->reason=I9100_POWER_TIMEOUT;goto sc_stop;}

 /* Reset soft-reg state if cable type changed (e.g. re-negotiated SDP->CDP/DCP). */
 if(chgtyp!=s->sc03e_last_cable){
  s->sc03e_soft_reg=0;s->sc03e_soft_reg_ma=0;s->sc03e_soft_reg_good=0;s->sc03e_last_cable=chgtyp;
 }
 unsigned base_in_ma=M77693_USB_IN_MA,target_cc_ma=M77693_USB_CC_MA;
 sc03e_cable_limits(chgtyp,&base_in_ma,&target_cc_ma);
 unsigned target_in_ma=base_in_ma;
 if(s->sc03e_soft_reg && s->sc03e_soft_reg_ma>=M77693_SOFT_MIN_MA && s->sc03e_soft_reg_ma<target_in_ma){
  target_in_ma=s->sc03e_soft_reg_ma;
 }

 /* Ensure unlocked + valid regs whenever disabled, locked, or in fault/off state. */
 uint8_t c6=0;
 int locked=!s->io.pmic_read(s->io.cookie,M77693_REG_CHG_CNFG_06,&c6) ||
            (c6&M77693_CHGPROT_MASK)!=M77693_CHGPROT_UNLOCK;
 int need_enable=!s->enabled || locked || chg_dtls==8U || chg_dtls==0x0aU || chg_dtls==0x0bU || chg_dtls==6U;
 if(locked || !s->enabled){
  if(!sc03e_reg_init(s,0))goto sc_fail;
 }
 /* If hardware latched a timer/watchdog fault (6/0xB) or was off (8), toggle CHGR off first. */
 if(need_enable && (chg_dtls==6U || chg_dtls==0x0bU)){
  (void)sc03e_set_mode(s,0);
 }
 if(!sc03e_set_cc_ma(s,target_cc_ma))goto sc_fail;
 if(!sc03e_set_in_ma(s,target_in_ma,need_enable && !s->sc03e_soft_reg))goto sc_fail;
 if(s->io.pmic_read(s->io.cookie,M77693_REG_CHG_CNFG_00,&cnfg00) &&
    ((cnfg00&(M77693_MODE_CHGR|M77693_MODE_BUCK))!=(M77693_MODE_CHGR|M77693_MODE_BUCK) ||
     (cnfg00&(M77693_MODE_OTG|M77693_MODE_BOOST))!=0U)){
  if(!sc03e_set_mode(s,1))goto sc_fail;
 }else if(need_enable){
  if(!sc03e_set_mode(s,1))goto sc_fail;
 }
 s->enabled=1;s->stop_uncertain=0;
 if(!s->charge_start)s->charge_start=now;
 s->charge_refresh=now;s->refresh_elapsed_base=0;

 /* Software input current regulation if VBUS drops WEAK or CHGIN loop activates,
  * with gradual recovery (+100 mA after 6 clean GOOD polls) so transient VBUS dips
  * never permanently lock charging at 100 mA. */
 if(s->io.pmic_read(s->io.cookie,M77693_REG_CHG_CNFG_09,&cnfg09)){
  unsigned cur_in_ma=(unsigned)(cnfg09&0x7fU)*20U;
  if(cur_in_ma>M77693_SOFT_MIN_MA && chg_dtls!=8U &&
     ((byp_dtls&0x08U) || (chgin_dtls==1U && vbvolt))){
   unsigned next_ma=cur_in_ma>M77693_SOFT_STEP_MA+M77693_SOFT_MIN_MA
                    ? cur_in_ma-M77693_SOFT_STEP_MA : M77693_SOFT_MIN_MA;
   if(sc03e_set_in_ma(s,next_ma,0)){
    s->sc03e_soft_reg=1;s->sc03e_soft_reg_ma=next_ma;s->sc03e_soft_reg_good=0;
   }
  }else if(s->sc03e_soft_reg && chg_dtls!=8U && chgin_dtls==3U && !(byp_dtls&0x08U)){
   if(++s->sc03e_soft_reg_good>=6U){
    unsigned next_ma=s->sc03e_soft_reg_ma+M77693_SOFT_STEP_MA;
    if(next_ma>=base_in_ma){
     next_ma=base_in_ma;
     if(sc03e_set_in_ma(s,next_ma,0)){
      s->sc03e_soft_reg=0;s->sc03e_soft_reg_ma=0;s->sc03e_soft_reg_good=0;
     }
    }else if(sc03e_set_in_ma(s,next_ma,0)){
     s->sc03e_soft_reg_ma=next_ma;s->sc03e_soft_reg_good=0;
    }
   }
  }else{
   s->sc03e_soft_reg_good=0;
  }
 }

 /* Re-read charger status from hardware after control updates. */
 if(!s->io.pmic_read(s->io.cookie,M77693_REG_CHG_INT_OK,&int_ok) ||
    !s->io.pmic_read(s->io.cookie,M77693_REG_CHG_DTLS_01,&dtls01))goto sc_fail;
 s->connected=((int_ok&(1U<<6)) || vbvolt)?1U:0U;
 chg_dtls=dtls01&0x0fU;
 s->charging=(s->connected && (chg_dtls<=3U))?1U:0U;
 if(chg_dtls==4U)s->full=1;
 s->reason=s->full?I9100_POWER_FULL:I9100_POWER_OK;
 sc03e_snapshot_regs(s,i9100_sc03e_chg_live,
  (s->sc03e_soft_reg?4U:0U)|(temp_valid?8U:0U)|(s->enabled?16U:0U));
 return 0;
sc_stop:
 if(s->reason!=I9100_POWER_FULL)s->recharge_low_count=0;
 if(!sc03e_set_mode(s,0)){stop_failed=1;goto sc_fail;}
 s->enabled=0;s->charging=0;s->stop_uncertain=0;
 sc03e_snapshot_regs(s,i9100_sc03e_chg_live,temp_valid?8U:0U);
 return 0;
sc_fail:
 s->recharge_low_count=0;
 if(!stop_failed)(void)sc03e_set_mode(s,0);
 s->enabled=0;s->charging=0;s->valid=0;s->errors++;s->reason=I9100_POWER_IO;
 sc03e_snapshot_regs(s,i9100_sc03e_chg_live,0U);
 return s->reason;
#else
 uint8_t status;uint16_t version,fuel_status,voltage,soc;
 unsigned adc,connected=0,charging=0,stop_failed=0;int temp;
 if(!s || !s->ready)return I9100_POWER_REVISION;
 s->valid=0;s->charging=0;
 if(!s->io.pmic_read(s->io.cookie,0x10,&status) ||
  !s->io.fuel_read(s->io.cookie,0x21,&version) || !version || version==0xffff ||
  !s->io.fuel_read(s->io.cookie,0,&fuel_status) || fuel_status==0xffff ||
  !s->io.fuel_read(s->io.cookie,9,&voltage) ||
  !s->io.fuel_read(s->io.cookie,0xff,&soc) || soc>105U*256U)goto failure;
 s->millivolts=(uint32_t)voltage*625U/8000U;
 s->percent=soc>=100U*256U?100U:soc/256U;
 if(s->millivolts<2500 || s->millivolts>4300)goto failure;
 if(s->use_sub){if(!s->io.sub_read(s->io.cookie,&connected,&charging))goto failure;}
 else connected=(status&2U)!=0;
 s->connected=connected;s->present=!(status&4U) && !(fuel_status&8U);
 if(!s->io.adc_read(s->io.cookie,s->use_sub?7:6,&adc) ||
  !i9100_power_temperature(s->use_sub?7:6,adc,&temp))goto failure;
 s->adc=adc;s->temperature_deci_c=temp;s->valid=1;
 if(!connected){
  s->full=s->timeout=s->thermal_block=0;s->recharging=s->recharge_low_count=0;
  s->charge_start=s->charge_refresh=0;s->reason=I9100_POWER_OFFLINE;
  s->charge_elapsed_base=s->refresh_elapsed_base=0;
  if(!i9100_power_stop(s)){stop_failed=1;goto failure;}return 0;
 }
 if(!s->present){s->reason=I9100_POWER_NO_BATTERY;goto stop;}
 if(temp<=0 || temp>=450)s->thermal_block=1;
 else if(temp>=50 && temp<=400)s->thermal_block=0;
 if(s->thermal_block){s->reason=I9100_POWER_TEMPERATURE;goto stop;}
 /* U1 vendor resumes after a full stop when voltage falls below its
  * 4.13/4.15V recharge threshold. Use the stricter 4.13V and two valid
  * cool samples. The gauge can retain SOC100 while voltage falls under
  * load; an extra SOC gate would prevent the vendor's recharge path.
  * Do not clear an expired safety timeout. */
 unsigned resume_full=0;
 if(s->full && !s->timeout && s->millivolts<4130 && temp>=50 && temp<=400){
  if(++s->recharge_low_count>=2){
   s->full=0;s->recharging=1;s->recharge_low_count=0;
   s->charge_start=s->charge_refresh=0;resume_full=1;
   s->charge_elapsed_base=s->refresh_elapsed_base=0;
  }
 }else s->recharge_low_count=0;
 /* A stale main-charger topoff bit must not immediately cancel the
  * validated restart before its enable transition can clear the bit. */
 if(!resume_full && (s->millivolts>=4200 || (s->percent>=100 && s->millivolts>=4150) ||
  (!s->use_sub && (status&1) && s->millivolts>=4100))){
  s->full=1;s->recharging=0;s->charge_start=s->charge_refresh=0;
  s->charge_elapsed_base=s->refresh_elapsed_base=0;
 }
 if(s->full){s->reason=I9100_POWER_FULL;goto stop;}
 uint64_t now=s->io.now_ns(s->io.cookie);
 if(!now)goto failure;
 uint64_t limit=(s->recharging?5400ULL:18000ULL)*1000000000ULL;
 uint64_t elapsed=i9100_power_elapsed(s->charge_start,s->charge_elapsed_base,now);
 /* U1 completes either bounded charging cycle without a fault latch.
  * Confirm off before returning to FULL;
  * only two subsequent fresh cool/low-voltage samples may start another
  * 90-minute cycle. Existing timeouts and invalid clocks remain latched. */
 if(!s->timeout && elapsed>=limit && elapsed!=~(uint64_t)0){
  if(!i9100_power_stop(s)){stop_failed=1;goto failure;}
  s->full=1;s->recharging=s->recharge_low_count=0;
  s->charge_start=s->charge_refresh=0;
  s->charge_elapsed_base=s->refresh_elapsed_base=0;
  s->reason=I9100_POWER_FULL;return 0;
 }
 if(elapsed>=limit)s->timeout=1;
 if(s->timeout){s->reason=I9100_POWER_TIMEOUT;goto stop;}
 /* Vendor refreshes the charger every ten minutes. The software cycle
  * start remains unchanged: refresh never postpones the safety deadline. */
 if(s->enabled && s->charge_refresh && i9100_power_elapsed(s->charge_refresh,s->refresh_elapsed_base,now)>=600ULL*1000000000ULL){
  if(!i9100_power_stop(s)){stop_failed=1;goto failure;}
 }
 if(!s->enabled){
  /* A preceding IO fault can leave the hardware enabled even though the
   * software requested off. Confirm BOTH controllers stopped before any
   * fresh enable; do not reset the existing period or repeat a failed stop
   * twice in this same sample. Later periodic samples may retry safe off. */
  if(s->stop_uncertain && !i9100_power_stop(s)){stop_failed=1;goto failure;}
  if(!muic_attach(s))goto failure;
  if(s->use_sub){
   if(!update(s,0x51,0xc0,0) || !s->io.sub_enable(s->io.cookie,1))goto failure;
  }else{
   /* Vendor cable-type selection: MUIC STATUS2(0x05) CHGTYP[2:0];
    * 3/4/5 = TA adapter -> 650mA (code 9); USB/unknown -> 450mA (5). */
   unsigned chgtyp=0,cur=5;
   if(s->io.muic_read){
    uint8_t st2;
    if(s->io.muic_read(s->io.cookie,0x05,&st2)){
     chgtyp=st2&7;s->cable_type=chgtyp;
     if(chgtyp>=3 && chgtyp<=5)cur=9;
    }
   }
   if(!update(s,0x53,0x0f,cur) || !update(s,0x51,0xc0,0xc0))goto failure;
  }
  s->enabled=1;if(!s->charge_start)s->charge_start=now;s->charge_refresh=now;s->refresh_elapsed_base=0;
 }
 /* Status comes from the chip/pin, not just from the enable command. */
 if(s->use_sub){if(!s->io.sub_read(s->io.cookie,&connected,&charging))goto failure;s->charging=connected && charging;}
 else {
  if(!s->io.pmic_read(s->io.cookie,0x10,&status))goto failure;
  s->charging=(status&2) && !(status&4) && (status&8) && (status&0x30) && !(status&0x40);
 }
 s->reason=I9100_POWER_OK;return 0;
stop:
 if(s->reason!=I9100_POWER_FULL)s->recharge_low_count=0;
 if(!i9100_power_stop(s)){stop_failed=1;goto failure;}return 0;
failure:
 s->recharge_low_count=0;
 if(!stop_failed)(void)i9100_power_stop(s);
 s->valid=0;s->errors++;s->reason=I9100_POWER_IO;return s->reason;
#endif
}
