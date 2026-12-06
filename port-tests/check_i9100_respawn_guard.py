#!/usr/bin/env python3
"""Host unit test for Wave 29B/30B passd/atc/voiced respawn storm guard."""
import os, sys, subprocess, tempfile
from pathlib import Path

if os.environ.get("I9100_CPU_CAPPED") != "1":
    os.execvpe(
        "taskset",
        ["taskset", "-c", "0-13", "nice", "-n10", "ionice", "-c2", "-n7", sys.executable, "-B", __file__],
        dict(os.environ, I9100_CPU_CAPPED="1"),
    )

repo = Path(__file__).resolve().parents[1]
header = (repo / "bsd/dev/arm/i9100_respawn_guard.h").read_text()
body = "\n".join(x for x in header.splitlines() if not x.startswith("#include"))

src = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
typedef int32_t SInt32;
struct proc { int p_pid; };
typedef struct proc *proc_t;
static int guard_enabled = 1;
static int PE_parse_boot_argn(const char *name, void *out, unsigned size) {
    if (strcmp(name, "i9100launchdguard") || size != 4) return 0;
    *(int *)out = guard_enabled;
    return 1;
}
static SInt32 OSAddAtomic(SInt32 amount, volatile SInt32 *addr) {
    return __sync_fetch_and_add(addr, amount);
}
static SInt32 OSIncrementAtomic(volatile SInt32 *addr) {
    return __sync_fetch_and_add(addr, 1);
}
#define OSMemoryBarrier() __sync_synchronize()
""" + body + r"""
static void check(int ok, const char *msg) {
    if (!ok) { fprintf(stderr, "FAIL: %s\n", msg); exit(1); }
}
static void reset(void) {
    memset((void *)i9100_respawn_guard_diag, 0, sizeof(i9100_respawn_guard_diag));
    i9100_respawn_guard_diag[0] = 2;
    i9100_respawn_guard_diag[8] = 1;
    i9100_respawn_guard_seen[0] = 0;
    i9100_respawn_guard_seen[1] = 0;
    i9100_respawn_guard_seen[2] = 0;
    guard_enabled = 1;
}
int main(void) {
    struct proc p = { 42 };
    reset();
    check(i9100_respawn_guard_check(NULL, "/usr/libexec/atc") == 0, "null proc");
    check(i9100_respawn_guard_check(&p, NULL) == 0, "null path");
    check(i9100_respawn_guard_check(&p, "") == 0, "empty path");
    check(i9100_respawn_guard_check(&p, "/System/Library/CoreServices/SpringBoard.app/SpringBoard") == 0, "SpringBoard untouched");
    check(i9100_respawn_guard_check(&p, "/usr/libexec/backboardd") == 0, "backboardd untouched");
    check(i9100_respawn_guard_check(&p, "/usr/libexec/passd_helper") == 0, "prefix mismatch untouched");
    check(i9100_respawn_guard_check(&p, "/System/Library/PrivateFrameworks/VoiceServices.framework/voiced_helper") == 0, "voiced prefix mismatch untouched");
    check(i9100_respawn_guard_diag[1] == 0, "untouched daemons skip boot-arg check");

    guard_enabled = 0;
    check(i9100_respawn_guard_check(&p, "/usr/libexec/passd") == 0, "disabled passd");
    check(i9100_respawn_guard_check(&p, "/usr/libexec/atc") == 0, "disabled atc");
    check(i9100_respawn_guard_check(&p, "/System/Library/PrivateFrameworks/VoiceServices.framework/Support/voiced") == 0, "disabled voiced");
    check(i9100_respawn_guard_diag[1] == 0, "disabled does not count");

    reset();
    p.p_pid = 101;
    check(i9100_respawn_guard_check(&p, "/System/Library/PrivateFrameworks/PassKitCore.framework/passd") == 0, "first passd allowed");
    p.p_pid = 102;
    check(i9100_respawn_guard_check(&p, "/System/Library/PrivateFrameworks/PassKitCore.framework/passd") == ENOENT, "second passd blocked");
    p.p_pid = 103;
    check(i9100_respawn_guard_check(&p, "passd") == ENOENT, "bare passd blocked");
    check(i9100_respawn_guard_diag[2] == 1 && i9100_respawn_guard_diag[3] == 2, "passd counters");
    check(i9100_respawn_guard_diag[6] == 103 && i9100_respawn_guard_diag[7] == 1, "passd last diag");

    p.p_pid = 201;
    check(i9100_respawn_guard_check(&p, "/usr/libexec/atc") == 0, "first atc allowed");
    p.p_pid = 202;
    check(i9100_respawn_guard_check(&p, "/usr/libexec/atc") == ENOENT, "second atc blocked");
    check(i9100_respawn_guard_diag[4] == 1 && i9100_respawn_guard_diag[5] == 1, "atc counters");
    check(i9100_respawn_guard_diag[6] == 202 && i9100_respawn_guard_diag[7] == 2, "atc last diag");

    p.p_pid = 301;
    check(i9100_respawn_guard_check(&p, "/System/Library/PrivateFrameworks/VoiceServices.framework/Support/voiced") == 0, "first voiced allowed");
    p.p_pid = 302;
    check(i9100_respawn_guard_check(&p, "/System/Library/PrivateFrameworks/VoiceServices.framework/Support/voiced") == ENOENT, "second voiced blocked");
    p.p_pid = 303;
    check(i9100_respawn_guard_check(&p, "voiced") == ENOENT, "bare voiced blocked");
    check(i9100_respawn_guard_diag[9] == 1 && i9100_respawn_guard_diag[10] == 2, "voiced counters");
    check(i9100_respawn_guard_diag[6] == 303 && i9100_respawn_guard_diag[7] == 3, "voiced last diag");
    check(i9100_respawn_guard_diag[1] == 8, "total checked");
    puts("PASS i9100_respawn_guard: disabled/normal/passd/atc/voiced 1st-allow + ENOENT respawn curb");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as td:
    cpath = Path(td) / "test_respawn_guard.c"
    binpath = Path(td) / "test_respawn_guard"
    cpath.write_text(src)
    subprocess.run(["clang", "-Wall", "-Wextra", "-Werror", "-O2", str(cpath), "-o", str(binpath)], check=True)
    r = subprocess.run([str(binpath)], check=True, text=True, capture_output=True)
    print(r.stdout.strip())
