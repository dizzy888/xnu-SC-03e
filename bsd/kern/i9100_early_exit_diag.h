#ifndef I9100_EARLY_EXIT_DIAG_H
#define I9100_EARLY_EXIT_DIAG_H
/* Original early-PID wait status and owned saved-register scalars. This
 * runs before teardown in the existing exit observer: no user reads, clock,
 * printf, reference acquisition, suspension or termination-policy changes. */
extern void *find_user_regs(thread_t);
volatile uint32_t i9100_early_exit_diag[4+64*16]={1,64,16,0};
static void i9100_early_exit_note(proc_t p,int status,thread_t self,struct uthread *ut)
{
    int enabled=0;
    if(!p || p->p_pid<=0 || p->p_pid>=64 ||
       !PE_parse_boot_argn("i9100xpcdiag",&enabled,sizeof(enabled)) || enabled!=1)return;
    unsigned own=p->task && get_threadtask(self)==p->task;
    arm_saved_state_t *state=own?find_user_regs(self):NULL;
    volatile uint32_t *r=&i9100_early_exit_diag[4+(unsigned)p->p_pid*16];
    r[0]=0;r[1]=p->p_pid;r[2]=p->p_idversion;r[3]=(unsigned)(uintptr_t)p->task;
    r[4]=status;r[5]=own;r[6]=state && ((state->cpsr&31U)==16U);
    r[7]=r[8]=r[9]=0;
    if(r[6]){r[7]=state->pc;r[8]=state->lr;r[9]=state->cpsr;}
    r[10]=own && ut?ut->uu_exception:0;r[11]=own && ut?ut->uu_code:0;r[12]=own && ut?ut->uu_subcode:0;
    r[13]=(unsigned)(uintptr_t)get_threadtask(self);r[14]=p->p_csflags;r[15]=1;
    OSMemoryBarrier();r[0]=1;OSIncrementAtomic((volatile SInt32 *)&i9100_early_exit_diag[3]);
}

/* Wave 31A-1 (Elden P2): Lightweight BootFaultProbe ring buffer.
 * Zero overhead on normal exits; triggers automatically on any process exiting
 * with SIGABRT/SIGSEGV/SIGBUS/SIGILL/SIGTRAP (no pid<64 or i9100xpcdiag gate). */
#define I9100_FAULT_RING_CAP 16U
#define I9100_FAULT_MAX_FRAMES 12U
struct I9100FaultRecord {
    uint32_t seq;
    uint32_t pid;
    uint32_t sig;
    uint32_t pc;
    uint32_t lr;
    uint32_t r7;
    uint32_t sp;
    uint32_t cpsr;
    uint32_t nframes;
    uint32_t frames[I9100_FAULT_MAX_FRAMES];
    char comm[20];
};
struct I9100FaultRing {
    uint32_t version;
    uint32_t cap;
    uint32_t total;
    uint32_t reserved;
    struct I9100FaultRecord entries[I9100_FAULT_RING_CAP];
};
volatile struct I9100FaultRing i9100_fault_ring = {
    1U, I9100_FAULT_RING_CAP, 0U, 0U
};

static void i9100_boot_fault_probe_note(proc_t p, int status, thread_t self)
{
    if (!p || !WIFSIGNALED(status)) return;
    int sig = WTERMSIG(status);
    if (sig != SIGABRT && sig != SIGSEGV && sig != SIGBUS &&
        sig != SIGILL && sig != SIGTRAP)
        return;
    unsigned own = p->task && get_threadtask(self) == p->task;
    arm_saved_state_t *state = own ? (arm_saved_state_t *)find_user_regs(self) : NULL;
    unsigned user_ok = state && ((state->cpsr & 31U) == 16U);
    struct I9100FaultRecord rec;
    bzero(&rec, sizeof(rec));
    rec.pid = (uint32_t)p->p_pid;
    rec.sig = (uint32_t)sig;
    for (unsigned i = 0; i < sizeof(rec.comm) - 1U && p->p_comm[i]; i++) {
        char c = p->p_comm[i];
        rec.comm[i] = (c >= 32 && c <= 126) ? c : '?';
    }
    if (user_ok) {
        rec.pc = state->pc;
        rec.lr = state->lr;
        rec.r7 = state->r[7];
        rec.sp = state->sp;
        rec.cpsr = state->cpsr;
        uint32_t fp = state->r[7];
        for (uint32_t k = 0; k < I9100_FAULT_MAX_FRAMES; k++) {
            if (fp < 0x1000U || fp >= 0x3ffffff8U || (fp & 3U) != 0U) break;
            uint32_t pair[2];
            if (copyin((user_addr_t)fp, pair, sizeof(pair)) != 0) break;
            rec.frames[rec.nframes++] = pair[1];
            uint32_t next_fp = pair[0];
            if (next_fp <= fp || next_fp - fp > 0x100000U) break;
            fp = next_fp;
        }
    }
    uint32_t prev = (uint32_t)OSIncrementAtomic((volatile SInt32 *)&i9100_fault_ring.total);
    uint32_t seq = prev + 1U;
    volatile struct I9100FaultRecord *dst = &i9100_fault_ring.entries[(seq - 1U) % I9100_FAULT_RING_CAP];
    dst->seq = 0U;
    OSMemoryBarrier();
    dst->pid = rec.pid;
    dst->sig = rec.sig;
    dst->pc = rec.pc;
    dst->lr = rec.lr;
    dst->r7 = rec.r7;
    dst->sp = rec.sp;
    dst->cpsr = rec.cpsr;
    dst->nframes = rec.nframes;
    for (uint32_t k = 0; k < I9100_FAULT_MAX_FRAMES; k++) dst->frames[k] = rec.frames[k];
    for (unsigned i = 0; i < sizeof(rec.comm); i++) dst->comm[i] = rec.comm[i];
    OSMemoryBarrier();
    dst->seq = seq;
}
#endif
