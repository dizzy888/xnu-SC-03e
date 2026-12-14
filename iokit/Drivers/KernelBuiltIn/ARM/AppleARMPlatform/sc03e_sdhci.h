/* SC-03E removable SDHCI2, read-only PIO. See docs/SC03E-BRINGUP.md. */
#ifndef SC03E_SDHCI_H
#define SC03E_SDHCI_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum sc03e_sd_region { SC03E_SD_HOST, SC03E_SD_CMU, SC03E_SD_GPIO };
enum sc03e_sd_result {
    SC03E_SD_OK = 0, SC03E_SD_TIMEOUT = -1, SC03E_SD_IO = -2,
    SC03E_SD_NOCARD = -3, SC03E_SD_UNSUPPORTED = -4, SC03E_SD_RANGE = -5
};
struct sc03e_sd_io {
    void *cookie;
    uint32_t (*read32)(void *, unsigned region, unsigned reg);
    uint16_t (*read16)(void *, unsigned reg);
    void (*write32)(void *, unsigned region, unsigned reg, uint32_t);
    void (*write16)(void *, unsigned reg, uint16_t);
    void (*write8)(void *, unsigned reg, uint8_t);
    void (*delay_us)(void *, unsigned us);
};
struct sc03e_sd_card {
    struct sc03e_sd_io io;
    uint64_t sectors;
    uint32_t rca, ocr, csd[4], response, commands;
    uint16_t status, error;
    unsigned last_command;
    const char *stage;
    int ready;
};
/* Only SD v2 block-addressed cards are supported in the first hardware probe.
 * The caller maps exactly HOST=12530000, CMU=1003c000, GPIO=11000000,
 * each 4 KiB. The eMMC DWMMC host is never mapped or scanned.
 * Clock source is the vendor board's 24 MHz xusbxti (SRC_FSYS mmc2=1).
 * PMIC regulator state is inherited; this PAL does not program the PMIC.
 * All polling is bounded. A nonzero return leaves ready=0. */
int sc03e_sd_probe(struct sc03e_sd_card *);
int sc03e_sd_read(struct sc03e_sd_card *, uint64_t lba, uint8_t *, uint32_t count);
#ifdef __cplusplus
}
#endif
#endif
