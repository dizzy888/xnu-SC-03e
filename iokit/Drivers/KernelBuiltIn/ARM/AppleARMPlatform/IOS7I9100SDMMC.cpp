/* SPDX-License-Identifier: GPL-2.0-only
 *
 * Samsung Galaxy S2 (GT-I9100) SDHCI MicroSD block storage device.
 * Exposes SD card as IOBlockStorageDevice so IOS7LeoHFSFile
 * can locate IOS7/ROOTFS.HFS via fat_locator.
 */

#if defined(BOARD_CONFIG_EXYNOS4210_I9100)

#include <IOKit/storage/IOBlockStorageDevice.h>
#include <IOKit/storage/IOStorage.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOCatalogue.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSUnserialize.h>
#include <kern/debug.h>
#include "i9100_sdmmc.h"
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
#include "sc03e_sdhci.h"
#endif
#include "IOS7LabStoragePersonalities.h"
#include "i9100_gpio2_shared.h"
#include "i9100_sd_por.h"

extern "C" {
#include <mach/mach_time.h>
extern int PE_parse_boot_argn(const char *,void *,int);
}

/* C ABI counters for the panel performance strip. Single writer under mutex;
 * 32-bit snapshots avoid torn 64-bit loads on this ARMv7 bring-up target. */
extern "C" {
volatile uint32_t i9100_perf_sd_kib, i9100_perf_sd_ms;
volatile uint32_t i9100_perf_sd_div, i9100_perf_sd_errors;
struct i9100_sd_por_diag i9100_sd_por_diag;
}

class IOS7I9100SDMMC : public IOBlockStorageDevice {
	OSDeclareDefaultStructors(IOS7I9100SDMMC)

	IOMemoryDescriptor *mmio;
	IOMemoryMap *map;
	volatile UInt8 *regs;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
	IOMemoryDescriptor *scMmio[3];
	IOMemoryMap *scMap[3];
	volatile UInt8 *scRegs[3];
	struct sc03e_sd_card scCard;
	static uint32_t scRead32(void *, unsigned, unsigned);
	static uint16_t scRead16(void *, unsigned);
	static void scWrite32(void *, unsigned, unsigned, uint32_t);
	static void scWrite16(void *, unsigned, uint16_t);
	static void scWrite8(void *, unsigned, uint8_t);
	static void scDelayUS(void *, unsigned);
#endif
	IOLock *mutex;
	struct i9100_sd_card card;
	UInt8 sectorBuf[512] __attribute__((aligned(4)));
	UInt8 *multiBuf;
	static const uint32_t kMultiMaxSectors = 64U;
	bool initialized;

	static uint32_t readMMIO32(void *, unsigned);
	static void readFIFO512(void *, uint8_t out[512]);
	static void writeMMIO32(void *, unsigned, uint32_t);
	static uint16_t readMMIO16(void *, unsigned);
	static void writeMMIO16(void *, unsigned, uint16_t);
	static uint8_t readMMIO8(void *, unsigned);
	static void writeMMIO8(void *, unsigned, uint8_t);
	static int delayUS(void *, uint32_t);
	static uint64_t nowNS(void *, int);

public:
	void resetCardState();
	void stopHostClockAndPower();
	int probeCardOnce(int *out_sdhc, uint32_t *out_ocr, uint64_t *out_sectors);

	virtual bool init(OSDictionary *properties = 0);
	virtual bool start(IOService *provider);
	virtual void free();
	virtual IOReturn doAsyncReadWrite(IOMemoryDescriptor *, UInt64, UInt64,
	                                  IOStorageAttributes *, IOStorageCompletion *);
	virtual IOReturn doEjectMedia() { return kIOReturnUnsupported; }
	virtual IOReturn doFormatMedia(UInt64) { return kIOReturnUnsupported; }
	virtual UInt32 doGetFormatCapacities(UInt64 *, UInt32) const { return 0; }
	virtual IOReturn doLockUnlockMedia(bool) { return kIOReturnUnsupported; }
	virtual IOReturn doSynchronizeCache() { return kIOReturnUnsupported; }
	virtual char *getVendorString();
	virtual char *getProductString();
	virtual char *getRevisionString();
	virtual char *getAdditionalDeviceInfoString();
	virtual IOReturn reportBlockSize(UInt64 *);
	virtual IOReturn reportMaxValidBlock(UInt64 *);
	virtual IOReturn reportEjectability(bool *);
	virtual IOReturn reportLockability(bool *);
	virtual IOReturn reportRemovability(bool *);
	virtual IOReturn reportMediaState(bool *, bool *);
	virtual IOReturn reportPollRequirements(bool *, bool *);
	virtual IOReturn reportWriteProtection(bool *);
	virtual IOReturn reportMaxReadTransfer(UInt64, UInt64 *);
};

OSDefineMetaClassAndStructors(IOS7I9100SDMMC, IOBlockStorageDevice)

uint32_t IOS7I9100SDMMC::readMMIO32(void *o, unsigned off)
{
	IOS7I9100SDMMC *s = (IOS7I9100SDMMC *)o;
	__asm__ __volatile__("dsb sy" ::: "memory");
	UInt32 v = *(volatile UInt32 *)(s->regs + off);
	__asm__ __volatile__("dsb sy" ::: "memory");
	return v;
}

void IOS7I9100SDMMC::readFIFO512(void *o, uint8_t out[512])
{
	IOS7I9100SDMMC *s = (IOS7I9100SDMMC *)o;
	volatile UInt32 *fifo = (volatile UInt32 *)(s->regs + 0x20U);
	__asm__ __volatile__("dsb sy" ::: "memory");
	if (((uintptr_t)out & 3U) == 0U) {
		uint32_t *dst = (uint32_t *)out;
		for (unsigned w = 0; w < 128U; w += 4U) {
			uint32_t w0 = *fifo;
			uint32_t w1 = *fifo;
			uint32_t w2 = *fifo;
			uint32_t w3 = *fifo;
			dst[w]     = w0;
			dst[w + 1] = w1;
			dst[w + 2] = w2;
			dst[w + 3] = w3;
		}
	} else {
		for (unsigned w = 0; w < 128U; w += 4U) {
			uint32_t w0 = *fifo;
			uint32_t w1 = *fifo;
			uint32_t w2 = *fifo;
			uint32_t w3 = *fifo;
			uint8_t *p = out + w * 4U;
			p[0]  = (uint8_t)w0;       p[1]  = (uint8_t)(w0 >> 8);
			p[2]  = (uint8_t)(w0 >> 16); p[3]  = (uint8_t)(w0 >> 24);
			p[4]  = (uint8_t)w1;       p[5]  = (uint8_t)(w1 >> 8);
			p[6]  = (uint8_t)(w1 >> 16); p[7]  = (uint8_t)(w1 >> 24);
			p[8]  = (uint8_t)w2;       p[9]  = (uint8_t)(w2 >> 8);
			p[10] = (uint8_t)(w2 >> 16); p[11] = (uint8_t)(w2 >> 24);
			p[12] = (uint8_t)w3;       p[13] = (uint8_t)(w3 >> 8);
			p[14] = (uint8_t)(w3 >> 16); p[15] = (uint8_t)(w3 >> 24);
		}
	}
	__asm__ __volatile__("dsb sy" ::: "memory");
}

void IOS7I9100SDMMC::writeMMIO32(void *o, unsigned off, uint32_t v)
{
	IOS7I9100SDMMC *s = (IOS7I9100SDMMC *)o;
	__asm__ __volatile__("dsb sy" ::: "memory");
	*(volatile UInt32 *)(s->regs + off) = v;
	__asm__ __volatile__("dsb sy" ::: "memory");
}

uint16_t IOS7I9100SDMMC::readMMIO16(void *o, unsigned off)
{
	IOS7I9100SDMMC *s = (IOS7I9100SDMMC *)o;
	__asm__ __volatile__("dsb sy" ::: "memory");
	UInt16 v = *(volatile UInt16 *)(s->regs + off);
	__asm__ __volatile__("dsb sy" ::: "memory");
	return v;
}

void IOS7I9100SDMMC::writeMMIO16(void *o, unsigned off, uint16_t v)
{
	IOS7I9100SDMMC *s = (IOS7I9100SDMMC *)o;
	__asm__ __volatile__("dsb sy" ::: "memory");
	*(volatile UInt16 *)(s->regs + off) = v;
	__asm__ __volatile__("dsb sy" ::: "memory");
}

uint8_t IOS7I9100SDMMC::readMMIO8(void *o, unsigned off)
{
	IOS7I9100SDMMC *s = (IOS7I9100SDMMC *)o;
	__asm__ __volatile__("dsb sy" ::: "memory");
	UInt8 v = *(volatile UInt8 *)(s->regs + off);
	__asm__ __volatile__("dsb sy" ::: "memory");
	return v;
}

void IOS7I9100SDMMC::writeMMIO8(void *o, unsigned off, uint8_t v)
{
	IOS7I9100SDMMC *s = (IOS7I9100SDMMC *)o;
	__asm__ __volatile__("dsb sy" ::: "memory");
	*(volatile UInt8 *)(s->regs + off) = v;
	__asm__ __volatile__("dsb sy" ::: "memory");
}

uint64_t IOS7I9100SDMMC::nowNS(void *, int)
{
	return mach_absolute_time();
}

int IOS7I9100SDMMC::delayUS(void *, uint32_t us)
{
	IODelay(us);
	return 1;
}

void IOS7I9100SDMMC::resetCardState()
{
	struct i9100_sd_io io = {
		this,
		readMMIO32, writeMMIO32,
		readMMIO16, writeMMIO16,
		readMMIO8,  writeMMIO8,
		delayUS, nowNS, 100000U
	};
	i9100_sd_init(&card, &io);
	card.read_fifo512 = readFIFO512;
}

void IOS7I9100SDMMC::stopHostClockAndPower()
{
	writeMMIO16(this, 0x2c, 0);
	writeMMIO8(this, 0x29, 0x00);
}

int IOS7I9100SDMMC::probeCardOnce(int *out_sdhc, uint32_t *out_ocr, uint64_t *out_sectors)
{
	int rc = i9100_sd_probe(&card);
	if (out_sdhc) *out_sdhc = card.sdhc;
	if (out_ocr) *out_ocr = card.ocr;
	if (out_sectors) *out_sectors = card.sectors;
	return rc;
}

#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
uint32_t IOS7I9100SDMMC::scRead32(void *o, unsigned area, unsigned off)
{
	IOS7I9100SDMMC *s = (IOS7I9100SDMMC *)o;
	OSSynchronizeIO();
	UInt32 v = *(volatile UInt32 *)(s->scRegs[area] + off);
	OSSynchronizeIO();
	return v;
}
uint16_t IOS7I9100SDMMC::scRead16(void *o, unsigned off)
{
	IOS7I9100SDMMC *s = (IOS7I9100SDMMC *)o;
	OSSynchronizeIO();
	UInt16 v = *(volatile UInt16 *)(s->scRegs[SC03E_SD_HOST] + off);
	OSSynchronizeIO();
	return v;
}
void IOS7I9100SDMMC::scWrite32(void *o, unsigned area, unsigned off, uint32_t v)
{
	IOS7I9100SDMMC *s = (IOS7I9100SDMMC *)o;
	*(volatile UInt32 *)(s->scRegs[area] + off) = v;
	OSSynchronizeIO();
}
void IOS7I9100SDMMC::scWrite16(void *o, unsigned off, uint16_t v)
{
	IOS7I9100SDMMC *s = (IOS7I9100SDMMC *)o;
	*(volatile UInt16 *)(s->scRegs[SC03E_SD_HOST] + off) = v;
	OSSynchronizeIO();
}
void IOS7I9100SDMMC::scWrite8(void *o, unsigned off, uint8_t v)
{
	IOS7I9100SDMMC *s = (IOS7I9100SDMMC *)o;
	*(volatile UInt8 *)(s->scRegs[SC03E_SD_HOST] + off) = v;
	OSSynchronizeIO();
}
void IOS7I9100SDMMC::scDelayUS(void *, unsigned us) { IODelay(us); }
#endif

bool IOS7I9100SDMMC::init(OSDictionary *p)
{
	mmio = 0; map = 0; regs = 0; mutex = 0; multiBuf = 0; initialized = false;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
	bzero(scMmio, sizeof(scMmio)); bzero(scMap, sizeof(scMap)); bzero(scRegs, sizeof(scRegs));
	bzero(&scCard, sizeof(scCard));
	struct sc03e_sd_io sio = {this, scRead32, scRead16, scWrite32, scWrite16, scWrite8, scDelayUS};
	scCard.io = sio;
#endif
	resetCardState();
	return IOBlockStorageDevice::init(p);
}

/* Only the known MAX8997 PMIC bus is accessed. Preserve the pin mux and
 * never send regulator register writes to devices discovered by scanning. */
class I9100SDPowerBus {
 volatile UInt32 *gpb;
 void low(unsigned pin) {
  gpb[1] &= ~(1U << pin);
  gpb[0] = (gpb[0] & ~(15U << (pin * 4))) | (1U << (pin * 4));
  OSSynchronizeIO();
 }
 void release(unsigned pin) {
  gpb[0] &= ~(15U << (pin * 4));
  OSSynchronizeIO();
 }
 bool clockHigh() {
  release(7);
  for (unsigned n = 0; n < 1000; n++) {
   if (gpb[1] & (1U << 7)) { IODelay(5); return true; }
   IODelay(1);
  }
  return false;
 }
 bool start() {
  release(6);
  if (!clockHigh()) return false;
  low(6); IODelay(5); low(7); IODelay(5);
  return true;
 }
 void stop() {
  low(7); low(6); IODelay(5);
  clockHigh(); release(6); IODelay(5);
 }
 bool send(UInt8 byte) {
  for (int i = 7; i >= 0; i--) {
   if (byte & (1U << i)) release(6); else low(6);
   IODelay(5);
   if (!clockHigh()) return false;
   low(7); IODelay(5);
  }
  release(6); IODelay(5);
  if (!clockHigh()) return false;
  bool ack = !(gpb[1] & (1U << 6));
  low(7); IODelay(5);
  return ack;
 }
public:
 I9100SDPowerBus(volatile UInt32 *bank) : gpb(bank) {}
 bool recoverBus() {
  release(6);
  for (unsigned n = 0; n < 9; n++) {
   low(7); IODelay(5);
   if (!clockHigh()) { stop(); return false; }
  }
  stop();
  return (gpb[1] & 0xc0U) == 0xc0U;
 }
 bool read(UInt8 reg, UInt8 *value) {
  if (!start() || !send(0xcc) || !send(reg) || !start() || !send(0xcd)) {
   stop(); return false;
  }
  UInt8 byte = 0;
  release(6);
  for (int i = 7; i >= 0; i--) {
   IODelay(5);
   if (!clockHigh()) { stop(); return false; }
   if (gpb[1] & (1U << 6)) byte |= (1U << i);
   low(7); IODelay(5);
  }
  /* NACK the single received byte. */
  release(6); IODelay(5);
  if (!clockHigh()) { stop(); return false; }
  low(7); stop(); *value = byte; return true;
 }
 bool write(UInt8 reg, UInt8 value) {
  bool ok = start() && send(0xcc) && send(reg) && send(value);
  stop(); return ok;
 }
};

/* >>> i9100_sd2_gpio2_setup extract begin >>> */
enum {I9100_GSH_PART_SD2_SETUP=2};
/* The three GPK2 RMWs run inside ONE common-gate window when the boot
 * opt-in is on. Boot-arg parse is strict: a missing or 0
 * i9100gpio2shared keeps the legacy unguarded sequence (a +1 enter -
 * no common IOLock is ever allocated), 1 opts in, ANY other value is
 * ARGUMENT with zero MMIO - a typo can never silently pick a mode.
 * The prepare result is propagated, never discarded: BUSY/STATE/
 * FAILED return directly so an explicit enable on an already-pinned
 * LEGACY_OFF gate fails instead of leaking pads through the
 * unguarded path. ON turns any gate rejection into a real failure
 * with zero pad writes - never an unguarded fallback. */
static int i9100_sd2_gpio2_setup(volatile UInt32 *gpio)
{
 struct i9100_gpio2_shared_ticket ticket;
 int enable=0,rc;
 unsigned value=0;
 memset(&ticket,0,sizeof(ticket));
 if(PE_parse_boot_argn("i9100gpio2shared",&value,sizeof(value))){
  if(value==1U)enable=1;
  else if(value)return I9100_GSH_ARGUMENT;
 }
 rc=i9100_gpio2_shared_prepare(enable);
 if(rc<0)return rc;
 rc=i9100_gpio2_shared_enter(&ticket,I9100_GSH_MODE_SD_ONLY,
                             I9100_GSH_PART_SD2_SETUP);
 if(rc<0)return rc;
 gpio[0x80/4]=(gpio[0x80/4]&~0x0ffff0ffU)|0x02222022U;
 /* Linux Exynos4 routing: no pull on CLK/CMD, pull-up on DAT[0..3]. */
 gpio[0x88/4]=(gpio[0x88/4]&~0x3fcfU)|0x3fc0U;
 gpio[0x8c/4]=(gpio[0x8c/4]&~0x3fcfU)|0x3fcfU;
 OSSynchronizeIO();
 if(rc>0)return 0;
 return i9100_gpio2_shared_leave(&ticket);
}
/* <<< i9100_sd2_gpio2_setup extract end <<< */

/* Anti-back-powering drain on SD2 pins GPK2[0,1,3,4,5,6] ONLY inside the
 * same common-gate contract as i9100_sd2_gpio2_setup. GPK2[2] (ALS SDA)
 * and GPK2[7] are never touched. */
static int i9100_sd2_gpio2_drain_low(
	volatile UInt32 *gpio,
	uint32_t *saved_con, uint32_t *saved_dat, uint32_t *saved_pud,
	uint32_t *drained_con, uint32_t *drained_dat, uint32_t *drained_pud)
{
	struct i9100_gpio2_shared_ticket ticket;
	int enable = 0, rc;
	unsigned value = 0;
	memset(&ticket, 0, sizeof(ticket));
	if (PE_parse_boot_argn("i9100gpio2shared", &value, sizeof(value))) {
		if (value == 1U) enable = 1;
		else if (value) return I9100_GSH_ARGUMENT;
	}
	rc = i9100_gpio2_shared_prepare(enable);
	if (rc < 0) return rc;
	rc = i9100_gpio2_shared_enter(&ticket, I9100_GSH_MODE_SD_ONLY,
	                              I9100_GSH_PART_SD2_SETUP);
	if (rc < 0) return rc;
	i9100_sd_gpk2_drain_apply((volatile uint32_t *)gpio,
	                          saved_con, saved_dat, saved_pud,
	                          drained_con, drained_dat, drained_pud);
	OSSynchronizeIO();
	if (rc > 0) return 0;
	return i9100_gpio2_shared_leave(&ticket);
}

struct I9100SDPORCtx {
	IOS7I9100SDMMC *self;
	volatile UInt32 *gpio;
	IOMemoryDescriptor *gpbDesc;
	IOMemoryMap *gpbMap;
	volatile UInt32 *gpb;
	UInt32 gpbCon, gpbDat, gpbPud;
};

static void porStopHost(void *v)
{
	I9100SDPORCtx *c = (I9100SDPORCtx *)v;
	c->self->stopHostClockAndPower();
}

static int porDrainGPK2(
	void *v,
	uint32_t *sc, uint32_t *sd, uint32_t *sp,
	uint32_t *dc, uint32_t *dd, uint32_t *dp)
{
	I9100SDPORCtx *c = (I9100SDPORCtx *)v;
	return i9100_sd2_gpio2_drain_low(c->gpio, sc, sd, sp, dc, dd, dp);
}

static int porRestoreGPK2(void *v, uint32_t *rc_con, uint32_t *rc_dat, uint32_t *rc_pud)
{
	I9100SDPORCtx *c = (I9100SDPORCtx *)v;
	int rc = i9100_sd2_gpio2_setup(c->gpio);
	if (rc_con) *rc_con = (uint32_t)c->gpio[0x80 / 4];
	if (rc_dat) *rc_dat = (uint32_t)c->gpio[0x84 / 4];
	if (rc_pud) *rc_pud = (uint32_t)c->gpio[0x88 / 4];
	return rc;
}

static int porPmicBegin(void *v)
{
	I9100SDPORCtx *c = (I9100SDPORCtx *)v;
	c->gpbDesc = IOMemoryDescriptor::withPhysicalAddress(0x11400000U, 0x1000, kIODirectionInOut);
	if (!c->gpbDesc) return -1;
	c->gpbMap = c->gpbDesc->map(kIOMapInhibitCache);
	if (!c->gpbMap || !c->gpbMap->getAddress()) {
		if (c->gpbMap) { c->gpbMap->release(); c->gpbMap = 0; }
		c->gpbDesc->release(); c->gpbDesc = 0;
		return -1;
	}
	c->gpb = (volatile UInt32 *)(c->gpbMap->getAddress() + 0x40U);
	c->gpbCon = c->gpb[0];
	c->gpbDat = c->gpb[1];
	c->gpbPud = c->gpb[2];
	c->gpb[2] = (c->gpbPud & ~0xf000U) | 0xf000U;
	I9100SDPowerBus bus(c->gpb);
	if (!bus.recoverBus()) {
		c->gpb[1] = (c->gpb[1] & ~0xc0U) | (c->gpbDat & 0xc0U);
		c->gpb[2] = (c->gpb[2] & ~0xf000U) | (c->gpbPud & 0xf000U);
		c->gpb[0] = (c->gpb[0] & ~0xff000000U) | (c->gpbCon & 0xff000000U);
		OSSynchronizeIO();
		c->gpbMap->release(); c->gpbMap = 0;
		c->gpbDesc->release(); c->gpbDesc = 0;
		c->gpb = 0;
		return -1;
	}
	return 0;
}

static int porPmicRead(void *v, uint8_t reg, uint8_t *val)
{
	I9100SDPORCtx *c = (I9100SDPORCtx *)v;
	I9100SDPowerBus bus(c->gpb);
	UInt8 tmp = 0;
	if (!bus.read(reg, &tmp)) return -1;
	*val = tmp;
	return 0;
}

static int porPmicWrite(void *v, uint8_t reg, uint8_t val)
{
	I9100SDPORCtx *c = (I9100SDPORCtx *)v;
	I9100SDPowerBus bus(c->gpb);
	return bus.write(reg, val) ? 0 : -1;
}

static void porPmicEnd(void *v)
{
	I9100SDPORCtx *c = (I9100SDPORCtx *)v;
	if (c->gpb) {
		c->gpb[1] = (c->gpb[1] & ~0xc0U) | (c->gpbDat & 0xc0U);
		c->gpb[2] = (c->gpb[2] & ~0xf000U) | (c->gpbPud & 0xf000U);
		c->gpb[0] = (c->gpb[0] & ~0xff000000U) | (c->gpbCon & 0xff000000U);
		OSSynchronizeIO();
		c->gpb = 0;
	}
	if (c->gpbMap) { c->gpbMap->release(); c->gpbMap = 0; }
	if (c->gpbDesc) { c->gpbDesc->release(); c->gpbDesc = 0; }
}

static void porDelayUS(void *, uint32_t us) { IODelay(us); }
static void porResetCard(void *v) { ((I9100SDPORCtx *)v)->self->resetCardState(); }
static int porProbeCard(void *v, int *sdhc, uint32_t *ocr, uint64_t *sec)
{
	return ((I9100SDPORCtx *)v)->self->probeCardOnce(sdhc, ocr, sec);
}
static int porCardAbsent(void *v)
{
	I9100SDPORCtx *c = (I9100SDPORCtx *)v;
	/* GT-I9100 GPX3[4] (0x11000000 + 0xc64 bit 4): active-low T_FLASH_DETECT (0=present, 1=empty). */
	return ((c->gpio[0xc64 / 4] >> 4) & 1U) ? 1 : 0;
}

bool IOS7I9100SDMMC::start(IOService *provider)
{
 if (!IOBlockStorageDevice::start(provider)) return false;
 mutex = IOLockAlloc();
 if (!mutex) return false;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
 /* SC-03E uses external CMU clock division (xusbxti 24 MHz -> DIV_FSYS2)
  * and host divider bypass (CLKCON=5), proven on real SC-03E silicon. */
 const UInt32 scBases[3] = {0x12530000U, 0x1003c000U, 0x11000000U};
 for (unsigned i = 0; i < 3; i++) {
  scMmio[i] = IOMemoryDescriptor::withPhysicalAddress(scBases[i], 0x1000, kIODirectionInOut);
  if (!scMmio[i]) return false;
  scMap[i] = scMmio[i]->map(kIOMapInhibitCache);
  if (!scMap[i] || !scMap[i]->getAddress()) return false;
  scRegs[i] = (volatile UInt8 *)scMap[i]->getAddress();
 }
 int scrc = sc03e_sd_probe(&scCard);
 if (scrc != SC03E_SD_OK) {
  IOLog("sc03e SD: probe failed rc=%d stage=%s cmd=%u sts=%04x err=%04x resp=%08x\n",
        scrc, scCard.stage ? scCard.stage : "?", scCard.last_command,
        scCard.status, scCard.error, scCard.response);
  return false;
 }
 card.ready = 1;
 card.sdhc = 1;
 card.ocr = scCard.ocr;
 card.sectors = scCard.sectors;
 card.bus_width = 1;
 card.clock_div = 1;
 initialized = true;
 multiBuf = (UInt8 *)IOMalloc(kMultiMaxSectors * 512U);
 i9100_perf_sd_div = 1;
 IOLog("sc03e SD: ready, sectors=%llu capacity=%llu MB RCA=%08x OCR=%08x multi_buf=%u\n",
       (unsigned long long)scCard.sectors, (unsigned long long)(scCard.sectors / 2048ULL),
       scCard.rca, scCard.ocr, multiBuf ? kMultiMaxSectors : 1U);
 OSObject *scDec = OSUnserializeXML(ios7labStoragePersonalities);
 OSArray *scDrivers = OSDynamicCast(OSArray, scDec);
 bool scAdded = scDrivers && gIOCatalogue->addDrivers(scDrivers, false);
 if (scDec) scDec->release();
 return scAdded;
#endif
 mmio = IOMemoryDescriptor::withPhysicalAddress(I9100_SDMMC_PA, I9100_SDMMC_SZ, kIODirectionInOut);
 if (!mmio) return false;
 map = mmio->map(kIOMapInhibitCache);
 if (!map || !map->getAddress()) return false;
 regs = (volatile UInt8 *)map->getAddress();
 IOMemoryDescriptor *cmuDesc = IOMemoryDescriptor::withPhysicalAddress(0x10030000U, 0x10000, kIODirectionInOut);
 if (!cmuDesc) return false;
 IOMemoryMap *cmuMap = cmuDesc->map(kIOMapInhibitCache);
 bool clockOK = false;
 if (cmuMap && cmuMap->getAddress()) {
  volatile UInt32 *cmu = (volatile UInt32 *)cmuMap->getAddress();
  cmu[0xc940 / 4] |= (1U << 7); /* CLK_GATE_IP_FSYS: HSMMC2 */
  OSSynchronizeIO();
  /* Enable the register bus before accessing HSMMC, then stop SDCLK. */
  writeMMIO16(this, 0x2c, 0);
  cmu[0xc240 / 4] = (cmu[0xc240 / 4] & ~(15U << 8)) | (6U << 8); /* MPLL */
  /* MMC2 ratio is 4 bits; pre-ratio is 8 bits, not 4.
   * MPLL/(7+1)/(1+1) ~= 50MHz, then SDHCI /256 ~= 200kHz. */
  cmu[0xc548 / 4] = (cmu[0xc548 / 4] & ~0xff0fU) | 0x0107U;
  OSSynchronizeIO();
  for (unsigned n = 0; n < 10000; n++) {
   if (!(cmu[0xc648 / 4] & 0x101U)) { clockOK = true; break; }
   IODelay(1);
  }
  cmu[0xc340 / 4] |= (1U << 8); /* CLK_SRC_MASK_FSYS: sclk_mmc2 */
  OSSynchronizeIO();
  IOLog("i9100 SD: CMU src=%08x div=%08x mask=%08x stable=%u\n",
        (unsigned)cmu[0xc240 / 4], (unsigned)cmu[0xc548 / 4],
        (unsigned)cmu[0xc340 / 4], (unsigned)clockOK);
 }
 if (cmuMap) cmuMap->release();
 cmuDesc->release();
 if (!clockOK) return false;

 IOMemoryDescriptor *gpioDesc = IOMemoryDescriptor::withPhysicalAddress(0x11000000U, 0x1000, kIODirectionInOut);
 if (!gpioDesc) return false;
 IOMemoryMap *gpioMap = gpioDesc->map(kIOMapInhibitCache);
 bool pinsOK = gpioMap && gpioMap->getAddress();
 int rc = I9100_SD_NODEV;
 unsigned cardDetect = 0;
 if (pinsOK) {
  volatile UInt32 *gpio = (volatile UInt32 *)gpioMap->getAddress();
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
  /* SC-03E (Exynos 4412): S-Boot already powers T-Flash 2.8V via MAX77686 LDO21;
   * NEVER bitbang MAX8997 LDO17 on GPB[6:7]! Configure GPK2 + GPX3[4] CD and probe directly. */
  cardDetect = (unsigned)((gpio[0xc64 / 4] >> 4) & 1U);
  gpio[0xc60 / 4] &= ~(0xFU << 16);
  gpio[0xc68 / 4] &= ~(0x3U << 8);
  OSSynchronizeIO();
  if (cardDetect) {
   IOLog("sc03e SD: card absent (GPX3.4=1)\n");
   rc = I9100_SD_NODEV;
  } else if (i9100_sd2_gpio2_setup(gpio) == 0) {
   int sdhc = 0; uint32_t ocr = 0; uint64_t sec = 0;
   resetCardState();
   rc = probeCardOnce(&sdhc, &ocr, &sec);
   IOLog("sc03e SD: direct probe rc=%d sdhc=%d ocr=%08x sec=%llu cid=%08x.%08x.%08x.%08x\n",
         rc, sdhc, ocr, (unsigned long long)sec,
         card.cid[3], card.cid[2], card.cid[1], card.cid[0]);
  }
#else
  memset(&i9100_sd_por_diag, 0, sizeof(i9100_sd_por_diag));
  I9100SDPORCtx porCtx;
  memset(&porCtx, 0, sizeof(porCtx));
  porCtx.self = this;
  porCtx.gpio = gpio;
  struct i9100_sd_por_ops porOps = {
   &porCtx,
   porStopHost,
   porDrainGPK2,
   porRestoreGPK2,
   porPmicBegin,
   porPmicRead,
   porPmicWrite,
   porPmicEnd,
   porDelayUS,
   porResetCard,
   porProbeCard,
   porCardAbsent
  };
  rc = i9100_sd_por_probe_with_retry(&porOps, &i9100_sd_por_diag);
  cardDetect = (unsigned)((gpio[0xc64 / 4] >> 4) & 1U);
  IOLog("i9100 SD: POR runs=%u ok=%u delay=%uus LDO17 before=%02x off=%02x on=%02x verified=%u retry=%u\n",
        i9100_sd_por_diag.por_runs, i9100_sd_por_diag.por_ok_runs,
        i9100_sd_por_diag.last_off_delay_us,
        i9100_sd_por_diag.ldo17_before, i9100_sd_por_diag.ldo17_off,
        i9100_sd_por_diag.ldo17_on, i9100_sd_por_diag.ldo17_verified,
        i9100_sd_por_diag.deep_retry_triggered);
  IOLog("i9100 SD: GPK2 saved=%08x/%08x/%08x drained=%08x/%08x/%08x restored=%08x/%08x/%08x drv=%08x card-detect=%u\n",
        i9100_sd_por_diag.gpk2_saved_con, i9100_sd_por_diag.gpk2_saved_dat, i9100_sd_por_diag.gpk2_saved_pud,
        i9100_sd_por_diag.gpk2_drained_con, i9100_sd_por_diag.gpk2_drained_dat, i9100_sd_por_diag.gpk2_drained_pud,
        i9100_sd_por_diag.gpk2_restored_con, i9100_sd_por_diag.gpk2_restored_dat, i9100_sd_por_diag.gpk2_restored_pud,
        (unsigned)gpio[0x8c / 4], cardDetect);
  IOLog("i9100 SD: probe p1(rc=%d sdhc=%u ocr=%08x sec=%llu) p2(rc=%d sdhc=%u ocr=%08x sec=%llu) cid=%08x.%08x.%08x.%08x\n",
        i9100_sd_por_diag.pass1_rc, i9100_sd_por_diag.pass1_sdhc, i9100_sd_por_diag.pass1_ocr,
        ((unsigned long long)i9100_sd_por_diag.pass1_sectors_hi << 32) | i9100_sd_por_diag.pass1_sectors_lo,
        i9100_sd_por_diag.pass2_rc, i9100_sd_por_diag.pass2_sdhc, i9100_sd_por_diag.pass2_ocr,
        ((unsigned long long)i9100_sd_por_diag.pass2_sectors_hi << 32) | i9100_sd_por_diag.pass2_sectors_lo,
        card.cid[3], card.cid[2], card.cid[1], card.cid[0]);
#endif
 }
 if (gpioMap) gpioMap->release();
 gpioDesc->release();
 if (!pinsOK) return false;

 if (rc != I9100_SD_OK) {
  IOLog("i9100 SD: probe failed rc=%d int=%08x state=%08x\n", rc,
        (unsigned)readMMIO32(this, 0x30), (unsigned)readMMIO32(this, 0x24));
  return false;
 }
 initialized = true;
 multiBuf = (UInt8 *)IOMalloc(kMultiMaxSectors * 512U);
 i9100_perf_sd_div = card.clock_div;
 IOLog("i9100 SD: ready, sectors=%llu capacity=%llu MB width=%u-bit divider=%u fallbacks=%u multi_buf=%u\n",
       (unsigned long long)card.sectors, (unsigned long long)(card.sectors / 2048ULL),
       card.bus_width, card.clock_div, card.speed_fallbacks, multiBuf ? kMultiMaxSectors : 1U);
 OSObject *dec = OSUnserializeXML(ios7labStoragePersonalities);
 OSArray *drivers = OSDynamicCast(OSArray, dec);
 bool added = drivers && gIOCatalogue->addDrivers(drivers, false);
 if (dec) dec->release();
 return added;
}

void IOS7I9100SDMMC::free()
{
	if (multiBuf) IOFree(multiBuf, kMultiMaxSectors * 512U);
	if (mutex) IOLockFree(mutex);
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
	for (unsigned i = 0; i < 3; i++) {
		if (scMap[i]) scMap[i]->release();
		if (scMmio[i]) scMmio[i]->release();
	}
#endif
	if (map) map->release();
	if (mmio) mmio->release();
	IOBlockStorageDevice::free();
}

char *IOS7I9100SDMMC::getVendorString() { static char t[] = "Samsung"; return t; }
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
char *IOS7I9100SDMMC::getProductString() { static char t[] = "SC-03E SDHCI MicroSD"; return t; }
char *IOS7I9100SDMMC::getRevisionString() { static char t[] = "PIO RO"; return t; }
char *IOS7I9100SDMMC::getAdditionalDeviceInfoString() { static char t[] = "Exynos 4412 SDHCI2"; return t; }
#else
char *IOS7I9100SDMMC::getProductString() { static char t[] = "i9100 SDHCI MicroSD"; return t; }
char *IOS7I9100SDMMC::getRevisionString() { static char t[] = "PIO"; return t; }
char *IOS7I9100SDMMC::getAdditionalDeviceInfoString() { static char t[] = "Exynos 4210 SDHCI2"; return t; }
#endif

IOReturn IOS7I9100SDMMC::reportBlockSize(UInt64 *v)
{
	if (!v) return kIOReturnBadArgument;
	*v = 512;
	return kIOReturnSuccess;
}

IOReturn IOS7I9100SDMMC::reportMaxValidBlock(UInt64 *v)
{
	if (!v || !initialized) return kIOReturnNotReady;
	*v = card.sectors - 1;
	return kIOReturnSuccess;
}

IOReturn IOS7I9100SDMMC::reportEjectability(bool *v)
{
	if (!v) return kIOReturnBadArgument;
	*v = false;
	return kIOReturnSuccess;
}

IOReturn IOS7I9100SDMMC::reportLockability(bool *v)
{
	if (!v) return kIOReturnBadArgument;
	*v = false;
	return kIOReturnSuccess;
}

IOReturn IOS7I9100SDMMC::reportRemovability(bool *v)
{
	if (!v) return kIOReturnBadArgument;
	*v = false;
	return kIOReturnSuccess;
}

IOReturn IOS7I9100SDMMC::reportMediaState(bool *p, bool *c)
{
	if (!p || !c) return kIOReturnBadArgument;
	IOLockLock(mutex);
	*p = initialized && card.ready;
	*c = false;
	IOLockUnlock(mutex);
	return kIOReturnSuccess;
}

IOReturn IOS7I9100SDMMC::reportPollRequirements(bool *r, bool *e)
{
	if (!r || !e) return kIOReturnBadArgument;
	*r = false;
	*e = false;
	return kIOReturnSuccess;
}

IOReturn IOS7I9100SDMMC::reportWriteProtection(bool *v)
{
	if (!v) return kIOReturnBadArgument;
	*v = true; /* Read-only base media; COW handles volatile writes in RAM */
	return kIOReturnSuccess;
}

IOReturn IOS7I9100SDMMC::reportMaxReadTransfer(UInt64 blockSize, UInt64 *max)
{
	(void)blockSize;
	if (!max) return kIOReturnBadArgument;
	*max = (UInt64)kMultiMaxSectors * 512ULL;
	return kIOReturnSuccess;
}

IOReturn IOS7I9100SDMMC::doAsyncReadWrite(IOMemoryDescriptor *buffer, UInt64 block, UInt64 count,
                                         IOStorageAttributes *attributes, IOStorageCompletion *completion)
{
 if (!buffer || !completion || !completion->action || !initialized ||
     !count || block >= card.sectors || count > card.sectors - block ||
     count > UINT64_MAX / 512U || count * 512U != buffer->getLength())
  return kIOReturnBadArgument;
 if (buffer->getDirection() != kIODirectionIn) return kIOReturnNotWritable;
 if (attributes && (attributes->options || attributes->reserved0032 || attributes->reserved0064))
  return kIOReturnUnsupported;
 IOStorageCompletion saved = *completion;
 UInt64 completed = 0;
 IOReturn result = kIOReturnSuccess;
 IOLockLock(mutex);
 uint64_t readStart = mach_absolute_time();
 uint32_t maxChunk = multiBuf ? kMultiMaxSectors : 1U;
 UInt64 curBlock = block, rem = count;
 while (rem > 0) {
  uint32_t chunk = (rem > maxChunk) ? maxChunk : (uint32_t)rem;
  UInt8 *dst = (chunk > 1U) ? multiBuf : sectorBuf;
  uint32_t chunkBytes = chunk * 512U;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
  int sdrc = sc03e_sd_read(&scCard, curBlock, dst, chunk);
  if (sdrc != SC03E_SD_OK) {
   result = kIOReturnIOError; break;
  }
#else
  int sdrc = (chunk > 1U)
      ? i9100_sd_read_multi(&card, curBlock, dst, chunk)
      : i9100_sd_read512(&card, curBlock, dst);
  if (sdrc != I9100_SD_OK) {
   result = kIOReturnIOError; break;
  }
#endif
  if (buffer->writeBytes(completed, dst, chunkBytes) != chunkBytes) {
   result = kIOReturnUnderrun; break;
  }
  completed += chunkBytes;
  curBlock += chunk;
  rem -= chunk;
 }
 /* Include buffer delivery in elapsed read-path time, exclude lock wait. */
 static uint64_t totalReadBytes, totalReadNS;
 totalReadBytes += completed;
 totalReadNS += mach_absolute_time() - readStart;
 i9100_perf_sd_kib = (uint32_t)(totalReadBytes / 1024ULL);
 i9100_perf_sd_ms = (uint32_t)(totalReadNS / 1000000ULL);
 i9100_perf_sd_div = card.clock_div;
 if (result != kIOReturnSuccess) i9100_perf_sd_errors++;
 IOLockUnlock(mutex);

	/* Heartbeat every 4096th read block */
	static unsigned long i9100_sdrw_n;
	if (((++i9100_sdrw_n) & 0xFFFUL) == 1UL) {
		IOLog("i9100 SDRW: blk=%llu n=%llu done=%llu (rd#%lu)\n",
		      (unsigned long long)block, (unsigned long long)count,
		      (unsigned long long)completed, i9100_sdrw_n);
        IOLog("i9100 SDPERF: KiB=%u ms=%u div=%u errors=%u\n",
              i9100_perf_sd_kib, i9100_perf_sd_ms,
              i9100_perf_sd_div, i9100_perf_sd_errors);
	}

	IOStorage::complete(&saved, result, completed);
	return kIOReturnSuccess;
}

void ios7i9100_register_sd(IOService *platform)
{
	IOS7I9100SDMMC *device = new IOS7I9100SDMMC;
	if (!device) {
		panic("i9100 SDMMC: mandatory object allocation failed");
		return;
	}
	bool attached = false, success = false;
	if (device->init())
		attached = device->attach(platform);
	if (attached && device->start(platform)) {
		device->registerService();
		success = true;
	}
	if (!success)
		IOLog("i9100 SDMMC: object init/attach/map/start failed\n");
	if (attached && !success)
		device->detach(platform);
	device->release();
}

#endif /* BOARD_CONFIG_EXYNOS4210_I9100 */
