#!/usr/bin/env python3
"""Wave 92B host regression test for POSIX shm (DTYPE_PSXSHM) flock() support."""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent


def check_static_contracts():
    fi = (REPO / "bsd/sys/file_internal.h").read_text(encoding="utf-8", errors="replace")
    assert "int pshm_flock(struct pshmnode *pnode, int how);" in fi, "Missing pshm_flock prototype in file_internal.h"

    kd = (REPO / "bsd/kern/kern_descrip.c").read_text(encoding="utf-8", errors="replace")
    m = re.search(r"int\s+flock\s*\([^)]*\)\s*\{.*?\n\}", kd, re.S)
    assert m, "flock() not found in kern_descrip.c"
    flock_body = m.group(0)
    assert "fp_getfpshm(p, fd, &fp, &pnode)" in flock_body, "flock() missing fp_getfpshm fallback"
    assert "pshm_flock(pnode, how)" in flock_body, "flock() missing pshm_flock call"
    assert "fp_drop(p, fd, fp, 0)" in flock_body, "flock() missing fp_drop on pshm path"

    ps = (REPO / "bsd/kern/posix_shm.c").read_text(encoding="utf-8", errors="replace")
    assert "#include <sys/fcntl.h>" in ps, "posix_shm.c missing <sys/fcntl.h>"
    assert "pshm_flock_release_locked(pnode);" in ps, "pshm_closefile() missing pshm_flock_release_locked(pnode)"
    assert "int\npshm_flock(struct pshmnode *pnode, int how)" in ps, "pshm_flock() not found in posix_shm.c"

    hfs = (REPO / "bsd/hfs/hfs_vfsops.c").read_text(encoding="utf-8", errors="replace")
    assert "vfs_setlocklocal(mp);" in hfs, "hfs_mountfs missing vfs_setlocklocal(mp)"

    kvfs = (REPO / "bsd/vfs/kpi_vfs.c").read_text(encoding="utf-8", errors="replace")
    assert "if ((vp->v_flag & VLOCKLOCAL))" in kvfs and "lf_advlock(&a)" in kvfs, "VNOP_ADVLOCK missing VLOCKLOCAL -> lf_advlock"


def extract_pshm_flock_c():
    ps = (REPO / "bsd/kern/posix_shm.c").read_text(encoding="utf-8", errors="replace")
    start = ps.index("/* already called with PSHM_SUBSYS_LOCK held */\nstatic void\npshm_flock_release_locked")
    end = ps.index("/* vfs_context_t passed to match prototype for struct fileops */", start)
    return ps[start:end]


HARNESS_PREFIX = r"""
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define LOCK_SH 0x01
#define LOCK_EX 0x02
#define LOCK_NB 0x04
#define LOCK_UN 0x08
#define PVFS    20
#define PCATCH  0x100

struct pshminfo {
    unsigned int pshm_flock_shcount;
    unsigned int pshm_flock_excount;
    unsigned int pshm_flock_waiters;
};
#define PSHMINFO_NULL ((struct pshminfo *)0)

struct pshmnode {
    struct pshminfo *pinfo;
    unsigned int pshm_flock_state;
};

static pthread_mutex_t psx_shm_subsys_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  psx_shm_cond = PTHREAD_COND_INITIALIZER;
#define PSHM_SUBSYS_LOCK()   pthread_mutex_lock(&psx_shm_subsys_mutex)
#define PSHM_SUBSYS_UNLOCK() pthread_mutex_unlock(&psx_shm_subsys_mutex)

static int g_wakeup_count = 0;

static void wakeup(void *chan) {
    (void)chan;
    g_wakeup_count++;
    pthread_cond_broadcast(&psx_shm_cond);
}

static int msleep(void *chan, pthread_mutex_t *mtx, int pri, const char *wmesg, void *ts) {
    (void)chan; (void)pri; (void)wmesg; (void)ts;
    return pthread_cond_wait(&psx_shm_cond, mtx);
}
"""

HARNESS_MAIN = r"""
struct waiter_ctx {
    struct pshmnode *node;
    int how;
    volatile int started;
    volatile int acquired;
    int rc;
};

static void *waiter_thread(void *arg) {
    struct waiter_ctx *ctx = (struct waiter_ctx *)arg;
    ctx->started = 1;
    ctx->rc = pshm_flock(ctx->node, ctx->how);
    ctx->acquired = 1;
    return NULL;
}

int main(void) {
    struct pshminfo info;
    memset(&info, 0, sizeof(info));
    struct pshmnode n1 = { &info, 0 };
    struct pshmnode n2 = { &info, 0 };
    struct pshmnode n_null_info = { NULL, 0 };

    /* 1. Invalid inputs */
    assert(pshm_flock(NULL, LOCK_SH) == EBADF);
    assert(pshm_flock(&n_null_info, LOCK_SH) == EBADF);
    assert(pshm_flock(&n1, 0) == EBADF);

    /* 2. Concurrent LOCK_SH succeeds (GSCapabilities multi-reader case) */
    assert(pshm_flock(&n1, LOCK_SH) == 0);
    assert(pshm_flock(&n2, LOCK_SH) == 0);
    assert(info.pshm_flock_shcount == 2 && info.pshm_flock_excount == 0);

    /* 3. Idempotent LOCK_SH */
    assert(pshm_flock(&n1, LOCK_SH) == 0);
    assert(info.pshm_flock_shcount == 2);

    /* 4. Non-blocking upgrade fails with EWOULDBLOCK while another reader holds LOCK_SH */
    assert(pshm_flock(&n1, LOCK_EX | LOCK_NB) == EWOULDBLOCK);
    assert(n1.pshm_flock_state == LOCK_SH && info.pshm_flock_shcount == 2);

    /* 5. Unlock n2 -> sole reader n1 upgrades atomically in place to LOCK_EX */
    assert(pshm_flock(&n2, LOCK_UN) == 0);
    assert(info.pshm_flock_shcount == 1);
    assert(pshm_flock(&n1, LOCK_EX | LOCK_NB) == 0);
    assert(n1.pshm_flock_state == LOCK_EX && info.pshm_flock_excount == 1 && info.pshm_flock_shcount == 0);

    /* 6. While n1 holds LOCK_EX, n2 gets EWOULDBLOCK for both LOCK_SH|LOCK_NB and LOCK_EX|LOCK_NB */
    assert(pshm_flock(&n2, LOCK_SH | LOCK_NB) == EWOULDBLOCK);
    assert(pshm_flock(&n2, LOCK_EX | LOCK_NB) == EWOULDBLOCK);
    assert(pshm_flock(&n1, LOCK_EX) == 0);

    /* 7. Downgrade n1 LOCK_EX -> LOCK_SH allows n2 LOCK_SH */
    assert(pshm_flock(&n1, LOCK_SH) == 0);
    assert(info.pshm_flock_excount == 0 && info.pshm_flock_shcount == 1);
    assert(pshm_flock(&n2, LOCK_SH | LOCK_NB) == 0);
    assert(info.pshm_flock_shcount == 2);

    /* 8. Close auto-release (pshm_flock_release_locked) */
    PSHM_SUBSYS_LOCK();
    pshm_flock_release_locked(&n1);
    pshm_flock_release_locked(&n2);
    PSHM_SUBSYS_UNLOCK();
    assert(info.pshm_flock_shcount == 0 && info.pshm_flock_excount == 0);
    assert(n1.pshm_flock_state == 0 && n2.pshm_flock_state == 0);

    /* 9. Idempotent LOCK_UN when unlocked */
    assert(pshm_flock(&n1, LOCK_UN) == 0);

    /* 10. Real 2-thread SMP blocking LOCK_EX -> close/unlock wakeup */
    assert(pshm_flock(&n1, LOCK_EX) == 0);
    struct waiter_ctx w = { &n2, LOCK_SH, 0, 0, -1 };
    pthread_t th;
    assert(pthread_create(&th, NULL, waiter_thread, &w) == 0);
    for (int i = 0; i < 100 && (!w.started || info.pshm_flock_waiters == 0); i++)
        usleep(1000);
    assert(w.acquired == 0);
    PSHM_SUBSYS_LOCK();
    pshm_flock_release_locked(&n1);
    PSHM_SUBSYS_UNLOCK();
    assert(pthread_join(th, NULL) == 0);
    assert(w.rc == 0 && w.acquired == 1 && n2.pshm_flock_state == LOCK_SH && info.pshm_flock_shcount == 1);
    assert(pshm_flock(&n2, LOCK_UN) == 0);
    assert(info.pshm_flock_shcount == 0 && info.pshm_flock_excount == 0 && info.pshm_flock_waiters == 0);

    printf("PASS i9100_pshm_flock: 10/10 cases (invalid/multi-SH/upgrade/downgrade/NB/close-release/2-thread-wakeup, ASan/UBSan)\n");
    return 0;
}
"""


def run_c_host_test():
    src = HARNESS_PREFIX + "\n" + extract_pshm_flock_c() + "\n" + HARNESS_MAIN
    with tempfile.TemporaryDirectory() as td:
        c_path = Path(td) / "test_pshm_flock.c"
        bin_path = Path(td) / "test_pshm_flock"
        c_path.write_text(src, encoding="utf-8")
        subprocess.run(
            [
                "clang", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
                "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                "-pthread", str(c_path), "-o", str(bin_path),
            ],
            check=True,
        )
        res = subprocess.run([str(bin_path)], capture_output=True, text=True, check=True)
        print(res.stdout.strip())


def main():
    check_static_contracts()
    run_c_host_test()


if __name__ == "__main__":
    main()
