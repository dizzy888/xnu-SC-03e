#!/usr/bin/env python3
"""Host unit test (ASan/UBSan) for Wave 123B GT-I9100 GPS driver core & NMEA-0183 parser."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

if os.environ.get("I9100_CPU_CAPPED") != "1":
    os.execvpe(
        "taskset",
        ["taskset", "-c", "0-13", "nice", "-n10", "ionice", "-c2", "-n7",
         sys.executable, "-B", __file__],
        dict(os.environ, I9100_CPU_CAPPED="1"),
    )

repo = Path(__file__).resolve().parents[1]

code = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "i9100_gps.h"

int main(void) {
    struct i9100_gps_diag d;
    memset(&d, 0, sizeof(d));

    /* 1. Default OFF */
    i9100_gps_boot_contract_init(&d, 0, 0);
    assert(d.magic == I9100_GPS_DIAG_MAGIC && d.state == I9100_GPS_STATE_OFF && d.stage == 0U);

    /* 2. Enabled contract BOUND */
    i9100_gps_boot_contract_init(&d, 1, 1);
    assert(d.state == I9100_GPS_STATE_BOUND && d.stage == 6U && d.uart_pa == 0x13810000U && d.last_error == 0);

    /* 3. Valid $GPGGA fix (Shenzhen ~22.543100 N, 114.057900 E, alt 45.2m, 8 sats) */
    const char *gga = "$GPGGA,123519,2232.5860,N,11403.4740,E,1,08,0.9,45.2,M,0.0,M,,*47";
    struct i9100_gps_fix fix;
    memset(&fix, 0, sizeof(fix));
    assert(i9100_gps_nmea_feed(&fix, gga, strlen(gga)) == 1);
    assert(fix.valid == 1U && fix.sentences_ok == 1U && fix.checksum_err == 0U);
    assert(fix.utc_hhmmss == 123519U && fix.satellites == 8U);
    assert(fix.lat_udeg >= 22543099 && fix.lat_udeg <= 22543101);
    assert(fix.lon_udeg >= 114057899 && fix.lon_udeg <= 114057901);
    assert(fix.alt_mm == 45200);

    /* 4. Bad checksum rejected */
    const char *bad = "$GPGGA,123519,2232.5860,N,11403.4740,E,1,08,0.9,45.2,M,0.0,M,,*48";
    assert(i9100_gps_nmea_feed(&fix, bad, strlen(bad)) == 0);
    assert(fix.checksum_err == 1U && fix.sentences_ok == 1U);

    /* 5. South/West negative hemisphere + negative altitude */
    const char *sw = "$GNGGA,010203,3352.1280,S,15112.5580,W,2,11,0.7,-3.5,M,0.0,M,,*4E";
    assert(i9100_gps_nmea_feed(&fix, sw, strlen(sw)) == 1);
    assert(fix.valid == 1U && fix.lat_udeg < -33868000 && fix.lon_udeg < -151209000 && fix.alt_mm == -3500);

    printf("PASS i9100_gps (5/5 cases: contract OFF/BOUND, NMEA checksum, GPGGA/GNGGA fixed-point udeg/mm)\n");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as td:
    src = Path(td) / "test_gps.c"
    exe = Path(td) / "test_gps"
    src.write_text(code, encoding="utf-8")
    subprocess.run(
        ["clang", "-O2", "-Wall", "-Wextra", "-Werror",
         "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
         "-I" + str(repo / "pexpert/arm"), str(src), "-o", str(exe)],
        check=True,
    )
    r = subprocess.run([str(exe)], text=True, capture_output=True)
    if r.returncode != 0:
        sys.stderr.write(r.stderr)
        sys.exit(r.returncode)
    print(r.stdout.strip())
