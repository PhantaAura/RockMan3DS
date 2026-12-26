#include <3ds.h>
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
} DiscFileEntry;

static char g_base_dir[192] = "sdmc:/3ds/RockMan3DS";
static DiscFileEntry g_files[MAX_DISC_FILES];
static int g_file_count = 0;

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
static size_t g_sec_offset = 0;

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
    snprintf(g_base_dir, sizeof(g_base_dir), "%s", base_dir);
    g_file_count = 0;
    char idx_path[256];
    snprintf(idx_path, sizeof(idx_path), "%s/disc_lba.txt", g_base_dir);
    FILE *f = fopen(idx_path, "r");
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
            if (lba < 0 || sz <= 0 || sz > (512 * 1024 * 1024) || rel[0] == '\0' || strstr(rel, "..") != NULL) {
                skipped++;
                continue;
            }
            DiscFileEntry *e = &g_files[g_file_count++];
            e->lba_start = lba;
            e->size = sz;
            e->sectors = (sz + 2047) / 2048;
            snprintf(e->path, sizeof(e->path), "%s", rel);
        }
    }
    fclose(f);
    psx_logf("CD index loaded: %d files from %s (skipped=%d)", g_file_count, idx_path, skipped);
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
                g_open_fp = fopen(full, "rb");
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
                    if (fseek(g_open_fp, 0, SEEK_END) == 0) {
                        long fsz = ftell(g_open_fp);
                        if (fsz > 0) {
                            g_open_file_bytes = (int32_t)fsz;
                            int32_t fsecs = (g_open_file_bytes + 2047) / 2048;
                            if (is_mod && fsecs > g_files[idx].sectors) {
                                /* Allow oversized mod replacements to span past original ISO size if not overlapping next file */
                                int32_t max_secs = fsecs;
                                if (idx + 1 < g_file_count && g_files[idx + 1].lba_start > g_files[idx].lba_start) {
                                    int32_t gap = g_files[idx + 1].lba_start - g_files[idx].lba_start;
                                    if (max_secs > gap) max_secs = gap;
                                }
                                if (max_secs > g_files[idx].sectors) {
                                    psx_logf("MOD expanded %s: %d -> %d secs", g_files[idx].path,
                                             (int)g_files[idx].sectors, (int)max_secs);
                                    g_files[idx].sectors = max_secs;
                                    g_files[idx].size = g_open_file_bytes;
                                }
                            } else if (g_open_file_bytes < g_files[idx].size) {
                                psx_logf("WARN: truncated CD file %s (%d < %d B)", g_files[idx].path,
                                         (int)g_open_file_bytes, (int)g_files[idx].size);
                            }
                        }
                        fseek(g_open_fp, 0, SEEK_SET);
                    }
                    setvbuf(g_open_fp, g_cd_iobuf, _IOFBF, sizeof(g_cd_iobuf));
                }
            }
        }
    }
    if (!g_open_fp || g_open_idx < 0) {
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
    size_t got = fread(dst2048, 1, 2048, g_open_fp);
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
    g_sync_cb = NULL;
    g_ready_cb = NULL;
    g_sync_pending = 0;
    g_reading = 0;
    g_xa_playing = 0;
    return 1;
}

int CdReset(int mode) {
    (void)mode;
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

int CdSync(int mode, u_char *result) {
    (void)mode;
    if (result) {
        result[0] = g_xa_playing ? (CdlStatStandby | CdlStatRead) : CdlStatStandby;
    }
    return CdlComplete;
}

static int cd_exec_cmd(u_char com, u_char *param, u_char *result, int blocking) {
    u_char stat = CdlStatStandby;
    if (g_xa_playing) stat |= CdlStatRead;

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
            for (int i = 0; i < g_file_count; i++) {
                if (g_cur_lba >= g_files[i].lba_start &&
                    g_cur_lba < g_files[i].lba_start + g_files[i].sectors) {
                    char full[384];
                    snprintf(full, sizeof(full), "%s/mods/%s", g_base_dir, g_files[i].path);
                    FILE *mf = fopen(full, "rb");
                    if (mf) {
                        fclose(mf);
                        psx_logf("MOD override XA: %s", g_files[i].path);
                    } else {
                        snprintf(full, sizeof(full), "%s/%s", g_base_dir, g_files[i].path);
                    }
                    psx_xa_start(full, g_files[i].lba_start, g_cur_lba,
                                 g_files[i].sectors, g_xa_filter_file, g_xa_filter_chan);
                    break;
                }
            }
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
    size_t bytes = (size_t)size * 4u;
    if (g_sec_offset + bytes > sizeof(g_sec_buf)) {
        bytes = (g_sec_offset < sizeof(g_sec_buf)) ? (sizeof(g_sec_buf) - g_sec_offset) : 0;
    }
    if (bytes > 0) {
        memcpy(madr, g_sec_buf + g_sec_offset, bytes);
        g_sec_offset += bytes;
    }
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
    if (g_sync_pending) {
        g_sync_pending = 0;
        CdlCB cb = g_sync_cb;
        if (cb) {
            cb(g_sync_status, g_sync_res);
        }
    }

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
