#ifndef IOS7_LEO_TOUCH_WIRE_H
#define IOS7_LEO_TOUCH_WIRE_H
#include <stdint.h>
/* The original iOS7 ARM32 IOHIDEventCreateWithBytes contract: 28-byte
 * queue header followed by an 88-byte hand and an 88-byte finger. */
struct __attribute__((packed)) LeoHIDHeader {
 uint64_t timeStamp,senderID;
 uint32_t options,attributeLength,eventCount;
};
struct LeoHIDDigitizer {
 uint32_t size,type,options;
 uint8_t depth,reserved[3];
 int32_t x,y,z;
 uint32_t index,transducerType,identity,eventMask,childEventMask,buttons;
 int32_t pressure,auxiliaryPressure,twist;
 uint32_t orientationType;
 int32_t quality,density,irregularity,majorRadius,minorRadius;
};
struct __attribute__((packed)) LeoHIDPacket {
 LeoHIDHeader header;
 LeoHIDDigitizer hand,finger;
};
typedef char LeoHIDHeader28[(sizeof(LeoHIDHeader)==28)?1:-1];
typedef char LeoHIDDigitizer88[(sizeof(LeoHIDDigitizer)==88)?1:-1];
typedef char LeoHIDPacket204[(sizeof(LeoHIDPacket)==204)?1:-1];
typedef char LeoHIDCount24[(__builtin_offsetof(LeoHIDHeader,eventCount)==24)?1:-1];
/* Only validated real portrait reports may reach this serializer. The caller
 * suppresses idle-up reports and commits previousDown only after enqueue.
 * No guessed display UUID, client identity or gesture metadata is inserted. */
static bool leo_touch_make_hid_packet(uint32_t x,uint32_t y,uint32_t down,
 bool previousDown,uint64_t timestamp,uint64_t sender,LeoHIDPacket *packet)
{
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 if(!packet || x>=720U || y>=1280U || down>1U || !timestamp || !sender)return false;
#else
 if(!packet || x>=480U || y>=800U || down>1U || !timestamp || !sender)return false;
#endif
 if(!down && !previousDown)return false;
 uint32_t options=1U|16U|0x80000U|(down?0x30000U:0U);
 uint32_t mask=4U|(down!=(unsigned)previousDown?3U:0U);
 if(down && !previousDown)mask|=1U<<5;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 /* iOS 7 SpringBoard SBControlCenterSwipeGestureRecognizer enables
  * _UIScreenEdgePanRecognizer heuristics and extracts kIOHIDDigitizerEvent
  * bit 11 (0x800, FromEdgeTip) from hand.eventMask to qualify bottom/side
  * bezel gestures on the unlocked Home Screen and within apps. */
 static bool sc03e_edge_tip_active=false;
 if(down && !previousDown)
  sc03e_edge_tip_active=(y>=1244U)||(y<=24U)||(x<=24U)||(x>=696U);
 else if(!down)
  sc03e_edge_tip_active=false;
 if(down && sc03e_edge_tip_active)mask|=0x800U;
#endif
 LeoHIDPacket zero={};*packet=zero;
 packet->header.timeStamp=timestamp;packet->header.senderID=sender;
 packet->header.options=options|2U;packet->header.eventCount=2;
 /* Populate packed members directly: temporary struct copies make the old
  * ARM toolchain emit unresolved scoped memcpy symbols. Wire ABI is unchanged. */
 packet->hand.size=sizeof(LeoHIDDigitizer);packet->hand.type=11;
 packet->hand.options=options|2U;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 packet->hand.x=(int32_t)(x*65536U/719U);packet->hand.y=(int32_t)(y*65536U/1279U);
#else
 packet->hand.x=(int32_t)(x*65536U/479U);packet->hand.y=(int32_t)(y*65536U/799U);
#endif
 packet->hand.transducerType=3;packet->hand.eventMask=packet->hand.childEventMask=mask;
 packet->finger.size=sizeof(LeoHIDDigitizer);packet->finger.type=11;
 packet->finger.options=options;packet->finger.depth=1;
 packet->finger.x=packet->hand.x;packet->finger.y=packet->hand.y;
 packet->finger.index=1;packet->finger.identity=1;packet->finger.transducerType=2;
 packet->finger.eventMask=mask;
 packet->finger.pressure=down?65536:0;packet->finger.orientationType=2;
 packet->finger.quality=packet->finger.density=packet->finger.irregularity=65536;
 packet->finger.majorRadius=packet->finger.minorRadius=5*65536;
 return true;
}
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E) && defined(SC03E_MT_MAX_FINGERS)
struct __attribute__((packed)) LeoHIDPacketMT {
 LeoHIDHeader header;
 LeoHIDDigitizer hand;
 LeoHIDDigitizer fingers[SC03E_MT_MAX_FINGERS];
};
typedef char LeoHIDPacketMT556[(sizeof(LeoHIDPacketMT)==556)?1:-1];
static bool leo_touch_make_hid_packet_mt(const struct sc03e_touch_slot *slots,
 unsigned count,uint64_t timestamp,uint64_t sender,
 LeoHIDPacketMT *packet,uint32_t *outBytes)
{
 if(!packet || !outBytes || !slots || !count || count>SC03E_MT_MAX_FINGERS || !timestamp || !sender)
  return false;
 bool anyDown=false,anyPrevDown=false;
 unsigned primaryIdx=0;bool foundActive=false;
 for(unsigned i=0;i<count;i++){
  if(slots[i].x>=720U || slots[i].y>=1280U || slots[i].down>1U || slots[i].prev_down>1U)
   return false;
  if(slots[i].down){
   anyDown=true;
   if(!foundActive){primaryIdx=i;foundActive=true;}
  }
  if(slots[i].prev_down)anyPrevDown=true;
 }
 if(!anyDown && !anyPrevDown)return false;
 static bool sc03e_mt_edge_tip=false;
 if(count==1U && slots[0].down && !anyPrevDown){
  uint32_t ex=slots[0].x,ey=slots[0].y;
  sc03e_mt_edge_tip=(ey>=1244U)||(ey<=24U)||(ex<=24U)||(ex>=696U);
 }else if(!anyDown || count>1U){
  sc03e_mt_edge_tip=false;
 }
 LeoHIDPacketMT zero={};*packet=zero;
 uint32_t handOpts=1U|16U|0x80000U|(anyDown?0x30000U:0U);
 uint32_t childMask=0U;
 for(unsigned i=0;i<count;i++){
  uint32_t down=slots[i].down,prev=slots[i].prev_down;
  uint32_t fopts=1U|16U|0x80000U|(down?0x30000U:0U);
  uint32_t fmask=(down?4U:0U)|(down!=prev?3U:0U);
  if(down && !prev)fmask|=(1U<<5);
  if(!fmask)fmask=4U;
  if(count==1U && down && sc03e_mt_edge_tip)fmask|=0x800U;
  childMask|=fmask;
  LeoHIDDigitizer *f=&packet->fingers[i];
  f->size=sizeof(LeoHIDDigitizer);f->type=11;f->options=fopts;f->depth=1;
  f->x=(int32_t)((uint32_t)slots[i].x*65536U/719U);
  f->y=(int32_t)((uint32_t)slots[i].y*65536U/1279U);
  f->index=slots[i].id?slots[i].id:(i+1U);
  f->identity=f->index;
  f->transducerType=2;
  f->eventMask=fmask;
  f->pressure=down?65536:0;
  f->orientationType=2;
  f->quality=f->density=f->irregularity=65536;
  f->majorRadius=f->minorRadius=5*65536;
 }
 uint32_t handMask=4U|(anyDown!=anyPrevDown?3U:0U)|((anyDown && !anyPrevDown)?(1U<<5):0U)|childMask;
 if(anyDown && sc03e_mt_edge_tip)handMask|=0x800U;
 packet->header.timeStamp=timestamp;
 packet->header.senderID=sender;
 packet->header.options=handOpts|2U;
 packet->header.eventCount=1U+count;
 packet->hand.size=sizeof(LeoHIDDigitizer);
 packet->hand.type=11;
 packet->hand.options=handOpts|2U;
 packet->hand.x=packet->fingers[primaryIdx].x;
 packet->hand.y=packet->fingers[primaryIdx].y;
 packet->hand.transducerType=3;
 packet->hand.eventMask=handMask;
 packet->hand.childEventMask=childMask;
 *outBytes=(uint32_t)(sizeof(LeoHIDHeader)+(1U+count)*sizeof(LeoHIDDigitizer));
 return true;
}
#endif
#endif
