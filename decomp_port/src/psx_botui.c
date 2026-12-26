/* RockMan3DS — Nintendo-Native PICA200 Bottom-Screen UI ("Flutter Tactical Link").
 *
 * Uses the 3DS's own built-in antialiased system font (BCFNT via fontEnsureMapped)
 * with automatic fallback to a crisp 5x7 bitmap font if shared font is unavailable.
 *
 * Context-aware screens that feel like an official Capcom 3DS release:
 *   - Title / Menus: Clean Flutter Tactical Link card + Options & Theme controls
 *   - Cutscenes: Minimal cinematic comm-link panel + "Press START to Skip"
 *   - Active Gameplay: Pure in-world Life Gauge, Canteen, Zenny, Tap-to-Swap Weapon,
 *     Call Data (Save Anywhere), Area Map, Status Menu, L2 Look, R2 Lock-On, and
 *     KH 358/2 Days-style touch-swipe camera orbit
 *   - Tabbed Options Drawer (Display & Perf | Controls & QoL): 16:9, 60 FPS (New 3DS),
 *     Smooth Textures, Stereo 3D, UI Theme, Show FPS, Controls, Gyro, and Debug Log
 */
#include "psx_botui.h"
#include "psx_mem.h"
#include "game.h"
#include "player.h"
#include "scene.h"
#include "moji.h"
#include <sys/stat.h>
#include <errno.h>
#include <unistd.h>
#include "pad.h"
#include "code_8006430C.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int psx_snd_is_ready(void);

int g_3ds_widescreen     = 1;
int g_3ds_stereo_enabled = 1;
int g_3ds_modern_move    = 1;
int g_3ds_fast_text      = 1;
int g_3ds_lockon_toggle  = 0;
int g_3ds_lockon_latched = 0;
int g_3ds_smooth_tex     = 0;
int g_3ds_ui_theme       = 0; /* 0=Cobalt, 1=Dark, 2=Dim, 3=Off */
int g_3ds_btn_preset     = 0; /* 0=3DS Std, 1=Swap A/B, 2=Shooter */
int g_3ds_shoulder_mode  = 0; /* 0=L/R Orbit Cam, 1=L/R Strafe */
int g_3ds_cstick_inv_x   = 0;
int g_3ds_gyro_aim       = 0;
int g_3ds_60fps          = 0; /* Default 1 on New 3DS if unset in settings.cfg, 0 on Old 3DS */
int g_3ds_show_fps       = 0; /* Clean native header by default */
int g_3ds_is_n3ds        = 0;
int g_3ds_show_log       = 0;
int g_3ds_data_save_req  = 0;
int g_3ds_swap_arm_req   = 0;
int g_3ds_touch_cam_dx   = 0;
int g_3ds_touch_cam_dy   = 0;

static int g_show_settings = 0;
static int g_settings_tab  = 0; /* 0=Display & Perf, 1=Controls & QoL */

static const char *kSettingsPath = "sdmc:/3ds/RockMan3DS/settings.cfg";

static const char *kSettingsBackup = "sdmc:/3ds/RockMan3DS/settings.cfg.bak";
static const struct { const char *key; int *value; int max; } options[] = {
    {"widescreen", &g_3ds_widescreen, 1},
    {"stereo", &g_3ds_stereo_enabled, 1},
    {"modern_move", &g_3ds_modern_move, 1},
    {"fast_text", &g_3ds_fast_text, 1},
    {"lockon_toggle", &g_3ds_lockon_toggle, 1},
    {"smooth_tex", &g_3ds_smooth_tex, 1},
    {"ui_theme", &g_3ds_ui_theme, 3},
    {"btn_preset", &g_3ds_btn_preset, 2},
    {"shoulder_mode", &g_3ds_shoulder_mode, 1},
    {"cstick_inv_x", &g_3ds_cstick_inv_x, 1},
    {"gyro_aim", &g_3ds_gyro_aim, 1},
    {"fps60", &g_3ds_60fps, 1},
    {"show_fps", &g_3ds_show_fps, 1},
};
#define OPTION_COUNT (sizeof(options) / sizeof(options[0]))

/* Parse into scratch storage. A malformed suffix must not leak values into
 * the backup. Legacy files may omit newer options or contain extra keys. */
static bool read_settings(const char *path, bool apply, bool complete) {
    FILE *f = fopen(path, "r");
    if (!f) return false;
    int values[OPTION_COUNT];
    unsigned seen = 0;
    bool ok = true;
    char line[128];
    while (fgets(line, sizeof(line), f)) {
        char key[32], extra;
        int val;
        if (strspn(line, " \t\r\n") == strlen(line)) continue;
        if (sscanf(line, "%31[^=]=%4d %c", key, &val, &extra) != 2) {
            ok = false;
            break;
        }
        for (unsigned i=0; i<OPTION_COUNT; ++i) {
            if (strcmp(key, options[i].key)) continue;
            if (val < 0 || val > options[i].max) ok = false;
            values[i] = val;
            seen |= 1u << i;
            break;
        }
    }
    if (ferror(f) || !seen || (complete && seen != (1u << OPTION_COUNT)-1)) ok = false;
    if (fclose(f) || !ok) return false;
    for (unsigned i=0; i<OPTION_COUNT; ++i) {
        if (!(seen & (1u << i))) continue;
        if (complete && values[i] != *options[i].value) return false;
        if (apply) *options[i].value = values[i];
    }
    return true;
}

void psx_settings_load(void) {
    bool is_n3ds = false;
    APT_CheckNew3DS(&is_n3ds);
    g_3ds_is_n3ds = is_n3ds ? 1 : 0;
    g_3ds_60fps = g_3ds_is_n3ds ? 1 : 0; /* New 3DS defaults to silky 60 FPS; Old 3DS locks to 30 FPS */

    if (!read_settings(kSettingsPath, true, false)) {
        if (!read_settings(kSettingsBackup, true, false)) return;
        psx_logf("WARN: recovered settings from backup");
    }
    if (!g_3ds_is_n3ds) g_3ds_60fps = 0;
    psx_logf("Loaded settings: wide=%d 3d=%d 60fps=%d move=%d txt=%d lck=%d tex=%d thm=%d btn=%d sh=%d gyro=%d fpshud=%d",
             g_3ds_widescreen, g_3ds_stereo_enabled, g_3ds_60fps, g_3ds_modern_move,
             g_3ds_fast_text, g_3ds_lockon_toggle, g_3ds_smooth_tex,
             g_3ds_ui_theme, g_3ds_btn_preset, g_3ds_shoulder_mode, g_3ds_gyro_aim, g_3ds_show_fps);
}

void psx_settings_save(void) {
    const char *tmp = "sdmc:/3ds/RockMan3DS/settings.cfg.tmp";
    FILE *f = fopen(tmp, "w");
    if (!f) { psx_logf("ERR: cannot write settings"); return; }
    for (unsigned i=0; i<OPTION_COUNT; ++i)
        fprintf(f, "%s=%d\n", options[i].key, *options[i].value);
    int failed = ferror(f) || fflush(f);
    if (!failed && fsync(fileno(f)) && errno != ENOSYS && errno != ENOTSUP) failed = 1;
    if (fclose(f)) failed = 1;
    if (!failed && !read_settings(tmp, false, true)) failed = 1;
    struct stat st;
    int rotate = !stat(kSettingsPath, &st);
    if (!rotate && errno != ENOENT) failed = 1;
    const char *previous = kSettingsBackup;
    if (!failed && rotate) {
        if (!read_settings(kSettingsPath, false, false))
            previous = "sdmc:/3ds/RockMan3DS/settings.cfg.bad";
        if (remove(previous) && errno != ENOENT) failed = 1;
        if (!failed && rename(kSettingsPath, previous)) failed = 1;
    }
    if (!failed && rename(tmp, kSettingsPath)) {
        if (rotate && rename(previous, kSettingsPath)) psx_logf("ERR: settings rollback at %s", previous);
        failed = 1;
    }
    if (failed) psx_logf("ERR: settings commit failed");
}

/* Ring buffer for optional Debug Log viewer (accessible inside Options) */
#define LOG_RING_LINES 22
#define LOG_LINE_LEN   46
static char g_log_ring[LOG_RING_LINES][LOG_LINE_LEN];
static int  g_log_head = 0;

void psx_botui_push_log(const char *line) {
    if (!line) return;
    snprintf(g_log_ring[g_log_head], LOG_LINE_LEN, "%s", line);
    g_log_head = (g_log_head + 1) % LOG_RING_LINES;
}

/* Matches PsxVert layout in psx_gpu.c (v0=xy, v1=uv, v2=rgba, v3=depth) */
typedef struct {
    float x, y;
    float u, v;
    uint8_t r, g, b, a;
    float depth;
} BotVert;

#define BOT_MAX_VERTS 20480
static BotVert *g_bot_vbo = NULL;
static uint32_t g_bot_verts = 0;

/* Span types: -1 = untextured solid/gradient, -2 = fallback 5x7 font, >=0 = 3DS system font sheet index */
typedef struct {
    uint32_t first;
    uint32_t count;
    int tex_mode;
} BotSpan;

#define BOT_MAX_SPANS (BOT_MAX_VERTS / 6)
static BotSpan g_bot_spans[BOT_MAX_SPANS];
static uint32_t g_bot_span_count = 0;

static shaderProgram_s *g_bot_prog = NULL;
static int g_bot_u_proj = -1;
static int g_bot_u_eye  = -1;
static C3D_Mtx g_bot_proj;

/* Native Nintendo 3DS system font (BCFNT) sheets + fallback 5x7 bitmap texture */
static C3D_Tex *g_sysfont_sheets;
static int g_sysfont_num_sheets = 0;
static int g_sysfont_ready = 0;
static C3D_Tex g_font_tex;
static int g_fallback_font_ready = 0;
static int g_bot_ready = 0;

/* Touch feedback & dirty-redraw state */
static int g_pressed_btn = -1;
static int g_save_flash_frames = 0;
static int g_bot_force_redraw = 2;

void psx_botui_invalidate(void) {
    g_bot_force_redraw = 2;
}

/* Compact 5x7 fallback bitmap font (used only if 3DS shared system font isn't present) */
static const uint8_t kFont5x7[64][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, {0x04,0x04,0x04,0x04,0x04,0x00,0x04},
    {0x0A,0x0A,0x0A,0x00,0x00,0x00,0x00}, {0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00},
    {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, {0x19,0x19,0x02,0x04,0x08,0x13,0x13},
    {0x08,0x14,0x14,0x08,0x15,0x12,0x0D}, {0x04,0x04,0x08,0x00,0x00,0x00,0x00},
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, {0x08,0x04,0x02,0x02,0x02,0x04,0x08},
    {0x04,0x15,0x0E,0x1F,0x0E,0x15,0x04}, {0x00,0x04,0x04,0x1F,0x04,0x04,0x00},
    {0x00,0x00,0x00,0x00,0x04,0x04,0x08}, {0x00,0x00,0x00,0x1F,0x00,0x00,0x00},
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, {0x01,0x01,0x02,0x04,0x08,0x10,0x10},
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
    {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
    {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, {0x00,0x04,0x04,0x00,0x04,0x04,0x08},
    {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00},
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, {0x0E,0x11,0x01,0x02,0x04,0x00,0x04},
    {0x0E,0x11,0x17,0x15,0x17,0x10,0x0E}, {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11},
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F},
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, {0x11,0x11,0x11,0x15,0x15,0x1B,0x11},
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, {0x11,0x11,0x0A,0x04,0x04,0x04,0x04},
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E},
    {0x10,0x10,0x08,0x04,0x02,0x01,0x01}, {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E},
    {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, {0x00,0x00,0x00,0x00,0x00,0x00,0x1F},
};

static uint8_t morton8(int x, int y) {
    uint8_t m = 0;
    for (int b = 0; b < 3; b++) {
        m |= (uint8_t)(((x >> b) & 1) << (b * 2));
        m |= (uint8_t)(((y >> b) & 1) << (b * 2 + 1));
    }
    return m;
}

static bool init_system_font(void) {
    Result rc = fontEnsureMapped();
    if (R_FAILED(rc)) {
        psx_logf("WARN: fontEnsureMapped failed (0x%08lX); using fallback font", (unsigned long)rc);
        return false;
    }
    TGLP_s *tglp = fontGetGlyphInfo(NULL);
    if (!tglp || tglp->nSheets == 0 || !tglp->sheetData) return false;
    int n = tglp->nSheets;
    if (!tglp->nRows || !tglp->nLines || !tglp->sheetSize || !tglp->sheetWidth || !tglp->sheetHeight) return false;
    g_sysfont_sheets = calloc(n, sizeof(*g_sysfont_sheets));
    if (!g_sysfont_sheets) return false;
    for (int i = 0; i < n; i++) {
        C3D_Tex *tex = &g_sysfont_sheets[i];
        memset(tex, 0, sizeof(*tex));
        tex->data   = fontGetGlyphSheetTex(NULL, i);
        tex->fmt    = (GPU_TEXCOLOR)tglp->sheetFmt;
        tex->size   = tglp->sheetSize;
        tex->width  = tglp->sheetWidth;
        tex->height = tglp->sheetHeight;
        tex->param  = GPU_TEXTURE_MAG_FILTER(GPU_LINEAR) | GPU_TEXTURE_MIN_FILTER(GPU_LINEAR) |
                      GPU_TEXTURE_WRAP_S(GPU_CLAMP_TO_EDGE) | GPU_TEXTURE_WRAP_T(GPU_CLAMP_TO_EDGE);
    }
    g_sysfont_num_sheets = n;
    g_sysfont_ready = 1;
    psx_logf("Native 3DS system font mapped (%d sheets, %ux%u fmt=%u)",
             n, (unsigned)tglp->sheetWidth, (unsigned)tglp->sheetHeight, (unsigned)tglp->sheetFmt);
    return true;
}

static bool build_fallback_font_texture(void) {
    if (!C3D_TexInit(&g_font_tex, 128, 64, GPU_RGBA8) || !g_font_tex.data) {
        psx_logf("ERR: bottom-screen fallback font C3D_TexInit failed");
        return false;
    }
    C3D_TexSetFilter(&g_font_tex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&g_font_tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    uint32_t *dst = (uint32_t *)g_font_tex.data;
    memset(dst, 0, 128u * 64u * 4u);
    for (int g = 0; g < 64; g++) {
        int cell_x = (g & 15) * 8;
        int cell_y = (g >> 4) * 8;
        for (int row = 0; row < 7; row++) {
            uint8_t bits = kFont5x7[g][row];
            for (int col = 0; col < 5; col++) {
                if (bits & (1u << (4 - col))) {
                    int px = cell_x + col + 1;
                    int py = cell_y + row;
                    uint32_t tile_idx = (uint32_t)(py >> 3) * 16u + (uint32_t)(px >> 3);
                    dst[tile_idx * 64u + morton8(px & 7, py & 7)] = 0xFFFFFFFFu;
                }
            }
        }
    }
    GSPGPU_FlushDataCache(g_font_tex.data, 128u * 64u * 4u);
    g_fallback_font_ready = 1;
    return true;
}

static bool lcd_ready, backlight_off;
static void bottom_power(bool off) {
    if (off == backlight_off || !lcd_ready) return;
    Result rc = off ? GSPLCD_PowerOffBacklight(GSPLCD_SCREEN_BOTTOM)
                    : GSPLCD_PowerOnBacklight(GSPLCD_SCREEN_BOTTOM);
    if (R_SUCCEEDED(rc)) backlight_off = off;
    else if (off) {
        psx_logf("WARN: bottom backlight control unavailable");
        gspLcdExit();
        lcd_ready = false;
    }
}

void psx_ui_restore_light(void) { bottom_power(false); }

bool psx_botui_init(shaderProgram_s *prog, int u_proj, int u_eye) {
    psx_settings_load();
    g_bot_prog = prog;
    g_bot_u_proj = u_proj;
    g_bot_u_eye = u_eye;
    Mtx_OrthoTilt(&g_bot_proj, 0.0f, 320.0f, 240.0f, 0.0f, -1.0f, 1.0f, true);
    g_bot_vbo = (BotVert *)linearAlloc(BOT_MAX_VERTS * sizeof(BotVert));
    if (!g_bot_vbo) {
        psx_logf("ERR: bottom-screen VBO linearAlloc failed (linearFree=%u KB)",
                 (unsigned)(linearSpaceFree() / 1024u));
        return false;
    }
    if (!build_fallback_font_texture()) {
        linearFree(g_bot_vbo);
        g_bot_vbo = NULL;
        return false;
    }
    init_system_font();
    lcd_ready = R_SUCCEEDED(gspLcdInit());
    g_bot_ready = 1;
    return true;
}

void psx_botui_shutdown(void) {
    if (!g_bot_ready) return;
    psx_ui_restore_light();
    if (lcd_ready) { gspLcdExit(); lcd_ready = false; }
    if (g_fallback_font_ready) {
        C3D_TexDelete(&g_font_tex);
        g_fallback_font_ready = 0;
    }
    free(g_sysfont_sheets); /* Sheet pixels belong to the system. */
    g_sysfont_sheets = NULL;
    g_sysfont_ready = 0;
    g_sysfont_num_sheets = 0;
    if (g_bot_vbo) { linearFree(g_bot_vbo); g_bot_vbo = NULL; }
    g_bot_ready = 0;
}

/* --- Geometry & Text Helpers --- */
static void bot_emit_quad_raw(float x0, float y0, float x1, float y1,
                              float u0, float v0, float u1, float v1,
                              uint8_t r0, uint8_t g0, uint8_t b0, uint8_t a0,
                              uint8_t r1, uint8_t g1, uint8_t b1, uint8_t a1,
                              int tex_mode) {
    if (!g_bot_vbo || g_bot_verts + 6 > BOT_MAX_VERTS) return;
    if (g_bot_span_count == 0 || g_bot_spans[g_bot_span_count - 1].tex_mode != tex_mode) {
        if (g_bot_span_count >= BOT_MAX_SPANS) return;
        g_bot_spans[g_bot_span_count].first = g_bot_verts;
        g_bot_spans[g_bot_span_count].count = 0;
        g_bot_spans[g_bot_span_count].tex_mode = tex_mode;
        g_bot_span_count++;
    }
    BotVert tl = { x0, y0, u0, v0, r0, g0, b0, a0, 0.0f };
    BotVert tr = { x1, y0, u1, v0, r0, g0, b0, a0, 0.0f };
    BotVert bl = { x0, y1, u0, v1, r1, g1, b1, a1, 0.0f };
    BotVert br = { x1, y1, u1, v1, r1, g1, b1, a1, 0.0f };
    g_bot_vbo[g_bot_verts++] = tl;
    g_bot_vbo[g_bot_verts++] = tr;
    g_bot_vbo[g_bot_verts++] = bl;
    g_bot_vbo[g_bot_verts++] = tr;
    g_bot_vbo[g_bot_verts++] = br;
    g_bot_vbo[g_bot_verts++] = bl;
    g_bot_spans[g_bot_span_count - 1].count += 6;
}

static void draw_rect(float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    bot_emit_quad_raw(x, y, x + w, y + h, 0, 0, 0, 0, r, g, b, a, r, g, b, a, -1);
}

static void draw_grad(float x, float y, float w, float h,
                      uint8_t r0, uint8_t g0, uint8_t b0,
                      uint8_t r1, uint8_t g1, uint8_t b1) {
    bot_emit_quad_raw(x, y, x + w, y + h, 0, 0, 0, 0, r0, g0, b0, 255, r1, g1, b1, 255, -1);
}

static void draw_bevel_panel(float x, float y, float w, float h,
                             uint8_t r0, uint8_t g0, uint8_t b0,
                             uint8_t r1, uint8_t g1, uint8_t b1,
                             uint8_t br, uint8_t bg, uint8_t bb, int pressed) {
    draw_rect(x, y, w, h, 4, 9, 20, 255);
    if (pressed) {
        draw_grad(x + 2, y + 2, w - 4, h - 4, r1, g1, b1, r0, g0, b0);
    } else {
        draw_grad(x + 2, y + 2, w - 4, h - 4, r0, g0, b0, r1, g1, b1);
    }
    uint8_t hi_r = pressed ? (br / 3) : br;
    uint8_t hi_g = pressed ? (bg / 3) : bg;
    uint8_t hi_b = pressed ? (bb / 3) : bb;
    uint8_t lo_r = pressed ? br : (br / 3);
    uint8_t lo_g = pressed ? bg : (bg / 3);
    uint8_t lo_b = pressed ? bb : (bb / 3);
    draw_rect(x + 1, y + 1, w - 2, 1.5f, hi_r, hi_g, hi_b, 255);
    draw_rect(x + 1, y + 1, 1.5f, h - 2, hi_r, hi_g, hi_b, 255);
    draw_rect(x + 1, y + h - 2.5f, w - 2, 1.5f, lo_r, lo_g, lo_b, 255);
    draw_rect(x + w - 2.5f, y + 1, 1.5f, h - 2, lo_r, lo_g, lo_b, 255);
}

/* Use the same UTF-8 decoder, glyph choice and advance for both passes. */
static float layout_text(float x, float y, float scale, const char *s, bool draw,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    const uint8_t *p = (const uint8_t *)s;
    float cx = x;
    while (p && *p) {
        uint32_t cp;
        ssize_t n = decode_utf8(&cp, p);
        if (n <= 0) { cp = '?'; n = 1; }
        p += n;
        if (g_sysfont_ready) {
            int idx = fontGlyphIndexFromCodePoint(NULL, cp);
            TGLP_s *info = fontGetGlyphInfo(NULL);
            int sheet = idx < 0 ? -1 : idx / info->nRows / info->nLines;
            bool ok = sheet >= 0 && sheet < g_sysfont_num_sheets &&
                      idx != fontGetInfo(NULL)->alterCharIndex && g_sysfont_sheets[sheet].data;
            fontGlyphPos_s gp;
            if (ok) {
                fontCalcGlyphPos(&gp, NULL, idx, GLYPH_POS_CALC_VTXCOORD, scale, scale);
                ok = gp.sheetIndex == sheet && gp.xAdvance > 0 &&
                     (cp == 32 || gp.vtxcoord.right > gp.vtxcoord.left);
            }
            static uint8_t logged[128];
            if (draw && cp < 128 && !logged[cp]) {
                logged[cp] = 1;
                psx_logf("FONT U+%04X glyph=%d sheet=%d fallback=%d", (unsigned)cp, idx, sheet, !ok);
            }
            if (ok) {
                if (draw && cp > 32)
                    bot_emit_quad_raw(cx + gp.vtxcoord.left, y + gp.vtxcoord.top,
                                      cx + gp.vtxcoord.right, y + gp.vtxcoord.bottom,
                                      gp.texcoord.left, gp.texcoord.top, gp.texcoord.right, gp.texcoord.bottom,
                                      r,g,b,a,r,g,b,a,sheet);
                cx += gp.xAdvance;
                continue;
            }
        }
        if (cp >= 'a' && cp <= 'z') cp -= 'a' - 'A';
        if (cp < 32 || cp > 95) cp = '?';
        int idx = cp - 32;
        float unit = scale * 2.0f;
        if (draw && idx) {
            float u = (idx & 15) / 16.0f, v = 1.0f - (idx >> 4) / 8.0f;
            bot_emit_quad_raw(cx,y,cx+7*unit,y+8*unit,u,v,u+7.0f/128,v-0.125f,
                              r,g,b,a,r,g,b,a,-2);
        }
        cx += 6*unit;
    }
    return cx - x;
}

static float measure_text(float scale, const char *s) {
    return layout_text(0,0,scale,s,false,0,0,0,0);
}

static void draw_text_raw(float x, float y, float scale, const char *s, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    layout_text(x,y,scale,s,true,r,g,b,a);
}

static void draw_text(float x, float y, float scale, const char *s, uint8_t r, uint8_t g, uint8_t b) {
    draw_text_raw(x + 1.0f, y + 1.0f, scale, s, 4, 8, 18, 210);
    draw_text_raw(x, y, scale, s, r, g, b, 255);
}

static void draw_text_centered(float cx, float y, float scale, const char *s, uint8_t r, uint8_t g, uint8_t b) {
    float w = measure_text(scale, s);
    draw_text(cx - w * 0.5f, y, scale, s, r, g, b);
}

/* Friendly spoiler-safe location & special weapon names in clean Title Case */
static const char *stage_display_name(uint8_t st) {
    switch (st) {
        case 0:  return "Tutorial Ruins";
        case 1:  return "Flutter Sky";
        case 2:  return "Apple Market";
        case 3:  return "Kattelox Town";
        case 4:  return "Downtown";
        case 5:  return "City Hall";
        case 6:  return "Cardon Forest";
        case 7:  return "Demo Sequence";
        case 8:  return "Flutter Cabin";
        case 9:  return "Support Car";
        case 10: return "Old City";
        case 11: return "Uptown";
        case 12: return "Boat House";
        case 13: return "Lake Jynne";
        default: return "Kattelox Island";
    }
}

static const char *weapon_display_name(int w) {
    switch (w) {
        case 0:  return "Mega Buster";
        case 2:  return "Machine Buster";
        case 3:  return "Powered Buster";
        case 4:  return "Drill Arm";
        case 5:  return "Grenade Arm";
        case 6:  return "Spread Buster";
        case 7:  return "Vacuum Arm";
        case 8:  return "Active Buster";
        case 9:  return "Blade Arm";
        case 10: return "Grand Grenade";
        case 11: return "Splash Mine";
        case 12: return "Shield Arm";
        case 13: return "Shining Laser";
        default: return "Special Weapon";
    }
}

int psx_ui_modal(void) { return g_show_settings || g_3ds_show_log; }

static int can_call_data_now(void) {
    return (Game_work.routine_0 == 3 &&
            Game_work.routine_1 == 2 &&
            Scene_work.unk00 == 0 && Moji_flag == 0 &&
            D_80098910.active_0 == 0);
}

static int current_ui_mode(void) {
    /* 0 = Title/Front-end, 1 = Cutscene, 2 = Active Gameplay */
    if (Game_work.routine_0 != 3) return Game_work.routine_0 < 3 ? 0 : 3;
    if (Scene_work.unk00 != 0) return 1;
    if (Game_work.routine_1 != 2 || Moji_flag || D_80098910.active_0) return Moji_flag ? 4 : 3;
    return 2;
}

typedef struct { int x, y, w, h; } UiRect;

static int hit_rects(const UiRect *rects, int count, int tx, int ty) {
    for (int i = 0; i < count; i++) {
        if (tx >= rects[i].x && tx < rects[i].x + rects[i].w &&
            ty >= rects[i].y && ty < rects[i].y + rects[i].h) {
            return i;
        }
    }
    return -1;
}

/* Gameplay mode touch buttons (pure in-world Capcom controls + quiet corner Options/Dim) */
enum {
    GB_DATA = 0,
    GB_MAP,
    GB_MENU,
    GB_L2,
    GB_R2,
    GB_SWAP_ARM,
    GB_OPT,
    GB_DIM,
    GB_COUNT
};
static const UiRect kGameBtns[GB_COUNT] = {
    {  10, 114, 146, 44 }, /* GB_DATA (Call Data / Save Anywhere) */
    { 164, 114, 146, 44 }, /* GB_MAP  (Area Map / SELECT) */
    {  10, 166,  96, 44 }, /* GB_MENU (Status Menu / START) */
    { 112, 166,  96, 44 }, /* GB_L2   (First-Person Look) */
    { 214, 166,  96, 44 }, /* GB_R2   (Lock-On / Center) */
    {  14,  76, 186, 22 }, /* GB_SWAP_ARM (Tap Equipped Weapon) */
    { 212,   6,  58, 20 }, /* GB_OPT  (Options) */
    { 274,   6,  38, 20 }, /* GB_DIM  (Dim/Theme) */
};

/* Title / Cutscene mode buttons */
enum { TB_OPT = 0, TB_DIM, TB_SKIP, TB_COUNT };
static const UiRect kTitleBtns[TB_COUNT] = {
    {  46, 166, 110, 34 }, /* TB_OPT  */
    { 164, 166, 110, 34 }, /* TB_DIM  */
    {  60, 120, 200, 34 }, /* TB_SKIP (Cutscene only: Skip) */
};

/* Tabbed Options Drawer buttons */
enum {
    SB_TAB0 = 0, SB_TAB1, SB_BACK,
    SB_ITEM0, SB_ITEM1, SB_ITEM2, SB_ITEM3, SB_ITEM4, SB_ITEM5, SB_ITEM6, SB_ITEM7,
    SB_COUNT
};
static const UiRect kSetBtns[SB_COUNT] = {
    {   8,  34, 148, 22 }, /* SB_TAB0: Display & Perf */
    { 164,  34, 148, 22 }, /* SB_TAB1: Controls & QoL */
    { 252,   6,  60, 20 }, /* SB_BACK */
    {   8,  62, 148, 34 }, { 164,  62, 148, 34 },
    {   8, 100, 148, 34 }, { 164, 100, 148, 34 },
    {   8, 138, 148, 34 }, { 164, 138, 148, 34 },
    {   8, 176, 148, 34 }, { 164, 176, 148, 34 },
};

uint16_t psx_botui_handle_touch(int held, int down, int up, int tx, int ty) {
    static int s_tstart_x = 0, s_tstart_y = 0;
    static int s_tprev_x = 0, s_tprev_y = 0;
    static int s_tbtn_down = -1;
    static int s_tdragging = 0, origin = -1, held_ticks = 0;
    uint16_t psx = 0;
    g_pressed_btn = -1;
    if (psx_ui_modal()) origin = -1;

    if (g_3ds_show_log) {
        if (down) g_3ds_show_log = 0;
        return 0;
    }

    if (g_show_settings) {
        if (!held) return 0;
        int sb = hit_rects(kSetBtns, SB_COUNT, tx, ty);
        g_pressed_btn = sb;
        if (down) {
            if (sb == SB_TAB0) g_settings_tab = 0;
            else if (sb == SB_TAB1) g_settings_tab = 1;
            else if (sb == SB_BACK) g_show_settings = 0;
            else if (g_settings_tab == 0) {
                switch (sb) {
                    case SB_ITEM0: g_3ds_widescreen = !g_3ds_widescreen; psx_settings_save(); break;
                    case SB_ITEM1: if (g_3ds_is_n3ds) { g_3ds_60fps = !g_3ds_60fps; psx_settings_save(); } break;
                    case SB_ITEM2: g_3ds_smooth_tex = !g_3ds_smooth_tex; psx_settings_save(); break;
                    case SB_ITEM3: g_3ds_stereo_enabled = !g_3ds_stereo_enabled; psx_settings_save(); break;
                    case SB_ITEM4: g_3ds_ui_theme = (g_3ds_ui_theme + 1) & 3; psx_settings_save(); break;
                    case SB_ITEM5: g_3ds_show_fps = !g_3ds_show_fps; psx_settings_save(); break;
                    case SB_ITEM6: g_3ds_show_log = 1; break;
                    default: break;
                }
            } else {
                switch (sb) {
                    case SB_ITEM0: g_3ds_modern_move = !g_3ds_modern_move; psx_settings_save(); break;
                    case SB_ITEM1: g_3ds_shoulder_mode = !g_3ds_shoulder_mode; psx_settings_save(); break;
                    case SB_ITEM2: g_3ds_btn_preset = (g_3ds_btn_preset + 1) % 3; psx_settings_save(); break;
                    case SB_ITEM3: g_3ds_lockon_toggle = !g_3ds_lockon_toggle; g_3ds_lockon_latched = 0; psx_settings_save(); break;
                    case SB_ITEM4: g_3ds_gyro_aim = !g_3ds_gyro_aim; psx_settings_save(); break;
                    case SB_ITEM5: g_3ds_cstick_inv_x = !g_3ds_cstick_inv_x; psx_settings_save(); break;
                    case SB_ITEM6: g_3ds_fast_text = !g_3ds_fast_text; psx_settings_save(); break;
                    default: break;
                }
            }
        }
        return 0;
    }

    int mode = current_ui_mode();
    if (down) {
        origin = mode;
        held_ticks = 0;
        s_tstart_x = s_tprev_x = tx;
        s_tstart_y = s_tprev_y = ty;
        s_tdragging = 0;
        if (g_3ds_ui_theme == 3) {
            s_tbtn_down = -1;
        } else if (mode == 2) {
            s_tbtn_down = hit_rects(kGameBtns, GB_COUNT, tx, ty);
        } else {
            s_tbtn_down = hit_rects(kTitleBtns, (mode == 1) ? 3 : 2, tx, ty);
        }
    }

    if (origin != mode) {
        origin = s_tbtn_down = -1;
        s_tdragging = 0;
        return 0;
    }
    if (held) {
        if (held_ticks < 2) ++held_ticks;
        int ddx = tx - s_tprev_x;
        int ddy = ty - s_tprev_y;
        int dist = abs(tx - s_tstart_x) + abs(ty - s_tstart_y);
        if (!s_tdragging && dist >= 8) {
            s_tdragging = 1;
            s_tbtn_down = -1;
        }
        if (s_tdragging && mode == 2) {
            g_3ds_touch_cam_dx += ddx;
            g_3ds_touch_cam_dy += ddy;
        } else if (g_3ds_ui_theme != 3) {
            if (mode == 2) {
                int b = hit_rects(kGameBtns, GB_COUNT, tx, ty);
                if (b != s_tbtn_down) b = -1;
                g_pressed_btn = b;
                if (held_ticks >= 2 && b == GB_L2) psx |= PAD_L2;
                else if (held_ticks >= 2 && b == GB_R2 && !(g_3ds_lockon_toggle && can_call_data_now())) psx |= PAD_R2;
            } else {
                int b = hit_rects(kTitleBtns, (mode == 1) ? 3 : 2, tx, ty);
                if (b != s_tbtn_down) b = -1;
                g_pressed_btn = b;

            }
        }
        s_tprev_x = tx;
        s_tprev_y = ty;
    }

    if (up) {
        origin = -1;
        if (!s_tdragging) {
            if (g_3ds_ui_theme == 3) {
                g_3ds_ui_theme = 0;
                psx_settings_save();
            } else if (mode == 2) {
                switch (s_tbtn_down) {
                    case GB_L2: if (held_ticks < 2) psx |= PAD_L2; break;
                    case GB_MAP: psx |= PAD_SELECT; break;
                    case GB_MENU: psx |= PAD_START; break;
                    case GB_DATA:
                        if (can_call_data_now() && psx_can_save_now()) {
                            g_3ds_data_save_req = 1;
                            g_save_flash_frames = 30;
                        }
                        break;
                    case GB_R2:
                        if (held_ticks < 2 && !g_3ds_lockon_toggle) psx |= PAD_R2;
                        if (g_3ds_lockon_toggle && can_call_data_now()) {
                            g_3ds_lockon_latched = !g_3ds_lockon_latched;
                        }
                        break;
                    case GB_SWAP_ARM:
                        if (can_call_data_now()) g_3ds_swap_arm_req = 1;
                        break;
                    case GB_OPT:
                        g_show_settings = 1;
                        break;
                    case GB_DIM:
                        g_3ds_ui_theme = (g_3ds_ui_theme + 1) & 3;
                        psx_settings_save();
                        break;
                    default: break;
                }
            } else {
                if (mode == 1 && s_tbtn_down == TB_SKIP) psx |= PAD_START;
                else if (s_tbtn_down == TB_OPT) g_show_settings = 1;
                else if (s_tbtn_down == TB_DIM) { g_3ds_ui_theme = (g_3ds_ui_theme + 1) & 3; psx_settings_save(); }
            }
        }
        s_tdragging = 0;
        s_tbtn_down = -1;
    }
    return psx;
}

extern int psx_mc_take_notice(void);
static int save_status, notice_frames;

static void draw_bottom_alert_or_hint(int dsp_ready, const char *hint) {
    if (save_status) {
        const char *msg = save_status == 1 ? "Recovered verified backup" :
                          save_status == 2 ? "Save unreadable. Check boot.log" :
                                             "Save failed. Check SD space";
        draw_rect(0, 220, 320, 20, 115, 39, 14, 255);
        draw_text_centered(160, 223, 0.42f, msg, 255, 245, 184);
    } else if (!dsp_ready) {
        draw_rect(0, 220, 320, 20, 140, 38, 12, 255);
        draw_rect(0, 220, 320, 1, 255, 198, 72, 255);
        draw_text_centered(160, 223, 0.42f, "No Audio — Dump DSP Firmware in Rosalina", 255, 242, 165);
    } else {
        draw_rect(0, 220, 320, 20, 6, 13, 28, 255);
        draw_rect(0, 220, 320, 1, 52, 132, 204, 255);
        draw_text_centered(160, 223, 0.40f, hint, 152, 208, 246);
    }
}

void psx_botui_draw(C3D_RenderTarget *target, float slider_3d, uint32_t frame_count) {
    if (!g_bot_ready || !target) return;
    bottom_power(g_3ds_ui_theme == 3 && !psx_ui_modal());
    int notice = psx_mc_take_notice();
    if (notice) { save_status = notice; notice_frames = 150; }
    else if (notice_frames > 0 && !--notice_frames) save_status = 0;
    if (g_save_flash_frames > 0) g_save_flash_frames--;

    typedef struct {
        int notice, mode, show_log, show_settings, set_tab, ui_theme, pressed_btn, save_flash, log_head;
        int wide, stereo, fps60, show_fps, modern, fast_txt, lck_tgl, lck_lat, smooth, btn_p, shldr, cinv, gyro;
        int pct3d, fps_x10, dsp_ready, data_ok, pulse;
        int stage_no, area_no, life, life_max, wpn, arm_avail, cntn;
        long money;
    } BotUiSnap;
    static BotUiSnap s_last_snap;
    static int s_snap_valid = 0;
    static int s_dirty_frames = 2;

    int mode = current_ui_mode();
    int pct3d = (int)(slider_3d * 100.0f + 0.5f);
    int dsp_ready = (frame_count < 15) ? 1 : psx_snd_is_ready();
    int life_s = Player_work[0].life;
    int lmax_s = Player_work[0].life_max;
    if (lmax_s <= 0 || mode == 0) { life_s = 0; lmax_s = 80; }
    int low_hp_s = (mode == 2 && life_s > 0 && life_s * 4 <= lmax_s);
    int pulse_s = (low_hp_s && ((frame_count >> 3) & 1));

    BotUiSnap snap;
    memset(&snap, 0, sizeof(snap));
    snap.mode          = mode;
    snap.notice = save_status;
    snap.show_log      = g_3ds_show_log;
    snap.show_settings = g_show_settings;
    snap.set_tab       = g_settings_tab;
    snap.ui_theme      = g_3ds_ui_theme;
    snap.pressed_btn   = g_pressed_btn;
    snap.save_flash    = g_save_flash_frames > 0;
    snap.log_head      = g_3ds_show_log ? g_log_head : 0;
    snap.wide          = g_3ds_widescreen;
    snap.stereo        = g_3ds_stereo_enabled;
    snap.fps60         = g_3ds_60fps;
    snap.show_fps      = g_3ds_show_fps;
    snap.modern        = g_3ds_modern_move;
    snap.fast_txt      = g_3ds_fast_text;
    snap.lck_tgl       = g_3ds_lockon_toggle;
    snap.lck_lat       = g_3ds_lockon_latched;
    snap.smooth        = g_3ds_smooth_tex;
    snap.btn_p         = g_3ds_btn_preset;
    snap.shldr         = g_3ds_shoulder_mode;
    snap.cinv          = g_3ds_cstick_inv_x;
    snap.gyro          = g_3ds_gyro_aim;
    snap.pct3d         = g_show_settings ? pct3d : 0;
    snap.fps_x10       = g_3ds_show_fps ? g_3ds_fps_x10 : 0;
    snap.dsp_ready     = dsp_ready;
    snap.data_ok       = psx_can_save_now();
    snap.pulse         = pulse_s;
    snap.stage_no      = Game_work.stage_no;
    snap.area_no       = Game_work.area_no;
    snap.life          = life_s;
    snap.life_max      = lmax_s;
    snap.wpn           = Player_work[0].weapon_right_no;
    snap.arm_avail     = (Player_work[0].tbl_sel != 0 && Player_work[0].unk44E > 0);
    snap.cntn          = Game_work.unk07C;
    snap.money         = (long)Game_work.money;

    if (!s_snap_valid || g_bot_force_redraw > 0 || memcmp(&snap, &s_last_snap, sizeof(snap)) != 0) {
        s_last_snap = snap;
        s_snap_valid = 1;
        if (s_dirty_frames < 2) s_dirty_frames = 2;
        if (g_bot_force_redraw > 0) g_bot_force_redraw--;
    }
    if (s_dirty_frames <= 0) return;
    s_dirty_frames--;

    g_bot_verts = 0;
    g_bot_span_count = 0;
    int dark = (g_3ds_ui_theme == 1);

    if (g_3ds_show_log) {
        draw_grad(0, 0, 320, 240, 7, 12, 24, 4, 8, 16);
        draw_rect(0, 0, 320, 22, 16, 46, 98, 255);
        draw_text(10, 4, 0.44f, "System Log  (Tap anywhere to return)", 140, 236, 255);
        for (int i = 0; i < LOG_RING_LINES; i++) {
            int idx = (g_log_head + i) % LOG_RING_LINES;
            if (g_log_ring[idx][0]) {
                draw_text_raw(6, 25.0f + (float)i * 9.5f, 0.34f, g_log_ring[idx], 138, 244, 178, 255);
            }
        }
    } else if (g_3ds_ui_theme == 3 && !g_show_settings) {
        draw_rect(0, 0, 320, 240, 2, 4, 8, 255);
        draw_text_centered(160, 112, 0.44f, "Tap Screen to Wake Display", 48, 66, 92);
    } else if (g_show_settings) {
        /* Nintendo-style Tabbed Options Drawer */
        draw_grad(0, 0, 320, 240, dark ? 11 : 10, dark ? 14 : 24, dark ? 22 : 56, dark ? 6 : 6, dark ? 8 : 14, dark ? 14 : 34);
        draw_grad(0, 0, 320, 30, dark ? 22 : 22, dark ? 28 : 70, dark ? 44 : 154, dark ? 12 : 12, dark ? 16 : 38, dark ? 26 : 88);
        draw_rect(0, 29, 320, 2, 92, 214, 255, 255);
        draw_text(12, 6, 0.52f, "Options", 255, 238, 148);
        draw_bevel_panel(252, 5, 60, 20, 168, 114, 24, 102, 64, 12, 255, 220, 106, g_pressed_btn == SB_BACK);
        draw_text_centered(282, 8, 0.44f, "Back", 255, 250, 224);

        /* Tabs: Display & Perf | Controls & QoL */
        draw_bevel_panel(8, 34, 148, 22,
                         g_settings_tab == 0 ? 34 : 18, g_settings_tab == 0 ? 104 : 36, g_settings_tab == 0 ? 182 : 70,
                         g_settings_tab == 0 ? 18 : 10, g_settings_tab == 0 ? 58 : 20, g_settings_tab == 0 ? 116 : 44,
                         g_settings_tab == 0 ? 120 : 66, g_settings_tab == 0 ? 232 : 114, 255, g_pressed_btn == SB_TAB0);
        draw_text_centered(82, 38, 0.44f, "Display & Perf", g_settings_tab == 0 ? 255 : 175, g_settings_tab == 0 ? 255 : 200, 255);

        draw_bevel_panel(164, 34, 148, 22,
                         g_settings_tab == 1 ? 34 : 18, g_settings_tab == 1 ? 104 : 36, g_settings_tab == 1 ? 182 : 70,
                         g_settings_tab == 1 ? 18 : 10, g_settings_tab == 1 ? 58 : 20, g_settings_tab == 1 ? 116 : 44,
                         g_settings_tab == 1 ? 120 : 66, g_settings_tab == 1 ? 232 : 114, 255, g_pressed_btn == SB_TAB1);
        draw_text_centered(238, 38, 0.44f, "Controls & QoL", g_settings_tab == 1 ? 255 : 175, g_settings_tab == 1 ? 255 : 200, 255);

        static const char *kThemes[4]  = { "Cobalt", "Dark", "Dimmed", "Off" };
        static const char *kPresets[3] = { "3DS Standard", "Swap A / B", "Shooter" };
        const char *titles[7];
        const char *subs[7];
        int on_flags[7];
        char fps_title[32], fps_sub[32], thm_title[32], btn_title[32];

        if (g_settings_tab == 0) {
            snprintf(fps_title, sizeof(fps_title), "Frame Rate: %s", g_3ds_60fps ? "60 FPS" : "30 FPS");
            snprintf(fps_sub, sizeof(fps_sub), "%s", g_3ds_is_n3ds ? (g_3ds_60fps ? "Smooth Interpolated" : "Original PS1 Cadence") : "New 3DS Only");
            snprintf(thm_title, sizeof(thm_title), "UI Theme: %s", kThemes[g_3ds_ui_theme & 3]);
            titles[0] = g_3ds_widescreen ? "Aspect: 16:9 Wide" : "Aspect: 4:3 Classic";
            subs[0]   = g_3ds_widescreen ? "400x240 Native Top" : "320x240 Original";
            on_flags[0] = g_3ds_widescreen;

            titles[1] = fps_title;
            subs[1]   = fps_sub;
            on_flags[1] = g_3ds_60fps;

            titles[2] = g_3ds_smooth_tex ? "Textures: Smooth" : "Textures: Crisp";
            subs[2]   = g_3ds_smooth_tex ? "Bilinear Filtering" : "Sharp PS1 Pixels";
            on_flags[2] = g_3ds_smooth_tex;

            titles[3] = g_3ds_stereo_enabled ? "Stereo 3D: On" : "Stereo 3D: Off";
            subs[3]   = "Uses 3DS Depth Slider";
            on_flags[3] = g_3ds_stereo_enabled;

            titles[4] = thm_title;
            subs[4]   = "Bottom Screen Style";
            on_flags[4] = g_3ds_ui_theme != 0;

            titles[5] = g_3ds_show_fps ? "FPS Counter: On" : "FPS Counter: Off";
            subs[5]   = "Top Header Readout";
            on_flags[5] = g_3ds_show_fps;

            titles[6] = "System Debug Log";
            subs[6]   = "View Runtime Diagnostics";
            on_flags[6] = 0;
        } else {
            snprintf(btn_title, sizeof(btn_title), "Buttons: %s", kPresets[g_3ds_btn_preset % 3]);
            titles[0] = g_3ds_modern_move ? "Move: 8-Way 3D" : "Move: PS1 Tank";
            subs[0]   = g_3ds_modern_move ? "Camera-Relative Analog" : "Classic 1998 Controls";
            on_flags[0] = g_3ds_modern_move;

            titles[1] = g_3ds_shoulder_mode ? "L / R: Strafe" : "L / R: Orbit Cam";
            subs[1]   = "Shoulder Trigger Action";
            on_flags[1] = g_3ds_shoulder_mode;

            titles[2] = btn_title;
            subs[2]   = "Face Button Layout";
            on_flags[2] = g_3ds_btn_preset != 0;

            titles[3] = g_3ds_lockon_toggle ? "Lock-On: Toggle" : "Lock-On: Hold";
            subs[3]   = "R2 / ZR Target Lock";
            on_flags[3] = g_3ds_lockon_toggle;

            titles[4] = g_3ds_gyro_aim ? "Gyro Aim: On" : "Gyro Aim: Off";
            subs[4]   = "Aim during L2 Look";
            on_flags[4] = g_3ds_gyro_aim;

            titles[5] = g_3ds_cstick_inv_x ? "Cam X: Inverted" : "Cam X: Normal";
            subs[5]   = "C-Stick & Touch Swipe";
            on_flags[5] = g_3ds_cstick_inv_x;

            titles[6] = g_3ds_fast_text ? "Dialogue: Fast" : "Dialogue: Normal";
            subs[6]   = "Instant Non-Voiced Text";
            on_flags[6] = g_3ds_fast_text;
        }

        for (int i = 0; i < 7; i++) {
            const UiRect *rc = &kSetBtns[SB_ITEM0 + i];
            int on = on_flags[i];
            draw_bevel_panel((float)rc->x, (float)rc->y, (float)rc->w, (float)rc->h,
                             on ? (dark ? 28 : 24) : (dark ? 20 : 24),
                             on ? (dark ? 58 : 94) : (dark ? 24 : 46),
                             on ? (dark ? 96 : 168): (dark ? 36 : 90),
                             on ? 14 : 12, on ? (dark ? 34 : 54) : (dark ? 16 : 26), on ? (dark ? 60 : 106) : (dark ? 26 : 56),
                             on ? 110 : 82, on ? 228 : 142, on ? 255 : 196,
                             g_pressed_btn == (SB_ITEM0 + i));
            draw_text_centered((float)(rc->x + rc->w / 2), (float)(rc->y + 4), 0.42f, titles[i], 242, 250, 255);
            draw_text_centered((float)(rc->x + rc->w / 2), (float)(rc->y + 18), 0.36f, subs[i],
                               on ? 142 : 168, on ? 246 : 196, on ? 208 : 230);
        }
        draw_bottom_alert_or_hint(dsp_ready, "Settings save automatically to SD card");
        if (g_3ds_ui_theme == 2) draw_rect(0, 0, 320, 240, 0, 0, 0, 140);
    } else if (mode != 2) {
        /* Clean Nintendo-Native Title Screen or Cutscene Bottom Screen */
        draw_grad(0, 0, 320, 240, dark ? 10 : 10, dark ? 14 : 24, dark ? 22 : 58, dark ? 5 : 6, dark ? 7 : 13, dark ? 12 : 34);
        for (int y = 32; y < 220; y += 20) draw_rect(0, (float)y, 320, 1, dark ? 22 : 18, dark ? 28 : 44, dark ? 44 : 92, 65);
        draw_grad(0, 0, 320, 30, dark ? 20 : 22, dark ? 26 : 68, dark ? 42 : 152, dark ? 10 : 12, dark ? 14 : 36, dark ? 24 : 88);
        draw_rect(0, 29, 320, 2, 92, 214, 255, 255);

        /* Refractor emblem badge */
        draw_rect(10, 6, 18, 18, 18, 96, 224, 255);
        draw_rect(12, 8, 14, 14, 72, 188, 255, 255);
        draw_rect(16, 11, 6, 8, 255, 220, 88, 255);
        draw_text(34, 6, 0.50f, mode == 0 ? "RockMan 3DS" : stage_display_name(Game_work.stage_no), 240, 250, 255);
        if (g_3ds_show_fps) {
            char fpsb[20];
            snprintf(fpsb, sizeof(fpsb), "%d.%d FPS", g_3ds_fps_x10 / 10, g_3ds_fps_x10 % 10);
            draw_text(248, 8, 0.42f, fpsb, 142, 234, 255);
        }

        if (mode >= 3) {
            draw_bevel_panel(24, 46, 272, 62, 14, 30, 68, 9, 18, 44, 78, 178, 245, 0);
            draw_text_centered(160, 56, 0.48f, mode == 4 ? "Dialogue" : "Menu", 142, 232, 255);
            draw_text_centered(160, 78, 0.42f, "Use the controls on the top screen", 240, 248, 255);
        } else if (mode == 0) {
            draw_bevel_panel(24, 48, 272, 102, 16, 36, 82, 10, 22, 52, 86, 192, 252, 0);
            draw_text_centered(160, 62, 0.58f, "Mega Man Legends", 255, 236, 140);
            draw_text_centered(160, 86, 0.44f, "Flutter Tactical Link · Nintendo 3DS", 150, 228, 255);
            draw_rect(54, 108, 212, 1, 64, 142, 214, 180);
            draw_text_centered(160, 118, 0.42f, "Press START on the Title Screen to Begin", 230, 244, 255);
        } else {
            draw_bevel_panel(24, 46, 272, 62, 14, 30, 68, 9, 18, 44, 78, 178, 245, 0);
            draw_text_centered(160, 56, 0.48f, "Transmission in Progress", 142, 232, 255);
            draw_text_centered(160, 78, 0.42f, stage_display_name(Game_work.stage_no), 240, 248, 255);
            draw_bevel_panel(60, 120, 200, 34, 32, 74, 142, 18, 42, 86, 118, 214, 255, g_pressed_btn == TB_SKIP);
            draw_text_centered(160, 129, 0.46f, "Skip Cutscene  (START)", 255, 246, 205);
        }

        draw_bevel_panel(46, 166, 110, 34, 24, 78, 144, 14, 44, 88, 110, 218, 255, g_pressed_btn == TB_OPT);
        draw_text_centered(101, 175, 0.46f, "Options", 255, 244, 188);

        draw_bevel_panel(164, 166, 110, 34, 24, 56, 112, 14, 32, 70, 96, 196, 255, g_pressed_btn == TB_DIM);
        draw_text_centered(219, 175, 0.46f, g_3ds_ui_theme == 0 ? "Dim Screen" : (g_3ds_ui_theme == 1 ? "Theme: Dark" : "Theme: Dim"), 215, 242, 255);

        draw_bottom_alert_or_hint(dsp_ready, g_3ds_60fps ? "Adaptive 60 FPS enabled" : "Native 3DS Edition");
        if (g_3ds_ui_theme == 2) draw_rect(0, 0, 320, 240, 0, 0, 0, 145);
    } else {
        /* Active Gameplay — Clean Capcom In-World Touch HUD */
        draw_grad(0, 0, 320, 240, dark ? 10 : 10, dark ? 14 : 24, dark ? 22 : 56, dark ? 5 : 6, dark ? 7 : 13, dark ? 12 : 34);
        for (int y = 32; y < 220; y += 18) draw_rect(0, (float)y, 320, 1, dark ? 22 : 18, dark ? 28 : 42, dark ? 42 : 88, 70);

        /* 1. Clean Top Header */
        draw_grad(0, 0, 320, 32, dark ? 20 : 22, dark ? 26 : 68, dark ? 42 : 150, dark ? 10 : 12, dark ? 14 : 36, dark ? 24 : 86);
        draw_rect(0, 31, 320, 2, 88, 212, 255, 255);
        draw_rect(10, 7, 18, 18, 18, 96, 224, 255);
        draw_rect(12, 9, 14, 14, 72, 188, 255, 255);
        draw_rect(16, 12, 6, 8, 255, 220, 88, 255);

        draw_text(34, 7, 0.50f, stage_display_name(Game_work.stage_no), 240, 250, 255);
        if (g_3ds_show_fps) {
            char fpsb[20];
            snprintf(fpsb, sizeof(fpsb), "%d.%d", g_3ds_fps_x10 / 10, g_3ds_fps_x10 % 10);
            draw_text(172, 8, 0.42f, fpsb, 134, 244, 198);
        }

        draw_bevel_panel(212, 6, 58, 20, 24, 78, 142, 14, 44, 88, 112, 220, 255, g_pressed_btn == GB_OPT);
        draw_text_centered(241, 9, 0.42f, "Options", 255, 242, 180);

        draw_bevel_panel(274, 6, 38, 20, 22, 54, 106, 12, 30, 66, 96, 200, 255, g_pressed_btn == GB_DIM);
        draw_text_centered(293, 9, 0.40f, g_3ds_ui_theme == 0 ? "Dim" : (g_3ds_ui_theme == 1 ? "Dark" : "Low"), 196, 238, 255);

        /* 2. In-World Status Card (Segmented Life Bar + Equipped Weapon + Zenny + Canteen) */
        draw_bevel_panel(10, 38, 300, 68, 14, 32, 72, 9, 19, 46, 80, 184, 248, 0);

        int life = life_s, lmax = lmax_s;
        if (life < 0) life = 0;
        if (life > lmax) life = lmax;

        draw_text(20, 46, 0.46f, "LIFE", 255, 218, 96);
        float bx = 56.0f, by = 47.0f, bw = 186.0f, bh = 14.0f;
        draw_rect(bx - 2, by - 2, bw + 4, bh + 4, 4, 8, 18, 255);
        draw_rect(bx, by, bw, bh, 22, 32, 56, 255);
        int segs = lmax >> 4;
        if (segs < 5) segs = 5;
        if (segs > 20) segs = 20;
        float sw = (bw - (float)(segs - 1)) / (float)segs;
        int full_segs = life >> 4;
        for (int s = 0; s < segs; s++) {
            float sx = bx + (float)s * (sw + 1.0f);
            if (s < full_segs) {
                if (pulse_s) draw_grad(sx, by + 1, sw, bh - 2, 255, 90, 70, 200, 30, 20);
                else         draw_grad(sx, by + 1, sw, bh - 2, 255, 226, 98, 240, 132, 34);
            } else {
                draw_rect(sx, by + 1, sw, bh - 2, 16, 26, 48, 255);
            }
        }
        char hp_txt[20];
        snprintf(hp_txt, sizeof(hp_txt), "%d/%d", life, lmax);
        draw_text(250, 46, 0.44f, hp_txt, 255, 236, 172);

        draw_rect(18, 70, 284, 1, 48, 104, 176, 200);

        /* Tap-to-Swap Special Weapon + Zenny + Canteen */
        int arm_ok = (Player_work[0].tbl_sel != 0 && Player_work[0].unk44E > 0);
        if (arm_ok) {
            draw_bevel_panel(16, 75, 184, 24, 22, 68, 126, 13, 38, 78, 98, 220, 255, g_pressed_btn == GB_SWAP_ARM);
        }
        char arm_txt[36];
        snprintf(arm_txt, sizeof(arm_txt), "%s", weapon_display_name(Player_work[0].weapon_right_no));
        draw_text(22, 79, 0.44f, arm_txt, arm_ok ? 154 : 232, arm_ok ? 255 : 246, 255);
        if (arm_ok) {
            draw_text(164, 81, 0.36f, "Swap", 255, 234, 138);
        }

        char z_txt[28];
        snprintf(z_txt, sizeof(z_txt), "%ld Z", (long)Game_work.money);
        draw_text(210, 75, 0.44f, z_txt, 255, 218, 78);

        char c_txt[24];
        snprintf(c_txt, sizeof(c_txt), "Canteen: %u", (unsigned)Game_work.unk07C);
        draw_text(210, 89, 0.36f, c_txt, 152, 202, 238);

        /* 3. Primary In-World Capcom Touch Buttons */
        int data_ok = psx_can_save_now();
        if (data_ok) {
            draw_bevel_panel(10, 114, 146, 44, 166, 112, 22, 102, 62, 12, 255, 220, 102, g_pressed_btn == GB_DATA);
            draw_rect(17, 126, 5, 20, 255, 238, 120, 255);
            draw_text_centered(87, 121, 0.48f, g_save_flash_frames ? "Calling Data..." : "Call Data", 255, 250, 220);
            draw_text_centered(87, 138, 0.36f, "Save Anywhere", 255, 226, 152);
        } else {
            draw_bevel_panel(10, 114, 146, 44, 30, 40, 62, 18, 24, 40, 82, 100, 132, 0);
            draw_rect(17, 126, 5, 20, 84, 98, 126, 255);
            draw_text_centered(87, 121, 0.48f, "Call Data", 142, 156, 182);
            draw_text_centered(87, 138, 0.36f, "Unavailable", 112, 126, 150);
        }

        draw_bevel_panel(164, 114, 146, 44, 20, 98, 144, 12, 56, 90, 98, 230, 255, g_pressed_btn == GB_MAP);
        draw_rect(171, 126, 5, 20, 100, 246, 255, 255);
        draw_text_centered(241, 121, 0.48f, "Area Map", 238, 252, 255);
        draw_text_centered(241, 138, 0.36f, "SELECT", 156, 234, 255);

        /* Row 2: Status Menu | L2 Look | R2 Lock-On */
        draw_bevel_panel(10, 166, 96, 44, 32, 68, 134, 18, 40, 86, 120, 206, 255, g_pressed_btn == GB_MENU);
        draw_text_centered(58, 174, 0.46f, "Menu", 255, 246, 210);
        draw_text_centered(58, 191, 0.36f, "Items / Equip", 174, 222, 255);

        draw_bevel_panel(112, 166, 96, 44, 24, 58, 116, 14, 34, 74, 100, 186, 246, g_pressed_btn == GB_L2);
        draw_text_centered(160, 174, 0.46f, "L2 Look", 236, 248, 255);
        draw_text_centered(160, 191, 0.36f, "First-Person", 152, 212, 255);

        if (g_3ds_lockon_latched) {
            draw_bevel_panel(214, 166, 96, 44, 24, 122, 98, 14, 74, 60, 98, 252, 188, g_pressed_btn == GB_R2);
            draw_text_centered(262, 174, 0.46f, "Lock-On", 242, 255, 246);
            draw_text_centered(262, 191, 0.36f, "Active", 140, 255, 196);
        } else {
            draw_bevel_panel(214, 166, 96, 44, 24, 58, 116, 14, 34, 74, 100, 186, 246, g_pressed_btn == GB_R2);
            draw_text_centered(262, 174, 0.46f, "Lock-On", 236, 248, 255);
            draw_text_centered(262, 191, 0.36f, g_3ds_lockon_toggle ? "Tap R2" : "Hold R2", 152, 212, 255);
        }

        draw_bottom_alert_or_hint(dsp_ready, "Drag touch screen to orbit camera  ·  L+R to center");
        if (g_3ds_ui_theme == 2) draw_rect(0, 0, 320, 240, 0, 0, 0, 145);
    }

    if (g_bot_verts > 0) {
        GSPGPU_FlushDataCache(g_bot_vbo, g_bot_verts * sizeof(BotVert));
    }

    C3D_RenderTargetClear(target, C3D_CLEAR_COLOR, 0x060D20FFu, 0);
    C3D_FrameDrawOn(target);
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    C3D_CullFace(GPU_CULL_NONE);
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ZERO);

    C3D_BindProgram(g_bot_prog);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_bot_u_proj, &g_bot_proj);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, g_bot_u_eye, 0.0f, 0.0f, 0.0f, 0.0f);

    C3D_AttrInfo *ai = C3D_GetAttrInfo();
    AttrInfo_Init(ai);
    AttrInfo_AddLoader(ai, 0, GPU_FLOAT, 2);
    AttrInfo_AddLoader(ai, 1, GPU_FLOAT, 2);
    AttrInfo_AddLoader(ai, 2, GPU_UNSIGNED_BYTE, 4);
    AttrInfo_AddLoader(ai, 3, GPU_FLOAT, 1);

    C3D_BufInfo *bi = C3D_GetBufInfo();
    BufInfo_Init(bi);
    BufInfo_Add(bi, g_bot_vbo, sizeof(BotVert), 4, 0x3210);

    int last_mode = -999;
    for (uint32_t i = 0; i < g_bot_span_count; i++) {
        int tm = g_bot_spans[i].tex_mode;
        if (tm != last_mode) {
            C3D_TexEnv *env = C3D_GetTexEnv(0);
            C3D_TexEnvInit(env);
            if (tm >= 0 && tm < g_sysfont_num_sheets) {
                C3D_TexBind(0, &g_sysfont_sheets[tm]);
                /* Native 3DS BCFNT A4 sheet: color from vertex, smooth antialiased alpha from texture * vertex */
                C3D_TexEnvSrc(env, C3D_RGB, GPU_PRIMARY_COLOR, 0, 0);
                C3D_TexEnvFunc(env, C3D_RGB, GPU_REPLACE);
                C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, GPU_PRIMARY_COLOR, 0);
                C3D_TexEnvFunc(env, C3D_Alpha, GPU_MODULATE);
                C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                C3D_AlphaTest(true, GPU_GREATER, 4);
            } else if (tm == -2 && g_fallback_font_ready) {
                C3D_TexBind(0, &g_font_tex);
                C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, 0);
                C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
                C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                C3D_AlphaTest(true, GPU_GREATER, 0);
            } else {
                C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
                C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
                C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                C3D_AlphaTest(false, GPU_ALWAYS, 0);
            }
            last_mode = tm;
        }
        C3D_DrawArrays(GPU_TRIANGLES, (int)g_bot_spans[i].first, (int)g_bot_spans[i].count);
    }
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
}
