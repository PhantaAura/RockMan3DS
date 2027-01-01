/* Locked-30-FPS Nintendo 3DS citro3d PICA200 PS1 GPU renderer for Elysium (MML2).
 * Built directly on RockMan3DS v1.5.4 r16 optimizations:
 *   - C3D_FrameBegin(0) (zero 16ms VBlank stall)
 *   - Double-buffered VBO with deferred ensure_frame_began()
 *   - GPU_RB_RGB8 render targets (-25% VRAM/transfer bandwidth)
 *   - 1024-entry open-addressed texture cache hash + g_vram_gen fast-path + 1-entry cache
 *   - has_opaque/has_stp 1-pass semi-transparent skip + cached filter/scissor state
 *   - Fast empty-OT bucket skip + native 400x240 widescreen + hardware Stereo 3D!
 */
#include <3ds.h>
#include <citro3d.h>

#include "botui_3ds.hpp"
#include "game_platform/drawing/ps1_gpu.h"
#include "game_platform/files/game_data.h"
#include "game_platform/game_prefix.h"
#include "psx_vshader_shbin.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
#include "draw_env.h"
#include "event_scene.h"
#include "flag_names.h"
#include "game_globals.h"
#include "game_platform/game_frame.h"
#include "gameplay_state.h"
#include "libetc.h"
#include "libgpu.h"
#include "load_game_card_scan.h"
#include "load_game_menu.h"
#include "main_game_loop.h"
#include "main_memory_card.h"
#include "main_memory_card_io.h"
#include "main_video.h"
#include "map_drawing.h"
#include "player_struct.h"
#include "save_data.h"
#include "save_data_functions.h"
#include "save_summary.h"
void elysium_logf(const char *fmt, ...);
void elysium_set_widescreen(int wide);
bool snd_3ds_is_ready(void);
void snd_3ds_set_muted(bool muted);
void snd_3ds_get_stats(uint32_t *blocks, uint32_t *xa_secs, uint32_t *underruns);
void pad_3ds_apply_bot_actions(float touch_dx, uint16_t pad_pulse, bool center_cam,
                               int btn_preset, int shoulder_mode, bool invert_cam_x, bool lockon_toggle, bool gyro_aim);
void BuildSaveFileHeader(SaveData *header, uint32_t *title);
int ReadSaveSummary(int slot, SaveSlotSummary *summary);
void RefreshSaveSlots(void);
int SaveSlotUsed(int slot);
}

/* Public 3DS renderer state & controls */
extern "C" {
int g_3ds_widescreen = 1;
int g_3ds_smooth_tex = 0;
int g_3ds_stereo_enabled = 1;
int g_3ds_fps_x10 = 300;
int g_3ds_is_n3ds = 0;
}

namespace {

#define DISPLAY_TRANSFER_FLAGS \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGB8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

constexpr uint32_t MAX_PSX_VERTS    = 32768;
constexpr uint32_t MAX_PSX_BATCHES  = 4096;
constexpr int      TEX_NORMAL_SLOTS = 96;
constexpr int      TEX_CACHE_SLOTS  = 128;
constexpr uint32_t TEX_HASH_SIZE    = 1024;
constexpr uint32_t TEX_HASH_MASK    = TEX_HASH_SIZE - 1;

struct PsxVert {
    float x, y;
    float u, v;
    uint8_t r, g, b, a;
    float depth;
};

struct DrawBatch {
    uint32_t first_vert;
    uint32_t vert_count;
    int tex_slot;
    uint8_t raw_tex;
    uint8_t semi;
    uint8_t abr;
    uint8_t nearest;
    int16_t clip_x, clip_y, clip_w, clip_h;
};

struct TexCacheEntry {
    uint32_t key;
    uint32_t page_gen;
    uint32_t clut_gen;
    uint32_t vram_gen;
    uint32_t dirty_ymask;
    uint32_t window;
    uint32_t last_frame;
    uint8_t inited;
    uint8_t compact;
    uint8_t valid;
    uint8_t has_opaque;
    uint8_t has_stp;
    uint8_t cur_filter;
    C3D_Tex tex;
};

/* 1 MB PS1 shadow VRAM (1024 x 512 x 16-bit RGB555) */
uint16_t g_vram[512][1024];
uint32_t g_page_gen[2][16];
uint32_t g_clut_gen[512][64];
uint32_t g_vram_gen = 1;
int8_t   g_tex_hash[TEX_HASH_SIZE];
uint32_t g_last_tex_key = 0xFFFFFFFFu;
uint32_t g_last_tex_win = 0xFFFFFFFFu;
uint32_t g_last_tex_vram_gen = 0;
int      g_last_tex_slot = -1;

float g_ot_depth_lut[4096];
float g_uv_lut[257];
float g_v_lut[257];
uint8_t g_morton8[8][8];

DRAWENV g_draw_env{};
DISPENV g_disp_env{};
int32_t g_video_mode = 0;
bool g_disp_mask = true;
uint16_t g_cur_tpage = 0;
uint32_t g_window = 0;
uint32_t g_pass = 0;
bool g_target_valid[2] = {false, false};
float g_cur_stereo_depth = 0.0f;
bool g_in_scene_ot = false;

/* citro3d PICA200 state */
bool g_c3d_ready = false;
C3D_RenderTarget *g_top_target = nullptr;
C3D_RenderTarget *g_top_right  = nullptr;
C3D_RenderTarget *g_bot_target = nullptr;
DVLB_s *g_vshader_dvlb = nullptr;
shaderProgram_s g_shader_prog{};
int g_u_proj = -1;
int g_u_eye  = -1;
C3D_Mtx g_proj_mtx{};
PsxVert *g_vbo_buf[2] = {nullptr, nullptr};
uint32_t g_vbo_cap[2] = {MAX_PSX_VERTS, MAX_PSX_VERTS};
int g_vbo_idx = 0;
PsxVert *g_vbo = nullptr;
uint32_t g_vert_capacity = MAX_PSX_VERTS;
bool g_frame_began = false;

DrawBatch g_initial_batches[MAX_PSX_BATCHES];
DrawBatch *g_batches = g_initial_batches;
uint32_t g_batch_capacity = MAX_PSX_BATCHES;
TexCacheEntry g_tex_cache[TEX_CACHE_SLOTS];
int g_tex_slot_cap = TEX_NORMAL_SLOTS;
bool g_tex_alloc_blocked = false;

uint32_t g_cur_verts = 0;
uint32_t g_cur_batches = 0;
uint32_t g_frame_count = 0;
uint32_t g_tex_uploads = 0;
int16_t g_clip_x = 0, g_clip_y = 0, g_clip_w = 320, g_clip_h = 240;
bool g_dump_enabled = false;

/* 1:1 RockMan3DS Bottom-Screen Touch UI */
od::rm2::BotUI3DS     g_botui;
od::rm2::Settings3DS  g_settings;
od::rm2::HudSnapshot  g_hud_snap;
int                   g_map_cache_stage = -1;
int                   g_map_cache_sub   = -1;
const MapCell        *g_map_cache_ptr   = nullptr;

/* Call Data (Save Anywhere!) state — native bottom-screen PS1 Memory Card picker */
bool                  g_call_data_active = false;

void populate_call_data_slots(od::rm2::SaveSlotInfo out[5])
{
    RefreshSaveSlots();
    for (int slot = 0; slot < 5; ++slot) {
        out[slot] = od::rm2::SaveSlotInfo{};
        if (!SaveSlotUsed(slot)) continue;
        out[slot].used = true;
        SaveSlotSummary sum{};
        if (ReadSaveSummary(slot, &sum)) {
            out[slot].damaged  = false;
            out[slot].stage    = sum.info.fields.stage;
            out[slot].area     = sum.info.fields.area;
            out[slot].playTime = sum.playTime;
        } else {
            out[slot].damaged  = true;
        }
    }
}

void apply_settings_to_runtime()
{
    g_3ds_widescreen     = g_settings.widescreen ? 1 : 0;
    g_3ds_stereo_enabled = g_settings.stereo3d ? 1 : 0;
    g_3ds_smooth_tex     = g_settings.smoothTex ? 1 : 0;
    elysium_set_widescreen(g_3ds_widescreen);
    snd_3ds_set_muted(g_settings.audioMute);
}

void rebuild_room_map_cache_if_needed()
{
    int st = g_gameplayState.location.bytes.stage;
    int ar = g_gameplayState.location.bytes.area;
    if (st == g_map_cache_stage && ar == g_map_cache_sub && g_mapCells == g_map_cache_ptr) return;
    g_map_cache_stage = st;
    g_map_cache_sub   = ar;
    g_map_cache_ptr   = g_mapCells;
    od::rm2::RoomMapCache cache;
    cache.stage = st;
    cache.sub   = ar;
    if (g_mapCells && g_mapCellCountX > 0 && g_mapCellCountZ > 0 && g_mapCellCountX <= 128 && g_mapCellCountZ <= 128) {
        cache.x0 = g_mapCellMinX - 0x40;
        cache.z0 = g_mapCellMinZ - 0x40;
        cache.w  = g_mapCellCountX;
        cache.h  = g_mapCellCountZ;
        cache.cells.assign(size_t(cache.w) * size_t(cache.h), 0);
        int minX = cache.w, maxX = -1, minZ = cache.h, maxZ = -1;
        for (int z = 0; z < cache.h; ++z) {
            for (int x = 0; x < cache.w; ++x) {
                uint32_t attr = g_mapCells[z * cache.w + x].attribute;
                if ((attr & 0xFFFFu) != 0) {
                    cache.cells[size_t(z * cache.w + x)] = 1;
                    if (x < minX) minX = x;
                    if (x > maxX) maxX = x;
                    if (z < minZ) minZ = z;
                    if (z > maxZ) maxZ = z;
                }
            }
        }
        cache.minX = minX; cache.maxX = maxX; cache.minZ = minZ; cache.maxZ = maxZ;
    }
    g_botui.setRoomMap(std::move(cache));
}

void dump_fb_bmp(gfxScreen_t screen, int w, int h, const char *path)
{
    const u8 *fb = gfxGetFramebuffer(screen, GFX_LEFT, nullptr, nullptr);
    if (!fb) return;
    FILE *f = std::fopen(path, "wb");
    if (!f) return;
    uint32_t img_sz = (uint32_t)(w * h * 3), fsz = 54 + img_sz, off = 54, bih = 40;
    int neg_h = -h;
    uint16_t planes = 1, bpp = 24;
    uint8_t hdr[54] = {'B', 'M'};
    std::memcpy(hdr + 2, &fsz, 4); std::memcpy(hdr + 10, &off, 4);
    std::memcpy(hdr + 14, &bih, 4); std::memcpy(hdr + 18, &w, 4);
    std::memcpy(hdr + 22, &neg_h, 4); std::memcpy(hdr + 26, &planes, 2);
    std::memcpy(hdr + 28, &bpp, 2); std::memcpy(hdr + 34, &img_sz, 4);
    std::fwrite(hdr, 1, 54, f);
    uint8_t row[400 * 3];
    for (int y = 0; y < h; y++) {
        int ry = h - 1 - y;
        for (int x = 0; x < w; x++) {
            int idx = (x * h + ry) * 3;
            row[x * 3 + 0] = fb[idx + 0];
            row[x * 3 + 1] = fb[idx + 1];
            row[x * 3 + 2] = fb[idx + 2];
        }
        std::fwrite(row, 1, (size_t)w * 3u, f);
    }
    std::fclose(f);
    elysium_logf("DUMPED %s", path);
}

/* Telemetry */
u64 g_fps_window_tick = 0;
uint32_t g_fps_window_frames = 0;
u64 g_prof_last_end_tick = 0;
u64 g_prof_sim_ticks = 0;
u64 g_prof_ot_ticks = 0;
u64 g_prof_sync_ticks = 0;
u64 g_prof_sub_ticks = 0;
u64 g_prof_slp_ticks = 0;
uint32_t g_prof_frames = 0;

void ensure_frame_began()
{
    if (g_c3d_ready && !g_frame_began) {
        u64 t0 = svcGetSystemTick();
        C3D_FrameBegin(0);
        g_prof_sync_ticks += svcGetSystemTick() - t0;
        g_frame_began = true;
    }
}

uint32_t texture_window(const RECT *tw)
{
    if (!tw || tw->w <= 0 || tw->h <= 0) return 0;
    unsigned mx = (-(unsigned)tw->w >> 3) & 31u;
    unsigned my = (-(unsigned)tw->h >> 3) & 31u;
    return mx | (my << 5) | (((tw->x >> 3) & mx) << 10) | (((tw->y >> 3) & my) << 15);
}

inline int window_coord(int x, unsigned mask, unsigned offset)
{
    unsigned bits = (mask & 31u) << 3;
    return (x & ~(int)bits) | (int)((offset << 3) & bits);
}

inline uint16_t rgb888_to_psx555(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r >> 3) & 31) | (((g >> 3) & 31) << 5) | (((b >> 3) & 31) << 10));
}

void notify_tex_cache_dirty_pages(int r, uint16_t px_mask, uint32_t ymask)
{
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

void mark_vram_rect_dirty(int x0, int y0, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    g_vram_gen++;
    g_last_tex_slot = -1;
    int px0 = (x0 & 1023) >> 6;
    int px1 = ((x0 + w - 1) & 1023) >> 6;
    int bx0 = (x0 & 1023) >> 4;
    int bx1 = ((x0 + w - 1) & 1023) >> 4;
    uint32_t ymask[2] = {0u, 0u};
    for (int dy = 0; dy < h; dy++) {
        int vy = (y0 + dy) & 511;
        ymask[vy >> 8] |= (1u << ((vy & 255) >> 3));
        if (bx0 <= bx1) {
            for (int bx = bx0; bx <= bx1; bx++) g_clut_gen[vy][bx & 63]++;
        } else {
            for (int bx = 0; bx < 64; bx++) g_clut_gen[vy][bx]++;
        }
    }
    uint16_t px_mask = 0;
    if (px0 <= px1) {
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

inline uint32_t psx555_to_ctr_abgr(uint16_t px)
{
    if (px == 0) return 0;
    uint32_t r = (uint32_t)(px & 31) << 3; r |= r >> 5;
    uint32_t g = (uint32_t)((px >> 5) & 31) << 3; g |= g >> 5;
    uint32_t b = (uint32_t)((px >> 10) & 31) << 3; b |= b >> 5;
    uint32_t a = (px & 0x8000u) ? 0x80u : 0xFFu;
    return (r << 24) | (g << 16) | (b << 8) | a;
}

inline uint16_t opaque_texel(uint16_t px)
{
    return (uint16_t)(((px & 31u) << 11) | ((px & 0x3E0u) << 1) |
                      ((px & 0x7C00u) >> 9) | (px != 0));
}

uint32_t compute_page_gen(uint16_t tpage)
{
    int tp = (tpage >> 7) & 3;
    int px = tpage & 0x0F;
    int py = (tpage >> 4) & 1;
    int cols = (tp == 0) ? 1 : (tp == 1 ? 2 : 4);
    uint32_t gen = 0;
    for (int c = 0; c < cols; c++) {
        gen ^= g_page_gen[py][(px + c) & 15] * (uint32_t)(2654435761u + (uint32_t)c * 40503u);
    }
    return gen;
}

inline uint32_t compute_clut_gen(int tp, uint16_t clut)
{
    if (tp == 2) return 0u;
    int cy = (clut >> 6) & 0x1FF;
    int bx = clut & 0x3F;
    if (tp == 0) return g_clut_gen[cy][bx];
    uint32_t gen = 0;
    for (int k = 0; k < 16; k++) {
        gen ^= g_clut_gen[cy][(bx + k) & 63] * (uint32_t)(2654435761u + (uint32_t)k * 40503u);
    }
    return gen;
}

void update_tex_alpha_flags(TexCacheEntry *e, uint16_t tpage, uint16_t clut)
{
    if (e->compact) { e->has_opaque = 1; e->has_stp = 0; return; }
    int tp = (tpage >> 7) & 3;
    if (tp == 2) { e->has_opaque = 1; e->has_stp = 1; return; }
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

void decode_vram_page_to_c3d(TexCacheEntry *e, uint16_t tpage, uint16_t clut, uint32_t tile_row_mask)
{
    int tp = (tpage >> 7) & 3;
    int tx = (tpage & 0x0F) * 64;
    int ty = ((tpage >> 4) & 1) * 256;
    int cx = (clut & 0x3F) * 16;
    int cy = (clut >> 6) & 0x1FF;

    uint32_t pal[256];
    uint16_t small_pal[256];
    if (e->compact && tp < 2) {
        int count = tp == 0 ? 16 : 256;
        for (int i = 0; i < count; i++) small_pal[i] = opaque_texel(g_vram[cy][(cx + i) & 1023]);
    } else if (tp == 0) {
        for (int i = 0; i < 16; i++) pal[i] = psx555_to_ctr_abgr(g_vram[cy][(cx + i) & 1023]);
    } else if (tp == 1) {
        for (int i = 0; i < 256; i++) pal[i] = psx555_to_ctr_abgr(g_vram[cy][(cx + i) & 1023]);
    }

    uint32_t *dst = (uint32_t *)e->tex.data;
    int first_ty = 32, last_ty = -1;
    const uint32_t win = e->window;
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
                            tile[mrow[2 * k]]     = small_pal[w & 255];
                            tile[mrow[2 * k + 1]] = small_pal[w >> 8];
                        }
                    } else {
                        for (int k = 0; k < 8; ++k) tile[mrow[k]] = opaque_texel(vrow[(tx + u + k) & 1023]);
                    }
                }
            } else if (tp == 0) {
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
                for (int tile_x = 0; tile_x < 32; tile_x++) {
                    uint32_t *tdst = dst + tile_y_base + (uint32_t)tile_x * 64u;
                    int base_hw = tx + (win ? window_coord(tile_x * 8, win, win >> 10) : (tile_x * 8));
                    for (int k = 0; k < 8; k++) tdst[mrow[k]] = psx555_to_ctr_abgr(vrow[(base_hw + k) & 1023]);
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

inline void refresh_tex_if_dirty(TexCacheEntry *e, uint16_t tpage, uint16_t clut, int, uint32_t pgen, uint32_t cgen)
{
    if (e->page_gen == pgen && e->clut_gen == cgen) {
        e->vram_gen = g_vram_gen;
        return;
    }
    uint32_t rmask = (!e->window && e->clut_gen == cgen && e->dirty_ymask != 0u) ? e->dirty_ymask : 0xFFFFFFFFu;
    ensure_frame_began();
    update_tex_alpha_flags(e, tpage, clut);
    decode_vram_page_to_c3d(e, tpage, clut, rmask);
    e->page_gen = pgen;
    e->clut_gen = cgen;
    e->vram_gen = g_vram_gen;
    e->dirty_ymask = 0u;
}

inline void tex_hash_insert(uint32_t h0, int slot)
{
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

int resolve_tex_slot(uint16_t tpage, uint16_t clut, bool semi)
{
    uint16_t tp_key = tpage & 0x019Fu;
    int tp = (tpage >> 7) & 3;
    uint16_t c_key = (tp == 2) ? 0u : clut;
    uint32_t key = ((uint32_t)tp_key << 16) | (uint32_t)c_key;

    if (g_last_tex_slot >= 0 && g_last_tex_key == key && g_last_tex_win == g_window &&
        g_last_tex_vram_gen == g_vram_gen && (!semi || !g_tex_cache[g_last_tex_slot].compact)) {
        g_tex_cache[g_last_tex_slot].last_frame = g_pass;
        return g_last_tex_slot;
    }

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
            g_last_tex_key = key; g_last_tex_win = g_window; g_last_tex_vram_gen = g_vram_gen; g_last_tex_slot = hint;
            return hint;
        }
        if (!gen_computed) { pgen = compute_page_gen(tpage); cgen = compute_clut_gen(tp, clut); gen_computed = true; }
        if (he->last_frame != g_pass || (he->page_gen == pgen && he->clut_gen == cgen)) {
            he->last_frame = g_pass;
            refresh_tex_if_dirty(he, tpage, clut, tp, pgen, cgen);
            g_last_tex_key = key; g_last_tex_win = g_window; g_last_tex_vram_gen = g_vram_gen; g_last_tex_slot = hint;
            return hint;
        }
    }

    if (!gen_computed) { pgen = compute_page_gen(tpage); cgen = compute_clut_gen(tp, clut); }

    int free_idx = -1, lru_idx = -1;
    uint32_t lru_frame = 0xFFFFFFFFu;
    for (int i = 0; i < g_tex_slot_cap; i++) {
        TexCacheEntry *e = &g_tex_cache[i];
        if (semi && e->compact) continue;
        if (e->valid && e->key == key && e->window == g_window &&
            (e->last_frame != g_pass || (e->page_gen == pgen && e->clut_gen == cgen))) {
            e->last_frame = g_pass;
            refresh_tex_if_dirty(e, tpage, clut, tp, pgen, cgen);
            tex_hash_insert(h0, i);
            g_last_tex_key = key; g_last_tex_win = g_window; g_last_tex_vram_gen = g_vram_gen; g_last_tex_slot = i;
            return i;
        }
        if (!e->valid && free_idx < 0) free_idx = i;
        if (e->inited && e->last_frame != g_pass && e->last_frame < lru_frame) {
            lru_frame = e->last_frame;
            lru_idx = i;
        }
    }

    if (free_idx < 0 && lru_idx < 0 && g_tex_slot_cap < TEX_CACHE_SLOTS) free_idx = g_tex_slot_cap;
    if (free_idx >= 64 && lru_idx >= 0 && g_pass - lru_frame > 2 && !g_tex_cache[free_idx].inited) free_idx = -1;
    int slot = (free_idx >= 0) ? free_idx : lru_idx;
    if (slot < 0) return -1;

    TexCacheEntry *e = &g_tex_cache[slot];
    if (!e->inited) {
        bool compact = !semi && slot >= 32;
        uint32_t bytes = 256u * 256u * (compact ? 2u : 4u);
        if (g_tex_alloc_blocked || (slot >= 32 && linearSpaceFree() < 4u * 1024u * 1024u + bytes) ||
            !C3D_TexInit(&e->tex, 256, 256, compact ? GPU_RGBA5551 : GPU_RGBA8)) {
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
    g_last_tex_key = key; g_last_tex_win = g_window; g_last_tex_vram_gen = g_vram_gen; g_last_tex_slot = slot;
    return slot;
}

inline bool ensure_vbo_room(uint32_t need)
{
    if (g_cur_verts + need <= g_vert_capacity) return true;
    if (g_vert_capacity < MAX_PSX_VERTS * 4u &&
        linearSpaceFree() > 2u * g_vert_capacity * sizeof(PsxVert) + 1024u * 1024u) {
        PsxVert *larger = (PsxVert *)linearAlloc(2u * g_vert_capacity * sizeof(PsxVert));
        if (larger) {
            std::memcpy(larger, g_vbo, g_cur_verts * sizeof(PsxVert));
            linearFree(g_vbo);
            g_vbo = larger;
            g_vert_capacity *= 2u;
            g_vbo_buf[g_vbo_idx] = g_vbo;
            g_vbo_cap[g_vbo_idx] = g_vert_capacity;
            return true;
        }
    }
    return false;
}

inline DrawBatch *acquire_batch(uint32_t nverts, int tex_slot, uint8_t raw_tex, uint8_t semi, uint8_t abr, uint8_t nearest)
{
    if (g_cur_batches > 0) {
        DrawBatch *prev = &g_batches[g_cur_batches - 1];
        if (prev->tex_slot == tex_slot && prev->raw_tex == raw_tex && prev->semi == semi &&
            prev->nearest == nearest && (!semi || prev->abr == abr) &&
            prev->clip_x == g_clip_x && prev->clip_y == g_clip_y &&
            prev->clip_w == g_clip_w && prev->clip_h == g_clip_h &&
            prev->first_vert + prev->vert_count == g_cur_verts) {
            prev->vert_count += nverts;
            return prev;
        }
    }
    if (g_cur_batches >= g_batch_capacity && g_batch_capacity < 4u * MAX_PSX_BATCHES) {
        DrawBatch *larger = (DrawBatch *)std::malloc(2u * g_batch_capacity * sizeof(*larger));
        if (larger) {
            std::memcpy(larger, g_batches, g_cur_batches * sizeof(*larger));
            if (g_batches != g_initial_batches) std::free(g_batches);
            g_batches = larger;
            g_batch_capacity *= 2u;
        }
    }
    if (g_cur_batches >= g_batch_capacity) return nullptr;
    DrawBatch *nb = &g_batches[g_cur_batches++];
    nb->first_vert = g_cur_verts;
    nb->vert_count = nverts;
    nb->tex_slot = tex_slot;
    nb->raw_tex = raw_tex;
    nb->semi = semi;
    nb->abr = abr;
    nb->nearest = nearest;
    nb->clip_x = g_clip_x; nb->clip_y = g_clip_y; nb->clip_w = g_clip_w; nb->clip_h = g_clip_h;
    return nb;
}

inline bool tri_within_ps1_span(const PsxVert &a, const PsxVert &b, const PsxVert &c)
{
    float minx = std::min({a.x, b.x, c.x}), maxx = std::max({a.x, b.x, c.x});
    float miny = std::min({a.y, b.y, c.y}), maxy = std::max({a.y, b.y, c.y});
    return (maxx - minx) < 1024.0f && (maxy - miny) < 512.0f;
}

inline void emit_tri(const PsxVert &a, const PsxVert &b, const PsxVert &c,
                     int tex_slot, uint8_t raw_tex, uint8_t semi, uint8_t abr, uint8_t nearest)
{
    if (!tri_within_ps1_span(a, b, c)) return;
    if (!ensure_vbo_room(3u) || !acquire_batch(3u, tex_slot, raw_tex, semi, abr, nearest)) return;
    PsxVert *dst = g_vbo + g_cur_verts;
    dst[0] = a; dst[1] = b; dst[2] = c;
    g_cur_verts += 3u;
}

inline void emit_quad(const PsxVert &v0, const PsxVert &v1, const PsxVert &v2, const PsxVert &v3,
                      int tex_slot, uint8_t raw_tex, uint8_t semi, uint8_t abr, uint8_t nearest)
{
    bool ok0 = tri_within_ps1_span(v0, v1, v2);
    bool ok1 = tri_within_ps1_span(v1, v3, v2);
    if (ok0 && ok1) {
        if (!ensure_vbo_room(6u) || !acquire_batch(6u, tex_slot, raw_tex, semi, abr, nearest)) return;
        PsxVert *dst = g_vbo + g_cur_verts;
        dst[0] = v0; dst[1] = v1; dst[2] = v2;
        dst[3] = v1; dst[4] = v3; dst[5] = v2;
        g_cur_verts += 6u;
    } else if (ok0) {
        emit_tri(v0, v1, v2, tex_slot, raw_tex, semi, abr, nearest);
    } else if (ok1) {
        emit_tri(v1, v3, v2, tex_slot, raw_tex, semi, abr, nearest);
    }
}

inline PsxVert make_v(float x, float y, float u, float v, uint8_t r, uint8_t g, uint8_t b)
{
    return {x, y, u, 1.0f - v, r, g, b, 255, g_cur_stereo_depth};
}

inline PsxVert make_v_tex(float x, float y, uint8_t u8, uint8_t v8, uint8_t r, uint8_t g, uint8_t b)
{
    return {x, y, g_uv_lut[u8], g_v_lut[v8], r, g, b, 255, g_cur_stereo_depth};
}

inline void emit_line_seg(float x0, float y0, uint8_t r0, uint8_t g0, uint8_t b0,
                          float x1, float y1, uint8_t r1, uint8_t g1, uint8_t b1,
                          uint8_t semi, uint8_t abr)
{
    float dx = x1 - x0, dy = y1 - y0;
    float len = std::sqrt(dx * dx + dy * dy);
    float nx = (len > 0.001f) ? (-dy / len * 0.55f) : 0.0f;
    float ny = (len > 0.001f) ? ( dx / len * 0.55f) : 0.55f;
    PsxVert a = make_v(x0 - nx, y0 - ny, 0, 0, r0, g0, b0);
    PsxVert b = make_v(x0 + nx, y0 + ny, 0, 0, r0, g0, b0);
    PsxVert c = make_v(x1 - nx, y1 - ny, 0, 0, r1, g1, b1);
    PsxVert d = make_v(x1 + nx, y1 + ny, 0, 0, r1, g1, b1);
    emit_quad(a, b, c, d, -1, 0, semi, abr, 0);
}

void apply_abr_blend(uint8_t abr)
{
    switch (abr & 3) {
    case 0:
        C3D_BlendingColor(0x80808080u);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_CONSTANT_ALPHA, GPU_CONSTANT_ALPHA, GPU_ONE, GPU_ZERO);
        break;
    case 1:
        C3D_BlendingColor(0xFFFFFFFFu);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ONE, GPU_ZERO);
        break;
    case 2:
        C3D_BlendingColor(0xFFFFFFFFu);
        C3D_AlphaBlend(GPU_BLEND_REVERSE_SUBTRACT, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ONE, GPU_ZERO);
        break;
    default:
        C3D_BlendingColor(0x40404040u);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_CONSTANT_ALPHA, GPU_ONE, GPU_ONE, GPU_ZERO);
        break;
    }
}

void set_opaque_blend()
{
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
    C3D_BlendingColor(0);
}

void set_clip_corner(uint32_t word, int base_x, int base_y, int wide, int hires_sx, int hires_sy, int &right, int &bottom)
{
    int x = (int)(word & 1023u);
    if (x >= 960) x -= 1024;
    x -= base_x;
    int y = (int)((word >> 10) & 511u) - base_y;
    if ((word >> 24) == 0xE3u) {
        int left = wide ? (-40 * hires_sx) : 0;
        g_clip_x = (int16_t)(x < left ? left : x);
        g_clip_y = (int16_t)(y < 0 ? 0 : y);
    } else {
        int limit_x = (wide ? 360 : 320) * hires_sx;
        int limit_y = 240 * hires_sy;
        right = x < limit_x ? x + 1 : limit_x;
        bottom = y < limit_y ? y + 1 : limit_y;
    }
    g_clip_w = (int16_t)(right > g_clip_x ? right - g_clip_x : 0);
    g_clip_h = (int16_t)(bottom > g_clip_y ? bottom - g_clip_y : 0);
}

inline int16_t s11(uint32_t v)
{
    v &= 0x7FFu;
    return (v & 0x400u) ? (int16_t)(v | 0xF800u) : (int16_t)v;
}

uint32_t offset_word(int16_t x, int16_t y)
{
    return ps1_gpu::kSetDrawingOffset << 24 | uint32_t(y & 0x7FF) << 11 | uint32_t(x & 0x7FF);
}

uint32_t texture_window_word(const RECT *window)
{
    if (!window) return 0;
    return ps1_gpu::kSetTextureWindow << 24 | uint32_t((window->y & 0xFF) >> 3) << 15 |
           uint32_t((window->x & 0xFF) >> 3) << 10 | uint32_t((-window->h & 0xFF) >> 3) << 5 |
           uint32_t((-window->w & 0xFF) >> 3);
}

void process_gp0_packet(const uint32_t *words, uint32_t len, int base_x, int base_y,
                        int hires_sx, int hires_sy, float &ox, float &oy, int &clip_right, int &clip_bottom)
{
    uint32_t pos = 1;
    while (pos <= len) {
        uint32_t w0 = words[pos];
        uint8_t cmd = (uint8_t)(w0 >> 24);
        if (cmd == 0x00 || cmd == 0x01) {
            pos++;
            continue;
        }
        if (cmd == 0xE1) {
            g_cur_tpage = (uint16_t)(w0 & 0xFFFFu);
            pos++;
            continue;
        }
        if (cmd == 0xE2) {
            g_window = w0 & 0xFFFFFu;
            g_last_tex_slot = -1;
            pos++;
            continue;
        }
        if (cmd == 0xE3 || cmd == 0xE4) {
            set_clip_corner(w0, base_x, base_y, g_3ds_widescreen, hires_sx, hires_sy, clip_right, clip_bottom);
            pos++;
            continue;
        }
        if (cmd == 0xE5) {
            int16_t dx = s11(w0);
            int16_t dy = s11(w0 >> 11);
            ox = (float)(dx - base_x + g_disp_env.screen.x);
            oy = (float)(dy - base_y + g_disp_env.screen.y);
            pos++;
            continue;
        }
        if (cmd == 0xE6 || cmd == 0x15) {
            /* Mask bit or Elysium SCREEN_RIPPLE_MARK */
            break;
        }
        if (cmd == 0x02 && pos + 2 <= len) {
            /* Fill rectangle */
            RECT r;
            r.x = (int16_t)(words[pos + 1] & 0xFFFFu);
            r.y = (int16_t)(words[pos + 1] >> 16);
            r.w = (int16_t)(words[pos + 2] & 0xFFFFu);
            r.h = (int16_t)(words[pos + 2] >> 16);
            ClearImage((ScreenRect *)&r, (uint8_t)(w0 & 0xFF), (uint8_t)((w0 >> 8) & 0xFF), (uint8_t)((w0 >> 16) & 0xFF));
            pos += 3;
            continue;
        }
        if (cmd == 0x80 && pos + 3 <= len) {
            /* VRAM-to-VRAM copy (DR_MOVE) */
            ScreenRect r;
            r.x = (int16_t)(words[pos + 1] & 0xFFFFu);
            r.y = (int16_t)(words[pos + 1] >> 16);
            int dx = (int)(int16_t)(words[pos + 2] & 0xFFFFu);
            int dy = (int)(int16_t)(words[pos + 2] >> 16);
            r.w = (int16_t)(words[pos + 3] & 0xFFFFu);
            r.h = (int16_t)(words[pos + 3] >> 16);
            MoveImage(&r, dx, dy);
            pos += 4;
            continue;
        }

        uint8_t semi = (cmd & 0x02) ? 1 : 0;
        uint8_t raw  = (cmd & 0x01) ? 1 : 0;
        uint8_t base = cmd & 0xFC;
        uint8_t r0 = (uint8_t)(w0 & 0xFF);
        uint8_t g0 = (uint8_t)((w0 >> 8) & 0xFF);
        uint8_t b0 = (uint8_t)((w0 >> 16) & 0xFF);

        auto wx = [&](uint32_t xy) -> float { return (float)(int32_t(xy << 21) >> 21) + ox; };
        auto wy = [&](uint32_t xy) -> float { return (float)(int32_t(xy << 5) >> 21) + oy; };

        if (base == 0x60 || base == 0x68 || base == 0x70 || base == 0x78) {
            if (pos + 1 > len) break;
            float x0 = wx(words[pos + 1]), y0 = wy(words[pos + 1]);
            float w = (base == 0x60 && pos + 2 <= len) ? (float)(int16_t)(words[pos + 2] & 0xFFFFu)
                      : (base == 0x68 ? 1.0f : (base == 0x70 ? 8.0f : 16.0f));
            float h = (base == 0x60 && pos + 2 <= len) ? (float)(int16_t)(words[pos + 2] >> 16) : w;
            if (g_3ds_widescreen && base == 0x60 && x0 <= 2.0f * hires_sx && (x0 + w) >= 318.0f * hires_sx) {
                x0 = -40.0f * hires_sx; w = 400.0f * hires_sx;
            }
            PsxVert v0 = make_v(x0, y0, 0, 0, r0, g0, b0);
            PsxVert v1 = make_v(x0 + w, y0, 0, 0, r0, g0, b0);
            PsxVert v2 = make_v(x0, y0 + h, 0, 0, r0, g0, b0);
            PsxVert v3 = make_v(x0 + w, y0 + h, 0, 0, r0, g0, b0);
            emit_quad(v0, v1, v2, v3, -1, 0, semi, (uint8_t)((g_cur_tpage >> 5) & 3), 0);
            break;
        }
        if (base == 0x64 || base == 0x74 || base == 0x7C) {
            if (pos + 2 > len) break;
            float x0 = wx(words[pos + 1]), y0 = wy(words[pos + 1]);
            uint32_t uvc = words[pos + 2];
            uint8_t u0b = (uint8_t)(uvc & 0xFF), v0b = (uint8_t)((uvc >> 8) & 0xFF);
            uint16_t clut = (uint16_t)(uvc >> 16);
            float w = (base == 0x64 && pos + 3 <= len) ? (float)(int16_t)(words[pos + 3] & 0xFFFFu)
                      : (base == 0x74 ? 8.0f : 16.0f);
            float h = (base == 0x64 && pos + 3 <= len) ? (float)(int16_t)(words[pos + 3] >> 16) : w;
            int slot = resolve_tex_slot(g_cur_tpage, clut, semi != 0);
            if (slot >= 0) {
                float u0 = ((float)u0b + 0.02f) * (1.0f / 256.0f), v0_t = ((float)v0b + 0.02f) * (1.0f / 256.0f);
                float u1 = ((float)u0b + w - 0.02f) * (1.0f / 256.0f), v1_t = ((float)v0b + h - 0.02f) * (1.0f / 256.0f);
                PsxVert p0 = make_v(x0,     y0,     u0, v0_t, r0, g0, b0);
                PsxVert p1 = make_v(x0 + w, y0,     u1, v0_t, r0, g0, b0);
                PsxVert p2 = make_v(x0,     y0 + h, u0, v1_t, r0, g0, b0);
                PsxVert p3 = make_v(x0 + w, y0 + h, u1, v1_t, r0, g0, b0);
                emit_quad(p0, p1, p2, p3, slot, raw, semi, (uint8_t)((g_cur_tpage >> 5) & 3), 1);
            }
            break;
        }
        if (base == 0x20 && pos + 3 <= len) {
            PsxVert v0 = make_v(wx(words[pos + 1]), wy(words[pos + 1]), 0, 0, r0, g0, b0);
            PsxVert v1 = make_v(wx(words[pos + 2]), wy(words[pos + 2]), 0, 0, r0, g0, b0);
            PsxVert v2 = make_v(wx(words[pos + 3]), wy(words[pos + 3]), 0, 0, r0, g0, b0);
            emit_tri(v0, v1, v2, -1, 0, semi, (uint8_t)((g_cur_tpage >> 5) & 3), 0);
            break;
        }
        if (base == 0x28 && pos + 4 <= len) {
            float x0 = wx(words[pos + 1]), x1 = wx(words[pos + 2]), x2 = wx(words[pos + 3]), x3 = wx(words[pos + 4]);
            if (g_3ds_widescreen && x0 == x2 && x1 == x3 && x0 <= 2.0f * hires_sx && x1 >= 318.0f * hires_sx) {
                x0 = x2 = -40.0f * hires_sx; x1 = x3 = 360.0f * hires_sx;
            }
            PsxVert v0 = make_v(x0, wy(words[pos + 1]), 0, 0, r0, g0, b0);
            PsxVert v1 = make_v(x1, wy(words[pos + 2]), 0, 0, r0, g0, b0);
            PsxVert v2 = make_v(x2, wy(words[pos + 3]), 0, 0, r0, g0, b0);
            PsxVert v3 = make_v(x3, wy(words[pos + 4]), 0, 0, r0, g0, b0);
            emit_quad(v0, v1, v2, v3, -1, 0, semi, (uint8_t)((g_cur_tpage >> 5) & 3), 0);
            break;
        }
        if (base == 0x30 && pos + 5 <= len) {
            uint32_t c1 = words[pos + 2], c2 = words[pos + 4];
            PsxVert v0 = make_v(wx(words[pos + 1]), wy(words[pos + 1]), 0, 0, r0, g0, b0);
            PsxVert v1 = make_v(wx(words[pos + 3]), wy(words[pos + 3]), 0, 0, c1 & 0xFF, (c1 >> 8) & 0xFF, (c1 >> 16) & 0xFF);
            PsxVert v2 = make_v(wx(words[pos + 5]), wy(words[pos + 5]), 0, 0, c2 & 0xFF, (c2 >> 8) & 0xFF, (c2 >> 16) & 0xFF);
            emit_tri(v0, v1, v2, -1, 0, semi, (uint8_t)((g_cur_tpage >> 5) & 3), 0);
            break;
        }
        if (base == 0x38 && pos + 7 <= len) {
            uint32_t c1 = words[pos + 2], c2 = words[pos + 4], c3 = words[pos + 6];
            float x0 = wx(words[pos + 1]), x1 = wx(words[pos + 3]), x2 = wx(words[pos + 5]), x3 = wx(words[pos + 7]);
            if (g_3ds_widescreen && x0 == x2 && x1 == x3 && x0 <= 2.0f * hires_sx && x1 >= 318.0f * hires_sx) {
                x0 = x2 = -40.0f * hires_sx; x1 = x3 = 360.0f * hires_sx;
            }
            PsxVert v0 = make_v(x0, wy(words[pos + 1]), 0, 0, r0, g0, b0);
            PsxVert v1 = make_v(x1, wy(words[pos + 3]), 0, 0, c1 & 0xFF, (c1 >> 8) & 0xFF, (c1 >> 16) & 0xFF);
            PsxVert v2 = make_v(x2, wy(words[pos + 5]), 0, 0, c2 & 0xFF, (c2 >> 8) & 0xFF, (c2 >> 16) & 0xFF);
            PsxVert v3 = make_v(x3, wy(words[pos + 7]), 0, 0, c3 & 0xFF, (c3 >> 8) & 0xFF, (c3 >> 16) & 0xFF);
            emit_quad(v0, v1, v2, v3, -1, 0, semi, (uint8_t)((g_cur_tpage >> 5) & 3), 0);
            break;
        }
        if (base == 0x24 && pos + 6 <= len) {
            uint16_t clut  = (uint16_t)(words[pos + 2] >> 16);
            uint16_t tpage = (uint16_t)(words[pos + 4] >> 16);
            g_cur_tpage = tpage;
            int slot = resolve_tex_slot(tpage, clut, semi != 0);
            if (slot >= 0) {
                uint8_t force_nearest = g_in_scene_ot ? 0 : 1;
                PsxVert v0 = make_v_tex(wx(words[pos + 1]), wy(words[pos + 1]), words[pos + 2] & 0xFF, (words[pos + 2] >> 8) & 0xFF, r0, g0, b0);
                PsxVert v1 = make_v_tex(wx(words[pos + 3]), wy(words[pos + 3]), words[pos + 4] & 0xFF, (words[pos + 4] >> 8) & 0xFF, r0, g0, b0);
                PsxVert v2 = make_v_tex(wx(words[pos + 5]), wy(words[pos + 5]), words[pos + 6] & 0xFF, (words[pos + 6] >> 8) & 0xFF, r0, g0, b0);
                emit_tri(v0, v1, v2, slot, raw, semi, (uint8_t)((tpage >> 5) & 3), force_nearest);
            }
            break;
        }
        if (base == 0x2C && pos + 8 <= len) {
            uint16_t clut  = (uint16_t)(words[pos + 2] >> 16);
            uint16_t tpage = (uint16_t)(words[pos + 4] >> 16);
            g_cur_tpage = tpage;
            int slot = resolve_tex_slot(tpage, clut, semi != 0);
            if (slot >= 0) {
                /* Force GPU_NEAREST on non-scene POLY_FT4 (curved skybox tiles, 2D UI/HUD) to prevent 1px seams when smooth_tex=1 */
                uint8_t force_nearest = g_in_scene_ot ? 0 : 1;
                PsxVert v0 = make_v_tex(wx(words[pos + 1]), wy(words[pos + 1]), words[pos + 2] & 0xFF, (words[pos + 2] >> 8) & 0xFF, r0, g0, b0);
                PsxVert v1 = make_v_tex(wx(words[pos + 3]), wy(words[pos + 3]), words[pos + 4] & 0xFF, (words[pos + 4] >> 8) & 0xFF, r0, g0, b0);
                PsxVert v2 = make_v_tex(wx(words[pos + 5]), wy(words[pos + 5]), words[pos + 6] & 0xFF, (words[pos + 6] >> 8) & 0xFF, r0, g0, b0);
                PsxVert v3 = make_v_tex(wx(words[pos + 7]), wy(words[pos + 7]), words[pos + 8] & 0xFF, (words[pos + 8] >> 8) & 0xFF, r0, g0, b0);
                emit_quad(v0, v1, v2, v3, slot, raw, semi, (uint8_t)((tpage >> 5) & 3), force_nearest);
            }
            break;
        }
        if (base == 0x34 && pos + 8 <= len) {
            uint16_t clut  = (uint16_t)(words[pos + 2] >> 16);
            uint16_t tpage = (uint16_t)(words[pos + 5] >> 16);
            uint32_t c1 = words[pos + 3], c2 = words[pos + 6];
            g_cur_tpage = tpage;
            int slot = resolve_tex_slot(tpage, clut, semi != 0);
            if (slot >= 0) {
                uint8_t force_nearest = g_in_scene_ot ? 0 : 1;
                PsxVert v0 = make_v_tex(wx(words[pos + 1]), wy(words[pos + 1]), words[pos + 2] & 0xFF, (words[pos + 2] >> 8) & 0xFF, r0, g0, b0);
                PsxVert v1 = make_v_tex(wx(words[pos + 4]), wy(words[pos + 4]), words[pos + 5] & 0xFF, (words[pos + 5] >> 8) & 0xFF, c1 & 0xFF, (c1 >> 8) & 0xFF, (c1 >> 16) & 0xFF);
                PsxVert v2 = make_v_tex(wx(words[pos + 7]), wy(words[pos + 7]), words[pos + 8] & 0xFF, (words[pos + 8] >> 8) & 0xFF, c2 & 0xFF, (c2 >> 8) & 0xFF, (c2 >> 16) & 0xFF);
                emit_tri(v0, v1, v2, slot, raw, semi, (uint8_t)((tpage >> 5) & 3), force_nearest);
            }
            break;
        }
        if (base == 0x3C && pos + 11 <= len) {
            uint16_t clut  = (uint16_t)(words[pos + 2] >> 16);
            uint16_t tpage = (uint16_t)(words[pos + 5] >> 16);
            uint32_t c1 = words[pos + 3], c2 = words[pos + 6], c3 = words[pos + 9];
            g_cur_tpage = tpage;
            int slot = resolve_tex_slot(tpage, clut, semi != 0);
            if (slot >= 0) {
                uint8_t force_nearest = g_in_scene_ot ? 0 : 1;
                PsxVert v0 = make_v_tex(wx(words[pos + 1]),  wy(words[pos + 1]),  words[pos + 2] & 0xFF,  (words[pos + 2] >> 8) & 0xFF,  r0, g0, b0);
                PsxVert v1 = make_v_tex(wx(words[pos + 4]),  wy(words[pos + 4]),  words[pos + 5] & 0xFF,  (words[pos + 5] >> 8) & 0xFF,  c1 & 0xFF, (c1 >> 8) & 0xFF, (c1 >> 16) & 0xFF);
                PsxVert v2 = make_v_tex(wx(words[pos + 7]),  wy(words[pos + 7]),  words[pos + 8] & 0xFF,  (words[pos + 8] >> 8) & 0xFF,  c2 & 0xFF, (c2 >> 8) & 0xFF, (c2 >> 16) & 0xFF);
                PsxVert v3 = make_v_tex(wx(words[pos + 10]), wy(words[pos + 10]), words[pos + 11] & 0xFF, (words[pos + 11] >> 8) & 0xFF, c3 & 0xFF, (c3 >> 8) & 0xFF, (c3 >> 16) & 0xFF);
                emit_quad(v0, v1, v2, v3, slot, raw, semi, (uint8_t)((tpage >> 5) & 3), force_nearest);
            }
            break;
        }
        if (cmd >= 0x40 && cmd < 0x60) {
            /* Lines & polylines (flat or Gouraud) */
            bool shaded = (cmd & 0x10) != 0;
            bool poly   = (cmd & 0x08) != 0;
            uint8_t abr = (uint8_t)((g_cur_tpage >> 5) & 3);
            if (!poly) {
                if (!shaded && pos + 2 <= len) {
                    emit_line_seg(wx(words[pos + 1]), wy(words[pos + 1]), r0, g0, b0,
                                  wx(words[pos + 2]), wy(words[pos + 2]), r0, g0, b0, semi, abr);
                } else if (shaded && pos + 3 <= len) {
                    uint32_t c1 = words[pos + 2];
                    emit_line_seg(wx(words[pos + 1]), wy(words[pos + 1]), r0, g0, b0,
                                  wx(words[pos + 3]), wy(words[pos + 3]), c1 & 0xFF, (c1 >> 8) & 0xFF, (c1 >> 16) & 0xFF, semi, abr);
                }
            } else if (!shaded && pos + 2 <= len) {
                float px = wx(words[pos + 1]), py = wy(words[pos + 1]);
                for (uint32_t k = pos + 2; k <= len; ++k) {
                    if ((words[k] & 0xF000F000u) == 0x50005000u) break;
                    float nx = wx(words[k]), ny = wy(words[k]);
                    emit_line_seg(px, py, r0, g0, b0, nx, ny, r0, g0, b0, semi, abr);
                    px = nx; py = ny;
                }
            } else if (shaded && pos + 3 <= len) {
                float px = wx(words[pos + 1]), py = wy(words[pos + 1]);
                uint8_t pr = r0, pg = g0, pb = b0;
                for (uint32_t k = pos + 2; k + 1 <= len; k += 2) {
                    if ((words[k] & 0xF000F000u) == 0x50005000u) break;
                    uint32_t c = words[k];
                    uint8_t nr = c & 0xFF, ng = (c >> 8) & 0xFF, nb = (c >> 16) & 0xFF;
                    float nx = wx(words[k + 1]), ny = wy(words[k + 1]);
                    emit_line_seg(px, py, pr, pg, pb, nx, ny, nr, ng, nb, semi, abr);
                    px = nx; py = ny; pr = nr; pg = ng; pb = nb;
                }
            }
            break;
        }
        break;
    }
}

}  // namespace

/* ---- Public 3DS GPU Lifecycle & Helpers ---- */
extern "C" {

void gpu_3ds_add_sleep_ticks(u64 ticks) { g_prof_slp_ticks += ticks; }

bool gpu_3ds_init(void)
{
    g_vert_capacity = MAX_PSX_VERTS;
    g_vbo_cap[0] = g_vbo_cap[1] = MAX_PSX_VERTS;
    g_vbo_idx = 0;
    g_vram_gen = 1;
    g_last_tex_slot = -1;
    std::memset(g_target_valid, 0, sizeof(g_target_valid));
    std::memset(g_vram, 0, sizeof(g_vram));
    std::memset(g_page_gen, 0, sizeof(g_page_gen));
    std::memset(g_clut_gen, 0, sizeof(g_clut_gen));
    std::memset(g_tex_cache, 0, sizeof(g_tex_cache));
    std::memset(g_tex_hash, -1, sizeof(g_tex_hash));
    g_tex_slot_cap = TEX_NORMAL_SLOTS;
    g_fps_window_tick = svcGetSystemTick();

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
    /* MML2 uses a 4096-entry scene OT (4x MML1's 1024); scale curve so convergence (0.0 px)
     * lands right on MegaMan (~otz 533) instead of pushing him deep behind the screen! */
    for (int i = 0; i < 4096; i++) {
        float norm = 1.0f - 1.0f / (1.0f + (float)i * 0.000625f);
        g_ot_depth_lut[i] = (norm - 0.25f) * 11.0f;
    }
    for (int i = 0; i <= 256; i++) {
        g_uv_lut[i] = ((float)i + 0.5f) * (1.0f / 256.0f);
        g_v_lut[i]  = 1.0f - g_uv_lut[i];
    }

    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2u)) {
        elysium_logf("ERR: C3D_Init failed (linearFree=%u KB)", (unsigned)(linearSpaceFree() / 1024u));
        return false;
    }
    g_c3d_ready = true;
    g_top_target = C3D_RenderTargetCreate(240, 400, GPU_RB_RGB8, (C3D_DEPTHTYPE)-1);
    g_top_right  = C3D_RenderTargetCreate(240, 400, GPU_RB_RGB8, (C3D_DEPTHTYPE)-1);
    g_bot_target = C3D_RenderTargetCreate(240, 320, GPU_RB_RGB8, (C3D_DEPTHTYPE)-1);
    if (!g_top_target || !g_top_right || !g_bot_target) {
        elysium_logf("ERR: C3D_RenderTargetCreate failed");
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

    /* Map [-40, 360] x [0, 240] onto 400x240 3DS top screen (1:1 pixel-sharp widescreen!) */
    Mtx_OrthoTilt(&g_proj_mtx, -40.0f, 360.0f, 240.0f, 0.0f, -1.0f, 1.0f, true);

    g_vbo_buf[0] = (PsxVert *)linearAlloc(MAX_PSX_VERTS * sizeof(PsxVert));
    g_vbo_buf[1] = (PsxVert *)linearAlloc(MAX_PSX_VERTS * sizeof(PsxVert));
    if (!g_vbo_buf[0] || !g_vbo_buf[1]) {
        elysium_logf("ERR: linearAlloc VBO failed");
        return false;
    }
    g_vbo = g_vbo_buf[0];

    if (FILE *df = std::fopen("sdmc:/3ds/RockManDash2/dump_frames.flag", "rb")) {
        g_dump_enabled = true;
        std::fclose(df);
    }

    if (g_botui.init(&g_shader_prog, g_u_proj, g_u_eye)) {
        g_botui.loadSettings(g_settings);
        apply_settings_to_runtime();
        g_botui.loadGameArt();
    }

    elysium_logf("PICA200 GPU initialized (400x240 3D top + 320x240 RockMan3DS BotUI, %d tex slots, linearFree=%u KB)",
                 g_tex_slot_cap, (unsigned)(linearSpaceFree() / 1024u));
    return true;
}

void botui_3ds_push_log(const char *line) { g_botui.pushLog(line); }
void gpu_3ds_restore_backlight(void) { g_botui.restoreBacklight(); }
void gpu_3ds_invalidate_botui(void) { g_botui.invalidate(); }

void gpu_3ds_tick_botui(void)
{
    using namespace od::rm2;
    HudSnapshot &s = g_hud_snap;
    int gm = g_gameplayState.gameMode;
    int menu = OpenGameplayMenu();
    if (gm <= 1) s.mode = MODE_TITLE;
    else if (menu != 0) s.mode = MODE_MENU;
    else if (PlayerHasControl()) s.mode = MODE_PLAY;
    else if (g_eventScene.flags != 0) s.mode = MODE_CUTSCENE;
    else s.mode = MODE_DIALOGUE;

    s.stage = g_gameplayState.location.bytes.stage;
    s.sub   = g_gameplayState.location.bytes.area;
    s.hp    = g_player.life;
    s.maxHp = g_player.maxLife;
    s.zenny = g_gameplayState.zenny;
    s.specialWeapon  = g_player.equippedSpecialWeapon;
    s.activeSpecial  = g_player.currentSpecialWeapon;
    s.specialAllowed = (g_player.specialWeaponAllowed != 0);
    s.canSwapArm     = (g_player.equippedSpecialWeapon > 1) && (s.mode == MODE_PLAY);
    s.canCallData    = (s.mode == MODE_PLAY) && (g_player.airborne == 0) && !g_call_data_active;
    s.energy         = g_player.specialWeaponEnergy;
    s.energyMax      = g_player.specialWeaponMaxEnergy;
    s.canteenLevel   = g_saveGameplayState.energyCanteenCharge;
    s.canteenMax     = g_saveGameplayState.energyCanteenCapacity;

    /* Live player coordinates in map-cell space */
    s.playerCellX  = float(g_player.position.components.x.parts.units) / 512.0f;
    s.playerCellZ  = float(g_player.position.components.z.parts.units) / 512.0f;
    s.playerYawRad = float(g_player.rotation.heading) * (3.14159265f / 2048.0f);

    /* Overall completion counters from real PS1 player inventory */
    int busterOwned = 0;
    for (int i = 0; i < 32; ++i) if (g_player.ownedBusterParts[i] != 0) ++busterOwned;
    int weaponsOwned = 0;
    for (int i = 2; i < 18; ++i) if (g_player.weaponLevels[i][0] != 0) ++weaponsOwned;
    s.checkDone[0] = busterOwned;  s.checkLimit[0] = 32;
    s.checkDone[1] = weaponsOwned; s.checkLimit[1] = 16;
    s.completionTotal = busterOwned + weaponsOwned;
    s.completionLimit = 48;

    s.fps          = g_3ds_fps_x10 / 10;
    s.linearFreeKB = int(linearSpaceFree() / 1024u);
    s.audioReady   = snd_3ds_is_ready();
    s.frameTick    = g_frame_count;

    rebuild_room_map_cache_if_needed();

    touchPosition tp{};
    hidTouchRead(&tp);
    BotActions act = g_botui.updateTouch(hidKeysDown(), hidKeysHeld(), hidKeysUp(), tp, s, g_settings);
    if (act.settingsChanged) {
        apply_settings_to_runtime();
        g_botui.saveSettings(g_settings);
    }
    if (act.swapArm && PlayerHasControl() && g_player.equippedSpecialWeapon > 1) {
        g_player.specialWeaponAllowed ^= 1;
    }
    if (act.callData && PlayerHasControl() && g_player.airborne == 0 && !g_call_data_active) {
        od::rm2::SaveSlotInfo slots[5];
        populate_call_data_slots(slots);
        g_botui.openCallData(slots);
        g_call_data_active = true;
        g_player.controlLock |= PLAYER_CONTROLS_LOCKED;
        elysium_logf("Call Data: opened native Save Anywhere slot picker (stage=%u area=%u)",
                     (unsigned)g_gameplayState.location.bytes.stage, (unsigned)g_gameplayState.location.bytes.area);
    }
    if (act.saveSlotReq >= 0 && act.saveSlotReq < 5 && g_call_data_active) {
        int slot = act.saveSlotReq;
        SaveData save{};
        FillSaveSlotSummary((uint8_t)slot, &save, g_gameplayState.playTime, 0);
        /* Ensure save.location is always valid (1..25) even when saving outside standard Data rooms */
        if (save.location == 0 || save.location > 25) {
            uint8_t st = g_gameplayState.location.bytes.stage;
            save.location = 1;
            for (int li = 0; li < 25; ++li) {
                if (g_saveLocationAreas[li].stage == st) {
                    save.location = (uint8_t)(li + 1);
                    break;
                }
            }
        }
        BuildSaveFileHeader(&save, (uint32_t *)&g_saveSummaryText);
        PackSaveData(&save);
        bool ok = false;
        if (VerifySaveChecksum(&save, 0) == 0) {
            game_data::write_save(slot, reinterpret_cast<const char *>(&save), sizeof(save));
            ok = (game_data::last_write_result() == game_data::WriteResult::kWritten);
        }
        od::rm2::SaveSlotInfo slots[5];
        populate_call_data_slots(slots);
        g_botui.updateCallDataSlots(slots, slot, ok);
        elysium_logf("Call Data: Save Anywhere slot %d %s (stage=%u area=%u loc=%u)",
                     slot + 1, ok ? "OK" : "FAILED",
                     (unsigned)save.stage, (unsigned)save.area, (unsigned)save.location);
    }
    uint16_t pulse = act.padPulse;
    if (act.equipJump != od::rm2::JUMP_NONE && PlayerHasControl()) {
        pulse |= 1u; /* PSX_SELECT opens MML2 Sub-Screen */
    }
    pad_3ds_apply_bot_actions(act.touchCamDx, pulse, act.centerCam,
                              g_settings.btnPreset, g_settings.shoulderMode,
                              g_settings.invertCamX, g_settings.lockonToggle, g_settings.gyroAim);
}

void gpu_3ds_post_update(void)
{
    if (!g_call_data_active) return;
    if (g_gameplayState.gameMode != 3 || !g_botui.isCallDataOpen()) {
        g_botui.closeCallData();
        g_call_data_active = false;
        g_player.controlLock &= (uint8_t)~PLAYER_CONTROLS_LOCKED;
        elysium_logf("Call Data: closed Save Anywhere cleanly");
    }
}

void gpu_3ds_shutdown(void)
{
    if (!g_c3d_ready) return;
    g_botui.shutdown();
    if (g_batches != g_initial_batches) std::free(g_batches);
    g_batches = g_initial_batches;
    for (int i = 0; i < TEX_CACHE_SLOTS; i++) {
        if (g_tex_cache[i].inited) { C3D_TexDelete(&g_tex_cache[i].tex); g_tex_cache[i].inited = 0; }
    }
    if (g_vbo_buf[0]) { linearFree(g_vbo_buf[0]); g_vbo_buf[0] = nullptr; }
    if (g_vbo_buf[1]) { linearFree(g_vbo_buf[1]); g_vbo_buf[1] = nullptr; }
    if (g_vshader_dvlb) { shaderProgramFree(&g_shader_prog); DVLB_Free(g_vshader_dvlb); g_vshader_dvlb = nullptr; }
    if (g_bot_target) { C3D_RenderTargetDelete(g_bot_target); g_bot_target = nullptr; }
    if (g_top_right)  { C3D_RenderTargetDelete(g_top_right);  g_top_right = nullptr; }
    if (g_top_target) { C3D_RenderTargetDelete(g_top_target); g_top_target = nullptr; }
    C3D_Fini();
    g_c3d_ready = false;
}

void gpu_3ds_upload_vram(int x, int y, int w, int h, const uint16_t *pixels)
{
    RECT r{(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
    LoadImage(&r, (unsigned long *)pixels);
}

/* ---- PS1 Library Graphics API (answered directly by PICA200) ---- */
long SetVideoMode(long mode) { int32_t prev = g_video_mode; g_video_mode = (int32_t)mode; return prev; }
int GetVideoMode(void) { return g_video_mode; }

DRAWENV *SetDefDrawEnv(DRAWENV *env, int x, int y, int width, int height)
{
    env->clip.x = (int16_t)x; env->clip.y = (int16_t)y;
    env->clip.w = (int16_t)width; env->clip.h = (int16_t)height;
    env->tw = {0, 0, 0, 0};
    env->r0 = env->g0 = env->b0 = 0;
    env->dtd = 1;
    env->dfe = height < (GetVideoMode() == 0 ? 257 : 289);
    env->ofs[0] = (int16_t)x; env->ofs[1] = (int16_t)y;
    env->tpage = (uint16_t)(ps1_gpu::k4BitColors | ps1_gpu::texture_page(640, 0));
    env->isbg = 0;
    return env;
}

DISPENV *SetDefDispEnv(DISPENV *env, int x, int y, int width, int height)
{
    env->disp.x = (int16_t)x; env->disp.y = (int16_t)y;
    env->disp.w = (int16_t)width; env->disp.h = (int16_t)height;
    env->screen = {0, 0, 0, 0};
    env->isrgb24 = env->isinter = env->pad1 = env->pad0 = 0;
    return env;
}

DISPENV *PutDispEnv(DISPENV *env) { if (env) g_disp_env = *env; return env; }
void PutDrawEnv(const void *drawing) { if (drawing) g_draw_env = *(const DRAWENV *)drawing; }

void SetDrawArea(DR_AREA *packet, RECT *area)
{
    setlen(packet, 2);
    packet->code[0] = ps1_gpu::area_corner_word(ps1_gpu::kSetAreaTopLeft, area->x, area->y);
    packet->code[1] = ps1_gpu::area_corner_word(ps1_gpu::kSetAreaBottomRight,
                                                int16_t(area->x + area->w - 1), int16_t(area->y + area->h - 1));
}

void SetDrawOffset(DR_OFFSET *packet, unsigned short *offset)
{
    setlen(packet, 2);
    packet->code[0] = offset_word((int16_t)offset[0], (int16_t)offset[1]);
    packet->code[1] = 0;
}

void SetDrawTPage(DR_TPAGE *packet, int drawOnDisplay, int dither, int tpage)
{
    setDrawTPage(packet, drawOnDisplay, dither, tpage);
}

void SetDrawMode(DR_MODE *mode, int dfe, int dtd, int tpage, RECT *window)
{
    setlen(mode, 2);
    mode->code[0] = _get_mode(dfe, dtd, tpage);
    mode->code[1] = texture_window_word(window);
}

uint16_t GetTPage(int format, int blend, int x, int y) { return (uint16_t)getTPage(format, blend, x, y); }
uint16_t GetClut(int x, int y) { return (uint16_t)getClut(x, y); }

void SetDrawMove(DR_MOVE *packet, RECT *rect, int x, int y)
{
    const int count = (rect->w == 0 || rect->h == 0) ? 0 : 5;
    packet->code[0] = ps1_gpu::kClearTextureCache << 24;
    packet->code[1] = ps1_gpu::kCopyRectangle << 24;
    setlen(packet, count);
    packet->code[2] = uint16_t(rect->x) | uint32_t(uint16_t(rect->y)) << 16;
    packet->code[3] = uint32_t(y) << 16 | (uint32_t(x) & 0xFFFFu);
    packet->code[4] = uint16_t(rect->w) | uint32_t(uint16_t(rect->h)) << 16;
}

void AddPrim(void *ot, void *packet) { addPrim(ot, packet); }

unsigned long *ClearOTagR(unsigned long *ordering_table, int count)
{
    uint32_t *place = reinterpret_cast<uint32_t *>(ordering_table) + count - 1;
    for (; count > 1; --count, --place) {
        *place = PACKET_LINK(place - 1);
    }
    *place = PACKET_LIST_END;
    return ordering_table;
}

int DrawSync(int) { return 0; }
void SetDispMask(int enabled) { g_disp_mask = (enabled != 0); }
int DisplayShown(void) { return g_disp_mask ? 1 : 0; }
int ResetGraph(int) { return 0; }
int ResetCallback(void) { return 0; }
int StopCallback(void) { return 0; }
int VSyncCallback(void (*)(void)) { return 0; }
void BeginFrameBuild(void) {}
void BeginFrameDraws(void) {}
void ReportFrameNotDrawn(int) {}

int LoadImage(RECT *recp, unsigned long *p)
{
    if (!recp || !p || recp->w <= 0 || recp->h <= 0) return 0;
    const uint16_t *src = reinterpret_cast<const uint16_t *>(p);
    int x0 = recp->x, y0 = recp->y, w = recp->w, h = recp->h;
    int bx0 = (x0 & 1023) >> 4, bx1 = ((x0 + w - 1) & 1023) >> 4;
    int changed = 0;
    uint32_t ymask[2] = {0u, 0u};
    for (int dy = 0; dy < h; dy++) {
        int vy = (y0 + dy) & 511;
        uint16_t *dst_row = g_vram[vy];
        const uint16_t *src_row = src + dy * w;
        int row_changed = 0;
        if (x0 >= 0 && x0 + w <= 1024) {
            if (std::memcmp(&dst_row[x0], src_row, (size_t)w * 2u) != 0) {
                std::memcpy(&dst_row[x0], src_row, (size_t)w * 2u);
                row_changed = 1;
            }
        } else {
            for (int dx = 0; dx < w; dx++) {
                int vx = (x0 + dx) & 1023;
                if (dst_row[vx] != src_row[dx]) { dst_row[vx] = src_row[dx]; row_changed = 1; }
            }
        }
        if (row_changed) {
            changed = 1;
            ymask[vy >> 8] |= (1u << ((vy & 255) >> 3));
            if (bx0 <= bx1) { for (int bx = bx0; bx <= bx1; bx++) g_clut_gen[vy][bx & 63]++; }
            else { for (int bx = 0; bx < 64; bx++) g_clut_gen[vy][bx]++; }
        }
    }
    if (changed) {
        g_vram_gen++;
        g_last_tex_slot = -1;
        int px0 = (x0 & 1023) >> 6, px1 = ((x0 + w - 1) & 1023) >> 6;
        uint16_t px_mask = 0;
        if (px0 <= px1) { for (int px = px0; px <= px1; px++) px_mask |= (uint16_t)(1u << (px & 15)); }
        else px_mask = 0xFFFFu;
        for (int r = 0; r < 2; r++) {
            if (!ymask[r]) continue;
            for (int px = 0; px < 16; px++) if (px_mask & (1u << px)) g_page_gen[r][px]++;
            notify_tex_cache_dirty_pages(r, px_mask, ymask[r]);
        }
    }
    return 0;
}

int LoadImage2(RECT *rect, unsigned long *pixels) { return LoadImage(rect, pixels); }

int StoreImage2(RECT *recp, unsigned long *p)
{
    if (!recp || !p || recp->w <= 0 || recp->h <= 0) return 0;
    uint16_t *dst = reinterpret_cast<uint16_t *>(p);
    int x0 = recp->x, y0 = recp->y, w = recp->w, h = recp->h;
    for (int dy = 0; dy < h; dy++) {
        int vy = (y0 + dy) & 511;
        for (int dx = 0; dx < w; dx++) dst[dy * w + dx] = g_vram[vy][(x0 + dx) & 1023];
    }
    return 0;
}

int MoveImage(ScreenRect *rect, int x, int y)
{
    if (!rect || rect->w <= 0 || rect->h <= 0 || rect->w > 1024 || rect->h > 512) return 0;
    int w = rect->w, h = rect->h;
    /* Visible framebuffer readback for screen-capture effects (sub-screen freeze, ripples, warps),
     * carried over directly from RockMan3DS psx_gpu.c */
    int sx = rect->x - g_disp_env.disp.x;
    int sy = rect->y - g_disp_env.disp.y;
    if (g_target_valid[0] && g_disp_mask && g_disp_env.disp.w == 320 && g_disp_env.disp.h == 240 &&
        sx >= 0 && sy >= 0 && sx + w <= 320 && sy + h <= 240 &&
        rect->x >= 0 && rect->y >= 0 && rect->x + w <= 1024 && rect->y + h <= 512) {
        const u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, nullptr, nullptr);
        if (fb && gfxGetScreenFormat(GFX_TOP) == GSP_BGR8_OES) {
            for (int row = 0; row < h; ++row) {
                for (int col = 0; col < w; ++col) {
                    const u8 *pixel = fb + 3 * ((40 + sx + col) * 240 + 239 - sy - row);
                    g_vram[rect->y + row][rect->x + col] = rgb888_to_psx555(pixel[2], pixel[1], pixel[0]);
                }
            }
            mark_vram_rect_dirty(rect->x, rect->y, w, h);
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

int MoveImage2(ScreenRect *rect, int x, int y) { return MoveImage(rect, x, y); }

int ClearImage(ScreenRect *rect, uint8_t r, uint8_t g, uint8_t b)
{
    if (!rect || rect->w <= 0 || rect->h <= 0) return 0;
    uint16_t c = rgb888_to_psx555(r, g, b);
    int x0 = std::max(0, (int)rect->x), y0 = std::max(0, (int)rect->y);
    int x1 = std::min(1024, (int)(rect->x + rect->w)), y1 = std::min(512, (int)(rect->y + rect->h));
    int changed = 0;
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            if (g_vram[y][x] != c) { g_vram[y][x] = c; changed = 1; }
        }
    }
    if (changed) mark_vram_rect_dirty(x0, y0, x1 - x0, y1 - y0);
    return 0;
}

int FrameDrawsNothing(const DrawBuffer *buffer)
{
    const uint32_t *packet = &buffer->orderingTable[7];
    for (int n = 0; packet && n < 65536; ++n) {
        if ((packet[0] >> 24) != 0) return 0;
        uint32_t link = packet[0] & 0xFFFFFFu;
        if (link == PACKET_LIST_END) break;
        packet = (const uint32_t *)PacketAt(link);
    }
    return 1;
}

void DrawFrame(const DrawBuffer *buffer, int, float)
{
    u64 t_enter = svcGetSystemTick();
    if (g_prof_last_end_tick != 0) {
        g_prof_sim_ticks += t_enter - g_prof_last_end_tick;
    }

    g_vbo_idx ^= 1;
    g_vbo = g_vbo_buf[g_vbo_idx];
    g_vert_capacity = g_vbo_cap[g_vbo_idx];
    g_frame_began = false;

    float slider = g_3ds_stereo_enabled ? osGet3DSliderState() : 0.0f;
    bool stereo_on = (slider > 0.01f);

    g_tex_alloc_blocked = false;
    ++g_pass;
    g_cur_tpage = g_draw_env.tpage;
    g_window = texture_window(&g_draw_env.tw);
    g_last_tex_slot = -1;
    g_cur_verts = 0;
    g_cur_batches = 0;

    int base_x = g_draw_env.clip.x;
    int base_y = g_draw_env.clip.y;
    int fb_w = (g_draw_env.clip.w > 0) ? g_draw_env.clip.w : 320;
    int fb_h = (g_draw_env.clip.h > 0) ? g_draw_env.clip.h : 240;
    int hires_sx = std::max(1, fb_w / 320);
    int hires_sy = std::max(1, fb_h / 240);
    float ox = (float)(g_draw_env.ofs[0] - base_x + g_disp_env.screen.x);
    float oy = (float)(g_draw_env.ofs[1] - base_y + g_disp_env.screen.y);
    g_clip_x = 0; g_clip_y = 0;
    g_clip_w = (int16_t)fb_w;
    g_clip_h = (int16_t)fb_h;
    int clip_right = g_clip_w, clip_bottom = g_clip_h;
    g_cur_stereo_depth = 0.0f;

    /* Update projection for 320x240 normal or 640x480 hi-res PS1 screens (Capcom logo / Title) */
    C3D_Mtx frame_proj;
    Mtx_OrthoTilt(&frame_proj, -40.0f * hires_sx, 360.0f * hires_sx, 240.0f * hires_sy, 0.0f, -1.0f, 1.0f, true);

    const uint32_t *scene0 = SceneOrderingTable(0);
    const uint32_t *scene1 = SceneOrderingTable(1);
    const int scene_depths = SceneDepths();
    const uint32_t scene0_place = PacketPlace(scene0);
    const uint32_t scene1_place = PacketPlace(scene1);
    const uint32_t *pl0 = (const uint32_t *)&g_playerOrderingTables[0][0];
    const uint32_t *pl1 = (const uint32_t *)&g_playerOrderingTables[1][0];

    uint32_t prims = 0;
    g_in_scene_ot = false;
    uint32_t last_scene_idx = 0;
    const uint32_t *packet = &buffer->orderingTable[7];
    for (uint32_t guard = 0; packet && guard < 131072u; ++guard) {
        uint32_t tag = packet[0];
        uint32_t len = tag >> 24;
        uint32_t next_link = tag & 0xFFFFFFu;

        if (len == 0) {
            /* Fast empty-OT bucket skip for the 4096-entry 3D scene table */
            if (packet >= scene0 && packet < scene0 + scene_depths) {
                uint32_t idx = (uint32_t)(packet - scene0);
                while (idx > 0 && next_link == scene0_place + idx - 1u) {
                    const uint32_t *prev = packet - 1;
                    if ((prev[0] >> 24) != 0) break;
                    packet = prev;
                    idx--;
                    next_link = packet[0] & 0xFFFFFFu;
                }
                g_in_scene_ot = true;
                last_scene_idx = std::min<uint32_t>(idx, 4095u);
                g_cur_stereo_depth = stereo_on ? g_ot_depth_lut[last_scene_idx] : 0.0f;
            } else if (packet >= scene1 && packet < scene1 + scene_depths) {
                uint32_t idx = (uint32_t)(packet - scene1);
                while (idx > 0 && next_link == scene1_place + idx - 1u) {
                    const uint32_t *prev = packet - 1;
                    if ((prev[0] >> 24) != 0) break;
                    packet = prev;
                    idx--;
                    next_link = packet[0] & 0xFFFFFFu;
                }
                g_in_scene_ot = true;
                last_scene_idx = std::min<uint32_t>(idx, 4095u);
                g_cur_stereo_depth = stereo_on ? g_ot_depth_lut[last_scene_idx] : 0.0f;
            } else if ((packet >= pl0 && packet < pl0 + 512) || (packet >= pl1 && packet < pl1 + 512)) {
                /* Player OT buckets are spliced directly into SceneOT[z + k]: keep exact scene Z-depth */
                g_cur_stereo_depth = (stereo_on && g_in_scene_ot) ? g_ot_depth_lut[last_scene_idx] : 0.0f;
            } else {
                g_in_scene_ot = false;
                g_cur_stereo_depth = 0.0f;
            }
        } else {
            prims++;
            process_gp0_packet(packet, len, base_x, base_y, hires_sx, hires_sy, ox, oy, clip_right, clip_bottom);
        }

        if (next_link == PACKET_LIST_END) break;
        packet = (const uint32_t *)PacketAt(next_link);
    }

    g_frame_count++;
    if (g_c3d_ready) {
        if (g_cur_verts > 0) {
            GSPGPU_FlushDataCache(g_vbo, g_cur_verts * sizeof(PsxVert));
        }
        u64 t_after_ot = svcGetSystemTick();
        g_prof_ot_ticks += t_after_ot - t_enter;

        ensure_frame_began();
        u64 t_sub0 = svcGetSystemTick();

        uint32_t clear_rgb = 0; // GPU_RB_RGB8 has no alpha byte.
        if (g_disp_mask && g_draw_env.isbg) {
            clear_rgb = ((uint32_t)g_draw_env.r0 << 16) | ((uint32_t)g_draw_env.g0 << 8) |
                        g_draw_env.b0;
        }

        int num_eyes = stereo_on ? 2 : 1;
        int disp_h = (g_disp_env.disp.h > 0) ? (g_disp_env.disp.h / hires_sy) : 240;
        int disp_w = (g_disp_env.disp.w > 0) ? (g_disp_env.disp.w / hires_sx) : 320;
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
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_u_proj, &frame_proj);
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

                int bound_slot = -2, bound_nearest = -1;
                int16_t prev_cx = -32768, prev_cy = -32768, prev_cw = -1, prev_ch = -1;
                int sc_empty = 0;
                int last_sc_l = -1, last_sc_b = -1, last_sc_r = -1, last_sc_t = -1;
                int last_env_mode = -1, last_alpha_mode = -1, last_blend_mode = -1;

                for (uint32_t i = 0; i < g_cur_batches; i++) {
                    const DrawBatch &b = g_batches[i];
                    if (b.clip_x != prev_cx || b.clip_y != prev_cy || b.clip_w != prev_cw || b.clip_h != prev_ch) {
                        prev_cx = b.clip_x; prev_cy = b.clip_y; prev_cw = b.clip_w; prev_ch = b.clip_h;
                        int cx = b.clip_x / hires_sx, cy = b.clip_y / hires_sy;
                        int cw = (b.clip_w + hires_sx - 1) / hires_sx, ch = (b.clip_h + hires_sy - 1) / hires_sy;
                        int sc_left  = 240 - (cy + ch);
                        int sc_right = 240 - cy;
                        int sc_bottom, sc_top;
                        if (g_3ds_widescreen) {
                            if (cx == 0 && cw >= 320) { sc_bottom = 0; sc_top = 400; }
                            else { sc_bottom = 40 + cx; sc_top = 40 + (cx + cw); }
                            sc_bottom = std::max(0, sc_bottom);
                            sc_top    = std::min(400, sc_top);
                        } else {
                            sc_bottom = std::max(40, 40 + cx);
                            sc_top    = std::min(360, 40 + cx + cw);
                        }
                        if (sc_left < min_sc_l) sc_left = min_sc_l;
                        if (sc_top > max_sc_t) sc_top = max_sc_t;
                        sc_left  = std::max(0, sc_left);
                        sc_right = std::min(240, sc_right);
                        sc_empty = (sc_left >= sc_right || sc_bottom >= sc_top);
                        if (!sc_empty && (sc_left != last_sc_l || sc_bottom != last_sc_b ||
                                          sc_right != last_sc_r || sc_top != last_sc_t)) {
                            C3D_SetScissor(GPU_SCISSOR_NORMAL, (u32)sc_left, (u32)sc_bottom, (u32)sc_right, (u32)sc_top);
                            last_sc_l = sc_left; last_sc_b = sc_bottom; last_sc_r = sc_right; last_sc_t = sc_top;
                        }
                    }
                    if (sc_empty) continue;

                    if (b.tex_slot >= 0) {
                        TexCacheEntry *te = &g_tex_cache[b.tex_slot];
                        int want_nearest = (b.nearest || b.semi || !g_3ds_smooth_tex) ? 1 : 0;
                        if (bound_slot != b.tex_slot || bound_nearest != want_nearest) {
                            uint8_t want_flt = want_nearest ? 0 : 1;
                            if (te->cur_filter != want_flt) {
                                GPU_TEXTURE_FILTER_PARAM flt = want_nearest ? GPU_NEAREST : GPU_LINEAR;
                                C3D_TexSetFilter(&te->tex, flt, flt);
                                te->cur_filter = want_flt;
                            }
                            C3D_TexBind(0, &te->tex);
                            bound_slot = b.tex_slot;
                            bound_nearest = want_nearest;
                        }
                        int want_env = b.raw_tex ? 1 : 2;
                        if (last_env_mode != want_env) {
                            C3D_TexEnv *env = C3D_GetTexEnv(0);
                            C3D_TexEnvInit(env);
                            if (b.raw_tex) {
                                C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0);
                                C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
                                C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                            } else {
                                C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR);
                                C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
                                C3D_TexEnvScale(env, C3D_RGB, GPU_TEVSCALE_2);
                                C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0);
                                C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
                            }
                            last_env_mode = want_env;
                        }
                        if (!b.semi) {
                            if (last_alpha_mode != 1) { C3D_AlphaTest(true, GPU_GREATER, 63); last_alpha_mode = 1; }
                            if (last_blend_mode != 0) { set_opaque_blend(); last_blend_mode = 0; }
                            C3D_DrawArrays(GPU_TRIANGLES, (int)b.first_vert, (int)b.vert_count);
                        } else {
                            if (te->has_opaque) {
                                if (last_alpha_mode != 2) { C3D_AlphaTest(true, GPU_GREATER, 128); last_alpha_mode = 2; }
                                if (last_blend_mode != 0) { set_opaque_blend(); last_blend_mode = 0; }
                                C3D_DrawArrays(GPU_TRIANGLES, (int)b.first_vert, (int)b.vert_count);
                            }
                            if (te->has_stp) {
                                if (last_alpha_mode != 3) { C3D_AlphaTest(true, GPU_EQUAL, 128); last_alpha_mode = 3; }
                                int want_blend = 1 + (b.abr & 3);
                                if (last_blend_mode != want_blend) { apply_abr_blend(b.abr); last_blend_mode = want_blend; }
                                C3D_DrawArrays(GPU_TRIANGLES, (int)b.first_vert, (int)b.vert_count);
                            }
                        }
                    } else {
                        if (last_env_mode != 0) {
                            C3D_TexEnv *env = C3D_GetTexEnv(0);
                            C3D_TexEnvInit(env);
                            C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR);
                            C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
                            C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                            last_env_mode = 0;
                        }
                        if (last_alpha_mode != 0) { C3D_AlphaTest(false, GPU_ALWAYS, 0); last_alpha_mode = 0; }
                        int want_blend = b.semi ? (1 + (b.abr & 3)) : 0;
                        if (last_blend_mode != want_blend) {
                            if (b.semi) apply_abr_blend(b.abr);
                            else set_opaque_blend();
                            last_blend_mode = want_blend;
                        }
                        C3D_DrawArrays(GPU_TRIANGLES, (int)b.first_vert, (int)b.vert_count);
                    }
                }
                C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
                set_opaque_blend();
            }
        }
        g_prof_sub_ticks += svcGetSystemTick() - t_sub0;

        /* Render 1:1 RockMan3DS native bottom-screen touch UI */
        g_botui.render(g_bot_target, slider, g_hud_snap, g_settings);
        C3D_FrameEnd(0);

        if (g_dump_enabled && (g_frame_count == 60 || g_frame_count == 420 || g_frame_count == 650)) {
            gspWaitForVBlank();
            char path[160];
            std::snprintf(path, sizeof(path), "sdmc:/3ds/RockManDash2/frame_%04u.bmp", (unsigned)g_frame_count);
            dump_fb_bmp(GFX_TOP, 400, 240, path);
            if (g_frame_count == 420) {
                dump_fb_bmp(GFX_BOTTOM, 320, 240, "sdmc:/3ds/RockManDash2/bot_frame_0420.bmp");
            }
        }
    }

    g_fps_window_frames++;
    u64 now_fps = svcGetSystemTick();
    u64 dt_fps = now_fps - g_fps_window_tick;
    if (dt_fps >= SYSCLOCK_ARM11 / 2) {
        g_3ds_fps_x10 = (int)(((u64)g_fps_window_frames * SYSCLOCK_ARM11 * 10u) / dt_fps);
        if (g_3ds_fps_x10 > 600) g_3ds_fps_x10 = 600;
        g_fps_window_frames = 0;
        g_fps_window_tick = now_fps;
    }

    g_prof_frames++;
    g_prof_last_end_tick = svcGetSystemTick();

    if (g_frame_count <= 5 || (g_frame_count % 60) == 0) {
        uint32_t nf = g_prof_frames ? g_prof_frames : 1u;
        u64 pure_sim = (g_prof_sim_ticks > g_prof_slp_ticks) ? (g_prof_sim_ticks - g_prof_slp_ticks) : 0ULL;
        unsigned ms_sim = (unsigned)((pure_sim          * 10000ULL) / ((u64)SYSCLOCK_ARM11 * nf));
        unsigned ms_slp = (unsigned)((g_prof_slp_ticks  * 10000ULL) / ((u64)SYSCLOCK_ARM11 * nf));
        unsigned ms_ot  = (unsigned)((g_prof_ot_ticks   * 10000ULL) / ((u64)SYSCLOCK_ARM11 * nf));
        unsigned ms_syn = (unsigned)((g_prof_sync_ticks * 10000ULL) / ((u64)SYSCLOCK_ARM11 * nf));
        unsigned ms_sub = (unsigned)((g_prof_sub_ticks  * 10000ULL) / ((u64)SYSCLOCK_ARM11 * nf));
        g_prof_sim_ticks = g_prof_slp_ticks = g_prof_ot_ticks = g_prof_sync_ticks = g_prof_sub_ticks = 0;
        g_prof_frames = 0;
        unsigned ms_gpu = (unsigned)(C3D_GetDrawingTime() * 10.0f);
        uint32_t ablk = 0, axa = 0, aund = 0;
        snd_3ds_get_stats(&ablk, &axa, &aund);
        elysium_logf("FRAME %u [mode=%u st=%u ar=%u]: %d.%dfps prims=%u batches=%u verts=%u tex_up=%u mem=%uKB t(sim=%u.%u ot=%u.%u syn=%u.%u sub=%u.%u gpu=%u.%u slp=%u.%u) snd(blk=%u xa=%u und=%u)",
                     (unsigned)g_frame_count, (unsigned)g_gameplayState.gameMode,
                     (unsigned)g_gameplayState.location.bytes.stage, (unsigned)g_gameplayState.location.bytes.area,
                     g_3ds_fps_x10 / 10, g_3ds_fps_x10 % 10,
                     (unsigned)prims, (unsigned)g_cur_batches, (unsigned)g_cur_verts, (unsigned)g_tex_uploads,
                     (unsigned)(linearSpaceFree() / 1024u),
                     ms_sim / 10, ms_sim % 10, ms_ot / 10, ms_ot % 10, ms_syn / 10, ms_syn % 10,
                     ms_sub / 10, ms_sub % 10, ms_gpu / 10, ms_gpu % 10, ms_slp / 10, ms_slp % 10,
                     (unsigned)ablk, (unsigned)axa, (unsigned)aund);
    }
}

}  // extern "C"
