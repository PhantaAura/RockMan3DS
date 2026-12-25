#include "psx_mem.h"
#include "psyq/libapi.h"
#include "psyq/libsn.h"
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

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

/* --- PS1 Event System (SwCARD / HwCARD / etc.) --- */
#define MAX_PSX_EVENTS 24
typedef struct {
    u_long handle;
    u_long desc;
    long spec;
    int enabled;
    int triggered;
} PsxEvent;

static PsxEvent g_events[MAX_PSX_EVENTS];
static int g_event_count = 0;

static void trigger_events(u_long desc, long spec) {
    for (int i = 0; i < g_event_count; i++) {
        if (g_events[i].desc == desc && g_events[i].spec == spec && g_events[i].enabled) {
            g_events[i].triggered = 1;
        }
    }
}

static void clear_events(u_long desc) {
    for (int i = 0; i < g_event_count; i++) {
        if (g_events[i].desc == desc) {
            g_events[i].triggered = 0;
        }
    }
}

long OpenEvent(u_long desc, long spec, long mode, EVENT_FUNC func) {
    (void)mode; (void)func;
    if (g_event_count >= MAX_PSX_EVENTS) return -1;
    PsxEvent *e = &g_events[g_event_count];
    e->handle = 0xF1000001u + (u_long)g_event_count;
    e->desc = desc;
    e->spec = spec;
    e->enabled = 0;
    e->triggered = 0;
    g_event_count++;
    return (long)e->handle;
}

long EnableEvent(u_long event) {
    for (int i = 0; i < g_event_count; i++) {
        if (g_events[i].handle == event) {
            g_events[i].enabled = 1;
            return 1;
        }
    }
    return 0;
}

long TestEvent(u_long event) {
    for (int i = 0; i < g_event_count; i++) {
        if (g_events[i].handle == event) {
            if (g_events[i].triggered) {
                g_events[i].triggered = 0;
                return 1;
            }
            return 0;
        }
    }
    return 0;
}

/* --- SD-backed PS1 Memory Card (Slot 1 = sdmc:/3ds/Legends3DSDecomp/saves) --- */
static const char *kSaveDir = "sdmc:/3ds/Legends3DSDecomp/saves";

static void ensure_save_dir(void) {
    mkdir(kSaveDir, 0777);
}

void InitCARD(long val) { (void)val; ensure_save_dir(); }
void StartCARD(void) { ensure_save_dir(); }
void _bu_init(void) { ensure_save_dir(); }

long _card_info(long chan) {
    clear_events(SwCARD);
    if ((chan & 0xF0) == 0) {
        trigger_events(SwCARD, EvSpIOE); /* Slot 1 present & ready */
    } else {
        trigger_events(SwCARD, EvSpTIMOUT); /* Slot 2 empty */
    }
    return 1;
}

long _card_load(long chan) {
    clear_events(SwCARD);
    if ((chan & 0xF0) == 0) trigger_events(SwCARD, EvSpIOE);
    else trigger_events(SwCARD, EvSpTIMOUT);
    return 1;
}

long _card_clear(long chan) {
    clear_events(HwCARD);
    if ((chan & 0xF0) == 0) trigger_events(HwCARD, EvSpIOE);
    else trigger_events(HwCARD, EvSpTIMOUT);
    return 1;
}

long _card_write(long chan, long block, u_char *buf) {
    (void)block; (void)buf;
    clear_events(HwCARD);
    if ((chan & 0xF0) == 0) trigger_events(HwCARD, EvSpIOE);
    else trigger_events(HwCARD, EvSpTIMOUT);
    return 1;
}

void _new_card(void) {}

static DIR *g_mc_dir = NULL;

static int mc_make_sd_path(const char *psx_devname, char *out, size_t out_sz) {
    if (!psx_devname) return 0;
    const char *colon = strchr(psx_devname, ':');
    /* Only Slot 1 (bu00:) is backed by SD saves */
    if (colon && strncmp(psx_devname, "bu00", 4) != 0) return 0;
    const char *base = colon ? (colon + 1) : psx_devname;
    while (*base == '/' || *base == '\\') base++;
    if (!*base) return 0;
    snprintf(out, out_sz, "%s/%s", kSaveDir, base);
    return 1;
}

struct DIRENTRY *nextfile(struct DIRENTRY *dir) {
    if (!g_mc_dir || !dir) return NULL;
    struct dirent *de;
    while ((de = readdir(g_mc_dir)) != NULL) {
        if (de->d_name[0] == '.') continue;
        char full[320];
        snprintf(full, sizeof(full), "%s/%s", kSaveDir, de->d_name);
        struct stat st;
        if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        memset(dir, 0, sizeof(*dir));
        strncpy(dir->name, de->d_name, sizeof(dir->name) - 1);
        long sz = (long)st.st_size;
        if (sz < 8192) sz = 8192;
        dir->size = ((sz + 8191) / 8192) * 8192;
        return dir;
    }
    closedir(g_mc_dir);
    g_mc_dir = NULL;
    return NULL;
}

struct DIRENTRY *firstfile(char *name, struct DIRENTRY *dir) {
    if (g_mc_dir) { closedir(g_mc_dir); g_mc_dir = NULL; }
    if (!name || !dir) return NULL;
    if (strncmp(name, "bu00", 4) != 0) return NULL;
    ensure_save_dir();
    g_mc_dir = opendir(kSaveDir);
    if (!g_mc_dir) return NULL;
    return nextfile(dir);
}

#define MAX_MC_FDS 8
static FILE *g_mc_fds[MAX_MC_FDS];

long psx_mc_open(char *devname, int flag) {
    char path[320];
    if (!mc_make_sd_path(devname, path, sizeof(path))) return -1;
    ensure_save_dir();

    int slot = -1;
    for (int i = 0; i < MAX_MC_FDS; i++) {
        if (!g_mc_fds[i]) { slot = i; break; }
    }
    if (slot < 0) return -1;

    FILE *fp = NULL;
    if (flag & O_CREAT) {
        fp = fopen(path, "wb");
    } else if (flag & O_WRONLY) {
        fp = fopen(path, "r+b");
        if (!fp) fp = fopen(path, "wb");
    } else {
        fp = fopen(path, "rb");
    }
    if (!fp) return -1;
    g_mc_fds[slot] = fp;
    psx_logf("MC open fd=%d path=%s flag=0x%X", slot + 10, path, flag);
    return (long)(slot + 10);
}

int psx_mc_close(int fd) {
    int slot = fd - 10;
    if (slot < 0 || slot >= MAX_MC_FDS || !g_mc_fds[slot]) return -1;
    fclose(g_mc_fds[slot]);
    g_mc_fds[slot] = NULL;
    return 0;
}

long psx_mc_read(long fd, void *buf, long n) {
    int slot = (int)fd - 10;
    if (slot < 0 || slot >= MAX_MC_FDS || !g_mc_fds[slot] || !buf || n < 0) return -1;
    size_t got = fread(buf, 1, (size_t)n, g_mc_fds[slot]);
    return (long)got;
}

int psx_mc_write(int fd, char *buf, int n) {
    int slot = fd - 10;
    if (slot < 0 || slot >= MAX_MC_FDS || !g_mc_fds[slot] || !buf || n < 0) return -1;
    size_t put = fwrite(buf, 1, (size_t)n, g_mc_fds[slot]);
    fflush(g_mc_fds[slot]);
    return (int)put;
}

long psx_mc_format(char *fs) {
    (void)fs;
    ensure_save_dir();
    return 1;
}

int PCopen(char *name, int flags, int perms) { (void)name; (void)flags; (void)perms; return -1; }
int PCread(int fd, char *buff, int len) { (void)fd; (void)buff; (void)len; return -1; }
int PCclose(int fd) { (void)fd; return 0; }
void _96_init(void) {}
void LoadExec(char *name, u_long s_addr, u_long s_size) { (void)name; (void)s_addr; (void)s_size; }
