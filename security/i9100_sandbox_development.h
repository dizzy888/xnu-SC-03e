#ifndef I9100_SANDBOX_DEVELOPMENT_H
#define I9100_SANDBOX_DEVELOPMENT_H
#include "i9100_assets_development.h"

/* Wave 35A-1: System-wide development compatibility for iOS 6 Sandbox
 * ENOPOLICY(103) when the MAC policy table is empty (numloaded == 0) and
 * boot-arg i9100sandboxdev=1 is explicitly enabled (default OFF).
 * Preserves regular BSD POSIX permissions and 6x u64 ABI safety checks. */
struct i9100_sandbox_dev_diag_t {
    uint32_t enabled;
    uint32_t op2_allowed;
    uint32_t other_allowed;
    uint32_t rejected;
};

static inline void i9100_sandbox_diag_inc(volatile uint32_t *counter)
{
    if (!counter) return;
    uint32_t old;
    do {
        old = *counter;
        if (old == UINT32_MAX) return;
    } while (!__sync_bool_compare_and_swap(counter, old, old + 1U));
}

static int i9100_sandbox_development(const char *policy, int operation,
    unsigned providers, int enabled, int original, unsigned pid,
    uint32_t address, const struct i9100_assets_query_io *io,
    volatile struct i9100_sandbox_dev_diag_t *diag)
{
    if (enabled != 1 || providers != 0 || original != 103 ||
        !policy || strcmp(policy, "Sandbox") != 0)
        return original;
    if (diag) diag->enabled = 1U;

    if (operation == 0 || operation == 5 || operation == 6) {
        if (diag) i9100_sandbox_diag_inc(&diag->other_allowed);
        return 0;
    }

    if (operation != 2) {
        if (diag) i9100_sandbox_diag_inc(&diag->rejected);
        return original;
    }

    if (!pid || !io || !io->read || !io->string || !io->write ||
        address < 0x1000U || address > 0x3fffffd0U) {
        if (diag) i9100_sandbox_diag_inc(&diag->rejected);
        return original;
    }

    uint32_t w[12] = {0};
    char name[64] = {0};
    if (io->read(io->cookie, address, w, sizeof(w))) {
        if (diag) i9100_sandbox_diag_inc(&diag->rejected);
        return original;
    }

    /* Six u64 fields: decision pointer, target pid, operation string pointer,
     * filter type, filter arg pointer, flags. High words must be zero. */
    if (w[1] || w[3] || w[5] || w[7] || w[9] || w[11] ||
        w[0] < 0x1000U || w[0] > 0x3ffffff8U ||
        w[4] < 0x1000U || w[4] >= 0x40000000U ||
        (w[6] != 0U && w[8] != 0U && (w[8] < 0x1000U || w[8] >= 0x40000000U))) {
        if (diag) i9100_sandbox_diag_inc(&diag->rejected);
        return original;
    }

    if (io->string(io->cookie, w[4], name, sizeof(name)) ||
        !i9100_assets_query_terminated(name, sizeof(name)) ||
        name[0] == '\0') {
        if (diag) i9100_sandbox_diag_inc(&diag->rejected);
        return original;
    }

    uint64_t decision = 0;
    int werr = io->write(io->cookie, w[0], &decision, sizeof(decision));
    if (werr) {
        if (diag) i9100_sandbox_diag_inc(&diag->rejected);
        return werr;
    }
    if (diag) i9100_sandbox_diag_inc(&diag->op2_allowed);
    return 0;
}
#endif
