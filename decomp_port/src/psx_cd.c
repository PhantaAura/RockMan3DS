#include <3ds.h>
#include <errno.h>
#include <sys/stat.h>
#include "psx_mem.h"
#include "psyq/libcd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CdlDiskError
#define CdlDiskError 5
#endif

#define MAX_DISC_FILES 512

typedef struct {
    int32_t lba_start;
    int32_t size;
    int32_t sectors;
    char path[160];
    int xa_missing;
} DiscFileEntry;

static char g_base_dir[192] = "sdmc:/3ds/RockMan3DS";
static DiscFileEntry g_files[MAX_DISC_FILES];
static int g_file_count = 0;
static int language_pack;
static int index_incomplete;

/* Cached open file for fast sequential sector reads (64 KB stdio buffer, zero fseek when sequential!) */
static int g_open_idx = -1;
static FILE *g_open_fp = NULL;
static int32_t g_open_next_lba = -1;
static int32_t g_open_file_bytes = 0;
static char g_cd_iobuf[65536];

/* PsyQ libcd emulation state */
static CdlCB g_sync_cb = NULL;
static CdlCB g_ready_cb = NULL;
static int g_sync_pending = 0;
static u_char g_sync_status = CdlComplete;
static u_char g_sync_res[8];

static int g_reading = 0;
static int g_xa_playing = 0;
static int32_t g_cur_lba = 0;
static int32_t g_xa_lba = 0;
static int32_t g_xa_silent_start_lba = 0;
static u64 g_xa_silent_start_tick = 0;
static int g_xa_silent_paused = 0;
static u64 g_xa_silent_pause_tick = 0;
static u_char g_cd_mode = 0;
static uint8_t g_xa_filter_file = 1;
static uint8_t g_xa_filter_chan = 0;
static uint32_t g_cd_read_errors = 0;

extern int  psx_xa_start(const char *path, int32_t base_lba, int32_t start_lba, int32_t sectors, uint8_t file_no, uint8_t chan_no);
extern void psx_xa_stop(void);
extern void psx_xa_set_vol(int left, int right);
extern int  psx_xa_pump(int32_t *out_lba);

/* Current sector buffer (12-byte Mode2 header+subheader + 2048-byte user data) */
static uint8_t g_sec_buf[12 + 2048];
static size_t g_sec_offset = sizeof(g_sec_buf);

static inline u_char to_bcd(int v) {
    return (u_char)(((v / 10) << 4) | (v % 10));
}

static inline int from_bcd(u_char b) {
    return ((b >> 4) * 10) + (b & 0x0F);
}

CdlLOC *CdIntToPos(int i, CdlLOC *p) {
    int f = i + 150; /* PS1 2-second pregap */
    if (f < 0) f = 0;
    p->minute = to_bcd(f / (60 * 75));
    p->second = to_bcd((f / 75) % 60);
    p->sector = to_bcd(f % 75);
    p->track  = 0;
    return p;
}

int CdPosToInt(CdlLOC *p) {
    int m = from_bcd(p->minute);
    int s = from_bcd(p->second);
    int f = from_bcd(p->sector);
    return (m * 60 + s) * 75 + f - 150;
}

void psx_cd_init_index(const char *base_dir) {
    language_pack=0;
    index_incomplete=1;
    if (g_open_fp) fclose(g_open_fp);
    g_open_fp = NULL;
    g_open_idx = g_open_next_lba = -1;
    g_sec_offset = sizeof(g_sec_buf);
    snprintf(g_base_dir, sizeof(g_base_dir), "%s", base_dir);
    g_file_count = 0;
    char idx_path[256];
    snprintf(idx_path, sizeof(idx_path), "%s/language/disc_lba.txt", g_base_dir);
    FILE *f = fopen(idx_path, "r");
    if(f)language_pack=1;
    else{
        snprintf(idx_path, sizeof(idx_path), "%s/disc_lba.txt", g_base_dir);
        f=fopen(idx_path,"r");
    }
    if (!f) {
        psx_logf("WARN: no disc_lba.txt at %s", idx_path);
        return;
    }
    char line[256];
    int skipped = 0;
    while (fgets(line, sizeof(line), f) && g_file_count < MAX_DISC_FILES) {
        int32_t lba = 0, sz = 0;
        char rel[160];
        if (sscanf(line, "%d\t%d\t%159[^\r\n]", &lba, &sz, rel) == 3) {
            if (lba < 0 || lba > 449849 || sz <= 0 || sz > (512 * 1024 * 1024) || rel[0] == '\0' || strstr(rel, "..") != NULL) {
                skipped++;
                continue;
            }
            if(language_pack && !strncmp(rel,"language/",9)){
                char path[384];
                snprintf(path,sizeof(path),"%s/%s",g_base_dir,rel);
                FILE *asset=fopen(path,"rb");
                long expected=strstr(rel,".XA")?((sz+2047)/2048)*2352L:sz;
                if(!asset || fseek(asset,0,SEEK_END) || ftell(asset)!=expected){
                    psx_logf("ERR: incomplete language file %s",rel);
                    skipped++;
                }
                if(asset)fclose(asset);
            }
            /* Index order is not guaranteed. Keep neighbours in disc order
             * so expansion of a mod cannot cross another file's first LBA. */
            int pos = 0;
            while (pos < g_file_count && g_files[pos].lba_start < lba) ++pos;
            if ((pos && g_files[pos-1].lba_start + g_files[pos-1].sectors > lba) ||
                (pos < g_file_count && lba + (sz+2047)/2048 > g_files[pos].lba_start)) {
                psx_logf("ERR: overlapping disc entry %s at %ld", rel, (long)lba);
                ++skipped;
                continue;
            }
            memmove(g_files+pos+1, g_files+pos, (g_file_count-pos)*sizeof(*g_files));
            ++g_file_count;
            DiscFileEntry *e = &g_files[pos];
            e->xa_missing = 0;
            e->lba_start = lba;
            e->size = sz;
            e->sectors = (sz + 2047) / 2048;
            snprintf(e->path, sizeof(e->path), "%s", rel);
        }
    }
    index_incomplete = skipped || ferror(f) || g_file_count != 247;
    if (language_pack && index_incomplete) language_pack = -1;
    fclose(f);
    psx_logf("CD index loaded: %d files from %s (skipped=%d)", g_file_count, idx_path, skipped);
}

int psx_language_pack(void){return language_pack;}

/* Both installer modes retain the full index. Compact omits XA, and
 * neither mode needs the original disc logo movie. Check once at boot. */
const char *psx_cd_missing_asset(void) {
    if (index_incomplete) return "disc_lba.txt";
    for (int i = 0; i < g_file_count; i++) {
        DiscFileEntry *e = &g_files[i];
        const char *ext = strrchr(e->path, '.');
        if (ext && (!strcmp(ext, ".XA") || !strcmp(ext, ".STR"))) continue;
        if (language_pack && !strncmp(e->path, "language/", 9)) continue;
        char path[384];
        struct stat st;
        snprintf(path, sizeof(path), "%s/%s", g_base_dir, e->path);
        if (!stat(path, &st) && S_ISREG(st.st_mode) && st.st_size >= e->size) continue;
        if (!language_pack) {
            snprintf(path, sizeof(path), "%s/mods/%s", g_base_dir, e->path);
            if (!stat(path, &st) && S_ISREG(st.st_mode) && st.st_size > 0 &&
                st.st_size <= 512L*1024*1024 &&
                (i+1 == g_file_count || (st.st_size+2047)/2048 <= g_files[i+1].lba_start - e->lba_start))
                continue;
        }
        return e->path;
    }
    return NULL;
}

static bool read_lba_user_data(int32_t lba, uint8_t *dst2048) {
    memset(dst2048, 0, 2048);
    /* Fast path: check cached file */
    int idx = g_open_idx;
    if (idx < 0 || idx >= g_file_count ||
        lba < g_files[idx].lba_start || lba >= g_files[idx].lba_start + g_files[idx].sectors) {
        idx = -1;
        for (int i = 0; i < g_file_count; i++) {
            if (lba >= g_files[i].lba_start && lba < g_files[i].lba_start + g_files[i].sectors) {
                idx = i;
                break;
            }
        }
        if (idx != g_open_idx) {
            if (g_open_fp) { fclose(g_open_fp); g_open_fp = NULL; }
            g_open_idx = idx;
            g_open_next_lba = -1;
            g_open_file_bytes = 0;
            if (idx >= 0) {
                char full[384];
                int is_mod = 0;
                /* Drop-in mod support: check sdmc:/3ds/RockMan3DS/mods/<rel> first! */
                snprintf(full, sizeof(full), "%s/mods/%s", g_base_dir, g_files[idx].path);
                g_open_fp = language_pack ? NULL : fopen(full, "rb");
                if (g_open_fp) {
                    is_mod = 1;
                    psx_logf("MOD override: %s (lba=%d)", g_files[idx].path, (int)lba);
                } else {
                    snprintf(full, sizeof(full), "%s/%s", g_base_dir, g_files[idx].path);
                    g_open_fp = fopen(full, "rb");
                    if (!g_open_fp) {
                        psx_logf("ERR: missing CD file %s (lba=%d) - check SD extraction!", full, (int)lba);
                    }
                }
                if (g_open_fp) {
                    setvbuf(g_open_fp, g_cd_iobuf, _IOFBF, sizeof(g_cd_iobuf));
                    long fsz = fseek(g_open_fp, 0, SEEK_END) ? -1 : ftell(g_open_fp);
                    if (fsz <= 0 || fsz > 512L*1024*1024 || (!is_mod && fsz < g_files[idx].size)) {
                        psx_logf("ERR: incomplete CD file %s (actual=%ld indexed=%ld)",
                                 full, fsz, (long)g_files[idx].size);
                        fclose(g_open_fp);
                        g_open_fp = NULL;
                    } else {
                        g_open_file_bytes = is_mod ? (int32_t)fsz : g_files[idx].size;
                        int32_t fsecs = (g_open_file_bytes + 2047) / 2048;
                        if (is_mod && fsecs > g_files[idx].sectors) {
                            if (idx+1 < g_file_count && g_files[idx].lba_start + fsecs > g_files[idx+1].lba_start) {
                                psx_logf("ERR: mod %s overlaps %s", full, g_files[idx+1].path);
                                fclose(g_open_fp);
                                g_open_fp = NULL;
                            } else {
                                g_files[idx].sectors = fsecs;
                            }
                        }
                    }
                }
            }
        }
    }
    if (!g_open_fp || g_open_idx < 0) {
        g_open_idx = -1; /* Retry the open on a subsequent request. */
        psx_logf("ERR: CD sector lba=%d not mapped or file missing", (int)lba);
        return false;
    }
    long off = (long)(lba - g_files[g_open_idx].lba_start) * 2048L;
    if (lba != g_open_next_lba) {
        if (fseek(g_open_fp, off, SEEK_SET) != 0) {
            psx_logf("ERR: CD seek failed on %s (lba=%d)", g_files[g_open_idx].path, (int)lba);
            g_open_next_lba = -1;
            return false;
        }
    }
    size_t expected = 2048u;
    if (g_open_file_bytes > 0 && off < (long)g_open_file_bytes) {
        long rem = (long)g_open_file_bytes - off;
        if (rem < 2048L) expected = (size_t)rem;
    } else if (g_open_file_bytes > 0 && off >= (long)g_open_file_bytes) {
        psx_logf("ERR: CD read past EOF on %s (lba=%d off=%ld len=%d)",
                 g_files[g_open_idx].path, (int)lba, off, (int)g_open_file_bytes);
        g_open_next_lba = -1;
        return false;
    }
    size_t got = fread(dst2048, 1, expected, g_open_fp);
    if (ferror(g_open_fp) || got < expected) {
        psx_logf("ERR: CD read error/truncation on %s (lba=%d got=%u exp=%u)",
                 g_files[g_open_idx].path, (int)lba, (unsigned)got, (unsigned)expected);
        clearerr(g_open_fp);
        g_open_next_lba = -1;
        return false;
    }
    g_open_next_lba = (got == 2048) ? (lba + 1) : -1;
    return true;
}

int CdInit(void) {
    g_sec_offset = sizeof(g_sec_buf);
    g_sync_cb = NULL;
    g_ready_cb = NULL;
    g_sync_pending = 0;
    g_reading = 0;
    g_xa_playing = 0;
    return 1;
}

int CdReset(int mode) {
    (void)mode;
    g_sec_offset = sizeof(g_sec_buf);
    g_sync_cb = NULL;
    g_ready_cb = NULL;
    g_sync_pending = 0;
    g_reading = 0;
    g_xa_playing = 0;
    psx_xa_stop();
    return 1;
}

int CdMix(CdlATV *vol) {
    if (vol) {
        psx_xa_set_vol((int)vol->val0, (int)vol->val2);
    }
    return 1;
}

u_long CdSyncCallback(CdlCB func) {
    CdlCB prev = g_sync_cb;
    g_sync_cb = func;
    return (u_long)(uintptr_t)prev;
}

u_long CdReadyCallback(CdlCB func) {
    CdlCB prev = g_ready_cb;
    g_ready_cb = func;
    return (u_long)(uintptr_t)prev;
}

static u_char cd_drive_status(void) {
    return CdlStatStandby | ((g_reading || g_xa_playing) ? CdlStatRead : 0);
}

/* Pause and seek finish locally. Their callbacks may be registered just
 * after CdControl. Deliver once, even if the callback polls or queues work. */
static void cd_finish_sync(void) {
    if (!g_sync_pending) return;
    g_sync_pending = 0;
    CdlCB cb = g_sync_cb;
    if (cb) {
        u_char response[sizeof(g_sync_res)];
        memcpy(response, g_sync_res, sizeof(response));
        cb(g_sync_status, response);
    }
}

int CdSync(int mode, u_char *result) {
    /* The retail poll loop does not yield to psx_cd_tick. Command completion
     * is independent of sector delivery via CdReadyCallback. */
    (void)mode;
    cd_finish_sync();
    if (result) result[0] = cd_drive_status();
    return g_sync_pending ? 0 : CdlComplete;
}

/* Missing Compact files stay absent until the next disc index load.
 * Retry transient device errors. Never keep playing a previous request. */
static void start_xa_at(int32_t lba, uint8_t file, uint8_t channel) {
    for (int i = 0; i < g_file_count; ++i) {
        DiscFileEntry *e = &g_files[i];
        if (lba < e->lba_start || lba >= e->lba_start + e->sectors) continue;
        if (e->xa_missing) break;
        char full[384];
        snprintf(full, sizeof(full), "%s/mods/%s", g_base_dir, e->path);
        FILE *mod = language_pack ? NULL : fopen(full, "rb");
        if (mod) {
            fclose(mod);
            psx_logf("MOD override XA: %s", e->path);
        } else {
            snprintf(full, sizeof(full), "%s/%s", g_base_dir, e->path);
        }
        /* psx_xa_start stops the old stream before opening the new one. */
        int result = psx_xa_start(full, e->lba_start, lba, e->sectors, file, channel);
        e->xa_missing = result == -ENOENT;
        return;
    }
    psx_xa_stop();
}

static int cd_exec_cmd(u_char com, u_char *param, u_char *result, int blocking) {
    u_char stat = cd_drive_status();

    switch (com) {
        case CdlNop:
            if (result) result[0] = stat;
            break;

        case CdlSetmode:
            if (param) g_cd_mode = param[0];
            if (result) result[0] = stat;
            break;

        case CdlSetfilter:
            if (param) {
                g_xa_filter_file = param[0];
                g_xa_filter_chan = param[1];
            }
            if (result) result[0] = stat;
            break;

        case CdlSetloc:
            if (param) g_cur_lba = CdPosToInt((CdlLOC *)param);
            if (result) result[0] = stat;
            break;

        case CdlSeekL:
            if (param) g_cur_lba = CdPosToInt((CdlLOC *)param);
            g_reading = 0;
            g_xa_playing = 0;
            psx_xa_stop();
            if (result) result[0] = CdlStatStandby;
            if (!blocking) {
                g_sync_pending = 1;
                g_sync_status = CdlComplete;
                g_sync_res[0] = CdlStatStandby;
            }
            break;

        case CdlReadN:
            if (param) g_cur_lba = CdPosToInt((CdlLOC *)param);
            g_reading = 1;
            g_xa_playing = 0;
            psx_xa_stop();
            if (result) result[0] = CdlStatStandby | CdlStatRead;
            break;

        case CdlReadS:
            if (param) g_cur_lba = CdPosToInt((CdlLOC *)param);
            g_reading = 0;
            g_xa_playing = 1;
            g_xa_lba = g_cur_lba;
            g_xa_silent_start_lba = g_cur_lba;
            g_xa_silent_start_tick = svcGetSystemTick();
            if (g_xa_silent_paused) g_xa_silent_pause_tick = g_xa_silent_start_tick;
            start_xa_at(g_cur_lba, g_xa_filter_file, g_xa_filter_chan);
            if (result) result[0] = CdlStatStandby | CdlStatRead;
            break;

        case CdlPause:
            g_reading = 0;
            g_xa_playing = 0;
            psx_xa_stop();
            if (result) result[0] = CdlStatStandby;
            if (!blocking) {
                /* Defer CdlComplete to psx_cd_tick() so callers that register
                 * CdSyncCallback(Cd_sync_cb) right after CdControl(CdlPause) receive it! */
                g_sync_pending = 1;
                g_sync_status = CdlComplete;
                g_sync_res[0] = CdlStatStandby;
            }
            break;

        case CdlGetlocP:
            if (result) {
                memset(result, 0, 8);
                result[0] = 1; /* track 1 */
                result[1] = 1; /* index 1 */
                CdlLOC loc;
                CdIntToPos(g_xa_lba, &loc);
                result[5] = loc.minute;
                result[6] = loc.second;
                result[7] = loc.sector;
            }
            break;

        default:
            if (result) result[0] = stat;
            break;
    }
    return 1;
}

int CdControl(u_char com, u_char *param, u_char *result) {
    return cd_exec_cmd(com, param, result, 0);
}

int CdControlB(u_char com, u_char *param, u_char *result) {
    return cd_exec_cmd(com, param, result, 1);
}

int CdGetSector(void *madr, int size) {
    if (!madr || size <= 0 || (size_t)size > (sizeof(g_sec_buf)-g_sec_offset)/4u) return 0;
    size_t bytes = (size_t)size * 4u;
    memcpy(madr, g_sec_buf + g_sec_offset, bytes);
    g_sec_offset += bytes;
    return 1;
}

void psx_cd_set_paused(int paused) {
    if (paused && !g_xa_silent_paused) {
        g_xa_silent_pause_tick = svcGetSystemTick();
        g_xa_silent_paused = 1;
    } else if (!paused && g_xa_silent_paused) {
        u64 now = svcGetSystemTick();
        if (now > g_xa_silent_pause_tick) {
            g_xa_silent_start_tick += (now - g_xa_silent_pause_tick);
        }
        g_xa_silent_paused = 0;
    }
}

void psx_cd_shutdown(void) {
    if (g_open_fp) {
        fclose(g_open_fp);
        g_open_fp = NULL;
    }
    g_open_idx = -1;
    g_open_next_lba = -1;
}

/* Called once per frame from VSync / DrawOTag to pump CD callbacks safely */
void psx_cd_tick(void) {
    /* 1. Deliver pending async CdlComplete (CdlPause / CdlSeekL) */
    cd_finish_sync();

    /* 2. Pump real XA ADPCM stream (or wall-clock 150/75 sec/s silent fallback if .XA missing) */
    if (g_xa_playing) {
        if (!psx_xa_pump(&g_xa_lba) && !g_xa_silent_paused) {
            u64 now = svcGetSystemTick();
            u64 elapsed = (now >= g_xa_silent_start_tick) ? (now - g_xa_silent_start_tick) : 0ULL;
            uint32_t sec_per_s = (g_cd_mode & CdlModeSpeed) ? 150u : 75u;
            int32_t adv = (int32_t)((elapsed * (u64)sec_per_s) / (u64)SYSCLOCK_ARM11);
            int32_t target = g_xa_silent_start_lba + adv;
            if (target > g_xa_lba) g_xa_lba = target;
        }
    }

    /* 3. Deliver up to 8 sectors per frame (<= CD_RING_SLOTS=10) so ring never overflows */
    for (int s = 0; s < 8 && g_reading && g_ready_cb; s++) {
        CdlLOC loc;
        CdIntToPos(g_cur_lba, &loc);
        memset(g_sec_buf, 0, 12);
        g_sec_buf[0] = loc.minute;
        g_sec_buf[1] = loc.second;
        g_sec_buf[2] = loc.sector;
        g_sec_buf[3] = 2; /* Mode 2 */
        if (!read_lba_user_data(g_cur_lba, g_sec_buf + 12)) {
            g_sec_offset = sizeof(g_sec_buf);
            g_cd_read_errors++;
            g_reading = 0;
            u_char err_res[8] = { CdlStatStandby | CdlStatError, 0, 0, 0, 0, 0, 0, 0 };
            CdlCB cb = g_ready_cb;
            if (cb) cb(CdlDiskError, err_res);
            break;
        }
        g_sec_offset = 0;
        g_cur_lba++;

        u_char res[8] = { CdlStatStandby | CdlStatRead, 0, 0, 0, 0, 0, 0, 0 };
        CdlCB cb = g_ready_cb;
        cb(CdlDataReady, res);
    }
}
