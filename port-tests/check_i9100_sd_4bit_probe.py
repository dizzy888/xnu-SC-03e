#!/usr/bin/env python3
"""Wave 32B-1 / 34A-1 host test: SDHCI2 4-bit + CMD6 High-Speed (div=1) probe, div=2 & 1-bit auto-fallback, fast-spin wait_irq, and 4-word FIFO unroll."""
import os, sys
if os.environ.get("I9100_CPU_CAPPED") != "1":
    os.execvpe(
        "taskset",
        ["taskset", "-c", "0-13", "nice", "-n10", "ionice", "-c2", "-n7",
         sys.executable, "-B", __file__, *sys.argv[1:]],
        dict(os.environ, I9100_CPU_CAPPED="1"),
    )
import subprocess, tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
PLATFORM = REPO / "iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform"

HARNESS = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "i9100_sdmmc.h"

#define FAT_VBR_LBA 2048U

struct ProbeModel {
    uint8_t regs[256];
    uint8_t mbr[512];
    uint8_t vbr[512];
    uint8_t cmd6_status[64];
    uint32_t cur_lba;
    unsigned word;
    int xfer_cmd6;
    unsigned acmd6_4bit_cnt;
    unsigned acmd6_1bit_cnt;
    unsigned cmd6_hs_cnt;
    unsigned cmd55_rca_cnt;
    int last_was_cmd55;
    unsigned card_width; /* 1 or 4 */
    unsigned delay_calls;
    unsigned read_ready_delay_polls;
    unsigned read_ready_countdown;
    int fail_acmd6_4bit;
    int corrupt_4bit_mbr;
    int corrupt_4bit_vbr;
    int fail_4bit_all_calib;
    int fail_cmd6_hs;
    int cmd6_hs_unsupported;
    int corrupt_div1_mbr;
    int corrupt_div1_vbr;
    int seen_slow_4bit_verify;
    unsigned read_count_4bit;
    uint64_t ns;
};

static void build_disk(struct ProbeModel *m) {
    memset(m->mbr, 0, sizeof(m->mbr));
    for (unsigned i = 0; i < 446; i++) m->mbr[i] = (uint8_t)((i * 37U + 0x13U) & 0xffU);
    /* Partition 0: FAT32 LBA (0x0c) at LBA 2048 */
    m->mbr[446 + 4] = 0x0c;
    m->mbr[446 + 8] = (uint8_t)(FAT_VBR_LBA & 0xffU);
    m->mbr[446 + 9] = (uint8_t)((FAT_VBR_LBA >> 8) & 0xffU);
    m->mbr[446 + 10] = (uint8_t)((FAT_VBR_LBA >> 16) & 0xffU);
    m->mbr[446 + 11] = (uint8_t)((FAT_VBR_LBA >> 24) & 0xffU);
    m->mbr[510] = 0x55;
    m->mbr[511] = 0xaa;

    for (unsigned i = 0; i < 512; i++) m->vbr[i] = (uint8_t)((i * 73U + 0x5aU) & 0xffU);
    m->vbr[0] = 0xeb; m->vbr[1] = 0x58; m->vbr[2] = 0x90;
    m->vbr[510] = 0x55; m->vbr[511] = 0xaa;
}

static uint32_t read32(void *cookie, unsigned off) {
    struct ProbeModel *m = cookie;
    uint32_t v = 0;
    assert(off < 256 && !(off & 3));
    if (off == 0x30 && m->read_ready_countdown > 0) {
        m->read_ready_countdown--;
        if (m->read_ready_countdown == 0) {
            uint32_t s;
            memcpy(&s, m->regs + 0x30, 4);
            s |= (1U << 5);
            memcpy(m->regs + 0x30, &s, 4);
        }
    }
    if (off == 0x20) {
        if (m->xfer_cmd6) {
            assert(m->word < 16);
            memcpy(&v, m->cmd6_status + m->word * 4U, 4);
            m->word++;
            if (m->word == 16) {
                uint32_t bits = 3U;
                memcpy(m->regs + 0x30, &bits, 4);
                memset(m->regs + 0x24, 0, 4);
                m->xfer_cmd6 = 0;
            }
            return v;
        }
        const uint8_t *src = (m->cur_lba == FAT_VBR_LBA) ? m->vbr : m->mbr;
        uint8_t tmp[4];
        uint16_t clk = 0;
        memcpy(&clk, m->regs + 0x2c, 2);
        uint32_t cur_div = (uint32_t)(clk >> 8);
        assert(m->word < 128);
        memcpy(tmp, src + m->word * 4U, 4);
        /* Inject controlled 4-bit bus corruption when host is in 4-bit mode */
        if ((m->regs[0x28] & 0x02U) && m->word == 10) {
            if (m->corrupt_4bit_mbr && m->cur_lba == 0) tmp[0] ^= 0xffU;
            if (m->corrupt_4bit_vbr && m->cur_lba == FAT_VBR_LBA) tmp[2] ^= 0xffU;
            if (m->fail_4bit_all_calib && m->read_count_4bit > 6) tmp[1] ^= 0xaaU;
            if (cur_div == 1U && m->corrupt_div1_mbr && m->cur_lba == 0) tmp[0] ^= 0x55U;
            if (cur_div == 1U && m->corrupt_div1_vbr && m->cur_lba == FAT_VBR_LBA) tmp[3] ^= 0x55U;
        }
        memcpy(&v, tmp, 4);
        m->word++;
        if (m->word == 128) {
            uint32_t bits = 3U;
            memcpy(m->regs + 0x30, &bits, 4);
            memset(m->regs + 0x24, 0, 4);
        }
        return v;
    }
    memcpy(&v, m->regs + off, 4);
    return v;
}

static void write32(void *cookie, unsigned off, uint32_t v) {
    struct ProbeModel *m = cookie;
    assert(off < 256 && !(off & 3));
    if (off == 0x30) {
        uint32_t prev;
        memcpy(&prev, m->regs + off, 4);
        v = prev & ~v;
    }
    memcpy(m->regs + off, &v, 4);
}

static uint16_t read16(void *cookie, unsigned off) {
    uint16_t v;
    memcpy(&v, ((struct ProbeModel *)cookie)->regs + off, 2);
    return v;
}

static void write16(void *cookie, unsigned off, uint16_t v) {
    struct ProbeModel *m = cookie;
    memcpy(m->regs + off, &v, 2);
    if (off == 0x2c) {
        v |= 2U; /* internal clock stable */
        memcpy(m->regs + off, &v, 2);
        return;
    }
    if (off != 0x0e) return;
    unsigned cmd = v >> 8;
    uint32_t arg = 0, status = 1U, resp[4] = {0x900, 0, 0, 0};
    int was_cmd55 = m->last_was_cmd55;
    m->last_was_cmd55 = 0;
    memcpy(&arg, m->regs + 8, 4);
    switch (cmd) {
    case 0: break;
    case 8: resp[0] = 0x1aaU; break;
    case 55:
        resp[0] = 0x920U; /* APP_CMD bit 5 set */
        if (arg == (0x1234U << 16)) m->cmd55_rca_cnt++;
        m->last_was_cmd55 = 1;
        break;
    case 41: resp[0] = 0xc0ff8000U; break; /* ready + SDHC */
    case 2:
        resp[0] = 0x11111111U; resp[1] = 0x22222222U;
        resp[2] = 0x33333333U; resp[3] = 0x44444444U;
        break;
    case 3: resp[0] = 0x12340000U; break; /* RCA = 0x1234 */
    case 9:
        /* CSD v2 (SDHC): cs=1 at csd[3]>>22, size at (csd[1]>>8)&0x3fffff => 65536*1024 sectors */
        resp[3] = (1U << 22);
        resp[1] = (100U << 8);
        break;
    case 7: resp[0] = 0x900U; break;
    case 6:
        if (was_cmd55 && arg == 2U) {
            m->acmd6_4bit_cnt++;
            if (m->fail_acmd6_4bit) {
                status = (1U << 16); /* CMD timeout */
            } else {
                m->card_width = 4U;
                resp[0] = 0x920U;
            }
        } else if (was_cmd55 && arg == 0U) {
            m->acmd6_1bit_cnt++;
            m->card_width = 1U;
            resp[0] = 0x920U;
        } else if (!was_cmd55 && arg == 0x80FFFFF1U) {
            m->cmd6_hs_cnt++;
            if (m->fail_cmd6_hs) {
                status = (1U << 16); /* CMD timeout */
            } else {
                memset(m->cmd6_status, 0, sizeof(m->cmd6_status));
                m->cmd6_status[13] = m->cmd6_hs_unsupported ? 0x01U : 0x03U; /* bit 1 = HS supported */
                m->cmd6_status[16] = m->cmd6_hs_unsupported ? 0x00U : 0x01U; /* group 1 func 1 selected */
                m->xfer_cmd6 = 1;
                m->word = 0;
                resp[0] = 0x900U;
                status = 1U | (1U << 5);
            }
        } else {
            assert(0 && "unexpected CMD6/ACMD6 arg");
        }
        break;
    case 12: resp[0] = 0x900U; break;
    case 13: resp[0] = (4U << 9) | (1U << 8); break;
    case 17:
        m->cur_lba = arg;
        m->word = 0;
        if (m->regs[0x28] & 0x02U) m->read_count_4bit++;
        /* Host/card width mismatch must cause data error */
        if (((m->regs[0x28] & 0x02U) ? 4U : 1U) != m->card_width) {
            status = (1U << 21);
        } else if (m->read_ready_delay_polls > 0) {
            m->read_ready_countdown = m->read_ready_delay_polls;
            status = 1U; /* CMD_DONE now, I_READ_READY after N polls */
        } else {
            status = 1U | (1U << 5);
        }
        break;
    default:
        assert(0 && "unexpected SD command");
    }
    memcpy(m->regs + 0x10, resp, sizeof(resp));
    memcpy(m->regs + 0x30, &status, 4);
}

static uint8_t read8(void *cookie, unsigned off) {
    return ((struct ProbeModel *)cookie)->regs[off];
}
static void write8(void *cookie, unsigned off, uint8_t v) {
    struct ProbeModel *m = cookie;
    m->regs[off] = v;
    if (off == 0x2f) {
        m->regs[off] = 0;
        memset(m->regs + 0x24, 0, 4);
    }
}
static int delay_us(void *cookie, uint32_t us) {
    struct ProbeModel *m = cookie;
    m->delay_calls++;
    m->ns += (uint64_t)us * 1000ULL;
    return 1;
}
static uint64_t now_ns(void *cookie, int dummy) {
    (void)dummy;
    return ((struct ProbeModel *)cookie)->ns;
}

static void init_model(struct ProbeModel *m, struct i9100_sd_card *c) {
    memset(m, 0, sizeof(*m));
    build_disk(m);
    m->card_width = 1U;
    m->ns = 1;
    struct i9100_sd_io io = { m, read32, write32, read16, write16, read8, write8, delay_us, now_ns, 2000U };
    i9100_sd_init(c, &io);
}

int main(void) {
    alarm(10);
    struct ProbeModel m;
    struct i9100_sd_card c;

    /* Case 1: 4-bit + CMD6 High-Speed (div=1, 50 MHz) happy path */
    init_model(&m, &c);
    assert(i9100_sd_probe(&c) == I9100_SD_OK);
    assert(c.ready == 1 && c.bus_width == 4U && c.hs_mode == 1U && c.clock_div == 1U);
    assert((m.regs[0x28] & 0x06U) == 0x06U && m.card_width == 4U);
    assert(m.acmd6_4bit_cnt == 1U && m.acmd6_1bit_cnt == 0U && m.cmd6_hs_cnt == 1U);

    /* Case 2: ACMD6(2) command timeout -> auto fallback to 1-bit, probe succeeds */
    init_model(&m, &c);
    m.fail_acmd6_4bit = 1;
    assert(i9100_sd_probe(&c) == I9100_SD_OK);
    assert(c.ready == 1 && c.bus_width == 1U && c.hs_mode == 0U && c.clock_div == 2U);
    assert((m.regs[0x28] & 0x06U) == 0x00U && m.card_width == 1U);
    assert(m.acmd6_4bit_cnt == 1U && m.acmd6_1bit_cnt == 1U && m.cmd6_hs_cnt == 0U);

    /* Case 3: 4-bit MBR byte mismatch -> CMD55+ACMD6(0) + clear R_HOST bit 1 -> 1-bit PASS */
    init_model(&m, &c);
    m.corrupt_4bit_mbr = 1;
    assert(i9100_sd_probe(&c) == I9100_SD_OK);
    assert(c.ready == 1 && c.bus_width == 1U && c.hs_mode == 0U && c.clock_div == 2U);
    assert((m.regs[0x28] & 0x06U) == 0x00U && m.card_width == 1U);
    assert(m.acmd6_4bit_cnt == 1U && m.acmd6_1bit_cnt == 1U);

    /* Case 4: 4-bit FAT VBR byte mismatch -> CMD55+ACMD6(0) + clear R_HOST bit 1 -> 1-bit PASS */
    init_model(&m, &c);
    m.corrupt_4bit_vbr = 1;
    assert(i9100_sd_probe(&c) == I9100_SD_OK);
    assert(c.ready == 1 && c.bus_width == 1U && c.hs_mode == 0U && c.clock_div == 2U);
    assert((m.regs[0x28] & 0x06U) == 0x00U && m.card_width == 1U);
    assert(m.acmd6_4bit_cnt == 1U && m.acmd6_1bit_cnt == 1U);

    /* Case 5: 4-bit passes slow 3/3 verify but fails all transfer dividers -> 1-bit fallback PASS */
    init_model(&m, &c);
    m.fail_4bit_all_calib = 1;
    assert(i9100_sd_probe(&c) == I9100_SD_OK);
    assert(c.ready == 1 && c.bus_width == 1U && c.hs_mode == 0U && c.clock_div == 2U);
    assert((m.regs[0x28] & 0x06U) == 0x00U && m.card_width == 1U);
    assert(m.acmd6_4bit_cnt == 1U && m.acmd6_1bit_cnt == 1U);

    /* Case 6: wait_irq fast-spin (<512 polls => 0 delay_us; >512 polls => falls back to delay_us(10)) */
    init_model(&m, &c);
    assert(i9100_sd_probe(&c) == I9100_SD_OK);
    uint8_t buf[516];
    m.delay_calls = 0;
    m.read_ready_delay_polls = 64U;
    assert(i9100_sd_read512(&c, 0, buf + 1) == I9100_SD_OK); /* unaligned buffer + 4-word unroll */
    assert(m.delay_calls == 0U);
    assert(memcmp(buf + 1, m.mbr, 512) == 0);

    m.delay_calls = 0;
    m.read_ready_delay_polls = 520U;
    assert(i9100_sd_read512(&c, FAT_VBR_LBA, buf) == I9100_SD_OK); /* aligned buffer */
    assert(m.delay_calls == 6U); /* 520 - 1 (CMD_DONE) - 512 (fast spins) - 1 (ready poll) = 6 */
    assert(memcmp(buf, m.vbr, 512) == 0);

    /* Case 7: CMD6 HS command timeout -> stays 4-bit, hs_mode=0, R_HOST bit 2=0, div=2 */
    init_model(&m, &c);
    m.fail_cmd6_hs = 1;
    assert(i9100_sd_probe(&c) == I9100_SD_OK);
    assert(c.ready == 1 && c.bus_width == 4U && c.hs_mode == 0U && c.clock_div == 2U);
    assert((m.regs[0x28] & 0x06U) == 0x02U && m.cmd6_hs_cnt == 1U);

    /* Case 8: CMD6 HS unsupported by card -> stays 4-bit, hs_mode=0, R_HOST bit 2=0, div=2 */
    init_model(&m, &c);
    m.cmd6_hs_unsupported = 1;
    assert(i9100_sd_probe(&c) == I9100_SD_OK);
    assert(c.ready == 1 && c.bus_width == 4U && c.hs_mode == 0U && c.clock_div == 2U);
    assert((m.regs[0x28] & 0x06U) == 0x02U && m.cmd6_hs_cnt == 1U);

    /* Case 9: CMD6 HS succeeds, div=1 MBR/VBR verify fails -> clears R_HOST bit 2, hs_mode=0, falls back to div=2 */
    init_model(&m, &c);
    m.corrupt_div1_mbr = 1;
    assert(i9100_sd_probe(&c) == I9100_SD_OK);
    assert(c.ready == 1 && c.bus_width == 4U && c.hs_mode == 0U && c.clock_div == 2U);
    assert((m.regs[0x28] & 0x06U) == 0x02U && m.cmd6_hs_cnt == 1U);

    init_model(&m, &c);
    m.corrupt_div1_vbr = 1;
    assert(i9100_sd_probe(&c) == I9100_SD_OK);
    assert(c.ready == 1 && c.bus_width == 4U && c.hs_mode == 0U && c.clock_div == 2U);
    assert((m.regs[0x28] & 0x06U) == 0x02U && m.cmd6_hs_cnt == 1U);

    puts("PASS i9100_sd_4bit_probe: 9/9 cases (4-bit+HS div=1 OK, CMD6 fail/unsup -> div=2, div=1 MBR/VBR -> div=2, ACMD6/1-bit fallback, fast-spin, 4-word FIFO)");
    return 0;
}
"""

def main():
    with tempfile.TemporaryDirectory(prefix="i9100-sd4bit-") as td:
        tmp = Path(td)
        (tmp / "kern").mkdir()
        (tmp / "kern/debug.h").write_text(
            "#include <stdarg.h>\nstatic inline int kprintf(const char *f, ...) { (void)f; return 0; }\n",
            encoding="utf-8",
        )
        src = tmp / "test_sd4bit.c"
        src.write_text(HARNESS, encoding="utf-8")
        exe = tmp / "test_sd4bit"
        cc = [
            "clang", "-std=c99", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
            "-fno-pie", "-no-pie", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            "-DBOARD_CONFIG_EXYNOS4210_I9100=1",
            "-I" + str(tmp), "-I" + str(PLATFORM),
            str(PLATFORM / "i9100_sdmmc.c"), str(src), "-o", str(exe),
        ]
        r = subprocess.run(cc, capture_output=True, text=True)
        if r.returncode != 0:
            print(r.stdout + r.stderr, file=sys.stderr)
            r.check_returncode()
        r = subprocess.run([str(exe)], capture_output=True, text=True)
        if r.returncode != 0:
            print(r.stdout + r.stderr, file=sys.stderr)
            r.check_returncode()
        print(r.stdout.strip())

if __name__ == "__main__":
    main()
