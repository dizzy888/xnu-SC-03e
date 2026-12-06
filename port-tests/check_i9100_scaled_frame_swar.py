#!/usr/bin/env python3
"""Host unit test & benchmark for Wave 30B pure-integer SWAR i9100_expand_canvas."""
import os, sys, subprocess, tempfile
from pathlib import Path

if os.environ.get("I9100_CPU_CAPPED") != "1":
    os.execvpe(
        "taskset",
        ["taskset", "-c", "0-13", "nice", "-n10", "ionice", "-c2", "-n7", sys.executable, "-B", __file__],
        dict(os.environ, I9100_CPU_CAPPED="1"),
    )

repo = Path(__file__).resolve().parents[1]

code = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "i9100_scaled_frame.h"

static int expand_canvas_prev_linebuf(volatile uint32_t *destination, const uint8_t *source,
 uint32_t bytes, uint32_t stride)
{
 if (!destination || !source || (((uintptr_t)destination | (uintptr_t)source) & 3U) || stride < 1440U || (stride & 3U) ||
     (uint64_t)stride * 599U + 1440U > bytes) return 0;
 uint32_t line[480];
 for (unsigned y = 0; y < 800; y++) {
  unsigned py = y * 3U, sy = py >> 2, wy = py & 3U, ny = sy < 599 ? sy + 1 : sy;
  const uint32_t *a = (const uint32_t *)(source + (uint64_t)sy * stride);
  const uint32_t *b = (const uint32_t *)(source + (uint64_t)ny * stride);
  uint32_t *out = line;
  if (wy == 0U) {
   for (unsigned s = 0; s < 357U; s += 3U, out += 4U) {
    uint32_t a0 = a[s], a1 = a[s + 1U], a2 = a[s + 2U], a3 = a[s + 3U];
    out[0] = a0;
    out[1] = i9100_blend2h(a0, a1, 3U);
    out[2] = i9100_blend2h(a1, a2, 2U);
    out[3] = i9100_blend2h(a2, a3, 1U);
   }
   uint32_t a0 = a[357], a1 = a[358], a2 = a[359];
   out[0] = a0;
   out[1] = i9100_blend2h(a0, a1, 3U);
   out[2] = i9100_blend2h(a1, a2, 2U);
   out[3] = i9100_blend2h(a2, a2, 1U);
  } else {
   for (unsigned s = 0; s < 357U; s += 3U, out += 4U) {
    uint32_t a0 = a[s], a1 = a[s + 1U], a2 = a[s + 2U], a3 = a[s + 3U];
    uint32_t b0 = b[s], b1 = b[s + 1U], b2 = b[s + 2U], b3 = b[s + 3U];
    out[0] = i9100_blend4(a0, a1, b0, b1, 0U, wy);
    out[1] = i9100_blend4(a0, a1, b0, b1, 3U, wy);
    out[2] = i9100_blend4(a1, a2, b1, b2, 2U, wy);
    out[3] = i9100_blend4(a2, a3, b2, b3, 1U, wy);
   }
   uint32_t a0 = a[357], a1 = a[358], a2 = a[359];
   uint32_t b0 = b[357], b1 = b[358], b2 = b[359];
   out[0] = i9100_blend4(a0, a1, b0, b1, 0U, wy);
   out[1] = i9100_blend4(a0, a1, b0, b1, 3U, wy);
   out[2] = i9100_blend4(a1, a2, b1, b2, 2U, wy);
   out[3] = i9100_blend4(a2, a2, b2, b2, 1U, wy);
  }
  __builtin_memcpy((void *)(uintptr_t)(destination + y * 480U), line, sizeof(line));
 }
 return 1;
}

static uint32_t rng_state = 0x1234567U;
static uint32_t xr(void) { rng_state ^= rng_state << 13; rng_state ^= rng_state >> 17; rng_state ^= rng_state << 5; return rng_state; }
static volatile uint32_t sink;

static double now_ns(void) {
 struct timespec ts;
 clock_gettime(CLOCK_MONOTONIC, &ts);
 return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

int main(void) {
 unsigned max_lsb_err = 0;
 unsigned long long total_px = 0;
 for (unsigned choice = 0; choice < 2; choice++) {
  unsigned stride = choice ? 1472U : 1440U;
  size_t size = (size_t)stride * 599U + 1440U;
  uint32_t *src = calloc(1, size + 128);
  uint32_t *raw_swar = malloc(1536000 + 128);
  uint32_t *raw_prev = malloc(1536000 + 128);
  assert(src && raw_swar && raw_prev);
  uint32_t *dst_swar = raw_swar + 16;
  uint32_t *dst_prev = raw_prev + 16;
  for (unsigned y = 0; y < 600; y++)
   for (unsigned x = 0; x < 360; x++)
    src[((size_t)y * stride) / 4 + x] = xr();
  for (unsigned n = 0; n < (1536000 + 128) / 4; n++) raw_swar[n] = raw_prev[n] = 0xa5a5a5a5U;
  assert(i9100_expand_canvas(dst_swar, (const uint8_t *)src, (uint32_t)size, stride));
  assert(expand_canvas_prev_linebuf(dst_prev, (const uint8_t *)src, (uint32_t)size, stride));
  for (unsigned i = 0; i < 384000; i++) {
   uint32_t a = dst_swar[i], b = dst_prev[i];
   if (a != b) {
    for (unsigned ch = 0; ch < 4; ch++) {
     int da = (int)((a >> (ch * 8)) & 255U);
     int db = (int)((b >> (ch * 8)) & 255U);
     unsigned err = (unsigned)(da > db ? da - db : db - da);
     if (err > max_lsb_err) max_lsb_err = err;
    }
   }
   total_px++;
  }
  assert(max_lsb_err == 0);
  for (unsigned n = 0; n < 16; n++)
   assert(raw_swar[n] == 0xa5a5a5a5U && raw_swar[16 + 384000 + n] == 0xa5a5a5a5U);
  /* Edge & bounds guards */
  uint32_t first = dst_swar[0];
  assert(!i9100_expand_canvas(dst_swar, (const uint8_t *)src, (uint32_t)size - 1U, stride) && dst_swar[0] == first);
  assert(!i9100_expand_canvas(dst_swar, (const uint8_t *)src, (uint32_t)size, 1436U));
  assert(!i9100_expand_canvas(dst_swar, (const uint8_t *)src + 1, (uint32_t)size, stride));
  assert(!i9100_expand_canvas(src, (const uint8_t *)src, (uint32_t)size, stride));
  assert(!i9100_expand_canvas(NULL, (const uint8_t *)src, (uint32_t)size, stride));

  if (choice == 0) {
   double t_prev = 0.0, t_swar = 0.0;
   for (int it = 0; it < 80; it++) {
    double t0 = now_ns();
    assert(expand_canvas_prev_linebuf(dst_prev, (const uint8_t *)src, (uint32_t)size, stride));
    t_prev += now_ns() - t0;
    sink ^= dst_prev[it];
    t0 = now_ns();
    assert(i9100_expand_canvas(dst_swar, (const uint8_t *)src, (uint32_t)size, stride));
    t_swar += now_ns() - t0;
    sink ^= dst_swar[it];
   }
   printf("PASS i9100_scaled_frame_swar: %llu px max_lsb_err=%u prev_avg_us=%.1f swar_avg_us=%.1f speedup_vs_prev=%.2fx\n",
          total_px, max_lsb_err, (t_prev / 80.0) / 1e3, (t_swar / 80.0) / 1e3, t_prev / t_swar);
  }
  free(src); free(raw_swar); free(raw_prev);
 }
 return 0;
}
"""

with tempfile.TemporaryDirectory() as td:
    cpath = Path(td) / "test_swar.c"
    binpath = Path(td) / "test_swar"
    cpath.write_text(code)
    # Compile at -O1 to match kernel CFLAGS_RELEASEARM=-O1
    subprocess.run(
        ["clang", "-O1", "-Wall", "-Wextra", "-Werror", "-I" + str(repo / "pexpert/arm"), str(cpath), "-o", str(binpath)],
        check=True,
    )
    r = subprocess.run([str(binpath)], check=True, text=True, capture_output=True)
    print(r.stdout.strip())
