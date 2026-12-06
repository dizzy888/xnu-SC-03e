#!/usr/bin/env python3
"""Host unit test for Wave 31A-1 HFS 32 KiB multi-sector coalescing + leo_cow boundaries."""
import os, sys, subprocess, tempfile
from pathlib import Path

if os.environ.get("I9100_CPU_CAPPED") != "1":
    os.execvpe(
        "taskset",
        ["taskset", "-c", "0-13", "nice", "-n10", "ionice", "-c2", "-n7", sys.executable, "-B", __file__],
        dict(os.environ, I9100_CPU_CAPPED="1"),
    )

repo = Path(__file__).resolve().parents[1]
drv = repo / "iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform"

code = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fat_locator.h"
#include "leo_cow.h"

#define DISK_SECTORS 512U
#define IMAGE_SECTORS 256U
#define MULTI_MAX 64U

static uint8_t raw_disk[DISK_SECTORS][512];
static uint8_t oracle_img[IMAGE_SECTORS][512];
static unsigned multi_calls = 0, single_calls = 0, multi_sectors_total = 0;

static struct fl32_image img;
static struct fl32_extent exts[3];
static leo_cow cow;
static uint8_t cow_arena[16 * 4096];
static leo_cow_entry cow_entries[64];
static uint32_t cow_pending[16];

static int read_base_512(void *cookie, uint64_t logical, uint8_t out[512])
{
    (void)cookie;
    uint64_t phys = 0; uint32_t run = 0;
    if (fl32_translate(&img, exts, 3, logical, &phys, &run) != FL32_OK) return -1;
    single_calls++;
    memcpy(out, raw_disk[phys], 512);
    return 0;
}

static int read_phys_multi(uint64_t phys, uint32_t n, uint8_t *dst)
{
    assert(n >= 2U && n <= MULTI_MAX && phys + n <= DISK_SECTORS);
    multi_calls++;
    multi_sectors_total += n;
    memcpy(dst, raw_disk[phys], (size_t)n * 512U);
    return 0;
}

/* Exact mirror of IOS7LeoHFSFile::doAsyncReadWrite() read coalescing logic */
static int hfs_coalesced_read(uint64_t block, uint64_t count, uint8_t *out)
{
    uint64_t index = 0, completed = 0;
    uint8_t bytes[512];
    while (index < count) {
        uint64_t logical = block + index;
        uint64_t rem = count - index;
        if (rem > 1U && !leo_cow_has_sector(&cow, logical)) {
            uint32_t maxRun = rem > MULTI_MAX ? MULTI_MAX : (uint32_t)rem;
            uint32_t cowFree = 0;
            while (cowFree < maxRun && !leo_cow_has_sector(&cow, logical + cowFree)) {
                uint32_t pageRem = 8U - (uint32_t)((logical + cowFree) & 7U);
                cowFree += (cowFree + pageRem <= maxRun) ? pageRem : (maxRun - cowFree);
            }
            uint64_t physical = 0; uint32_t run = 0;
            assert(fl32_translate(&img, exts, 3, logical, &physical, &run) == FL32_OK);
            uint32_t n = cowFree < run ? cowFree : run;
            if (n > 1U) {
                assert(read_phys_multi(physical, n, out + completed) == 0);
                completed += (uint64_t)n * 512U;
                index += n;
                continue;
            }
        }
        assert(leo_cow_read_sector(&cow, logical, bytes) == LEO_COW_OK);
        memcpy(out + completed, bytes, 512);
        completed += 512;
        index++;
    }
    return 0;
}

static void write_sector_both(uint64_t logical, uint8_t tag)
{
    uint8_t buf[512];
    for (unsigned i = 0; i < 512; i++) buf[i] = (uint8_t)(tag ^ (i & 0xffU));
    assert(leo_cow_prepare_write(&cow, logical, 1) == LEO_COW_OK);
    assert(leo_cow_write_prepared_sector(&cow, logical, buf) == LEO_COW_OK);
    memcpy(oracle_img[logical], buf, 512);
}

int main(void)
{
    memset(&img, 0, sizeof(img));
    img.magic = FL32_IMAGE_MAGIC;
    img.extent_count = 3;
    img.image_sectors = IMAGE_SECTORS;
    img.file_bytes = (uint64_t)IMAGE_SECTORS * 512ULL;
    img.card_sectors = DISK_SECTORS;
    img.partition_lba = 0;
    img.partition_sectors = DISK_SECTORS;
    img.data_lba = 0;

    /* Fragmented 3-extent layout:
     * Extent 0: logical [0..39]    -> phys [100..139] (40 sectors)
     * Extent 1: logical [40..167]  -> phys [300..427] (128 sectors)
     * Extent 2: logical [168..255] -> phys [200..287] (88 sectors) */
    exts[0] = (struct fl32_extent){ 100, 0, 40 };
    exts[1] = (struct fl32_extent){ 300, 40, 128 };
    exts[2] = (struct fl32_extent){ 200, 168, 88 };

    for (uint32_t s = 0; s < DISK_SECTORS; s++)
        for (uint32_t b = 0; b < 512; b++)
            raw_disk[s][b] = (uint8_t)((s * 37U + b * 13U) & 0xffU);
    for (uint32_t l = 0; l < IMAGE_SECTORS; l++) {
        uint64_t p = 0; uint32_t r = 0;
        assert(fl32_translate(&img, exts, 3, l, &p, &r) == FL32_OK);
        memcpy(oracle_img[l], raw_disk[p], 512);
    }

    assert(leo_cow_init(&cow, IMAGE_SECTORS, 16, 64, cow_arena, cow_entries, cow_pending, NULL, read_base_512) == LEO_COW_OK);

    uint8_t buf[IMAGE_SECTORS * 512];

    /* Case 1: Pure uncached 128-sector read inside Extent 1 -> exactly 2x 64-sector CMD18 calls */
    multi_calls = single_calls = multi_sectors_total = 0;
    assert(hfs_coalesced_read(40, 128, buf) == 0);
    assert(multi_calls == 2U && multi_sectors_total == 128U && single_calls == 0U);
    assert(memcmp(buf, oracle_img[40], 128U * 512U) == 0);

    /* Case 2: Read spanning Extent 0 (40s) + Extent 1 (24s) = 64s -> 2 multi calls (40 + 24) */
    multi_calls = single_calls = multi_sectors_total = 0;
    assert(hfs_coalesced_read(0, 64, buf) == 0);
    assert(multi_calls == 2U && multi_sectors_total == 64U && single_calls == 0U);
    assert(memcmp(buf, oracle_img[0], 64U * 512U) == 0);

    /* Case 3: Dirty COW page in middle (sector 20 -> COW page [16..23]), plus sector 63 -> COW page [56..63] */
    write_sector_both(20, 0xA5);
    write_sector_both(63, 0x5A);
    assert(leo_cow_has_sector(&cow, 16) && leo_cow_has_sector(&cow, 23));
    assert(!leo_cow_has_sector(&cow, 15) && !leo_cow_has_sector(&cow, 24));

    /* Read [0..64):
     * [0..15]  = 16s multi (Extent 0)
     * [16..23] = 8s COW (0 base reads)
     * [24..39] = 16s multi (Extent 0 end)
     * [40..55] = 16s multi (Extent 1 start)
     * [56..63] = 8s COW (0 base reads) */
    multi_calls = single_calls = multi_sectors_total = 0;
    assert(hfs_coalesced_read(0, 64, buf) == 0);
    assert(multi_calls == 3U && multi_sectors_total == 48U && single_calls == 0U);
    assert(memcmp(buf, oracle_img[0], 64U * 512U) == 0);

    /* Case 4: Unaligned start (sector 19, inside COW page [16..23]) across full image */
    write_sector_both(0, 0xC3);
    write_sector_both(167, 0x3C); /* last sector of Extent 1 -> COW page [160..167] */
    multi_calls = single_calls = multi_sectors_total = 0;
    assert(hfs_coalesced_read(0, IMAGE_SECTORS, buf) == 0);
    assert(multi_calls > 0U && multi_sectors_total == (IMAGE_SECTORS - 32U) && single_calls == 0U);
    assert(memcmp(buf, oracle_img[0], (size_t)IMAGE_SECTORS * 512U) == 0);

    /* Case 5: Single-sector read (count=1) falls back cleanly */
    multi_calls = single_calls = multi_sectors_total = 0;
    assert(hfs_coalesced_read(10, 1, buf) == 0);
    assert(multi_calls == 0U && single_calls == 1U);
    assert(memcmp(buf, oracle_img[10], 512U) == 0);

    printf("PASS i9100_hfs_multi_cow: 5/5 cases bit-exact (extent-split + COW start/mid/end + unaligned)\n");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as td:
    cpath = Path(td) / "test_hfs_multi_cow.c"
    binpath = Path(td) / "test_hfs_multi_cow"
    cpath.write_text(code)
    subprocess.run(
        ["clang", "-O2", "-Wall", "-Wextra", "-Werror", "-I" + str(drv),
         str(cpath), str(drv / "leo_cow.c"), str(drv / "fat_locator.c"), "-o", str(binpath)],
        check=True,
    )
    r = subprocess.run([str(binpath)], check=True, text=True, capture_output=True)
    print(r.stdout.strip())
