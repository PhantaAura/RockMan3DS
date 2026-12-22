#include <3ds.h>
#include "psx_mem.h"
#include "psyq/libgpu.h"
#include "psyq/libetc.h"
#include <stdio.h>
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
static int g_dump_enabled = 0;

/* Called at 60 Hz from libctru GSPGPU_EVENT_VBlank0 */
static void on_3ds_vblank(void *arg) {
    (void)arg;
    g_vsync_ticks++;
    VSYNC_FUNC cb = g_vsync_cb;
    if (cb) cb();
}

void psx_gpu_init_3ds(void) {
    memset(g_vram, 0, sizeof(g_vram));
    FILE *f = fopen("sdmc:/3ds/Legends3DSDecomp/dump_frames.flag", "rb");
    if (f) { g_dump_enabled = 1; fclose(f); }
    gspSetEventCallback(GSPGPU_EVENT_VBlank0, on_3ds_vblank, NULL, false);
}

void psx_gpu_shutdown_3ds(void) {
    gspSetEventCallback(GSPGPU_EVENT_VBlank0, NULL, NULL, false);
}

uint32_t psx_gpu_frame_count(void) { return g_frame_count; }

void ResetCallback(void) { g_vsync_cb = NULL; }
void StopCallback(void)  { g_vsync_cb = NULL; }
long SetVideoMode(long mode) { (void)mode; return MODE_NTSC; }
void VSyncCallback(VSYNC_FUNC func) { g_vsync_cb = func; }

int VSync(int mode) {
    if (mode == 1) return (int)g_vsync_ticks;
    if (!aptMainLoop()) {
        psx_logf("aptMainLoop() false at frame %u; exiting", (unsigned)g_frame_count);
        psx_gpu_shutdown_3ds();
        gfxExit();
        exit(0);
    }
    gspWaitForVBlank();
    psx_pad_poll();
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

int ClearImage(RECT *rect, u_char r, u_char g, u_char b) {
    if (!rect) return 0;
    uint16_t c = rgb888_to_psx555(r, g, b);
    int x0 = rect->x < 0 ? 0 : rect->x;
    int y0 = rect->y < 0 ? 0 : rect->y;
    int x1 = rect->x + rect->w; if (x1 > 1024) x1 = 1024;
    int y1 = rect->y + rect->h; if (y1 > 512) y1 = 512;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            g_vram[y][x] = c;
    return 0;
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
    if (env) g_disp_env = *env;
    return env;
}

int LoadImage(RECT *recp, u_long *p) {
    if (!recp || !p) return 0;
    g_load_images++;
    const uint16_t *src = (const uint16_t *)p;
    int x0 = recp->x, y0 = recp->y, w = recp->w, h = recp->h;
    for (int dy = 0; dy < h; dy++) {
        int vy = (y0 + dy) & 511;
        for (int dx = 0; dx < w; dx++) {
            g_vram[vy][(x0 + dx) & 1023] = src[dy * w + dx];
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

static inline int clamp8(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

static inline uint16_t blend_psx(uint16_t bg, int fr, int fg, int fb, int abr) {
    int br = (bg & 31) << 3;
    int bgc = ((bg >> 5) & 31) << 3;
    int bb = ((bg >> 10) & 31) << 3;
    int r, g, b;
    switch (abr & 3) {
        case 0: r = (br + fr) >> 1; g = (bgc + fg) >> 1; b = (bb + fb) >> 1; break;
        case 1: r = br + fr;        g = bgc + fg;        b = bb + fb;        break;
        case 2: r = br - fr;        g = bgc - fg;        b = bb - fb;        break;
        default: r = br + (fr >> 2); g = bgc + (fg >> 2); b = bb + (fb >> 2); break;
    }
    return rgb888_to_psx555((uint8_t)clamp8(r), (uint8_t)clamp8(g), (uint8_t)clamp8(b));
}

static inline void plot_pixel(int vx, int vy, int r, int g, int b, int semi, int abr) {
    if (semi) {
        g_vram[vy][vx] = blend_psx(g_vram[vy][vx], r, g, b, abr);
    } else {
        g_vram[vy][vx] = rgb888_to_psx555((uint8_t)clamp8(r), (uint8_t)clamp8(g), (uint8_t)clamp8(b));
    }
}

static inline uint16_t sample_vram_texel(uint16_t tpage, uint16_t clut, int u, int v) {
    int tp = (tpage >> 7) & 3;
    int tx = (tpage & 0x0F) * 64;
    int ty = ((tpage >> 4) & 1) * 256;
    int cx = (clut & 0x3F) * 16;
    int cy = (clut >> 6) & 0x1FF;
    int vy = (ty + (v & 255)) & 511;
    if (tp == 0) {
        uint16_t word = g_vram[vy][(tx + ((u & 255) >> 2)) & 1023];
        int idx = (word >> ((u & 3) * 4)) & 0xF;
        return g_vram[cy][(cx + idx) & 1023];
    } else if (tp == 1) {
        uint16_t word = g_vram[vy][(tx + ((u & 255) >> 1)) & 1023];
        int idx = (u & 1) ? (word >> 8) : (word & 0xFF);
        return g_vram[cy][(cx + idx) & 1023];
    } else {
        return g_vram[vy][(tx + (u & 255)) & 1023];
    }
}

typedef struct { int x, y, r, g, b, u, v; } SwVert;

static void draw_tri_vram(SwVert v0, SwVert v1, SwVert v2, int textured, int raw_tex, int semi, uint16_t tpage, uint16_t clut) {
    int ox = g_draw_env.ofs[0], oy = g_draw_env.ofs[1];
    v0.x += ox; v0.y += oy;
    v1.x += ox; v1.y += oy;
    v2.x += ox; v2.y += oy;

    int area = (v1.x - v0.x) * (v2.y - v0.y) - (v2.x - v0.x) * (v1.y - v0.y);
    if (area == 0) return;
    if (area < 0) { SwVert t = v1; v1 = v2; v2 = t; area = -area; }

    int cx0 = g_draw_env.clip.x, cy0 = g_draw_env.clip.y;
    int cx1 = cx0 + g_draw_env.clip.w - 1, cy1 = cy0 + g_draw_env.clip.h - 1;
    if (cx0 < 0) cx0 = 0;
    if (cy0 < 0) cy0 = 0;
    if (cx1 > 1023) cx1 = 1023;
    if (cy1 > 511) cy1 = 511;

    int minx = v0.x;
    if (v1.x < minx) minx = v1.x;
    if (v2.x < minx) minx = v2.x;
    int maxx = v0.x;
    if (v1.x > maxx) maxx = v1.x;
    if (v2.x > maxx) maxx = v2.x;
    int miny = v0.y;
    if (v1.y < miny) miny = v1.y;
    if (v2.y < miny) miny = v2.y;
    int maxy = v0.y;
    if (v1.y > maxy) maxy = v1.y;
    if (v2.y > maxy) maxy = v2.y;
    if (minx < cx0) minx = cx0;
    if (maxx > cx1) maxx = cx1;
    if (miny < cy0) miny = cy0;
    if (maxy > cy1) maxy = cy1;
    if (minx > maxx || miny > maxy) return;

    int abr = (tpage >> 5) & 3;
    int e0_dx = v1.y - v2.y, e0_dy = v2.x - v1.x;
    int e1_dx = v2.y - v0.y, e1_dy = v0.x - v2.x;
    int e2_dx = v0.y - v1.y, e2_dy = v1.x - v0.x;

    double inv_a = 65536.0 / (double)area;
    int w0_row = (minx - v1.x) * e0_dx + (miny - v1.y) * e0_dy;
    int w1_row = (minx - v2.x) * e1_dx + (miny - v2.y) * e1_dy;
    int w2_row = (minx - v0.x) * e2_dx + (miny - v0.y) * e2_dy;

    int flat = (v0.r == v1.r && v1.r == v2.r &&
                v0.g == v1.g && v1.g == v2.g &&
                v0.b == v1.b && v1.b == v2.b);

    int dr_dx = 0, dr_dy = 0, dg_dx = 0, dg_dy = 0, db_dx = 0, db_dy = 0;
    int r_row = v0.r << 16, g_row = v0.g << 16, b_row = v0.b << 16;
    if (!flat) {
        dr_dx = (int)((e0_dx * v0.r + e1_dx * v1.r + e2_dx * v2.r) * inv_a);
        dr_dy = (int)((e0_dy * v0.r + e1_dy * v1.r + e2_dy * v2.r) * inv_a);
        dg_dx = (int)((e0_dx * v0.g + e1_dx * v1.g + e2_dx * v2.g) * inv_a);
        dg_dy = (int)((e0_dy * v0.g + e1_dy * v1.g + e2_dy * v2.g) * inv_a);
        db_dx = (int)((e0_dx * v0.b + e1_dx * v1.b + e2_dx * v2.b) * inv_a);
        db_dy = (int)((e0_dy * v0.b + e1_dy * v1.b + e2_dy * v2.b) * inv_a);
        r_row = (int)(((double)w0_row * v0.r + (double)w1_row * v1.r + (double)w2_row * v2.r) * inv_a);
        g_row = (int)(((double)w0_row * v0.g + (double)w1_row * v1.g + (double)w2_row * v2.g) * inv_a);
        b_row = (int)(((double)w0_row * v0.b + (double)w1_row * v1.b + (double)w2_row * v2.b) * inv_a);
    }

    int du_dx = 0, du_dy = 0, dv_dx = 0, dv_dy = 0, u_row = 0, v_row = 0;
    if (textured) {
        du_dx = (int)((e0_dx * v0.u + e1_dx * v1.u + e2_dx * v2.u) * inv_a);
        du_dy = (int)((e0_dy * v0.u + e1_dy * v1.u + e2_dy * v2.u) * inv_a);
        dv_dx = (int)((e0_dx * v0.v + e1_dx * v1.v + e2_dx * v2.v) * inv_a);
        dv_dy = (int)((e0_dy * v0.v + e1_dy * v1.v + e2_dy * v2.v) * inv_a);
        u_row = (int)(((double)w0_row * v0.u + (double)w1_row * v1.u + (double)w2_row * v2.u) * inv_a);
        v_row = (int)(((double)w0_row * v0.v + (double)w1_row * v1.v + (double)w2_row * v2.v) * inv_a);
    }

    for (int y = miny; y <= maxy; y++) {
        int w0 = w0_row, w1 = w1_row, w2 = w2_row;
        int cr = r_row, cg = g_row, cb = b_row;
        int cu = u_row, cv = v_row;
        for (int x = minx; x <= maxx; x++) {
            if ((w0 | w1 | w2) >= 0) {
                int r = cr >> 16;
                int g = cg >> 16;
                int b = cb >> 16;
                if (textured) {
                    uint16_t tx = sample_vram_texel(tpage, clut, cu >> 16, cv >> 16);
                    if (tx != 0) {
                        int tr = (tx & 31) << 3;
                        int tg = ((tx >> 5) & 31) << 3;
                        int tb = ((tx >> 10) & 31) << 3;
                        if (!raw_tex) {
                            r = (tr * r) >> 7;
                            g = (tg * g) >> 7;
                            b = (tb * b) >> 7;
                        } else {
                            r = tr; g = tg; b = tb;
                        }
                        int pix_semi = semi && ((tx & 0x8000u) != 0);
                        plot_pixel(x, y, r, g, b, pix_semi, abr);
                    }
                } else {
                    plot_pixel(x, y, r, g, b, semi, abr);
                }
            }
            w0 += e0_dx; w1 += e1_dx; w2 += e2_dx;
            if (!flat) { cr += dr_dx; cg += dg_dx; cb += db_dx; }
            if (textured) { cu += du_dx; cv += dv_dx; }
        }
        w0_row += e0_dy; w1_row += e1_dy; w2_row += e2_dy;
        if (!flat) { r_row += dr_dy; g_row += dg_dy; b_row += db_dy; }
        if (textured) { u_row += du_dy; v_row += dv_dy; }
    }
}

static void draw_tile_vram(int x0, int y0, int w, int h, uint8_t r, uint8_t g, uint8_t b, int semi) {
    int ox = g_draw_env.ofs[0], oy = g_draw_env.ofs[1];
    int cx0 = g_draw_env.clip.x, cy0 = g_draw_env.clip.y;
    int cx1 = cx0 + g_draw_env.clip.w, cy1 = cy0 + g_draw_env.clip.h;
    int sx0 = x0 + ox, sy0 = y0 + oy;
    int sx1 = sx0 + w, sy1 = sy0 + h;
    if (sx0 < cx0) sx0 = cx0;
    if (sy0 < cy0) sy0 = cy0;
    if (sx1 > cx1) sx1 = cx1;
    if (sy1 > cy1) sy1 = cy1;
    if (sx0 < 0) sx0 = 0;
    if (sy0 < 0) sy0 = 0;
    if (sx1 > 1024) sx1 = 1024;
    if (sy1 > 512) sy1 = 512;
    int abr = (g_cur_tpage >> 5) & 3;
    for (int y = sy0; y < sy1; y++)
        for (int x = sx0; x < sx1; x++)
            plot_pixel(x, y, r, g, b, semi, abr);
}

static void draw_sprt_vram(int x0, int y0, int w, int h, int u0, int v0, uint16_t clut, int r, int g, int b, int raw_tex, int semi) {
    int ox = g_draw_env.ofs[0], oy = g_draw_env.ofs[1];
    int cx0 = g_draw_env.clip.x, cy0 = g_draw_env.clip.y;
    int cx1 = cx0 + g_draw_env.clip.w, cy1 = cy0 + g_draw_env.clip.h;
    int abr = (g_cur_tpage >> 5) & 3;
    for (int dy = 0; dy < h; dy++) {
        int y = y0 + oy + dy;
        if (y < cy0 || y >= cy1 || y < 0 || y >= 512) continue;
        for (int dx = 0; dx < w; dx++) {
            int x = x0 + ox + dx;
            if (x < cx0 || x >= cx1 || x < 0 || x >= 1024) continue;
            uint16_t px = sample_vram_texel(g_cur_tpage, clut, u0 + dx, v0 + dy);
            if (px == 0) continue;
            int tr = (px & 31) << 3;
            int tg = ((px >> 5) & 31) << 3;
            int tb = ((px >> 10) & 31) << 3;
            if (!raw_tex) {
                tr = (tr * r) >> 7;
                tg = (tg * g) >> 7;
                tb = (tb * b) >> 7;
            }
            int pix_semi = semi && ((px & 0x8000u) != 0);
            plot_pixel(x, y, tr, tg, tb, pix_semi, abr);
        }
    }
}

static void dump_disp_bmp(uint32_t frame) {
    char path[256];
    snprintf(path, sizeof(path), "sdmc:/3ds/Legends3DSDecomp/frame_%04u.bmp", (unsigned)frame);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    int dx0 = g_disp_env.disp.x, dy0 = g_disp_env.disp.y;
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
    int neg_h = -h; /* top-down BMP */
    memcpy(hdr + 22, &neg_h, 4);
    uint16_t planes = 1, bpp = 24;
    memcpy(hdr + 26, &planes, 2);
    memcpy(hdr + 28, &bpp, 2);
    memcpy(hdr + 34, &img_sz, 4);
    fwrite(hdr, 1, 54, f);
    uint8_t row[320 * 3];
    for (int y = 0; y < h; y++) {
        int vy = (dy0 + y) & 511;
        for (int x = 0; x < w; x++) {
            uint16_t p = g_vram[vy][(dx0 + x) & 1023];
            row[x * 3 + 0] = (uint8_t)(((p >> 10) & 31) << 3);
            row[x * 3 + 1] = (uint8_t)(((p >> 5) & 31) << 3);
            row[x * 3 + 2] = (uint8_t)((p & 31) << 3);
        }
        fwrite(row, 1, sizeof(row), f);
    }
    fclose(f);
    psx_logf("DUMPED %s", path);
}

static void present_vram_to_3ds_top(void) {
    u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
    if (!fb) return;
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
                int idx = ((x_off + x) * 240 + ry) * 3;
                fb[idx + 0] = (uint8_t)(((p >> 10) & 31) << 3);
                fb[idx + 1] = (uint8_t)(((p >> 5) & 31) << 3);
                fb[idx + 2] = (uint8_t)((p & 31) << 3);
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
            int semi = (cmd & 0x02) != 0;
            int raw  = (cmd & 0x01) != 0;
            uint8_t base = cmd & 0xFC;

            if (cmd == 0xE1) {
                g_cur_tpage = (uint16_t)(words[1] & 0xFFFFu);
            } else if (cmd == 0xE3) {
                /* DR_AREA: words[1]=E3 (top-left), words[2]=E4 (bottom-right) */
                int ax0 = (int)(words[1] & 0x3FFu);
                int ay0 = (int)((words[1] >> 10) & 0x1FFu);
                g_draw_env.clip.x = (short)ax0;
                g_draw_env.clip.y = (short)ay0;
                if (len >= 2 && ((words[2] >> 24) == 0xE4)) {
                    int ax1 = (int)(words[2] & 0x3FFu);
                    int ay1 = (int)((words[2] >> 10) & 0x1FFu);
                    g_draw_env.clip.w = (short)(ax1 - ax0 + 1);
                    g_draw_env.clip.h = (short)(ay1 - ay0 + 1);
                }
            } else if (base == 0x60) {
                const TILE *t = (const TILE *)cur;
                draw_tile_vram(t->x0, t->y0, t->w, t->h, t->r0, t->g0, t->b0, semi);
            } else if (base == 0x68 || base == 0x70 || base == 0x78) {
                const TILE *t = (const TILE *)cur;
                int sz = (base == 0x68) ? 1 : (base == 0x70 ? 8 : 16);
                draw_tile_vram(t->x0, t->y0, sz, sz, t->r0, t->g0, t->b0, semi);
            } else if (base == 0x64) {
                const SPRT *s = (const SPRT *)cur;
                draw_sprt_vram(s->x0, s->y0, s->w, s->h, s->u0, s->v0, s->clut, s->r0, s->g0, s->b0, raw, semi);
            } else if (base == 0x74) {
                const SPRT_8 *s = (const SPRT_8 *)cur;
                draw_sprt_vram(s->x0, s->y0, 8, 8, s->u0, s->v0, s->clut, s->r0, s->g0, s->b0, raw, semi);
            } else if (base == 0x7C) {
                const SPRT_8 *s = (const SPRT_8 *)cur;
                draw_sprt_vram(s->x0, s->y0, 16, 16, s->u0, s->v0, s->clut, s->r0, s->g0, s->b0, raw, semi);
            } else if (base == 0x20) {
                /* POLY_F3 */
                const POLY_F4 *q = (const POLY_F4 *)cur;
                SwVert v0 = {q->x0, q->y0, q->r0, q->g0, q->b0, 0, 0};
                SwVert v1 = {q->x1, q->y1, q->r0, q->g0, q->b0, 0, 0};
                SwVert v2 = {q->x2, q->y2, q->r0, q->g0, q->b0, 0, 0};
                draw_tri_vram(v0, v1, v2, 0, 0, semi, g_cur_tpage, 0);
            } else if (base == 0x28) {
                /* POLY_F4 */
                const POLY_F4 *q = (const POLY_F4 *)cur;
                SwVert v0 = {q->x0, q->y0, q->r0, q->g0, q->b0, 0, 0};
                SwVert v1 = {q->x1, q->y1, q->r0, q->g0, q->b0, 0, 0};
                SwVert v2 = {q->x2, q->y2, q->r0, q->g0, q->b0, 0, 0};
                SwVert v3 = {q->x3, q->y3, q->r0, q->g0, q->b0, 0, 0};
                draw_tri_vram(v0, v1, v2, 0, 0, semi, g_cur_tpage, 0);
                draw_tri_vram(v1, v3, v2, 0, 0, semi, g_cur_tpage, 0);
            } else if (base == 0x30) {
                /* POLY_G3 */
                const POLY_G3 *q = (const POLY_G3 *)cur;
                SwVert v0 = {q->x0, q->y0, q->r0, q->g0, q->b0, 0, 0};
                SwVert v1 = {q->x1, q->y1, q->r1, q->g1, q->b1, 0, 0};
                SwVert v2 = {q->x2, q->y2, q->r2, q->g2, q->b2, 0, 0};
                draw_tri_vram(v0, v1, v2, 0, 0, semi, g_cur_tpage, 0);
            } else if (base == 0x38) {
                /* POLY_G4 */
                const POLY_G4 *q = (const POLY_G4 *)cur;
                SwVert v0 = {q->x0, q->y0, q->r0, q->g0, q->b0, 0, 0};
                SwVert v1 = {q->x1, q->y1, q->r1, q->g1, q->b1, 0, 0};
                SwVert v2 = {q->x2, q->y2, q->r2, q->g2, q->b2, 0, 0};
                SwVert v3 = {q->x3, q->y3, q->r3, q->g3, q->b3, 0, 0};
                draw_tri_vram(v0, v1, v2, 0, 0, semi, g_cur_tpage, 0);
                draw_tri_vram(v1, v3, v2, 0, 0, semi, g_cur_tpage, 0);
            } else if (base == 0x24) {
                /* POLY_FT3 */
                const POLY_FT3 *q = (const POLY_FT3 *)cur;
                g_cur_tpage = q->tpage;
                SwVert v0 = {q->x0, q->y0, q->r0, q->g0, q->b0, q->u0, q->v0};
                SwVert v1 = {q->x1, q->y1, q->r0, q->g0, q->b0, q->u1, q->v1};
                SwVert v2 = {q->x2, q->y2, q->r0, q->g0, q->b0, q->u2, q->v2};
                draw_tri_vram(v0, v1, v2, 1, raw, semi, q->tpage, q->clut);
            } else if (base == 0x2C) {
                /* POLY_FT4 */
                const POLY_FT4 *q = (const POLY_FT4 *)cur;
                g_cur_tpage = q->tpage;
                SwVert v0 = {q->x0, q->y0, q->r0, q->g0, q->b0, q->u0, q->v0};
                SwVert v1 = {q->x1, q->y1, q->r0, q->g0, q->b0, q->u1, q->v1};
                SwVert v2 = {q->x2, q->y2, q->r0, q->g0, q->b0, q->u2, q->v2};
                SwVert v3 = {q->x3, q->y3, q->r0, q->g0, q->b0, q->u3, q->v3};
                draw_tri_vram(v0, v1, v2, 1, raw, semi, q->tpage, q->clut);
                draw_tri_vram(v1, v3, v2, 1, raw, semi, q->tpage, q->clut);
            } else if (base == 0x34) {
                /* POLY_GT3 */
                const POLY_GT3 *q = (const POLY_GT3 *)cur;
                g_cur_tpage = q->tpage;
                SwVert v0 = {q->x0, q->y0, q->r0, q->g0, q->b0, q->u0, q->v0};
                SwVert v1 = {q->x1, q->y1, q->r1, q->g1, q->b1, q->u1, q->v1};
                SwVert v2 = {q->x2, q->y2, q->r2, q->g2, q->b2, q->u2, q->v2};
                draw_tri_vram(v0, v1, v2, 1, raw, semi, q->tpage, q->clut);
            } else if (base == 0x3C) {
                /* POLY_GT4 */
                const POLY_GT4 *q = (const POLY_GT4 *)cur;
                g_cur_tpage = q->tpage;
                SwVert v0 = {q->x0, q->y0, q->r0, q->g0, q->b0, q->u0, q->v0};
                SwVert v1 = {q->x1, q->y1, q->r1, q->g1, q->b1, q->u1, q->v1};
                SwVert v2 = {q->x2, q->y2, q->r2, q->g2, q->b2, q->u2, q->v2};
                SwVert v3 = {q->x3, q->y3, q->r3, q->g3, q->b3, q->u3, q->v3};
                draw_tri_vram(v0, v1, v2, 1, raw, semi, q->tpage, q->clut);
                draw_tri_vram(v1, v3, v2, 1, raw, semi, q->tpage, q->clut);
            }
        }
        cur = next;
    }

    g_frame_count++;
    g_total_prims += prims;
    present_vram_to_3ds_top();

    if (g_dump_enabled && (g_frame_count == 130 || g_frame_count == 260 || g_frame_count == 360 || g_frame_count == 600)) {
        dump_disp_bmp(g_frame_count);
    }

    psx_pad_poll();
    psx_cd_tick();

    if (g_frame_count <= 5 || (g_frame_count % 30) == 0) {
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
