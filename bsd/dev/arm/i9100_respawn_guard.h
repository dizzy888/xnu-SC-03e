#ifndef I9100_RESPAWN_GUARD_H
#define I9100_RESPAWN_GUARD_H
#include <sys/errno.h>
#include <libkern/OSAtomic.h>

/* Wave 29B/30B: curb infinite crash-respawn storms (passd / atc / voiced) under
 * i9100launchdguard=1 before namei/SDHCI2/cs_invalid_page I/O.
 * Allows the first exec of each guarded daemon (so a healthy daemon stays up),
 * and returns ENOENT on subsequent rapid respawn attempts without blocking
 * launchd's posix_spawn path.
 *
 * Layout of i9100_respawn_guard_diag[16]:
 * [0]=schema(2), [1]=checked, [2]=passd_allowed, [3]=passd_blocked,
 * [4]=atc_allowed, [5]=atc_blocked, [6]=last_blocked_pid,
 * [7]=last_blocked_kind(1=passd,2=atc,3=voiced), [8]=max_allowed(1),
 * [9]=voiced_allowed, [10]=voiced_blocked
 */
volatile uint32_t i9100_respawn_guard_diag[16] = {2, 0, 0, 0, 0, 0, 0, 0, 1};
static volatile SInt32 i9100_respawn_guard_seen[7];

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
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    /* iOS 7.1.2 on SC-03E: only throttle daemons that actually crash-loop
     * without hardware backends (CommCenter has no cellular modem; BTServer
     * has no BT radio). Do NOT block healthy mediaserverd, locationd, or
     * passd now that AppleARMPE publishes iPhone3,3 / N92AP. */
    if (!strcmp(base, "CommCenter")) kind = 4U;
    else if (!strcmp(base, "BTServer")) kind = 6U;
    else if (!strcmp(base, "mDNSResponder")) kind = 7U;
    else return 0;
#else
    if (!strcmp(base, "passd")) kind = 1U;
    else if (!strcmp(base, "atc")) kind = 2U;
    else if (!strcmp(base, "voiced")) kind = 3U;
    else return 0;
#endif

    int enabled = 0;
    if (!PE_parse_boot_argn("i9100launchdguard", &enabled, sizeof(enabled)) || enabled != 1)
        return 0;

    OSIncrementAtomic((volatile SInt32 *)&i9100_respawn_guard_diag[1]);
    SInt32 prev = OSAddAtomic(1, &i9100_respawn_guard_seen[kind - 1U]);
    unsigned allowed_idx = (kind == 1U) ? 2U : (kind == 2U) ? 4U : (kind == 3U) ? 9U : 11U;
    unsigned blocked_idx = (kind == 1U) ? 3U : (kind == 2U) ? 5U : (kind == 3U) ? 10U : 12U;
    SInt32 limit = (kind == 6U) ? 3 : 1;
    if (prev < limit) {
        OSIncrementAtomic((volatile SInt32 *)&i9100_respawn_guard_diag[allowed_idx]);
        return 0;
    }
    OSIncrementAtomic((volatile SInt32 *)&i9100_respawn_guard_diag[blocked_idx]);
    i9100_respawn_guard_diag[6] = (uint32_t)p->p_pid;
    i9100_respawn_guard_diag[7] = kind;
    OSMemoryBarrier();
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    /* Back off inside the already-forked child before failing execve so launchd
     * does not spin fork+exec+reap thousands of times on throttled BTServer/CommCenter. */
    assert_wait_timeout((event_t)&i9100_respawn_guard_diag,
        THREAD_UNINT, 1500, 1000000U);
    thread_block(THREAD_CONTINUE_NULL);
#endif
    return ENOENT;
}
#endif
