/* Mega Man Legends 3DS — Hardware PICA200 Bottom-Screen UI ("Flutter Tactical Link").
 *
 * Renders at full 320x240 native resolution via citro3d on the 3DS bottom screen:
 *   - Authentic Capcom Mega Man Legends deep-cobalt metallic panel & bevelled tech buttons
 *   - Live segmented Mega Man Life Gauge (Player_work[0].life / life_max + Canteen cells)
 *   - Live Special Weapon badge, Zenny counter, Stage/Location name, FPS & 3D depth indicator
 *   - Interactive touch buttons: CALL DATA (Save Anywhere, no remote heal), AREA MAP,
 *     16:9 WIDE / 4:3 toggle, 8-WAY 3D / PS1 TANK controls toggle, L2/R2/MENU/3D, and LOG
 */
#include "psx_botui.h"
#include "psx_mem.h"
#include "game.h"
#include "player.h"
#include "scene.h"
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
int g_3ds_shoulder_mode  = 0; /* 0=L/R Turn, 1=L/R Strafe */
int g_3ds_cstick_inv_x   = 0;
int g_3ds_gyro_aim       = 0;
int g_3ds_show_log       = 0;
int g_3ds_data_save_req  = 0;
int g_3ds_swap_arm_req   = 0;
int g_3ds_touch_cam_dx   = 0;
int g_3ds_touch_cam_dy   = 0;
static int g_show_settings = 0;

static const char *kSettingsPath = "sdmc:/3ds/RockMan3DS/settings.cfg";

void psx_settings_load(void) {
    FILE *f = fopen(kSettingsPath, "r");
    if (!f) return;
    char key[32];
    int val = 0;
    while (fscanf(f, "%31[^=]=%d\n", key, &val) == 2) {
        if (strcmp(key, "widescreen") == 0) g_3ds_widescreen = val ? 1 : 0;
        else if (strcmp(key, "stereo") == 0) g_3ds_stereo_enabled = val ? 1 : 0;
        else if (strcmp(key, "modern_move") == 0) g_3ds_modern_move = val ? 1 : 0;
        else if (strcmp(key, "fast_text") == 0) g_3ds_fast_text = val ? 1 : 0;
        else if (strcmp(key, "lockon_toggle") == 0) g_3ds_lockon_toggle = val ? 1 : 0;
        else if (strcmp(key, "smooth_tex") == 0) g_3ds_smooth_tex = val ? 1 : 0;
        else if (strcmp(key, "ui_theme") == 0) g_3ds_ui_theme = (val >= 0 && val <= 3) ? val : 0;
        else if (strcmp(key, "btn_preset") == 0) g_3ds_btn_preset = (val >= 0 && val <= 2) ? val : 0;
        else if (strcmp(key, "shoulder_mode") == 0) g_3ds_shoulder_mode = val ? 1 : 0;
        else if (strcmp(key, "cstick_inv_x") == 0) g_3ds_cstick_inv_x = val ? 1 : 0;
        else if (strcmp(key, "gyro_aim") == 0) g_3ds_gyro_aim = val ? 1 : 0;
    }
    fclose(f);
    psx_logf("Loaded settings: wide=%d 3d=%d move=%d txt=%d lck=%d tex=%d thm=%d btn=%d sh=%d gyro=%d",
             g_3ds_widescreen, g_3ds_stereo_enabled, g_3ds_modern_move,
             g_3ds_fast_text, g_3ds_lockon_toggle, g_3ds_smooth_tex,
             g_3ds_ui_theme, g_3ds_btn_preset, g_3ds_shoulder_mode, g_3ds_gyro_aim);
}

void psx_settings_save(void) {
    FILE *f = fopen(kSettingsPath, "w");
    if (!f) return;
    fprintf(f, "widescreen=%d\n", g_3ds_widescreen);
    fprintf(f, "stereo=%d\n", g_3ds_stereo_enabled);
    fprintf(f, "modern_move=%d\n", g_3ds_modern_move);
    fprintf(f, "fast_text=%d\n", g_3ds_fast_text);
    fprintf(f, "lockon_toggle=%d\n", g_3ds_lockon_toggle);
    fprintf(f, "smooth_tex=%d\n", g_3ds_smooth_tex);
    fprintf(f, "ui_theme=%d\n", g_3ds_ui_theme);
    fprintf(f, "btn_preset=%d\n", g_3ds_btn_preset);
    fprintf(f, "shoulder_mode=%d\n", g_3ds_shoulder_mode);
    fprintf(f, "cstick_inv_x=%d\n", g_3ds_cstick_inv_x);
    fprintf(f, "gyro_aim=%d\n", g_3ds_gyro_aim);
    fclose(f);
}

/* Ring buffer for optional bottom-screen debug log overlay */
#define LOG_RING_LINES 24
#define LOG_LINE_LEN   42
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

#define BOT_MAX_VERTS 16384
static BotVert *g_bot_vbo = NULL;
static uint32_t g_bot_verts = 0;

/* Separate untextured & font-textured vertex spans */
typedef struct {
    uint32_t first;
    uint32_t count;
    int textured;
} BotSpan;

#define BOT_MAX_SPANS 64
static BotSpan g_bot_spans[BOT_MAX_SPANS];
static uint32_t g_bot_span_count = 0;

static shaderProgram_s *g_bot_prog = NULL;
static int g_bot_u_proj = -1;
static int g_bot_u_eye  = -1;
static C3D_Mtx g_bot_proj;
static C3D_Tex g_font_tex;
static int g_bot_ready = 0;

/* Touch feedback state */
static int g_pressed_btn = -1;
static int g_save_flash_frames = 0;
static int g_bot_force_redraw = 2;

void psx_botui_invalidate(void) {
    g_bot_force_redraw = 2;
}

/* Compact crisp 5x7 uppercase + digit + symbol pixel font (ASCII 32..95, mirrored for lowercase) */
static const uint8_t kFont5x7[64][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* ' ' 32 */
    {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, /* '!' 33 */
    {0x0A,0x0A,0x0A,0x00,0x00,0x00,0x00}, /* '"' 34 */
    {0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00}, /* '#' 35 */
    {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, /* '$' 36 */
    {0x19,0x19,0x02,0x04,0x08,0x13,0x13}, /* '%' 37 */
    {0x08,0x14,0x14,0x08,0x15,0x12,0x0D}, /* '&' 38 */
    {0x04,0x04,0x08,0x00,0x00,0x00,0x00}, /* ''' 39 */
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, /* '(' 40 */
    {0x08,0x04,0x02,0x02,0x02,0x04,0x08}, /* ')' 41 */
    {0x04,0x15,0x0E,0x1F,0x0E,0x15,0x04}, /* '*' 42 */
    {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}, /* '+' 43 */
    {0x00,0x00,0x00,0x00,0x04,0x04,0x08}, /* ',' 44 */
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, /* '-' 45 */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, /* '.' 46 */
    {0x01,0x01,0x02,0x04,0x08,0x10,0x10}, /* '/' 47 */
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* '0' 48 */
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* '1' 49 */
    {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, /* '2' 50 */
    {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}, /* '3' 51 */
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* '4' 52 */
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* '5' 53 */
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, /* '6' 54 */
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* '7' 55 */
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* '8' 56 */
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, /* '9' 57 */
    {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, /* ':' 58 */
    {0x00,0x04,0x04,0x00,0x04,0x04,0x08}, /* ';' 59 */
    {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, /* '<' 60 */
    {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}, /* '=' 61 */
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, /* '>' 62 */
    {0x0E,0x11,0x01,0x02,0x04,0x00,0x04}, /* '?' 63 */
    {0x0E,0x11,0x17,0x15,0x17,0x10,0x0E}, /* '@' 64 */
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, /* 'A' 65 */
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, /* 'B' 66 */
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* 'C' 67 */
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, /* 'D' 68 */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* 'E' 69 */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, /* 'F' 70 */
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, /* 'G' 71 */
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, /* 'H' 72 */
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, /* 'I' 73 */
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, /* 'J' 74 */
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, /* 'K' 75 */
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, /* 'L' 76 */
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* 'M' 77 */
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, /* 'N' 78 */
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* 'O' 79 */
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* 'P' 80 */
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, /* 'Q' 81 */
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, /* 'R' 82 */
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, /* 'S' 83 */
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, /* 'T' 84 */
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, /* 'U' 85 */
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, /* 'V' 86 */
    {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, /* 'W' 87 */
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* 'X' 88 */
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, /* 'Y' 89 */
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, /* 'Z' 90 */
    {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}, /* '[' 91 */
    {0x10,0x10,0x08,0x04,0x02,0x01,0x01}, /* '\' 92 */
    {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}, /* ']' 93 */
    {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, /* '^' 94 */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}, /* '_' 95 */
};

static uint8_t morton8(int x, int y) {
    uint8_t m = 0;
    for (int b = 0; b < 3; b++) {
        m |= (uint8_t)(((x >> b) & 1) << (b * 2));
        m |= (uint8_t)(((y >> b) & 1) << (b * 2 + 1));
    }
    return m;
}

static bool build_font_texture(void) {
    /* 128x64 texture = 16x8 grid of 8x8 glyph cells (64 glyphs in top 4 rows) */
    if (!C3D_TexInit(&g_font_tex, 128, 64, GPU_RGBA8) || !g_font_tex.data) {
        psx_logf("ERR: bottom-screen font C3D_TexInit failed (linearFree=%u KB)",
                 (unsigned)(linearSpaceFree() / 1024u));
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
    return true;
}

void psx_botui_init(shaderProgram_s *prog, int u_proj, int u_eye) {
    psx_settings_load();
    g_bot_prog = prog;
    g_bot_u_proj = u_proj;
    g_bot_u_eye = u_eye;
    Mtx_OrthoTilt(&g_bot_proj, 0.0f, 320.0f, 240.0f, 0.0f, -1.0f, 1.0f, true);
    g_bot_vbo = (BotVert *)linearAlloc(BOT_MAX_VERTS * sizeof(BotVert));
    if (!g_bot_vbo) {
        psx_logf("ERR: bottom-screen VBO linearAlloc failed (linearFree=%u KB)",
                 (unsigned)(linearSpaceFree() / 1024u));
        return;
    }
    if (!build_font_texture()) {
        linearFree(g_bot_vbo);
        g_bot_vbo = NULL;
        return;
    }
    g_bot_ready = 1;
}

void psx_botui_shutdown(void) {
    if (!g_bot_ready) return;
    C3D_TexDelete(&g_font_tex);
    if (g_bot_vbo) { linearFree(g_bot_vbo); g_bot_vbo = NULL; }
    g_bot_ready = 0;
}

/* --- Geometry helpers --- */
static void bot_emit_quad(float x0, float y0, float x1, float y1,
                          float u0, float v0, float u1, float v1,
                          uint8_t r0, uint8_t g0, uint8_t b0, uint8_t a0,
                          uint8_t r1, uint8_t g1, uint8_t b1, uint8_t a1,
                          int textured) {
    if (!g_bot_vbo || g_bot_verts + 6 > BOT_MAX_VERTS) return;
    if (g_bot_span_count == 0 || g_bot_spans[g_bot_span_count - 1].textured != textured) {
        if (g_bot_span_count >= BOT_MAX_SPANS) return;
        g_bot_spans[g_bot_span_count].first = g_bot_verts;
        g_bot_spans[g_bot_span_count].count = 0;
        g_bot_spans[g_bot_span_count].textured = textured;
        g_bot_span_count++;
    }
    float tv0 = 1.0f - v0;
    float tv1 = 1.0f - v1;
    BotVert tl = { x0, y0, u0, tv0, r0, g0, b0, a0, 0.0f };
    BotVert tr = { x1, y0, u1, tv0, r0, g0, b0, a0, 0.0f };
    BotVert bl = { x0, y1, u0, tv1, r1, g1, b1, a1, 0.0f };
    BotVert br = { x1, y1, u1, tv1, r1, g1, b1, a1, 0.0f };
    g_bot_vbo[g_bot_verts++] = tl;
    g_bot_vbo[g_bot_verts++] = tr;
    g_bot_vbo[g_bot_verts++] = bl;
    g_bot_vbo[g_bot_verts++] = tr;
    g_bot_vbo[g_bot_verts++] = br;
    g_bot_vbo[g_bot_verts++] = bl;
    g_bot_spans[g_bot_span_count - 1].count += 6;
}

static void draw_rect(float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    bot_emit_quad(x, y, x + w, y + h, 0, 0, 0, 0, r, g, b, a, r, g, b, a, 0);
}

static void draw_grad(float x, float y, float w, float h,
                      uint8_t r0, uint8_t g0, uint8_t b0,
                      uint8_t r1, uint8_t g1, uint8_t b1) {
    bot_emit_quad(x, y, x + w, y + h, 0, 0, 0, 0, r0, g0, b0, 255, r1, g1, b1, 255, 0);
}

static void draw_bevel_panel(float x, float y, float w, float h,
                             uint8_t r0, uint8_t g0, uint8_t b0,
                             uint8_t r1, uint8_t g1, uint8_t b1,
                             uint8_t br, uint8_t bg, uint8_t bb, int pressed) {
    /* Outer dark frame */
    draw_rect(x, y, w, h, 5, 10, 22, 255);
    /* Inner gradient body */
    if (pressed) {
        draw_grad(x + 2, y + 2, w - 4, h - 4, r1, g1, b1, r0, g0, b0);
    } else {
        draw_grad(x + 2, y + 2, w - 4, h - 4, r0, g0, b0, r1, g1, b1);
    }
    /* Crisp Capcom metallic bevel edges */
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
    /* Corner tech rivets */
    draw_rect(x + 4, y + 4, 2, 2, hi_r, hi_g, hi_b, 200);
    draw_rect(x + w - 6, y + 4, 2, 2, hi_r, hi_g, hi_b, 200);
}

static void draw_text_raw(float x, float y, float scale, const char *s, uint8_t r, uint8_t g, uint8_t b) {
    float cx = x;
    float cw = 7.0f * scale;
    float ch = 8.0f * scale;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 'a' + 'A');
        if (c < 32 || c > 95) c = '?';
        int idx = (int)(c - 32);
        if (idx > 0) {
            float u0 = (float)((idx & 15) * 8) / 128.0f;
            float v0 = (float)((idx >> 4) * 8) / 64.0f;
            float u1 = u0 + 7.0f / 128.0f;
            float v1 = v0 + 8.0f / 64.0f;
            bot_emit_quad(cx, y, cx + cw, y + ch, u0, v0, u1, v1, r, g, b, 255, r, g, b, 255, 1);
        }
        cx += 6.0f * scale;
    }
}

static void draw_text(float x, float y, float scale, const char *s, uint8_t r, uint8_t g, uint8_t b) {
    draw_text_raw(x + 1.0f, y + 1.0f, scale, s, 4, 8, 18);
    draw_text_raw(x, y, scale, s, r, g, b);
}

static void draw_text_centered(float cx, float y, float scale, const char *s, uint8_t r, uint8_t g, uint8_t b) {
    float w = (float)strlen(s) * 6.0f * scale;
    draw_text(cx - w * 0.5f, y, scale, s, r, g, b);
}

/* Friendly location & special weapon names (spoiler-safe!) */
static const char *stage_display_name(uint8_t st) {
    switch (st) {
        case 0:  return "TUTORIAL RUINS";
        case 1:  return "FLUTTER SKY";
        case 2:  return "APPLE MARKET";
        case 3:  return "KATTELOX TOWN";
        case 4:  return "DOWNTOWN";
        case 5:  return "CITY HALL";
        case 6:  return "CARDON FOREST";
        case 7:  return "DEMO SEQUENCE";
        case 8:  return "FLUTTER CABIN";
        case 9:  return "SUPPORT CAR";
        case 10: return "OLD CITY";
        case 11: return "UPTOWN";
        case 12: return "BOAT HOUSE";
        case 13: return "LAKE JYNNE";
        default: return "KATTELOX SECTOR";
    }
}

static const char *weapon_display_name(int w) {
    switch (w) {
        case 0:  return "MEGA BUSTER";
        case 2:  return "MACHINE BUSTER";
        case 3:  return "POWERED BUSTER";
        case 4:  return "DRILL ARM";
        case 5:  return "GRENADE ARM";
        case 6:  return "SPREAD BUSTER";
        case 7:  return "VACUUM ARM";
        case 8:  return "ACTIVE BUSTER";
        case 9:  return "BLADE ARM";
        case 10: return "GRAND GRENADE";
        case 11: return "SPLASH MINE";
        case 12: return "SHIELD ARM";
        case 13: return "SHINING LASER";
        default: return "SPECIAL WEAPON";
    }
}

/* Button layout rectangles (x, y, w, h) on 320x240 bottom screen */
enum {
    BTN_DATA_SAVE = 0,
    BTN_AREA_MAP  = 1,
    BTN_WIDE      = 2,
    BTN_CTRL      = 3,
    BTN_L2        = 4,
    BTN_R2        = 5,
    BTN_MENU      = 6,
    BTN_3D        = 7,
    BTN_LOG       = 8,
    BTN_SWAP_ARM  = 9,
    BTN_FAST_TXT  = 10,
    BTN_LOCK_TGL  = 11,
    BTN_SMOOTH    = 12,
    BTN_SET       = 13,
    BTN_DIM       = 14,
    BTN_COUNT     = 15
};

typedef struct { int x, y, w, h; } UiRect;
static const UiRect kBtns[BTN_COUNT] = {
    {   8, 102, 148, 36 }, /* BTN_DATA_SAVE */
    { 164, 102, 148, 36 }, /* BTN_AREA_MAP  */
    {   8, 144, 148, 34 }, /* BTN_WIDE      */
    { 164, 144, 148, 34 }, /* BTN_CTRL      */
    {   8, 184,  72, 34 }, /* BTN_L2        */
    {  85, 184,  72, 34 }, /* BTN_R2        */
    { 163, 184,  72, 34 }, /* BTN_MENU      */
    { 240, 184,  72, 34 }, /* BTN_3D        */
    { 282,   6,  32, 18 }, /* BTN_LOG       */
    {  14,  63, 178, 15 }, /* BTN_SWAP_ARM  */
    {  90,  79,  70, 14 }, /* BTN_FAST_TXT  */
    { 164,  79,  70, 14 }, /* BTN_LOCK_TGL  */
    { 238,  79,  68, 14 }, /* BTN_SMOOTH    */
    { 204,   6,  36, 18 }, /* BTN_SET       */
    { 243,   6,  36, 18 }, /* BTN_DIM       */
};

/* Settings drawer 2x5 grid buttons */
enum {
    SBTN_WIDE = 0, SBTN_TEX,
    SBTN_3D,       SBTN_THEME,
    SBTN_MOVE,     SBTN_SHLDR,
    SBTN_PRESET,   SBTN_LOCK,
    SBTN_GYRO,     SBTN_CINV,
    SBTN_BACK,
    SBTN_COUNT
};
static const UiRect kSetBtns[SBTN_COUNT] = {
    {   8,  38, 148, 30 }, { 164,  38, 148, 30 },
    {   8,  73, 148, 30 }, { 164,  73, 148, 30 },
    {   8, 108, 148, 30 }, { 164, 108, 148, 30 },
    {   8, 143, 148, 30 }, { 164, 143, 148, 30 },
    {   8, 178, 148, 30 }, { 164, 178, 148, 30 },
    { 252,   6,  60, 18 }, /* SBTN_BACK */
};

static int hit_rects(const UiRect *rects, int count, int tx, int ty) {
    for (int i = 0; i < count; i++) {
        if (tx >= rects[i].x && tx < rects[i].x + rects[i].w &&
            ty >= rects[i].y && ty < rects[i].y + rects[i].h) {
            return i;
        }
    }
    return -1;
}

static int can_call_data_now(void) {
    return (Game_work.routine_0 == 3 &&
            Game_work.routine_1 == 2 &&
            Scene_work.unk00 == 0 &&
            D_80098910.active_0 == 0);
}

uint16_t psx_botui_handle_touch(int held, int down, int up, int tx, int ty) {
    static int s_tstart_x = 0, s_tstart_y = 0;
    static int s_tprev_x = 0, s_tprev_y = 0;
    static int s_tbtn_down = -1;
    static int s_tdragging = 0;
    uint16_t psx = 0;
    g_pressed_btn = -1;

    if (g_3ds_show_log) {
        if (down) g_3ds_show_log = 0;
        return 0;
    }

    if (g_show_settings) {
        if (!held) return 0;
        int sb = hit_rects(kSetBtns, SBTN_COUNT, tx, ty);
        g_pressed_btn = sb;
        if (down) {
            switch (sb) {
                case SBTN_WIDE:   g_3ds_widescreen = !g_3ds_widescreen; psx_settings_save(); break;
                case SBTN_TEX:    g_3ds_smooth_tex = !g_3ds_smooth_tex; psx_settings_save(); break;
                case SBTN_3D:     g_3ds_stereo_enabled = !g_3ds_stereo_enabled; psx_settings_save(); break;
                case SBTN_THEME:  g_3ds_ui_theme = (g_3ds_ui_theme + 1) & 3; psx_settings_save(); break;
                case SBTN_MOVE:   g_3ds_modern_move = !g_3ds_modern_move; psx_settings_save(); break;
                case SBTN_SHLDR:  g_3ds_shoulder_mode = !g_3ds_shoulder_mode; psx_settings_save(); break;
                case SBTN_PRESET: g_3ds_btn_preset = (g_3ds_btn_preset + 1) % 3; psx_settings_save(); break;
                case SBTN_LOCK:   g_3ds_lockon_toggle = !g_3ds_lockon_toggle; g_3ds_lockon_latched = 0; psx_settings_save(); break;
                case SBTN_GYRO:   g_3ds_gyro_aim = !g_3ds_gyro_aim; psx_settings_save(); break;
                case SBTN_CINV:   g_3ds_cstick_inv_x = !g_3ds_cstick_inv_x; psx_settings_save(); break;
                case SBTN_BACK:   g_show_settings = 0; break;
                default: break;
            }
        }
        return 0;
    }

    /* Kingdom Hearts 358/2 Days-style touch camera swipe:
     * Dragging >= 8px anywhere on the bottom screen smoothly orbits the 3D camera
     * with ZERO accidental button presses; clean taps fire toggle buttons on release! */
    if (down) {
        s_tstart_x = s_tprev_x = tx;
        s_tstart_y = s_tprev_y = ty;
        s_tdragging = 0;
        s_tbtn_down = (g_3ds_ui_theme == 3) ? -1 : hit_rects(kBtns, BTN_COUNT, tx, ty);
    }

    if (held) {
        int ddx = tx - s_tprev_x;
        int ddy = ty - s_tprev_y;
        int dist = abs(tx - s_tstart_x) + abs(ty - s_tstart_y);
        if (!s_tdragging && dist >= 8) {
            s_tdragging = 1;
            s_tbtn_down = -1;
        }
        if (s_tdragging) {
            g_3ds_touch_cam_dx += ddx;
            g_3ds_touch_cam_dy += ddy;
        } else if (g_3ds_ui_theme != 3) {
            int b = hit_rects(kBtns, BTN_COUNT, tx, ty);
            g_pressed_btn = b;
            /* Continuous hold buttons respond immediately while held without dragging */
            if (b == BTN_AREA_MAP) psx |= PAD_SELECT;
            else if (b == BTN_L2) psx |= PAD_L2;
            else if (b == BTN_MENU) psx |= PAD_START;
            else if (b == BTN_R2 && !(g_3ds_lockon_toggle && can_call_data_now())) psx |= PAD_R2;
        }
        s_tprev_x = tx;
        s_tprev_y = ty;
    }

    if (up) {
        if (!s_tdragging) {
            if (g_3ds_ui_theme == 3) {
                /* Tap anywhere when bottom UI is in Screen-Off mode to wake it cleanly */
                g_3ds_ui_theme = 0;
                psx_settings_save();
            } else {
                switch (s_tbtn_down) {
                    case BTN_DATA_SAVE:
                        if (can_call_data_now()) {
                            g_3ds_data_save_req = 1;
                            g_save_flash_frames = 30;
                        }
                        break;
                    case BTN_WIDE:
                        g_3ds_widescreen = !g_3ds_widescreen; psx_settings_save();
                        break;
                    case BTN_CTRL:
                        g_3ds_modern_move = !g_3ds_modern_move; psx_settings_save();
                        break;
                    case BTN_R2:
                        if (g_3ds_lockon_toggle && can_call_data_now()) {
                            g_3ds_lockon_latched = !g_3ds_lockon_latched;
                        }
                        break;
                    case BTN_3D:
                        g_3ds_stereo_enabled = !g_3ds_stereo_enabled; psx_settings_save();
                        break;
                    case BTN_LOG:
                        g_3ds_show_log = 1;
                        break;
                    case BTN_SET:
                        g_show_settings = 1;
                        break;
                    case BTN_DIM:
                        g_3ds_ui_theme = (g_3ds_ui_theme + 1) & 3; psx_settings_save();
                        break;
                    case BTN_SWAP_ARM:
                        if (can_call_data_now()) g_3ds_swap_arm_req = 1;
                        break;
                    case BTN_FAST_TXT:
                        g_3ds_fast_text = !g_3ds_fast_text; psx_settings_save();
                        break;
                    case BTN_LOCK_TGL:
                        g_3ds_lockon_toggle = !g_3ds_lockon_toggle;
                        g_3ds_lockon_latched = 0;
                        psx_settings_save();
                        break;
                    case BTN_SMOOTH:
                        g_3ds_smooth_tex = !g_3ds_smooth_tex; psx_settings_save();
                        break;
                    default:
                        break;
                }
            }
        }
        s_tdragging = 0;
        s_tbtn_down = -1;
    }
    return psx;
}

void psx_botui_draw(C3D_RenderTarget *target, float slider_3d, uint32_t frame_count) {
    if (!g_bot_ready || !target) return;
    if (g_save_flash_frames > 0) g_save_flash_frames--;

    /* Skip redundant bottom-screen VBO rebuilds & GPU redraws when nothing displayed changed.
     * Draws 2 frames on any change so both bottom double-buffers stay cleanly in sync. */
    typedef struct {
        int show_log, show_settings, ui_theme, pressed_btn, save_flash, log_head;
        int wide, stereo, modern, fast_txt, lck_tgl, lck_lat, smooth, btn_p, shldr, cinv, gyro;
        int pct3d, fps_x10, dsp_ready, data_ok, pulse;
        int stage_no, area_no, routine_0, life, life_max, wpn, arm_avail, cntn;
        long money;
    } BotUiSnap;
    static BotUiSnap s_last_snap;
    static int s_snap_valid = 0;
    static int s_dirty_frames = 2;

    int pct3d = (int)(slider_3d * 100.0f + 0.5f);
    int dsp_ready = (frame_count < 15) ? 1 : psx_snd_is_ready();
    int life_s = Player_work[0].life;
    int lmax_s = Player_work[0].life_max;
    if (lmax_s <= 0 || Game_work.routine_0 < 3) { life_s = 0; lmax_s = 80; }
    int low_hp_s = (life_s > 0 && life_s * 4 <= lmax_s);
    int pulse_s = (low_hp_s && ((frame_count >> 3) & 1));

    BotUiSnap snap;
    memset(&snap, 0, sizeof(snap));
    snap.show_log      = g_3ds_show_log;
    snap.show_settings = g_show_settings;
    snap.ui_theme      = g_3ds_ui_theme;
    snap.pressed_btn   = g_pressed_btn;
    snap.save_flash    = g_save_flash_frames > 0;
    snap.log_head      = g_3ds_show_log ? g_log_head : 0;
    snap.wide          = g_3ds_widescreen;
    snap.stereo        = g_3ds_stereo_enabled;
    snap.modern        = g_3ds_modern_move;
    snap.fast_txt      = g_3ds_fast_text;
    snap.lck_tgl       = g_3ds_lockon_toggle;
    snap.lck_lat       = g_3ds_lockon_latched;
    snap.smooth        = g_3ds_smooth_tex;
    snap.btn_p         = g_3ds_btn_preset;
    snap.shldr         = g_3ds_shoulder_mode;
    snap.cinv          = g_3ds_cstick_inv_x;
    snap.gyro          = g_3ds_gyro_aim;
    snap.pct3d         = pct3d;
    snap.fps_x10       = g_3ds_fps_x10;
    snap.dsp_ready     = dsp_ready;
    snap.data_ok       = can_call_data_now();
    snap.pulse         = pulse_s;
    snap.stage_no      = Game_work.stage_no;
    snap.area_no       = Game_work.area_no;
    snap.routine_0     = Game_work.routine_0;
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

    if (g_3ds_show_log) {
        /* Dark navy debug log screen */
        draw_grad(0, 0, 320, 240, 6, 12, 26, 4, 8, 16);
        draw_rect(0, 0, 320, 20, 14, 42, 92, 255);
        draw_text(8, 6, 1.0f, "DEBUG LOG  (TAP ANYWHERE TO RETURN)", 120, 235, 255);
        for (int i = 0; i < LOG_RING_LINES; i++) {
            int idx = (g_log_head + i) % LOG_RING_LINES;
            if (g_log_ring[idx][0]) {
                draw_text_raw(6, 24.0f + (float)i * 8.8f, 1.0f, g_log_ring[idx], 130, 245, 170);
            }
        }
    } else if (g_3ds_ui_theme == 3) {
        /* Screen-Off / Ultra-Dim Night Mode */
        draw_rect(0, 0, 320, 240, 2, 4, 8, 255);
        draw_text_centered(160, 114, 1.0f, "TAP SCREEN TO WAKE UI", 36, 52, 74);
    } else if (g_show_settings) {
        /* Native-feeling Settings & Customizable Controls Drawer */
        int dark = (g_3ds_ui_theme == 1);
        draw_grad(0, 0, 320, 240, dark ? 10 : 10, dark ? 12 : 22, dark ? 18 : 52, dark ? 5 : 6, dark ? 6 : 13, dark ? 10 : 32);
        draw_grad(0, 0, 320, 30, dark ? 22 : 22, dark ? 28 : 68, dark ? 44 : 148, dark ? 12 : 12, dark ? 16 : 36, dark ? 26 : 86);
        draw_rect(0, 29, 320, 2, 88, 212, 255, 255);
        draw_text(10, 11, 1.0f, "SETTINGS & CONTROLS", 255, 232, 130);
        draw_bevel_panel(252, 6, 60, 18, 158, 106, 20, 96, 58, 10, 255, 216, 96, g_pressed_btn == SBTN_BACK);
        draw_text_centered(282, 11, 1.0f, "BACK", 255, 248, 215);

        static const char *kThemeNames[4]  = { "COBALT", "DARK", "DIMMED", "OFF" };
        static const char *kPresetNames[3] = { "3DS STD", "SWAP A/B", "SHOOTER" };
        const char *l_lbl[10] = {
            g_3ds_widescreen    ? "VIEW: 16:9 WIDE" : "VIEW: 4:3 ORIG",
            g_3ds_smooth_tex    ? "TEX: SMOOTH"     : "TEX: CRISP",
            g_3ds_stereo_enabled? "3D: ENABLED"     : "3D: 2D ONLY",
            kThemeNames[g_3ds_ui_theme & 3],
            g_3ds_modern_move   ? "MOVE: 8-WAY 3D"  : "MOVE: PS1 TANK",
            g_3ds_shoulder_mode ? "L/R: STRAFE"     : "L/R: TURN CAM",
            kPresetNames[g_3ds_btn_preset % 3],
            g_3ds_lockon_toggle ? "LOCK: TOGGLE"    : "LOCK: HOLD",
            g_3ds_gyro_aim      ? "GYRO: L2 LOOK"   : "GYRO: OFF",
            g_3ds_cstick_inv_x  ? "C-STK: INVERT X" : "C-STK: NORMAL",
        };
        const char *l_sub[10] = {
            g_3ds_widescreen ? "400X240 NATIVE" : "320X240 CLASSIC",
            g_3ds_smooth_tex ? "BILINEAR FILTER" : "NEAREST PIXELS",
            "3DS DEPTH SLIDER",
            "UI THEME / DIM",
            "ANALOG MOVEMENT",
            "SHOULDER MODE",
            "FACE BTN PRESET",
            "R2 / ZR LOCK-ON",
            "3DS GYROSCOPE",
            "NEW 3DS / CPP",
        };
        int active_hi[10] = {
            g_3ds_widescreen, g_3ds_smooth_tex, g_3ds_stereo_enabled, g_3ds_ui_theme != 0,
            g_3ds_modern_move, g_3ds_shoulder_mode, g_3ds_btn_preset != 0, g_3ds_lockon_toggle,
            g_3ds_gyro_aim, g_3ds_cstick_inv_x
        };
        for (int i = 0; i < 10; i++) {
            const UiRect *rc = &kSetBtns[i];
            int on = active_hi[i];
            draw_bevel_panel((float)rc->x, (float)rc->y, (float)rc->w, (float)rc->h,
                             on ? (dark ? 28 : 24) : (dark ? 20 : 28),
                             on ? (dark ? 54 : 92) : (dark ? 24 : 52),
                             on ? (dark ? 88 : 162): (dark ? 34 : 98),
                             on ? 14 : 12, on ? (dark ? 32 : 52) : (dark ? 16 : 30), on ? (dark ? 54 : 102) : (dark ? 24 : 62),
                             on ? 105 : 88, on ? 228 : 148, on ? 255 : 205,
                             g_pressed_btn == i);
            char title_buf[24];
            if (i == 3) snprintf(title_buf, sizeof(title_buf), "UI: %s", l_lbl[i]);
            else if (i == 6) snprintf(title_buf, sizeof(title_buf), "BTN: %s", l_lbl[i]);
            else snprintf(title_buf, sizeof(title_buf), "%s", l_lbl[i]);
            draw_text_centered((float)(rc->x + rc->w / 2), (float)(rc->y + 5), 1.0f, title_buf, 238, 250, 255);
            draw_text_centered((float)(rc->x + rc->w / 2), (float)(rc->y + 17), 1.0f, l_sub[i], on ? 132 : 165, on ? 245 : 195, on ? 200 : 228);
        }
        draw_rect(0, 218, 320, 22, 6, 12, 26, 255);
        draw_rect(0, 218, 320, 1, 60, 148, 220, 255);
        draw_text_centered(160, 225, 1.0f, "SAVED AUTO TO SDMC:/3DS/ROCKMAN3DS/SETTINGS.CFG", 136, 210, 248);
        if (g_3ds_ui_theme == 2) draw_rect(0, 0, 320, 240, 0, 0, 0, 140);
    } else {
        /* 1. Cobalt or Dark Mode Metallic Background */
        int dark = (g_3ds_ui_theme == 1);
        draw_grad(0, 0, 320, 240, dark ? 10 : 10, dark ? 12 : 22, dark ? 18 : 52, dark ? 5 : 6, dark ? 6 : 13, dark ? 10 : 32);
        for (int y = 32; y < 224; y += 16) {
            draw_rect(0, (float)y, 320, 1, dark ? 24 : 18, dark ? 28 : 42, dark ? 42 : 88, 90);
        }
        for (int x = 16; x < 320; x += 32) {
            draw_rect((float)x, 30, 1, 194, dark ? 24 : 18, dark ? 28 : 42, dark ? 42 : 88, 60);
        }

        /* 2. Top Header Banner (Flutter / Data Tactical Link) */
        draw_grad(0, 0, 320, 30, dark ? 20 : 22, dark ? 26 : 68, dark ? 42 : 148, dark ? 10 : 12, dark ? 14 : 36, dark ? 24 : 86);
        draw_rect(0, 29, 320, 2, 88, 212, 255, 255);
        draw_rect(8, 6, 18, 18, 20, 110, 240, 255);
        draw_rect(10, 8, 14, 14, 72, 186, 255, 255);
        draw_rect(14, 11, 6, 8, 255, 218, 86, 255);

        char hdr_sub[40];
        if (Game_work.routine_0 >= 3) {
            snprintf(hdr_sub, sizeof(hdr_sub), "%s %02u-%02u",
                     stage_display_name(Game_work.stage_no),
                     (unsigned)Game_work.stage_no, (unsigned)Game_work.area_no);
        } else {
            snprintf(hdr_sub, sizeof(hdr_sub), "ROCKMAN 3DS");
        }
        draw_text(32, 5, 1.0f, hdr_sub, 235, 248, 255);

        char hdr_stat[40];
        snprintf(hdr_stat, sizeof(hdr_stat), "%d.%dFPS 3D:%s",
                 g_3ds_fps_x10 / 10, g_3ds_fps_x10 % 10,
                 (!g_3ds_stereo_enabled) ? "OFF" : (pct3d > 0 ? "ON" : "0%"));
        draw_text(32, 17, 1.0f, hdr_stat, 128, 226, 255);

        /* Header utility pills: SET | DIM | LOG */
        draw_bevel_panel(204, 6, 36, 18, 24, 76, 138, 14, 42, 86, 110, 218, 255, g_pressed_btn == BTN_SET);
        draw_text_centered(222, 11, 1.0f, "SET", 255, 240, 165);

        draw_bevel_panel(243, 6, 36, 18, 22, 52, 102, 12, 28, 64, 96, 200, 255, g_pressed_btn == BTN_DIM);
        draw_text_centered(261, 11, 1.0f, (g_3ds_ui_theme == 0) ? "DIM" : (g_3ds_ui_theme == 1 ? "DRK" : "LOW"), 180, 235, 255);

        draw_bevel_panel(282, 6, 32, 18, 22, 52, 102, 12, 28, 64, 96, 200, 255, g_pressed_btn == BTN_LOG);
        draw_text_centered(298, 11, 1.0f, "LOG", 180, 235, 255);

        /* 3. Live Telemetry Panel (LIFE Gauge + Special Weapon + Zenny) */
        draw_bevel_panel(8, 36, 304, 60, 14, 30, 68, 9, 18, 44, 76, 178, 245, 0);

        int life = Player_work[0].life;
        int lmax = Player_work[0].life_max;
        if (lmax <= 0 || Game_work.routine_0 < 3) { life = 0; lmax = 80; }
        if (life < 0) life = 0;
        if (life > lmax) life = lmax;

        draw_text(18, 44, 1.0f, "LIFE", 255, 214, 92);
        /* Authentic segmented Capcom Mega Man Life Bar */
        float bx = 54.0f, by = 43.0f, bw = 188.0f, bh = 12.0f;
        draw_rect(bx - 2, by - 2, bw + 4, bh + 4, 4, 8, 18, 255);
        draw_rect(bx, by, bw, bh, 22, 32, 56, 255);
        int segs = lmax >> 4;
        if (segs < 5) segs = 5;
        if (segs > 20) segs = 20;
        float sw = (bw - (float)(segs - 1)) / (float)segs;
        int full_segs = life >> 4;
        int low_hp = (life > 0 && life * 4 <= lmax);
        int pulse = (low_hp && ((frame_count >> 3) & 1));
        for (int s = 0; s < segs; s++) {
            float sx = bx + (float)s * (sw + 1.0f);
            if (s < full_segs) {
                if (pulse) draw_grad(sx, by + 1, sw, bh - 2, 255, 90, 70, 200, 30, 20);
                else       draw_grad(sx, by + 1, sw, bh - 2, 255, 224, 96, 240, 128, 32);
            } else {
                draw_rect(sx, by + 1, sw, bh - 2, 16, 26, 48, 255);
            }
        }
        char hp_txt[20];
        snprintf(hp_txt, sizeof(hp_txt), "%d/%d", life, lmax);
        draw_text(248, 45, 1.0f, hp_txt, 255, 232, 160);

        /* Divider line inside telemetry card */
        draw_rect(16, 62, 288, 1, 46, 98, 168, 200);

        /* Special Weapon (tap to Quick-Swap when developed!) + Zenny */
        draw_text(18, 67, 1.0f, "ARM:", 120, 210, 255);
        draw_text(46, 67, 1.0f, weapon_display_name(Player_work[0].weapon_right_no),
                  (Player_work[0].tbl_sel != 0 && Player_work[0].unk44E > 0) ? 140 : 230,
                  (Player_work[0].tbl_sel != 0 && Player_work[0].unk44E > 0) ? 255 : 245, 255);

        char z_txt[28];
        snprintf(z_txt, sizeof(z_txt), "Z %ld", (long)Game_work.money);
        draw_text(204, 67, 1.0f, z_txt, 255, 215, 72);

        char sub_txt[20];
        snprintf(sub_txt, sizeof(sub_txt), "CNTN:%u", (unsigned)Game_work.unk07C);
        draw_text(18, 82, 1.0f, sub_txt, 145, 185, 225);

        /* Compact QoL Toggle Pills: FAST TEXT, LOCK-ON TOGGLE, TEXTURE FILTER */
        draw_bevel_panel(90, 79, 70, 14,
                         g_3ds_fast_text ? 22 : 24, g_3ds_fast_text ? 90 : 40, g_3ds_fast_text ? 132 : 76,
                         12, 34, 62,
                         g_3ds_fast_text ? 96 : 86, g_3ds_fast_text ? 238 : 138, g_3ds_fast_text ? 210 : 185,
                         g_pressed_btn == BTN_FAST_TXT);
        draw_text_centered(125, 82, 1.0f, g_3ds_fast_text ? "TXT:FAST" : "TXT:NORM",
                           g_3ds_fast_text ? 150 : 195, 255, g_3ds_fast_text ? 215 : 225);

        draw_bevel_panel(164, 79, 70, 14,
                         g_3ds_lockon_toggle ? 22 : 24, g_3ds_lockon_toggle ? 90 : 40, g_3ds_lockon_toggle ? 132 : 76,
                         12, 34, 62,
                         g_3ds_lockon_toggle ? 96 : 86, g_3ds_lockon_toggle ? 238 : 138, g_3ds_lockon_toggle ? 210 : 185,
                         g_pressed_btn == BTN_LOCK_TGL);
        draw_text_centered(199, 82, 1.0f,
                           g_3ds_lockon_toggle ? (g_3ds_lockon_latched ? "LCK:ON*" : "LCK:TGL") : "LCK:HLD",
                           g_3ds_lockon_latched ? 255 : 195, g_3ds_lockon_toggle ? 255 : 225, g_3ds_lockon_latched ? 120 : 225);

        draw_bevel_panel(238, 79, 68, 14,
                         g_3ds_smooth_tex ? 22 : 24, g_3ds_smooth_tex ? 90 : 40, g_3ds_smooth_tex ? 132 : 76,
                         12, 34, 62,
                         g_3ds_smooth_tex ? 96 : 86, g_3ds_smooth_tex ? 238 : 138, g_3ds_smooth_tex ? 210 : 185,
                         g_pressed_btn == BTN_SMOOTH);
        draw_text_centered(272, 82, 1.0f, g_3ds_smooth_tex ? "TEX:SMTH" : "TEX:CRSP",
                           g_3ds_smooth_tex ? 150 : 195, 255, g_3ds_smooth_tex ? 215 : 225);

        /* 4. Primary Action Buttons */
        int data_ok = can_call_data_now();
        /* BTN 0: CALL DATA (SAVE ANYWHERE) */
        if (data_ok) {
            draw_bevel_panel(8, 102, 148, 36, 158, 106, 20, 96, 58, 10, 255, 216, 96, g_pressed_btn == BTN_DATA_SAVE);
            draw_rect(15, 114, 6, 12, 255, 235, 110, 255); /* glowing gold LED */
            draw_text_centered(86, 110, 1.0f, g_save_flash_frames ? "OPENING DATA!" : "CALL DATA (SAVE)", 255, 248, 215);
            draw_text_centered(86, 123, 1.0f, "NO REMOTE HEAL", 255, 222, 140);
        } else {
            draw_bevel_panel(8, 102, 148, 36, 32, 42, 64, 20, 26, 42, 86, 104, 138, 0);
            draw_rect(15, 114, 6, 12, 90, 105, 135, 255);
            draw_text_centered(86, 110, 1.0f, "CALL DATA (SAVE)", 140, 155, 180);
            draw_text_centered(86, 123, 1.0f, "IN-GAME ONLY", 110, 125, 150);
        }

        /* BTN 1: AREA MAP */
        draw_bevel_panel(164, 102, 148, 36, 20, 96, 138, 12, 54, 86, 96, 228, 255, g_pressed_btn == BTN_AREA_MAP);
        draw_rect(171, 114, 6, 12, 92, 245, 255, 255);
        draw_text_centered(242, 110, 1.0f, "AREA MAP", 235, 252, 255);
        draw_text_centered(242, 123, 1.0f, "SELECT / CAM", 150, 232, 255);

        /* BTN 2: WIDESCREEN 16:9 / 4:3 */
        if (g_3ds_widescreen) {
            draw_bevel_panel(8, 144, 148, 34, 24, 92, 168, 14, 52, 108, 110, 210, 255, g_pressed_btn == BTN_WIDE);
            draw_rect(15, 156, 6, 10, 82, 255, 160, 255);
            draw_text_centered(86, 151, 1.0f, "VIEW: 16:9 WIDE", 235, 252, 255);
            draw_text_centered(86, 163, 1.0f, "400X240 NATIVE", 130, 245, 185);
        } else {
            draw_bevel_panel(8, 144, 148, 34, 28, 56, 108, 16, 34, 70, 110, 170, 235, g_pressed_btn == BTN_WIDE);
            draw_rect(15, 156, 6, 10, 255, 205, 80, 255);
            draw_text_centered(86, 151, 1.0f, "VIEW: 4:3 ORIG", 235, 245, 255);
            draw_text_centered(86, 163, 1.0f, "320X240 CLASSIC", 255, 218, 120);
        }

        /* BTN 3: 8-WAY MODERN / PS1 TANK CONTROLS */
        if (g_3ds_modern_move) {
            draw_bevel_panel(164, 144, 148, 34, 24, 92, 168, 14, 52, 108, 110, 210, 255, g_pressed_btn == BTN_CTRL);
            draw_rect(171, 156, 6, 10, 82, 255, 160, 255);
            draw_text_centered(242, 151, 1.0f, "CTRL: 8-WAY 3D", 235, 252, 255);
            draw_text_centered(242, 163, 1.0f, "ANALOG CPAD", 130, 245, 185);
        } else {
            draw_bevel_panel(164, 144, 148, 34, 28, 56, 108, 16, 34, 70, 110, 170, 235, g_pressed_btn == BTN_CTRL);
            draw_rect(171, 156, 6, 10, 255, 205, 80, 255);
            draw_text_centered(242, 151, 1.0f, "CTRL: PS1 TANK", 235, 245, 255);
            draw_text_centered(242, 163, 1.0f, "ORIGINAL 1998", 255, 218, 120);
        }

        /* Row 3: L2 LOOK | R2 CENTER | MENU | 3D TOGGLE */
        draw_bevel_panel(8,   184, 72, 34, 24, 56, 112, 14, 34, 72, 98, 182, 245, g_pressed_btn == BTN_L2);
        draw_text_centered(44,  193, 1.0f, "L2 LOOK", 230, 245, 255);
        draw_text_centered(44,  205, 1.0f, "HOLD", 140, 205, 255);

        if (g_3ds_lockon_latched) {
            draw_bevel_panel(85,  184, 72, 34, 24, 118, 96, 14, 72, 58, 96, 250, 185, g_pressed_btn == BTN_R2);
            draw_text_centered(121, 193, 1.0f, "R2 LOCK", 240, 255, 245);
            draw_text_centered(121, 205, 1.0f, "LOCKED", 130, 255, 190);
        } else {
            draw_bevel_panel(85,  184, 72, 34, 24, 56, 112, 14, 34, 72, 98, 182, 245, g_pressed_btn == BTN_R2);
            draw_text_centered(121, 193, 1.0f, "R2 LOCK", 230, 245, 255);
            draw_text_centered(121, 205, 1.0f, g_3ds_lockon_toggle ? "TAP" : "HOLD", 140, 205, 255);
        }

        draw_bevel_panel(163, 184, 72, 34, 34, 68, 132, 18, 40, 84, 120, 204, 255, g_pressed_btn == BTN_MENU);
        draw_text_centered(199, 193, 1.0f, "MENU", 255, 245, 205);
        draw_text_centered(199, 205, 1.0f, "START", 170, 220, 255);

        if (g_3ds_stereo_enabled) {
            draw_bevel_panel(240, 184, 72, 34, 22, 92, 118, 12, 54, 72, 92, 238, 220, g_pressed_btn == BTN_3D);
            draw_text_centered(276, 193, 1.0f, "3D: ON", 235, 255, 248);
            char s3d[12];
            snprintf(s3d, sizeof(s3d), "SLDR %d%%", pct3d);
            draw_text_centered(276, 205, 1.0f, s3d, 130, 255, 220);
        } else {
            draw_bevel_panel(240, 184, 72, 34, 36, 46, 72, 22, 28, 46, 100, 120, 155, g_pressed_btn == BTN_3D);
            draw_text_centered(276, 193, 1.0f, "3D: OFF", 195, 205, 220);
            draw_text_centered(276, 205, 1.0f, "2D ONLY", 145, 160, 185);
        }

        /* 5. Bottom Control Key Strip (or prominent DSP firmware warning if audio failed to init!) */
        if (!dsp_ready) {
            draw_rect(0, 224, 320, 16, 128, 36, 10, 255);
            draw_rect(0, 224, 320, 1, 255, 196, 64, 255);
            draw_text_centered(160, 228, 1.0f, "NO AUDIO: DUMP DSP IN ROSALINA MENU", 255, 240, 150);
        } else {
            draw_rect(0, 224, 320, 16, 6, 14, 32, 255);
            draw_rect(0, 224, 320, 1, 60, 148, 220, 255);
            const char *legend =
                (g_3ds_btn_preset == 1) ? "SWIPE:CAM Y:SHT X:SPW A:JMP B:ACT L+R:CTR" :
                (g_3ds_btn_preset == 2) ? "SWIPE:CAM Y:SHT A:SPW B:JMP X:ACT L+R:CTR" :
                                          "SWIPE:CAM Y:SHT X:SPW B:JMP A:ACT L+R:CTR";
            draw_text_centered(160, 228, 1.0f, legend, 148, 206, 245);
        }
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

    for (uint32_t i = 0; i < g_bot_span_count; i++) {
        C3D_TexEnv *env = C3D_GetTexEnv(0);
        C3D_TexEnvInit(env);
        if (g_bot_spans[i].textured) {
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
        C3D_DrawArrays(GPU_TRIANGLES, (int)g_bot_spans[i].first, (int)g_bot_spans[i].count);
    }
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
}
