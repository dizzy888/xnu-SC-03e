/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_GPS_H
#define I9100_GPS_H
/* Wave 123B: GT-I9100 SiRFstarIV GSD4t GPS driver core & NMEA-0183 parser.
 * Hardware truth (Exynos 4210 / Samsung U1):
 *   - UART1 @ 0x13810000 (GIC SPI 53 / INTID 85, 115200 8N1, GPA0[4..7])
 *   - GPS_PWR_EN = GPE0[3] (active high)
 *   - GPS_nRST   = GPE0[4] (active low reset, high = run)
 * Pure integer fixed-point (microdegrees / millimeters), zero VFP/NEON. */

#include <stdint.h>
#ifndef KERNEL
#include <stddef.h>
#endif

#define I9100_GPS_DIAG_MAGIC    0x31535047U /* "GPS1" */
#define I9100_GPS_DIAG_VERSION  1U
#define I9100_GPS_UART1_PA      0x13810000U
#define I9100_GPS_UART1_INTID   85U
#define I9100_GPS_BAUD_DEFAULT  115200U

#define I9100_GPS_STATE_OFF     0U
#define I9100_GPS_STATE_BOUND   1U
#define I9100_GPS_STATE_ACTIVE  2U
#define I9100_GPS_STATE_FAULT   3U

struct i9100_gps_fix {
	uint32_t valid;         /* 1 = valid fix (GGA quality > 0 or RMC 'A') */
	uint32_t sentences_ok;  /* checksum-verified NMEA sentences parsed */
	uint32_t checksum_err;  /* rejected NMEA sentences */
	uint32_t satellites;    /* satellites in use (GGA field 7) */
	int32_t  lat_udeg;      /* signed microdegrees (e.g. 22543100 = 22.543100 N) */
	int32_t  lon_udeg;      /* signed microdegrees (e.g. 114057900 = 114.057900 E) */
	int32_t  alt_mm;        /* altitude in millimeters (GGA field 9) */
	uint32_t utc_hhmmss;    /* UTC time HHMMSS integer */
};

struct i9100_gps_diag {
	uint32_t magic;            /* 0x00: "GPS1" */
	uint32_t version;          /* 0x04: 1 */
	uint32_t boot_arg_present; /* 0x08 */
	uint32_t boot_arg_value;   /* 0x0C */
	uint32_t state;            /* 0x10: I9100_GPS_STATE_* */
	uint32_t stage;            /* 0x14: 0..6 */
	int32_t  last_error;       /* 0x18: 0=OK */
	uint32_t uart_pa;          /* 0x1C: 0x13810000 */
	struct i9100_gps_fix fix;  /* 0x20..0x3F */
};

static inline int i9100_gps_hex_nibble(char c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	return -1;
}

/* Verify NMEA-0183 sentence "$...*XX" checksum. Returns 1 if valid, 0 otherwise. */
static inline int i9100_gps_nmea_verify_checksum(const char *line, size_t len)
{
	if (!line || len < 6U || line[0] != '$') return 0;
	size_t star = 0U;
	uint8_t x = 0U;
	for (size_t i = 1U; i < len; i++) {
		if (line[i] == '*') {
			star = i;
			break;
		}
		x ^= (uint8_t)line[i];
	}
	if (star == 0U || star + 2U >= len) return 0;
	int hi = i9100_gps_hex_nibble(line[star + 1U]);
	int lo = i9100_gps_hex_nibble(line[star + 2U]);
	if (hi < 0 || lo < 0) return 0;
	return x == (uint8_t)((hi << 4) | lo);
}

/* Parse NMEA DDMM.MMMM (deg_digits=2) or DDDMM.MMMM (deg_digits=3) into microdegrees. */
static inline int i9100_gps_parse_coord_udeg(const char *s, size_t n, int deg_digits, char hemi, int32_t *out)
{
	if (!s || !out || n < (size_t)(deg_digits + 2)) return 0;
	int32_t deg = 0;
	for (int i = 0; i < deg_digits; i++) {
		if (s[i] < '0' || s[i] > '9') return 0;
		deg = deg * 10 + (s[i] - '0');
	}
	int32_t min_int = 0;
	if (s[deg_digits] < '0' || s[deg_digits] > '9' ||
	    s[deg_digits + 1] < '0' || s[deg_digits + 1] > '9') return 0;
	min_int = (s[deg_digits] - '0') * 10 + (s[deg_digits + 1] - '0');
	int32_t min_frac = 0;
	int32_t scale = 100000; /* 1e5 -> 6 decimal places in microminutes */
	size_t p = (size_t)(deg_digits + 2);
	if (p < n && s[p] == '.') {
		p++;
		while (p < n && scale >= 1) {
			if (s[p] < '0' || s[p] > '9') break;
			min_frac += (s[p] - '0') * scale;
			scale /= 10;
			p++;
		}
	}
	/* microdegrees = deg * 1_000_000 + (min_int * 1_000_000 + min_frac) / 60 */
	int64_t total_umin = (int64_t)min_int * 1000000LL + (int64_t)min_frac;
	int64_t udeg = (int64_t)deg * 1000000LL + (total_umin + 30LL) / 60LL;
	if (hemi == 'S' || hemi == 'W') udeg = -udeg;
	else if (hemi != 'N' && hemi != 'E') return 0;
	*out = (int32_t)udeg;
	return 1;
}

static inline uint32_t i9100_gps_parse_u32(const char *s, size_t n)
{
	uint32_t v = 0U;
	for (size_t i = 0U; i < n; i++) {
		if (s[i] < '0' || s[i] > '9') break;
		v = v * 10U + (uint32_t)(s[i] - '0');
	}
	return v;
}

/* Parse altitude meters (e.g. "45.2" or "-3.5") into millimeters. */
static inline int32_t i9100_gps_parse_alt_mm(const char *s, size_t n)
{
	if (!s || n == 0U) return 0;
	int neg = 0;
	size_t i = 0U;
	if (s[0] == '-') { neg = 1; i = 1U; }
	int32_t whole = 0;
	while (i < n && s[i] >= '0' && s[i] <= '9') {
		whole = whole * 10 + (s[i] - '0');
		i++;
	}
	int32_t frac_mm = 0;
	if (i < n && s[i] == '.') {
		i++;
		int32_t mul = 100;
		while (i < n && mul >= 1 && s[i] >= '0' && s[i] <= '9') {
			frac_mm += (s[i] - '0') * mul;
			mul /= 10;
			i++;
		}
	}
	int32_t mm = whole * 1000 + frac_mm;
	return neg ? -mm : mm;
}

/* Parse a single NMEA-0183 sentence ($GPGGA / $GNGGA) into struct i9100_gps_fix. */
static inline int i9100_gps_nmea_feed(struct i9100_gps_fix *fix, const char *line, size_t len)
{
	if (!fix || !line) return 0;
	if (!i9100_gps_nmea_verify_checksum(line, len)) {
		fix->checksum_err++;
		return 0;
	}
	fix->sentences_ok++;
	/* Split fields up to '*' (max 15 fields) */
	const char *f[16];
	size_t flen[16];
	unsigned nf = 0U;
	size_t start = 1U;
	for (size_t i = 1U; i < len && nf < 16U; i++) {
		if (line[i] == ',' || line[i] == '*') {
			f[nf] = line + start;
			flen[nf] = i - start;
			nf++;
			start = i + 1U;
			if (line[i] == '*') break;
		}
	}
	if (nf < 10U || flen[0] != 5U) return 1;
	/* Match *GGA (GPGGA / GNGGA) */
	if (f[0][2] == 'G' && f[0][3] == 'G' && f[0][4] == 'A') {
		uint32_t qual = i9100_gps_parse_u32(f[6], flen[6]);
		fix->utc_hhmmss = i9100_gps_parse_u32(f[1], flen[1]);
		fix->satellites = i9100_gps_parse_u32(f[7], flen[7]);
		if (qual > 0U && flen[3] >= 1U && flen[5] >= 1U) {
			int32_t lat = 0, lon = 0;
			if (i9100_gps_parse_coord_udeg(f[2], flen[2], 2, f[3][0], &lat) &&
			    i9100_gps_parse_coord_udeg(f[4], flen[4], 3, f[5][0], &lon)) {
				fix->lat_udeg = lat;
				fix->lon_udeg = lon;
				fix->alt_mm = i9100_gps_parse_alt_mm(f[9], flen[9]);
				fix->valid = 1U;
			}
		} else {
			fix->valid = 0U;
		}
	}
	return 1;
}

static inline void i9100_gps_boot_contract_init(volatile struct i9100_gps_diag *d,
                                                int boot_arg_present, uint32_t boot_arg_value)
{
	if (!d) return;
	d->magic = I9100_GPS_DIAG_MAGIC;
	d->version = I9100_GPS_DIAG_VERSION;
	d->boot_arg_present = boot_arg_present ? 1U : 0U;
	d->boot_arg_value = boot_arg_present ? boot_arg_value : 0U;
	d->uart_pa = I9100_GPS_UART1_PA;
	d->last_error = 0;
	if (!boot_arg_present || boot_arg_value == 0U) {
		d->state = I9100_GPS_STATE_OFF;
		d->stage = 0U;
		return;
	}
	d->state = I9100_GPS_STATE_BOUND;
	d->stage = 6U;
}

#endif /* I9100_GPS_H */
