/* SC-03E external microSD PAL. Register facts from Samsung's Exynos4412
 * kernel: mach-midas.c, setup-sdhci{,-gpio}.c, clock-exynos4.c and
 * plat/regs-sdhci.h. Unlike the old loader draft, this board uses EXTERNAL
 * CMU clock division. Only mmc2 fields are changed, never the eMMC clock.
 * No card-data write, erase, lock or vendor commands are implemented. */
#include "sc03e_sdhci.h"

#define PRESENT 0x24U
#define INTSTS 0x30U
#define ERRSTS 0x32U
#define COMMAND 0x0eU
#define CMD_DONE 1U
#define DATA_DONE 2U
#define READ_READY 0x20U
#define ERROR 0x8000U
#define RESP48 0x1aU
#define RESP136 0x09U
#define RESP_BUSY 0x1bU
#define R1_ERRORS 0xfdffe008U
#define POLLS 10000U

static uint32_t rd(struct sc03e_sd_card *c, unsigned area, unsigned off)
{ return c->io.read32(c->io.cookie, area, off); }
static uint16_t rh(struct sc03e_sd_card *c, unsigned off)
{ return c->io.read16(c->io.cookie, off); }
static void wr(struct sc03e_sd_card *c, unsigned area, unsigned off, uint32_t v)
{ c->io.write32(c->io.cookie, area, off, v); }
static void wh(struct sc03e_sd_card *c, unsigned off, uint16_t v)
{ c->io.write16(c->io.cookie, off, v); }
static void wb(struct sc03e_sd_card *c, unsigned off, uint8_t v)
{ c->io.write8(c->io.cookie, off, v); }
static void delay(struct sc03e_sd_card *c, unsigned us)
{ c->io.delay_us(c->io.cookie, us); }
static void update(struct sc03e_sd_card *c, unsigned area, unsigned off,
                   uint32_t mask, uint32_t v)
{ wr(c, area, off, (rd(c, area, off) & ~mask) | (v & mask)); }

static int wait32(struct sc03e_sd_card *c, unsigned area, unsigned off,
                  uint32_t mask, uint32_t value)
{
    unsigned n;
    for (n = 0; n < POLLS; n++) {
        if ((rd(c, area, off) & mask) == value) return SC03E_SD_OK;
        delay(c, 10);
    }
    return SC03E_SD_TIMEOUT;
}

static int wait16(struct sc03e_sd_card *c, unsigned off,
                  uint16_t mask, uint16_t value)
{
    unsigned n;
    for (n = 0; n < POLLS; n++) {
        if ((rh(c, off) & mask) == value) return SC03E_SD_OK;
        delay(c, 10);
    }
    return SC03E_SD_TIMEOUT;
}

static int fail(struct sc03e_sd_card *c, int result)
{
    c->status = rh(c, INTSTS);
    c->error = rh(c, ERRSTS);
    c->ready = 0;
    return result;
}

static int event(struct sc03e_sd_card *c, uint16_t bits)
{
    unsigned n;
    for (n = 0; n < POLLS; n++) {
        uint16_t s = rh(c, INTSTS);
        if (s & ERROR) return fail(c, SC03E_SD_IO);
        if ((s & bits) == bits) { wh(c, INTSTS, bits); return SC03E_SD_OK; }
        delay(c, 10);
    }
    return fail(c, SC03E_SD_TIMEOUT);
}

static int command(struct sc03e_sd_card *c, unsigned cmd, uint32_t arg,
                    uint16_t flags)
{
    int rc;
    c->last_command = cmd;
    rc = wait32(c, SC03E_SD_HOST, PRESENT, 3, 0);
    if (rc) return fail(c, rc);
    wh(c, INTSTS, 0xffff);
    wh(c, ERRSTS, 0xffff);
    wr(c, SC03E_SD_HOST, 0x08, arg);
    wh(c, COMMAND, (uint16_t)((cmd << 8) | flags));
    c->commands++;
    rc = event(c, CMD_DONE);
    if (rc) return rc;
    c->response = rd(c, SC03E_SD_HOST, 0x10);
    return SC03E_SD_OK;
}

static int r1(struct sc03e_sd_card *c, unsigned cmd, uint32_t arg, uint16_t flags)
{
    int rc = command(c, cmd, arg, flags);
    if (rc) return rc;
    if (c->response & R1_ERRORS) return fail(c, SC03E_SD_IO);
    return SC03E_SD_OK;
}

static int clock_rate(struct sc03e_sd_card *c, int slow)
{
    int rc;
    wh(c, 0x2c, 0); /* stop SDCLK before changing the external divider */
    /* mmc2 only: 24MHz/(4*16)=375kHz init; 24MHz/(1*1)=24MHz fast reads (12MHz fallback when slow==2). */
    update(c, SC03E_SD_CMU, 0x548, 0xff0f, slow == 1 ? 0x0f03 : (slow == 2 ? 0x0001 : 0x0000));
    rc = wait32(c, SC03E_SD_CMU, 0x648, 0x101, 0);
    if (rc) return fail(c, rc);
    delay(c, 1000);
    /* The host divider is bypassed: division occurs in CMU. */
    wh(c, 0x2c, 1);
    rc = wait16(c, 0x2c, 2, 2);
    if (rc) return fail(c, rc);
    wh(c, 0x2c, 5);
    delay(c, 1000);
    return SC03E_SD_OK;
}

static void reset_dat_cmd(struct sc03e_sd_card *c)
{
    wb(c, 0x2f, 0x06); /* SW_RESET_CMD | SW_RESET_DAT */
    (void)wait16(c, 0x2e, 0x0600, 0);
    wh(c, INTSTS, 0xffff);
    wh(c, ERRSTS, 0xffff);
}

static void read_fifo_512(struct sc03e_sd_card *c, uint8_t *out)
{
    uint32_t word;
    if (((uintptr_t)out & 3U) == 0U) {
        uint32_t *dst = (uint32_t *)out;
        for (word = 0; word < 128U; word += 4U) {
            dst[word]     = rd(c, SC03E_SD_HOST, 0x20);
            dst[word + 1] = rd(c, SC03E_SD_HOST, 0x20);
            dst[word + 2] = rd(c, SC03E_SD_HOST, 0x20);
            dst[word + 3] = rd(c, SC03E_SD_HOST, 0x20);
        }
    } else {
        for (word = 0; word < 128U; word++) {
            uint32_t v = rd(c, SC03E_SD_HOST, 0x20);
            *out++ = (uint8_t)v;
            *out++ = (uint8_t)(v >> 8);
            *out++ = (uint8_t)(v >> 16);
            *out++ = (uint8_t)(v >> 24);
        }
    }
}

static int read_single(struct sc03e_sd_card *c, uint32_t lba, uint8_t *out)
{
    int rc;
    c->stage = "CMD17";
    rc = wait32(c, SC03E_SD_HOST, PRESENT, 3, 0);
    if (rc) return fail(c, rc);
    wh(c, 0x04, 512);
    wh(c, 0x06, 1);
    wh(c, 0x0c, 0x12); /* READ | BLKCNT_EN */
    rc = r1(c, 17, lba, RESP48 | 0x20);
    if (rc) return rc;
    rc = event(c, READ_READY);
    if (rc) return rc;
    read_fifo_512(c, out);
    rc = event(c, DATA_DONE);
    if (rc) return rc;
    return SC03E_SD_OK;
}

static int read_multi(struct sc03e_sd_card *c, uint32_t lba, uint8_t *out, uint32_t count)
{
    uint32_t i;
    int rc;
    c->stage = "CMD18";
    rc = wait32(c, SC03E_SD_HOST, PRESENT, 3, 0);
    if (rc) return fail(c, rc);
    wh(c, 0x04, 512U | (7U << 12));
    wh(c, 0x06, (uint16_t)count);
    wh(c, 0x0c, 0x36); /* READ | MULTI | BLKCNT_EN | AUTO_CMD12 */
    rc = r1(c, 18, lba, RESP48 | 0x20);
    if (rc) return rc;
    for (i = 0; i < count; i++) {
        rc = event(c, READ_READY);
        if (rc) return rc;
        read_fifo_512(c, out + i * 512U);
    }
    rc = event(c, DATA_DONE);
    if (rc) return rc;
    return SC03E_SD_OK;
}

int sc03e_sd_probe(struct sc03e_sd_card *c)
{
    unsigned n;
    int rc;
    uint8_t probe_sec[512];
    c->ready = 0;
    c->sectors = 0;
    c->commands = 0;
    c->last_command = 0;
    c->status = c->error = 0;
    c->stage = "card-detect";
    /* GPX3.4 is an external active-low GPIO, not PRESENT.CARD_INSERTED. */
    if (rd(c, SC03E_SD_GPIO, 0xc64) & 0x10) return SC03E_SD_NOCARD;
    c->stage = "host-reset";
    update(c, SC03E_SD_CMU, 0x940, 1U << 7, 1U << 7);
    delay(c, 1000);
    wb(c, 0x2f, 1);
    /* RESET is byte 2f; read the aligned TIMEOUT/RESET halfword. */
    rc = wait16(c, 0x2e, 0x0700, 0);
    if (rc) return fail(c, rc);
    wh(c, 0x2c, 0);
    update(c, SC03E_SD_CMU, 0x240, 0xf00, 0x100); /* xusbxti */
    update(c, SC03E_SD_CMU, 0x340, 1U << 8, 1U << 8);
    /* CLK=K2.0 CMD=K2.1 DAT0..3=K2.3..6 (leave K2.2 and K2.7 intact). */
    update(c, SC03E_SD_GPIO, 0x080, 0x0ffff0ffU, 0x02222022U);
    update(c, SC03E_SD_GPIO, 0x088, 0x3fcfU, 0x3fc0U); /* pull-up on DAT0..3 */
    update(c, SC03E_SD_GPIO, 0x08c, 0x3fcfU, 0x3fcfU); /* max drive */
    update(c, SC03E_SD_GPIO, 0xc60, 0x000f0000, 0);
    update(c, SC03E_SD_GPIO, 0xc68, 0x00000300, 0);
    /* Samsung cfg_card at low speed: busy conflict mask and RX feedback. */
    wr(c, SC03E_SD_HOST, 0x80, 0xc0004100U | 0x20U);
    wr(c, SC03E_SD_HOST, 0x84, 0x80808080U);
    wb(c, 0x28, 0); /* PIO, 1 bit, normal speed */
    wb(c, 0x29, 0x0f); /* host power; external 2.8V PMIC rail inherited */
    wb(c, 0x2e, 0x0e);
    wh(c, 0x34, 0xffff); wh(c, 0x36, 0xffff);
    wh(c, 0x38, 0); wh(c, 0x3a, 0); /* poll; no interrupts */
    c->stage = "init-clock";
    rc = clock_rate(c, 1); if (rc) return rc;
    delay(c, 10000);
    c->stage = "CMD0";
    rc = command(c, 0, 0, 0); if (rc) return rc;
    c->stage = "CMD8";
    rc = command(c, 8, 0x1aa, RESP48); if (rc) return rc;
    if ((c->response & 0xfff) != 0x1aa) return fail(c, SC03E_SD_UNSUPPORTED);
    c->stage = "ACMD41";
    for (n = 0; n < 1000; n++) {
        rc = r1(c, 55, 0, RESP48); if (rc) return rc;
        if (!(c->response & 0x20)) return fail(c, SC03E_SD_IO);
        rc = command(c, 41, 0x40300000, 2); if (rc) return rc;
        c->ocr = c->response;
        if (c->ocr & 0x80000000U) break;
        delay(c, 1000);
    }
    if (n == 1000) return fail(c, SC03E_SD_TIMEOUT);
    if (!(c->ocr & 0x40000000)) return fail(c, SC03E_SD_UNSUPPORTED);
    c->stage = "CMD2";
    rc = command(c, 2, 0, RESP136); if (rc) return rc;
    c->stage = "CMD3";
    rc = command(c, 3, 0, RESP48); if (rc) return rc;
    if (c->response & 0xe000) return fail(c, SC03E_SD_IO);
    c->rca = c->response & 0xffff0000U;
    if (!c->rca) return fail(c, SC03E_SD_IO);
    c->stage = "CMD9";
    rc = command(c, 9, c->rca, RESP136); if (rc) return rc;
    for (n = 0; n < 4; n++) c->csd[n] = rd(c, SC03E_SD_HOST, 0x10 + n * 4);
    if (((c->csd[3] >> 22) & 3) != 1) return fail(c, SC03E_SD_UNSUPPORTED);
    c->sectors = ((uint64_t)((c->csd[1] >> 8) & 0x3fffff) + 1) * 1024;
    c->stage = "CMD7";
    rc = r1(c, 7, c->rca, RESP_BUSY); if (rc) return rc;
    rc = wait32(c, SC03E_SD_HOST, PRESENT, 1U << 20, 1U << 20);
    if (rc) return fail(c, rc);
    /* Upgrade to 4-bit bus width + 24 MHz and self-verify sector 0; fall back
     * cleanly to 1-bit 12 MHz if the card/wiring rejects 4-bit or 24 MHz. */
    c->stage = "ACMD6-4bit";
    if (r1(c, 55, c->rca, RESP48) == SC03E_SD_OK &&
        r1(c, 6, 2U, RESP48) == SC03E_SD_OK) {
        wb(c, 0x28, 0x02); /* 4-bit PIO */
        rc = clock_rate(c, 0); /* 24 MHz */
        if (rc != SC03E_SD_OK || read_single(c, 0, probe_sec) != SC03E_SD_OK) {
            reset_dat_cmd(c);
            rc = clock_rate(c, 2); /* 12 MHz 4-bit */
            if (rc != SC03E_SD_OK || read_single(c, 0, probe_sec) != SC03E_SD_OK) {
                reset_dat_cmd(c);
                (void)r1(c, 55, c->rca, RESP48);
                (void)r1(c, 6, 0U, RESP48);
                wb(c, 0x28, 0x00); /* 1-bit fallback */
                rc = clock_rate(c, 2);
                if (rc) return rc;
            }
        }
    } else {
        reset_dat_cmd(c);
        c->stage = "read-clock";
        rc = clock_rate(c, 2);
        if (rc) return rc;
    }
    c->stage = "ready";
    c->ready = 1;
    return SC03E_SD_OK;
}

int sc03e_sd_read(struct sc03e_sd_card *c, uint64_t lba, uint8_t *out, uint32_t count)
{
    uint32_t block;
    int rc;
    if (!c || !c->ready || !out || !count || lba >= c->sectors ||
        count > c->sectors - lba || lba > 0xffffffffULL ||
        count - 1 > 0xffffffffULL - lba) return SC03E_SD_RANGE;
    if (rd(c, SC03E_SD_GPIO, 0xc64) & 0x10) return fail(c, SC03E_SD_NOCARD);
    if (count > 1U && count <= 65535U) {
        rc = read_multi(c, (uint32_t)lba, out, count);
        if (rc == SC03E_SD_OK) {
            c->stage = "ready";
            return SC03E_SD_OK;
        }
        /* Transparent recovery + sector-by-sector CMD17 fallback. */
        reset_dat_cmd(c);
        (void)command(c, 12, 0, RESP_BUSY);
        reset_dat_cmd(c);
        c->ready = 1;
    }
    for (block = 0; block < count; block++) {
        rc = read_single(c, (uint32_t)(lba + block), out + block * 512U);
        if (rc) return rc;
    }
    c->stage = "ready";
    return SC03E_SD_OK;
}
