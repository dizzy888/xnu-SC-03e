#ifndef I9100_RESPAWN_GUARD_H
#define I9100_RESPAWN_GUARD_H
#include <sys/errno.h>
#include <libkern/OSAtomic.h>

/* Wave 29B: curb infinite crash-respawn storms (passd / atc) under
 * i9100launchdguard=1 before namei/SDHCI2/cs_invalid_page I/O.
 * Allows the first exec of each guarded daemon (so a healthy daemon stays up),
 * and returns ENOENT on subsequent rapid respawn attempts without blocking
 * launchd's posix_spawn path.
 *
 * Layout of i9100_respawn_guard_diag[16]:
 * [0]=schema(1), [1]=checked, [2]=passd_allowed, [3]=passd_blocked,
 * [4]=atc_allowed, [5]=atc_blocked, [6]=last_blocked_pid,
 * [7]=last_blocked_kind(1=passd,2=atc), [8]=max_allowed(1)
 */
volatile uint32_t i9100_respawn_guard_diag[16] = {1, 0, 0, 0, 0, 0, 0, 0, 1};
static volatile SInt32 i9100_respawn_guard_seen[2];

static const char *i9100_respawn_basename(const char *path)
{
    const char *base = path;
    for (const char *s = path; *s; ++s) {
        if (*s == '/') base = s + 1;
    }
    return base;
}

static int i9100_respawn_guard_check(proc_t p, const char *path)
{
    if (!p || !path || !path[0]) return 0;
    const char *base = i9100_respawn_basename(path);
    unsigned kind = 0;
    if (!strcmp(base, "passd")) kind = 1U;
    else if (!strcmp(base, "atc")) kind = 2U;
    else return 0;

    int enabled = 0;
    if (!PE_parse_boot_argn("i9100launchdguard", &enabled, sizeof(enabled)) || enabled != 1)
        return 0;

    OSIncrementAtomic((volatile SInt32 *)&i9100_respawn_guard_diag[1]);
    SInt32 prev = OSAddAtomic(1, &i9100_respawn_guard_seen[kind - 1U]);
    if (prev == 0) {
        OSIncrementAtomic((volatile SInt32 *)&i9100_respawn_guard_diag[kind == 1U ? 2 : 4]);
        return 0;
    }
    OSIncrementAtomic((volatile SInt32 *)&i9100_respawn_guard_diag[kind == 1U ? 3 : 5]);
    i9100_respawn_guard_diag[6] = (uint32_t)p->p_pid;
    i9100_respawn_guard_diag[7] = kind;
    OSMemoryBarrier();
    return ENOENT;
}
#endif
