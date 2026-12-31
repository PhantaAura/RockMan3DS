/* Native 320x240 touch interface. */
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

int g_3ds_data_save_req  = 0;
int g_3ds_swap_arm_req   = 0;
int g_3ds_touch_cam_dx   = 0;
int g_3ds_touch_cam_dy   = 0;

int g_ui_center, g_3ds_eight_way;
static int notify_updates;
static int bottom_gauges=1, bottom_motion=1;

static const char *kSettingsPath = "sdmc:/3ds/RockMan3DS/settings.cfg";

static const char *kSettingsBackup = "sdmc:/3ds/RockMan3DS/settings.cfg.bak";
static const struct { const char *key; int *value; int max; } options[] = {
    {"widescreen", &g_3ds_widescreen, 1},
    {"eight_way", &g_3ds_eight_way, 1},
    {"notify_updates", &notify_updates, 1},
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
    {"bottom_gauges", &bottom_gauges, 1},
    {"bottom_motion", &bottom_motion, 1},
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

static void bot_emit_quad_raw(float,float,float,float,float,float,float,float,
    uint8_t,uint8_t,uint8_t,uint8_t,uint8_t,uint8_t,uint8_t,uint8_t,int);
#include "ui_assets.h"
#include "ui_services.h"
#include "ui_report.h"

#include "ui_language.h"
bool psx_botui_init(shaderProgram_s *prog, int u_proj, int u_eye) {
    ui_read_language("sdmc:/3ds/RockMan3DS/language/ui.tsv");
    if(ui_count)psx_logf("UI language loaded: %u labels",ui_count);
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
    art_init();
    if(R_SUCCEEDED(cfguInit())) {CFGU_GetSystemModel(&model_id);cfguExit();}
    check_updates();
    lcd_ready = R_SUCCEEDED(gspLcdInit());
    psx_botui_invalidate();
    g_bot_ready = 1;
    return true;
}

void psx_botui_shutdown(void) {
    if (!g_bot_ready) return;
    psx_ui_cancel_update();
    finish_report(true);
    finish_update(true);
    art_exit();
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
                fontCalcGlyphPos(&gp, NULL, idx, GLYPH_POS_CALC_VTXCOORD, scale, scale*1.17f);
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
                /* Trim excess side bearings on the wide shared font. */
                float ink=gp.vtxcoord.right-gp.vtxcoord.left;
                float advance=gp.xAdvance*(scale<.95f?.86f:1.f);
                if(cp!=32 && advance>ink+5*scale) advance=ink+5*scale;
                cx+=advance;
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

static void draw_text(float x,float y,float scale,const char *s,uint8_t r,uint8_t g,uint8_t b){
    draw_text_raw(x,y,scale,s,r,g,b,255);
}

#include "ui_finds.h"
#include "code_8003AC24.h"
static const char *stage_display_name(uint8_t stage){
    static char name[48];
    if(!stage)return "Tutorial Ruins";
    if(stage<31 && find_text(name,D_8008CE94[stage],13) && strncmp(name,"STAGE",5))return name;
    snprintf(name,sizeof(name),"Stage %02X",stage);
    return name;
}
static FindIndex finds;
static int finds_dirty=1;
static FindCount progress;
static Checklist overall;
void psx_ui_index_finds(int stage,const uint8_t *data,uint32_t size){
    index_finds(&finds,stage,data,size);
    finds_dirty=1;
    psx_botui_invalidate();
}
#include "ui_touch.h"
static int energy_slot(const PL_WORK *pl){
    int sw=pl->weapon_right_no>1?pl->weapon_right_no:pl->tbl_sel;
    if(sw<2 || sw>13 || !checked_flag(Sce_flag,0x4c0+sw))return 0;
    int level=pl->rec[sw].idx[1];
    uintptr_t addr=(uintptr_t)D_80089EAC[sw],base=(uintptr_t)g_psx_ram;
    if(level<0 || level>max_levels[sw-2][1] || (addr&1) || addr<base ||
       addr-base>sizeof(g_psx_ram)-(level+1)*sizeof(TBL_ROW))return 0;
    return sw;
}
#include "ui_draw.h"

void psx_botui_draw(C3D_RenderTarget *target, float slider_3d, uint32_t frame_count) {
    (void)slider_3d;
    if (!g_bot_ready || !target) return;
    finish_report(false);
    finish_update(false);
    if(tab!=MAP && map_asset<0)map_asset=-1;
    int off=g_3ds_ui_theme==3 && !psx_ui_modal();
    bottom_power(off);
    int notice=psx_mc_take_notice();
    if(notice){save_status=notice;notice_frames=150;}
    if(notice_frames && !--notice_frames)save_status=0;
    int mode=current_ui_mode();
    PL_WORK *pl=Player_work;
    int w=pl->weapon_right_no;
    /* The area index is rebuilt after overlay loads, even on same-room reloads. */
    static uint8_t pickups[16];
    static int stage=-1,area=-1;
    if(finds_dirty || stage!=Game_work.stage_no || area!=Game_work.area_no ||
       memcmp(pickups,Sce_flag+0x400/8,sizeof pickups)){
        stage=Game_work.stage_no;
        area=Game_work.area_no;
        memcpy(pickups,Sce_flag+0x400/8,sizeof pickups);
        progress=count_finds(&finds,stage,area,Sce_flag);
        finds_dirty=0;
        psx_botui_invalidate();
    }
    int sw=bottom_gauges?energy_slot(pl):0;
    ProgressState state={.life_max=pl->life_max,.capacity=Game_work.unk07D};
    if(mode==PLAY){
        /* Same four buildings and two damage counters as func_8010EB68.
         * Check the actual condition, not the transient donation menu. */
        state.restored=!Game_work.unk062[4] && !Game_work.unk062[5] &&
            func_8003B2D4(6,0x205)==3 && func_8003B2D4(6,0xfc)==3 &&
            func_8003B2D4(6,0x120)==3 && func_8003B2D4(5,0x26)==3;
        for(int w=0;w<12;w++){
            memcpy(state.levels[w],pl->rec[w+2].idx,4);
            state.levels[w][4]=pl->rec[w+2].sp_perform;
        }
        /* Checklist flags are all below the temporary stage flags at 0x600. */
        static uint8_t saved_flags[0x600/8];
        static ProgressState saved_state;
        if(!overall.limit || memcmp(saved_flags,Sce_flag,sizeof saved_flags) ||
           memcmp(&saved_state,&state,sizeof state)){
            memcpy(saved_flags,Sce_flag,sizeof saved_flags);
            saved_state=state;
            Checklist result=global_count(saved_flags,&state);
            if(memcmp(result.done,overall.done,sizeof(result.done)))psx_botui_invalidate();
            overall=result;
        }
    }
    int key[]={world_view,overall.limit,overall.total,bottom_gauges?pl->life:0,pl->life_max,sw,sw?pl->rec[sw].val:0,sw?pl->rec[sw].idx[1]:0,find_open,find_room,find_page,progress.found,progress.total,progress.left,mode,tab,page,pressed,map_page,touch_look,export_result,save_status,progress.items,progress.item_total,progress.room_total,
        Game_work.stage_no,Game_work.area_no,Game_work.sce_no,Game_work.money,Game_work.unk07C,
        w,pl->tbl_sel,pl->unk44E,
        g_3ds_lockon_latched,psx_can_save_now(),g_3ds_show_fps?g_3ds_fps_x10:0,
        mode==INVENTORY?Sub_screen_work.routine_0:0,tab==MAP?pl->pos.vx>>9:0,
        tab==MAP?pl->pos.vz>>9:0,tab==MAP?pl->ang.vy>>5:0,tab==MAP?D_80098004:0,
        page==LOG_VIEW?g_log_head:0,tab==REPORT?(int)(frame_count/60):0,
        checking,confirm_download,update_result,latest.revision,off};
    static int last[sizeof(key)/sizeof(key[0])];
    static int prefs[OPTION_COUNT];
    for(unsigned i=0;i<OPTION_COUNT;i++)if(prefs[i]!=*options[i].value){
        prefs[i]=*options[i].value;psx_botui_invalidate();
    }
    if(memcmp(last,key,sizeof(key))){memcpy(last,key,sizeof(key));psx_botui_invalidate();}
    /* Sub_screen_back_ground_set scrolls a 64px tile down and right
     * using System_timer. The bottom draw runs only on simulation ticks.
     * Keep the foreground spans intact when only the pattern moves. */
    static uint32_t first_tile,end_tile;
    static int previous_phase;
    int phase=bottom_motion && !off ? (g_3ds_is_n3ds ? (g_psx_scratchpad[2]&63) : (g_psx_scratchpad[2]&62)) : 0;
    if(g_bot_force_redraw>0){
        --g_bot_force_redraw;
        g_bot_verts=g_bot_span_count=0;
        first_tile=end_tile=0;
        if(!off){
            box(0,0,320,240,INDIGO);
            first_tile=g_bot_verts;
            for(int y=phase-64;y<256+phase;y+=64)
                for(int x=phase-64;x<320+phase;x+=64)
                    sprite(GAUGE,x,y,64,64,192,136,64,64);
            end_tile=g_bot_verts;
            if(g_3ds_ui_theme==1)draw_rect(0,0,320,240,6,13,32,207);
            else draw_rect(0,0,320,240,23,36,79,139);
            rail();content(mode);
            if(!psx_ui_modal() && save_status){
                const char *messages[]={"","Backup save loaded","Save could not be read","Save write failed"};
                box(65,4,250,24,NAVY);label(68,6,243,.45f,messages[save_status],GOLD,1);
            }
            if(g_3ds_ui_theme==2 && !psx_ui_modal())draw_rect(0,0,320,240,0,0,0,135);
        }
        if(g_bot_verts)GSPGPU_FlushDataCache(g_bot_vbo,g_bot_verts*sizeof(BotVert));
    }else{
        if(phase==previous_phase || first_tile==end_tile)return;
        int delta=phase-previous_phase;
        for(uint32_t i=first_tile;i<end_tile;i++){
            g_bot_vbo[i].x+=delta;
            g_bot_vbo[i].y+=delta;
        }
        GSPGPU_FlushDataCache(g_bot_vbo+first_tile,(end_tile-first_tile)*sizeof(BotVert));
    }
    previous_phase=phase;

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
            } else if(tm<=-3 && tm>=-3-ART_COUNT+1){
                C3D_TexBind(0,art+(-3-tm));
                C3D_TexEnvSrc(env,C3D_Both,GPU_TEXTURE0,0,0);
                C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
                C3D_AlphaTest(true,GPU_GREATER,0);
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
