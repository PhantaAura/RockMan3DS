#include <3ds.h>
#include <citro3d.h>
#include "psx_mem.h"
#include "psx_botui.h"
#include "psyq/libgpu.h"
#include "psyq/libetc.h"
#include "psx_vshader_shbin.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

extern void psx_cd_tick(void);
extern void psx_snd_tick_60hz(void);
extern void psx_snd_get_stats(uint32_t *sfx, uint32_t *seq_notes, uint32_t *xa_secs);
extern uint32_t psx_snd_get_underruns(void);
extern void SsQuit(void);
#include "game.h"
#include "scene.h"
extern u_long D_800A4D40[2][0x1000];
extern u_long D_8009BF88[2][0x200];
extern u_long D_8009AE48[2][0x200];
extern char __end__[];

static inline int is_valid_ot_ptr(uintptr_t p) {
    /* Every valid PS1 OT node / primitive lives 4-byte aligned in ELF static RAM or g_psx_ram */
    uintptr_t hi = (uintptr_t)__end__;
    return ((p & 3u) == 0u) && (p >= 0x00100000u) && (p <= hi - 8u);
}

#define DISPLAY_TRANSFER_FLAGS \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGB8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

#define MAX_PSX_VERTS   32768
#define MAX_PSX_BATCHES 4096
#define TEX_NORMAL_SLOTS 96
#define TEX_CACHE_SLOTS 128 /* signed byte hash hints: 0..127, -1 is empty */
#define TEX_HASH_SIZE   1024
#define TEX_HASH_MASK   (TEX_HASH_SIZE - 1)

typedef struct {
    float x, y;
    float u, v;
    uint8_t r, g, b, a;
    float depth;
} PsxVert;

typedef struct {
    uint32_t first_vert;
    uint32_t vert_count;
    int tex_slot;        /* -1 if untextured */
    uint8_t raw_tex;
    uint8_t semi;
    uint8_t abr;
    uint8_t nearest; /* 0=default, 1=nearest, 2=nearest with sprite UV wrap */
    int16_t clip_x, clip_y, clip_w, clip_h;
} DrawBatch;

typedef struct {
    uint32_t key;        /* (tpage_base << 16) | clut */
    uint32_t page_gen;
    uint32_t clut_gen;
    uint32_t vram_gen;   /* Global VRAM generation when last verified clean */
    uint32_t dirty_ymask; /* Accumulated 8px tile-row dirty mask for partial O3DS VRAM decode */
    uint32_t window;
    uint32_t last_frame;
    uint8_t inited;
    uint8_t compact;
    uint8_t valid;
    uint8_t has_opaque;  /* Any alpha==0xFF texel in CLUT/page (for 1-pass semi skip) */
    uint8_t has_stp;     /* Any alpha==0x80 STP texel in CLUT/page (for 1-pass semi skip) */
    uint8_t cur_filter;  /* 0=nearest, 1=linear, 2=nearest with UV wrap */
    C3D_Tex tex;
} TexCacheEntry;

/* 1 MB PS1 shadow VRAM (1024 x 512 x 16-bit RGB555) */
static uint16_t g_vram[512][1024];
/* Fine-grained dirty tracking: 32 halfword pages + per-16px CLUT blocks (512 x 64) */
static uint32_t g_page_gen[2][16];
static uint32_t g_clut_gen[512][64];
static uint32_t g_vram_gen = 1;
static int8_t   g_tex_hash[TEX_HASH_SIZE];
static uint32_t g_last_tex_key = 0xFFFFFFFFu;
static uint32_t g_last_tex_win = 0xFFFFFFFFu;
static uint32_t g_last_tex_vram_gen = 0;
static int      g_last_tex_slot = -1;

/* Precomputed OT stereo depth LUT (eliminates 4096 vdiv.f32 per frame) and UV LUTs */
static float g_ot_depth_lut[4096];
static float g_uv_lut[257];
static float g_v_lut[257];

static u64 g_last_vblank_tick = 0;
static u64 g_fps_window_tick = 0;
static uint32_t g_fps_window_frames = 0;
int g_3ds_fps_x10 = 300;
int g_psx_in_interp_frame = 0;

static DRAWENV g_draw_env;
static DISPENV g_disp_env;
static int g_disp_mask = 1;
static uint16_t g_cur_tpage = 0;
static uint32_t g_window, g_pass;
static bool g_target_valid[2];
static uint32_t texture_window(const RECT *tw) {
    if (!tw || tw->w <= 0 || tw->h <= 0) return 0;
    unsigned mx = (-(unsigned)tw->w >> 3) & 31;
    unsigned my = (-(unsigned)tw->h >> 3) & 31;
    return mx | (my << 5) | (((tw->x >> 3) & mx) << 10) | (((tw->y >> 3) & my) << 15);
}

static inline int window_coord(int x, unsigned mask, unsigned offset) {
    unsigned bits = (mask & 31) << 3;
    return (x & ~bits) | ((offset << 3) & bits);
}
static volatile VSYNC_FUNC g_vsync_cb = NULL;
static volatile uint32_t g_vsync_ticks = 0;
static uint32_t g_frame_count = 0, g_mid_count = 0;
static uint32_t g_total_prims = 0;
static uint32_t g_load_images = 0;
static uint32_t g_tex_uploads = 0;
static int g_dump_enabled = 0;
static float g_cur_stereo_depth = 0.0f;

/* citro3d PICA200 state */
static int g_c3d_ready = 0;
static C3D_RenderTarget *g_top_target = NULL;
static C3D_RenderTarget *g_top_right  = NULL;
static C3D_RenderTarget *g_bot_target = NULL;
static DVLB_s *g_vshader_dvlb = NULL;
static shaderProgram_s g_shader_prog;
static int g_u_proj = -1;
static int g_u_eye  = -1;
static C3D_Mtx g_proj_mtx;
static PsxVert *g_vbo_buf[2] = { NULL, NULL };
static uint32_t g_vbo_cap[2] = { MAX_PSX_VERTS, MAX_PSX_VERTS };
static int g_vbo_idx = 0;
static PsxVert *g_vbo = NULL;
static uint32_t g_vert_capacity = MAX_PSX_VERTS;
static bool g_frame_began = false;

/* Lightweight per-phase profiling accumulators (reported in FRAME log) */
static u64 g_prof_last_end_tick = 0;
static u64 g_prof_sim_ticks = 0;
static u64 g_prof_ot_ticks = 0;
static u64 g_prof_sync_ticks = 0;
static u64 g_prof_sub_ticks = 0;
static u64 g_prof_bot_ticks = 0;
static u64 g_prof_slp_ticks = 0;
static uint32_t g_prof_frames = 0;

static void ensure_frame_began(void) {
    if (g_c3d_ready && !g_frame_began) {
        u64 t0 = svcGetSystemTick();
        /* Wait ONLY for PICA200 completion (0), NEVER C3D_FRAME_SYNCDRAW:
         * main.c + psx_vsync_wait_step() already pace VBlank; C3D_FRAME_SYNCDRAW
         * called an extra gspWaitForVBlank(), stealing 16.67 ms out of every 33.3 ms frame! */
        C3D_FrameBegin(0);
        g_prof_sync_ticks += svcGetSystemTick() - t0;
        g_frame_began = true;
    }
}
static DrawBatch g_initial_batches[MAX_PSX_BATCHES];
static DrawBatch *g_batches = g_initial_batches;
static uint32_t g_batch_capacity = MAX_PSX_BATCHES;
static TexCacheEntry g_tex_cache[TEX_CACHE_SLOTS + 1]; /* Last entry never enters the signed hash. */
static int g_tex_slot_cap = TEX_NORMAL_SLOTS;
static bool g_tex_alloc_blocked;

/* Precomputed 8x8 Morton offsets (morton3(x, y)) */
static uint8_t g_morton8[8][8];

static void init_morton_table(void) {
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 8; x++) {
            uint8_t m = 0;
            for (int b = 0; b < 3; b++) {
                m |= (uint8_t)(((x >> b) & 1) << (b * 2));
                m |= (uint8_t)(((y >> b) & 1) << (b * 2 + 1));
            }
            g_morton8[y][x] = m;
        }
    }
}

bool psx_gpu_init_3ds(void) {
    g_vert_capacity = MAX_PSX_VERTS;
    g_vbo_cap[0] = g_vbo_cap[1] = MAX_PSX_VERTS;
    g_vbo_idx = 0;
    g_vram_gen = 1;
    g_last_tex_slot = -1;
    memset(g_target_valid, 0, sizeof(g_target_valid));
    memset(g_vram, 0, sizeof(g_vram));
    memset(g_page_gen, 0, sizeof(g_page_gen));
    memset(g_clut_gen, 0, sizeof(g_clut_gen));
    memset(g_tex_cache, 0, sizeof(g_tex_cache));
    memset(g_tex_hash, -1, sizeof(g_tex_hash));
    g_tex_slot_cap = TEX_NORMAL_SLOTS;
    g_last_vblank_tick = svcGetSystemTick();
    g_fps_window_tick = g_last_vblank_tick;
    init_morton_table();
    for (int i = 0; i < 4096; i++) {
        float norm = 1.0f - 1.0f / (1.0f + (float)i * 0.0025f);
        g_ot_depth_lut[i] = (norm - 0.25f) * 11.0f;
    }
    for (int i = 0; i <= 256; i++) {
        g_uv_lut[i] = ((float)i + 0.5f) * (1.0f / 256.0f);
        g_v_lut[i]  = 1.0f - g_uv_lut[i];
    }

    FILE *f = fopen("sdmc:/3ds/RockMan3DS/dump_frames.flag", "rb");
    if (f) { g_dump_enabled = 1; fclose(f); }

    /* A stereo frame submits both top-screen draws before the bottom UI. */
    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2u)) {
        psx_logf("ERR: C3D_Init failed (linearFree=%u KB)!", (unsigned)(linearSpaceFree() / 1024u));
        return false;
    }

    g_c3d_ready = 1; /* Shutdown also owns partial initialization. */
    /* RGB8 render targets save 25% PICA200 VRAM fillrate & Display Transfer bandwidth (no dst-alpha blend used). */
    g_top_target = C3D_RenderTargetCreate(240, 400, GPU_RB_RGB8, (C3D_DEPTHTYPE)-1);
    g_top_right  = C3D_RenderTargetCreate(240, 400, GPU_RB_RGB8, (C3D_DEPTHTYPE)-1);
    g_bot_target = C3D_RenderTargetCreate(240, 320, GPU_RB_RGB8, (C3D_DEPTHTYPE)-1);
    if (!g_top_target || !g_top_right || !g_bot_target) {
        psx_logf("ERR: C3D_RenderTargetCreate failed (linearFree=%u KB)!", (unsigned)(linearSpaceFree() / 1024u));
        return false;
    }
    C3D_RenderTargetSetOutput(g_top_target, GFX_TOP, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);
    C3D_RenderTargetSetOutput(g_top_right,  GFX_TOP, GFX_RIGHT, DISPLAY_TRANSFER_FLAGS);
    C3D_RenderTargetSetOutput(g_bot_target, GFX_BOTTOM, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);

    g_vshader_dvlb = DVLB_ParseFile((u32 *)psx_vshader_shbin, psx_vshader_shbin_size);
    if (!g_vshader_dvlb) return false;
    shaderProgramInit(&g_shader_prog);
    if (R_FAILED(shaderProgramSetVsh(&g_shader_prog, &g_vshader_dvlb->DVLE[0]))) return false;
    g_u_proj = shaderInstanceGetUniformLocation(g_shader_prog.vertexShader, "projection");
    g_u_eye  = shaderInstanceGetUniformLocation(g_shader_prog.vertexShader, "eyeShift");

    /* 4:3 (320x240) centered inside 400x240 native 3DS top screen */
    Mtx_OrthoTilt(&g_proj_mtx, -40.0f, 360.0f, 240.0f, 0.0f, -1.0f, 1.0f, true);

    g_vbo_buf[0] = (PsxVert *)linearAlloc(MAX_PSX_VERTS * sizeof(PsxVert));
    g_vbo_buf[1] = (PsxVert *)linearAlloc(MAX_PSX_VERTS * sizeof(PsxVert));
    if (!g_vbo_buf[0] || !g_vbo_buf[1]) {
        psx_logf("ERR: linearAlloc double VBO failed (linearFree=%u KB)!", (unsigned)(linearSpaceFree() / 1024u));
        return false;
    }
    g_vbo = g_vbo_buf[0];

    TexCacheEntry *atlas = &g_tex_cache[TEX_CACHE_SLOTS];
    if (C3D_TexInit(&atlas->tex, 256, 256, GPU_RGBA5551)) {
        C3D_TexSetFilter(&atlas->tex, GPU_NEAREST, GPU_NEAREST);
        C3D_TexSetWrap(&atlas->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        atlas->inited = atlas->compact = atlas->has_opaque = 1;
    } else psx_logf("WARN: small sprite reserve unavailable");

    if (!psx_botui_init(&g_shader_prog, g_u_proj, g_u_eye)) return false;
    psx_logf("citro3d PICA200 GPU initialized (400x240 3D top + 320x240 bot UI, %d tex slots, linearFree=%u KB)",
             g_tex_slot_cap, (unsigned)(linearSpaceFree() / 1024u));
    return true;
}

void psx_gpu_shutdown_3ds(void) {
    if (!g_c3d_ready) return;
    psx_botui_shutdown();
    if (g_batches != g_initial_batches) free(g_batches);
    g_batches = g_initial_batches;
    g_batch_capacity = MAX_PSX_BATCHES;
    for (int i = 0; i <= TEX_CACHE_SLOTS; i++) {
        if (g_tex_cache[i].inited) {
            C3D_TexDelete(&g_tex_cache[i].tex);
            g_tex_cache[i].inited = 0;
        }
    }
    if (g_vbo_buf[0]) { linearFree(g_vbo_buf[0]); g_vbo_buf[0] = NULL; }
    if (g_vbo_buf[1]) { linearFree(g_vbo_buf[1]); g_vbo_buf[1] = NULL; }
    g_vbo = NULL;
    if (g_vshader_dvlb) {
        shaderProgramFree(&g_shader_prog);
        DVLB_Free(g_vshader_dvlb);
        g_vshader_dvlb = NULL;
    }
    if (g_bot_target) { C3D_RenderTargetDelete(g_bot_target); g_bot_target = NULL; }
    if (g_top_right)  { C3D_RenderTargetDelete(g_top_right);  g_top_right  = NULL; }
    if (g_top_target) { C3D_RenderTargetDelete(g_top_target); g_top_target = NULL; }
    C3D_Fini();
    g_c3d_ready = 0;
}

uint32_t psx_gpu_frame_count(void) { return g_frame_count; }

void psx_vsync_wait_step(void) {
    if (!psx_app_pump()) {
        psx_logf("Close requested at frame %u; exiting", (unsigned)g_frame_count);
        extern void psx_app_exit_clean(void);
        psx_app_exit_clean();
    }
    /* Match PS1 hardware 60 Hz VBlank interrupt behavior:
     * If CPU/GPU work already consumed >= 1 VBlank (16.67ms), catch up Vsync_count
     * immediately instead of sleeping for an extra redundant VBlank (fixes 18fps drop!). */
    const u64 ticks_per_vblank = SYSCLOCK_ARM11 / 60;
    u64 now = svcGetSystemTick();
    if (g_last_vblank_tick == 0) g_last_vblank_tick = now;
    u64 elapsed = now - g_last_vblank_tick;
    if (elapsed >= ticks_per_vblank) {
        g_last_vblank_tick += ticks_per_vblank;
        if (now - g_last_vblank_tick > ticks_per_vblank * 3) {
            g_last_vblank_tick = now;
        }
    } else {
        u64 ts0 = svcGetSystemTick();
        gspWaitForVBlank();
        g_last_vblank_tick = svcGetSystemTick();
        g_prof_slp_ticks += g_last_vblank_tick - ts0;
    }
    g_vsync_ticks++;
    psx_snd_tick_60hz();
    VSYNC_FUNC cb = g_vsync_cb;
    if (cb) cb();
}

void ResetCallback(void) { g_vsync_cb = NULL; }
void StopCallback(void)  { g_vsync_cb = NULL; }
long SetVideoMode(long mode) { (void)mode; return MODE_NTSC; }
void VSyncCallback(VSYNC_FUNC func) { g_vsync_cb = func; }

int VSync(int mode) {
    if (mode == 1) return (int)g_vsync_ticks;
    psx_vsync_wait_step();
    psx_cd_tick();
    return (int)g_vsync_ticks;
}

int ResetGraph(int mode) { (void)mode; return 0; }
long DrawSync(long mode) { (void)mode; return 0; }
void SetDispMask(int mask) { g_disp_mask = mask; }
u_short GetTPage(int tp, int abr, int x, int y) { return (u_short)getTPage(tp, abr, x, y); }
u_short GetClut(int x, int y) { return (u_short)getClut(x, y); }

DRAWENV *SetDefDrawEnv(DRAWENV *env, int x, int y, int w, int h) {
    memset(env, 0, sizeof(*env));
    env->clip.x = (short)x; env->clip.y = (short)y;
    env->clip.w = (short)w; env->clip.h = (short)h;
    env->ofs[0] = (short)x; env->ofs[1] = (short)y;
    env->dtd = 1;
    return env;
}

DISPENV *SetDefDispEnv(DISPENV *disp, int x, int y, int w, int h) {
    memset(disp, 0, sizeof(*disp));
    disp->disp.x = (short)x; disp->disp.y = (short)y;
    disp->disp.w = (short)w; disp->disp.h = (short)h;
    return disp;
}

static inline uint16_t rgb888_to_psx555(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r >> 3) & 31) | (((g >> 3) & 31) << 5) | (((b >> 3) & 31) << 10));
}

static void notify_tex_cache_dirty_pages(int r, uint16_t px_mask, uint32_t ymask) {
    for (int i = 0; i < g_tex_slot_cap; i++) {
        TexCacheEntry *e = &g_tex_cache[i];
        if (!e->valid) continue;
        if (((e->key >> 20) & 1u) != (uint32_t)r) continue;
        int e_px = (int)((e->key >> 16) & 0x0Fu);
        int e_tp = (int)((e->key >> 23) & 3u);
        int cols = (e_tp == 0) ? 1 : (e_tp == 1 ? 2 : 4);
        for (int c = 0; c < cols; c++) {
            if (px_mask & (1u << ((e_px + c) & 15))) {
                e->dirty_ymask |= ymask;
                break;
            }
        }
    }
}

static void mark_vram_rect_dirty(int x0, int y0, int w, int h) {
    g_vram_gen++;
    g_last_tex_slot = -1;
    int px0 = (x0 & 1023) >> 6;
    int px1 = ((x0 + w - 1) & 1023) >> 6;
    int bx0 = (x0 & 1023) >> 4;
    int bx1 = ((x0 + w - 1) & 1023) >> 4;
    uint32_t ymask[2] = { 0u, 0u };
    for (int dy = 0; dy < h; dy++) {
        int vy = (y0 + dy) & 511;
        ymask[vy >> 8] |= (1u << ((vy & 255) >> 3));
        if ((x0 & 1023) + w <= 1024) {
            for (int bx = bx0; bx <= bx1; bx++) g_clut_gen[vy][bx & 63]++;
        } else {
            for (int bx = 0; bx < 64; bx++) g_clut_gen[vy][bx]++;
        }
    }
    uint16_t px_mask = 0;
    if ((x0 & 1023) + w <= 1024) {
        for (int px = px0; px <= px1; px++) px_mask |= (uint16_t)(1u << (px & 15));
    } else {
        px_mask = 0xFFFFu;
    }
    for (int r = 0; r < 2; r++) {
        if (!ymask[r]) continue;
        for (int px = 0; px < 16; px++) {
            if (px_mask & (1u << px)) g_page_gen[r][px]++;
        }
        notify_tex_cache_dirty_pages(r, px_mask, ymask[r]);
    }
}

int ClearImage(RECT *rect, u_char r, u_char g, u_char b) {
    if (g_psx_in_interp_frame) return 0;
    if (!rect || rect->w <= 0 || rect->h <= 0) return 0;
    uint16_t c = rgb888_to_psx555(r, g, b);
    int x0 = rect->x < 0 ? 0 : rect->x;
    int y0 = rect->y < 0 ? 0 : rect->y;
    int x1 = rect->x + rect->w;
    if (x1 > 1024) x1 = 1024;
    int y1 = rect->y + rect->h;
    if (y1 > 512) y1 = 512;
    int changed = 0;
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            if (g_vram[y][x] != c) {
                g_vram[y][x] = c;
                changed = 1;
            }
        }
    }
    if (changed) mark_vram_rect_dirty(x0, y0, x1 - x0, y1 - y0);
    return 0;
}

DRAWENV *PutDrawEnv(DRAWENV *env) {
    if (env) g_draw_env = *env;
    return env;
}

DISPENV *PutDispEnv(DISPENV *env) {
    if (env) g_disp_env = *env;
    return env;
}

int LoadImage(RECT *recp, u_long *p) {
    if (g_psx_in_interp_frame) return 0;
    if (!recp || !p || recp->w <= 0 || recp->h <= 0 || recp->w > 1024 || recp->h > 512) return 0;
    g_load_images++;
    const uint16_t *src = (const uint16_t *)p;
    int x0 = recp->x, y0 = recp->y, w = recp->w, h = recp->h;
    int bx0 = (x0 & 1023) >> 4;
    int bx1 = ((x0 + w - 1) & 1023) >> 4;
    int changed = 0;
    uint32_t ymask[2] = { 0u, 0u };
    for (int dy = 0; dy < h; dy++) {
        int vy = (y0 + dy) & 511;
        uint16_t *dst_row = g_vram[vy];
        const uint16_t *src_row = src + dy * w;
        int row_changed = 0;
        if (x0 >= 0 && x0 + w <= 1024) {
            if (memcmp(&dst_row[x0], src_row, (size_t)w * 2u) != 0) {
                memcpy(&dst_row[x0], src_row, (size_t)w * 2u);
                row_changed = 1;
            }
        } else {
            for (int dx = 0; dx < w; dx++) {
                int vx = (x0 + dx) & 1023;
                if (dst_row[vx] != src_row[dx]) {
                    dst_row[vx] = src_row[dx];
                    row_changed = 1;
                }
            }
        }
        if (row_changed) {
            changed = 1;
            ymask[vy >> 8] |= (1u << ((vy & 255) >> 3));
            if ((x0 & 1023) + w <= 1024) {
                for (int bx = bx0; bx <= bx1; bx++) g_clut_gen[vy][bx & 63]++;
            } else {
                for (int bx = 0; bx < 64; bx++) g_clut_gen[vy][bx]++;
            }
        }
    }
    if (changed) {
        g_vram_gen++;
        g_last_tex_slot = -1;
        int px0 = (x0 & 1023) >> 6;
        int px1 = ((x0 + w - 1) & 1023) >> 6;
        uint16_t px_mask = 0;
        if ((x0 & 1023) + w <= 1024) {
            for (int px = px0; px <= px1; px++) px_mask |= (uint16_t)(1u << (px & 15));
        } else {
            px_mask = 0xFFFFu;
        }
        for (int r = 0; r < 2; r++) {
            if (!ymask[r]) continue;
            for (int px = 0; px < 16; px++) {
                if (px_mask & (1u << px)) g_page_gen[r][px]++;
            }
            notify_tex_cache_dirty_pages(r, px_mask, ymask[r]);
        }
    }
    return 0;
}

int StoreImage(RECT *recp, u_long *p) {
    if (!recp || !p || recp->w <= 0 || recp->h <= 0 || recp->w > 1024 || recp->h > 512) return 0;
    uint16_t *dst = (uint16_t *)p;
    int x0 = recp->x, y0 = recp->y, w = recp->w, h = recp->h;
    for (int dy = 0; dy < h; dy++) {
        int vy = (y0 + dy) & 511;
        for (int dx = 0; dx < w; dx++) {
            dst[dy * w + dx] = g_vram[vy][(x0 + dx) & 1023];
        }
    }
    return 0;
}

int MoveImage(RECT *rect, int x, int y) {
    if (g_psx_in_interp_frame) return 0;
    if (!rect || rect->w <= 0 || rect->h <= 0 || rect->w > 1024 || rect->h > 512) return 0;
    int w = rect->w, h = rect->h;
    /* Read back only copies fully contained in the visible 320x240 page.
     * Texture-to-texture transfers stay on the shadow VRAM path. */
    int sx = rect->x - g_disp_env.disp.x;
    int sy = rect->y - g_disp_env.disp.y;
    if (g_target_valid[0] && g_disp_mask && g_disp_env.disp.w == 320 && g_disp_env.disp.h == 240 &&
        sx >= 0 && sy >= 0 && sx+w <= 320 && sy+h <= 240 &&
        rect->x >= 0 && rect->y >= 0 && rect->x+w <= 1024 && rect->y+h <= 512) {
        const u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
        if (fb && gfxGetScreenFormat(GFX_TOP) == GSP_BGR8_OES) {
            for (int row=0; row<h; ++row) for (int col=0; col<w; ++col) {
                const u8 *pixel = fb+3*((40+sx+col)*240+239-sy-row);
                g_vram[rect->y+row][rect->x+col] = rgb888_to_psx555(pixel[2],pixel[1],pixel[0]);
            }
            mark_vram_rect_dirty(rect->x,rect->y,w,h);
        }
    }
    if ((rect->x & 1023) == (x & 1023) && (rect->y & 511) == (y & 511)) return 0;
    int y_rev = (y > rect->y && y < rect->y + h);
    int x_rev = (x > rect->x && x < rect->x + w);
    for (int i = 0; i < h; i++) {
        int dy = y_rev ? (h - 1 - i) : i;
        int sy = (rect->y + dy) & 511;
        int dy_v = (y + dy) & 511;
        for (int j = 0; j < w; j++) {
            int dx = x_rev ? (w - 1 - j) : j;
            g_vram[dy_v][(x + dx) & 1023] = g_vram[sy][(rect->x + dx) & 1023];
        }
    }
    mark_vram_rect_dirty(x, y, w, h);
    return 0;
}

void SetDrawMode(DR_MODE *p, int dfe, int dtd, int tpage, RECT *tw) {
    (void)dfe; (void)dtd;
    if (!p) return;
    setlen(p, 2);
    p->code[0] = 0xE1000000u | ((uint32_t)tpage & 0xFFFFu);
    p->code[1] = 0xE2000000u | texture_window(tw);
}

void SetDrawArea(DR_AREA *p, RECT *r) {
    if (!p || !r) return;
    setlen(p, 2);
    uint32_t x0 = (uint32_t)(r->x & 0x3FF), y0 = (uint32_t)(r->y & 0x1FF);
    uint32_t x1 = (uint32_t)((r->x + r->w - 1) & 0x3FF), y1 = (uint32_t)((r->y + r->h - 1) & 0x1FF);
    p->code[0] = 0xE3000000u | x0 | (y0 << 10);
    p->code[1] = 0xE4000000u | x1 | (y1 << 10);
}

void SetTile(TILE *p) {
    if (p) setTile(p);
}

void SetSemiTrans(void *p, int abe) {
    if (p) setSemiTrans(p, abe);
}

void SetDrawMove(void *p, RECT *rect, int x, int y) {
    if (!p || !rect) return;
    uint32_t *w = (uint32_t *)p;
    setlen(p, 4);
    w[1] = 0x80000000u;
    w[2] = ((uint32_t)(rect->y & 0xFFFF) << 16) | (uint32_t)(rect->x & 0xFFFF);
    w[3] = ((uint32_t)(y & 0xFFFF) << 16) | (uint32_t)(x & 0xFFFF);
    w[4] = ((uint32_t)(rect->h & 0xFFFF) << 16) | (uint32_t)(rect->w & 0xFFFF);
}

u_long *ClearOTag(u_long *ot, int n) {
    for (int i = 0; i < n - 1; i++) ot[i] = (u_long)((uintptr_t)&ot[i + 1] & 0x00FFFFFFu);
    if (n > 0) ot[n - 1] = 0x00FFFFFFu;
    return ot;
}

void ClearOTagR(u_long *ot, long n) {
    if (n <= 0) return;
    ot[0] = 0x00FFFFFFu;
    for (long i = 1; i < n; i++) ot[i] = (u_long)((uintptr_t)&ot[i - 1] & 0x00FFFFFFu);
}

void AddPrim(void *ot, void *p) { addPrim(ot, p); }

/* --- PS1 VRAM/CLUT -> PICA200 GPU_RGBA8 8x8 Morton-tiled texture cache --- */

static inline uint32_t psx555_to_ctr_abgr(uint16_t px) {
    if (px == 0) return 0;
    uint32_t r = (uint32_t)(px & 31) << 3;
    r |= r >> 5;
    uint32_t g = (uint32_t)((px >> 5) & 31) << 3;
    g |= g >> 5;
    uint32_t b = (uint32_t)((px >> 10) & 31) << 3;
    b |= b >> 5;
    /* alpha: 0x00=transparent, 0x80=STP semi-transparent, 0xFF=opaque */
    uint32_t a = (px & 0x8000u) ? 0x80u : 0xFFu;
    /* PICA200 GPU_RGBA8 memory order is A, B, G, R -> little-endian (R<<24)|(G<<16)|(B<<8)|A */
    return (r << 24) | (g << 16) | (b << 8) | a;
}

static uint32_t compute_page_gen(uint16_t tpage) {
    int tp = (tpage >> 7) & 3;
    int px = tpage & 0x0F;
    int py = (tpage >> 4) & 1;
    int cols = (tp == 0) ? 1 : (tp == 1 ? 2 : 4);
    uint32_t gen = 0;
    /* Each source counter only increments. Summing keeps simultaneous
     * page or palette writes from cancelling in the cache key. */
    for (int c = 0; c < cols; c++) {
        gen += g_page_gen[py][(px + c) & 15];
    }
    return gen;
}

static inline uint32_t compute_clut_gen(int tp, uint16_t clut) {
    if (tp == 2) return 0u;
    int cy = (clut >> 6) & 0x1FF;
    int bx = clut & 0x3F;
    if (tp == 0) return g_clut_gen[cy][bx];
    uint32_t gen = 0;
    for (int k = 0; k < 16; k++) {
        gen += g_clut_gen[cy][(bx + k) & 63];
    }
    return gen;
}

static void update_tex_alpha_flags(TexCacheEntry *e, uint16_t tpage, uint16_t clut) {
    if (e->compact) {
        e->has_opaque = 1;
        e->has_stp = 0;
        return;
    }
    int tp = (tpage >> 7) & 3;
    if (tp == 2) {
        e->has_opaque = 1;
        e->has_stp = 1;
        return;
    }
    int cx = (clut & 0x3F) * 16;
    int cy = (clut >> 6) & 0x1FF;
    int count = (tp == 0) ? 16 : 256;
    uint8_t ho = 0, hs = 0;
    for (int i = 0; i < count; i++) {
        uint16_t px = g_vram[cy][(cx + i) & 1023];
        if (px == 0) continue;
        if (px & 0x8000u) hs = 1;
        else ho = 1;
        if (ho && hs) break;
    }
    e->has_opaque = ho;
    e->has_stp = hs;
}

/* Opaque PS1 primitives test only zero vs nonzero alpha. Keep all five
 * bits per color and the transparency bit. Semi-transparent draws still
 * need RGBA8 to distinguish STP (128) from ordinary opaque texels. */
static inline uint16_t opaque_texel(uint16_t px) {
    return (uint16_t)(((px & 31u) << 11) | ((px & 0x3e0u) << 1) |
                      ((px & 0x7c00u) >> 9) | (px != 0));
}

static void decode_vram_page_to_c3d(TexCacheEntry *e, uint16_t tpage, uint16_t clut, uint32_t tile_row_mask) {
    int tp = (tpage >> 7) & 3;
    int tx = (tpage & 0x0F) * 64;
    int ty = ((tpage >> 4) & 1) * 256;
    int cx = (clut & 0x3F) * 16;
    int cy = (clut >> 6) & 0x1FF;

    uint32_t pal[256];
    uint16_t small_pal[256];
    if (e->compact && tp < 2) {
        int count = tp == 0 ? 16 : 256;
        for (int i = 0; i < count; i++)
            small_pal[i] = opaque_texel(g_vram[cy][(cx + i) & 1023]);
    } else if (tp == 0) {
        for (int i = 0; i < 16; i++) pal[i] = psx555_to_ctr_abgr(g_vram[cy][(cx + i) & 1023]);
    } else if (tp == 1) {
        for (int i = 0; i < 256; i++) pal[i] = psx555_to_ctr_abgr(g_vram[cy][(cx + i) & 1023]);
    }

    uint32_t *dst = (uint32_t *)e->tex.data;
    int first_ty = 32, last_ty = -1;
    const uint32_t win = e->window;
    /* 256x256 -> 32x32 tiles of 8x8 pixels; skip unchanged 8-row tile bands when partial update */
    for (int tile_y = 0; tile_y < 32; tile_y++) {
        if (!(tile_row_mask & (1u << tile_y))) continue;
        if (tile_y < first_ty) first_ty = tile_y;
        last_ty = tile_y;
        uint32_t tile_y_base = (uint32_t)tile_y * 32u * 64u;
        int y_base = tile_y << 3;
        for (int ly = 0; ly < 8; ly++) {
            int vy = win ? ((ty + window_coord(y_base + ly, win >> 5, win >> 15)) & 511)
                         : ((ty + y_base + ly) & 511);
            const uint16_t *vrow = g_vram[vy];
            const uint8_t *mrow = g_morton8[ly];

            if (e->compact) {
                uint16_t *row = (uint16_t *)e->tex.data + tile_y_base;
                for (int tile_x = 0; tile_x < 32; ++tile_x) {
                    uint16_t *tile = row + tile_x * 64;
                    int u = win ? window_coord(tile_x * 8, win, win >> 10) : (tile_x * 8);
                    if (tp == 0) {
                        int base_hw = tx + (u >> 2);
                        unsigned w0 = vrow[base_hw & 1023];
                        unsigned w1 = vrow[(base_hw + 1) & 1023];
                        tile[mrow[0]] = small_pal[w0 & 15];
                        tile[mrow[1]] = small_pal[(w0 >> 4) & 15];
                        tile[mrow[2]] = small_pal[(w0 >> 8) & 15];
                        tile[mrow[3]] = small_pal[(w0 >> 12) & 15];
                        tile[mrow[4]] = small_pal[w1 & 15];
                        tile[mrow[5]] = small_pal[(w1 >> 4) & 15];
                        tile[mrow[6]] = small_pal[(w1 >> 8) & 15];
                        tile[mrow[7]] = small_pal[(w1 >> 12) & 15];
                    } else if (tp == 1) {
                        int base_hw = tx + (u >> 1);
                        for (int k = 0; k < 4; ++k) {
                            unsigned w = vrow[(base_hw + k) & 1023];
                            tile[mrow[2*k]] = small_pal[w & 255];
                            tile[mrow[2*k+1]] = small_pal[w >> 8];
                        }
                    } else {
                        for (int k = 0; k < 8; ++k)
                            tile[mrow[k]] = opaque_texel(vrow[(tx + u + k) & 1023]);
                    }
                }
            } else if (tp == 0) {
                /* 4-bit: 64 halfwords = 256 texels */
                for (int tile_x = 0; tile_x < 32; tile_x++) {
                    uint32_t *tdst = dst + tile_y_base + (uint32_t)tile_x * 64u;
                    int base_hw = tx + (win ? (window_coord(tile_x * 8, win, win >> 10) >> 2) : (tile_x * 2));
                    uint16_t w0 = vrow[base_hw & 1023];
                    uint16_t w1 = vrow[(base_hw + 1) & 1023];
                    tdst[mrow[0]] = pal[w0 & 0xF];
                    tdst[mrow[1]] = pal[(w0 >> 4) & 0xF];
                    tdst[mrow[2]] = pal[(w0 >> 8) & 0xF];
                    tdst[mrow[3]] = pal[(w0 >> 12) & 0xF];
                    tdst[mrow[4]] = pal[w1 & 0xF];
                    tdst[mrow[5]] = pal[(w1 >> 4) & 0xF];
                    tdst[mrow[6]] = pal[(w1 >> 8) & 0xF];
                    tdst[mrow[7]] = pal[(w1 >> 12) & 0xF];
                }
            } else if (tp == 1) {
                /* 8-bit: 128 halfwords = 256 texels */
                for (int tile_x = 0; tile_x < 32; tile_x++) {
                    uint32_t *tdst = dst + tile_y_base + (uint32_t)tile_x * 64u;
                    int base_hw = tx + (win ? (window_coord(tile_x * 8, win, win >> 10) >> 1) : (tile_x * 4));
                    for (int k = 0; k < 4; k++) {
                        uint16_t w = vrow[(base_hw + k) & 1023];
                        tdst[mrow[k * 2 + 0]] = pal[w & 0xFF];
                        tdst[mrow[k * 2 + 1]] = pal[w >> 8];
                    }
                }
            } else {
                /* 15-bit direct */
                for (int tile_x = 0; tile_x < 32; tile_x++) {
                    uint32_t *tdst = dst + tile_y_base + (uint32_t)tile_x * 64u;
                    int base_hw = tx + (win ? window_coord(tile_x * 8, win, win >> 10) : (tile_x * 8));
                    for (int k = 0; k < 8; k++) {
                        tdst[mrow[k]] = psx555_to_ctr_abgr(vrow[(base_hw + k) & 1023]);
                    }
                }
            }
        }
    }

    if (last_ty >= first_ty) {
        uint32_t band = 32u * 64u * (e->compact ? 2u : 4u);
        GSPGPU_FlushDataCache((uint8_t *)dst + first_ty * band,
                              (uint32_t)(last_ty - first_ty + 1) * band);
    }
    g_tex_uploads++;
}

static inline void refresh_tex_if_dirty(TexCacheEntry *e, uint16_t tpage, uint16_t clut, int tp, uint32_t pgen, uint32_t cgen) {
    (void)tp;
    if (e->page_gen == pgen && e->clut_gen == cgen) {
        e->vram_gen = g_vram_gen;
        return;
    }
    /* Accumulate-per-entry dirty tile-row mask: works across 4-bit, 8-bit, 15-bit AND multi-write frames! */
    uint32_t rmask = (!e->window && e->clut_gen == cgen && e->dirty_ymask != 0u) ? e->dirty_ymask : 0xFFFFFFFFu;
    ensure_frame_began();
    update_tex_alpha_flags(e, tpage, clut);
    decode_vram_page_to_c3d(e, tpage, clut, rmask);
    e->page_gen = pgen;
    e->clut_gen = cgen;
    e->vram_gen = g_vram_gen;
    e->dirty_ymask = 0u;
}

static inline void tex_hash_insert(uint32_t h0, int slot) {
    for (int p = 0; p < 8; p++) {
        uint32_t idx = (h0 + (uint32_t)p) & TEX_HASH_MASK;
        int cur = g_tex_hash[idx];
        if (cur < 0 || cur == slot || !g_tex_cache[cur].valid) {
            g_tex_hash[idx] = (int8_t)slot;
            return;
        }
    }
    g_tex_hash[h0 & TEX_HASH_MASK] = (int8_t)slot;
}

/* A batch retains the exact texels seen at its OT position until both eyes finish.
 * Pinned entries may be shared only while the source and palette still match. */
static bool tex_reusable(const TexCacheEntry *e, uint32_t key, uint32_t pg, uint32_t cg) {
    return e->valid && e->key == key && e->window == g_window &&
           (e->last_frame != g_pass || (e->page_gen == pg && e->clut_gen == cg));
}

static int resolve_tex_slot(uint16_t tpage, uint16_t clut, bool semi) {
    uint16_t tp_key = tpage & 0x019Fu; /* x[3:0], y[4], tp[8:7] */
    int tp = (tpage >> 7) & 3;
    uint16_t c_key = (tp == 2) ? 0u : clut;
    uint32_t key = ((uint32_t)tp_key << 16) | (uint32_t)c_key;

    /* 1-entry hot register fast-path (adjacent OT primitives sharing tpage+clut) */
    if (g_last_tex_slot >= 0 && g_last_tex_key == key && g_last_tex_win == g_window &&
        g_last_tex_vram_gen == g_vram_gen && (!semi || !g_tex_cache[g_last_tex_slot].compact)) {
        g_tex_cache[g_last_tex_slot].last_frame = g_pass;
        return g_last_tex_slot;
    }

    /* 1024-entry open-addressed hash table: avoids 96-slot scans and skips compute_page/clut_gen when VRAM clean */
    uint32_t h0 = ((key ^ (key >> 8) ^ (key >> 16) ^ g_window) * 2654435761u) >> 22;
    uint32_t pgen = 0, cgen = 0;
    bool gen_computed = false;

    for (int p = 0; p < 8; p++) {
        int hint = g_tex_hash[(h0 + (uint32_t)p) & TEX_HASH_MASK];
        if (hint < 0) break;
        TexCacheEntry *he = &g_tex_cache[hint];
        if (!he->valid || he->key != key || he->window != g_window) continue;
        if (semi && he->compact) continue;
        if (he->vram_gen == g_vram_gen) {
            he->last_frame = g_pass;
            g_last_tex_key = key;
            g_last_tex_win = g_window;
            g_last_tex_vram_gen = g_vram_gen;
            g_last_tex_slot = hint;
            return hint;
        }
        if (!gen_computed) {
            pgen = compute_page_gen(tpage);
            cgen = compute_clut_gen(tp, clut);
            gen_computed = true;
        }
        if (he->last_frame != g_pass || (he->page_gen == pgen && he->clut_gen == cgen)) {
            he->last_frame = g_pass;
            refresh_tex_if_dirty(he, tpage, clut, tp, pgen, cgen);
            g_last_tex_key = key;
            g_last_tex_win = g_window;
            g_last_tex_vram_gen = g_vram_gen;
            g_last_tex_slot = hint;
            return hint;
        }
    }

    if (!gen_computed) {
        pgen = compute_page_gen(tpage);
        cgen = compute_clut_gen(tp, clut);
    }

    int free_idx = -1;
    int lru_idx = -1;
    uint32_t lru_frame = 0xFFFFFFFFu;

    for (int i = 0; i < g_tex_slot_cap; i++) {
        TexCacheEntry *e = &g_tex_cache[i];
        if (semi && e->compact) continue;
        if (tex_reusable(e, key, pgen, cgen)) {
            e->last_frame = g_pass;
            refresh_tex_if_dirty(e, tpage, clut, tp, pgen, cgen);
            tex_hash_insert(h0, i);
            g_last_tex_key = key;
            g_last_tex_win = g_window;
            g_last_tex_vram_gen = g_vram_gen;
            g_last_tex_slot = i;
            return i;
        }
        if (!e->valid && free_idx < 0) free_idx = i;
        if (e->inited && e->last_frame != g_pass && e->last_frame < lru_frame) {
            lru_frame = e->last_frame;
            lru_idx = i;
        }
    }

    /* Grow only when the entire working set is pinned by this pass.
     * Prefer recycling a stale entry over allocating spill space next pass. */
    if (free_idx < 0 && lru_idx < 0 && g_tex_slot_cap < TEX_CACHE_SLOTS)
        free_idx = g_tex_slot_cap;
    /* Keep headroom for stage changes. Above 64 resident pages, reclaim
     * a cold page before growing. Never evict a page referenced this pass. */
    if (free_idx >= 64 && lru_idx >= 0 &&
        g_pass - lru_frame > 2 && !g_tex_cache[free_idx].inited)
        free_idx = -1;
    int slot = (free_idx >= 0) ? free_idx : lru_idx;
    if (slot < 0) {
        static unsigned warnings;
        if (warnings++ < 8) psx_logf("WARN: all %d texture slots in use", g_tex_slot_cap);
        return -1;
    }
    TexCacheEntry *e = &g_tex_cache[slot];
    if (!e->inited) {
        bool compact = !semi && slot >= 32;
        uint32_t bytes = 256u * 256u * (compact ? 2u : 4u);
        if (g_tex_alloc_blocked || (slot >= 32 && linearSpaceFree() < 4u * 1024u * 1024u + bytes) ||
            !C3D_TexInit(&e->tex, 256, 256, compact ? GPU_RGBA5551 : GPU_RGBA8)) {
            /* A transient allocation failure is not a permanent cache cap. */
            if (!g_tex_alloc_blocked && lru_idx < 0) {
                static unsigned warnings;
                if (warnings++ < 8) psx_logf("WARN: texture allocation failed, all resident slots pinned");
            }
            g_tex_alloc_blocked = true;
            if (lru_idx < 0) return -1;
            slot = lru_idx;
            e = &g_tex_cache[slot];
        } else {
            e->compact = compact;
            if (slot == g_tex_slot_cap) ++g_tex_slot_cap;
            GPU_TEXTURE_FILTER_PARAM flt = g_3ds_smooth_tex ? GPU_LINEAR : GPU_NEAREST;
            C3D_TexSetFilter(&e->tex, flt, flt);
            e->cur_filter = g_3ds_smooth_tex ? 1 : 0;
            C3D_TexSetWrap(&e->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
            e->inited = 1;
        }
    }
    e->window = g_window;
    e->key = key;
    e->page_gen = pgen;
    e->clut_gen = cgen;
    e->vram_gen = g_vram_gen;
    e->dirty_ymask = 0u;
    e->last_frame = g_pass;
    e->valid = 1;
    ensure_frame_began();
    update_tex_alpha_flags(e, tpage, clut);
    decode_vram_page_to_c3d(e, tpage, clut, 0xFFFFFFFFu);
    tex_hash_insert(h0, slot);
    g_last_tex_key = key;
    g_last_tex_win = g_window;
    g_last_tex_vram_gen = g_vram_gen;
    g_last_tex_slot = slot;
    return slot;
}

/* --- Hardware Top-Screen BMP Dump (optional, gated on dump_frames.flag) --- */
static void dump_top_fb_bmp(uint32_t frame) {
    /* Wait one VBlank so PICA200 finishes display transfer to GFX_TOP */
    gspWaitForVBlank();
    const u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
    if (!fb) return;

    char path[256];
    snprintf(path, sizeof(path), "sdmc:/3ds/RockMan3DS/frame_%04u.bmp", (unsigned)frame);
    FILE *f = fopen(path, "wb");
    if (!f) return;

    int w = 400, h = 240;
    uint32_t img_sz = (uint32_t)(w * h * 3);
    uint8_t hdr[54] = {0};
    hdr[0] = 'B'; hdr[1] = 'M';
    uint32_t fsz = 54 + img_sz;
    memcpy(hdr + 2, &fsz, 4);
    uint32_t off = 54;
    memcpy(hdr + 10, &off, 4);
    uint32_t bih = 40;
    memcpy(hdr + 14, &bih, 4);
    memcpy(hdr + 18, &w, 4);
    int neg_h = -h;
    memcpy(hdr + 22, &neg_h, 4);
    uint16_t planes = 1, bpp = 24;
    memcpy(hdr + 26, &planes, 2);
    memcpy(hdr + 28, &bpp, 2);
    memcpy(hdr + 34, &img_sz, 4);
    fwrite(hdr, 1, 54, f);

    uint8_t row[400 * 3];
    for (int y = 0; y < h; y++) {
        int ry = 239 - y;
        for (int x = 0; x < w; x++) {
            int idx = (x * 240 + ry) * 3;
            row[x * 3 + 0] = fb[idx + 0];
            row[x * 3 + 1] = fb[idx + 1];
            row[x * 3 + 2] = fb[idx + 2];
        }
        fwrite(row, 1, sizeof(row), f);
    }
    fclose(f);
    psx_logf("DUMPED PICA200 400x240 %s", path);
}

static void dump_bot_fb_bmp(uint32_t frame) {
    const u8 *fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
    if (!fb) return;

    char path[256];
    snprintf(path, sizeof(path), "sdmc:/3ds/RockMan3DS/bot_frame_%04u.bmp", (unsigned)frame);
    FILE *f = fopen(path, "wb");
    if (!f) return;

    int w = 320, h = 240;
    uint32_t img_sz = (uint32_t)(w * h * 3);
    uint8_t hdr[54] = {0};
    hdr[0] = 'B'; hdr[1] = 'M';
    uint32_t fsz = 54 + img_sz;
    memcpy(hdr + 2, &fsz, 4);
    uint32_t off = 54;
    memcpy(hdr + 10, &off, 4);
    uint32_t bih = 40;
    memcpy(hdr + 14, &bih, 4);
    memcpy(hdr + 18, &w, 4);
    int neg_h = -h;
    memcpy(hdr + 22, &neg_h, 4);
    uint16_t planes = 1, bpp = 24;
    memcpy(hdr + 26, &planes, 2);
    memcpy(hdr + 28, &bpp, 2);
    memcpy(hdr + 34, &img_sz, 4);
    fwrite(hdr, 1, 54, f);

    uint8_t row[320 * 3];
    for (int y = 0; y < h; y++) {
        int ry = 239 - y;
        for (int x = 0; x < w; x++) {
            int idx = (x * 240 + ry) * 3;
            row[x * 3 + 0] = fb[idx + 0];
            row[x * 3 + 1] = fb[idx + 1];
            row[x * 3 + 2] = fb[idx + 2];
        }
        fwrite(row, 1, sizeof(row), f);
    }
    fclose(f);
    psx_logf("DUMPED PICA200 320x240 %s", path);
}

/* --- Batch Builder --- */
static uint32_t g_cur_verts = 0;
static uint32_t g_cur_batches = 0;
static uint32_t g_vbo_overflow_warns = 0;
static int16_t g_clip_x = 0, g_clip_y = 0, g_clip_w = 320, g_clip_h = 240;

/* GP0 draw-area corners can arrive separately. Keep the inclusive end
 * independent of the origin, even while the rectangle is empty. */
static void set_clip_corner(uint32_t word, int base_x, int base_y, int wide,
                            int *right, int *bottom) {
    int x = word & 1023;
    if (x >= 960) x -= 1024;
    x -= base_x;
    int y = (int)((word >> 10) & 511) - base_y;
    if ((word >> 24) == 0xE3) {
        int left = wide ? -40 : 0;
        g_clip_x = x < left ? left : x;
        g_clip_y = y < 0 ? 0 : y;
    } else {
        int limit = wide ? 360 : 320;
        *right = x < limit ? x + 1 : limit;
        *bottom = y < 240 ? y + 1 : 240;
    }
    g_clip_w = *right > g_clip_x ? *right - g_clip_x : 0;
    g_clip_h = *bottom > g_clip_y ? *bottom - g_clip_y : 0;
}

/* Mtx_OrthoTilt maps increasing screen X to decreasing PICA Y.
 * Reverse the half-open interval only after clamping to the display. */
static inline void apply_top_scissor(int left, int x0, int right, int x1) {
    C3D_SetScissor(GPU_SCISSOR_NORMAL, left, 400 - x1, right, 400 - x0);
}

static inline uint32_t min_ot_words_for_cmd(uint8_t cmd) {
    uint8_t base = cmd & 0xFCu;
    if (cmd == 0x80u) return 4u;
    if (base == 0x20u) return 4u;  /* POLY_F3 */
    if (base == 0x28u) return 5u;  /* POLY_F4 */
    if (base == 0x30u) return 6u;  /* POLY_G3 */
    if (base == 0x38u) return 8u;  /* POLY_G4 */
    if (base == 0x24u) return 7u;  /* POLY_FT3 */
    if (base == 0x2Cu) return 9u;  /* POLY_FT4 */
    if (base == 0x34u) return 9u;  /* POLY_GT3 */
    if (base == 0x3Cu) return 12u; /* POLY_GT4 */
    if (base == 0x60u) return 3u;  /* TILE */
    if (base == 0x64u) return 4u;  /* SPRT */
    if (base == 0x68u || base == 0x70u || base == 0x78u) return 2u; /* TILE_1/8/16 */
    if (base == 0x74u || base == 0x7Cu) return 3u; /* SPRT_8/16 */
    return 1u;
}

/* Moji's font is a 21-column grid of 12x12 sprites at (960,256).
 * Reserve the tail of the existing buffers in case growth fails. */
enum { DRAW_WORLD, DRAW_UI, DRAW_FONT };
static unsigned draw_class;
static struct {
    unsigned bad_ptr, bad_len, textures, vertices, batches, sprites;
    unsigned glyphs, missing, clipped, rescued, hud;
} drops;

static unsigned reserved_quads(unsigned priority) {
    return priority == DRAW_FONT ? 0 : priority == DRAW_UI ? 192 : 384;
}

static bool is_font_sprite(unsigned page, unsigned w, unsigned h) {
    return (page & 0x19f) == 0x1f && w == 12 && h == 12;
}

/* Emergency 16x16 cells are immutable until both eyes have submitted.
 * Sample the actual OT-time VRAM, including texture window and palette.
 * Semi-transparent primitives need two alpha levels, so never convert them. */
static int rescue_sprite(uint16_t page, uint16_t clut, bool semi, int w, int h,
                         int *u, int *v) {
    TexCacheEntry *atlas = &g_tex_cache[TEX_CACHE_SLOTS];
    unsigned depth = (page >> 7) & 3;
    bool font = draw_class == DRAW_FONT;
    if (!atlas->inited || semi || depth == 3 || w < 1 || h < 1 || w > 16 || h > 16 ||
        drops.rescued == 256 || (!font && drops.hud == 64)) return -1;

    unsigned cell = drops.rescued++;
    if (!font) ++drops.hud;
    unsigned x0 = (cell & 15) * 16, y0 = (cell >> 4) * 16;
    unsigned px = (page & 15) * 64, py = (page & 16) * 16;
    unsigned cx = (clut & 63) * 16, cy = (clut >> 6) & 511;
    ensure_frame_began();
    uint16_t *dst = atlas->tex.data;
    for (int y = 0; y < h; ++y) {
        unsigned sy = window_coord((*v + y) & 255, g_window >> 5, g_window >> 15);
        const uint16_t *row = g_vram[py + sy];
        for (int x = 0; x < w; ++x) {
            unsigned sx = window_coord((*u + x) & 255, g_window, g_window >> 10);
            unsigned word = row[(px + (sx >> (2 - depth))) & 1023];
            if (depth < 2) {
                unsigned bits = 4u << depth;
                unsigned index = (word >> ((sx * bits) & 15)) & ((1u << bits) - 1);
                word = g_vram[cy][(cx + index) & 1023];
            }
            unsigned tile = ((y0 + y) >> 3) * 32 + ((x0 + x) >> 3);
            dst[tile * 64 + g_morton8[y & 7][x & 7]] = opaque_texel(word);
        }
    }
    *u = x0;
    *v = y0;
    return TEX_CACHE_SLOTS;
}

static inline bool ensure_vbo_room(uint32_t need) {
    need += 6u * reserved_quads(draw_class);
    if (g_cur_verts + need <= g_vert_capacity) return true;
    if (!drops.vertices && g_vert_capacity < MAX_PSX_VERTS * 4u &&
        linearSpaceFree() > 2u * g_vert_capacity * sizeof(PsxVert) + 1024u * 1024u) {
        PsxVert *larger = (PsxVert *)linearAlloc(2u * g_vert_capacity * sizeof(PsxVert));
        if (larger) {
            memcpy(larger, g_vbo, g_cur_verts * sizeof(PsxVert));
            linearFree(g_vbo);
            g_vbo = larger;
            g_vert_capacity *= 2u;
            g_vbo_buf[g_vbo_idx] = g_vbo;
            g_vbo_cap[g_vbo_idx] = g_vert_capacity;
            return true;
        }
    }
    ++drops.vertices;
    if (g_vbo_overflow_warns < 8) {
        g_vbo_overflow_warns++;
        psx_logf("WARN: VBO vertex cap reached (%u) at frame %u", (unsigned)g_vert_capacity, (unsigned)g_frame_count);
    }
    return false;
}

static inline DrawBatch *acquire_batch(uint32_t nverts, int tex_slot, uint8_t raw_tex, uint8_t semi, uint8_t abr, uint8_t nearest) {
    if (g_cur_batches > 0) {
        DrawBatch *prev = &g_batches[g_cur_batches - 1];
        if (prev->tex_slot == tex_slot &&
            prev->raw_tex == raw_tex &&
            prev->semi == semi &&
            prev->nearest == nearest &&
            (!semi || prev->abr == abr) &&
            prev->clip_x == g_clip_x && prev->clip_y == g_clip_y &&
            prev->clip_w == g_clip_w && prev->clip_h == g_clip_h &&
            prev->first_vert + prev->vert_count == g_cur_verts) {
            prev->vert_count += nverts;
            return prev;
        }
    }
    uint32_t required = g_cur_batches + reserved_quads(draw_class);
    if (!drops.batches && required >= g_batch_capacity && g_batch_capacity < 4u * MAX_PSX_BATCHES) {
        DrawBatch *larger = (DrawBatch *)malloc(2u * g_batch_capacity * sizeof(*larger));
        if (larger) {
            memcpy(larger, g_batches, g_cur_batches * sizeof(*larger));
            if (g_batches != g_initial_batches) free(g_batches);
            g_batches = larger;
            g_batch_capacity *= 2u;
        }
    }
    if (required >= g_batch_capacity) {
        ++drops.batches;
        if (g_vbo_overflow_warns++ < 8) psx_logf("WARN: batch capacity reached");
        return NULL;
    }
    DrawBatch *nb = &g_batches[g_cur_batches++];
    nb->first_vert = g_cur_verts;
    nb->vert_count = nverts;
    nb->tex_slot = tex_slot;
    nb->raw_tex = raw_tex;
    nb->semi = semi;
    nb->abr = abr;
    nb->nearest = nearest;
    nb->clip_x = g_clip_x;
    nb->clip_y = g_clip_y;
    nb->clip_w = g_clip_w;
    nb->clip_h = g_clip_h;
    return nb;
}

static inline void emit_tri(const PsxVert *a, const PsxVert *b, const PsxVert *c,
                            int tex_slot, uint8_t raw_tex, uint8_t semi, uint8_t abr, uint8_t nearest) {
    if (!ensure_vbo_room(3u)) return;
    if (!acquire_batch(3u, tex_slot, raw_tex, semi, abr, nearest)) return;
    PsxVert *dst = g_vbo + g_cur_verts;
    dst[0] = *a;
    dst[1] = *b;
    dst[2] = *c;
    g_cur_verts += 3u;
}

static inline void emit_quad(const PsxVert *v0, const PsxVert *v1, const PsxVert *v2, const PsxVert *v3,
                             int tex_slot, uint8_t raw_tex, uint8_t semi, uint8_t abr, uint8_t nearest) {
    if (!ensure_vbo_room(6u)) return;
    if (!acquire_batch(6u, tex_slot, raw_tex, semi, abr, nearest)) return;
    PsxVert *dst = g_vbo + g_cur_verts;
    dst[0] = *v0;
    dst[1] = *v1;
    dst[2] = *v2;
    dst[3] = *v1;
    dst[4] = *v3;
    dst[5] = *v2;
    g_cur_verts += 6u;
}

static inline PsxVert make_v(float x, float y, float u, float v, uint8_t r, uint8_t g, uint8_t b) {
    PsxVert pv;
    pv.x = x;
    pv.y = y;
    pv.u = u;
    pv.v = 1.0f - v;
    pv.r = r;
    pv.g = g;
    pv.b = b;
    pv.a = 255;
    pv.depth = g_cur_stereo_depth;
    return pv;
}

static inline PsxVert make_v_tex(float x, float y, uint8_t u8, uint8_t v8, uint8_t r, uint8_t g, uint8_t b) {
    PsxVert pv;
    pv.x = x;
    pv.y = y;
    pv.u = g_uv_lut[u8];
    pv.v = g_v_lut[v8];
    pv.r = r;
    pv.g = g;
    pv.b = b;
    pv.a = 255;
    pv.depth = g_cur_stereo_depth;
    return pv;
}

static void apply_abr_blend(uint8_t abr) {
    switch (abr & 3) {
        case 0: /* 0.5*bg + 0.5*fg */
            C3D_BlendingColor(0x80808080u);
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_CONSTANT_ALPHA, GPU_CONSTANT_ALPHA, GPU_ONE, GPU_ZERO);
            break;
        case 1: /* bg + fg */
            C3D_BlendingColor(0xFFFFFFFFu);
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ONE, GPU_ZERO);
            break;
        case 2: /* bg - fg */
            C3D_BlendingColor(0xFFFFFFFFu);
            C3D_AlphaBlend(GPU_BLEND_REVERSE_SUBTRACT, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ONE, GPU_ZERO);
            break;
        default: /* bg + 0.25*fg */
            C3D_BlendingColor(0x40404040u);
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_CONSTANT_ALPHA, GPU_ONE, GPU_ONE, GPU_ZERO);
            break;
    }
}

static void set_opaque_blend(void) {
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
    C3D_BlendingColor(0);
}

/* RGB8 targets consume the low 24 bits (B,G,R in memory).
 * An RGBA8 clear would put the alpha byte in blue and discard red. */
static inline uint32_t rgb8_clear(uint8_t r, uint8_t g, uint8_t b) {
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

void DrawOTag(u_long *ot) {
    u64 t_enter = svcGetSystemTick();
    if (!g_psx_in_interp_frame && g_prof_last_end_tick != 0) {
        g_prof_sim_ticks += t_enter - g_prof_last_end_tick;
    }

    uint32_t prims = 0;
    uint32_t guard = 0;
    uintptr_t cur = (uintptr_t)ot & 0x00FFFFFFu;

    /* Double-buffer the VBO so the entire OT walk & vertex build overlaps PICA200
     * rendering the previous frame. C3D_FrameBegin(C3D_FRAME_SYNCDRAW) is deferred
     * lazily until either a texture upload mutates VRAM or GPU submission begins. */
    g_vbo_idx ^= 1;
    g_vbo = g_vbo_buf[g_vbo_idx];
    g_vert_capacity = g_vbo_cap[g_vbo_idx];
    g_frame_began = false;

    float slider = g_3ds_stereo_enabled ? osGet3DSliderState() : 0.0f;
    bool stereo_on = (slider > 0.01f);

    memset(&drops, 0, sizeof(drops));
    g_tex_alloc_blocked = false;
    ++g_pass; /* Distinct even for two submissions in one simulation tick. */
    g_cur_tpage = g_draw_env.tpage;
    g_window = texture_window(&g_draw_env.tw);
    g_last_tex_slot = -1;
    g_cur_verts = 0;
    g_cur_batches = 0;
    /* Framebuffer-local origin offset (normally (0, 0) since ofs == clip.xy) */
    int base_x = g_draw_env.clip.x;
    int base_y = g_draw_env.clip.y;
    /* PS1 draws into the opposite VRAM page. Apply screen offsets in local
     * coordinates, never as a second 256-line page displacement. */
    float ox = (float)(g_draw_env.ofs[0] - base_x + g_disp_env.screen.x);
    float oy = (float)(g_draw_env.ofs[1] - base_y + g_disp_env.screen.y);
    g_clip_x = 0;
    g_clip_y = 0;
    g_clip_w = (g_draw_env.clip.w > 0 && g_draw_env.clip.w <= 320) ? g_draw_env.clip.w : 320;
    g_clip_h = (g_draw_env.clip.h > 0 && g_draw_env.clip.h <= 240) ? g_draw_env.clip.h : 240;
    int clip_right = g_clip_w, clip_bottom = g_clip_h;
    g_cur_stereo_depth = 0.0f;

    /* Real ELF .bss addresses of 3D world OT (D_800A4D40) and player OTs (D_8009BF88/D_8009AE48) */
    uintptr_t ot3d_0   = (uintptr_t)&D_800A4D40[0][0];
    uintptr_t ot3d_1   = (uintptr_t)&D_800A4D40[1][0];
    uintptr_t ot3d_end = (uintptr_t)D_800A4D40 + sizeof(D_800A4D40);
    uintptr_t otpl0_lo = (uintptr_t)&D_8009BF88[0][0];
    uintptr_t otpl0_hi = (uintptr_t)D_8009BF88 + sizeof(D_8009BF88);
    uintptr_t otpl1_lo = (uintptr_t)&D_8009AE48[0][0];
    uintptr_t otpl1_hi = (uintptr_t)D_8009AE48 + sizeof(D_8009AE48);

    while (cur != 0x00FFFFFFu && cur != 0 && guard < 65536) {
        guard++;
        if (!is_valid_ot_ptr(cur)) {
            ++drops.bad_ptr;
            static int bad_ot_logs = 0;
            if (bad_ot_logs < 8) {
                bad_ot_logs++;
                psx_logf("ERR: invalid OT ptr 0x%08X at frame %u guard=%u (aborted OT safely)",
                         (unsigned)cur, (unsigned)g_frame_count, (unsigned)guard);
            }
            break;
        }
        const P_TAG *tag = (const P_TAG *)cur;
        uint32_t len = tag->len;
        uint32_t next = tag->addr;
        if (len == 0) {
            g_cur_tpage &= 0x7FFFu; /* Never leak wx<=10 skybox stretch flag across OT buckets */
            if (cur >= ot3d_0 && cur < ot3d_end) {
                uintptr_t ot_base = (cur >= ot3d_1) ? ot3d_1 : ot3d_0;
                /* Fast-skip contiguous empty 3D OT buckets (avoids ~3700 empty iterations/frame) */
                while (next == cur - 4u && next >= ot_base) {
                    const P_TAG *nt = (const P_TAG *)next;
                    if (nt->len != 0) break;
                    cur = next;
                    next = nt->addr;
                }
                if (stereo_on) {
                    uint32_t ot_z = (uint32_t)((cur - ot_base) >> 2);
                    g_cur_stereo_depth = g_ot_depth_lut[ot_z & 0xFFFu];
                } else {
                    g_cur_stereo_depth = 0.0f;
                }
            } else if (!((cur >= otpl0_lo && cur < otpl0_hi) || (cur >= otpl1_lo && cur < otpl1_hi))) {
                /* 2D HUD / menus / dialogue buckets stay locked at screen depth 0.0 */
                g_cur_stereo_depth = 0.0f;
            }
            cur = next;
            continue;
        }
        if (cur + (len + 1u) * 4u > (uintptr_t)__end__) {
            ++drops.bad_len;
            if (drops.bad_len == 1) psx_logf("ERR: OT prim len=%u overflows RAM at 0x%08X (skipped)", (unsigned)len, (unsigned)cur);
            cur = next;
            continue;
        }
        {
            prims++;
            const uint32_t *words = (const uint32_t *)cur;
            uint8_t cmd = (uint8_t)(words[1] >> 24);
            uint32_t need_words = min_ot_words_for_cmd(cmd);
            if (len < need_words || (cur + (need_words + 1u) * 4u > (uintptr_t)__end__)) {
                ++drops.bad_len;
                cur = next;
                continue;
            }
            uint8_t semi = (cmd & 0x02) ? 1 : 0;
            uint8_t raw  = (cmd & 0x01) ? 1 : 0;
            uint8_t base = cmd & 0xFC;
            draw_class = (base >= 0x60 && base <= 0x7c) ? DRAW_UI : DRAW_WORLD;

            if (cmd == 0xE1) {
                g_cur_tpage = (uint16_t)(words[1] & 0xFFFFu);
                if (len >= 2 && (words[2] >> 24) == 0xE2) { g_window = words[2] & 0xFFFFFu; g_last_tex_slot = -1; }
            } else if (cmd == 0xE2) {
                g_window = words[1] & 0xFFFFFu;
                g_last_tex_slot = -1;
            } else if (cmd == 0x80 && len >= 4) {
                /* DR_MOVE: VRAM-to-VRAM copy inside OT */
                RECT r;
                r.x = (short)(words[2] & 0xFFFF);
                r.y = (short)(words[2] >> 16);
                int dx = (int)(short)(words[3] & 0xFFFF);
                int dy = (int)(short)(words[3] >> 16);
                r.w = (short)(words[4] & 0xFFFF);
                r.h = (short)(words[4] >> 16);
                MoveImage(&r, dx, dy);
            } else if (cmd == 0xE3 || cmd == 0xE4) {
                set_clip_corner(words[1], base_x, base_y, g_3ds_widescreen, &clip_right, &clip_bottom);
                if (len >= 2 && (words[2] >> 24) == 0xE4)
                    set_clip_corner(words[2], base_x, base_y, g_3ds_widescreen, &clip_right, &clip_bottom);
            } else if (base == 0x60 || base == 0x68 || base == 0x70 || base == 0x78) {
                const TILE *t = (const TILE *)cur;
                float w = (base == 0x60) ? (float)t->w : (base == 0x68 ? 1.0f : (base == 0x70 ? 8.0f : 16.0f));
                float h = (base == 0x60) ? (float)t->h : w;
                float x0 = (float)t->x0 + ox, y0 = (float)t->y0 + oy;
                if (g_3ds_widescreen && base == 0x60 && x0 <= 2.0f && (x0 + w) >= 318.0f) {
                    x0 = -40.0f;
                    w = 400.0f;
                }
                PsxVert v0 = make_v(x0,     y0,     0, 0, t->r0, t->g0, t->b0);
                PsxVert v1 = make_v(x0 + w, y0,     0, 0, t->r0, t->g0, t->b0);
                PsxVert v2 = make_v(x0,     y0 + h, 0, 0, t->r0, t->g0, t->b0);
                PsxVert v3 = make_v(x0 + w, y0 + h, 0, 0, t->r0, t->g0, t->b0);
                uint8_t abr = (uint8_t)((g_cur_tpage >> 5) & 3);
                emit_quad(&v0, &v1, &v2, &v3, -1, 0, semi, abr, 0);
            } else if (base == 0x64 || base == 0x74 || base == 0x7C) {
                const SPRT *s = (const SPRT *)cur;
                float w = (base == 0x64) ? (float)s->w : (base == 0x74 ? 8.0f : 16.0f);
                float h = (base == 0x64) ? (float)s->h : w;
                int u = s->u0, v = s->v0;
                bool font = is_font_sprite(g_cur_tpage, w, h);
                if (font) {
                    draw_class = DRAW_FONT;
                    ++drops.glyphs;
                    float x = s->x0 + ox, y = s->y0 + oy;
                    if (!g_clip_w || !g_clip_h || x + w <= g_clip_x || y + h <= g_clip_y ||
                        x >= g_clip_x + g_clip_w || y >= g_clip_y + g_clip_h) ++drops.clipped;
                }
                uint32_t before = g_cur_verts;
                int slot = resolve_tex_slot(g_cur_tpage, s->clut, semi);
                if (slot < 0) slot = rescue_sprite(g_cur_tpage, s->clut, semi, w, h, &u, &v);
                if (slot >= 0) {
                    float x0 = (float)s->x0 + ox, y0 = (float)s->y0 + oy;
                    float dw = w;
                    if (g_3ds_widescreen && (g_cur_tpage & 0x8000u) && base == 0x64 && w == 32.0f && h == 32.0f) {
                        x0 = -40.0f + x0 * 1.25f;
                        dw = w * 1.25f;
                    }
                    float u0 = ((float)u + 0.02f) * (1.0f / 256.0f), v0_t = ((float)v + 0.02f) * (1.0f / 256.0f);
                    float u1 = ((float)u + w - 0.02f) * (1.0f / 256.0f), v1_t = ((float)v + h - 0.02f) * (1.0f / 256.0f);
                    PsxVert p0 = make_v(x0,      y0,     u0, v0_t, s->r0, s->g0, s->b0);
                    PsxVert p1 = make_v(x0 + dw, y0,     u1, v0_t, s->r0, s->g0, s->b0);
                    PsxVert p2 = make_v(x0,      y0 + h, u0, v1_t, s->r0, s->g0, s->b0);
                    PsxVert p3 = make_v(x0 + dw, y0 + h, u1, v1_t, s->r0, s->g0, s->b0);
                    uint8_t abr = (uint8_t)((g_cur_tpage >> 5) & 3);
                    /* PS1 sprite coordinates roll over at the page edge. Keep
                     * the rescue atlas and filtered polygons clamped. */
                    int wrap = slot != TEX_CACHE_SLOTS && (u + w > 256 || v + h > 256);
                    emit_quad(&p0, &p1, &p2, &p3, slot, raw, semi, abr, wrap ? 2 : 1);
                } else ++drops.textures;
                if (before == g_cur_verts) {
                    ++drops.sprites;
                    if (font) ++drops.missing;
                }
            } else if (base == 0x20) {
                const POLY_F4 *q = (const POLY_F4 *)cur;
                PsxVert v0 = make_v(q->x0 + ox, q->y0 + oy, 0, 0, q->r0, q->g0, q->b0);
                PsxVert v1 = make_v(q->x1 + ox, q->y1 + oy, 0, 0, q->r0, q->g0, q->b0);
                PsxVert v2 = make_v(q->x2 + ox, q->y2 + oy, 0, 0, q->r0, q->g0, q->b0);
                emit_tri(&v0, &v1, &v2, -1, 0, semi, (uint8_t)((g_cur_tpage >> 5) & 3), 0);
            } else if (base == 0x28) {
                const POLY_F4 *q = (const POLY_F4 *)cur;
                float x0 = q->x0 + ox, x1 = q->x1 + ox, x2 = q->x2 + ox, x3 = q->x3 + ox;
                if (g_3ds_widescreen && x0 == x2 && x1 == x3 && x0 <= 2.0f && x1 >= 318.0f) {
                    x0 = x2 = -40.0f;
                    x1 = x3 = 360.0f;
                }
                PsxVert v0 = make_v(x0, q->y0 + oy, 0, 0, q->r0, q->g0, q->b0);
                PsxVert v1 = make_v(x1, q->y1 + oy, 0, 0, q->r0, q->g0, q->b0);
                PsxVert v2 = make_v(x2, q->y2 + oy, 0, 0, q->r0, q->g0, q->b0);
                PsxVert v3 = make_v(x3, q->y3 + oy, 0, 0, q->r0, q->g0, q->b0);
                uint8_t abr = (uint8_t)((g_cur_tpage >> 5) & 3);
                emit_quad(&v0, &v1, &v2, &v3, -1, 0, semi, abr, 0);
            } else if (base == 0x30) {
                const POLY_G3 *q = (const POLY_G3 *)cur;
                PsxVert v0 = make_v(q->x0 + ox, q->y0 + oy, 0, 0, q->r0, q->g0, q->b0);
                PsxVert v1 = make_v(q->x1 + ox, q->y1 + oy, 0, 0, q->r1, q->g1, q->b1);
                PsxVert v2 = make_v(q->x2 + ox, q->y2 + oy, 0, 0, q->r2, q->g2, q->b2);
                emit_tri(&v0, &v1, &v2, -1, 0, semi, (uint8_t)((g_cur_tpage >> 5) & 3), 0);
            } else if (base == 0x38) {
                const POLY_G4 *q = (const POLY_G4 *)cur;
                float x0 = q->x0 + ox, x1 = q->x1 + ox, x2 = q->x2 + ox, x3 = q->x3 + ox;
                if (g_3ds_widescreen && x0 == x2 && x1 == x3 && x0 <= 2.0f && x1 >= 318.0f) {
                    x0 = x2 = -40.0f;
                    x1 = x3 = 360.0f;
                }
                PsxVert v0 = make_v(x0, q->y0 + oy, 0, 0, q->r0, q->g0, q->b0);
                PsxVert v1 = make_v(x1, q->y1 + oy, 0, 0, q->r1, q->g1, q->b1);
                PsxVert v2 = make_v(x2, q->y2 + oy, 0, 0, q->r2, q->g2, q->b2);
                PsxVert v3 = make_v(x3, q->y3 + oy, 0, 0, q->r3, q->g3, q->b3);
                uint8_t abr = (uint8_t)((g_cur_tpage >> 5) & 3);
                emit_quad(&v0, &v1, &v2, &v3, -1, 0, semi, abr, 0);
            } else if (base == 0x24) {
                const POLY_FT3 *q = (const POLY_FT3 *)cur;
                g_cur_tpage = q->tpage;
                int slot = resolve_tex_slot(q->tpage, q->clut, semi);
                if (slot < 0) ++drops.textures;
                if (slot >= 0) {
                    PsxVert v0 = make_v_tex(q->x0 + ox, q->y0 + oy, q->u0, q->v0, q->r0, q->g0, q->b0);
                    PsxVert v1 = make_v_tex(q->x1 + ox, q->y1 + oy, q->u1, q->v1, q->r0, q->g0, q->b0);
                    PsxVert v2 = make_v_tex(q->x2 + ox, q->y2 + oy, q->u2, q->v2, q->r0, q->g0, q->b0);
                    emit_tri(&v0, &v1, &v2, slot, raw, semi, (uint8_t)((q->tpage >> 5) & 3), 0);
                }
            } else if (base == 0x2C) {
                const POLY_FT4 *q = (const POLY_FT4 *)cur;
                g_cur_tpage = q->tpage;
                int slot = resolve_tex_slot(q->tpage, q->clut, semi);
                if (slot < 0) ++drops.textures;
                if (slot >= 0) {
                    PsxVert v0 = make_v_tex(q->x0 + ox, q->y0 + oy, q->u0, q->v0, q->r0, q->g0, q->b0);
                    PsxVert v1 = make_v_tex(q->x1 + ox, q->y1 + oy, q->u1, q->v1, q->r0, q->g0, q->b0);
                    PsxVert v2 = make_v_tex(q->x2 + ox, q->y2 + oy, q->u2, q->v2, q->r0, q->g0, q->b0);
                    PsxVert v3 = make_v_tex(q->x3 + ox, q->y3 + oy, q->u3, q->v3, q->r0, q->g0, q->b0);
                    uint8_t abr = (uint8_t)((q->tpage >> 5) & 3);
                    emit_quad(&v0, &v1, &v2, &v3, slot, raw, semi, abr, 0);

                    /* Seamless 400x240 widescreen title screen sky/wall mirror extension */
                    if (g_3ds_widescreen && q->y0 == 0 && q->y2 == 160 && q->v0 == 0 && q->v2 == 160 &&
                        q->tpage == getTPage(1, 2, 576, 256) && q->clut == getClut(0, 0x1F2)) {
                        if (q->x0 == 0 && q->x1 == 160 && q->u0 == 0 && q->u1 == 160) {
                            PsxVert w0 = make_v_tex(-40.0f + ox,   0.0f + oy, 40,   0, q->r0, q->g0, q->b0);
                            PsxVert w1 = make_v_tex(  0.0f + ox,   0.0f + oy,  0,   0, q->r0, q->g0, q->b0);
                            PsxVert w2 = make_v_tex(-40.0f + ox, 160.0f + oy, 40, 160, q->r0, q->g0, q->b0);
                            PsxVert w3 = make_v_tex(  0.0f + ox, 160.0f + oy,  0, 160, q->r0, q->g0, q->b0);
                            emit_quad(&w0, &w1, &w2, &w3, slot, raw, semi, abr, 0);
                        } else if (q->x0 == 160 && q->x1 == 320 && q->u0 == 160 && q->u1 == 0) {
                            PsxVert w0 = make_v_tex(320.0f + ox,   0.0f + oy,  0,   0, q->r0, q->g0, q->b0);
                            PsxVert w1 = make_v_tex(360.0f + ox,   0.0f + oy, 40,   0, q->r0, q->g0, q->b0);
                            PsxVert w2 = make_v_tex(320.0f + ox, 160.0f + oy,  0, 160, q->r0, q->g0, q->b0);
                            PsxVert w3 = make_v_tex(360.0f + ox, 160.0f + oy, 40, 160, q->r0, q->g0, q->b0);
                            emit_quad(&w0, &w1, &w2, &w3, slot, raw, semi, abr, 0);
                        }
                    }
                }
            } else if (base == 0x34) {
                const POLY_GT3 *q = (const POLY_GT3 *)cur;
                g_cur_tpage = q->tpage;
                int slot = resolve_tex_slot(q->tpage, q->clut, semi);
                if (slot < 0) ++drops.textures;
                if (slot >= 0) {
                    PsxVert v0 = make_v_tex(q->x0 + ox, q->y0 + oy, q->u0, q->v0, q->r0, q->g0, q->b0);
                    PsxVert v1 = make_v_tex(q->x1 + ox, q->y1 + oy, q->u1, q->v1, q->r1, q->g1, q->b1);
                    PsxVert v2 = make_v_tex(q->x2 + ox, q->y2 + oy, q->u2, q->v2, q->r2, q->g2, q->b2);
                    emit_tri(&v0, &v1, &v2, slot, raw, semi, (uint8_t)((q->tpage >> 5) & 3), 0);
                }
            } else if (base == 0x3C) {
                const POLY_GT4 *q = (const POLY_GT4 *)cur;
                g_cur_tpage = q->tpage;
                int slot = resolve_tex_slot(q->tpage, q->clut, semi);
                if (slot < 0) ++drops.textures;
                if (slot >= 0) {
                    PsxVert v0 = make_v_tex(q->x0 + ox, q->y0 + oy, q->u0, q->v0, q->r0, q->g0, q->b0);
                    PsxVert v1 = make_v_tex(q->x1 + ox, q->y1 + oy, q->u1, q->v1, q->r1, q->g1, q->b1);
                    PsxVert v2 = make_v_tex(q->x2 + ox, q->y2 + oy, q->u2, q->v2, q->r2, q->g2, q->b2);
                    PsxVert v3 = make_v_tex(q->x3 + ox, q->y3 + oy, q->u3, q->v3, q->r3, q->g3, q->b3);
                    uint8_t abr = (uint8_t)((q->tpage >> 5) & 3);
                    emit_quad(&v0, &v1, &v2, &v3, slot, raw, semi, abr, 0);
                }
            }
        }
        cur = next;
    }

    if (guard == 65536 && cur && cur != 0x00FFFFFFu) ++drops.bad_ptr;
    if (drops.rescued) {
        unsigned rows = (drops.rescued + 15) / 16;
        GSPGPU_FlushDataCache(g_tex_cache[TEX_CACHE_SLOTS].tex.data, rows * 16 * 256 * 2);
    }
    /* Count each submission independently. Throttle SD writes on persistent
     * pressure and keep clipped (e.g. scrolling) glyphs separate from loss. */
    static unsigned warnings, font_warnings;
    unsigned lost = drops.textures + drops.vertices + drops.batches + drops.bad_ptr + drops.bad_len;
    if ((drops.missing && ++font_warnings <= 8) ||
        ((lost || drops.rescued) && (++warnings <= 8 || warnings % 120 == 0)) ||
        (drops.glyphs && g_pass % 300 == 0)) {
        psx_logf("%sGPU pass=%u font=%u missing=%u clipped=%u rescued=%u sprite_lost=%u tex=%u vbo=%u batch=%u ptr=%u len=%u",
                 lost ? "WARN: " : "", (unsigned)g_pass, drops.glyphs, drops.missing, drops.clipped,
                 drops.rescued, drops.sprites, drops.textures, drops.vertices, drops.batches, drops.bad_ptr, drops.bad_len);
    }
    if (!g_psx_in_interp_frame) g_frame_count++;
    else ++g_mid_count;
    g_total_prims += prims;

    if (g_c3d_ready) {
        if (g_cur_verts > 0) {
            GSPGPU_FlushDataCache(g_vbo, g_cur_verts * sizeof(PsxVert));
        }
        u64 t_after_ot = svcGetSystemTick();
        if (!g_psx_in_interp_frame) g_prof_ot_ticks += t_after_ot - t_enter;

        ensure_frame_began();
        u64 t_sub0 = svcGetSystemTick();

        uint32_t clear_rgb = g_disp_mask && g_draw_env.isbg
            ? rgb8_clear(g_draw_env.r0, g_draw_env.g0, g_draw_env.b0) : 0;

        int num_eyes = stereo_on ? 2 : 1;
        int disp_h = g_disp_env.disp.h;
        int disp_w = g_disp_env.disp.w;
        if (disp_h <= 0 || disp_h > 240) disp_h = 240;
        if (disp_w <= 0 || disp_w > 320) disp_w = 320;
        int min_sc_l = 240 - disp_h;
        int max_sc_t = (disp_w < 320) ? (40 + disp_w) : 400;

        for (int eye = 0; eye < num_eyes; eye++) {
            C3D_RenderTarget *tgt = (eye == 0) ? g_top_target : g_top_right;
            float eye_shift = (num_eyes == 1) ? 0.0f : ((eye == 0) ? -slider : slider);

            if (!g_target_valid[eye] || !g_disp_mask || g_draw_env.isbg)
                C3D_RenderTargetClear(tgt, C3D_CLEAR_COLOR, clear_rgb, 0);
            g_target_valid[eye] = true;
            C3D_FrameDrawOn(tgt);

            if (g_disp_mask && g_cur_batches > 0) {
                C3D_BindProgram(&g_shader_prog);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_u_proj, &g_proj_mtx);
                C3D_FVUnifSet(GPU_VERTEX_SHADER, g_u_eye, eye_shift, 0.0f, 0.0f, 0.0f);

                C3D_AttrInfo *ai = C3D_GetAttrInfo();
                AttrInfo_Init(ai);
                AttrInfo_AddLoader(ai, 0, GPU_FLOAT, 2);
                AttrInfo_AddLoader(ai, 1, GPU_FLOAT, 2);
                AttrInfo_AddLoader(ai, 2, GPU_UNSIGNED_BYTE, 4);
                AttrInfo_AddLoader(ai, 3, GPU_FLOAT, 1);

                C3D_BufInfo *bi = C3D_GetBufInfo();
                BufInfo_Init(bi);
                BufInfo_Add(bi, g_vbo, sizeof(PsxVert), 4, 0x3210);

                C3D_CullFace(GPU_CULL_NONE);
                C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);

                int bound_slot = -2;
                int bound_nearest = -1;
                int16_t prev_cx = -32768, prev_cy = -32768, prev_cw = -1, prev_ch = -1;
                int sc_empty = 0;
                int last_sc_l = -1, last_sc_b = -1, last_sc_r = -1, last_sc_t = -1;
                int last_env_mode = -1; /* 0=untex, 1=tex_raw, 2=tex_mod */
                int last_alpha_mode = -1; /* 0=off, 1=gt63, 2=gt128, 3=eq128 */
                int last_blend_mode = -1; /* 0=opaque, 1..4=abr 0..3 */
                for (uint32_t i = 0; i < g_cur_batches; i++) {
                    const DrawBatch *b = &g_batches[i];
                    if (b->clip_x != prev_cx || b->clip_y != prev_cy ||
                        b->clip_w != prev_cw || b->clip_h != prev_ch) {
                        prev_cx = b->clip_x; prev_cy = b->clip_y;
                        prev_cw = b->clip_w; prev_ch = b->clip_h;
                        int sc_left  = 240 - (b->clip_y + b->clip_h);
                        int sc_right = 240 - b->clip_y;
                        int sc_bottom, sc_top;
                        if (g_3ds_widescreen) {
                            if (b->clip_x == 0 && b->clip_w == 320) {
                                sc_bottom = 0;
                                sc_top = 400;
                            } else {
                                sc_bottom = 40 + b->clip_x;
                                sc_top    = 40 + (b->clip_x + b->clip_w);
                            }
                            if (sc_bottom < 0) sc_bottom = 0;
                            if (sc_top > 400) sc_top = 400;
                        } else {
                            sc_bottom = 40 + b->clip_x;
                            sc_top    = 40 + (b->clip_x + b->clip_w);
                            if (sc_bottom < 40) sc_bottom = 40;
                            if (sc_top > 360) sc_top = 360;
                        }
                        if (sc_left < min_sc_l) sc_left = min_sc_l;
                        if (sc_top > max_sc_t) sc_top = max_sc_t;
                        if (sc_left < 0) sc_left = 0;
                        if (sc_right > 240) sc_right = 240;
                        sc_empty = (sc_left >= sc_right || sc_bottom >= sc_top);
                        if (!sc_empty && (sc_left != last_sc_l || sc_bottom != last_sc_b ||
                                          sc_right != last_sc_r || sc_top != last_sc_t)) {
                            apply_top_scissor(sc_left, sc_bottom, sc_right, sc_top);
                            last_sc_l = sc_left; last_sc_b = sc_bottom; last_sc_r = sc_right; last_sc_t = sc_top;
                        }
                    }
                    if (sc_empty) continue;

                    if (b->tex_slot >= 0) {
                        TexCacheEntry *te = &g_tex_cache[b->tex_slot];
                        int want_nearest = b->nearest ? b->nearest : (b->semi || !g_3ds_smooth_tex);
                        if (bound_slot != b->tex_slot || bound_nearest != want_nearest) {
                            uint8_t want_flt_idx = want_nearest == 2 ? 2 : !want_nearest;
                            if (te->cur_filter != want_flt_idx) {
                                GPU_TEXTURE_FILTER_PARAM flt = want_nearest ? GPU_NEAREST : GPU_LINEAR;
                                C3D_TexSetFilter(&te->tex, flt, flt);
                                GPU_TEXTURE_WRAP_PARAM wrap = want_nearest == 2 ? GPU_REPEAT : GPU_CLAMP_TO_EDGE;
                                C3D_TexSetWrap(&te->tex, wrap, wrap);
                                te->cur_filter = want_flt_idx;
                            }
                            C3D_TexBind(0, &te->tex);
                            bound_slot = b->tex_slot;
                            bound_nearest = want_nearest;
                        }
                        int want_env = b->raw_tex ? 1 : 2;
                        if (last_env_mode != want_env) {
                            C3D_TexEnv *env = C3D_GetTexEnv(0);
                            C3D_TexEnvInit(env);
                            if (b->raw_tex) {
                                C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, 0, 0);
                                C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
                                C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                            } else {
                                C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR, 0);
                                C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
                                C3D_TexEnvScale(env, C3D_RGB, GPU_TEVSCALE_2);
                                C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, 0, 0);
                                C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
                            }
                            last_env_mode = want_env;
                        }

                        if (!b->semi) {
                            /* Bilinear sampling next to transparent black otherwise
                             * paints nearly transparent samples as opaque dark fringes.
                             * Preserve solid STP texels (alpha 128) on opaque faces. */
                            if (last_alpha_mode != 1) { C3D_AlphaTest(true, GPU_GREATER, 63); last_alpha_mode = 1; }
                            if (last_blend_mode != 0) { set_opaque_blend(); last_blend_mode = 0; }
                            C3D_DrawArrays(GPU_TRIANGLES, (int)b->first_vert, (int)b->vert_count);
                        } else {
                            /* Skip empty pass when CLUT contains only STP or only opaque texels! */
                            if (te->has_opaque) {
                                if (last_alpha_mode != 2) { C3D_AlphaTest(true, GPU_GREATER, 128); last_alpha_mode = 2; }
                                if (last_blend_mode != 0) { set_opaque_blend(); last_blend_mode = 0; }
                                C3D_DrawArrays(GPU_TRIANGLES, (int)b->first_vert, (int)b->vert_count);
                            }
                            if (te->has_stp) {
                                if (last_alpha_mode != 3) { C3D_AlphaTest(true, GPU_EQUAL, 128); last_alpha_mode = 3; }
                                int want_blend = 1 + (b->abr & 3);
                                if (last_blend_mode != want_blend) { apply_abr_blend(b->abr); last_blend_mode = want_blend; }
                                C3D_DrawArrays(GPU_TRIANGLES, (int)b->first_vert, (int)b->vert_count);
                            }
                        }
                    } else {
                        if (last_env_mode != 0) {
                            C3D_TexEnv *env = C3D_GetTexEnv(0);
                            C3D_TexEnvInit(env);
                            C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
                            C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
                            C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                            last_env_mode = 0;
                        }
                        if (last_alpha_mode != 0) { C3D_AlphaTest(false, GPU_ALWAYS, 0); last_alpha_mode = 0; }
                        int want_blend = b->semi ? (1 + (b->abr & 3)) : 0;
                        if (last_blend_mode != want_blend) {
                            if (b->semi) apply_abr_blend(b->abr);
                            else set_opaque_blend();
                            last_blend_mode = want_blend;
                        }
                        C3D_DrawArrays(GPU_TRIANGLES, (int)b->first_vert, (int)b->vert_count);
                    }
                }
                C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
                set_opaque_blend();
            }
        }
        u64 t_bot0 = svcGetSystemTick();
        if (!g_psx_in_interp_frame) g_prof_sub_ticks += t_bot0 - t_sub0;

        /* Refresh the touch panel once per simulation tick. */
        if (!g_psx_in_interp_frame) {
            psx_botui_draw(g_bot_target, slider, g_frame_count);
            g_prof_bot_ticks += svcGetSystemTick() - t_bot0;
        }

        C3D_FrameEnd(0);

        if (!g_psx_in_interp_frame && g_dump_enabled && (g_frame_count == 260 || g_frame_count == 640 || g_frame_count == 750 || g_frame_count == 800)) {
            dump_top_fb_bmp(g_frame_count);
            if (g_frame_count == 640) dump_bot_fb_bmp(g_frame_count);
        }
    }

    /* Measure real wall-clock FPS for bottom-screen HUD */
    g_fps_window_frames++;
    u64 now_fps = svcGetSystemTick();
    u64 dt_fps = now_fps - g_fps_window_tick;
    if (dt_fps >= SYSCLOCK_ARM11 / 2) {
        g_3ds_fps_x10 = (int)(((u64)g_fps_window_frames * SYSCLOCK_ARM11 * 10u) / dt_fps);
        if (g_3ds_fps_x10 > 600) g_3ds_fps_x10 = 600;
        g_fps_window_frames = 0;
        g_fps_window_tick = now_fps;
    }

    if (g_psx_in_interp_frame) {
        return;
    }

    psx_cd_tick();
    g_prof_frames++;
    g_prof_last_end_tick = svcGetSystemTick();

    if (g_frame_count <= 3 || (g_frame_count % 300) == 0) {
        uint32_t asfx = 0, aseq = 0, axa = 0;
        psx_snd_get_stats(&asfx, &aseq, &axa);
        uint32_t nf = g_prof_frames ? g_prof_frames : 1u;
        /* Average ms*10 per phase over the window */
        u64 pure_sim = (g_prof_sim_ticks > g_prof_slp_ticks) ? (g_prof_sim_ticks - g_prof_slp_ticks) : 0ULL;
        unsigned ms_sim = (unsigned)((pure_sim          * 10000ULL) / ((u64)SYSCLOCK_ARM11 * nf));
        unsigned ms_slp = (unsigned)((g_prof_slp_ticks  * 10000ULL) / ((u64)SYSCLOCK_ARM11 * nf));
        unsigned ms_ot  = (unsigned)((g_prof_ot_ticks   * 10000ULL) / ((u64)SYSCLOCK_ARM11 * nf));
        unsigned ms_syn = (unsigned)((g_prof_sync_ticks * 10000ULL) / ((u64)SYSCLOCK_ARM11 * nf));
        unsigned ms_sub = (unsigned)((g_prof_sub_ticks  * 10000ULL) / ((u64)SYSCLOCK_ARM11 * nf));
        unsigned ms_bot = (unsigned)((g_prof_bot_ticks  * 10000ULL) / ((u64)SYSCLOCK_ARM11 * nf));
        g_prof_sim_ticks = g_prof_slp_ticks = g_prof_ot_ticks = g_prof_sync_ticks = g_prof_sub_ticks = g_prof_bot_ticks = 0;
        g_prof_frames = 0;
        unsigned ms_gpu = (unsigned)(C3D_GetDrawingTime() * 10.0f);
        psx_logf("FRAME %u [st=%u ar=%u sc=%u]: %d.%dfps prims=%u batches=%u verts=%u tex_up=%u mem=%uKB t(sim=%u.%u ot=%u.%u syn=%u.%u sub=%u.%u bot=%u.%u gpu=%u.%u slp=%u.%u) snd(sfx=%u seq=%u xa=%u ur=%u)",
                 (unsigned)g_frame_count, (unsigned)Game_work.stage_no, (unsigned)Game_work.area_no,
                 (unsigned)Scene_work.id_01, g_3ds_fps_x10 / 10, g_3ds_fps_x10 % 10,
                 (unsigned)prims, (unsigned)g_cur_batches,
                 (unsigned)g_cur_verts, (unsigned)g_tex_uploads,
                 (unsigned)(linearSpaceFree() / 1024u),
                 ms_sim/10, ms_sim%10, ms_ot/10, ms_ot%10, ms_syn/10, ms_syn%10, ms_sub/10, ms_sub%10, ms_bot/10, ms_bot%10, ms_gpu/10, ms_gpu%10, ms_slp/10, ms_slp%10,
                 (unsigned)asfx, (unsigned)aseq, (unsigned)axa, (unsigned)psx_snd_get_underruns());
    }

    if (!psx_app_pump()) {
        psx_logf("Exit requested at frame %u", (unsigned)g_frame_count);
        extern void psx_app_exit_clean(void);
        psx_app_exit_clean();
    }
}

/* The game switches PS1 draw pages before building the next OT, but calls
 * PutDrawEnv only after game_frame_exec. E3/E4 packets already use the
 * new page. Resolve them against that page for this submission alone. */
void psx_draw_midframe(u_long *ot, const DRAWENV *draw, const DISPENV *disp) {
    DRAWENV previous_draw = g_draw_env;
    DISPENV previous_disp = g_disp_env;
    g_draw_env = *draw;
    g_disp_env = *disp;
    DrawOTag(ot);
    g_draw_env = previous_draw;
    g_disp_env = previous_disp;
}
