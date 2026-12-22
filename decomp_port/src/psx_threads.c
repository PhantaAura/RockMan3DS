#include "psx_mem.h"
#include "psyq/libapi.h"
#include "psyq/libsn.h"
#include <string.h>

extern void psx_ctx_switch(uint32_t **old_sp_out, uint32_t *new_sp);

#define MAX_PSX_THREADS 8
#define FIBER_STACK_WORDS 4096 /* 16 KB per cooperative thread */

typedef struct {
    int active;
    TH_FUNC entry;
    uint32_t *sp;
    uint32_t stack[FIBER_STACK_WORDS];
} PsxFiber;

static PsxFiber g_fibers[MAX_PSX_THREADS];
static uint32_t *g_main_sp = NULL;
static int g_cur_fiber = -1; /* -1 = main thread (0xFF000000) */
static TCBH g_tcbh;
static TCB g_tcbs[MAX_PSX_THREADS + 1];

static void psx_fiber_trampoline(void) {
    int id = g_cur_fiber;
    TH_FUNC fn = (id >= 0 && id < MAX_PSX_THREADS) ? g_fibers[id].entry : NULL;
    if (fn) {
        fn();
    }
    /* If a PS1 thread function ever returns, switch back to main. */
    psx_logf("WARN: PS1 fiber %d returned!", id);
    if (id >= 0 && id < MAX_PSX_THREADS) {
        g_fibers[id].active = 0;
        g_cur_fiber = -1;
        psx_ctx_switch(&g_fibers[id].sp, g_main_sp);
    }
}

void psx_threads_init_tot(void) {
    memset(g_fibers, 0, sizeof(g_fibers));
    memset(g_tcbs, 0, sizeof(g_tcbs));
    g_tcbh.entry = &g_tcbs[0];
    g_tcbh.flag = 0;
    /* Populate PS1 kernel ToT at g_psx_kernel_tot + 0x100:
     * ((TCBH **)0x100)[2] -> &g_tcbh
     * ((TCB  **)0x100)[4] -> &g_tcbs[0]
     */
    void **tot = (void **)(g_psx_kernel_tot + 0x100);
    tot[2] = &g_tcbh;
    tot[4] = &g_tcbs[0];
}

u_long OpenTh(TH_FUNC func, u_long sp, u_long gp) {
    (void)sp;
    (void)gp;
    for (int i = 0; i < MAX_PSX_THREADS; i++) {
        if (!g_fibers[i].active) {
            g_fibers[i].active = 1;
            g_fibers[i].entry = func;
            /* Prepare initial stack frame matching psx_ctx_switch pop {r4-r11, pc} (9 words) */
            uint32_t *top = &g_fibers[i].stack[FIBER_STACK_WORDS];
            /* Align stack to 8 bytes (ARM EABI) before entry */
            top = (uint32_t *)((uintptr_t)top & ~7u);
            top -= 1; /* keep 8-byte alignment after popping 9 words? 9 words = 36B -> adjust by 1 word */
            top -= 9;
            for (int r = 0; r < 8; r++) top[r] = 0;
            top[8] = (uint32_t)(uintptr_t)&psx_fiber_trampoline;
            g_fibers[i].sp = top;
            psx_logf("OpenTh -> handle=0x%08X fn=%p", 0xFF000001u + (unsigned)i, (void *)(uintptr_t)func);
            return 0xFF000001u + (u_long)i;
        }
    }
    psx_logf("ERR: OpenTh out of slots!");
    return 0;
}

long CloseTh(u_long thread) {
    if (thread >= 0xFF000001u && thread < 0xFF000001u + MAX_PSX_THREADS) {
        int idx = (int)(thread - 0xFF000001u);
        g_fibers[idx].active = 0;
        return 1;
    }
    return 0;
}

long ChangeTh(u_long thread) {
    if (thread == 0xFF000000u) {
        /* Switch back to main thread */
        if (g_cur_fiber < 0) return 1;
        int prev = g_cur_fiber;
        g_cur_fiber = -1;
        g_tcbh.entry = &g_tcbs[0];
        psx_ctx_switch(&g_fibers[prev].sp, g_main_sp);
        return 1;
    }
    if (thread >= 0xFF000001u && thread < 0xFF000001u + MAX_PSX_THREADS) {
        int idx = (int)(thread - 0xFF000001u);
        if (!g_fibers[idx].active) return 0;
        int prev = g_cur_fiber;
        g_cur_fiber = idx;
        g_tcbh.entry = &g_tcbs[idx + 1];
        if (prev < 0) {
            psx_ctx_switch(&g_main_sp, g_fibers[idx].sp);
        } else {
            psx_ctx_switch(&g_fibers[prev].sp, g_fibers[idx].sp);
        }
        return 1;
    }
    psx_logf("WARN: ChangeTh unknown handle 0x%08X", (unsigned)thread);
    return 0;
}

void EnterCriticalSection(void) {}
void ExitCriticalSection(void) {}
void FlushCache(void) {}

/* Events (mainly memory card + exception event) */
static u_long g_next_event = 0xF1000001u;
long OpenEvent(u_long desc, long spec, long mode, EVENT_FUNC func) {
    (void)desc; (void)spec; (void)mode; (void)func;
    return (long)(g_next_event++);
}
long EnableEvent(u_long event) { (void)event; return 1; }
long TestEvent(u_long event) { (void)event; return 0; }

/* Memory Card stubs (Milestone 1: report no card / clean stubs) */
void InitCARD(long val) { (void)val; }
void StartCARD(void) {}
void _bu_init(void) {}
long _card_info(long chan) { (void)chan; return 0; }
long _card_load(long chan) { (void)chan; return 0; }
long _card_clear(long chan) { (void)chan; return 0; }
long _card_write(long chan, long block, u_char *buf) { (void)chan; (void)block; (void)buf; return 0; }
void _new_card(void) {}

/* BIOS memory-card file & host PC stubs (renamed from open/close/read/write so newlib stdio/sdmc works) */
struct DIRENTRY *firstfile(char *name, struct DIRENTRY *dir) { (void)name; (void)dir; return NULL; }
struct DIRENTRY *nextfile(struct DIRENTRY *dir) { (void)dir; return NULL; }
long psx_mc_open(char *devname, int flag) { (void)devname; (void)flag; return -1; }
int psx_mc_close(int fd) { (void)fd; return 0; }
long psx_mc_read(long fd, void *buf, long n) { (void)fd; (void)buf; (void)n; return -1; }
int psx_mc_write(int fd, char *buf, int n) { (void)fd; (void)buf; (void)n; return -1; }
long psx_mc_format(char *fs) { (void)fs; return 0; }

int PCopen(char *name, int flags, int perms) { (void)name; (void)flags; (void)perms; return -1; }
int PCread(int fd, char *buff, int len) { (void)fd; (void)buff; (void)len; return -1; }
int PCclose(int fd) { (void)fd; return 0; }
void _96_init(void) {}
void LoadExec(char *name, u_long s_addr, u_long s_size) { (void)name; (void)s_addr; (void)s_size; }
