#include "psx_mem.h"
#include "psyq/libapi.h"
#include "psyq/libsn.h"
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

extern int fsync(int fd);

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
            /* Prepare initial 8-byte aligned stack frame matching psx_ctx_switch:
             * vpop {d8-d15} (16 words) followed by pop {r3-r11, pc} (10 words) = 26 words (104 B). */
            uint32_t *top = &g_fibers[i].stack[FIBER_STACK_WORDS];
            top = (uint32_t *)((uintptr_t)top & ~7u);
            top -= 26;
            memset(top, 0, 26u * sizeof(uint32_t));
            top[25] = (uint32_t)(uintptr_t)&psx_fiber_trampoline;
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
    int active;
    u_long handle;
    u_long desc;
    long spec;
    int enabled;
    int triggered;
} PsxEvent;

static PsxEvent g_events[MAX_PSX_EVENTS];
static u_long g_next_event_handle = 0xF1000001u;

static void trigger_events(u_long desc, long spec) {
    for (int i = 0; i < MAX_PSX_EVENTS; i++) {
        if (g_events[i].active && g_events[i].desc == desc && g_events[i].spec == spec && g_events[i].enabled) {
            g_events[i].triggered = 1;
        }
    }
}

static void clear_events(u_long desc) {
    for (int i = 0; i < MAX_PSX_EVENTS; i++) {
        if (g_events[i].active && g_events[i].desc == desc) {
            g_events[i].triggered = 0;
        }
    }
}

long OpenEvent(u_long desc, long spec, long mode, EVENT_FUNC func) {
    (void)mode; (void)func;
    for (int i = 0; i < MAX_PSX_EVENTS; i++) {
        if (!g_events[i].active) {
            PsxEvent *e = &g_events[i];
            e->active = 1;
            e->handle = g_next_event_handle++;
            e->desc = desc;
            e->spec = spec;
            e->enabled = 0;
            e->triggered = 0;
            return (long)e->handle;
        }
    }
    return -1;
}

long CloseEvent(u_long event) {
    for (int i = 0; i < MAX_PSX_EVENTS; i++) {
        if (g_events[i].active && g_events[i].handle == event) {
            memset(&g_events[i], 0, sizeof(g_events[i]));
            return 1;
        }
    }
    return 0;
}

long EnableEvent(u_long event) {
    for (int i = 0; i < MAX_PSX_EVENTS; i++) {
        if (g_events[i].active && g_events[i].handle == event) {
            g_events[i].enabled = 1;
            return 1;
        }
    }
    return 0;
}

long DisableEvent(u_long event) {
    for (int i = 0; i < MAX_PSX_EVENTS; i++) {
        if (g_events[i].active && g_events[i].handle == event) {
            g_events[i].enabled = 0;
            return 1;
        }
    }
    return 0;
}

long TestEvent(u_long event) {
    for (int i = 0; i < MAX_PSX_EVENTS; i++) {
        if (g_events[i].active && g_events[i].handle == event) {
            if (g_events[i].triggered) {
                g_events[i].triggered = 0;
                return 1;
            }
            return 0;
        }
    }
    return 0;
}

/* --- SD-backed PS1 Memory Card (Slot 1 = sdmc:/3ds/RockMan3DS/saves) --- */
static const char *kSaveDir = "sdmc:/3ds/RockMan3DS/saves";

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
/* Consumed by the bottom UI on the main cooperative thread. */
static int mc_notice;
int psx_mc_take_notice(void) {
    int status = mc_notice;
    mc_notice = 0;
    return status;
}

static int mc_make_sd_path(const char *psx_devname, char *out, size_t out_sz) {
    if (!psx_devname) return 0;
    const char *colon = strchr(psx_devname, ':');
    /* Only Slot 1 (bu00:) is backed by SD saves */
    if (colon && strncmp(psx_devname, "bu00", 4) != 0) return 0;
    const char *base = colon ? (colon + 1) : psx_devname;
    while (*base == '/' || *base == '\\') base++;
    if (!*base || strlen(base) > 20 || strpbrk(base, "/\\:") || strstr(base, "..")) return 0;
    snprintf(out, out_sz, "%s/%s", kSaveDir, base);
    return 1;
}

static int mc_verify_save_integrity(const char *path);

struct DIRENTRY *nextfile(struct DIRENTRY *dir) {
    if (!g_mc_dir || !dir) return NULL;
    struct dirent *de;
    while ((de = readdir(g_mc_dir)) != NULL) {
        if (de->d_name[0] == '.') continue;
        size_t nlen = strlen(de->d_name);
        int backup = nlen > 4 && !strcmp(de->d_name+nlen-4, ".bak");
        if (nlen > 4 && !strcmp(de->d_name+nlen-4, ".tmp")) continue;
        size_t len = nlen - (backup ? 4 : 0);
        if (!len || len >= sizeof(dir->name)) continue;
        char full[320];
        snprintf(full, sizeof(full), "%s/%.*s", kSaveDir, (int)len, de->d_name);
        if (backup) {
            if (mc_verify_save_integrity(full)) continue;
            strcat(full, ".bak");
        }
        struct stat st;
        if (stat(full, &st) || !S_ISREG(st.st_mode) || !mc_verify_save_integrity(full)) continue;
        memset(dir, 0, sizeof(*dir));
        memcpy(dir->name, de->d_name, len);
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
typedef struct {
    FILE *fp;
    int is_write;
    int write_err;
    int reservation;
    char final_path[320];
    char tmp_path[336];
} McHandle;
static McHandle g_mc_fds[MAX_MC_FDS];

/* Exact Mega Man Legends save-file integrity verifier:
 * Checks PS1 memory card 'SC' header (bytes 0..1) and, for full 0x1F00-byte MML saves,
 * verifies all 6 Capcom checksum blocks + master checksum at words 0x7BC..0x7BF. */
static int mc_verify_save_integrity(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    /* Cooperative card API: avoid consuming half the 16 KiB fiber stack. */
    static uint32_t save[0x7C0];
    size_t got = fread(save, 1, sizeof(save), f);
    int good = got == sizeof(save) && !ferror(f);
    if (fclose(f) || !good) return 0;
    const uint8_t *b = (const uint8_t *)save;
    if (b[0] != 'S' || b[1] != 'C') return 0;


    static const struct { uint32_t lo, hi, seed_idx; uint32_t x0, x1, x2; int inv0; } kBlks[6] = {
        { 0x000u, 0x05Cu, 0x05Cu, 0x00000000u, 0xE1E1E1E1u, 0x57575757u, 0 },
        { 0x060u, 0x06Cu, 0x06Cu, 0x00000000u, 0x33333333u, 0xCCCCCCCCu, 1 },
        { 0x070u, 0x07Cu, 0x07Cu, 0x69696969u, 0x2B2B2B2Bu, 0xB8B8B8B8u, 0 },
        { 0x080u, 0x0DCu, 0x0DCu, 0x00000000u, 0x1E1E1E1Eu, 0x75757575u, 0 },
        { 0x0E0u, 0x74Cu, 0x74Cu, 0x00000000u, 0x33333333u, 0xCCCCCCCCu, 1 },
        { 0x750u, 0x7B8u, 0x7B8u, 0x96969696u, 0xB2B2B2B2u, 0x8B8B8B8Bu, 0 },
    };
    for (int k = 0; k < 6; k++) {
        uint32_t s0 = 0, s1 = 0, s2 = 0;
        uint32_t seed = save[kBlks[k].seed_idx];
        for (uint32_t i = kBlks[k].lo; i < kBlks[k].hi; i++) {
            uint32_t w = save[i];
            s0 += (w << 16) | (w >> 16);
            if (i & 1u) s1 += w ^ (seed + i);
            else        s2 += w ^ (seed + i);
        }
        uint32_t e0 = (kBlks[k].inv0 ? ~seed : (seed ^ kBlks[k].x0)) + s0;
        uint32_t e1 = (seed ^ kBlks[k].x1) + s1;
        uint32_t e2 = (seed ^ kBlks[k].x2) + s2;
        if (save[kBlks[k].seed_idx + 1u] != e0 ||
            save[kBlks[k].seed_idx + 2u] != e1 ||
            save[kBlks[k].seed_idx + 3u] != e2) {
            return 0;
        }
    }
    uint32_t m_bd = ((save[0x5D] + save[0x6D]) ^ save[0x5C]) +
                    ((save[0x7D] + save[0xDD]) ^ save[0x7C]) +
                    ((save[0x74D] + save[0x7B9]) ^ save[0x74C]);
    uint32_t m_be = ((save[0x5E] + save[0x6E]) ^ save[0x6C]) +
                    ((save[0x7E] + save[0xDE]) ^ save[0xDC]) +
                    ((save[0x74E] + save[0x7BA]) ^ save[0x7B8]);
    uint32_t m_bf = ((save[0x5F] + save[0x6F]) ^ save[0x5C]) +
                    ((save[0x7F] + save[0xDF]) ^ save[0x6C]) +
                    ((save[0x74F] + save[0x7BB]) ^ save[0x7C]);
    uint32_t m_bc = ~m_bd + (m_be ^ 0xAAAAAAAAu) + (m_bf ^ 0x55555555u);
    return (save[0x7BD] == m_bd && save[0x7BE] == m_be &&
            save[0x7BF] == m_bf && save[0x7BC] == m_bc) ? 1 : 0;
}

long psx_mc_open(char *devname, int flag) {
    char path[320];
    if (!mc_make_sd_path(devname, path, sizeof(path))) return -1;
    ensure_save_dir();

    int slot = -1;
    for (int i = 0; i < MAX_MC_FDS; i++) {
        if (!g_mc_fds[i].fp) { slot = i; break; }
    }
    if (slot < 0) return -1;

    McHandle *h = &g_mc_fds[slot];
    memset(h, 0, sizeof(*h));
    snprintf(h->final_path, sizeof(h->final_path), "%s", path);
    snprintf(h->tmp_path, sizeof(h->tmp_path), "%s.tmp", path);

    FILE *fp = NULL;
    if ((flag & O_CREAT) || (flag & O_WRONLY)) {
        h->is_write = 1;
        /* The card writer creates/closes, then reopens to write the full image.
         * Never promote an empty reservation or pre-fill a short write with stale bytes. */
        for (int i=0; i<MAX_MC_FDS; i++)
            if (g_mc_fds[i].fp && g_mc_fds[i].is_write &&
                !strcmp(g_mc_fds[i].final_path, path)) return -1;
        h->reservation = (flag & O_CREAT) != 0;
        fp = fopen(h->tmp_path, "wb");
    } else {
        if (mc_verify_save_integrity(h->final_path)) {
            fp = fopen(h->final_path, "rb");
        }
        if (!fp) {
            /* Automatic backup recovery if primary save is missing, truncated, or fails MML checksum */
            char bak[336];
            snprintf(bak, sizeof(bak), "%s.bak", h->final_path);
            if (mc_verify_save_integrity(bak)) {
                fp = fopen(bak, "rb");
                if (fp) {
                    if (!mc_notice) mc_notice = 1;
                    psx_logf("WARN: recovered checksum-verified backup %s", bak);
                } else {
                    mc_notice = 2;
                    psx_logf("ERR: backup could not be reopened %s", bak);
                }
            } else {
                struct stat st;
                if (!stat(h->final_path, &st) || errno != ENOENT || !stat(bak, &st) || errno != ENOENT) {
                    mc_notice = 2;
                    psx_logf("ERR: no verified save or backup for %s", h->final_path);
                }
            }
        }
    }
    if (!fp) {
        if (h->is_write) mc_notice = 3;
        return -1;
    }
    h->fp = fp;
    psx_logf("MC open fd=%d path=%s flag=0x%X (atomic=%d)", slot + 10, path, flag, h->is_write);
    return (long)(slot + 10);
}

int psx_mc_close(int fd) {
    int slot = fd - 10;
    if (slot < 0 || slot >= MAX_MC_FDS || !g_mc_fds[slot].fp) return -1;
    McHandle *h = &g_mc_fds[slot];
    int err = h->write_err;
    if (h->is_write) {
        if (fflush(h->fp) != 0) err = 1;
        int raw_fd = fileno(h->fp);
        if (raw_fd < 0 || (fsync(raw_fd) && errno != ENOSYS && errno != ENOTSUP)) err = 1;
    }
    if (fclose(h->fp) != 0) err = 1;
    h->fp = NULL;

    if (h->is_write) {
        struct stat st_tmp;
        if (!err && h->reservation && !stat(h->tmp_path, &st_tmp) && !st_tmp.st_size)
            return remove(h->tmp_path);
        if (!err && (stat(h->tmp_path, &st_tmp) || st_tmp.st_size != 0x1F00 ||
                     !mc_verify_save_integrity(h->tmp_path))) {
            psx_logf("ERR: atomic save .tmp length or checksum failed for %s", h->final_path);
            err = 1;
        }
        if (err) {
            mc_notice = 3;
            remove(h->tmp_path);
            psx_logf("ERR: atomic save aborted for %s (preserved previous save)", h->final_path);
            return -1;
        }
        /* Rotate existing checksum-verified save to .bak before atomically replacing with verified .tmp
         * (so a corrupt primary save can never overwrite a known-good .bak!) */
        char bak_path[336];
        snprintf(bak_path, sizeof(bak_path), "%s.bak", h->final_path);
        struct stat st_old;
        char previous[336];
        int moved_old = stat(h->final_path, &st_old) == 0;
        if (!moved_old && errno != ENOENT) goto failed;
        if (moved_old) {
            if (mc_verify_save_integrity(h->final_path))
                strcpy(previous, bak_path);
            else
                snprintf(previous, sizeof(previous), "%s.bad", h->final_path);
            if (remove(previous) && errno != ENOENT) goto failed;
            if (rename(h->final_path, previous)) goto failed;
        }
        if (rename(h->tmp_path, h->final_path)) {
            if (moved_old && rename(previous, h->final_path))
                psx_logf("ERR: rollback failed, previous file at %s", previous);
failed:
            mc_notice = 3;
            psx_logf("ERR: save commit failed for %s errno=%d", h->final_path, errno);
            return -1;
        }
        psx_logf("MC atomic save committed: %s (%ld B)", h->final_path, (long)st_tmp.st_size);
    }
    return err ? -1 : 0;
}

long psx_mc_read(long fd, void *buf, long n) {
    int slot = (int)fd - 10;
    if (slot < 0 || slot >= MAX_MC_FDS || !g_mc_fds[slot].fp || !buf || n < 0) return -1;
    size_t got = fread(buf, 1, (size_t)n, g_mc_fds[slot].fp);
    if (got != (size_t)n || ferror(g_mc_fds[slot].fp)) return -1;
    return (long)got;
}

int psx_mc_write(int fd, char *buf, int n) {
    int slot = fd - 10;
    if (slot < 0 || slot >= MAX_MC_FDS || !g_mc_fds[slot].fp || !buf || n < 0) return -1;
    size_t put = fwrite(buf, 1, (size_t)n, g_mc_fds[slot].fp);
    if (put != (size_t)n) {
        g_mc_fds[slot].write_err = 1;
        psx_logf("ERR: MC short write (%u/%d) on %s", (unsigned)put, n, g_mc_fds[slot].final_path);
        return -1;
    }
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
