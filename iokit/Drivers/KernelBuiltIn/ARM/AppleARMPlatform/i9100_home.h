#ifndef I9100_HOME_H
#define I9100_HOME_H
#include <stdint.h>

/* Samsung U1: GPIO2 at 0x11000000, GPX3(5), active low. Preserve GPX3(4)
 * SD card detect and every other mux/pull field during setup and teardown. */
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
/* SC-03E (Midas/M3): Home (GPIO_OK_KEY) = GPX0(1) @0x11000C00 bit 1, active low;
 * Power (GPIO_nPOWER) = GPX2(7) @0x11000C40 bit 7, active low (same as I9100). */
#define I9100_HOME_CON 0xc00U
#define I9100_HOME_DAT 0xc04U
#define I9100_HOME_PULL 0xc08U
#define I9100_POWER_CON 0xc40U
#define I9100_POWER_DAT 0xc44U
#define I9100_POWER_PULL 0xc48U
/* SC-03E Volume Up = GPX2(2) @0x11000C40 bit 2, active low;
 * Volume Down = GPX3(3) @0x11000C60 bit 3, active low (verified from stock kernel). */
#define SC03E_VOLUP_CON 0xc40U
#define SC03E_VOLUP_DAT 0xc44U
#define SC03E_VOLUP_PULL 0xc48U
#define SC03E_VOLDN_CON 0xc60U
#define SC03E_VOLDN_DAT 0xc64U
#define SC03E_VOLDN_PULL 0xc68U
static inline uint32_t sc03e_volup_input_con(uint32_t con){return con&~(15U<<8);}
static inline uint32_t sc03e_volup_input_pull(uint32_t pull){return (pull&~(3U<<4))|(3U<<4);}
static inline unsigned sc03e_volup_down(uint32_t dat){return (dat&(1U<<2))?0U:1U;}
static inline uint32_t sc03e_voldn_input_con(uint32_t con){return con&~(15U<<12);}
static inline uint32_t sc03e_voldn_input_pull(uint32_t pull){return (pull&~(3U<<6))|(3U<<6);}
static inline unsigned sc03e_voldn_down(uint32_t dat){return (dat&(1U<<3))?0U:1U;}
static inline uint32_t i9100_power_key_input_con(uint32_t con){return con&~(15U<<28);}
static inline uint32_t i9100_power_key_input_pull(uint32_t pull){return (pull&~(3U<<14))|(3U<<14);}
static inline uint32_t i9100_power_key_restore_con(uint32_t con,uint32_t saved){return (con&~(15U<<28))|(saved&(15U<<28));}
static inline uint32_t i9100_power_key_restore_pull(uint32_t pull,uint32_t saved){return (pull&~(3U<<14))|(saved&(3U<<14));}
static inline unsigned i9100_power_key_down(uint32_t dat){return (dat&(1U<<7))?0U:1U;}
static inline uint32_t i9100_home_input_con(uint32_t con) {return con&~(15U<<4);}
static inline uint32_t i9100_home_input_pull(uint32_t pull) {return (pull&~(3U<<2))|(3U<<2);}
static inline uint32_t i9100_home_restore_con(uint32_t con,uint32_t saved)
{return (con&~(15U<<4))|(saved&(15U<<4));}
static inline uint32_t i9100_home_restore_pull(uint32_t pull,uint32_t saved)
{return (pull&~(3U<<2))|(saved&(3U<<2));}
static inline unsigned i9100_home_down(uint32_t dat) {return (dat&(1U<<1))?0U:1U;}
#else
#define I9100_HOME_CON 0xc60U
#define I9100_HOME_DAT 0xc64U
#define I9100_HOME_PULL 0xc68U
#define I9100_POWER_CON 0xc40U
#define I9100_POWER_DAT 0xc44U
#define I9100_POWER_PULL 0xc48U
/* SC-03E Volume Up = GPX2(2) @0x11000C40 bit 2, active low;
 * Volume Down = GPX3(3) @0x11000C60 bit 3, active low (verified from stock kernel). */
#define SC03E_VOLUP_CON 0xc40U
#define SC03E_VOLUP_DAT 0xc44U
#define SC03E_VOLUP_PULL 0xc48U
#define SC03E_VOLDN_CON 0xc60U
#define SC03E_VOLDN_DAT 0xc64U
#define SC03E_VOLDN_PULL 0xc68U
static inline uint32_t sc03e_volup_input_con(uint32_t con){return con&~(15U<<8);}
static inline uint32_t sc03e_volup_input_pull(uint32_t pull){return (pull&~(3U<<4))|(3U<<4);}
static inline unsigned sc03e_volup_down(uint32_t dat){return (dat&(1U<<2))?0U:1U;}
static inline uint32_t sc03e_voldn_input_con(uint32_t con){return con&~(15U<<12);}
static inline uint32_t sc03e_voldn_input_pull(uint32_t pull){return (pull&~(3U<<6))|(3U<<6);}
static inline unsigned sc03e_voldn_down(uint32_t dat){return (dat&(1U<<3))?0U:1U;}
static inline uint32_t i9100_power_key_input_con(uint32_t con){return con&~(15U<<28);}
static inline uint32_t i9100_power_key_input_pull(uint32_t pull){return (pull&~(3U<<14))|(3U<<14);}
static inline uint32_t i9100_power_key_restore_con(uint32_t con,uint32_t saved){return (con&~(15U<<28))|(saved&(15U<<28));}
static inline uint32_t i9100_power_key_restore_pull(uint32_t pull,uint32_t saved){return (pull&~(3U<<14))|(saved&(3U<<14));}
static inline unsigned i9100_power_key_down(uint32_t dat){return (dat&(1U<<7))?0U:1U;}
static inline uint32_t i9100_home_input_con(uint32_t con) {return con&~(15U<<20);}
static inline uint32_t i9100_home_input_pull(uint32_t pull) {return (pull&~(3U<<10))|(3U<<10);}
static inline uint32_t i9100_home_restore_con(uint32_t con,uint32_t saved)
{return (con&~(15U<<20))|(saved&(15U<<20));}
static inline uint32_t i9100_home_restore_pull(uint32_t pull,uint32_t saved)
{return (pull&~(3U<<10))|(saved&(3U<<10));}
static inline unsigned i9100_home_down(uint32_t dat) {return (dat&(1U<<5))?0U:1U;}
#endif

/* IOHIDFamily-503: 28-byte queue header + 24-byte Keyboard event (type 3).
 * The physical Home switch supplies Consumer Menu, page 0x0c / usage 0x40. */
struct I9100KeyboardEvent {
 uint32_t size,type,options;
 uint8_t depth,reserved[3];
 uint16_t usagePage,usage;
 uint32_t down;
};
struct __attribute__((packed)) I9100HomePacket {
 LeoHIDHeader header;
 I9100KeyboardEvent key;
};
typedef char I9100HomePacket52[sizeof(I9100HomePacket)==52?1:-1];
typedef char I9100HomeUsageOffset[__builtin_offsetof(I9100HomePacket,key.usagePage)==44?1:-1];
static inline bool i9100_key_packet(unsigned usage,unsigned down,uint64_t time,uint64_t sender,I9100HomePacket *p)
{
 if(!p || down>1 || !time || !sender || (usage!=0x30 && usage!=0x40 && usage!=0xe9 && usage!=0xea))return false;
 p->header.attributeLength=0;p->key.depth=0;
 p->key.reserved[0]=p->key.reserved[1]=p->key.reserved[2]=0;
 p->header.timeStamp=time;p->header.senderID=sender;p->header.eventCount=1;
 p->header.options=1;p->key.size=24;p->key.type=3;p->key.options=1;
 p->key.usagePage=12;p->key.usage=(uint16_t)usage;p->key.down=down;
 return true;
}
static inline bool i9100_home_packet(unsigned down,uint64_t time,uint64_t sender,I9100HomePacket *p)
{return i9100_key_packet(0x40,down,time,sender,p);}
struct I9100HomeEdge { uint64_t timestamp; unsigned down; };
struct I9100HomeState {
 unsigned initialized,armed,stable,candidate,head,count,overflows;
 uint64_t candidateSince;
 I9100HomeEdge edges[16];
};
static inline void i9100_home_reset(I9100HomeState *s)
{
 s->initialized=s->armed=s->stable=s->candidate=s->head=s->count=s->overflows=0;
 s->candidateSince=0;
}
static inline void i9100_home_sample_period(I9100HomeState *s,unsigned down,uint64_t now,uint64_t debounce)
{
 if(down>1 || !now)return;
 if(!s->initialized){s->initialized=1;s->stable=s->candidate=down;s->candidateSince=now;s->armed=!down;return;}
 if(down!=s->candidate){s->candidate=down;s->candidateSince=now;return;}
 if(now-s->candidateSince<debounce)return;
 if(!s->armed){if(!down){s->stable=0;s->armed=1;}return;}
 if(s->stable==down)return;
 if(s->count==16){if(s->overflows!=UINT32_MAX)s->overflows++;return;}
 unsigned tail=(s->head+s->count)&15U;
 s->edges[tail].timestamp=s->candidateSince;s->edges[tail].down=down;
 s->count++;s->stable=down;
}
static inline void i9100_home_sample(I9100HomeState *s,unsigned down,uint64_t now)
{i9100_home_sample_period(s,down,now,20000000ULL);}
#endif
