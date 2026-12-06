/* SPDX-License-Identifier: GPL-2.0-only
 * Exynos4210 HSMMC2: polled, read-only SD transfers.
 * Protocol baseline: xnu-S2I9100 6ec0eaf (i9100_sdhci.c).
 * Samsung clock feedback: Linux v3.0 mach-exynos4/setup-sdhci.c.
 * Never repair sector contents: only a completed, error-free transfer is valid.
 */
#include "i9100_sdmmc.h"
#include <kern/debug.h>

#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
#define R_BLKSIZE  0x04
#define R_BLKCNT   0x06
#define R_ARG      0x08
#define R_XFER     0x0c
#define R_CMD      0x0e
#define R_RESP0    0x10
#define R_BUF      0x20
#define R_PRESENT  0x24
#define R_HOST     0x28
#define R_POWER    0x29
#define R_CLK      0x2c
#define R_TIMEOUT  0x2e
#define R_RESET    0x2f
#define R_INTSTS   0x30
#define R_INTEN    0x34
#define R_SIGNAL   0x38
#define R_CTRL2    0x80
#define R_CTRL3    0x84
#define R_CTRL4    0x8c
#define P_CMD_INHIBIT  (1U << 0)
#define P_DAT_INHIBIT  (1U << 1)
#define P_DAT_ACTIVE   (1U << 2)
#define I_CMD_DONE     (1U << 0)
#define I_XFER_DONE    (1U << 1)
#define I_READ_READY   (1U << 5)
#define I_ERRORS       0xffff8000U
#define I_CMD_TIMEOUT  (1U << 16)
#define I_CMD_CRC      (1U << 17)
#define I_DATA_TIMEOUT (1U << 20)
#define I_DATA_CRC     (1U << 21)
#define RESP_NONE 0U
#define RESP_LONG 1U
#define RESP_SHORT 2U
#define RESP_BUSY 3U
#define CMD_CRC   (1U << 3)
#define CMD_INDEX (1U << 4)
#define CMD_DATA  (1U << 5)
#define CMD_ABORT (3U << 6)
#define R1_FLAGS (RESP_SHORT | CMD_CRC | CMD_INDEX)
#define R1_ERRORS 0xfdffe008U
#define R1_READY (1U << 8)
#define R1_STATE(x) (((x) >> 9) & 15U)
#define RESET_ALL 1U
#define RESET_LINES 6U
#define XFER_BLKCNT_EN (1U << 1)
#define XFER_ACMD12    (1U << 2)
#define XFER_READ      (1U << 4)
#define XFER_MULTI     (1U << 5)
#define I9100_SD_MULTI_MAX_SECTORS 64U
#define HOST_DATA_WIDTH_4BIT (1U << 1)
#define HOST_HIGH_SPEED_EN   (1U << 2)
#define SD_SWITCH_HS_ARG     0x80FFFFF1U
#define SD_FAST_SPIN_ITERS   512U

static inline void sd_cpu_relax(void)
{
#if defined(__arm__)
	__asm__ __volatile__("yield" ::: "memory");
#elif defined(__x86_64__) || defined(__i386__)
	__asm__ __volatile__("pause" ::: "memory");
#else
	__asm__ __volatile__("" ::: "memory");
#endif
}

static uint32_t r32(struct i9100_sd_card *c, unsigned r)
{ return c->io.read32(c->io.cookie, r); }
static uint16_t r16(struct i9100_sd_card *c, unsigned r)
{ return c->io.read16(c->io.cookie, r); }
static uint8_t r8(struct i9100_sd_card *c, unsigned r)
{ return c->io.read8(c->io.cookie, r); }
static void w32(struct i9100_sd_card *c, unsigned r, uint32_t v)
{ c->io.write32(c->io.cookie, r, v); }
static void w16(struct i9100_sd_card *c, unsigned r, uint16_t v)
{ c->io.write16(c->io.cookie, r, v); }
static void w8(struct i9100_sd_card *c, unsigned r, uint8_t v)
{ c->io.write8(c->io.cookie, r, v); }
static void delay(struct i9100_sd_card *c, uint32_t us)
{ c->io.delay_us(c->io.cookie, us); }

static int set_clock(struct i9100_sd_card *c, uint32_t divider)
{
	uint32_t n;
	w16(c, R_CLK, 0);
	w16(c, R_CLK, (uint16_t)((divider << 8) | 1U));
	for (n = 0; n < c->io.poll_bound; n++) {
		if (r16(c, R_CLK) & 2U) break;
		delay(c, 1);
	}
	if (n == c->io.poll_bound) return I9100_SD_TIMEOUT;
	w16(c, R_CLK, (uint16_t)((divider << 8) | 5U));
	delay(c, 20);
	c->clock_div = divider;
	return I9100_SD_OK;
}

static uint32_t slower_clock(uint32_t divider)
{ return divider < 2U ? 2U : divider < 4U ? 4U : divider < 8U ? 8U : 128U; }

static int status_error(uint32_t status)
{
	if (status & (I_CMD_TIMEOUT | I_DATA_TIMEOUT)) return I9100_SD_TIMEOUT;
	if (status & (I_CMD_CRC | I_DATA_CRC)) return I9100_SD_CRC;
	return I9100_SD_IOERR;
}

static int reset_host(struct i9100_sd_card *c, uint8_t mask)
{
	uint32_t n;
	w8(c, R_RESET, mask);
	for (n = 0; n < c->io.poll_bound; n++) {
		if (!(r8(c, R_RESET) & mask)) {
			w32(c, R_INTSTS, 0xffffffffU);
			return I9100_SD_OK;
		}
		delay(c, 1);
	}
	return I9100_SD_TIMEOUT;
}

static int wait_idle(struct i9100_sd_card *c, uint32_t mask)
{
	uint32_t n;
	uint32_t fast = c->io.poll_bound < SD_FAST_SPIN_ITERS
	              ? c->io.poll_bound : SD_FAST_SPIN_ITERS;
	for (n = 0; n < fast; n++) {
		uint32_t s = r32(c, R_INTSTS);
		if (s & I_ERRORS) return status_error(s);
		if (!(r32(c, R_PRESENT) & mask)) return I9100_SD_OK;
		sd_cpu_relax();
	}
	for (n = 0; n < c->io.poll_bound; n++) {
		uint32_t s = r32(c, R_INTSTS);
		if (s & I_ERRORS) return status_error(s);
		if (!(r32(c, R_PRESENT) & mask)) return I9100_SD_OK;
		delay(c, 10);
	}
	return I9100_SD_TIMEOUT;
}

static int wait_irq(struct i9100_sd_card *c, uint32_t mask)
{
	uint32_t n;
	uint32_t fast = c->io.poll_bound < SD_FAST_SPIN_ITERS
	              ? c->io.poll_bound : SD_FAST_SPIN_ITERS;
	for (n = 0; n < fast; n++) {
		uint32_t s = r32(c, R_INTSTS);
		/* Errors take precedence even when READY/DONE is also set. */
		if (s & I_ERRORS) return status_error(s);
		if (s & mask) return I9100_SD_OK;
		sd_cpu_relax();
	}
	for (n = 0; n < c->io.poll_bound; n++) {
		uint32_t s = r32(c, R_INTSTS);
		/* Errors take precedence even when READY/DONE is also set. */
		if (s & I_ERRORS) return status_error(s);
		if (s & mask) return I9100_SD_OK;
		delay(c, 10);
	}
	return I9100_SD_TIMEOUT;
}

static int command(struct i9100_sd_card *c, unsigned idx, uint32_t arg,
                   uint16_t flags, uint32_t resp[4])
{
	unsigned i;
	int rc;
	uint32_t mask = P_CMD_INHIBIT;
	if (resp) for (i = 0; i < 4; i++) resp[i] = 0;
	/* CMD12 must be allowed to stop an active data transfer. */
	if (idx != 12 && ((flags & CMD_DATA) || (flags & 3U) == RESP_BUSY))
		mask |= P_DAT_INHIBIT;
	rc = wait_idle(c, mask);
	if (rc) return rc;
	w32(c, R_INTSTS, 0xffffffffU);
	w32(c, R_ARG, arg);
	w16(c, R_CMD, (uint16_t)((idx << 8) | flags));
	rc = wait_irq(c, I_CMD_DONE);
	if (rc) return rc;
	w32(c, R_INTSTS, I_CMD_DONE);
	if (resp && (flags & 3U) != RESP_NONE) {
		resp[0] = r32(c, R_RESP0);
		if ((flags & 3U) == RESP_LONG)
			for (i = 1; i < 4; i++) resp[i] = r32(c, R_RESP0 + 4 * i);
	}
	if ((flags & 3U) == RESP_BUSY) {
		rc = wait_idle(c, P_DAT_INHIBIT);
		if (rc) return rc;
		w32(c, R_INTSTS, I_XFER_DONE);
	}
	return I9100_SD_OK;
}

static int command_r1(struct i9100_sd_card *c, unsigned idx, uint32_t arg,
                      uint16_t flags, uint32_t resp[4])
{
	int rc = command(c, idx, arg, flags, resp);
	if (!rc && (resp[0] & R1_ERRORS)) {
		kprintf("i9100 SD: CMD%u card error R1=%08x\n", idx, resp[0]);
		return I9100_SD_IOERR;
	}
	return rc;
}

void i9100_sd_init(struct i9100_sd_card *c, const struct i9100_sd_io *io)
{
	unsigned i;
	uint8_t *p = (uint8_t *)c;
	for (i = 0; i < sizeof(*c); i++) p[i] = 0;
	c->io = *io;
}

/* Stop the card as well as resetting host state before retrying a failed read. */
static int recover(struct i9100_sd_card *c)
{
	uint32_t r[4], n;
	int rc = reset_host(c, RESET_LINES);
	if (rc) return rc;
	rc = command(c, 12, 0, RESP_BUSY | CMD_CRC | CMD_INDEX | CMD_ABORT, r);
	if (rc && reset_host(c, RESET_LINES)) return I9100_SD_IOERR;
	for (n = 0; n < 100; n++) {
		rc = command_r1(c, 13, c->rca << 16, R1_FLAGS, r);
		if (rc) return rc;
		if ((r[0] & R1_READY) && R1_STATE(r[0]) == 4) return I9100_SD_OK;
		delay(c, 1000);
	}
	return I9100_SD_TIMEOUT;
}

static void read_fifo_sector(struct i9100_sd_card *c, uint8_t *out)
{
	if (c->read_fifo512) {
		c->read_fifo512(c->io.cookie, out);
		return;
	}
	for (unsigned w = 0; w < 128U; w += 4U) {
		uint32_t w0 = r32(c, R_BUF);
		uint32_t w1 = r32(c, R_BUF);
		uint32_t w2 = r32(c, R_BUF);
		uint32_t w3 = r32(c, R_BUF);
		uint8_t *p = out + w * 4U;
		/* Caller may supply a byte-aligned buffer. */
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

static int read_block(struct i9100_sd_card *c, uint64_t lba, uint8_t *out)
{
	unsigned attempt;
	unsigned attempts = c->clock_div && c->clock_div < 128U && !c->calibrating ? 4U : 3U;
	uint32_t r[4];
	int rc = I9100_SD_IOERR;
	for (attempt = 0; attempt < attempts; attempt++) {
		rc = wait_idle(c, P_DAT_INHIBIT | P_DAT_ACTIVE);
		if (!rc) {
			w16(c, R_BLKSIZE, 512U);
			w16(c, R_BLKCNT, 1U);
			w16(c, R_XFER, XFER_READ | XFER_BLKCNT_EN);
			rc = command_r1(c, 17, c->sdhc ? (uint32_t)lba : (uint32_t)(lba << 9),
			                R1_FLAGS | CMD_DATA, r);
		}
		if (!rc) rc = wait_irq(c, I_READ_READY);
		if (!rc) {
			w32(c, R_INTSTS, I_READ_READY);
			read_fifo_sector(c, out);
			rc = wait_irq(c, I_XFER_DONE);
		}
		if (!rc) rc = wait_idle(c, P_DAT_INHIBIT | P_DAT_ACTIVE);
		if (!rc) {
			w32(c, R_INTSTS, I_XFER_DONE);
			return I9100_SD_OK;
		}
		if (++c->read_errors <= 12U)
			kprintf("i9100 SD: read lba=%llu try=%u rc=%d int=%08x state=%08x\n",
			        (unsigned long long)lba, attempt + 1, rc,
			        r32(c, R_INTSTS), r32(c, R_PRESENT));
		if (recover(c)) break;
		if (!c->calibrating && c->clock_div && c->clock_div < 128U) {
			uint32_t divider = slower_clock(c->clock_div);
			if (divider > 1U && c->hs_mode) {
				w8(c, R_HOST, r8(c, R_HOST) & (uint8_t)~HOST_HIGH_SPEED_EN);
				c->hs_mode = 0U;
			}
			if (set_clock(c, divider)) break;
			c->speed_fallbacks++;
			kprintf("i9100 SD: retry at slower divider=%u\n", divider);
		}
	}
	c->identity_check_pending = 1;
	return rc;
}

/* Wave 30B: CMD18 multi-block PIO read with Auto-CMD12.
 * Zero DMA / cache coherency risk; any error triggers DAT/CMD reset + CMD12
 * recovery and transparent sector-by-sector CMD17 fallback in caller. */
static int read_blocks_cmd18(struct i9100_sd_card *c, uint64_t lba, uint8_t *out, uint32_t chunk)
{
	uint32_t r[4], i;
	int rc = wait_idle(c, P_DAT_INHIBIT | P_DAT_ACTIVE);
	if (rc) return rc;
	w16(c, R_BLKSIZE, 512U | (7U << 12));
	w16(c, R_BLKCNT, (uint16_t)chunk);
	w16(c, R_XFER, XFER_READ | XFER_MULTI | XFER_BLKCNT_EN | XFER_ACMD12);
	rc = command_r1(c, 18, c->sdhc ? (uint32_t)lba : (uint32_t)(lba << 9),
	                R1_FLAGS | CMD_DATA, r);
	if (rc) return rc;
	for (i = 0; i < chunk; i++) {
		rc = wait_irq(c, I_READ_READY);
		if (rc) return rc;
		w32(c, R_INTSTS, I_READ_READY);
		read_fifo_sector(c, out + (uint64_t)i * 512U);
	}
	rc = wait_irq(c, I_XFER_DONE);
	if (!rc) rc = wait_idle(c, P_DAT_INHIBIT | P_DAT_ACTIVE);
	if (!rc) w32(c, R_INTSTS, I_XFER_DONE);
	return rc;
}

/* A failed request is not replayed by the file mapper. Before a subsequent
 * request, verify that the retained physical card is still the original CID.
 * Never probe a replacement or silently select a different root image. */
static int revalidate_card(struct i9100_sd_card *c)
{
 uint32_t r[4],cid[4];int rc=recover(c);
 if(!rc)rc=command(c,7,0,RESP_NONE,r); /* Deselect: an unaddressed CMD7 has no response. */
 if(!rc)rc=command(c,10,c->rca<<16,RESP_LONG|CMD_CRC,cid);
 if(!rc)for(unsigned n=0;n<4;n++)if(cid[n]!=c->cid[n]){rc=I9100_SD_NODEV;break;}
 if(!rc)rc=command_r1(c,7,c->rca<<16,RESP_BUSY|CMD_CRC|CMD_INDEX,r);
 if(!rc)rc=command_r1(c,13,c->rca<<16,R1_FLAGS,r);
 if(!rc && (!(r[0]&R1_READY)||R1_STATE(r[0])!=4))rc=I9100_SD_IOERR;
 if(rc){c->ready=0;return rc;}
 c->identity_check_pending=0;return I9100_SD_OK;
}

int i9100_sd_read_multi(struct i9100_sd_card *c, uint64_t lba, uint8_t *out, uint32_t count)
{
	uint32_t rem = count, done = 0;
	if (!c || !out || !count || count > UINT32_MAX / 512U) return I9100_SD_ARG;
	if (!c->ready) return I9100_SD_NODEV;
	if (lba >= c->sectors || count > c->sectors - lba ||
	    lba > 0xffffffffULL || count - 1ULL > 0xffffffffULL - lba ||
	    (!c->sdhc && lba + count > 0x800000ULL)) return I9100_SD_ARG;
	if(c->identity_check_pending){int rc=revalidate_card(c);if(rc)return rc;}
	while (rem > 0) {
		uint32_t chunk = rem > I9100_SD_MULTI_MAX_SECTORS ? I9100_SD_MULTI_MAX_SECTORS : rem;
		uint8_t *dst = out + (uint64_t)done * 512U;
		int rc;
		if (chunk == 1U) {
			rc = read_block(c, lba + done, dst);
			if (rc) return rc;
		} else {
			rc = read_blocks_cmd18(c, lba + done, dst, chunk);
			if (!rc) {
				c->multi_reads++;
			} else {
				c->multi_fallbacks++;
				if (++c->read_errors <= 12U)
					kprintf("i9100 SD: CMD18 lba=%llu n=%u rc=%d int=%08x state=%08x -> CMD17\n",
					        (unsigned long long)(lba + done), chunk, rc,
					        r32(c, R_INTSTS), r32(c, R_PRESENT));
				if (recover(c)) {
					c->identity_check_pending = 1;
					return rc;
				}
				for (uint32_t j = 0; j < chunk; j++) {
					rc = read_block(c, lba + done + j, dst + (uint64_t)j * 512U);
					if (rc) return rc;
				}
			}
		}
		done += chunk;
		rem -= chunk;
	}
	return I9100_SD_OK;
}

int i9100_sd_read512(struct i9100_sd_card *c, uint64_t lba, uint8_t out[512])
{ return i9100_sd_read_multi(c, lba, out, 1); }

static int set_bus_width(struct i9100_sd_card *c, unsigned width)
{
	uint32_t r[4];
	uint8_t host;
	int rc = command_r1(c, 55, c->rca << 16, R1_FLAGS, r);
	if (rc) return rc;
	if (!(r[0] & (1U << 5))) return I9100_SD_IOERR;
	rc = command_r1(c, 6, width == 4U ? 2U : 0U, R1_FLAGS, r);
	if (rc) return rc;
	host = r8(c, R_HOST);
	if (width == 4U) host |= HOST_DATA_WIDTH_4BIT;
	else host &= (uint8_t)~HOST_DATA_WIDTH_4BIT;
	w8(c, R_HOST, host);
	c->bus_width = width;
	return I9100_SD_OK;
}

static void fallback_bus_width_1bit(struct i9100_sd_card *c)
{
	uint8_t host;
	(void)recover(c);
	(void)set_bus_width(c, 1U);
	host = r8(c, R_HOST) & (uint8_t)~(HOST_DATA_WIDTH_4BIT | HOST_HIGH_SPEED_EN);
	w8(c, R_HOST, host);
	c->bus_width = 1U;
	c->hs_mode = 0U;
	c->identity_check_pending = 0;
}

/* Wave 34A-1: SD CMD6 Mode 1 Switch Function (Group 1 = Function 1 High-Speed).
 * Reads 64-byte switch status block and confirms HS support & selection. */
static int switch_high_speed(struct i9100_sd_card *c)
{
	uint32_t r[4], w;
	uint8_t status[64];
	int rc = wait_idle(c, P_DAT_INHIBIT | P_DAT_ACTIVE);
	if (rc) return rc;
	w16(c, R_BLKSIZE, 64U);
	w16(c, R_BLKCNT, 1U);
	w16(c, R_XFER, XFER_READ | XFER_BLKCNT_EN);
	rc = command_r1(c, 6, SD_SWITCH_HS_ARG, R1_FLAGS | CMD_DATA, r);
	if (!rc) rc = wait_irq(c, I_READ_READY);
	if (!rc) {
		w32(c, R_INTSTS, I_READ_READY);
		for (w = 0; w < 16U; w++) {
			uint32_t v = r32(c, R_BUF);
			status[w * 4U + 0U] = (uint8_t)v;
			status[w * 4U + 1U] = (uint8_t)(v >> 8);
			status[w * 4U + 2U] = (uint8_t)(v >> 16);
			status[w * 4U + 3U] = (uint8_t)(v >> 24);
		}
		rc = wait_irq(c, I_XFER_DONE);
	}
	if (!rc) rc = wait_idle(c, P_DAT_INHIBIT | P_DAT_ACTIVE);
	if (!rc) {
		w32(c, R_INTSTS, I_XFER_DONE);
		if (!(status[13] & 0x02U) || (status[16] & 0x0fU) != 1U)
			return I9100_SD_IOERR;
		return I9100_SD_OK;
	}
	(void)recover(c);
	return rc;
}

static int verify_raw_references(struct i9100_sd_card *c,
                                 const uint8_t reference[512],
                                 uint64_t volume_lba,
                                 const uint8_t volume_reference[512],
                                 unsigned rounds, uint8_t verify[512])
{
	unsigned round, i;
	for (round = 0; round < rounds; round++) {
		int rc = i9100_sd_read512(c, 0, verify);
		if (rc) return rc;
		for (i = 0; i < 512U; i++)
			if (verify[i] != reference[i]) return I9100_SD_IOERR;
		if (volume_lba) {
			rc = i9100_sd_read512(c, volume_lba, verify);
			if (rc) return rc;
			for (i = 0; i < 512U; i++)
				if (verify[i] != volume_reference[i]) return I9100_SD_IOERR;
		}
	}
	return I9100_SD_OK;
}

int i9100_sd_probe(struct i9100_sd_card *c)
{
	uint32_t r[4], n, cs;
	uint32_t acmd_arg = 0x40ff8000U;
	uint8_t reference[512], verify[512], volume_reference[512];
	uint64_t volume_lba = 0;
	int rc;
	c->ready = 0;
	c->sectors = 0;
	c->bus_width = 1U;
	c->hs_mode = 0U;
	rc = reset_host(c, RESET_ALL);
	if (rc) return rc;
	w16(c, R_CLK, 0);
	/* SELBASECLK=2 selects CMU sclk_mmc2, as on Linux Exynos4.
	 * RX feedback + clock hold, all four delay selects for <25MHz. */
	w32(c, R_CTRL2, (1U << 31) | (1U << 30) | (1U << 14) | (1U << 8) | (2U << 4));
	w32(c, R_CTRL3, (1U << 31) | (1U << 23) | (1U << 15) | (1U << 7));
	w32(c, R_CTRL4, (r32(c, R_CTRL4) & ~(3U << 16)) | (3U << 16));
	w8(c, R_POWER, 0x0fU);
	delay(c, 25000);
	rc = set_clock(c, 128U);
	if (rc) return rc;
	w8(c, R_TIMEOUT, 0x0eU);
	w32(c, R_INTEN, 0xffffffffU);
	w32(c, R_SIGNAL, 0);
	/* External GPX3 card detect; controller's internal CD is not wired. */
	w8(c, R_HOST, 0xc0U);
	kprintf("i9100 SD: strict PIO v2 clk=%04x ctrl2=%08x ctrl3=%08x\n",
	        r16(c, R_CLK), r32(c, R_CTRL2), r32(c, R_CTRL3));
	delay(c, 50000);
	rc = command(c, 0, 0, RESP_NONE, 0);
	if (rc) return rc;
	delay(c, 2000);
	rc = command(c, 8, 0x1aaU, R1_FLAGS, r);
	if (rc == I9100_SD_TIMEOUT) {
		/* Only a timeout denotes an SD 1.x card. CRC errors are not SDSC. */
		if (reset_host(c, RESET_LINES)) return I9100_SD_TIMEOUT;
		acmd_arg &= ~(1U << 30);
	} else if (rc) return rc;
	else if ((r[0] & 0xfffU) != 0x1aaU) return I9100_SD_IOERR;
	for (n = 0; n < 1500; n++) {
		rc = command_r1(c, 55, 0, R1_FLAGS, r);
		if (rc) return rc;
		if (!(r[0] & (1U << 5))) return I9100_SD_IOERR;
		rc = command(c, 41, acmd_arg, RESP_SHORT, r);
		if (rc) return rc;
		if (r[0] & (1U << 31)) break;
		delay(c, 1000);
	}
	if (n == 1500) return I9100_SD_TIMEOUT;
	c->ocr = r[0];
	c->sdhc = !!(r[0] & (1U << 30));
	rc = command(c, 2, 0, RESP_LONG | CMD_CRC, c->cid);
	if (rc) return rc;
	rc = command(c, 3, 0, R1_FLAGS, r);
	if (rc) return rc;
	if (r[0] & 0xe000U) return I9100_SD_IOERR; /* R6 error bits */
	c->rca = r[0] >> 16;
	if (!c->rca) return I9100_SD_IOERR;
	rc = command(c, 9, c->rca << 16, RESP_LONG | CMD_CRC, c->csd);
	if (rc) return rc;
	/* SDHCI omits the CRC/end byte of R136; CSD bit 8 is RESP0 bit 0. */
	cs = (c->csd[3] >> 22) & 3U;
	if (cs == 1U && c->sdhc) {
		uint32_t size = (c->csd[1] >> 8) & 0x3fffffU;
		c->sectors = ((uint64_t)size + 1U) * 1024U;
	} else if (!cs && !c->sdhc) {
		uint32_t size = ((c->csd[2] & 3U) << 10) | (c->csd[1] >> 22);
		uint32_t mult = (c->csd[1] >> 7) & 7U;
		uint32_t blen = (c->csd[2] >> 8) & 15U;
		if (blen < 9 || blen > 11) return I9100_SD_IOERR;
		c->sectors = ((uint64_t)size + 1U) << (mult + 2U + blen - 9U);
	} else return I9100_SD_IOERR;
	if (c->sectors < 32768ULL) return I9100_SD_IOERR;
	rc = command_r1(c, 7, c->rca << 16, RESP_BUSY | CMD_CRC | CMD_INDEX, r);
	if (rc) return rc;
	if (!c->sdhc) {
		rc = command_r1(c, 16, 512, R1_FLAGS, r);
		if (rc) return rc;
	}
	c->ready = 1;
	/* Repeated raw reads must agree before publishing the card. */
	rc = i9100_sd_read512(c, 0, reference);
	if (rc) goto fail;
	if (reference[510] != 0x55 || reference[511] != 0xaa) {
		kprintf("i9100 SD: invalid MBR signature %02x %02x; refusing corrupt media\n",
		        reference[510], reference[511]);
		rc = I9100_SD_IOERR;
		goto fail;
	}
	for (n = 0; n < 2; n++) {
		unsigned i;
		rc = i9100_sd_read512(c, 0, verify);
		if (rc) goto fail;
		for (i = 0; i < 512; i++) if (reference[i] != verify[i]) {
			kprintf("i9100 SD: unstable MBR byte=%u read=%u: %02x != %02x\n",
			        i, n + 2, reference[i], verify[i]);
			rc = I9100_SD_IOERR;
			goto fail;
		}
	}
	kprintf("i9100 SD: MBR 55 aa verified 3/3, sectors=%llu SDHC=%d\n",
	        (unsigned long long)c->sectors, c->sdhc);
	/* Keep slow-clock reference bytes before switching to transfer speed.
	 * Compare both MBR and a nonzero FAT VBR, without transforming either. */
	for (n = 0; n < 4; n++) {
		const uint8_t *e = reference + 446U + n * 16U;
		uint32_t start = (uint32_t)e[8] | ((uint32_t)e[9] << 8) |
		                 ((uint32_t)e[10] << 16) | ((uint32_t)e[11] << 24);
		if ((e[4] == 0x0b || e[4] == 0x0c) && start && start < c->sectors) {
			volume_lba = start;
			rc = i9100_sd_read512(c, volume_lba, volume_reference);
			if (rc) goto fail;
			break;
		}
	}
	c->calibrating = 1;
	/* Wave 32B-1: Switch to 4-bit bus (CMD55 + ACMD6(2) + R_HOST bit 1)
	 * with 3/3 MBR + FAT VBR byte-for-byte verification and zero-risk 1-bit fallback. */
	rc = set_bus_width(c, 4U);
	if (!rc)
		rc = verify_raw_references(c, reference, volume_lba, volume_reference, 3U, verify);
	if (rc) {
		kprintf("i9100 SD: 4-bit bus switch/verify failed rc=%d; falling back to 1-bit\n", rc);
		fallback_bus_width_1bit(c);
	} else {
		kprintf("i9100 SD: 4-bit bus verified 3/3 MBR%s\n", volume_lba ? " + FAT VBR" : "");
	}
	/* Wave 34A-1: Try SD CMD6 High-Speed (50 MHz, div=1) after 4-bit verify;
	 * automatically clear R_HOST bit 2 and fall back to div=2 (25 MHz) on any failure. */
	if (c->bus_width == 4U) {
		rc = switch_high_speed(c);
		if (!rc) {
			w8(c, R_HOST, r8(c, R_HOST) | HOST_HIGH_SPEED_EN);
			c->hs_mode = 1U;
			kprintf("i9100 SD: CMD6 High-Speed enabled (R_HOST=%02x)\n", r8(c, R_HOST));
		} else {
			w8(c, R_HOST, r8(c, R_HOST) & (uint8_t)~HOST_HIGH_SPEED_EN);
			c->hs_mode = 0U;
			c->identity_check_pending = 0;
			kprintf("i9100 SD: CMD6 High-Speed unavailable rc=%d; staying at default speed\n", rc);
		}
	}
	{
		static const uint32_t dividers[] = { 1U, 2U, 4U, 8U, 128U };
		unsigned width_try, choice;
		for (width_try = 0; width_try < 2U; width_try++) {
			for (choice = 0; choice < sizeof(dividers) / sizeof(dividers[0]); choice++) {
				unsigned rounds;
				if (dividers[choice] == 1U && !c->hs_mode)
					continue;
				rounds = (dividers[choice] == 1U) ? 3U : 2U;
				rc = set_clock(c, dividers[choice]);
				if (!rc)
					rc = verify_raw_references(c, reference, volume_lba, volume_reference, rounds, verify);
				if (!rc) break;
				c->identity_check_pending = 0;
				if (dividers[choice] == 1U) {
					w8(c, R_HOST, r8(c, R_HOST) & (uint8_t)~HOST_HIGH_SPEED_EN);
					c->hs_mode = 0U;
					kprintf("i9100 SD: HS div=1 verify failed rc=%d; cleared HS_EN, falling back to div=2\n", rc);
				} else {
					kprintf("i9100 SD: transfer clock verification failed width=%u hs_mode=%u divider=%u rc=%d\n",
					        c->bus_width, c->hs_mode, dividers[choice], rc);
				}
			}
			if (!rc || c->bus_width == 1U) break;
			kprintf("i9100 SD: 4-bit transfer calibration failed; falling back to 1-bit\n");
			fallback_bus_width_1bit(c);
		}
	}
	c->calibrating = 0;
	if (rc) goto fail;
	kprintf("i9100 SD: transfer width=%u-bit hs_mode=%u divider=%u nominal=%u kHz, raw references verified\n",
	        c->bus_width, c->hs_mode, c->clock_div, 50000U / c->clock_div);
	return I9100_SD_OK;
fail:
	c->calibrating = 0;
	c->ready = 0;
	return rc;
}
#endif
