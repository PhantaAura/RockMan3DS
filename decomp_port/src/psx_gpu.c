#include <3ds.h>
#include "psx_mem.h"
#include "psyq/libgpu.h"
#include "psyq/libetc.h"
#include <string.h>
#include <stdlib.h>

extern void psx_pad_poll(void);
extern void psx_cd_tick(void);

/* 1 MB PS1 VRAM (1024 x 512 x 16-bit RGB555) */
static uint16_t g_vram[512][1024];

static DRAWENV g_draw_env;
static DISPENV g_disp_env;
static int g_disp_mask = 1;
static uint16_t g_cur_tpage = 0;
static volatile VSYNC_FUNC g_vsync_cb = NULL;
static volatile uint32_t g_vsync_ticks = 0;
static uint32_t g_frame_count = 0;
static uint32_t g_total_prims = 0;
static uint32_t g_load_images = 0;

/* Called at 60 Hz from libctru GSPGPU_EVENT_VBlank0 */
static void on_3ds_vblank(void *arg) {
    (void)arg;
    g_vsync_ticks++;
    VSYNC_FUNC cb = g_vsync_cb;
    if (cb) cb();
}

void psx_gpu_init_3ds(void) {
    memset(g_vram, 0, sizeof(g_vram));
    gspSetEventCallback(GSPGPU_EVENT_VBlank0, on_3ds_vblank, NULL, false);
}

void psx_gpu_shutdown_3ds(void) {
    gspSetEventCallback(GSPGPU_EVENT_VBlank0, NULL, NULL, false);
}

void ResetCallback(void) {
    g_vsync_cb = NULL;
}

void StopCallback(void) {
    g_vsync_cb = NULL;
}

long SetVideoMode(long mode) {
    (void)mode;
    return MODE_NTSC;
}

void VSyncCallback(VSYNC_FUNC func) {
    g_vsync_cb = func;
}

int VSync(int mode) {
    if (mode == 1) {
        return (int)g_vsync_ticks;
    }
    if (!aptMainLoop()) {
        psx_logf("aptMainLoop() returned false at frame %u; exiting", (unsigned)g_frame_count);
        psx_gpu_shutdown_3ds();
        gfxExit();
        exit(0);
    }
    gspWaitForVBlank();
    psx_pad_poll();
    psx_cd_tick();
    return (int)g_vsync_ticks;
}

int ResetGraph(int mode) {
    (void)mode;
    return 0;
}

long DrawSync(long mode) {
    (void)mode;
    return 0;
}

void SetDispMask(int mask) {
    g_disp_mask = mask;
}

u_short GetTPage(int tp, int abr, int x, int y) {
    return (u_short)getTPage(tp, abr, x, y);
}

u_short GetClut(int x, int y) {
    return (u_short)getClut(x, y);
}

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

DRAWENV *PutDrawEnv(DRAWENV *env) {
    if (env) {
        g_draw_env = *env;
        if (env->isbg) {
            RECT r = env->clip;
            ClearImage(&r, env->r0, env->g0, env->b0);
        }
    }
    return env;
}

DISPENV *PutDispEnv(DISPENV *env) {
    if (env) {
        g_disp_env = *env;
    }
    return env;
}

static inline uint16_t rgb888_to_psx555(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r >> 3) & 31) | (((g >> 3) & 31) << 5) | (((b >> 3) & 31) << 10));
}

int ClearImage(RECT *rect, u_char r, u_char g, u_char b) {
    if (!rect) return 0;
    uint16_t c = rgb888_to_psx555(r, g, b);
    int x0 = rect->x < 0 ? 0 : rect->x;
    int y0 = rect->y < 0 ? 0 : rect->y;
    int x1 = rect->x + rect->w; if (x1 > 1024) x1 = 1024;
    int y1 = rect->y + rect->h; if (y1 > 512) y1 = 512;
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            g_vram[y][x] = c;
        }
    }
    return 0;
}

int LoadImage(RECT *recp, u_long *p) {
    if (!recp || !p) return 0;
    g_load_images++;
    const uint16_t *src = (const uint16_t *)p;
    int x0 = recp->x, y0 = recp->y, w = recp->w, h = recp->h;
    for (int dy = 0; dy < h; dy++) {
        int vy = (y0 + dy) & 511;
        for (int dx = 0; dx < w; dx++) {
            int vx = (x0 + dx) & 1023;
            g_vram[vy][vx] = src[dy * w + dx];
        }
    }
    return 0;
}

void SetDrawMode(DR_MODE *p, int dfe, int dtd, int tpage, RECT *tw) {
    (void)dfe; (void)dtd; (void)tw;
    if (!p) return;
    setlen(p, 2);
    p->code[0] = 0xE1000000u | ((uint32_t)tpage & 0xFFFFu);
    p->code[1] = 0xE2000000u;
}

void SetDrawArea(DR_AREA *p, RECT *r) {
    if (!p || !r) return;
    setlen(p, 2);
    uint32_t x0 = (uint32_t)(r->x & 0x3FF), y0 = (uint32_t)(r->y & 0x1FF);
    uint32_t x1 = (uint32_t)((r->x + r->w - 1) & 0x3FF), y1 = (uint32_t)((r->y + r->h - 1) & 0x1FF);
    p->code[0] = 0xE3000000u | x0 | (y0 << 10);
    p->code[1] = 0xE4000000u | x1 | (y1 << 10);
}

u_long *ClearOTag(u_long *ot, int n) {
    for (int i = 0; i < n - 1; i++) {
        ot[i] = (u_long)((uintptr_t)&ot[i + 1] & 0x00FFFFFFu);
    }
    if (n > 0) ot[n - 1] = 0x00FFFFFFu;
    return ot;
}

void ClearOTagR(u_long *ot, long n) {
    if (n <= 0) return;
    ot[0] = 0x00FFFFFFu;
    for (long i = 1; i < n; i++) {
        ot[i] = (u_long)((uintptr_t)&ot[i - 1] & 0x00FFFFFFu);
    }
}

void AddPrim(void *ot, void *p) {
    addPrim(ot, p);
}

/* Sample a texel from PS1 VRAM given tpage, clut, u, v. Returns 0 if transparent (0x0000). */
static uint16_t sample_vram_texel(uint16_t tpage, uint16_t clut, int u, int v) {
    int tp = (tpage >> 7) & 3;
    int tx = (tpage & 0x0F) * 64;
    int ty = ((tpage >> 4) & 1) * 256;
    int cx = (clut & 0x3F) * 16;
    int cy = (clut >> 6) & 0x1FF;
    int vy = (ty + (v & 255)) & 511;
    if (tp == 0) {
        /* 4-bit CLUT */
        uint16_t word = g_vram[vy][(tx + ((u & 255) >> 2)) & 1023];
        int idx = (word >> ((u & 3) * 4)) & 0xF;
        return g_vram[cy][(cx + idx) & 1023];
    } else if (tp == 1) {
        /* 8-bit CLUT */
        uint16_t word = g_vram[vy][(tx + ((u & 255) >> 1)) & 1023];
        int idx = (u & 1) ? (word >> 8) : (word & 0xFF);
        return g_vram[cy][(cx + idx) & 1023];
    } else {
        /* 16-bit direct */
        return g_vram[vy][(tx + (u & 255)) & 1023];
    }
}

static void draw_tile_vram(int x0, int y0, int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    int ox = g_draw_env.ofs[0], oy = g_draw_env.ofs[1];
    int cx0 = g_draw_env.clip.x, cy0 = g_draw_env.clip.y;
    int cx1 = cx0 + g_draw_env.clip.w, cy1 = cy0 + g_draw_env.clip.h;
    int sx0 = x0 + ox, sy0 = y0 + oy;
    int sx1 = sx0 + w, sy1 = sy0 + h;
    if (sx0 < cx0) sx0 = cx0; if (sy0 < cy0) sy0 = cy0;
    if (sx1 > cx1) sx1 = cx1; if (sy1 > cy1) sy1 = cy1;
    if (sx0 < 0) sx0 = 0; if (sy0 < 0) sy0 = 0;
    if (sx1 > 1024) sx1 = 1024; if (sy1 > 512) sy1 = 512;
    uint16_t c = rgb888_to_psx555(r, g, b);
    for (int y = sy0; y < sy1; y++)
        for (int x = sx0; x < sx1; x++)
            g_vram[y][x] = c;
}

static void draw_sprt_vram(int x0, int y0, int w, int h, int u0, int v0, uint16_t clut) {
    int ox = g_draw_env.ofs[0], oy = g_draw_env.ofs[1];
    int cx0 = g_draw_env.clip.x, cy0 = g_draw_env.clip.y;
    int cx1 = cx0 + g_draw_env.clip.w, cy1 = cy0 + g_draw_env.clip.h;
    for (int dy = 0; dy < h; dy++) {
        int y = y0 + oy + dy;
        if (y < cy0 || y >= cy1 || y < 0 || y >= 512) continue;
        for (int dx = 0; dx < w; dx++) {
            int x = x0 + ox + dx;
            if (x < cx0 || x >= cx1 || x < 0 || x >= 1024) continue;
            uint16_t px = sample_vram_texel(g_cur_tpage, clut, u0 + dx, v0 + dy);
            if (px != 0) g_vram[y][x] = px;
        }
    }
}

static void present_vram_to_3ds_top(void) {
    u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
    if (!fb) return;
    /* 3DS top framebuffer is 400x240 BGR8 rotated 90 deg CCW: col x (0..399), row y (0..239) -> ((x * 240) + (239 - y)) * 3 */
    int dx0 = g_disp_env.disp.x;
    int dy0 = g_disp_env.disp.y;
    int dw = g_disp_env.disp.w > 0 ? g_disp_env.disp.w : 320;
    int dh = g_disp_env.disp.h > 0 ? g_disp_env.disp.h : 240;
    if (dw > 320) dw = 320;
    if (dh > 240) dh = 240;
    int x_off = (400 - dw) / 2;

    if (!g_disp_mask) {
        memset(fb, 0, 400 * 240 * 3);
    } else {
        for (int y = 0; y < dh; y++) {
            int vy = (dy0 + y) & 511;
            int ry = 239 - y;
            for (int x = 0; x < dw; x++) {
                uint16_t p = g_vram[vy][(dx0 + x) & 1023];
                uint8_t r = (uint8_t)((p & 31) << 3);
                uint8_t g = (uint8_t)(((p >> 5) & 31) << 3);
                uint8_t b = (uint8_t)(((p >> 10) & 31) << 3);
                int idx = ((x_off + x) * 240 + ry) * 3;
                fb[idx + 0] = b;
                fb[idx + 1] = g;
                fb[idx + 2] = r;
            }
        }
    }
    gfxFlushBuffers();
    gfxSwapBuffers();
}

void DrawOTag(u_long *ot) {
    uint32_t prims = 0;
    uint32_t guard = 0;
    uintptr_t cur = (uintptr_t)ot & 0x00FFFFFFu;

    while (cur != 0x00FFFFFFu && cur != 0 && guard < 16384) {
        guard++;
        const P_TAG *tag = (const P_TAG *)cur;
        uint32_t len = tag->len;
        uint32_t next = tag->addr;
        if (len > 0) {
            prims++;
            const uint32_t *words = (const uint32_t *)cur;
            uint8_t cmd = (uint8_t)(words[1] >> 24);
            if (cmd == 0xE1) {
                g_cur_tpage = (uint16_t)(words[1] & 0xFFFFu);
            } else if ((cmd & 0xFC) == 0x60) {
                const TILE *t = (const TILE *)cur;
                draw_tile_vram(t->x0, t->y0, t->w, t->h, t->r0, t->g0, t->b0);
            } else if ((cmd & 0xFC) == 0x64) {
                const SPRT *s = (const SPRT *)cur;
                draw_sprt_vram(s->x0, s->y0, s->w, s->h, s->u0, s->v0, s->clut);
            } else if ((cmd & 0xFC) == 0x74) {
                const SPRT_8 *s = (const SPRT_8 *)cur;
                draw_sprt_vram(s->x0, s->y0, 8, 8, s->u0, s->v0, s->clut);
            } else if ((cmd & 0xFC) == 0x28) {
                const POLY_F4 *q = (const POLY_F4 *)cur;
                draw_tile_vram(q->x0, q->y0, q->x3 - q->x0, q->y3 - q->y0, q->r0, q->g0, q->b0);
            } else if ((cmd & 0xFC) == 0x2C) {
                const POLY_FT4 *q = (const POLY_FT4 *)cur;
                g_cur_tpage = q->tpage;
                int w = q->x1 - q->x0; if (w < 0) w = -w;
                int h = q->y2 - q->y0; if (h < 0) h = -h;
                draw_sprt_vram(q->x0, q->y0, w, h, q->u0, q->v0, q->clut);
            }
        }
        cur = next;
    }

    g_frame_count++;
    g_total_prims += prims;
    present_vram_to_3ds_top();
    psx_pad_poll();
    psx_cd_tick();

    if (g_frame_count <= 5 || (g_frame_count % 60) == 0) {
        psx_logf("FRAME %u: ot_prims=%u total_prims=%u load_img=%u vsync=%u",
                 (unsigned)g_frame_count, (unsigned)prims, (unsigned)g_total_prims,
                 (unsigned)g_load_images, (unsigned)g_vsync_ticks);
    }

    if (!aptMainLoop()) {
        psx_logf("Exit requested at frame %u", (unsigned)g_frame_count);
        psx_gpu_shutdown_3ds();
        gfxExit();
        exit(0);
    }
}
