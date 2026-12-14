#include "checkpoint_version.h"
#include "legends3ds/gameplay_gates.h"
#include "legends3ds/source_palette_c0.h"
#include "legends3ds/source_scene_face.h"
#include <3ds.h>
#include <citro3d.h>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "vshader0143_shbin.h"
#include "vshader_uv_shbin.h"
#include "legends3ds/l3map.h"
#include "legends3ds/area_package.h"
#include "legends3ds/map_initialization.h"
#include "legends3ds/st00_render.h"
#include "legends3ds/pbd_model.h"
#include "legends3ds/player_composition.h"
#include "legends3ds/pbd_animation.h"
#include "legends3ds/player_pose.h"
#include "legends3ds/visual_bridge.h"
#include "legends3ds/reference_tables.h"
#include "legends3ds/source_profile_class60_06.h"
#include "legends3ds/source_arm_set.h"
#include "legends3ds/source_event_pipeline.h"
#include "legends3ds/source_event_package.h"
#include "legends3ds/source_event_command_package.h"
#include "legends3ds/scene_e0.h"
#include "legends3ds/scene_e0_material.h"
#include "legends3ds/source_scene_actor40.h"
#include "legends3ds/source_reaction_profile.h"
#include "legends3ds/source_scene_view.h"
#include "legends3ds/source_hit_proxy.h"
#include "legends3ds/child_runtime.h"
#include "legends3ds/source_rng_service.h"
#include "legends3ds/source_player_pose.h"
#include "legends3ds/source_buster_profile.h"
#include "legends3ds/runtime_session.h"
#include "legends3ds/pad_shoulder_look.h"
#include "legends3ds/source_save_screen.h"
#include "legends3ds/source_stage_load.h"
#include "legends3ds/source_game_over.h"
#include "legends3ds/runtime_animation.h"
#include "legends3ds/frontend_title.h"
#include "legends3ds/source_intro_crawl.h"
#include "legends3ds/source_attract_event10.h"
#include "legends3ds/frontend_servbots.h"
#include "legends3ds/mml_message_window.h"
#include "legends3ds/subscreen_menu.h"
#include "legends3ds/message_window_raster.h"
#include "legends3ds/source_gameplay_camera.h"
#include "legends3ds/gameplay_clock.h"
#include "legends3ds/actor_runtime.h"
#include "legends3ds/actor_detection_preparation.h"
#include "legends3ds/actor_detection_profile.h"
#include "legends3ds/actor_material.h"
#include "legends3ds/tutorial_runtime.h"
#include "legends3ds/bottom_map.h"
#include "legends3ds/material_cache.h"
#include "legends3ds/ctr_texture_layout.h"
#include "mml_renderer_recovery.h"
#include "mml_runtime_diag_v2.h"
#include "hardware_test.h"
#include "native_xa_audio.h"
#include "native_voice.h"
#include "native_sfx.h"
#include "native_music.h"
#include "legends3ds/source_camera.h"
#include "legends3ds/source_player_buster.h"
#include "legends3ds/source_player_fire.h"
#include "mockup_hud.h"
#include "legends3ds/render/terrain_visibility.h"
#include "legends3ds/render/psx_gpu.h"
#include <unordered_map>
#include "legends3ds/render/terrain_cell_visibility.h"
#include "legends3ds/source_gate_e007.h"
#include "legends3ds/source_target_e008.h"
#include "legends3ds/player_contact_runtime.h"
#include "legends3ds/render/frontend_view.h"
#include "legends3ds/render/ps1_geometry.h"
#include "legends3ds/render/terrain_geometry_candidate.h"
#include "legends3ds/render/positive_terrain.h"
#include "legends3ds/render/negative_terrain.h"
#include "legends3ds/render/area_inspection.h"
#include "legends3ds/render/gpu_frame_wait.h"
#include "legends3ds/render/area_placement.h"
#include "legends3ds/render/terrain_descriptor_patch.h"
#include "legends3ds/render/ps1_texture_modulation.h"

// Retain the 0.0.14.3 stack fix that is already proven on the user's Old 3DS XL.
// 1 MiB main stack. The title -> attract demo (run_attract_event10's mesh/animation decodes,
// called from main()'s very large frame) overflowed the 256 KiB stack from 39e513d on: the
// attract hung at its first frame (trace cut mid-line after the title's result=4). A build of
// main with only this value raised plays the attract to its end (Azahar, 2026-11-29).
u32 __stacksize__ = 1024 * 1024;
// Low-stack check: main() records the address of a local at its top; deep call sites log how
// much of the stack lies below it (the attract demo, the deepest known path).
static uintptr_t g_stack_top_estimate = 0;

namespace {
constexpr const char* kDataRoot = "sdmc:/3ds/Legends3DS/data/legends3ds/tutorial/";
constexpr const char* kBootLogPath = "sdmc:/3ds/Legends3DS/boot_" MML_CHECKPOINT_ID ".log";
constexpr const char* kAreaPackagePath = "sdmc:/3ds/Legends3DS/data/legends3ds/areas/boot.mmlpkg";
// Admission limits for this prototype's CPU area data, not total-device RAM claims.
constexpr size_t kRuntimeFileLimit = 4u * 1024u * 1024u;
constexpr uint64_t kTerrainBufferLimit = 4u * 1024u * 1024u;
// Candidate admission policies, not measured physical Old3DS RAM budgets.
constexpr uint64_t kAreaMaterialDecodedLimit = 8u * 1024u * 1024u;
// 48 texture pages per area (was 32): ST05 area 1's terrain/player/BG used 29,
// leaving the S11 Tron mech's actor pages out (untextured). The S11 fight keeps
// >= 19 MB linear free in Azahar; real Old 3DS headroom is CANDIDATE.
constexpr uint32_t kAreaTextureLimit = 12u * 1024u * 1024u;
constexpr float kWorldScale = l3::kFrontendWorldScale;
static l3::FrontendViewSettings g_view_settings{};
// FUN_8001215c sets both DRAWENVs (0x800C0C5C/0x800C0CEC) to isbg=1 with
// r0,g0,b0 = 0; no other EXE writer of those bytes. The original clears black.
constexpr u32 kClearColor = 0x000000FFu;
constexpr size_t kTutorialAreaCount = 5;
constexpr int kDrawBatchVertices = 60000;
constexpr uint32_t kTexturePageBytes = uint32_t(l3::kL3MaterialTextureWidth) *
                                        uint32_t(l3::kL3MaterialTextureHeight) * 4u;

#define DISPLAY_TRANSFER_FLAGS \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

// Exact 0.0.14.3 terrain vertex shape. The fallback path uses this type, the
// original one-loader AttrInfo/BufInfo mapping, the original shader, and no
// texture/material/alpha state from 0.0.14.4/5.
struct ProbeVertex0143 { float x, y, z; };

// Enhanced path is physically separate from fallback so a failure in the new
// UV/material layout cannot contaminate the 0.0.14.3 renderer gate.
struct ProbeVertexUV { float x, y, z, u, v; };
static_assert(sizeof(ProbeVertexUV) == 20, "enhanced vertex stride must match position3/UV2");
static_assert(offsetof(ProbeVertexUV, u) == 12 && offsetof(ProbeVertexUV, v) == 16,
    "enhanced UV offsets must remain unchanged");
// Original raw quad (vertex order as cooked) for the per-frame face test.
struct TerrainQuadInfo {
    std::array<int32_t,4> x{}, y{}, z{};
    uint32_t prefix = 0;
    bool negative = false;
    // 0x80021834 visibility key: IDX index (positive) or area-local cell (negative).
    uint32_t cell = UINT32_MAX;
    // Descriptor LODs this quad belongs to (bit 0 Near, 1 Mid, 2 Far); a
    // positive quad is drawn only in its IDX's LOD (0x800267AC).
    uint8_t lods = 7;
    std::array<uint8_t,8> uv{};   // texture-page UV per vertex (POLY_FT4 packets)
};
struct TerrainBatch {
    uint32_t material_word = 0;
    uint64_t key = 0; // material word | unknown-binding bit 32 (patch span buffer)
    ProbeVertexUV* vbo = nullptr;
    size_t vertex_count = 0;
    C3D_Tex texture{};
    bool texture_ready = false;
    std::vector<TerrainQuadInfo> quads;   // quad k = vertices 6k..6k+5
    // Mid-LOD quads come first; unclassified draws use only [0, mid_vertex_count).
    size_t mid_vertex_count = 0;
    // linear: [0,6q) drawn from the front, see-through from the back; [6q,12q) black
    uint16_t* indices = nullptr;
    size_t black_count = 0;
    size_t see_through_count = 0;
    // Per-vertex modulation (RGB/128, PS1 texel*colour/128): the depth cue
    // DPCS colour of each classified face; 1.0 elsewhere. Linear, 3 floats.
    float* colors = nullptr;
    // 0x80025900 depth ramp: this word's per-step RGB scales (L3CR), if cooked.
    const l3::TerrainClutRampEntry* ramp = nullptr;
};
struct GpuMaterial {
    uint32_t material_word = 0;
    C3D_Tex texture{};
    bool texture_ready = false;
};

static DVLB_s* g_shader_dvlb = nullptr;
static shaderProgram_s g_shader_program{};
static bool g_shader_program_ready=false;
static int g_u_projection = -1;
static int g_u_model_view = -1;
static C3D_Mtx g_projection{};
static C3D_RenderTarget* g_top_target = nullptr;
enum class HardwareSceneDraw : uint8_t { All, TerrainOnly, PlayerOnly };
static HardwareSceneDraw g_hardware_scene_draw=HardwareSceneDraw::All;
static uint32_t g_render_submissions=0;
static bool g_gpu_frame_open=false;
static bool g_gpu_queue_pending=false;
static bool g_gpu_wait_failed=false;

static ProbeVertex0143* g_terrain_vbo_0143 = nullptr;
static size_t g_terrain_vertex_count_0143 = 0;
static ProbeVertexUV* g_terrain_vbo_uv = nullptr;
static size_t g_terrain_vertex_count_uv = 0;
static std::vector<TerrainBatch> g_terrain_batches;
static bool g_area_primitive_negative = false;
// 0.0.15.8: IDX descriptor swaps (door object 0x8003AC24) patch the baked
// terrain: the swapped identity's baked vertices collapse and its live
// descriptor is drawn from this overlay. Native cache; the original redraws
// from the live IDX every frame. Overlay textures are borrowed from the batch
// with the same key and never released here. Only identities whose baked
// descriptor has word0 bit 0x1000 are tracked: the door object (0x801124B0)
// swaps only those (CANDIDATE: no other IDX writer is ported).
struct TerrainOverlay {
    uint64_t key = 0;
    void* vbo = nullptr;
    size_t vertex_count = 0;
    size_t stride = 0;
    const C3D_Tex* texture = nullptr;
};
static l3::TerrainDescriptorPatch g_terrain_patch;
static std::vector<TerrainOverlay> g_terrain_overlay;
static uint64_t g_terrain_patch_generation = UINT64_MAX;
static bool g_terrain_patch_recording = false;
static uint16_t g_area_primitive_idx = 0xFFFFu;   // 0xFFFF: not tracked for swaps
static uint32_t g_area_primitive_cell = UINT32_MAX; // TerrainQuadInfo::cell of the current primitive
static const std::vector<uint16_t>* g_area_idx_filter = nullptr;
// Positive descriptor LOD that for_each_area_primitive expands. A Near/Far pass
// also skips negatives and IDX whose geometry equals Mid, listing those in
// g_area_lod_shared so the Mid quads can carry the LOD bit instead.
static l3::St00Lod g_area_lod = l3::St00Lod::Mid;
static uint8_t g_area_primitive_lods = 7;
// Key: IDX index, or area-local cell | 0x80000000 for a negative cell.
static std::vector<std::pair<uint32_t,uint8_t>>* g_area_lod_shared = nullptr;
static std::vector<GpuMaterial> g_player_materials;
static std::vector<GpuMaterial> g_actor_materials;
// Gameplay background layers (sky): the area setup's 0x80022FD4 table, its
// pages, and 0x80023144's camera-scroll state. Empty when the area has none.
static std::vector<GpuMaterial> g_stage_bg_materials;
static l3::SourceBgLayers g_stage_bg_layers{};
static bool g_stage_bg_active=false;
static l3::SourceBgCameraState g_stage_bg_camera_state;
static std::optional<std::array<int32_t,2>> g_stage_bg_prev_eye;
static std::vector<GpuMaterial> g_scene_materials;
static std::vector<GpuMaterial> g_frontend_materials;   // title logo / PRESS START / menu
// OPTION settings at their original bytes 0x800C1B64..69 (boot: all 0,
// 0x80013360). Written by the OPTION message windows, read by gameplay.
static l3::OptionSettings g_option_settings;
static std::vector<GpuMaterial> g_scene_actor40_materials;
static size_t g_current_area = 0;

static MMLRendererGate g_renderer_gate{};
static MMLBootDiag g_boot_diag{};
static MMLRuntimeDiag g_runtime_diag{};
static uint32_t g_owned_linear_bytes = 0;
static uint32_t g_owned_texture_bytes = 0;
static uint32_t g_texture_count = 0;
static bool g_first_frame_logged = false;
static uint32_t g_submitted_vertices = 0;
// Independent enhanced-renderer candidate;0143 continues the original decode.
static bool g_terrain_xyz_candidate = true;
// Owner-only request0 diagnostic. Retail callback cadence/pause/lifecycle are
// not established, so this independent gate defaults off.
static bool g_retail_actor_animation = false;
static bool g_actor_state_fields = false;
static bool g_actor_rng_candidate = false;
static bool g_source_event_boot = false;
static bool g_source_event_boot_config = false;   // SOURCE_EVENT_BOOT as configured, restored on a return to the title
static bool g_new_game_opening = false;   // NEW GAME plays ST00 event 1
// Exact first E0 callback stores, with an explicitly diagnostic native sweep
// and frontend Near LOD. Main-phase scheduling and source camera depth are held.
static bool g_source_scene_e0 = false;
static bool g_source_scene_textures = false;
// Immediate-mode vertices live in the command buffer. Area 2 (Reaverbots,
// E0 targets/doors with their two semi-transparent passes, the box) peaked at
// 93% of the 256 KiB default, so the buffer is 512 KiB of linear memory.
constexpr size_t kGpuCommandBufferBytes = 0x80000;
static bool g_source_scene_camera = false;
static bool g_source_scene_actor40 = false;
static bool g_source_scene_actor40_only = false;
static bool g_source_loop_replay = false;
static bool g_source_scene_rng_replay = false;
static bool g_source_actor_proxy = false;
static l3::SourceRngService g_actor_rng;
static l3::ChildRuntime g_children;
// Stage loading (source_stage_load.h): the stage this boot pass loads and,
// after a stage request, the carry and arrival the next pass applies.
static uint8_t g_stage = 0;
static int g_workshop_bank = -1;   // ST03: Roll's workshop message bank index (-1: none)
static std::optional<l3::SourceStageCarry> g_stage_carry;
// CONTINUE: the loaded block (0x800B5DB0) until the saved stage's load applies the player
// restore (0x8003BE6C) and the OPTION bytes; g_continue_pending skips the title stage's loop.
static std::optional<std::vector<uint8_t>> g_continue_block;
static bool g_continue_pending=false;
// Stage 5 area 0's story variant (0 = the base EBD, 'b' = ST05_00B: oracle saves m3_21 / m3_24 / m3_25).
// Story variants of an area's EBD / actor materials ('b' = ST05_00B, 'c' = ST05_01C; 0 = the base one).
static std::array<char,8> g_area_variant{};
static std::optional<l3::SourceStageArrival> g_stage_arrival;
static l3::SourceGteRtpsState g_source_player_gte;
static uint64_t g_actor_update_ordinal = 0;
// Original owner materials, with diagnostic unlit white modulation. Shade and
// semitransparency parity remain UNKNOWN; independent default-OFF UV gate.
static bool g_actor_textures = false;
static l3::NegativeMaterialTables g_negative_materials;
static size_t g_area_primitive_count = 0;
static int32_t g_area_min_y = 0, g_area_max_y = 0;
static const char* g_content_source = "LOOSE";
static bool g_sidecars_bound = true;
static size_t g_package_bytes = 0;
static size_t g_package_decoded_estimate = 0;
static size_t g_package_peak_estimate = 0;

std::vector<uint8_t> read_binary(const std::string& path, size_t limit=kRuntimeFileLimit) {
    std::unique_ptr<FILE, decltype(&std::fclose)> f(std::fopen(path.c_str(), "rb"), &std::fclose);
    if (!f) throw std::runtime_error("cannot open " + path);
    if (std::fseek(f.get(), 0, SEEK_END) != 0) throw std::runtime_error("cannot seek " + path);
    const long n = std::ftell(f.get());
    if (n < 0 || static_cast<size_t>(n) > std::min(limit,kRuntimeFileLimit) || std::fseek(f.get(), 0, SEEK_SET) != 0)
        throw std::runtime_error("runtime file exceeds admission limit or cannot be sized: " + path);
    std::vector<uint8_t> bytes(static_cast<size_t>(n));
    if (!bytes.empty() && std::fread(bytes.data(), 1, bytes.size(), f.get()) != bytes.size())
        throw std::runtime_error("cannot read " + path);
    return bytes;
}

std::string data_path(const char* rel) { return std::string(kDataRoot) + rel; }
// Stage-local data: ST00 at the pack root, other stages under stages/stNN/.
std::string stage_path(const char* rel) { return data_path(l3::stage_asset_path(g_stage, rel).c_str()); }

// Bottom-screen target gauge (ROCK_NEO 0x8005CEFC draws up to three HUD
// slots at 0x800BBDC0 from an actor's +6E health and +B0 max). Which actor
// fills a slot and for how long is not recovered: show the last actor whose
// health dropped for 5 s (CANDIDATE). Max is +B0 where the port has it,
// otherwise the first health seen for that actor.
struct HudTargetTracker {
    std::vector<int16_t> last, first;
    size_t index = SIZE_MAX, area = SIZE_MAX;
    uint16_t timer = 0;
    void update(const l3::ActorAreaRuntime& actors, size_t area_index, l3::BottomScreenModel& model) {
        if (area_index != area || last.size() != actors.actors.size()) {
            area = area_index; index = SIZE_MAX; timer = 0;
            last.assign(actors.actors.size(), INT16_MIN); first = last;
        }
        for (size_t i = 0; i < actors.actors.size(); ++i) {
            const auto& a = actors.actors[i];
            std::optional<int16_t> hp;
            if (a.source_behavior && a.source_behavior->health_6e) hp = a.source_behavior->health_6e;
            else if (a.source_reaverbot19 && a.source_reaverbot19->health_6e) hp = a.source_reaverbot19->health_6e;
            else if (a.source_popout && a.source_popout->health_6e) hp = a.source_popout->health_6e;
            if (!hp) continue;
            if (first[i] == INT16_MIN) first[i] = *hp;
            if (a.source_behavior && a.source_behavior->initial_health_b0) first[i] = *a.source_behavior->initial_health_b0;
            if (last[i] != INT16_MIN && *hp < last[i]) { index = i; timer = 150; }
            last[i] = *hp;
        }
        // The Area 3 boss registers its gauge slot itself (0x8005D620 at init,
        // 0x8005D6E8 at defeat), so it stays up for the whole fight.
        for (const auto& a : actors.actors)
            if (a.source_area3_boss && a.source_area3_boss->gauge_registered && a.source_area3_boss->health_max_b0 > 0) {
                const auto& b = *a.source_area3_boss;
                model.target_visible = true;
                model.target_hp_max = uint16_t(b.health_max_b0);
                model.target_hp = uint16_t(std::clamp<int>(b.health_6e, 0, b.health_max_b0));
                return;
            }
        if (timer && index < last.size() && first[index] > 0) {
            --timer;
            model.target_visible = true;
            model.target_hp_max = uint16_t(first[index]);
            model.target_hp = uint16_t(std::clamp<int>(last[index], 0, first[index]));
        }
    }
};
HudTargetTracker g_hud_target;

bool section_matches_file(const l3::LoadedAreaPackage& package, uint32_t kind, const std::string& path) {
    const auto section = std::find_if(package.directory.begin(), package.directory.end(),
        [kind](const auto& entry) { return entry.kind == kind; });
    if (section == package.directory.end()) return false;
    // A bounded byte comparison joins this exact pair to the supplied legacy
    // sidecars. Neither CRC nor source_profile_crc alone establishes identity.
    std::unique_ptr<FILE, decltype(&std::fclose)> local(std::fopen(path.c_str(), "rb"), &std::fclose);
    std::unique_ptr<FILE, decltype(&std::fclose)> packed(std::fopen(kAreaPackagePath, "rb"), &std::fclose);
    if (!local || !packed || section->size > kRuntimeFileLimit) return false;
    if (std::fseek(local.get(),0,SEEK_END)!=0 || std::ftell(local.get())!=static_cast<long>(section->size) ||
        std::fseek(local.get(),0,SEEK_SET)!=0 || std::fseek(packed.get(),static_cast<long>(section->offset),SEEK_SET)!=0)
        return false;
    std::array<uint8_t,4096> a{},b{};
    size_t remaining=section->size;
    while (remaining) {
        const size_t n=std::min(remaining,a.size());
        if (std::fread(a.data(),1,n,local.get())!=n || std::fread(b.data(),1,n,packed.get())!=n ||
            std::memcmp(a.data(),b.data(),n)!=0) return false;
        remaining-=n;
    }
    return true;
}

const char* renderer_stage_name(MMLRendererStage s) {
    switch (s) {
        case MML_RENDER_0143_FALLBACK: return "0143 FALLBACK";
        case MML_RENDER_LOGGING_ONLY: return "0143 + LOGGING";
        case MML_RENDER_UV_INPUT: return "UV INPUT";
        case MML_RENDER_BATCHING_TEXTURES_OFF: return "BATCHING / TEX OFF";
        case MML_RENDER_ONE_TERRAIN_TEXTURE: return "ONE TERRAIN TEX";
        case MML_RENDER_ALL_TERRAIN_TEXTURES: return "ALL TERRAIN TEX";
        case MML_RENDER_PLAYER_TEXTURES: return "PLAYER TEX";
        case MML_RENDER_ALPHA: return "ALPHA";
        case MML_RENDER_ANIMATION: return "ANIMATION";
        default: return "UNKNOWN";
    }
}

void reset_boot_log() {
    FILE* f = std::fopen(kBootLogPath, "w");
    if (!f) return;
    std::fprintf(f, "Legends3DS " MML_CHECKPOINT_VERSION " boot log\n");
    std::fclose(f);
}

void boot_log(MMLBootStage stage, const char* label) {
    mml_boot_diag_advance(&g_boot_diag, stage);
    FILE* f = std::fopen(kBootLogPath, "a");
    if (f) {
        std::fprintf(f, "stage=%u label=%s renderer=%u linear_owned=%lu tex_bytes=%lu tex_count=%lu\n",
                     unsigned(stage), label ? label : "",
                     unsigned(g_renderer_gate.active),
                     (unsigned long)g_owned_linear_bytes,
                     (unsigned long)g_owned_texture_bytes,
                     (unsigned long)g_texture_count);
        std::fclose(f);
    }
}
static void log_stack_depth(const char* where) {
    volatile char here = 0;
    if (!g_stack_top_estimate) return;
    const uintptr_t used = g_stack_top_estimate - reinterpret_cast<uintptr_t>(&here);
    char line[128];
    std::snprintf(line, sizeof(line), "STACK_DEPTH %s used=%lu of=%lu%s", where, (unsigned long)used,
                  (unsigned long)__stacksize__, used * 4u > __stacksize__ * 3u ? " WARNING_over_75pct" : "");
    boot_log(MML_BOOT_DATA, line);
}

bool use_uv_renderer();

bool retail_actor_animation_requested() {
    return g_retail_actor_animation && use_uv_renderer();
}
// Own the GPU frame before any update may replace GPU-visible resources.
// The five-second budget is a diagnostic timeout, not a retail timing value.
u64 acquire_gpu_frame(const char* owner, bool pace_display=true) {
    if(g_gpu_frame_open)return 0;
    if(g_gpu_wait_failed)throw std::runtime_error("GPU wait already failed; restart required");
    const auto result=l3::wait_for_gpu_frame(u64(5000000)*CPU_TICKS_PER_USEC,pace_display,
        []{return u64(svcGetSystemTick());},
        []{return l3::GpuDisplayCounters{C3D_FrameCounter(0),C3D_FrameCounter(1)};},
        []{return C3D_FrameBegin(C3D_FRAME_NONBLOCK);},
        []{svcSleepThread(1000000);});
    if(result.status!=l3::GpuFrameWaitStatus::Acquired){
        g_gpu_wait_failed=true;
        char label[160];std::snprintf(label,sizeof(label),"%s timeout: %s; queued GPU resources retained",
            result.status==l3::GpuFrameWaitStatus::DisplayClockTimeout?"display clock":"GPU queue",owner);
        boot_log(MML_BOOT_C3D,label);
        throw std::runtime_error(label);
    }
    g_gpu_frame_open=true;
    g_gpu_queue_pending=false;
    return result.elapsed_ticks/CPU_TICKS_PER_USEC;
}
void submit_gpu_frame(bool has_gpu_work=true) {
    if(!g_gpu_frame_open)return;
    C3D_FrameEnd(0);
    g_gpu_frame_open=false;
    g_gpu_queue_pending=has_gpu_work;
}
void require_gpu_idle_for_release() {
    if(g_gpu_queue_pending||g_gpu_wait_failed)
        throw std::runtime_error("refusing to release GPU resources before queue completion");
}

// 0.0.15.0 gameplay profile. Missing gate files use the profile default
// (source-backed combat ON); explicit files still win; malformed files fail
// closed. gameplay_profile.ini SOURCE_COMBAT_DEFAULT=0 restores the historical
// all-OFF defaults for A/B comparison. See include/legends3ds/gameplay_gates.h.
static l3::GateFileState g_gameplay_profile=l3::GateFileState::Absent;
static l3::GameplayGateDefaults g_gameplay_defaults{};
l3::GateFileState read_gate_file(const char* path,const char* key) {
    FILE* file=std::fopen(path,"rb");
    if(!file)return l3::GateFileState::Absent;
    char data[65]{};const size_t n=std::fread(data,1,sizeof(data)-1,file);
    const bool invalid=std::ferror(file)!=0||!std::feof(file);
    std::fclose(file);
    if(invalid)return l3::GateFileState::Malformed;
    return l3::parse_gate_file(data,n,key);
}
bool load_default_gate(const char* path,const char* key,bool default_on) {
    const auto state=read_gate_file(path,key);
    if(state==l3::GateFileState::Malformed){
        char label[160];std::snprintf(label,sizeof(label),"%s file rejected; gate OFF",key);
        boot_log(MML_BOOT_DATA,label);
    }
    return l3::resolve_gate(state,default_on);
}
void load_gameplay_profile() {
    g_gameplay_profile=read_gate_file("sdmc:/3ds/Legends3DS/gameplay_profile.ini",l3::kGameplayProfileKey);
    g_gameplay_defaults=l3::gameplay_gate_defaults(g_gameplay_profile);
    boot_log(MML_BOOT_DATA,g_gameplay_defaults.source_actor_proxy
        ?"GAMEPLAY_PROFILE=SOURCE_COMBAT_DEFAULT actor_state/proxy/textures/rng default ON; candidate projectile retired when active"
        :"GAMEPLAY_PROFILE=HISTORICAL_DEFAULTS all source combat gates default OFF");
}
void load_actor_animation_gate() {
    FILE* file=std::fopen("sdmc:/3ds/Legends3DS/actor_animation_01415.cfg","rb");
    if(file){
        char data[65]{};const size_t n=std::fread(data,1,sizeof(data)-1,file);
        const bool invalid=n==0||std::ferror(file)!=0||!std::feof(file);
        std::fclose(file);
        unsigned enabled=0;char trailing=0;
        g_retail_actor_animation=!invalid&&
            std::sscanf(data,"RETAIL_ACTOR_ANIMATION=%u %c",&enabled,&trailing)==1&&enabled==1;
        if(!g_retail_actor_animation)boot_log(MML_BOOT_DATA,"actor animation diagnostic file rejected");
    }
    char label[240];
    std::snprintf(label,sizeof(label),
        "RETAIL_ACTOR_ANIMATION=%u owner_only=1 request=0 subtype=03 sequence=SOURCE_BACKED_PARTIAL cadence=CANDIDATE pause_ownership=UNKNOWN allocation_first_tick=UNKNOWN",
        unsigned(retail_actor_animation_requested()));
    boot_log(MML_BOOT_DATA,label);
}

bool actor_state_fields_requested() { return g_actor_state_fields && use_uv_renderer(); }
void load_actor_state_gate() {
    g_actor_state_fields=load_default_gate("sdmc:/3ds/Legends3DS/actor_state_01418.cfg",
        "ACTOR_STATE_FIELDS",g_gameplay_defaults.actor_state_fields);
    boot_log(MML_BOOT_DATA,actor_state_fields_requested()
        ? "ACTOR_STATE_FIELDS=1 STATE1_FIELDS_ONLY BIOS_RNG=UNKNOWN outer_consumers=PARTIAL cadence=CANDIDATE full_AI=false"
        : "ACTOR_STATE_FIELDS=0 full_AI=false");
}
void load_actor_rng_candidate_gate() {
    char data[64]{};unsigned enabled=0;char trailing=0;
    g_actor_rng_candidate=load_default_gate("sdmc:/3ds/Legends3DS/actor_rng.ini",
        "ACTOR_RNG_CANDIDATE",g_gameplay_defaults.actor_rng_candidate);
    if(FILE* file=std::fopen("sdmc:/3ds/Legends3DS/source_event.ini","rb")) {
        std::memset(data,0,sizeof(data));enabled=0;
        const auto n=std::fread(data,1,sizeof(data)-1,file);
        const bool invalid=n==0||std::ferror(file)!=0||!std::feof(file);std::fclose(file);
        g_source_event_boot=!invalid&&std::sscanf(data,"SOURCE_EVENT_BOOT=%u %c",&enabled,&trailing)==1&&enabled==1;
    }
    g_source_event_boot_config=g_source_event_boot;
    g_source_actor_proxy=load_default_gate("sdmc:/3ds/Legends3DS/source_actor_proxy.ini",
        "SOURCE_ACTOR_PROXY",g_gameplay_defaults.source_actor_proxy);
    if(FILE* file=std::fopen("sdmc:/3ds/Legends3DS/source_scene_e0.ini","rb")) {
        std::memset(data,0,sizeof(data));enabled=0;
        const auto n=std::fread(data,1,sizeof(data)-1,file);
        const bool invalid=n==0||std::ferror(file)!=0||!std::feof(file);std::fclose(file);
        g_source_scene_e0=!invalid&&std::sscanf(data,"SOURCE_SCENE_E0=%u %c",&enabled,&trailing)==1&&enabled==1;
    }
    const auto scene_gate=[&](const char* path,const char* format) {
        char bytes[64]{};unsigned value=0;char extra=0;
        FILE* f=std::fopen(path,"rb");if(!f)return false;
        const auto n=std::fread(bytes,1,sizeof(bytes)-1,f);
        const bool valid=n>0&&!std::ferror(f)&&std::feof(f)&&!std::memchr(bytes,0,n);std::fclose(f);
        return valid&&std::sscanf(bytes,format,&value,&extra)==1&&value==1;
    };
    g_source_scene_textures=scene_gate("sdmc:/3ds/Legends3DS/source_scene_textures.ini","SOURCE_SCENE_TEXTURES=%u %c");
    g_source_scene_camera=scene_gate("sdmc:/3ds/Legends3DS/source_scene_camera.ini","SOURCE_SCENE_CAMERA=%u %c");
    g_source_scene_actor40=scene_gate("sdmc:/3ds/Legends3DS/source_scene_actor40.ini","SOURCE_SCENE_ACTOR40=%u %c");
    g_source_scene_actor40_only=scene_gate("sdmc:/3ds/Legends3DS/source_scene_actor40_only.ini","SOURCE_SCENE_ACTOR40_ONLY=%u %c");
    g_source_loop_replay=scene_gate("sdmc:/3ds/Legends3DS/source_loop_replay.ini","SOURCE_LOOP_REPLAY=%u %c");
    g_source_scene_rng_replay=scene_gate("sdmc:/3ds/Legends3DS/source_scene_rng.ini","SOURCE_SCENE_RNG_REPLAY=%u %c");
    if(g_source_scene_rng_replay)g_source_loop_replay=false;
    boot_log(MML_BOOT_DATA,g_source_scene_rng_replay?"SOURCE_SCENE_RNG_REPLAY=1 recorded_OpenBIOS_context_required":"SOURCE_SCENE_RNG_REPLAY=0");
    boot_log(MML_BOOT_DATA,g_source_loop_replay?"SOURCE_LOOP_REPLAY=1 recorded_OpenBIOS_boundary_only retail_chronology=false":"SOURCE_LOOP_REPLAY=0 scratch_owner_unknown");
    boot_log(MML_BOOT_DATA,g_source_scene_textures?"SOURCE_SCENE_TEXTURES=1 initial_batch_only live_palette=UNKNOWN":"SOURCE_SCENE_TEXTURES=0");
    boot_log(MML_BOOT_DATA,g_source_scene_camera?"SOURCE_SCENE_CAMERA=1 radial_subset clipping=CANDIDATE":"SOURCE_SCENE_CAMERA=0");
    boot_log(MML_BOOT_DATA,g_source_scene_e0
        ?"SOURCE_SCENE_E0=1 bounded_original_updates chronology=CANDIDATE Near_LOD=FRONTEND_DIAGNOSTIC texture=UNKNOWN"
        :"SOURCE_SCENE_E0=0 scripted E0 native diagnostic disabled");
    boot_log(MML_BOOT_DATA,g_source_actor_proxy
        ?"SOURCE_ACTOR_PROXY=1 explicit_fresh_pool_shift_subset Buster_player_GTE=UNKNOWN"
        :"SOURCE_ACTOR_PROXY=0 source pose/proxy owner admission held");
    boot_log(MML_BOOT_DATA,g_source_event_boot
        ?"SOURCE_EVENT_BOOT=1 fresh_ST00_subset_only full_NewGame_fade_cutscene=UNKNOWN"
        :"SOURCE_EVENT_BOOT=0 source owner inputs remain held");
    boot_log(MML_BOOT_DATA,g_actor_rng_candidate
        ?"ACTOR_RNG_CANDIDATE=1 SHARED_STREAM=class03_effect234_prop_scene source_algorithm=SELECTED_OPENBIOS full_chronology=UNKNOWN held_callback=ROLLBACK retail_parity=false"
        :"ACTOR_RNG_CANDIDATE=0 original RNG ownership remains held");
}
void prepare_actor_animation_banks(l3::ActorAreaRuntime& actors,const l3::EbdDirectory& ebd) {
    if(actor_state_fields_requested()) {
        const auto& requests=l3::kClass20_03AnimationRequests;
        try {
            l3::bind_imported_actor_animation_banks(actors,ebd,requests.data(),requests.size());
            char label[192];std::snprintf(label,sizeof(label),
                "actor_request_banks unique=%lu decoded_cache_elements=%lu decoded_total_elements=%lu cap=524288 allocator_overhead=EXCLUDED cpu_gpu_total=UNKNOWN",
                static_cast<unsigned long>(actors.unique_pose_cache_count),
                static_cast<unsigned long>(actors.decoded_pose_cache_bytes),
                static_cast<unsigned long>(actors.decoded_resource_bytes));
            boot_log(MML_BOOT_DATA,label);
        } catch(const std::exception& error) {boot_log(MML_BOOT_DATA,error.what());}
    } else if(retail_actor_animation_requested()) {
        l3::bind_imported_actor_request0_caches(actors,ebd);
    }
}

bool actor_textures_requested() { return g_actor_textures&&use_uv_renderer(); }
void load_actor_texture_gate() {
    g_actor_textures=load_default_gate("sdmc:/3ds/Legends3DS/actor_render_01416.cfg",
        "ACTOR_TEXTURES",g_gameplay_defaults.actor_textures);
    char label[200];std::snprintf(label,sizeof(label),
        "ACTOR_TEXTURES=%u owner_only=1 material=SOURCE_BACKED_PARTIAL shade=UNKNOWN modulation=WHITE_UNLIT_DIAGNOSTIC alpha=UNKNOWN",
        unsigned(actor_textures_requested()));
    boot_log(MML_BOOT_DATA,label);
}

void load_view_calibration() {
    bool candidate_override=false;
    const char* path="sdmc:/3ds/Legends3DS/view_01412.cfg";
    FILE* f=std::fopen(path,"rb");
    if(f) {
        char data[1025];const size_t n=std::fread(data,1,sizeof(data),f);
        const bool failed=std::ferror(f)!=0;std::fclose(f);
        try {
            if(failed||n>1024)throw std::runtime_error("view calibration file invalid");
            g_view_settings=l3::parse_frontend_view_config(std::string(data,n));
            candidate_override=true;
            boot_log(MML_BOOT_GFX,"owner-local candidate view calibration accepted");
        } catch(const std::exception& error) {
            g_view_settings={};boot_log(MML_BOOT_GFX,error.what());
        }
    }
    if(!use_uv_renderer())g_view_settings=l3::legacy_frontend_view();
    FILE* log=std::fopen(kBootLogPath,"a");
    if(log) {
        const bool retail_profile=use_uv_renderer()&&!candidate_override;
        std::fprintf(log,"view_evidence=%s view_profile=%s fov_vertical_deg=%.3f follow=%.3f eye_height=%.3f target_height=%.3f world_scale=%.9f aspect=%.9f viewport=400x240 near=%.3f far=%.3f player_scale_q12=%u projection_reference_h=%u projectile_presentation=CANDIDATE_PROXY_TRIANGLE top_ps1_hud_binding=UNKNOWN\n",
            retail_profile?"SOURCE_BACKED_PARTIAL":"CANDIDATE",
            use_uv_renderer()?(candidate_override?"owner_local_override":"retail_baseline"):"legacy_0143",
            g_view_settings.vertical_fov_degrees,g_view_settings.follow_distance,
            g_view_settings.eye_height,g_view_settings.target_height,kWorldScale,
            l3::kFrontendAspect,l3::kFrontendNear,l3::kFrontendFar,
            use_uv_renderer()?512u:4096u,retail_profile?384u:0u);
        std::fclose(log);
    }
}

void boot_fail(uint32_t code, const char* label) {
    mml_boot_diag_fail(&g_boot_diag, code);
    FILE* f = std::fopen(kBootLogPath, "a");
    if (f) {
        std::fprintf(f, "FAILED code=0x%08lx label=%s last_stage=%u renderer=%u\n",
                     (unsigned long)code, label ? label : "",
                     unsigned(g_boot_diag.stage), unsigned(g_renderer_gate.active));
        std::fclose(f);
    }
}

MMLRendererStage choose_boot_stage(u32 held) {
    // One-shot boot bisect controls. The default is the complete enhanced path;
    // SELECT always forces the true 0.0.14.3 renderer path.
    if (held & KEY_SELECT) return MML_RENDER_0143_FALLBACK;
    if (held & KEY_L) return MML_RENDER_LOGGING_ONLY;
    if (held & KEY_R) return MML_RENDER_UV_INPUT;
    if (held & KEY_DLEFT) return MML_RENDER_BATCHING_TEXTURES_OFF;
    if (held & KEY_DUP) return MML_RENDER_ONE_TERRAIN_TEXTURE;
    if (held & KEY_DRIGHT) return MML_RENDER_ALL_TERRAIN_TEXTURES;
    if (held & KEY_X) return MML_RENDER_PLAYER_TEXTURES;
    if (held & KEY_Y) return MML_RENDER_ALPHA;
    return MML_RENDER_ANIMATION;
}

bool use_uv_renderer() {
    return g_renderer_gate.uv_enabled;
}

bool terrain_xyz_active() {
    return use_uv_renderer() && g_terrain_xyz_candidate;
}

bool use_material_batches() {
    return g_renderer_gate.batching_enabled;
}

bool terrain_textures_requested() {
    return g_renderer_gate.textures_enabled;
}

bool all_terrain_textures_requested() {
    return (g_renderer_gate.feature_mask & MML_RF_ALL_TERRAIN) != 0;
}

bool player_textures_requested() {
    return (g_renderer_gate.feature_mask & MML_RF_PLAYER) != 0;
}

bool alpha_requested() {
    return g_renderer_gate.alpha_enabled;
}

bool retail_animation_requested() {
    return g_renderer_gate.animation_enabled;
}

ProbeVertex0143 world_vertex_0143(float x, float y, float z) {
    return {x * kWorldScale, -y * kWorldScale, z * kWorldScale};
}

ProbeVertexUV world_vertex_uv(float x, float y, float z, float u=0.0f, float v=0.0f) {
    return {x * kWorldScale, -y * kWorldScale, z * kWorldScale, u, v};
}

l3::RuntimeVec3i first_positive_cell_center(const l3::RuntimeMap& map, size_t area_index) {
    if (area_index >= map.areas.size()) throw std::runtime_error("area index outside map");
    const auto& a = map.areas[area_index];
    for (uint32_t local = 0; local < a.cell_count; ++local) {
        const uint32_t ci = a.cell_first + local;
        if (ci >= map.cells.size()) break;
        const int16_t packed = map.cells[ci];
        if (packed <= 0) continue;
        const size_t ii = static_cast<uint16_t>(packed);
        if (ii >= map.idx.size()) continue;
        const uint32_t lx = local % a.width, lz = local / a.width;
        const int32_t gx = int32_t(a.start_x) + int32_t(lx);
        const int32_t gz = int32_t(a.start_z) + int32_t(lz);
        // Render/contact origins are tile centers; adding 0x100 spawned on the seam.
        return {(gx * 0x200) - 0x7F00, map.idx[ii].y, (gz * 0x200) - 0x7F00};
    }
    return {a.world_origin_x, 0, a.world_origin_z};
}

void release_gpu_texture(C3D_Tex& tex, bool& ready) {
    if (ready) {
        C3D_TexDelete(&tex);
        if (g_owned_texture_bytes >= kTexturePageBytes) g_owned_texture_bytes -= kTexturePageBytes;
        if (g_texture_count) --g_texture_count;
    }
    ready = false;
}

void release_terrain_0143() {
    if (g_terrain_vbo_0143) {
        const uint32_t bytes = uint32_t(g_terrain_vertex_count_0143 * sizeof(ProbeVertex0143));
        linearFree(g_terrain_vbo_0143);
        if (g_owned_linear_bytes >= bytes) g_owned_linear_bytes -= bytes;
    }
    g_terrain_vbo_0143 = nullptr;
    g_terrain_vertex_count_0143 = 0;
}

void release_terrain_uv_flat() {
    if (g_terrain_vbo_uv) {
        const uint32_t bytes = uint32_t(g_terrain_vertex_count_uv * sizeof(ProbeVertexUV));
        linearFree(g_terrain_vbo_uv);
        if (g_owned_linear_bytes >= bytes) g_owned_linear_bytes -= bytes;
    }
    g_terrain_vbo_uv = nullptr;
    g_terrain_vertex_count_uv = 0;
}

void psx_resolver_reset();
void release_terrain_batches() {
    psx_resolver_reset();
    for (auto& b : g_terrain_batches) {
        if (b.vbo) {
            const uint32_t bytes = uint32_t(b.vertex_count * sizeof(ProbeVertexUV));
            linearFree(b.vbo);
            if (g_owned_linear_bytes >= bytes) g_owned_linear_bytes -= bytes;
        }
        b.vbo = nullptr;
        if (b.indices) {
            const uint32_t bytes = uint32_t(b.quads.size() * 12u * sizeof(uint16_t));
            linearFree(b.indices);
            if (g_owned_linear_bytes >= bytes) g_owned_linear_bytes -= bytes;
            b.indices = nullptr;
        }
        if (b.colors) {
            const uint32_t bytes = uint32_t(b.vertex_count * 3u * sizeof(float));
            linearFree(b.colors);
            if (g_owned_linear_bytes >= bytes) g_owned_linear_bytes -= bytes;
            b.colors = nullptr;
        }
        release_gpu_texture(b.texture, b.texture_ready);
    }
    std::vector<TerrainBatch>().swap(g_terrain_batches);
}

void release_terrain_overlay() {
    require_gpu_idle_for_release();
    for (auto& o : g_terrain_overlay) {
        if (!o.vbo) continue;
        const uint32_t bytes = uint32_t(o.vertex_count * o.stride);
        linearFree(o.vbo);
        if (g_owned_linear_bytes >= bytes) g_owned_linear_bytes -= bytes;
    }
    std::vector<TerrainOverlay>().swap(g_terrain_overlay);
}

void release_player_materials() {
    psx_resolver_reset();
    require_gpu_idle_for_release();
    for (auto& m : g_player_materials) release_gpu_texture(m.texture, m.texture_ready);
    std::vector<GpuMaterial>().swap(g_player_materials);
}

void release_actor_materials() {
    psx_resolver_reset();
    require_gpu_idle_for_release();
    for(auto& m:g_actor_materials)release_gpu_texture(m.texture,m.texture_ready);
    std::vector<GpuMaterial>().swap(g_actor_materials);
    for(auto& m:g_stage_bg_materials)release_gpu_texture(m.texture,m.texture_ready);
    std::vector<GpuMaterial>().swap(g_stage_bg_materials);
    g_stage_bg_layers={};g_stage_bg_active=false;g_stage_bg_prev_eye.reset();
}

void release_scene_materials() {
    psx_resolver_reset();
    require_gpu_idle_for_release();
    for(auto& m:g_scene_materials)release_gpu_texture(m.texture,m.texture_ready);
    std::vector<GpuMaterial>().swap(g_scene_materials);
}
void release_scene_actor40_materials() {
    require_gpu_idle_for_release();
    for(auto& m:g_scene_actor40_materials)release_gpu_texture(m.texture,m.texture_ready);
    std::vector<GpuMaterial>().swap(g_scene_actor40_materials);
}

void release_all_render_resources() {
    require_gpu_idle_for_release();
    release_terrain_overlay();
    g_terrain_patch.reset();
    g_terrain_patch_generation = UINT64_MAX;
    release_terrain_0143();
    release_terrain_uv_flat();
    release_terrain_batches();
    release_player_materials();
    release_actor_materials();
    release_scene_materials();
    release_scene_actor40_materials();
}

void push_quad_0143(std::vector<ProbeVertex0143>& dst, const l3::ExpandedRenderPrimitive& p) {
    const unsigned order[6] = {0,1,2,0,2,3};
    for (unsigned oi : order)
        dst.push_back(world_vertex_0143(float(p.world_x[oi]), float(p.world_y[oi]), float(p.world_z[oi])));
}

void push_quad_uv(std::vector<ProbeVertexUV>& dst, const l3::ExpandedRenderPrimitive& p) {
    // Full Positive IDX XYZ/strip decoding is separately selectable. It keeps
    // each UV associated with its vertex; legacy UV and0143 retain their fan.
    const std::array<uint8_t,6> legacy{{0,1,2,0,2,3}};
    const auto& order = terrain_xyz_active() ? l3::kTerrainCandidateStripIndices : legacy;
    for (unsigned oi : order) {
        const float u = (float(p.uv[oi * 2u]) + 0.5f) / 256.0f;
        // tex3ds uses bottom-origin V for top-to-bottom source image rows.
        const float v = 1.0f - (float(p.uv[oi * 2u + 1u]) + 0.5f) / 256.0f;
        dst.push_back(world_vertex_uv(float(p.world_x[oi]), float(p.world_y[oi]), float(p.world_z[oi]), u, v));
    }
}

uint64_t validate_area_vertex_budget(const l3::RuntimeMap& map,
                                const l3::St00RenderSource& render,size_t area_index) {
    const uint64_t max_primitives=kTerrainBufferLimit/sizeof(ProbeVertexUV)/6u;
    return terrain_xyz_active()
        ? l3::count_area_combined_mid_primitives(map,render,area_index,max_primitives)
        : l3::count_area_render_primitives(map,render,area_index,max_primitives);
}

size_t next_diagnostic_area(const l3::RuntimeMap& map,const l3::St00RenderSource& render,size_t start) {
    const uint64_t cap=kTerrainBufferLimit/sizeof(ProbeVertexUV)/6u;
    if (terrain_xyz_active()) {
        const auto next=l3::next_area_with_mid_terrain(map,render,start,cap);
        if (next) return *next;
    } else if (!map.areas.empty() && start<map.areas.size()) {
        for (size_t offset=0;offset<map.areas.size();++offset) {
            const size_t area=(start+offset)%map.areas.size();
            if (validate_area_vertex_budget(map,render,area)) return area;
        }
    }
    throw std::runtime_error("package has no renderable diagnostic area");
}

bool swappable_descriptor(const l3::RuntimeMap& map, uint16_t descriptor) {
    return descriptor < map.descriptors.size() && (map.descriptors[descriptor].word0 & 0x1000u);
}
// IDX cells an E0/07 gate rewrites (0x80115B64/0x80115CA4); tracked by the
// terrain patch like door cells even though the closed word0 0x40500 has no
// 0x1000 pair.
static std::vector<uint16_t> g_extra_swappable_idx;
void set_e007_gate_cells(const l3::TutorialRuntimeArea& area, const l3::RuntimeMap& map, size_t area_index) {
    g_extra_swappable_idx.clear();
    for (const auto& instance : area.stage.instances) {
        const auto& o = instance.object;
        if (o.source_class != 0xE0 || o.subtype != 7 || o.source_param3 != 0) continue;
        if (const auto gate = l3::source_e007_init_80115a88(map, area_index, o.source_position, 0, false))
            g_extra_swappable_idx.push_back(gate->idx_cell);
    }
    // E0/08 doors with parameter & 0x4F own a cell too (0x80116750).
    for (const auto& instance : area.stage.instances) {
        const auto& o = instance.object;
        if (o.source_class != 0xE0 || o.subtype != 8 || o.source_param3 < 0x80) continue;
        if (const auto door = l3::source_e008_init_80115eac(map, area_index, o.source_position, o.source_param3, false, false))
            if (door->idx_cell) g_extra_swappable_idx.push_back(*door->idx_cell);
    }
}

template <typename Fn>
void for_each_area_primitive(const l3::RuntimeMap& map,
                             const l3::St00RenderSource& render,
                             size_t area_index,
                             Fn&& fn) {
    if (area_index >= map.areas.size()) throw std::runtime_error("terrain area outside map");
    const auto& area = map.areas[area_index];
    g_area_primitive_count=0;g_area_min_y=g_area_max_y=0;
    g_area_primitive_negative=false;
    if (terrain_xyz_active()) {
        // Positive grid entries are visibility aliases, not packed rotations.
        // ROCK_NEO 0x80021834 marks IDX bits; 0x80024bac draws each once using
        // authored IDX XYZ and raw6 bank selection. The legacy branch below
        // remains the independently selectable 0143/UV fallback.
        const auto placement = l3::collect_area_positive_placement(map, area_index);
        for (const auto& instance : placement.instances) {
            if (g_area_idx_filter && std::find(g_area_idx_filter->begin(), g_area_idx_filter->end(),
                                               instance.idx_index) == g_area_idx_filter->end()) continue;
            const bool tracked = swappable_descriptor(map, instance.descriptor_index) ||
                std::find(g_extra_swappable_idx.begin(), g_extra_swappable_idx.end(), instance.idx_index) != g_extra_swappable_idx.end();
            if (g_terrain_patch_recording && tracked) g_terrain_patch.bake(instance.idx_index, instance.descriptor_index);
            g_area_primitive_idx = tracked ? instance.idx_index : uint16_t(0xFFFFu);
            g_area_primitive_cell = instance.idx_index;
            if (instance.descriptor_index == 0xFFFFu) continue;
            const auto prims = l3::expand_positive_terrain_descriptor_lod(render,
                instance.descriptor_index, instance.bank, g_area_lod,
                instance.origin, 0);
            g_area_primitive_lods = uint8_t(1u << unsigned(g_area_lod));
            if (g_area_lod != l3::St00Lod::Mid) {
                const auto mid = l3::expand_positive_terrain_descriptor_lod(render,
                    instance.descriptor_index, instance.bank, l3::St00Lod::Mid, instance.origin, 0);
                const auto same = [](const l3::ExpandedRenderPrimitive& a, const l3::ExpandedRenderPrimitive& b) {
                    return a.prefix == b.prefix && a.material_word == b.material_word &&
                        a.texture_binding_known == b.texture_binding_known && a.uv == b.uv &&
                        a.world_x == b.world_x && a.world_y == b.world_y && a.world_z == b.world_z;
                };
                if (std::equal(prims.begin(), prims.end(), mid.begin(), mid.end(), same)) {
                    if (g_area_lod_shared) g_area_lod_shared->push_back({uint32_t(instance.idx_index), uint8_t(g_area_lod)});
                    continue;
                }
            }
            for (const auto& primitive : prims) {
                if (!g_area_primitive_count) g_area_min_y=g_area_max_y=primitive.world_y[0];
                for (int32_t y : primitive.world_y) {
                    g_area_min_y=std::min(g_area_min_y,y);
                    g_area_max_y=std::max(g_area_max_y,y);
                }
                fn(primitive);
                ++g_area_primitive_count;
            }
        }
        g_area_primitive_idx = 0xFFFFu;
        // Negative cells carry no IDX descriptor; a swap overlay skips them.
        // They get the same LOD passes (0x8002196C cuts on the cell depth).
        if (g_area_idx_filter) return;
        g_area_primitive_lods = uint8_t(1u << unsigned(g_area_lod));
        g_area_primitive_negative=true;
        const auto negative = l3::collect_area_negative_placement(map, render, area_index);
        uint32_t unknown_materials = 0;
        for (const auto& instance : negative.instances) {
            const auto* binding = l3::find_negative_material_binding(g_negative_materials, area_index, instance.packed_cell);
            if (!binding) ++unknown_materials;
            g_area_primitive_cell = instance.local_cell;
            const auto prims = l3::expand_negative_terrain_lod(render, instance, binding, g_area_lod);
            if (g_area_lod != l3::St00Lod::Mid) {
                const auto mid = l3::expand_negative_terrain_lod(render, instance, binding, l3::St00Lod::Mid);
                const auto same = [](const l3::ExpandedRenderPrimitive& a, const l3::ExpandedRenderPrimitive& b) {
                    return a.prefix == b.prefix && a.material_word == b.material_word &&
                        a.texture_binding_known == b.texture_binding_known && a.uv == b.uv &&
                        a.world_x == b.world_x && a.world_y == b.world_y && a.world_z == b.world_z;
                };
                if (std::equal(prims.begin(), prims.end(), mid.begin(), mid.end(), same)) {
                    if (g_area_lod_shared) g_area_lod_shared->push_back({instance.local_cell | 0x80000000u, uint8_t(g_area_lod)});
                    continue;
                }
            }
            for (const auto& primitive : prims) {
                if (!g_area_primitive_count) g_area_min_y=g_area_max_y=primitive.world_y[0];
                for (int32_t y : primitive.world_y) { g_area_min_y=std::min(g_area_min_y,y); g_area_max_y=std::max(g_area_max_y,y); }
                fn(primitive); ++g_area_primitive_count;
            }
        }
        hardware_test_line("NEG bound:%lu omitted:%lu mat?:%lu", (unsigned long)negative.instances.size(),
            (unsigned long)(negative.default_cells_unbound+negative.special_cells_unbound), (unsigned long)unknown_materials);
        hardware_test_line("IDX unique:%lu aliases:%lu special:%lu",
            static_cast<unsigned long>(placement.instances.size()),
            static_cast<unsigned long>(placement.duplicate_occurrences),
            static_cast<unsigned long>(placement.negative_cells));
        return;
    }
    for (uint32_t local = 0; local < area.cell_count; ++local) {
        const uint32_t ci = area.cell_first + local;
        if (ci >= map.cells.size()) throw std::runtime_error("terrain cell range escaped map");
        const int16_t packed = map.cells[ci];
        if (packed <= 0) continue;
        const size_t ii = static_cast<uint16_t>(packed);
        if (ii >= map.idx.size()) throw std::runtime_error("terrain IDX escaped map");
        const auto& idx = map.idx[ii];
        if (g_area_idx_filter && std::find(g_area_idx_filter->begin(), g_area_idx_filter->end(),
                                           uint16_t(ii)) == g_area_idx_filter->end()) continue;
        const bool tracked = swappable_descriptor(map, idx.descriptor_index);
        if (g_terrain_patch_recording && tracked) g_terrain_patch.bake(uint16_t(ii), idx.descriptor_index);
        g_area_primitive_idx = tracked ? uint16_t(ii) : uint16_t(0xFFFFu);
        g_area_primitive_cell = uint32_t(ii);
        if (idx.descriptor_index == 0xFFFFu || idx.descriptor_index >= render.descriptors.size()) continue;
        const uint32_t lx = local % area.width, lz = local / area.width;
        const int32_t gx = int32_t(area.start_x) + int32_t(lx);
        const int32_t gz = int32_t(area.start_z) + int32_t(lz);
        const l3::St00CellOrigin origin{(gx * 0x200) - 0x7F00, idx.y, (gz * 0x200) - 0x7F00};
        const auto prims = l3::expand_st00_descriptor_lod(render, idx.descriptor_index,
            l3::St00RenderBank::Primary, l3::St00Lod::Mid, origin,
            static_cast<uint16_t>(packed), 0);
        for (const auto& p : prims) {
            if (!g_area_primitive_count) g_area_min_y=g_area_max_y=p.world_y[0];
            for (int32_t y : p.world_y) {
                g_area_min_y=std::min(g_area_min_y,y);
                g_area_max_y=std::max(g_area_max_y,y);
            }
            fn(p);
            ++g_area_primitive_count;
        }
    }
    g_area_primitive_idx = 0xFFFFu;
}

l3::AreaInspectionEntry inspection_entry(const l3::RuntimeMap& map, const l3::St00RenderSource& render, size_t area) {
    validate_area_vertex_budget(map,render,area);
    l3::AreaInspectionGeometry geometry(kTerrainBufferLimit/sizeof(ProbeVertexUV)/6u);
    for_each_area_primitive(map,render,area,[&](const l3::ExpandedRenderPrimitive& p){geometry.add(p);});
    const auto result=l3::choose_area_inspection_entry(map,area,geometry,g_view_settings);
    hardware_test_line("VIEW CANDIDATE seen:%lu/%lu temp:%lu", (unsigned long)result.primitives_with_visible_vertex,
        (unsigned long)result.primitive_count,(unsigned long)geometry.storage_bytes());
    const auto negative=l3::collect_area_negative_placement(map,render,area);
    size_t unknown_materials=0;
    for (const auto& instance:negative.instances)
        if (!l3::find_negative_material_binding(g_negative_materials,area,instance.packed_cell)) ++unknown_materials;
    hardware_test_visibility_event(area,negative.instances.size(),negative.default_cells_unbound,
        negative.special_cells_unbound,unknown_materials,result.primitives_with_visible_vertex,
        geometry.storage_bytes(),l3::area_inspection_candidate_name(result.candidate_source));
    geometry.release();
    if (!result.valid || !result.primitives_with_visible_vertex) throw std::runtime_error("no diagnostic entry admits terrain");
    return result;
}

void rebuild_terrain_0143(const l3::RuntimeMap& map, const l3::St00RenderSource& render, size_t area_index) {
    release_all_render_resources();
    std::vector<ProbeVertex0143> cpu;
    g_terrain_patch_recording = true;
    for_each_area_primitive(map, render, area_index, [&](const l3::ExpandedRenderPrimitive& p) {
        const size_t first = cpu.size();
        push_quad_0143(cpu, p);
        if (g_area_primitive_idx != 0xFFFFu)
            g_terrain_patch.add_span(g_area_primitive_idx, 0, uint32_t(first), uint32_t(cpu.size() - first));
    });
    g_terrain_patch_recording = false;
    if (cpu.empty()) throw std::runtime_error("selected area produced no terrain vertices");
    const size_t bytes = cpu.size() * sizeof(ProbeVertex0143);
    g_terrain_vbo_0143 = static_cast<ProbeVertex0143*>(linearAlloc(bytes));
    if (!g_terrain_vbo_0143) throw std::runtime_error("linearAlloc failed for 0143 terrain VBO");
    std::memcpy(g_terrain_vbo_0143, cpu.data(), bytes);
    g_terrain_vertex_count_0143 = cpu.size();
    g_owned_linear_bytes += uint32_t(bytes);
}

void rebuild_terrain_uv_flat(const l3::RuntimeMap& map, const l3::St00RenderSource& render, size_t area_index) {
    release_all_render_resources();
    std::vector<ProbeVertexUV> cpu;
    g_terrain_patch_recording = true;
    for_each_area_primitive(map, render, area_index, [&](const l3::ExpandedRenderPrimitive& p) {
        const size_t first = cpu.size();
        push_quad_uv(cpu, p);
        if (g_area_primitive_idx != 0xFFFFu)
            g_terrain_patch.add_span(g_area_primitive_idx, 0, uint32_t(first), uint32_t(cpu.size() - first));
    });
    g_terrain_patch_recording = false;
    if (cpu.empty()) throw std::runtime_error("selected area produced no UV terrain vertices");
    const size_t bytes = cpu.size() * sizeof(ProbeVertexUV);
    g_terrain_vbo_uv = static_cast<ProbeVertexUV*>(linearAlloc(bytes));
    if (!g_terrain_vbo_uv) throw std::runtime_error("linearAlloc failed for UV terrain VBO");
    std::memcpy(g_terrain_vbo_uv, cpu.data(), bytes);
    g_terrain_vertex_count_uv = cpu.size();
    g_owned_linear_bytes += uint32_t(bytes);
}

// Pages whose CLUT lies in the 0x800AD168 mirror rows (VRAM y 240..255 /
// 496..511): the family-C0 palette objects rewrite those colours at runtime,
// so each page keeps its indices in CTR tile order for re-colouring.
struct RuntimePalettePage { uint32_t word = 0; uint16_t clut_x = 0, clut_y = 0, entries = 0; std::vector<uint8_t> tiled; };
static std::vector<RuntimePalettePage> g_runtime_palette_pages;
static std::optional<l3::SourcePaletteC0Profile> g_palette_c0;
static l3::SourcePaletteBuffer g_palette_buffer;
static l3::SourceSceneFaceProfile g_face_profile;
static l3::SourceSceneFaceState g_face_state;
void register_runtime_palette_page(const l3::MaterialCacheEntry& e) {
    const uint16_t clut = uint16_t(e.material_word >> 16);
    const uint16_t x = uint16_t((clut & 0x3Fu) * 16u), y = uint16_t(clut >> 6);
    if (!e.resolved || !l3::palette_bank_row(x, y)) return;
    for (const auto& p : g_runtime_palette_pages) if (p.word == e.material_word) return;
    RuntimePalettePage page; page.word = e.material_word; page.clut_x = x; page.clut_y = y; page.entries = e.palette_entries;
    // Tile order of the index plane: run the RGBA tiler with the index in R.
    std::vector<uint8_t> linear(e.indices.size() * 4u, 0);
    for (size_t i = 0; i < e.indices.size(); ++i) linear[i * 4u] = e.indices[i];
    const auto tiled = l3::ctr_rgba8_tiled_abgr(linear, l3::kL3MaterialTextureWidth, l3::kL3MaterialTextureHeight);
    page.tiled.resize(e.indices.size());
    for (size_t i = 0; i < page.tiled.size(); ++i) page.tiled[i] = tiled[i * 4u + 3u];
    g_runtime_palette_pages.push_back(std::move(page));
}
// Re-colour every uploaded copy of the pages whose mirror row changed, with
// material_page_rgba8's rules (word 0 transparent, STP alpha 0x80).
void recolour_runtime_palette_pages(uint64_t rows) {
    for (const auto& page : g_runtime_palette_pages) {
        const size_t row = page.clut_y < 256u ? 32u + (page.clut_y - 240u) : 48u + (page.clut_y - 496u);
        if (!((rows >> row) & 1u)) continue;
        std::array<uint32_t,256> lut{};
        bool complete = true;
        for (size_t i = 0; i < page.entries; ++i) {
            const size_t at = row * l3::kSourcePaletteRowWords + page.clut_x + i;
            if (at >= g_palette_buffer.words.size() || !g_palette_buffer.known[at]) { complete = false; break; }
            const uint16_t c = g_palette_buffer.words[at];
            const auto e5 = [](uint16_t v) { v &= 31u; return uint32_t((v << 3) | (v >> 2)); };
            const uint32_t a = c == 0 ? 0u : ((c & 0x8000u) ? 0x80u : 0xFFu);
            lut[i] = a | (e5(c >> 10) << 8) | (e5(c >> 5) << 16) | (e5(c) << 24);   // A,B,G,R bytes
        }
        if (!complete) continue;
        const auto paint = [&](C3D_Tex& tex) {
            auto* d = static_cast<uint32_t*>(tex.data);
            if (!d) return;
            for (size_t k = 0; k < page.tiled.size(); ++k) d[k] = lut[page.tiled[k]];
            GSPGPU_FlushDataCache(d, uint32_t(page.tiled.size() * 4u));
        };
        for (auto& b : g_terrain_batches) if (b.texture_ready && !(b.key >> 32) && b.material_word == page.word) paint(b.texture);
        for (auto& m : g_scene_materials) if (m.texture_ready && m.material_word == page.word) paint(m.texture);
    }
}
bool upload_material_texture(const l3::MaterialCacheEntry* e, C3D_Tex& tex) {
    if (!e || !e->resolved) return false;
    if (g_owned_texture_bytes > kAreaTextureLimit - kTexturePageBytes)
        throw std::runtime_error("area combined terrain/player GPU texture policy exceeded");
    register_runtime_palette_page(*e);
    const auto rgba = l3::material_page_rgba8(*e);
    if (rgba.size() != size_t(kTexturePageBytes))
        throw std::runtime_error("material RGBA page size mismatch");
    const auto gpu = l3::ctr_rgba8_tiled_abgr(rgba,
        l3::kL3MaterialTextureWidth, l3::kL3MaterialTextureHeight);
    if (!C3D_TexInit(&tex, l3::kL3MaterialTextureWidth, l3::kL3MaterialTextureHeight, GPU_RGBA8))
        throw std::runtime_error("C3D_TexInit failed for material page");
    C3D_TexSetFilter(&tex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexUpload(&tex, gpu.data());
    C3D_TexFlush(&tex);
    g_owned_texture_bytes += kTexturePageBytes;
    ++g_texture_count;
    return true;
}

// Optional per-area depth-ramp scales (materials/area_NN.l3cr).
static std::vector<l3::TerrainClutRampEntry> g_terrain_ramp;
// Folder of the per-area CLUT ramps: ST00's materials/, or a cutscene stage's
// own folder while it owns the terrain (the attract scene's attract/).
static const char* g_terrain_ramp_dir = "materials";
void load_terrain_ramp(size_t area) {
    g_terrain_ramp.clear();
    char rel[64];std::snprintf(rel,sizeof(rel),"%s/area_%02lu.l3cr",g_terrain_ramp_dir,static_cast<unsigned long>(area));
    try{
        const auto bytes=read_binary(std::strcmp(g_terrain_ramp_dir,"materials")==0?stage_path(rel):data_path(rel),1u<<20);
        g_terrain_ramp=l3::load_l3clut_ramp(bytes.data(),bytes.size());
    }catch(const std::exception& e){g_terrain_ramp.clear();boot_log(MML_BOOT_DATA,e.what());}
}

void rebuild_terrain_batches(const l3::RuntimeMap& map,
                             const l3::St00RenderSource& render,
                             const l3::MaterialCache* cache,
                             size_t area_index) {
    release_all_render_resources();
    load_terrain_ramp(area_index);
    std::map<uint64_t, std::vector<ProbeVertexUV>> cpu;
    std::map<uint64_t, std::vector<TerrainQuadInfo>> quads;
    g_terrain_patch_recording = true;
    const auto push = [&](const l3::ExpandedRenderPrimitive& p) {
        const uint64_t key = uint64_t(p.material_word) | (p.texture_binding_known ? 0u : (uint64_t{1} << 32));
        auto& dst = cpu[key];
        const size_t first = dst.size();
        push_quad_uv(dst, p);
        if (terrain_xyz_active()) quads[key].push_back({p.world_x, p.world_y, p.world_z, p.prefix, g_area_primitive_negative,
            g_area_primitive_cell, g_area_primitive_lods, p.uv});
        if (g_area_primitive_idx != 0xFFFFu)
            g_terrain_patch.add_span(g_area_primitive_idx, key, uint32_t(first), uint32_t(dst.size() - first));
    };
    for_each_area_primitive(map, render, area_index, push);
    std::map<uint64_t, size_t> mid_vertices;
    for (const auto& kv : cpu) mid_vertices[kv.first] = kv.second.size();
    // 0x800267AC draws each IDX at its Near/Far descriptor too; those passes
    // add only geometry that differs from Mid.
    if (terrain_xyz_active()) {
        std::vector<std::pair<uint32_t,uint8_t>> shared;
        g_area_lod_shared = &shared;
        try {
            for (const auto lod : {l3::St00Lod::Near, l3::St00Lod::Far}) {
                g_area_lod = lod;
                for_each_area_primitive(map, render, area_index, push);
            }
        } catch (...) { g_area_lod = l3::St00Lod::Mid; g_area_lod_shared = nullptr; throw; }
        g_area_lod = l3::St00Lod::Mid; g_area_lod_shared = nullptr;
        std::sort(shared.begin(), shared.end());
        for (auto& kv : quads)
            for (auto& q : kv.second)
                if (q.lods == 2u)
                    for (uint8_t lod : {uint8_t(0), uint8_t(2)})
                        if (std::binary_search(shared.begin(), shared.end(),
                                std::make_pair(q.negative ? (q.cell | 0x80000000u) : q.cell, lod)))
                            q.lods |= uint8_t(1u << lod);
    }
    g_terrain_patch_recording = false;
    // ST02 area 0 (the flight over the sea) has 1681 cells and no map
    // primitives: its picture is not map terrain. Outside ST00 an empty area
    // is legal and draws no terrain batches.
    if (cpu.empty()) {
        if (g_stage == 0) throw std::runtime_error("selected area produced no material batches");
        boot_log(MML_BOOT_DATA, "area has no map terrain primitives (stage area drawn by other owners)");
    }

    bool uploaded_one = false;
    g_terrain_batches.reserve(cpu.size());
    for (auto& kv : cpu) {
        TerrainBatch batch;
        batch.material_word = uint32_t(kv.first);
        batch.key = kv.first;
        batch.vertex_count = kv.second.size();
        batch.mid_vertex_count = mid_vertices[kv.first];
        const size_t bytes = batch.vertex_count * sizeof(ProbeVertexUV);
        batch.vbo = static_cast<ProbeVertexUV*>(linearAlloc(bytes));
        if (!batch.vbo) throw std::runtime_error("linearAlloc failed for terrain batch VBO");
        std::memcpy(batch.vbo, kv.second.data(), bytes);
        g_owned_linear_bytes += uint32_t(bytes);

        // Register ownership before a fallible texture upload so error cleanup
        // also releases the just-created vertex buffer.
        if (!(kv.first >> 32)) batch.ramp = l3::find_terrain_clut_ramp(g_terrain_ramp, batch.material_word);
        g_terrain_batches.push_back(batch);
        auto& owned_batch = g_terrain_batches.back();
        // Face-test index lists need the original quad order (6 vertices each)
        // and 16-bit indices.
        auto q = quads.find(kv.first);
        // Batches above 65535 vertices (one ground material covering an area,
        // e.g. ST06 area 0: 14040 Near quads) draw in 16-bit index chunks.
        if (q != quads.end() && q->second.size() * 6u == owned_batch.vertex_count) {
            const size_t index_bytes = q->second.size() * 12u * sizeof(uint16_t);
            owned_batch.indices = static_cast<uint16_t*>(linearAlloc(index_bytes));
            if (owned_batch.indices) {
                owned_batch.quads = std::move(q->second);
                g_owned_linear_bytes += uint32_t(index_bytes);
                const size_t color_bytes = owned_batch.vertex_count * 3u * sizeof(float);
                owned_batch.colors = static_cast<float*>(linearAlloc(color_bytes));
                if (owned_batch.colors) {
                    std::fill(owned_batch.colors, owned_batch.colors + owned_batch.vertex_count * 3u, 1.0f);
                    GSPGPU_FlushDataCache(owned_batch.colors, color_bytes);
                    g_owned_linear_bytes += uint32_t(color_bytes);
                }
            }
        }
        if (terrain_textures_requested() && cache && !(kv.first >> 32)) {
            const auto* e = l3::find_material_cache_entry(*cache, batch.material_word);
            const bool may_upload = all_terrain_textures_requested() || !uploaded_one;
            if (may_upload && e && e->resolved) {
                owned_batch.texture_ready = upload_material_texture(e, owned_batch.texture);
                uploaded_one = uploaded_one || owned_batch.texture_ready;
            }
        }
    }
    // Batches without a texture draw in plain vertex colour (white): list them.
    size_t untextured = 0;
    for (const auto& b : g_terrain_batches) {
        if (b.texture_ready) continue;
        ++untextured;
        const auto* e = cache && !(b.key >> 32) ? l3::find_material_cache_entry(*cache, b.material_word) : nullptr;
        hardware_test_trace("# terrain_untextured,stage=%u,area=%lu,word=%08lx,binding_known=%u,cache_entry=%u,resolved=%u,vertices=%lu",
            unsigned(g_stage), (unsigned long)area_index, (unsigned long)b.material_word, unsigned(!(b.key >> 32)),
            unsigned(e != nullptr), unsigned(e && e->resolved), (unsigned long)b.vertex_count);
    }
    hardware_test_trace("# terrain_batches,stage=%u,area=%lu,total=%lu,untextured=%lu",
        unsigned(g_stage), (unsigned long)area_index, (unsigned long)g_terrain_batches.size(), (unsigned long)untextured);
}

template <typename Vertex>
void add_terrain_overlay(uint64_t key, const std::vector<Vertex>& cpu, const C3D_Tex* texture) {
    if (cpu.empty()) return;
    const size_t bytes = cpu.size() * sizeof(Vertex);
    TerrainOverlay o;
    o.key = key; o.vertex_count = cpu.size(); o.stride = sizeof(Vertex); o.texture = texture;
    o.vbo = linearAlloc(bytes);
    if (!o.vbo) throw std::runtime_error("linearAlloc failed for terrain swap overlay");
    std::memcpy(o.vbo, cpu.data(), bytes);
    GSPGPU_FlushDataCache(o.vbo, bytes);
    g_owned_linear_bytes += uint32_t(bytes);
    g_terrain_overlay.push_back(o);
}

// Runs with the GPU frame owned (the previous frame has completed), so the
// baked buffers and the outgoing overlay are no longer being read.
void patch_terrain_descriptors(const l3::RuntimeMap& live, const l3::St00RenderSource& render, size_t area_index) {
    const auto plan = g_terrain_patch.plan(live);
    if (plan.empty() && plan.overlay.empty() && g_terrain_overlay.empty()) return;
    const size_t stride = use_uv_renderer() ? sizeof(ProbeVertexUV) : sizeof(ProbeVertex0143);
    const size_t touched = g_terrain_patch.apply(plan, stride,
        [](uint64_t key) -> uint8_t* {
            if (!use_uv_renderer()) return reinterpret_cast<uint8_t*>(g_terrain_vbo_0143);
            if (!use_material_batches()) return reinterpret_cast<uint8_t*>(g_terrain_vbo_uv);
            for (auto& b : g_terrain_batches) if (b.key == key) return reinterpret_cast<uint8_t*>(b.vbo);
            return nullptr;
        },
        [](uint8_t* p, size_t n) { GSPGPU_FlushDataCache(p, n); });
    release_terrain_overlay();
    // The overlay pass must not disturb the area's diagnostic geometry totals.
    const uint32_t saved_count = g_area_primitive_count;
    const int32_t saved_min_y = g_area_min_y, saved_max_y = g_area_max_y;
    g_area_idx_filter = &plan.overlay;
    try {
        if (plan.overlay.empty()) {
        } else if (!use_uv_renderer()) {
            std::vector<ProbeVertex0143> cpu;
            for_each_area_primitive(live, render, area_index, [&](const l3::ExpandedRenderPrimitive& p) { push_quad_0143(cpu, p); });
            add_terrain_overlay(0, cpu, nullptr);
        } else if (!use_material_batches()) {
            std::vector<ProbeVertexUV> cpu;
            for_each_area_primitive(live, render, area_index, [&](const l3::ExpandedRenderPrimitive& p) { push_quad_uv(cpu, p); });
            add_terrain_overlay(0, cpu, nullptr);
        } else {
            std::map<uint64_t, std::vector<ProbeVertexUV>> cpu;
            for_each_area_primitive(live, render, area_index, [&](const l3::ExpandedRenderPrimitive& p) {
                push_quad_uv(cpu[uint64_t(p.material_word) | (p.texture_binding_known ? 0u : (uint64_t{1} << 32))], p);
            });
            for (const auto& kv : cpu) {
                const C3D_Tex* texture = nullptr;
                for (const auto& b : g_terrain_batches)
                    if (b.key == kv.first && b.texture_ready) { texture = &b.texture; break; }
                add_terrain_overlay(kv.first, kv.second, texture);
            }
        }
    } catch (...) {
        g_area_idx_filter = nullptr;
        throw;
    }
    g_area_idx_filter = nullptr;
    g_area_primitive_count = saved_count; g_area_min_y = saved_min_y; g_area_max_y = saved_max_y;
    size_t overlay_vertices = 0;
    for (const auto& o : g_terrain_overlay) overlay_vertices += o.vertex_count;
    hardware_test_line("IDX swap patch hide:%lu restore:%lu spans:%lu overlay_idx:%lu overlay_verts:%lu saved:%lu",
        (unsigned long)plan.hide.size(), (unsigned long)plan.restore.size(), (unsigned long)touched,
        (unsigned long)plan.overlay.size(), (unsigned long)overlay_vertices,
        (unsigned long)g_terrain_patch.saved_bytes());
}

void rebuild_player_materials(const l3::MaterialCache* cache) {
    release_player_materials();
    if (!player_textures_requested() || !cache) return;
    g_player_materials.reserve(cache->entries.size());
    for (const auto& e : cache->entries) {
        GpuMaterial m;
        m.material_word = e.material_word;
        g_player_materials.push_back(m);
        auto& owned_material=g_player_materials.back();
        owned_material.texture_ready=upload_material_texture(&e,owned_material.texture);
    }
}

const GpuMaterial* find_player_gpu_material(uint32_t word) {
    for (const auto& m : g_player_materials)
        if (m.material_word == word) return &m;
    return nullptr;
}

const l3::PbdAnimationAction& choose_probe_action(const l3::PbdAnimation& animation) {
    for (const auto& a : animation.actions)
        if (a.action_index == 1 && a.m_is_frame_table && !a.angle_frames.empty()) return a;
    for (const auto& a : animation.actions)
        if (a.m_is_frame_table && !a.angle_frames.empty()) return a;
    throw std::runtime_error("main animation contains no frame-table action");
}

const std::array<uint16_t, l3::kPbdPackedAngleChannels>& fallback_probe_frame(
    const l3::PbdAnimationAction& action, const l3::RuntimeSession& session) {
    const size_t fi = (session.frame_counter() / 4u) % action.angle_frames.size();
    return action.angle_frames[fi];
}

void configure_terrain_attributes_0143(const ProbeVertex0143* vbo = g_terrain_vbo_0143) {
    C3D_AttrInfo* ai = C3D_GetAttrInfo();
    AttrInfo_Init(ai);
    AttrInfo_AddLoader(ai, 0, GPU_FLOAT, 3);
    AttrInfo_AddFixed(ai, 1);
    C3D_FixedAttribSet(1, 0.46f, 0.53f, 0.58f, 1.0f);
    C3D_BufInfo* bi = C3D_GetBufInfo();
    BufInfo_Init(bi);
    if (vbo)
        BufInfo_Add(bi, vbo, sizeof(ProbeVertex0143), 1, 0x0);
}

void configure_terrain_attributes_uv(const ProbeVertexUV* vbo, const float* colors = nullptr) {
    if (colors) {
        // Colour as a second stream: attribute 2 (shader v1) from its own buffer.
        C3D_AttrInfo* ai = C3D_GetAttrInfo();
        AttrInfo_Init(ai);
        AttrInfo_AddLoader(ai, 0, GPU_FLOAT, 3);
        AttrInfo_AddLoader(ai, 2, GPU_FLOAT, 2);
        AttrInfo_AddLoader(ai, 1, GPU_FLOAT, 3);
        C3D_BufInfo* bi = C3D_GetBufInfo();
        BufInfo_Init(bi);
        if (!vbo || BufInfo_Add(bi, vbo, sizeof(ProbeVertexUV), 2, 0x10) < 0 ||
            BufInfo_Add(bi, colors, 3 * sizeof(float), 1, 0x2) < 0)
            throw std::runtime_error("enhanced terrain colour buffer admission failed");
        return;
    }
    C3D_AttrInfo* ai = C3D_GetAttrInfo();
    AttrInfo_Init(ai);
    // Keep fetched slots contiguous: slot0 -> shader v0 (position),
    // slot1 -> v2 (UV), slot2 -> v1 (fixed colour). FixedAttribSet uses
    // the attribute slot, not the destination shader-register index.
    AttrInfo_AddLoader(ai, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(ai, 2, GPU_FLOAT, 2);
    const int colour_slot = AttrInfo_AddFixed(ai, 1);
    if (colour_slot != 2) throw std::runtime_error("enhanced colour attribute admission failed");
    C3D_FixedAttribSet(colour_slot, 1.0f, 1.0f, 1.0f, 1.0f);
    C3D_BufInfo* bi = C3D_GetBufInfo();
    BufInfo_Init(bi);
    if (!vbo || BufInfo_Add(bi, vbo, sizeof(ProbeVertexUV), 2, 0x10) < 0)
        throw std::runtime_error("enhanced terrain vertex buffer admission failed");
}

void configure_immediate_attributes_0143() {
    C3D_AttrInfo* ai = C3D_GetAttrInfo();
    AttrInfo_Init(ai);
    AttrInfo_AddLoader(ai, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(ai, 1, GPU_FLOAT, 4);
}

void configure_immediate_attributes_uv() {
    C3D_AttrInfo* ai = C3D_GetAttrInfo();
    AttrInfo_Init(ai);
    AttrInfo_AddLoader(ai, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(ai, 1, GPU_FLOAT, 4);
    AttrInfo_AddLoader(ai, 2, GPU_FLOAT, 2);
}

void configure_texenv_0143() {
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
}

void configure_texenv_uv(bool textured) {
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    if (textured) {
        C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
    } else {
        C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
    }
}

bool draw_source_subtract_uv(uint8_t r,uint8_t g,uint8_t b,uint16_t width,uint16_t height) {
    if(!use_uv_renderer()||width!=320||height!=240)return false;
    // Original semitransparent TILE62 + E1000140 subtracts its grayscale
    // from the scene. Extend its full-screen coverage to the400x240 viewport.
    // PICA quantization and native scheduling still require device/reference
    // comparison; this adapter makes no PS1 packet-address claim.
    C3D_Mtx identity;Mtx_Identity(&identity);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,g_u_projection,&identity);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,g_u_model_view,&identity);
    configure_immediate_attributes_uv();configure_texenv_uv(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    C3D_AlphaTest(false,GPU_ALWAYS,0);
    C3D_AlphaBlend(GPU_BLEND_REVERSE_SUBTRACT,GPU_BLEND_ADD,
        GPU_ONE,GPU_ONE,GPU_ONE,GPU_ZERO);
    constexpr float points[6][2]={{-1,-1},{1,-1},{1,1},{-1,-1},{1,1},{-1,1}};
    // Original undithered TILE converts RGB8 to RGB5 before subtraction.
    // Expand with the same convention as cooked materials; low bits must
    // not darken the scene before they reach the source's next RGB5 step.
    const auto channel=[](uint8_t v) {
        const unsigned five=v>>3;
        return float((five<<3)|(five>>2))/255.0f;
    };
    ++g_runtime_diag.draw_calls;
    C3D_ImmDrawBegin(GPU_TRIANGLES);
    for(const auto& point:points) {
        C3D_ImmSendAttrib(point[0],point[1],0.0f,1.0f);
        C3D_ImmSendAttrib(channel(r),channel(g),channel(b),1.0f);
        C3D_ImmSendAttrib(0.0f,0.0f,0.0f,0.0f);
        ++g_submitted_vertices;
    }
    C3D_ImmDrawEnd();
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    if(alpha_requested())C3D_AlphaTest(true,GPU_GREATER,0);
    return true;
}

// Fade type 21's bands (0x80019210): per-row summed B - F subtraction over
// the 400-pixel row, drawn in 2-pixel strips in screen space.
void draw_source_subtract_rows_uv(const std::array<uint16_t,240>& rows) {
    if(!use_uv_renderer())return;
    C3D_Mtx tilt;Mtx_OrthoTilt(&tilt,0.f,400.f,240.f,0.f,-1.f,1.f,true);
    C3D_Mtx identity;Mtx_Identity(&identity);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,g_u_projection,&tilt);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,g_u_model_view,&identity);
    configure_immediate_attributes_uv();configure_texenv_uv(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    C3D_AlphaTest(false,GPU_ALWAYS,0);
    C3D_AlphaBlend(GPU_BLEND_REVERSE_SUBTRACT,GPU_BLEND_ADD,GPU_ONE,GPU_ONE,GPU_ONE,GPU_ZERO);
    ++g_runtime_diag.draw_calls;
    C3D_ImmDrawBegin(GPU_TRIANGLES);
    for(int y=0;y<240;y+=2){
        const unsigned v=std::min<unsigned>(255u,rows[size_t(y)]);
        if(!v)continue;
        const unsigned five=v>>3;const float c=float((five<<3)|(five>>2))/255.f;
        const float y0=float(y),y1=float(y+2);
        const float quad[6][2]={{0,y0},{400,y0},{400,y1},{0,y0},{400,y1},{0,y1}};
        for(const auto& q:quad){
            C3D_ImmSendAttrib(q[0],q[1],0.0f,1.0f);C3D_ImmSendAttrib(c,c,c,1.0f);C3D_ImmSendAttrib(0.0f,0.0f,0.0f,0.0f);
            ++g_submitted_vertices;
        }
    }
    C3D_ImmDrawEnd();
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    if(alpha_requested())C3D_AlphaTest(true,GPU_GREATER,0);
}

void draw_source_fade_uv(const l3::SourceFadePresentation& fade) {
    if(fade.visible&&fade.subtract_from_scene)
        (void)draw_source_subtract_uv(fade.grayscale,fade.grayscale,fade.grayscale,fade.width,fade.height);
}

void send_immediate_0143(float x, float y, float z, float r, float g, float b, float a=1.0f) {
    const auto v = world_vertex_0143(x,y,z);
    ++g_submitted_vertices;
    C3D_ImmSendAttrib(v.x,v.y,v.z,1.0f);
    C3D_ImmSendAttrib(r,g,b,a);
}

void send_immediate_uv(float x, float y, float z, float r, float g, float b,
                       float u=0.0f, float v=0.0f, float a=1.0f) {
    const auto q = world_vertex_uv(x,y,z);
    ++g_submitted_vertices;
    C3D_ImmSendAttrib(q.x,q.y,q.z,1.0f);
    C3D_ImmSendAttrib(r,g,b,a);
    C3D_ImmSendAttrib(u,v,0.0f,0.0f);
}

void draw_player_0143(const std::vector<l3::PlayerVisualPrimitive>& local_visuals,
                      const l3::PbdMainSkeleton& skeleton,
                      const l3::PbdAnimationAction& action,
                      const l3::ReferenceTables& refs,
                      const l3::RuntimeSession& session) {
    // Keep this function behavior-identical to 0.0.14.3 for the renderer fallback.
    const size_t fi = (session.frame_counter() / 4u) % action.angle_frames.size();
    const auto bank = l3::decode_pbd_main_pose_bank(action.angle_frames[fi]);
    const auto matrices = l3::build_player_pose_matrices(skeleton, bank);
    const auto posed = l3::pose_player_visuals(local_visuals, matrices);
    if(posed.empty())return;
    const auto pos = session.player_position();
    const auto& trig = refs.trig[session.player_yaw() & 0x0FFFu];
    const float sn = float(trig.sin_q12) / 4096.0f;
    const float cs = float(trig.cos_q12) / 4096.0f;

    configure_texenv_0143();
    configure_immediate_attributes_0143();
    ++g_runtime_diag.draw_calls;
    C3D_ImmDrawBegin(GPU_TRIANGLES);
    for (const auto& p : posed) {
        const unsigned tri_order[6] = {0,1,2,0,2,3};
        const unsigned count = p.vertex_count == 3 ? 3u : 6u;
        for (unsigned oi=0; oi<count; ++oi) {
            const unsigned vi = p.vertex_count == 3 ? oi : tri_order[oi];
            const auto& q = p.position[vi];
            const float rx = q.x * cs - q.z * sn;
            const float rz = q.x * sn + q.z * cs;
            send_immediate_0143(float(pos.x)+rx, float(pos.y)+q.y, float(pos.z)+rz,
                                float(p.r)/255.0f, float(p.g)/255.0f, float(p.b)/255.0f);
        }
    }
    C3D_ImmDrawEnd();
}

// Owner-local inspection setup only. Explicit source-area identity and raw
// coordinates are validated; this is never a retail spawn/save/progression rule.
// FRONTEND_DIAGNOSTIC unattended input script (diagnostic_autoplay.txt).
// Lines: "<frames> <3DS key mask hex> <circle x> <circle y>". When present the
// display probes are skipped and the gameplay loop reads these keys instead
// of HID; the app exits when the script ends. Never part of normal play.
struct DiagnosticAutoplayStep { uint32_t frames=0; u32 keys=0; int16_t cx=0, cy=0; };
// Key mask 0xFFFFF: steer to the first live reward pickup with the tank
// controls (turn until facing it, then walk); the turn sign is learned.
constexpr u32 kAutoplaySteerToPickup=0xfffffu;
// Key mask 0xFFFFE: steer to world point (circle x, circle y) = (x, z).
constexpr u32 kAutoplaySteerToPoint=0xffffeu;
// Event-driven steps (frames = timeout); each ends early on its condition.
// 0xFFFFD: answer dialogue (A every 12 frames, choices Right then A) until no
//          message has been open for 20 frames.
// 0xFFFFC: wait until story flag cx is set.
// 0xFFFFB: steer to (cx, cy) like 0xFFFFE, answering dialogue on the way;
//          ends within 64 units.
// 0xFFFFA: face the nearest visible class-0x20 actor within cx units and fire
//          (Y) every 8 frames; ends after 60 frames with none in range.
//          cy: approach band (> 0 backpedal inside it, < 0 sidestep inside it).
// 0xFFFF9: face point (cx, cy) and fire every 8 frames for the whole step.
// 0xFFFF8: door: steer to (cx, cy) like 0xFFFFE and tap A every 16 frames,
//          until z >= cy or the area changes.
// 0xFFFF7: as 0xFFFFA, sliding left / right (D-pad, Turn setting profile 0) and
//          switching every 40 frames, to step out of aimed shots (S11).
// 0xFFFF6: DIAGNOSTIC / CANDIDATE: player armor +0x16C = cx from now on (damage - damage*armor/4,
//          at least 1; 0x8004174C), for routes that only check what follows a fight.
constexpr u32 kAutoplayTalk=0xffffdu,kAutoplayWaitFlag=0xffffcu,kAutoplaySteerUntil=0xffffbu,kAutoplayFight=0xffffau,
              kAutoplayShootAt=0xffff9u,kAutoplayDoor=0xffff8u,kAutoplayFightDodge=0xffff7u,kAutoplayArmor=0xffff6u;
static std::vector<std::array<int,2>> g_autoplay_enemies;
// Player hit box 0x8003C36C: target +0x188 (0x800B5338) and the last pose
// part-8 point (+0x3E8) from the integer pose pass.
static l3::SourceHitProxyTarget g_player_proxy_target{0x800b5338u};
static std::optional<std::array<int16_t,3>> g_player_point_3e8;
// Main phase 9 (game over) and whether this update freezes gameplay.
static l3::SourceGameOverState g_game_over;
static bool g_game_over_freeze=false, g_game_over_front_end_logged=false;
// Game over ends in 0x80016798's front-end request: the original returns to the
// title (PSXRecomp, tutorial death from savestate 3: main 9/6 -> stage 0 area 0 ->
// main 1 title with NEW GAME/CONTINUE/OPTION; NEW GAME restarts at 80/80).
static bool g_return_to_title=false, g_skip_intro_once=false;
// The shared target every effect-128 proxy names (0x800A86C0).
static l3::SourceHitProxyTarget g_effect_shared_target{0x800a86c0u};
struct DiagnosticAutoplay {
    bool active=false; std::vector<DiagnosticAutoplayStep> steps;
    size_t index=0; uint32_t used=0; u32 previous=0;
    int turn_sign=1; int last_gap=-1; bool last_turned=false;
    // Fight steps: the turn key sent last frame (-1 none, 0 right, 1 left) and the heading then.
    int fight_last_left=-1; int fight_last_heading=0;
};
static DiagnosticAutoplay g_autoplay;
// DIAGNOSTIC / CANDIDATE: player armor (+0x16C) set by a route's 0xFFFF6 step; 0 = untouched.
// Only an autoplay route file can set it, so a normal boot never does.
static int8_t g_autoplay_armor=0;
// Autoplay only: the Area 3 boss is winding up a slam (substate 6, phase <= 3).
static bool g_autoplay_boss_slam=false;
// DIAGNOSTIC (diagnostic_padlog.txt present): the PSX pad mask the session got on each
// game update, with the player's pose, for replaying the same inputs on PSXRecomp
// and finding the first divergence. One line per change, else every 30 updates.
static int g_padlog=-1;static uint64_t g_padlog_last=~uint64_t(0);
static int g_autoplay_boss_x=0;
// Autoplay combat (diagnostic only): face the target and fire, keeping it in
// a distance band. approach > 0: walk in to `approach`, backpedal (still
// facing and firing) under approach - 200; approach == 0: only backpedal
// under 380. (Stepping inside the slam shockwave band, 260..320, was tried
// and dropped: the boss body hit Mega Man there.)
u32 autoplay_turn_key(bool left);   // the Turn setting's turn buttons
static u32 autoplay_fight_keys(int tx,int tz,int heading,int approach,bool slam,u32 tick){
    const int want=int(std::lround(std::atan2(double(-tx),double(-tz))*4096.0/6.283185307179586))&0xfff;
    int gap=(want-heading)&0xfff;if(gap>2048)gap-=4096;
    const int mag=gap<0?-gap:gap;
    // Learn which key raises the heading from the heading's own motion after a turn key.
    // (Learning from the target gap thrashed against moving Reaverbots: the gap grows while
    // they walk, the sign flipped every update at 30 Hz, and the turn keys cancelled out.)
    if(g_autoplay.fight_last_left>=0){
        int dh=(heading-g_autoplay.fight_last_heading)&0xfff;if(dh>2048)dh-=4096;
        if(dh!=0)g_autoplay.turn_sign=((dh>0)==(g_autoplay.fight_last_left==1))?1:-1;
    }
    g_autoplay.fight_last_heading=heading;g_autoplay.fight_last_left=-1;
    u32 keys=0;
    // The Turn setting picks the turn buttons (L/R by default, D-pad when swapped).
    if(mag>64){
        const bool left=(gap>0)==(g_autoplay.turn_sign>0);
        keys|=autoplay_turn_key(left);g_autoplay.fight_last_left=left?1:0;
    }
    else if(tick%4u<2u)keys|=KEY_Y;  // fire on every non-slam frame window (aligned)
    const long d2=long(tx)*tx+long(tz)*tz;
    // approach < 0: strafe mode. Walk in to |approach| like approach > 0, but inside the band
    // slide sideways (profile-0 D-pad left/right; the D-pad turns when Turn is swapped, so
    // fall back to the backpedal there) in 48-update legs instead of backpedalling: the
    // trap-room backpedal pinned Mega Man in the (-4063,-4641) corner under the Reaverbots'
    // jumps (Azahar, c7ba071). CANDIDATE route behaviour, not a source constant.
    const bool strafe=approach<0&&!g_option_settings.turn_800c1b64;
    if(approach<0)approach=-approach;
    long lo=380,hi=-1;
    if(approach>0){hi=approach;lo=std::max(260,approach-200);}
    (void)slam;  // stepping inside the slam band hit the boss body (Azahar check)
    if(mag<=256){
        if(hi>0&&d2>hi*hi)keys|=KEY_DUP;
        else if(d2<lo*lo)keys|=strafe?((tick/48u)&1u?KEY_DLEFT:KEY_DRIGHT):KEY_DDOWN;
    }
    return keys;
}
static void load_diagnostic_autoplay() {
    FILE* file=std::fopen("sdmc:/3ds/Legends3DS/diagnostic_autoplay.txt","r");
    if(!file)return;
    char line[128];
    while(std::fgets(line,sizeof line,file)) {
        if(line[0]=='#')continue;
        unsigned frames=0,keys=0;int cx=0,cy=0;
        if(std::sscanf(line,"%u %x %d %d",&frames,&keys,&cx,&cy)>=2&&frames)
            g_autoplay.steps.push_back({frames,u32(keys),int16_t(cx),int16_t(cy)});
    }
    std::fclose(file);
    g_autoplay.active=!g_autoplay.steps.empty();
}
// Returns false once the script is exhausted.
static bool diagnostic_autoplay_frame(u32& down, u32& held, u32& up, circlePosition& cp) {
    while(g_autoplay.index<g_autoplay.steps.size()&&g_autoplay.used>=g_autoplay.steps[g_autoplay.index].frames) {
        ++g_autoplay.index;g_autoplay.used=0;
    }
    if(g_autoplay.index>=g_autoplay.steps.size())return false;
    const auto& step=g_autoplay.steps[g_autoplay.index];
    ++g_autoplay.used;
    held=step.keys;cp.dx=step.cx;cp.dy=step.cy;
    // Steering steps are resolved by the caller; their circle fields are a goal.
    if(held>=kAutoplayArmor){held=0;cp={};}   // the lowest special mask
    down=held&~g_autoplay.previous;up=g_autoplay.previous&~held;g_autoplay.previous=held;
    return true;
}

void load_diagnostic_spawn(const l3::RuntimeMap& map, const l3::St00RenderSource& render,
                           size_t& area, l3::RuntimeVec3i& spawn, uint16_t& yaw) {
    if (!use_uv_renderer() || !g_sidecars_bound) return;
    FILE* file=std::fopen("sdmc:/3ds/Legends3DS/diagnostic_spawn_01414.txt","r");
    if (!file) return;
    unsigned long ai=0, heading=0;long x=0,y=0,z=0;char extra=0;
    const int fields=std::fscanf(file,"%lu %ld %ld %ld %lu %c",&ai,&x,&y,&z,&heading,&extra);
    std::fclose(file);
    if (fields!=5 || ai>=map.areas.size() || heading>4095 ||
        x<-32768 || x>32767 || y<-32768 || y>32767 || z<-32768 || z>32767 ||
        !l3::runtime_map_find_cell(map,ai,int32_t(x),int32_t(z)) ||
        validate_area_vertex_budget(map,render,ai)==0) {
        boot_log(MML_BOOT_DATA,"diagnostic spawn rejected; default retained");return;
    }
    area=ai;spawn={int32_t(x),int32_t(y),int32_t(z)};yaw=uint16_t(heading);
    boot_log(MML_BOOT_DATA,"explicit diagnostic spawn accepted; retail area/entry CANDIDATE");
}

uint32_t player_material_word(const l3::PosedPlayerVisualPrimitive& p) {
    return (uint32_t(p.clut) << 16u) | uint32_t(p.tpage);
}

void draw_player_material_group(const std::vector<l3::PosedPlayerVisualPrimitive>& posed,
                                uint32_t material_word,
                                bool semi_transparent,
                                const GpuMaterial* material,
                                const l3::ReferenceTables& refs,
                                const l3::RuntimeSession& session) {
    const bool textured = player_textures_requested() && material && material->texture_ready;
    if (textured) C3D_TexBind(0, const_cast<C3D_Tex*>(&material->texture));
    configure_texenv_uv(textured);
    // RGB and STP have independent semantics. Opaque opcodes ignore the STP
    // flag while still discarding zero texels. Shared pages retain STP for the
    // other opcode group; blending modes for that group remain unverified.
    if (textured) {
        C3D_TexEnvScale(C3D_GetTexEnv(0), C3D_RGB, GPU_TEVSCALE_2);
        C3D_TexEnvScale(C3D_GetTexEnv(0), C3D_Alpha,
            semi_transparent ? GPU_TEVSCALE_1 : GPU_TEVSCALE_2);
    }
    configure_immediate_attributes_uv();
    const auto pos = session.player_position();
    (void)refs;
    const auto& work=session.compat_player().bytes;
    const uint16_t source_0116=uint16_t(work[0x116])|(uint16_t(work[0x117])<<8u);
    const auto actor_matrix=l3::build_player_actor_render_matrix(
        {float(pos.x),float(pos.y),float(pos.z)},session.player_yaw(),source_0116);

    bool open=false;
    for (const auto& p : posed) {
        if (player_material_word(p) != material_word ||
            l3::ps1_textured_semitransparency_enabled(p.primitive_code) != semi_transparent) continue;
        if(!open){++g_runtime_diag.draw_calls;C3D_ImmDrawBegin(GPU_TRIANGLES);open=true;}
        const auto& tri_order = l3::kPs1QuadTriangleIndices;
        const unsigned count = p.vertex_count == 3 ? 3u : 6u;
        for (unsigned oi=0; oi<count; ++oi) {
            const unsigned vi = p.vertex_count == 3 ? oi : tri_order[oi];
            const auto& q = p.position[vi];
            const auto world=l3::player_pose_transform_point(actor_matrix,q);
            const float u = (float(p.uv[vi][0]) + 0.5f) / 256.0f;
            const float v = 1.0f - (float(p.uv[vi][1]) + 0.5f) / 256.0f;
            send_immediate_uv(world.x,world.y,world.z,
                              textured ? l3::ps1_texture_color_input(p.primitive_code, p.r) : float(p.r)/255.0f,
                              textured ? l3::ps1_texture_color_input(p.primitive_code, p.g) : float(p.g)/255.0f,
                              textured ? l3::ps1_texture_color_input(p.primitive_code, p.b) : float(p.b)/255.0f,
                              u, v);
        }
    }
    if(open)C3D_ImmDrawEnd();
}

struct FrameSplit { u64 frames = 0, gpu_wait_us = 0, render_cpu = 0, update = 0, terrain = 0, models = 0, flush = 0,
    player = 0, actors = 0, e0 = 0, fx = 0, player_emit = 0; };
static FrameSplit g_frame_split;
bool psx_emit_player(const std::vector<l3::PlayerVisualPrimitive>& local_visuals, const l3::PlayerPoseMatrices& matrices,
                     const l3::RuntimeSession& session);
void draw_player_uv(const std::vector<l3::PlayerVisualPrimitive>& local_visuals,
                    const std::vector<uint32_t>& material_words,
                    std::vector<l3::PosedPlayerVisualPrimitive>& posed,
                    const l3::PbdMainSkeleton& skeleton,
                    const l3::PbdAnimationAction& fallback_action,
                    const l3::PbdAnimation& animation,
                    const l3::PbdMainBodyTrack& track,
                    const l3::ReferenceTables& refs,
                    const l3::RuntimeSession& session,
                    const std::array<uint16_t, l3::kPbdPackedAngleChannels>* overlay_frame = nullptr) {
    const std::array<uint16_t, l3::kPbdPackedAngleChannels>* frame = nullptr;
    if (retail_animation_requested()) frame = l3::pbd_main_body_track_frame(animation, track);
    const auto& channels = frame ? *frame : fallback_probe_frame(fallback_action, session);
    auto bank = l3::decode_pbd_main_pose_bank(channels);
    // 0x800325D4: +0x106 selects overlay parts (the Buster fire pose).
    const auto& pw = session.compat_player().bytes;
    const uint16_t selector = uint16_t(pw[0x106] | (pw[0x107] << 8));
    if (frame && overlay_frame && selector)
        bank = l3::source_merge_overlay_pose_800325d4(bank, l3::decode_pbd_main_pose_bank(*overlay_frame), selector);
    const auto matrices = l3::build_player_pose_matrices(skeleton, bank);
    // Through the GP0 translator when the frame has the face camera; it poses
    // and projects each shared vertex once, so the posed list is only needed
    // by the fallback draw.
    const u64 emit_start = svcGetSystemTick();
    const bool emitted = psx_emit_player(local_visuals, matrices, session);
    g_frame_split.player_emit += svcGetSystemTick() - emit_start;
    if (emitted) return;
    l3::pose_player_visuals_into(local_visuals, matrices, posed);

    for (uint32_t word : material_words) {
        // Two bounded opcode groups, no frame allocation and no empty draws.
        for (bool semi : {false, true}) {
            bool present = false;
            for (const auto& p : posed) {
                if (player_material_word(p) == word &&
                    l3::ps1_textured_semitransparency_enabled(p.primitive_code) == semi) {
                    present = true; break;
                }
            }
            if (present) draw_player_material_group(posed, word, semi,
                find_player_gpu_material(word), refs, session);
        }
    }
}

// The real imported class20 mesh uses the existing enhanced immediate path.
// Owner page/CLUT and original byte UVs are optionally bound. White unlit
// modulation is a diagnostic, not recovered original shade. Missing cache or
// CLUT retains the existing flat gray path;0143 never enters this function.
bool psx_emit_class20(const l3::ImportedActorInstance& actor, const l3::ImportedActorPoseMatrices& pose);
template<class Transform>
bool psx_emit_e0_mesh(const l3::SceneE0MeshResource& mesh, uint32_t modulation, const Transform& transform);
void draw_imported_actors_uv(const l3::ActorAreaRuntime& area) {
    configure_immediate_attributes_uv();
    for (const auto& actor : area.actors) {
        if (actor.source_released || actor.source_hidden || !actor.resource || !actor.pose) continue;
        auto pose=l3::build_imported_actor_pose_matrices(actor);
        // The boss's forearms are drawn by its class-60 arm objects (0x8011032C).
        if (actor.source_area3_boss) {
            l3::apply_class40_02_arm_draws(*actor.source_area3_boss, pose);
            static uint32_t arm_trace=0;
            if ((arm_trace++ % 120u) == 0u) {
                const auto& b = *actor.source_area3_boss;
                hardware_test_trace("# boss_arm_draw,part2=%u,part4=%u,scale0=%ld,flags0=%02x,flags1=%02x,source=8011032C",
                    unsigned(pose.draw_enabled[2]), unsigned(pose.draw_enabled[4]), (long)b.arms[0].scale_y_f8,
                    unsigned(b.arms[0].flags_0e), unsigned(b.arms[1].flags_0e));
            }
        }
        if (psx_emit_class20(actor, pose)) continue;   // through the GP0 OT
        bool open=false,textured=false;uint32_t active_word=0;
        for (size_t i=0;i<pose.part_count;++i) {
            if (!pose.draw_enabled[i]) continue;
            const auto& part=actor.resource->model.parts[i];
            if(part.triangles.empty()&&part.quads.empty())continue;
            const auto raw=actor.resource->bindings[i].material_word;
            const uint32_t word=(raw&0xffff0000u)|uint16_t(raw|0x20u);
            if(!open||word!=active_word){
                if(open)C3D_ImmDrawEnd();
                const GpuMaterial* material=nullptr;
                if(actor_textures_requested())for(const auto& m:g_actor_materials)
                    if(m.material_word==word&&m.texture_ready){material=&m;break;}
                textured=material!=nullptr;
                if(material)C3D_TexBind(0,const_cast<C3D_Tex*>(&material->texture));
                configure_texenv_uv(textured);
                ++g_runtime_diag.draw_calls;C3D_ImmDrawBegin(GPU_TRIANGLES);
                active_word=word;open=true;
            }
            const auto vertex=[&](uint8_t index,uint8_t u,uint8_t source_v) {
                const auto& v=part.vertices[index];
                const auto world=l3::player_pose_transform_point(pose.world[i],
                    {float(v.x),float(v.y),float(v.z)});
                const auto uv=l3::actor_render_uv(u,source_v);
                const float color=textured?1.f:128.f/255.f;
                send_immediate_uv(world.x,world.y,world.z,color,color,color,uv[0],uv[1]);
            };
            for (const auto& tri:part.triangles)for(size_t k=0;k<tri.index.size();++k)
                vertex(tri.index[k],tri.uv[k*2],tri.uv[k*2+1]);
            for (const auto& quad:part.quads)
                for (const auto index:l3::kPs1QuadTriangleIndices)
                    vertex(quad.index[index],quad.uv[index*2],quad.uv[index*2+1]);
        }
        if(open)C3D_ImmDrawEnd();
    }
}
// ST02 event 4's scene actors (slots 0..4) from the runtime's draw list:
// mesh parts through their float hierarchy matrices and the area actor
// material cache, like the imported actors above. Shading, GTE rounding and
// OT order are CANDIDATE (same gates as draw_imported_actors_uv).
bool psx_emit_posed_mesh(const l3::ActorMeshResource& mesh, const l3::ImportedActorPoseMatrices& pose, uint8_t source_class, uint16_t c15);
size_t draw_scene_actor_list_uv(const l3::RuntimeSession::St02ActorDraw* draws, size_t count, uint16_t& slots, bool tank_scene=false);
size_t draw_st02_event4_actors_uv(const l3::RuntimeSession& session, uint8_t& slots) {
    std::array<l3::RuntimeSession::St02ActorDraw,5> draws{};
    uint16_t s16=0;const size_t n=draw_scene_actor_list_uv(draws.data(),session.source_st02_event4_draws(draws),s16);
    slots=uint8_t(s16);return n;
}
// ST03's scene objects (generic NPCs) through the same path.
size_t draw_st03_objects_uv(const l3::RuntimeSession& session, uint16_t& slots) {
    l3::RuntimeSession::SceneDraws draws{};
    const size_t n=session.source_st03_object_draws(draws);
    const bool tank=session.stage()==5 && session.st05_key_live();
    static unsigned crew_logs=0;
    if(tank && crew_logs<3){
        static unsigned frames=0;
        if(++frames%300==1){
            ++crew_logs;const auto d=session.st05_crew_diag();
            size_t resident=0;
            for(size_t i=0;i<n;++i){const auto& m=*draws[i].mesh;if(m.bindings.empty())continue;const auto w=m.bindings.front().material_word;
                if(std::any_of(g_actor_materials.begin(),g_actor_materials.end(),[w](const GpuMaterial& g){return g.material_word==w&&g.texture_ready;}))++resident;}
            char line[200];std::snprintf(line,sizeof(line),"ST05_CREW riders=%u meshes=%u banks=%u poses=%u hop=%d key=%d key_drawn=%d bytes=%u draws=%u resident=%u",
                d.riders,d.rider_meshes,d.rider_banks,d.rider_poses,d.hop,d.key,d.key_drawn,unsigned(d.bytes),unsigned(n),unsigned(resident));
            boot_log(MMLBootStage(4),line);
        }
    }
    return draw_scene_actor_list_uv(draws.data(),n,slots,tank);
}
size_t draw_scene_actor_list_uv(const l3::RuntimeSession::St02ActorDraw* draws, size_t count, uint16_t& slots, bool tank_scene) {
    slots=0;
    if(!count)return 0;
    configure_immediate_attributes_uv();
    for(size_t d=0;d<count;++d){
        const auto& draw=draws[d];const auto& mesh=*draw.mesh;const auto& pose=draw.matrices;
        slots=uint16_t(slots|(1u<<draw.slot));
        // S10 crews share the player's GTE projection and terrain depth order.
        // Older packs omit these pages. The GP0 walker skips unresolved
        // packets, so retain the immediate fallback for those packs.
        if(tank_scene && !mesh.bindings.empty()){
            const auto word=mesh.bindings.front().material_word;
            const bool resident=std::any_of(g_actor_materials.begin(),g_actor_materials.end(),
                [word](const GpuMaterial& m){return m.material_word==word && m.texture_ready;});
            if(resident && psx_emit_posed_mesh(mesh,pose,0x20,0x4210))continue;
        }
        bool open=false,textured=false;uint32_t active_word=0;
        for(size_t i=0;i<pose.part_count&&i<mesh.model.parts.size();++i){
            if(!pose.draw_enabled[i])continue;
            const auto& part=mesh.model.parts[i];
            if(part.triangles.empty()&&part.quads.empty())continue;
            const auto raw=mesh.bindings[i].material_word;
            const uint32_t word=(raw&0xffff0000u)|uint16_t(raw|0x20u);
            if(!open||word!=active_word){
                if(open)C3D_ImmDrawEnd();
                const GpuMaterial* material=nullptr;
                if(actor_textures_requested())for(const auto& m:g_actor_materials)
                    if(m.material_word==word&&m.texture_ready){material=&m;break;}
                textured=material!=nullptr;
                if(material)C3D_TexBind(0,const_cast<C3D_Tex*>(&material->texture));
                configure_texenv_uv(textured);
                ++g_runtime_diag.draw_calls;C3D_ImmDrawBegin(GPU_TRIANGLES);
                active_word=word;open=true;
            }
            const auto vertex=[&](uint8_t index,uint8_t u,uint8_t source_v){
                const auto& v=part.vertices[index];
                const auto world=l3::player_pose_transform_point(pose.world[i],{float(v.x),float(v.y),float(v.z)});
                const auto uv=l3::actor_render_uv(u,source_v);
                const float color=textured?1.f:128.f/255.f;
                send_immediate_uv(world.x,world.y,world.z,color,color,color,uv[0],uv[1]);
            };
            for(const auto& tri:part.triangles)for(size_t k=0;k<tri.index.size();++k)
                vertex(tri.index[k],tri.uv[k*2],tri.uv[k*2+1]);
            for(const auto& quad:part.quads)for(const auto index:l3::kPs1QuadTriangleIndices)
                vertex(quad.index[index],quad.uv[index*2],quad.uv[index*2+1]);
        }
        if(open)C3D_ImmDrawEnd();
    }
    return count;
}
// Real retained E0 meshes, not stand-in actors or the class20 pose hierarchy.
// This diagnostic renderer deliberately leaves texture/CLUT, source camera
// depth and GTE shade unacknowledged. ABR/STP are gated below; original
// ordering and PICA quantization are still not accepted as PS1 parity.
// One E0 mesh through the scene E0 material plan: +0x40 is the flat 2C/2E
// packet's modulation (ABE 0x02000000), the mesh word its TPAGE/CLUT. Returns
// false when the plan holds the draw (semi-transparent without STP/NEAREST).
template<class Transform>
bool draw_e0_mesh_planned(const l3::SceneE0MeshResource& mesh,const std::vector<GpuMaterial>& materials,
    bool textures,uint32_t modulation,const Transform& transform,size_t& submitted_passes,bool& semi) {
    if(psx_emit_e0_mesh(mesh,modulation,transform)){semi=(modulation&0x02000000u)!=0;++submitted_passes;return true;}
    const GpuMaterial* material=nullptr;
    if(textures)for(const auto& m:materials)
        if(m.material_word==mesh.material_word&&m.texture_ready){material=&m;break;}
    const auto plan=l3::plan_scene_e0_material(modulation,mesh.material_word,
        alpha_requested(),material!=nullptr,material!=nullptr);
    if(plan.status!=l3::SceneE0MaterialPlanStatus::Ready)return false;
    semi=plan.semi_transparent;
    if(material)C3D_TexBind(0,const_cast<C3D_Tex*>(&material->texture));
    configure_texenv_uv(material!=nullptr);
    if(material){C3D_TexEnvScale(C3D_GetTexEnv(0),C3D_RGB,GPU_TEVSCALE_2);
        C3D_TexEnvScale(C3D_GetTexEnv(0),C3D_Alpha,GPU_TEVSCALE_2);}
    const float scale=material?256.f:255.f;
    const float r=float(modulation&255u)/scale;
    const float g=float((modulation>>8)&255u)/scale;
    const float b=float((modulation>>16)&255u)/scale;
    const auto vertex=[&](uint8_t index,uint8_t u,uint8_t source_v) {
        const auto p=transform(mesh.part.vertices[index]);
        const auto uv=l3::actor_render_uv(u,source_v);
        send_immediate_uv(p[0],p[1],p[2],r,g,b,uv[0],uv[1]);
    };
    for(size_t pass_index=0;pass_index<plan.pass_count;++pass_index){
        const auto& pass=plan.passes[pass_index];
        if(material)C3D_TexEnvScale(C3D_GetTexEnv(0),C3D_Alpha,
            pass.alpha_tev_scale==1?GPU_TEVSCALE_1:GPU_TEVSCALE_2);
        switch(pass.texels){
        case l3::SceneE0TexelPass::OpaqueOnly:C3D_AlphaTest(true,GPU_GREATER,128);break;
        case l3::SceneE0TexelPass::StpOnly:C3D_AlphaTest(true,GPU_EQUAL,128);break;
        default:if(material||alpha_requested())C3D_AlphaTest(true,GPU_GREATER,0);break;
        }
        // Source ABR fractions are mapped to the nearest representable
        // PICA constant. RGB5 truncation and original OT ordering remain
        // separate CANDIDATE raster boundaries, not 1:1 acceptance.
        const bool quarter=pass.source==l3::SceneE0BlendFactor::Quarter;
        C3D_BlendingColor(quarter?0x40404040u:0x80808080u);
        const auto factor=[](l3::SceneE0BlendFactor value)->GPU_BLENDFACTOR {
            switch(value){case l3::SceneE0BlendFactor::Zero:return GPU_ZERO;
            case l3::SceneE0BlendFactor::One:return GPU_ONE;
            default:return GPU_CONSTANT_ALPHA;}
        };
        C3D_AlphaBlend(pass.equation==l3::SceneE0BlendEquation::DestinationMinusSource?
            GPU_BLEND_REVERSE_SUBTRACT:GPU_BLEND_ADD,GPU_BLEND_ADD,
            factor(pass.source),factor(pass.destination),GPU_ONE,GPU_ZERO);
        const bool stp=pass.texels==l3::SceneE0TexelPass::StpOnly;
        C3D_DepthTest(true,GPU_GEQUAL,stp?GPU_WRITE_COLOR:GPU_WRITE_ALL);
        ++submitted_passes;++g_runtime_diag.draw_calls;C3D_ImmDrawBegin(GPU_TRIANGLES);
        for(const auto& tri:mesh.part.triangles)for(size_t k=0;k<3;++k)
            vertex(tri.index[k],tri.uv[k*2],tri.uv[k*2+1]);
        for(const auto& quad:mesh.part.quads)for(auto k:l3::kPs1QuadTriangleIndices)
            vertex(quad.index[k],quad.uv[k*2],quad.uv[k*2+1]);
        C3D_ImmDrawEnd();
    }
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
    C3D_BlendingColor(0);C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    C3D_AlphaTest(alpha_requested(),GPU_GREATER,0);
    return true;
}
// ST00 E0/08 targets/doors and E0/05 boxes use the per-area actor material
// cache (their mesh words are cooked into actor_area_NN.l3mc). Variant 0 is
// the first (E0,8) row, 1 the second (CANDIDATE).
struct E0ObjectDrawStats { size_t drawn=0,textured_words=0,held=0,passes=0; };
static const l3::EbdDirectory* g_e0_object_mesh_owner=nullptr;
static std::vector<l3::SceneE0MeshResource> g_e008_meshes;
static std::optional<l3::SceneE0MeshResource> g_e005_mesh;
static void bind_e0_object_meshes(const l3::EbdDirectory& ebd){
    if(g_e0_object_mesh_owner==&ebd)return;
    g_e008_meshes.clear();g_e005_mesh.reset();g_e0_object_mesh_owner=&ebd;
    for(const auto row:l3::find_ebd_entries(ebd,0xE0,8)){
        try{g_e008_meshes.push_back(l3::decode_scene_e0_mesh(ebd,row,l3::SceneE0MeshTier::Near));}
        catch(const std::exception& e){boot_log(MML_BOOT_DATA,e.what());}
    }
    for(const auto row:l3::find_ebd_entries(ebd,0xE0,5)){
        try{g_e005_mesh=l3::decode_scene_e0_mesh(ebd,row,l3::SceneE0MeshTier::Near);break;}
        catch(const std::exception& e){boot_log(MML_BOOT_DATA,e.what());}
    }
}
static bool e0_object_textured(const l3::SceneE0MeshResource& mesh){
    if(!actor_textures_requested())return false;
    for(const auto& m:g_actor_materials)if(m.material_word==mesh.material_word&&m.texture_ready)return true;
    return false;
}
E0ObjectDrawStats draw_source_e0_objects_uv(const l3::RuntimeSession& session) {
    E0ObjectDrawStats stats;
    if(!use_uv_renderer()||(session.e008_objects().empty()&&session.e005_boxes().empty()))return stats;
    bind_e0_object_meshes(session.active_area().ebd);
    configure_immediate_attributes_uv();
    bool semi=false;
    if(!g_e008_meshes.empty())for(const auto& o:session.e008_objects()){
        if(o.released||(o.target&&o.state>3))continue;
        const auto& mesh=g_e008_meshes[o.target?0:std::min<size_t>(1,g_e008_meshes.size()-1)];
        const float a=float(o.heading_30&0xfff)*6.2831853f/4096.f,cs=std::cos(a),sn=std::sin(a);
        const auto transform=[&](const auto& p)->std::array<float,3>{
            return {{float(o.position[0])+cs*float(p.x)+sn*float(p.z),float(o.position[1])+float(p.y),
                     float(o.position[2])-sn*float(p.x)+cs*float(p.z)}};
        };
        if(draw_e0_mesh_planned(mesh,g_actor_materials,actor_textures_requested(),o.color_40,transform,stats.passes,semi)){
            ++stats.drawn;stats.textured_words+=e0_object_textured(mesh);
        } else ++stats.held;
    }
    if(g_e005_mesh)for(const auto& box:session.e005_boxes()){
        const auto& o=box.object;
        if(o.released)continue;
        // +0x18 is identity scaled by the fade's ScaleMatrix (0x8007ADE8).
        const float k=float(o.matrix_scale_18)/4096.f;
        const auto transform=[&](const auto& p)->std::array<float,3>{
            return {{float(o.position[0])+k*float(p.x),float(o.position[1])+k*float(p.y),float(o.position[2])+k*float(p.z)}};
        };
        if(draw_e0_mesh_planned(*g_e005_mesh,g_actor_materials,actor_textures_requested(),o.color_40,transform,stats.passes,semi)){
            ++stats.drawn;stats.textured_words+=e0_object_textured(*g_e005_mesh);
        } else ++stats.held;
    }
    return stats;
}
// Class-0x80 effects from the shared pool (0x800A3B40):
//  - subtype 0x80 (burst): renderer kind 1 (0x8002A160) draws the +0x14 mesh
//    with the +0x18 matrix at +0x38, modulated by +0x40 (ABE 0x02000000).
//    Meshes come from the class 0x80 EBD rows; Near tier only (CANDIDATE).
//  - subtype 0x83 (puff): renderer kind 0 (0x80029C18) draws a camera-facing
//    32x32 sprite, half size +0x24, UV +0x22, word +0x14, packet +0x18.
//    Screen-right follows the frontend mirror (CANDIDATE orientation).
static C3D_Mtx g_frame_view{};
static C3D_Mtx g_frame_projection{};
static bool g_frame_view_mirrored=true;
// Draw passes after the player (0x80027678): 0x80029A38 walks the Buster pool
// (0x800BFB20, 16 x 0x10C) and the class-0x60 pool (0x8009CF88, 32 x 0x10C)
// with the record at +0x88; 0x80029B10 walks the effect pool (0x800A3B40,
// 64 x 0x48) with the record at +0x14. A slot with +0 & +6 & 2 calls
// 0x800898D0[+0 & 0x1C](record, flags = (int8)+0):
//   0x00/0x08 -> 0x80029C18 camera-facing 32x32 sprite (bit 3: no depth cue,
//                bit 5: rotation by record +0x12 & 63 over the 64-step tables);
//   0x04/0x0C -> 0x8002A160 mesh (record +0 resident mesh, +4 matrix,
//                +0x24 position, +0x2C modulation);
//   0x10/0x14/0x18 -> 0x8002AB70/0x8002B2C8/0x8002BD48 (not ported, counted);
//   0x1C -> overlay 0x800F5600 (not ported, counted).
// Sprite record: +0 TPAGE, +2 CLUT, +4 colour word, +8 centre, +0xE uv,
// +0x10 half size, +0x12 angle. Screen-right follows the frontend mirror
// (CANDIDATE orientation); the 0x1F800006*4 / 192 depth cut is not modelled.
struct EffectMesh { uint32_t token=0; bool ok=false; l3::SceneE0MeshResource mesh; };
static std::vector<EffectMesh> g_effect_meshes;   // per-area cache, misses included
static const l3::EbdDirectory* g_effect_mesh_owner=nullptr;
static size_t g_effect_mesh_area=SIZE_MAX;
static const l3::SceneE0MeshResource* effect_mesh_for_token(const l3::EbdDirectory& ebd,size_t area,uint32_t token){
    if(g_effect_mesh_owner!=&ebd||g_effect_mesh_area!=area){g_effect_meshes.clear();g_effect_mesh_owner=&ebd;g_effect_mesh_area=area;}
    for(const auto& m:g_effect_meshes)if(m.token==token)return m.ok?&m.mesh:nullptr;
    EffectMesh e;e.token=token;
    for(size_t row=0;row<ebd.entries.size()&&!e.ok;++row){
        const auto& r=ebd.entries[row];
        if(r.resource_offset[0]==UINT32_MAX||ebd.load_base+r.resource_offset[0]!=token)continue;
        try{e.mesh=l3::decode_scene_e0_mesh(ebd,row,l3::SceneE0MeshTier::Near);e.ok=true;}
        catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
    }
    g_effect_meshes.push_back(std::move(e));
    return g_effect_meshes.back().ok?&g_effect_meshes.back().mesh:nullptr;
}
struct DrawPassStats { size_t sprites=0,meshes=0,held=0,passes=0;std::array<uint16_t,8> unported{}; uint64_t drawn_slots=0; };
template<class Work>
void draw_pass_record_uv(const Work& w,size_t slot,size_t rec,const l3::EbdDirectory& ebd,size_t area,
    const l3::ReferenceTables& refs,DrawPassStats& stats){
    if(!(int8_t(w[0])&w[6]&2))return;
    const auto u16=[&](size_t o){return uint16_t(w[rec+o]|(w[rec+o+1]<<8));};
    const auto u32=[&](size_t o){return uint32_t(u16(o))|(uint32_t(u16(o+2))<<16);};
    const auto s16=[&](size_t o){return int16_t(u16(o));};
    const uint8_t kind=w[0]&0x1cu;
    bool semi=false;
    if(kind==0x00u||kind==0x08u){
        static l3::SceneE0MeshResource sprite;
        if(sprite.part.vertices.empty()){
            sprite.part.vertices={{-1,-1,0,0},{1,-1,0,0},{-1,1,0,0},{1,1,0,0}};
            sprite.part.quads.resize(1);sprite.part.quads[0].index={{0,1,2,3}};
        }
        const uint32_t material=uint32_t(u16(0))|(uint32_t(u16(2))<<16);
        if(!material){++stats.held;return;}
        sprite.material_word=material;
        auto& quad=sprite.part.quads[0];const uint8_t u=w[rec+0xe],v=w[rec+0xf];
        quad.uv={{u,v,uint8_t(u+31),v,u,uint8_t(v+31),uint8_t(u+31),uint8_t(v+31)}};
        const float sign=g_frame_view_mirrored?-1.f:1.f;
        const std::array<float,3> right{{sign*g_frame_view.r[0].x,-sign*g_frame_view.r[0].y,sign*g_frame_view.r[0].z}};
        const std::array<float,3> down{{-g_frame_view.r[1].x,g_frame_view.r[1].y,-g_frame_view.r[1].z}};
        const float h=float(u16(0x10));
        float c=1.f,s=0.f;
        if(w[0]&0x20u){
            const int32_t angle=int32_t(u16(0x12)&63u)*64;
            c=float(l3::reference_rcos_8007a12c(refs,angle))/4096.f;
            s=float(l3::reference_rsin_8007a060(refs,angle))/4096.f;
        }
        const std::array<float,3> centre{{float(s16(8)),float(s16(10)),float(s16(12))}};
        const auto transform=[&](const auto& p)->std::array<float,3>{
            const float x=float(p.x)*c-float(p.y)*s,y=float(p.x)*s+float(p.y)*c;
            std::array<float,3> out{};
            for(size_t i=0;i<3;++i)out[i]=centre[i]+h*(x*right[i]+y*down[i]);
            return out;
        };
        if(draw_e0_mesh_planned(sprite,g_actor_materials,actor_textures_requested(),u32(4),transform,stats.passes,semi)){
            ++stats.sprites;if(slot<64)stats.drawn_slots|=1ull<<slot;}
        else ++stats.held;
    } else if(kind==0x04u||kind==0x0cu){
        const uint32_t token=u32(0);
        const auto* mesh=token?effect_mesh_for_token(ebd,area,token):nullptr;
        if(!mesh){++stats.held;return;}
        std::array<int16_t,9> m{};for(size_t i=0;i<9;++i)m[i]=s16(4+2*i);
        const std::array<int16_t,3> q{{s16(0x24),s16(0x26),s16(0x28)}};
        const auto transform=[&](const auto& p)->std::array<float,3>{
            return {{float(q[0])+(float(m[0])*p.x+float(m[1])*p.y+float(m[2])*p.z)/4096.f,
                     float(q[1])+(float(m[3])*p.x+float(m[4])*p.y+float(m[5])*p.z)/4096.f,
                     float(q[2])+(float(m[6])*p.x+float(m[7])*p.y+float(m[8])*p.z)/4096.f}};
        };
        if(draw_e0_mesh_planned(*mesh,g_actor_materials,actor_textures_requested(),u32(0x2c)&0x02ffffffu,
            transform,stats.passes,semi)){++stats.meshes;if(slot<64)stats.drawn_slots|=1ull<<slot;}
        else ++stats.held;
    } else ++stats.unported[kind>>2];
}
struct DrawPassFrame { DrawPassStats buster,class60,effect; };
DrawPassFrame draw_source_draw_passes_uv(const l3::ChildRuntime& children,const l3::EbdDirectory& ebd,size_t area,
    const l3::ReferenceTables& refs){
    DrawPassFrame f;
    if(!use_uv_renderer())return f;
    configure_immediate_attributes_uv();
    const auto& busters=children.buster_pool();
    for(size_t slot=0;slot<l3::source_buster_capacity;++slot)
        if(busters.allocated_800989f0&(0x80000000u>>slot))
            draw_pass_record_uv(busters.slots[slot],slot,0x88,ebd,area,refs,f.buster);
    const auto& c60=children.pool();
    for(size_t slot=0;slot<l3::class60_pool_capacity;++slot)
        if(c60.allocated_bitmap&(0x80000000u>>slot))
            draw_pass_record_uv(c60.slots[slot],slot,0x88,ebd,area,refs,f.class60);
    const auto& fx=children.effect_pool();
    for(size_t slot=0;slot<l3::source_effect_capacity;++slot)
        if(fx.allocated_80098838[slot/32]&(0x80000000u>>(slot%32)))
            draw_pass_record_uv(fx.slots[slot],slot,0x14,ebd,area,refs,f.effect);
    return f;
}
// The scene view of the current frame (0x8001E550), when bound.
static std::optional<l3::SourceSceneViewFrame> g_scene_view_frame;
// InitGeom + 0x80011F48 (OFX/OFY 160/120, H 384): the projection stage scene
// cameras use (stages never bind the ST00 phase-6 copy).
static std::optional<l3::SourceProjectionControls> g_boot_projection;
static bool g_stage_scene_camera = false;
size_t draw_source_scene_e0_uv(const l3::RuntimeSession& session,const l3::SceneE0Resources& resources) {
    if(!use_uv_renderer()||!resources.resident_in(session.active_area().ebd))return 0;
    configure_immediate_attributes_uv();configure_texenv_uv(false);
    const auto& pool=session.source_event_phase5_context().pool_e0;
    size_t instances=0,semi_instances=0,held_materials=0,submitted_passes=0;
    for(size_t slot=0;slot<pool.slots.size();++slot) {
        // 0x8002A160: depth of +0x38 under 0x1F800008/0x1F800030, far cull
        // against 0x1F800006, then Near/Middle/Far at 701/1801. Without a
        // bound scene view (gameplay camera) the Near mesh is drawn.
        auto tier=l3::SceneE0MeshTier::Near;
        const auto& w=pool.slots[slot];
        if(g_scene_view_frame&&w.known[56]&&w.known[57]&&w.known[58]&&w.known[59]&&w.known[60]&&w.known[61]){
            const auto half=[&](size_t at){return int16_t(uint16_t(w.raw[at]|(w.raw[at+1]<<8)));};
            const auto depth=l3::source_scene_e0_depth_8002a160(*g_scene_view_frame,{{half(56),half(58),half(60)}});
            const auto far=session.source_event_phase6_context().half_1f800006;
            if(far&&depth>int32_t(*far)){
                if(session.frame_counter()%60u==0u)hardware_test_trace("# source_scene_E0_slot,frame=%lu,slot=%lu,far_culled=1,depth=%ld,far=%u",
                    (unsigned long)session.frame_counter(),(unsigned long)slot,(long)depth,unsigned(*far));
                continue;}
            tier=l3::scene_e0_tier_for_source_depth(depth);
        }
        const auto draw=l3::scene_e0_draw_view(w,resources,session.active_area().ebd,tier);
        if(session.frame_counter()%60u==0u&&w.known[3]&&w.known[9]&&w.known[10])
            hardware_test_trace("# source_scene_E0_slot,frame=%lu,slot=%lu,variant=%u,state=%u,sub=%u,flags0=%02x,flags6=%02x,tier=%u,draw_status=%u,view=%u",
                (unsigned long)session.frame_counter(),(unsigned long)slot,unsigned(w.raw[3]),unsigned(w.raw[9]),unsigned(w.raw[10]),
                unsigned(w.raw[0]),unsigned(w.raw[6]),unsigned(tier),unsigned(draw.status),unsigned(g_scene_view_frame.has_value()));
        if(draw.status!=l3::SceneE0Status::Ready)continue;
        const auto& v=draw.view;
        if(v.mesh->part.triangles.empty()&&v.mesh->part.quads.empty())continue;
        const auto transform=[&](const auto& p)->std::array<float,3>{
            return {{float(v.position[0])+(float(v.rotation[0])*p.x+float(v.rotation[1])*p.y+float(v.rotation[2])*p.z)/4096.f,
                     float(v.position[1])+(float(v.rotation[3])*p.x+float(v.rotation[4])*p.y+float(v.rotation[5])*p.z)/4096.f,
                     float(v.position[2])+(float(v.rotation[6])*p.x+float(v.rotation[7])*p.y+float(v.rotation[8])*p.z)/4096.f}};
        };
        bool semi=false;
        if(!draw_e0_mesh_planned(*v.mesh,g_scene_materials,g_source_scene_textures,v.modulation_word,
            transform,submitted_passes,semi)){++held_materials;continue;}
        ++instances;if(semi)++semi_instances;
    }
    if(session.frame_counter()%60u==0u)
        hardware_test_trace("# source_E0_material,frame=%lu,instances=%lu,semi_instances=%lu,passes=%lu,held=%lu,alpha_gate=%u,STP_POLICY=REQUIRE_RETAINED_NEAREST,blend_quantization=CANDIDATE,OT_order=UNKNOWN",
            (unsigned long)session.frame_counter(),(unsigned long)instances,(unsigned long)semi_instances,
            (unsigned long)submitted_passes,(unsigned long)held_materials,unsigned(alpha_requested()));
    return instances;
}

bool psx_emit_class40(const l3::SourceEventPhase5Bytes<1444>& work, const l3::ActorMeshResource& mesh,
                      const l3::SourceSceneActor40IntegerPose& pose,const l3::SourceSceneActor40Matrices& world);
size_t draw_source_scene_actor40_uv(const l3::RuntimeSession& session,const l3::SourceSceneActor40Resources& resource,const l3::ReferenceTables& refs) {
    const auto& work=session.source_event_phase5_context().pool40.slots[0];
    const auto* selected=l3::select_source_scene_actor40_pose(work,resource);
    const auto* mesh=l3::select_source_scene_actor40_mesh(work,resource);
    if(!selected||!mesh)return 0;
    const auto integer_pose=l3::produce_source_scene_actor40_integer_pose_8003346c(work,resource,
        &refs,session.source_event_phase6_context().byte_1f800074,*selected);
    if(integer_pose.status!=l3::SourceSceneActor40PoseStatus::SourceBackedPartial)return 0;
    const auto pose=l3::present_source_scene_actor40_integer_pose(integer_pose);
    if(psx_emit_class40(work,*mesh,integer_pose,pose))return pose.part_count;
    configure_immediate_attributes_uv();configure_texenv_uv(false);size_t drawn=0;
    for(size_t i=0;i<pose.part_count;++i){if(!pose.draw_enabled[i])continue;
        const auto& part=mesh->model.parts[i];
        if(part.triangles.empty()&&part.quads.empty())continue;
        const GpuMaterial* material=nullptr;
        if(g_source_scene_textures)for(const auto& m:g_scene_actor40_materials)
            if(m.material_word==mesh->bindings[i].material_word&&m.texture_ready){material=&m;break;}
        if(material)C3D_TexBind(0,const_cast<C3D_Tex*>(&material->texture));
        configure_texenv_uv(material!=nullptr);
        if(material){C3D_TexEnvScale(C3D_GetTexEnv(0),C3D_RGB,GPU_TEVSCALE_2);
            C3D_TexEnvScale(C3D_GetTexEnv(0),C3D_Alpha,GPU_TEVSCALE_2);}
        // Neutral0x80 diagnostic; source shade350 and GTE lighting remain UNKNOWN.
        const float color=128.f/(material?256.f:255.f);
        const auto vertex=[&](uint8_t index,uint8_t u,uint8_t v){const auto& p=part.vertices[index];
            const auto point=l3::player_pose_transform_point(pose.world[i],{float(p.x),float(p.y),float(p.z)});
            const auto uv=l3::actor_render_uv(u,v);send_immediate_uv(point.x,point.y,point.z,color,color,color,uv[0],uv[1]);};
        ++drawn;++g_runtime_diag.draw_calls;C3D_ImmDrawBegin(GPU_TRIANGLES);
        for(const auto& tri:part.triangles)for(size_t j=0;j<3;++j)vertex(tri.index[j],tri.uv[j*2],tri.uv[j*2+1]);
        for(const auto& quad:part.quads)for(auto j:l3::kPs1QuadTriangleIndices)vertex(quad.index[j],quad.uv[j*2],quad.uv[j*2+1]);
        C3D_ImmDrawEnd();
    }
    return drawn;
}

struct ActorSourceMetadata {
    std::optional<l3::ActorDetectionProfiles> detection;
    std::optional<l3::SourceNormalizationLookup> normalization;
    std::optional<l3::RetailPlayerBounds> bounds;
    std::optional<l3::SourceCombatProfiles> combat;
    std::optional<l3::Class60_06Profile> child6;
    std::optional<l3::SourceEventPollProfile> event_poll;
    std::optional<l3::SourceEventPhase2Package> event_phase2;
    std::optional<l3::SourceEventCommandPackage> event_command;
    std::optional<l3::SourceFadeStartupProfile> fade_startup;
    std::optional<l3::SourceEventPhase5Profile> event_phase5;
    std::optional<l3::SourceEventPhase6Profile> event_phase6;
    std::optional<l3::SourceEffectDispatchProfile> effect_dispatch;
    std::optional<l3::SourcePropLiftProfile> prop_lift;
    std::optional<l3::SourceSceneViewProfile> scene_view;
    std::optional<l3::SourceReactionProfile> reaction;
    std::optional<l3::SourceHitProxyRules> hit_proxy_rules;
    std::optional<l3::SourceRngProfile> rng;
    std::optional<l3::SourcePlayerTargetProfile> target;
};
ActorSourceMetadata load_actor_source_metadata() {
    ActorSourceMetadata out;
    if(!g_sidecars_bound)return out;
    const auto load=[&](const char* name,size_t limit,const auto& decode){
        const auto path=data_path(name);
        if(FILE* present=std::fopen(path.c_str(),"rb")){
            std::fclose(present);
            try {decode(read_binary(path,limit));boot_log(MML_BOOT_DATA,name);}
            catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
        }else boot_log(MML_BOOT_DATA,"optional actor metadata absent; dependent behavior held");
    };
    load("actor_detection.l3dp",32+256*4,[&](const auto& bytes){
        out.detection=l3::load_l3actor_detection_profiles(bytes.data(),bytes.size());});
    load("actor_normalization.l3nr",l3::kSourceNormalizationPackageBytes,[&](const auto& bytes){
        out.normalization=l3::load_l3normalization_lookup(bytes.data(),bytes.size());});
    load("actor_detection_bounds.l3db",44,[&](const auto& bytes){
        out.bounds=l3::load_actor_detection_segment_bounds(bytes);});
    load("actor_combat.l3cb",32+l3::kSourceCombatProfileCapacity*l3::kSourceCombatProfileV5EntryBytes,
        [&](const auto& bytes){out.combat=l3::load_l3source_combat_profiles(bytes.data(),bytes.size());});
    load("class60_06.l3c6",112,[&](const auto& bytes){out.child6=l3::load_source_profile_class60_06(bytes.data(),bytes.size());});
    load("source_event.l3ep",64+256*4,[&](const auto& bytes){out.event_poll=l3::load_source_event_poll_profile(bytes);});
    load("source_event_command.l3ec",l3::kSourceEventCommandPackageBytes,
        [&](const auto& bytes){out.event_command=l3::load_source_event_command_package(bytes);});
    load("source_fade.l3fd",4096,[&](const auto& bytes){out.fade_startup=l3::load_source_fade_startup_profile(bytes);});
    load("source_event_phase5.l3p5",1024,[&](const auto& bytes){out.event_phase5=l3::load_source_event_phase5_profile(bytes);});
    load("source_event_phase6.l3p6",2048,[&](const auto& bytes){out.event_phase6=l3::load_source_event_phase6_profile(bytes);});
    load("source_effect_dispatch.l3f2",l3::kSourceEffectDispatchPackageBytes,
        [&](const auto& bytes){out.effect_dispatch=l3::load_source_effect_dispatch_profile(bytes);});
    load("source_prop_lift.l3pl",l3::kSourcePropLiftProfileBytes,
        [&](const auto& bytes){out.prop_lift=l3::load_source_prop_lift_profile(bytes);});
    load("player/target.l3tg",48,[&](const auto& bytes){l3::SourcePlayerTargetProfile profile;
        if(!l3::decode_source_player_target_profile(bytes,profile))throw std::runtime_error("L3TG rejected");
        out.target=profile;});
    load("source_scene_view.l3sv",l3::kSourceSceneViewProfileBytes,[&](const auto& bytes){out.scene_view=l3::load_source_scene_view_profile(bytes);});
    load("actor_reactions.l3r7",100,[&](const auto& bytes){out.reaction=l3::load_source_reaction_profile(bytes.data(),bytes.size());});
    load("source_event_phase2.l3eq",l3::kSourceEventPhase2PackageBytes,
        [&](const auto& bytes){out.event_phase2=l3::load_source_event_phase2_package(bytes);});
    load("hit_proxy_rules.l3pr",36,[&](const auto& bytes){l3::SourceHitProxyRules rules;
        if(!l3::decode_source_hit_proxy_rules(bytes,rules))throw std::runtime_error("invalid hit proxy rules");
        out.hit_proxy_rules=rules;});
    load("source_rng.l3rg",l3::kSourceRngProfileBytes,[&](const auto& bytes){l3::SourceRngProfile profile;
        if(l3::load_l3source_rng_profile(bytes.data(),bytes.size(),profile)!=l3::SourceRngStatus::Ready)
            throw std::runtime_error("invalid observed RNG profile");
        out.rng=profile;});
    return out;
}
l3::ActorAreaRuntime load_area_actors(const l3::TutorialRuntimeArea& area,
                                    const l3::RuntimeMap& map, size_t area_index,
                                    const ActorSourceMetadata& metadata,
                                    std::optional<uint8_t> selector) {
    auto actors=l3::spawn_imported_actors(area.stage,area.ebd);
    const auto area3_boss=l3::append_source_area3_boss_801076e8(
        actors,area.stage,area.ebd,area.area_index);
    if(area3_boss.status!=l3::SourceArea3BossStatus::NoEventOwner)
        hardware_test_trace("# source_area3_boss_load,status=%u,actor=%lu,event=3,class=40,subtype=02,callback=801076E8,initializer=801078B8,behavior=SOURCE_BACKED_PARTIAL",
            unsigned(area3_boss.status),(unsigned long)area3_boss.actor_index);
    for (auto& actor:actors.actors) {
        try {
            if (!actor.pose) l3::bind_imported_actor_pose(actor,area.ebd,0,0,false);
            const auto floor=l3::sample_imported_actor_floor(actor,map,area_index);
            if (floor.floor_y) l3::bind_imported_actor_floor(actor,*floor.floor_y);
            if(metadata.combat)(void)l3::bind_imported_actor_combat_profile(actor,*metadata.combat,selector);
            if(metadata.combat)(void)l3::bind_imported_actor_reaverbot19_record(actor,*metadata.combat,selector);
            if(metadata.combat)(void)l3::bind_source_area3_boss_record(actor,*metadata.combat,selector);
        } catch (const std::exception& error) {boot_log(MML_BOOT_DATA,error.what());}
    }
    prepare_actor_animation_banks(actors,area.ebd);
    if(g_source_actor_proxy)for(auto& actor:actors.actors)
        (void)l3::initialize_imported_actor_fresh_pose_proxy_subset(actor);
    return actors;
}
l3::ActorAreaRuntime load_active_actors(const l3::RuntimeSession& session,
                                      const ActorSourceMetadata& metadata) {
    const auto& area=session.active_area();
    auto records=area.flow.objects;
    const auto& scripted=session.conditional_spawn_objects().records;
    records.records.insert(records.records.end(),scripted.begin(),scripted.end());
    // Rebuild only when a source gate changes its group. Shared class pools are
    // bounded across static and conditional records, not separately per list.
    auto stage=l3::build_fresh_stage_runtime_area(records,area.ebd);
    auto actors=l3::spawn_imported_actors(stage,area.ebd);
    const auto area3_boss=l3::append_source_area3_boss_801076e8(
        actors,stage,area.ebd,area.area_index);
    if(area3_boss.status!=l3::SourceArea3BossStatus::NoEventOwner)
        hardware_test_trace("# source_area3_boss_reload,status=%u,actor=%lu,event=3,class=40,subtype=02,callback=801076E8,behavior=SOURCE_BACKED_PARTIAL",
            unsigned(area3_boss.status),(unsigned long)area3_boss.actor_index);
    for(auto& actor:actors.actors){
        try {
            if(!actor.pose)l3::bind_imported_actor_pose(actor,area.ebd,0,0,false);
            const auto floor=l3::sample_imported_actor_floor(actor,session.active_map(),session.map_area_index());
            if(floor.floor_y)l3::bind_imported_actor_floor(actor,*floor.floor_y);
            if(metadata.combat)(void)l3::bind_imported_actor_combat_profile(actor,*metadata.combat,session.source_stats_selector());
            if(metadata.combat)(void)l3::bind_imported_actor_reaverbot19_record(actor,*metadata.combat,session.source_stats_selector());
            if(metadata.combat)(void)l3::bind_source_area3_boss_record(actor,*metadata.combat,session.source_stats_selector());
        } catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
    }
    prepare_actor_animation_banks(actors,area.ebd);
    // This loader creates a new diagnostic logical pool through
    // build_fresh_stage_runtime_area, including conditional group changes.
    // Apply the explicit source fresh-init subset to the prepared candidate;
    // never infer retained fields from an existing presentation reload.
    if(g_source_actor_proxy)for(auto& actor:actors.actors)
        (void)l3::initialize_imported_actor_fresh_pose_proxy_subset(actor);
    hardware_test_actor_event(session.map_area_index(),actors);
    return actors;
}

void draw_projectiles_0143(const l3::RuntimeSession& session) {
    if(std::none_of(session.projectiles().begin(),session.projectiles().end(),
        [](const auto& p){return p.active;}))return;
    configure_texenv_0143();
    configure_immediate_attributes_0143();
    ++g_runtime_diag.draw_calls;
    C3D_ImmDrawBegin(GPU_TRIANGLES);
    for (const auto& p : session.projectiles()) if (p.active) {
        const float s = 18.0f;
        send_immediate_0143(float(p.position.x)-s,float(p.position.y),float(p.position.z),1.0f,0.9f,0.2f);
        send_immediate_0143(float(p.position.x)+s,float(p.position.y),float(p.position.z),1.0f,0.9f,0.2f);
        send_immediate_0143(float(p.position.x),float(p.position.y)-s,float(p.position.z),1.0f,1.0f,0.4f);
    }
    C3D_ImmDrawEnd();
}

void draw_projectiles_uv(const l3::RuntimeSession& session) {
    // S11: the mech's item-class-1 shots as the same marker (FRONTEND_DIAGNOSTIC: the original
    // sprite / smoke trail renderer is not ported).
    if(session.st05_mech_shot_count()){
        configure_texenv_uv(false);configure_immediate_attributes_uv();
        ++g_runtime_diag.draw_calls;C3D_ImmDrawBegin(GPU_TRIANGLES);
        session.for_each_st05_mech_shot([](const l3::St05ItemShot& sh){
            const float s=sh.type_0f&1u?28.f:20.f,x=float(sh.pos_14[0]),y=float(sh.pos_14[1]),z=float(sh.pos_14[2]);
            send_immediate_uv(x-s,y,z,1.f,0.35f,0.1f,0.f,0.f);send_immediate_uv(x+s,y,z,1.f,0.35f,0.1f,0.f,0.f);
            send_immediate_uv(x,y-s,z,1.f,0.6f,0.2f,0.f,0.f);
        });
        C3D_ImmDrawEnd();
    }
    if(std::none_of(session.projectiles().begin(),session.projectiles().end(),
        [](const auto& p){return p.active;}))return;
    configure_texenv_uv(false);
    configure_immediate_attributes_uv();
    ++g_runtime_diag.draw_calls;
    C3D_ImmDrawBegin(GPU_TRIANGLES);
    for (const auto& p : session.projectiles()) if (p.active) {
        const float s = 18.0f;
        send_immediate_uv(float(p.position.x)-s,float(p.position.y),float(p.position.z),1.0f,0.9f,0.2f);
        send_immediate_uv(float(p.position.x)+s,float(p.position.y),float(p.position.z),1.0f,0.9f,0.2f);
        send_immediate_uv(float(p.position.x),float(p.position.y)-s,float(p.position.z),1.0f,1.0f,0.4f);
    }
    C3D_ImmDrawEnd();
}

// Native presentation of the live source Buster collision segment during
// callback state 1: the owner point (+2C/+30 as written by 0x800434F0) to the
// +14/+18 endpoint, as registered through 0x8003430C. It reads the recorded
// registration because 0x80043708..24 copies +14 over +2C right after it; the
// work fields alone always give a zero-length segment (0.0.15.0..0.0.15.10).
// This is a FRONTEND_DIAGNOSTIC ribbon: the original shot sprite/effect
// renderer is not ported. 0.0.15.14: the Square shot is subtype 0x81, whose
// segment is its previous point (+2C) to its current point (+14), 100 units.
// 0x8004920C for the subtype-0x80 effect init (ground or air burst model).
struct EffectFloorUser { const l3::RuntimeMap* map=nullptr; size_t area=0; };
std::optional<int32_t> effect_floor_query(const void* user,int16_t x,int16_t y,int16_t z) noexcept {
    const auto* f=static_cast<const EffectFloorUser*>(user);
    return f&&f->map?l3::runtime_point_floor_8004920c(*f->map,f->area,x,y,z):std::nullopt;
}
size_t draw_source_busters_uv(const l3::ChildRuntime& children) {
    const auto& pool=children.buster_pool();
    const auto& segments=children.buster_registered_segments();
    size_t drawn=0;
    for(size_t slot=0;slot<l3::source_buster_capacity;++slot){
        if(!(pool.allocated_800989f0&(0x80000000u>>slot)))continue;
        const auto& w=pool.slots[slot];
        if(!(int8_t(w[0])&w[6]&1)||(w[2]!=0x80&&w[2]!=0x81)||w[8]!=1)continue;
        // 0x81 shots with a sprite block are drawn by draw_source_draw_passes_uv.
        if(w[2]==0x81&&(w[0x88]|w[0x89]|w[0x8a]|w[0x8b]))continue;
        if(!drawn){configure_texenv_uv(false);configure_immediate_attributes_uv();++g_runtime_diag.draw_calls;C3D_ImmDrawBegin(GPU_TRIANGLES);}
        const auto& segment=segments[slot];
        const float ax=segment.second_2c[0],ay=segment.second_2c[1],az=segment.second_2c[2];
        const float bx=segment.first_14[0],by=segment.first_14[1],bz=segment.first_14[2];
        constexpr float h=6.0f;
        send_immediate_uv(ax,ay-h,az,1.0f,0.95f,0.3f);send_immediate_uv(bx,by-h,bz,1.0f,0.95f,0.3f);send_immediate_uv(bx,by+h,bz,1.0f,1.0f,0.6f);
        send_immediate_uv(ax,ay-h,az,1.0f,0.95f,0.3f);send_immediate_uv(bx,by+h,bz,1.0f,1.0f,0.6f);send_immediate_uv(ax,ay+h,az,1.0f,1.0f,0.6f);
        ++drawn;
    }
    if(drawn)C3D_ImmDrawEnd();
    return drawn;
}

// Live subtype-0x87 reward pickups (0x80046B34). FRONTEND_DIAGNOSTIC marker:
// the original model (0x8002F9C4 resource at +0x14, rotation matrix +0x18)
// is not ported. A small diamond at the source position, sized by +0x3E,
// hidden while the original visible bit (+0 bit 1) is clear, so the blink
// state flashes like the original.
size_t draw_source_reward_pickups_uv(const l3::ChildRuntime& children,uint64_t drawn_by_pass=0) {
    const auto& pool=children.effect_pool();
    size_t drawn=0;
    for(size_t slot=0;slot<l3::source_effect_capacity;++slot){
        if(!(pool.allocated_80098838[slot/32]&(0x80000000u>>(slot%32))))continue;
        const auto& w=pool.slots[slot];
        if(w[2]!=l3::kSourceRewardPickupSubtype||!(w[0]&w[6]&1u)||!(w[0]&2u)||w[8]>=7)continue;
        if(drawn_by_pass&(1ull<<slot))continue;   // the real model went through 0x8002A160
        if(!drawn){configure_texenv_uv(false);configure_immediate_attributes_uv();++g_runtime_diag.draw_calls;C3D_ImmDrawBegin(GPU_TRIANGLES);}
        const auto h16=[&](size_t o){return float(int16_t(uint16_t(w[o]|(w[o+1]<<8))));};
        const float x=h16(0x38),y=h16(0x3a),z=h16(0x3c),s=std::max(4.0f,h16(0x3e)/8.0f);
        const float r=w[3]?1.0f:0.3f,g=w[3]?0.35f:1.0f,b=w[3]?0.35f:0.8f;
        send_immediate_uv(x-s,y,z,r,g,b);send_immediate_uv(x+s,y,z,r,g,b);send_immediate_uv(x,y-s,z,1,1,1);
        send_immediate_uv(x-s,y,z,r,g,b);send_immediate_uv(x+s,y,z,r,g,b);send_immediate_uv(x,y+s,z,r*0.6f,g*0.6f,b*0.6f);
        send_immediate_uv(x,y,z-s,r,g,b);send_immediate_uv(x,y,z+s,r,g,b);send_immediate_uv(x,y-s,z,1,1,1);
        send_immediate_uv(x,y,z-s,r,g,b);send_immediate_uv(x,y,z+s,r,g,b);send_immediate_uv(x,y+s,z,r*0.6f,g*0.6f,b*0.6f);
        ++drawn;
    }
    if(drawn)C3D_ImmDrawEnd();
    return drawn;
}

void draw_terrain_range(size_t count) {
    for (size_t first=0; first<count;) {
        size_t n=std::min<size_t>(kDrawBatchVertices,count-first);
        n-=n%3u; if(n==0)break;
        ++g_runtime_diag.draw_calls;
        g_submitted_vertices+=static_cast<uint32_t>(n);
        C3D_DrawArrays(GPU_TRIANGLES,(int)first,(int)n); first+=n;
    }
}

void draw_terrain_overlay() {
    for (const auto& o : g_terrain_overlay) {
        if (!use_uv_renderer()) {
            configure_terrain_attributes_0143(static_cast<const ProbeVertex0143*>(o.vbo));
        } else {
            configure_terrain_attributes_uv(static_cast<const ProbeVertexUV*>(o.vbo));
            if (o.texture) C3D_TexBind(0,const_cast<C3D_Tex*>(o.texture));
            configure_texenv_uv(o.texture != nullptr);
        }
        draw_terrain_range(o.vertex_count);
    }
}

// 0x2C010101: the original back-face fill modulates the texel by 1/128.
void configure_texenv_black_uv(bool textured) {
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    if (textured) {
        C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_CONSTANT, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
        C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Alpha, GPU_MODULATE);
    } else {
        C3D_TexEnvSrc(env, C3D_RGB, GPU_CONSTANT, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_RGB, GPU_REPLACE);
        C3D_TexEnvSrc(env, C3D_Alpha, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
    }
    C3D_TexEnvColor(env, 0xFF020202u);
}


// ---- PS1 GPU packet translator (GP0 -> citro3d) --------------------------
// The renderers write original-format packets into g_psx_prims and link them
// into g_psx_ot (psx_gpu.h). psx_draw_ot walks the table in PS1 order,
// decodes each GP0 polygon, resolves its TPAGE/CLUT to an uploaded texture
// page, and draws same-state runs from one vertex buffer. Vertices are
// written pre-projected with w = 1, so the PICA interpolates UVs linearly in
// screen space: the PS1's affine texture mapping. Each packet carries its
// per-vertex depth (from the 3D camera) as an extra so actors still occlude.
struct PsxVertex { float x, y, z, u, v, r, g, b; };
static_assert(sizeof(PsxVertex) == 32, "translator vertex stride");
constexpr size_t kPsxVertexCapacity = 16384;
constexpr size_t kPsxOtBuckets = 4096;        // CANDIDATE: covers otz >> 3 up to 32767
static PsxVertex* g_psx_vbo = nullptr;
static size_t g_psx_vertices = 0;
static l3::psxgpu::PrimitiveBuffer g_psx_prims;
static l3::psxgpu::OrderingTable g_psx_ot;
// true: x/y from the packet's GTE SXY (PS1 screen, OFX 160 + 40 for the
// deliberate 400-px widescreen); false: from the 3D camera. With the
// subdivider ported every positive face is a packet, so the PS1's whole-pixel
// vertex snapping is used; the SXY/camera error is still traced.
static bool g_psx_xy_from_gte = true;
// Positive terrain through the translator (false: the 0.0.15.16 index path).
static bool g_psx_terrain = true;
// Actors (Mega Man) through the translator.
static bool g_psx_actors = true;
// This frame's face camera (set before the terrain draw; reset each frame).
static std::optional<l3::TerrainFaceCamera> g_psx_camera;
// 0x1F800006 of the current scene frame (camera commands 32..34), if known.
static std::optional<uint16_t> g_psx_far_1f800006;
// 0x1F800030 (ApplyMatrixLV(R, -eye), unshifted) of the current frame camera.
static std::optional<std::array<int32_t,3>> g_psx_tr_1f800030;
struct Class40Trace{uint32_t calls=0,culled=0,held=0,parts=0,prims=0,depth=0;uint8_t reason=0;};
static Class40Trace g_class40_trace;
std::optional<uint16_t> session_far_1f800006(){return g_psx_far_1f800006;}
struct PsxTranslatorStats {
    uint32_t packets = 0, opaque = 0, semi = 0, runs = 0, unresolved = 0, chained = 0, subdivide_fallback = 0, subdivided = 0,
        negative = 0, negative_triangles = 0, negative_3d = 0, unfitted_ramp = 0, negative_near = 0, near_stream_end = 0,
        actor_packets = 0, actor_culled = 0, actor_unsupported = 0, class20_actors = 0, e0_meshes = 0;
    float max_xy_error_px = 0.f;   // GTE SXY vs the 3D camera, worst vertex this frame
};
static PsxTranslatorStats g_psx_stats;
// The previous frame's complete stats (traced; the trace line is written
// before this frame's actors and OT flush).
static PsxTranslatorStats g_psx_last_stats;
// Gate C frame split, accumulated per frame and averaged into the trace
// every 120 frames (CPU ticks; GPU execution itself is not measurable here).
static u64 g_models_start = 0;   // after the terrain draw; 0 when no terrain this frame
struct PsxResolved {
    const C3D_Tex* texture = nullptr;   // nullptr: no uploaded page
    bool found = false;
    std::array<float,3> scale{{1.f, 1.f, 1.f}};
    uint32_t base_word = 0;
    bool unfitted_ramp = false;
};
static std::unordered_map<uint32_t, PsxResolved> g_psx_resolved;
void psx_resolver_reset() { g_psx_resolved.clear(); }

void psx_begin_frame() {
    g_psx_last_stats = g_psx_stats;
    g_psx_prims.clear();
    g_psx_ot.clear_r(kPsxOtBuckets);
    g_psx_vertices = 0;
    g_psx_stats = {};
}
// Empty the packet queue between two OT draws of one frame. The vertex index
// keeps going: the GPU reads the earlier draws' vertices only when the frame
// is submitted, so restarting at 0 (psx_begin_frame) would let later packets
// overwrite them (the stage BG layers drew the scene's vertices: black sky).
void psx_clear_queue() {
    g_psx_prims.clear();
    g_psx_ot.clear_r(kPsxOtBuckets);
    g_psx_stats = {};
}

// CLUT | TPAGE -> uploaded page. A CLUT k rows past a terrain page's own CLUT
// is that page's depth-ramp palette k (L3CR fitted scale, CANDIDATE). Player
// pages: the actor ramp replaces CLUT bits 0..2 (0x80027BE0), so any page with
// the same TPAGE and CLUT & ~7 stands in for it (scale 1, unfitted).
const PsxResolved& psx_resolve(uint16_t clut, uint16_t tpage) {
    const uint32_t word = (uint32_t(clut) << 16) | tpage;
    auto it = g_psx_resolved.find(word);
    if (it != g_psx_resolved.end()) return it->second;
    PsxResolved r;
    for (const auto& m : g_frontend_materials)
        if (m.material_word == word) { r.found = true; r.texture = m.texture_ready ? &m.texture : nullptr; r.base_word = word; break; }
    if (!r.found) for (const auto& m : g_stage_bg_materials)
        if (m.material_word == word) { r.found = true; r.texture = m.texture_ready ? &m.texture : nullptr; r.base_word = word; break; }
    // Pass 0 needs a fitted scale for k > 0; pass 1 accepts the page's own
    // palette (scale 1) when the ramp palette was never fitted (counted).
    for (int pass = 0; pass < 2 && !r.found; ++pass)
        for (int k = 0; k < 32 && !r.found; ++k) {
            if (pass && !k) continue;
            const uint32_t base = (uint32_t(uint16_t(clut - k)) << 16) | tpage;
            for (const auto& b : g_terrain_batches) {
                if ((b.key >> 32) || b.material_word != base) continue;
                const bool fitted = b.ramp && size_t(k) < b.ramp->scale_q12.size();
                if (k && !pass && !fitted) continue;
                r.found = true; r.texture = b.texture_ready ? &b.texture : nullptr;
                r.base_word = base; r.unfitted_ramp = k && !fitted;
                if (k && fitted) for (unsigned c = 0; c < 3; ++c) r.scale[c] = float(b.ramp->scale_q12[size_t(k)][c]) / 4096.f;
                break;
            }
        }
    // Class-20 / E0 pages: the ramp is ORed into the CLUT (0x800289A0,
    // 0x8002A6E8), so a page whose CLUT bits are a subset stands in (scale 1).
    for (const auto* list : {&g_actor_materials, &g_scene_materials, &g_scene_actor40_materials}) {
        if (r.found) break;
        for (const auto& m : *list) {
            const uint16_t mc = uint16_t(m.material_word >> 16);
            if (uint16_t(m.material_word) != tpage || (clut & mc) != mc || (clut ^ mc) >= 0x400u) continue;
            if (r.found && mc != clut) continue;
            r.found = true; r.texture = m.texture_ready ? &m.texture : nullptr;
            r.base_word = m.material_word; r.unfitted_ramp = mc != clut;
            if (mc == clut) break;
        }
    }
    if (!r.found)
        for (const auto& m : g_player_materials) {
            if (uint16_t(m.material_word) != tpage || (uint16_t(m.material_word >> 16) & 0xFFF8u) != (clut & 0xFFF8u)) continue;
            r.found = true; r.texture = m.texture_ready ? &m.texture : nullptr;
            r.base_word = m.material_word; r.unfitted_ramp = m.material_word != word;
            break;
        }
    return g_psx_resolved.emplace(word, r).first->second;
}

// Walks the table and draws the opaque (semi == false) or the
// semi-transparent packets. Leaves the projection/model-view uniforms at the
// frame camera.
void psx_draw_ot(bool semi, bool in_order = false) {
    if (!use_material_batches() || !g_psx_ot.size()) return;
    if (!g_psx_vbo) {
        g_psx_vbo = static_cast<PsxVertex*>(linearAlloc(kPsxVertexCapacity * sizeof(PsxVertex)));
        if (!g_psx_vbo) throw std::runtime_error("linearAlloc failed for the GP0 translator");
        g_owned_linear_bytes += uint32_t(kPsxVertexCapacity * sizeof(PsxVertex));
    }
    C3D_Mtx tilt; Mtx_OrthoTilt(&tilt, 0.f, 400.f, 240.f, 0.f, -1.f, 1.f, true);
    struct Run { size_t first = 0, count = 0; const PsxResolved* res = nullptr; uint32_t code = 0; bool textured = false, raw = false; uint8_t abr = 0; bool semi = false; };
    std::vector<Run> runs;
    const size_t start = g_psx_vertices;
    // GPU texpage state: an E1 draw-mode word or a textured polygon's TPAGE
    // sets the blend (ABR) that untextured semi-transparent packets use.
    uint8_t abr_state = 0;
    g_psx_ot.draw(g_psx_prims, [&](uint32_t packet) {
        const uint8_t len = l3::psxgpu::PrimitiveBuffer::length(g_psx_prims.tag(packet));
        const uint32_t w0 = len ? g_psx_prims.payload(packet)[0] : 0u;
        if ((w0 >> 24) == 0xE1u) { abr_state = uint8_t((w0 >> 5) & 3u); return; }
        const auto p = l3::psxgpu::decode_gp0_polygon(g_psx_prims.payload(packet), len);
        if (p && p->textured) abr_state = uint8_t((p->tpage >> 5) & 3u);
        if (!p || (!in_order && p->semi_transparent != semi)) return;
        const unsigned tris = p->vertices == 4 ? 2u : 1u;
        if (g_psx_vertices + 3u * tris > kPsxVertexCapacity) return;
        const PsxResolved* res = p->textured ? &psx_resolve(p->clut, p->tpage) : nullptr;
        if (p->textured && !res->found) { ++g_psx_stats.unresolved; return; }
        if (res && res->unfitted_ramp) ++g_psx_stats.unfitted_ramp;
        const float* depth = reinterpret_cast<const float*>(g_psx_prims.payload(packet) + len);
        const float* ndc_xy = depth + 4;   // the 3D camera's x/y per vertex
        PsxVertex v4[4];
        for (unsigned k = 0; k < p->vertices; ++k) {
            float x = ndc_xy[2 * k], y = ndc_xy[2 * k + 1];
            const C3D_FVec t = Mtx_MultiplyFVec4(&tilt, FVec4_New(float(p->x[k]) + 40.f, float(p->y[k]), 0.f, 1.f));
            g_psx_stats.max_xy_error_px = std::max(g_psx_stats.max_xy_error_px,
                std::max(std::fabs(t.x - x) * 120.f, std::fabs(t.y - y) * 200.f));
            if (g_psx_xy_from_gte) { x = t.x; y = t.y; }
            // Untextured colours are direct (255 = full). Textured ones modulate
            // like the PS1 GPU, texel * colour / 128 saturated, so 0x80 is 1.0 and
            // 0xFF almost 2.0 (hit flashes, bright depth cue): sent at colour/256
            // and doubled by the combiner (GPU_TEVSCALE_2 below), since PICA
            // vertex colours clamp at 1.0.
            const float sc = !p->textured ? 1.f / 255.f : (p->raw_texture ? 1.f : 1.f / 256.f);
            const uint32_t c = p->rgb[k];
            const auto& s3 = res ? res->scale : std::array<float,3>{{1.f, 1.f, 1.f}};
            v4[k] = {x, y, depth[k], (float(p->u[k]) + 0.5f) / 256.f, 1.f - (float(p->v[k]) + 0.5f) / 256.f,
                p->raw_texture ? 1.f : float(c & 255u) * sc * s3[0],
                p->raw_texture ? 1.f : float((c >> 8) & 255u) * sc * s3[1],
                p->raw_texture ? 1.f : float((c >> 16) & 255u) * sc * s3[2]};
        }
        static constexpr unsigned kStrip[6] = {0, 1, 2, 1, 3, 2};
        const size_t first = g_psx_vertices;
        for (unsigned i = 0; i < 3u * tris; ++i) g_psx_vbo[g_psx_vertices++] = v4[kStrip[i]];
        const uint32_t code = (uint32_t(p->code) << 24) | (p->rgb[0] & 0xFFFFFFu);
        const C3D_Tex* tex = res ? res->texture : nullptr;
        if (!runs.empty() && (runs.back().res ? runs.back().res->texture : nullptr) == tex &&
            runs.back().textured == p->textured &&
            runs.back().raw == p->raw_texture && runs.back().abr == abr_state &&
            runs.back().semi == p->semi_transparent &&
            (!p->semi_transparent || ((runs.back().code ^ code) >> 24) == 0) &&
            runs.back().first + runs.back().count == first)
            runs.back().count += 3u * tris;
        else runs.push_back({first, 3u * tris, res, code, p->textured, p->raw_texture, abr_state, p->semi_transparent});
        ++g_psx_stats.packets; ++(p->semi_transparent ? g_psx_stats.semi : g_psx_stats.opaque);
    });
    if (runs.empty()) return;
    GSPGPU_FlushDataCache(g_psx_vbo + start, (g_psx_vertices - start) * sizeof(PsxVertex));
    C3D_Mtx identity; Mtx_Identity(&identity);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_u_projection, &identity);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_u_model_view, &identity);
    C3D_AttrInfo* ai = C3D_GetAttrInfo();
    AttrInfo_Init(ai);
    AttrInfo_AddLoader(ai, 0, GPU_FLOAT, 3);   // v0 position
    AttrInfo_AddLoader(ai, 2, GPU_FLOAT, 2);   // v2 uv
    AttrInfo_AddLoader(ai, 1, GPU_FLOAT, 3);   // v1 colour
    C3D_BufInfo* bi = C3D_GetBufInfo();
    BufInfo_Init(bi);
    BufInfo_Add(bi, g_psx_vbo, sizeof(PsxVertex), 3, 0x210);
    for (const auto& r : runs) {
        const bool textured = r.textured && r.res && r.res->texture;
        if (textured) C3D_TexBind(0, const_cast<C3D_Tex*>(r.res->texture));
        configure_texenv_uv(textured);
        if (r.textured && !r.raw) C3D_TexEnvScale(C3D_GetTexEnv(0), C3D_RGB, GPU_TEVSCALE_2);
        ++g_psx_stats.runs;
        if (!r.semi) {
            if (in_order) {   // back to plain writes after a blended run
                C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
                C3D_BlendingColor(0); C3D_AlphaTest(alpha_requested(), GPU_GREATER, 0);
            }
            ++g_runtime_diag.draw_calls; g_submitted_vertices += uint32_t(r.count);
            C3D_DrawArrays(GPU_TRIANGLES, int(r.first), int(r.count));
            continue;
        }
        if (!r.textured) {
            // Untextured semi-transparent: the whole primitive blends with the
            // current ABR (0: B/2+F/2, 1: B+F, 2: B-F, 3: B+F/4).
            C3D_BlendingColor(r.abr == 0 ? 0x80808080u : r.abr == 3 ? 0x40404040u : 0xFFFFFFFFu);
            const GPU_BLENDFACTOR src = r.abr == 1 || r.abr == 2 ? GPU_ONE : GPU_CONSTANT_ALPHA;
            const GPU_BLENDFACTOR dst = r.abr == 0 ? GPU_CONSTANT_ALPHA : GPU_ONE;
            C3D_AlphaBlend(r.abr == 2 ? GPU_BLEND_REVERSE_SUBTRACT : GPU_BLEND_ADD, GPU_BLEND_ADD, src, dst, GPU_ONE, GPU_ZERO);
            ++g_runtime_diag.draw_calls; g_submitted_vertices += uint32_t(r.count);
            C3D_DrawArrays(GPU_TRIANGLES, int(r.first), int(r.count));
            continue;
        }
        // Semi-transparent: the TPAGE ABR blend on STP texels (as draw_terrain_see_through).
        const auto plan = l3::plan_scene_e0_material(r.code, r.res ? r.res->base_word : 0u,
            alpha_requested(), textured, textured);
        if (plan.status != l3::SceneE0MaterialPlanStatus::Ready || !plan.semi_transparent) {
            ++g_runtime_diag.draw_calls; g_submitted_vertices += uint32_t(r.count);
            C3D_DrawArrays(GPU_TRIANGLES, int(r.first), int(r.count));
            continue;
        }
        for (size_t pass_index = 0; pass_index < plan.pass_count; ++pass_index) {
            const auto& pass = plan.passes[pass_index];
            const bool stp = pass.texels == l3::SceneE0TexelPass::StpOnly;
            C3D_AlphaTest(true, stp ? GPU_EQUAL : GPU_GREATER, 128);
            const bool quarter = pass.source == l3::SceneE0BlendFactor::Quarter;
            C3D_BlendingColor(quarter ? 0x40404040u : 0x80808080u);
            const auto factor = [](l3::SceneE0BlendFactor value) -> GPU_BLENDFACTOR {
                switch (value) { case l3::SceneE0BlendFactor::Zero: return GPU_ZERO;
                case l3::SceneE0BlendFactor::One: return GPU_ONE;
                default: return GPU_CONSTANT_ALPHA; }
            };
            C3D_AlphaBlend(pass.equation == l3::SceneE0BlendEquation::DestinationMinusSource ?
                GPU_BLEND_REVERSE_SUBTRACT : GPU_BLEND_ADD, GPU_BLEND_ADD,
                factor(pass.source), factor(pass.destination), GPU_ONE, GPU_ZERO);
            C3D_DepthTest(true, GPU_GEQUAL, stp ? GPU_WRITE_COLOR : GPU_WRITE_ALL);
            ++g_runtime_diag.draw_calls; g_submitted_vertices += uint32_t(r.count);
            C3D_DrawArrays(GPU_TRIANGLES, int(r.first), int(r.count));
        }
    }
    if (semi || in_order) {
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
        C3D_BlendingColor(0); C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
        C3D_AlphaTest(alpha_requested(), GPU_GREATER, 0);
    }
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_u_projection, &g_frame_projection);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_u_model_view, &g_frame_view);
}

// One positive terrain face as the 0x80026158 POLY_FT4, linked like the
// original: bucket otz >> 3, or right after the previous packet for prefix
// bit 28 (CANDIDATE: "previous" is the previous packet of this batch walk,
// not of the original descriptor stream). With sub (0x8002466C) the face
// becomes four FT4 and the drawn edge FT3, chained in that order. Extra words
// per packet: depth[4], ndc xy[8], from the 3D camera.
void psx_packet_extra(uint32_t packet, uint8_t len, const std::array<std::array<int32_t,3>,4>& pts) {
    float* extra = reinterpret_cast<float*>(g_psx_prims.payload(packet) + len);
    for (unsigned k = 0; k < 4; ++k) {
        const auto w = world_vertex_uv(float(pts[k][0]), float(pts[k][1]), float(pts[k][2]));
        const C3D_FVec e = Mtx_MultiplyFVec4(&g_frame_view, FVec4_New(w.x, w.y, w.z, 1.f));
        const C3D_FVec c = Mtx_MultiplyFVec4(&g_frame_projection, e);
        const float inv = c.w != 0.f ? 1.f / c.w : 0.f;
        extra[k] = c.z * inv;
        extra[4 + 2 * k] = c.x * inv; extra[5 + 2 * k] = c.y * inv;
    }
}

// Subdivided points come back in the 0x1F800074-shifted space; the 3DS depth
// extra wants world units.
std::array<int32_t,3> psx_unshift(const std::array<int32_t,3>& w) {
    const uint8_t sh = g_psx_camera ? g_psx_camera->lod_1f800074 : 0;
    return {{w[0] >> sh, w[1] >> sh, w[2] >> sh}};
}
void psx_emit_terrain_face(const TerrainQuadInfo& q, const l3::TerrainFaceResult& r, uint32_t material_word,
                           uint32_t see_through_code, uint32_t& previous,
                           const l3::TerrainSubdivision* sub = nullptr) {
    l3::psxgpu::TerrainPacketInput in;
    in.prefix = q.prefix; in.rgb = r.rgb; in.material_word = material_word;
    in.black = r.face == l3::TerrainFace::Black;
    in.see_through_code = (!in.black && r.see_through) ? see_through_code : 0u;
    in.ramp = in.black ? 0 : r.ramp;
    in.uv = q.uv; in.sx = r.sx; in.sy = r.sy;
    const auto ft4 = l3::psxgpu::terrain_poly_ft4_80026158(in);
    std::array<uint32_t,8> chain{};
    size_t n = 0;
    if (!sub) {
        chain[n++] = g_psx_prims.allocate(9, 12);
        l3::psxgpu::write_poly_ft4(g_psx_prims.payload(chain[0]), ft4);
        psx_packet_extra(chain[0], 9, {{{{q.x[0], q.y[0], q.z[0]}}, {{q.x[1], q.y[1], q.z[1]}},
                                        {{q.x[2], q.y[2], q.z[2]}}, {{q.x[3], q.y[3], q.z[3]}}}});
    } else {
        for (const auto& quad : l3::kSubdivisionQuads80097C90) {
            auto p = ft4;
            std::array<std::array<int32_t,3>,4> pts{};
            for (unsigned k = 0; k < 4; ++k) {
                const uint8_t i = quad[k];
                p.x[k] = sub->sx[i]; p.y[k] = sub->sy[i]; p.u[k] = sub->u[i]; p.v[k] = sub->v[i];
                pts[k] = psx_unshift(sub->world[i]);
            }
            const uint32_t packet = g_psx_prims.allocate(9, 12);
            l3::psxgpu::write_poly_ft4(g_psx_prims.payload(packet), p);
            psx_packet_extra(packet, 9, pts);
            chain[n++] = packet;
        }
        for (size_t t = 0; t < 4; ++t) {
            if (!sub->tri_drawn[t]) continue;
            auto p = ft4;
            p.code_rgb &= ~0x08000000u;   // 0x8002466C: 0x1F800150 = code & ~0x08 (POLY_FT3)
            std::array<std::array<int32_t,3>,4> pts{};
            for (unsigned k = 0; k < 3; ++k) {
                const uint8_t i = l3::kSubdivisionTris80097CA0[t][k];
                p.x[k] = sub->sx[i]; p.y[k] = sub->sy[i]; p.u[k] = sub->u[i]; p.v[k] = sub->v[i];
                pts[k] = psx_unshift(sub->world[i]);
            }
            pts[3] = pts[2];
            const uint32_t packet = g_psx_prims.allocate(7, 12);
            l3::psxgpu::write_poly_ft3(g_psx_prims.payload(packet), p);
            psx_packet_extra(packet, 7, pts);
            chain[n++] = packet;
        }
        ++g_psx_stats.subdivided;
    }
    // Link the chain in order: adding / inserting in reverse leaves
    // head -> chain[0] -> ... -> chain[n-1] -> old successor.
    const bool after_previous = (q.prefix & 0x10000000u) && previous;
    for (size_t i = n; i-- > 0;) {
        if (after_previous) l3::psxgpu::OrderingTable::insert_after(g_psx_prims, previous, chain[i]);
        else g_psx_ot.add_prim(g_psx_prims, l3::psxgpu::terrain_ot_bucket(in.black ? int32_t(r.max_sz) : r.otz), chain[i]);
    }
    if (after_previous) ++g_psx_stats.chained;
    // 0x80026148: a bit-28 face leaves s4; otherwise s4 = the (last quad) packet.
    else previous = sub ? chain[3] : chain[0];
}

// One negative-cell face as the 0x80021B14 packet: POLY_FT4, or POLY_FT3 for
// prefix bit 29; bucket max SZ >> 3, or after the previous packet of this
// family for bit 28 (CANDIDATE: previous within the port's batch walk). The
// 0x1F800078 bit-0 far bucket (+8000 bytes) is not taken: that flag's
// gameplay value is UNKNOWN (0).
void psx_emit_negative_face(const TerrainQuadInfo& q, const l3::TerrainFaceResult& r, uint32_t material_word,
                            uint8_t ramp, uint32_t& previous) {
    const auto n = l3::psxgpu::terrain_negative_packet_80021b14(q.prefix, r.rgb, material_word, ramp, q.uv, r.sx, r.sy);
    const uint8_t len = n.triangle ? 7 : 9;
    const uint32_t packet = g_psx_prims.allocate(len, 12);
    if (n.triangle) l3::psxgpu::write_poly_ft3(g_psx_prims.payload(packet), n.poly);
    else l3::psxgpu::write_poly_ft4(g_psx_prims.payload(packet), n.poly);
    std::array<std::array<int32_t,3>,4> pts{};
    for (unsigned k = 0; k < 4; ++k) pts[k] = {{q.x[k], q.y[k], q.z[k]}};
    if (n.triangle) pts[3] = pts[2];
    psx_packet_extra(packet, len, pts);
    if ((q.prefix & 0x10000000u) && previous) {
        l3::psxgpu::OrderingTable::insert_after(g_psx_prims, previous, packet);
        ++g_psx_stats.chained;
    } else {
        g_psx_ot.add_prim(g_psx_prims, l3::psxgpu::terrain_ot_bucket(int32_t(r.max_sz)), packet);
        if (!(q.prefix & 0x10000000u)) previous = packet;
    }
    ++g_psx_stats.negative;
    if (n.triangle) ++g_psx_stats.negative_triangles;
}

// Mega Man through the OT (0x80027678 -> 0x80027F78 / 0x8002786C ->
// 0x80027BE0 / 0x80027D94). The original projects model-space parts with
// per-part GTE matrices; the port projects the posed world points with the
// frame camera (CANDIDATE: rounding of the composed matrices differs).
// 0x80027F78: colour 0x24808080 depth-cued at the player point, ramp from
// SZ/4; the damage flash/semi branches (0x8005EBC4/0x8005EBD4) and the far
// clip 0x1F800006 are not modelled.
// Shared model helpers: RTPS with the frame camera, and one FT3/FT4 packet
// linked at AVSZ OTZ >> 1 (all model writers use this bucket).
bool psx_rtps(int32_t x, int32_t y, int32_t z, int16_t& sx, int16_t& sy, uint16_t& sz, uint16_t* ir0) {
    if (!g_psx_camera) return false;
    if (x < INT16_MIN || x > INT16_MAX || y < INT16_MIN || y > INT16_MAX || z < INT16_MIN || z > INT16_MAX) return false;
    // Model vertices are shifted by 0x1F800074 before the GTE (sllv in
    // 0x8002A160 / 0x80028F90), matching the shifted camera translation.
    if (const uint8_t sh = g_psx_camera->lod_1f800074) {
        x = int16_t(uint16_t(uint32_t(x) << sh)); y = int16_t(uint16_t(uint32_t(y) << sh)); z = int16_t(uint16_t(uint32_t(z) << sh));
    }
    auto gte = g_psx_camera->gte;
    gte.data[0] = (uint32_t(x) & 0xffffu) | (uint32_t(y) << 16);
    gte.data[1] = uint32_t(z) & 0xffffu;
    const auto p = l3::source_gte_rtps_0180001(gte);
    if (p.status != l3::SourcePlayerProxyStatus::SourceBackedPartial || p.depth == 0) return false;
    sx = int16_t(uint16_t(p.screen_xy)); sy = int16_t(uint16_t(p.screen_xy >> 16)); sz = p.depth;
    if (ir0) *ir0 = uint16_t(gte.data[8]);
    return true;
}
// DPCS of a code word's rgb toward FarColor at ir0 (code byte kept).
uint32_t psx_depth_cue(uint32_t code, uint16_t ir0) {
    if (!g_psx_camera || !g_psx_camera->far_color) return code;
    l3::SourceDpcsColor out;
    if (!l3::source_dpcs_0780010(code & 0xFFFFFFu, *g_psx_camera->far_color, ir0, out)) return code;
    return (code & 0xFF000000u) | (out.rgb_code & 0xFFFFFFu);
}
// A model vertex projected once (GTE SXY/SZ/IR0 with the frame camera, and
// the 3D camera's depth/xy for the packet extra), like the per-part RTPT
// pass of 0x800289A0.
struct PsxVert {
    std::array<int32_t,3> pt{};
    int16_t sx = 0, sy = 0;
    uint16_t sz = 0, ir0 = 0;
    float depth = 0.f, nx = 0.f, ny = 0.f;
    bool ok = false, done = false;
};
PsxVert psx_project_vert(const std::array<float,3>& w) {
    PsxVert v;
    v.done = true;
    v.pt = {{int32_t(std::lround(w[0])), int32_t(std::lround(w[1])), int32_t(std::lround(w[2]))}};
    v.ok = psx_rtps(v.pt[0], v.pt[1], v.pt[2], v.sx, v.sy, v.sz, &v.ir0);
    if (!v.ok) return v;
    const auto q = world_vertex_uv(float(v.pt[0]), float(v.pt[1]), float(v.pt[2]));
    const C3D_FVec e = Mtx_MultiplyFVec4(&g_frame_view, FVec4_New(q.x, q.y, q.z, 1.f));
    const C3D_FVec c = Mtx_MultiplyFVec4(&g_frame_projection, e);
    const float inv = c.w != 0.f ? 1.f / c.w : 0.f;
    v.depth = c.z * inv; v.nx = c.x * inv; v.ny = c.y * inv;
    return v;
}
// One primitive from projected vertices: NCLIP (unless two-sided), AVSZ
// bucket >> 1 below bucket_limit, make(sx, sy, ir0 of vertex 2) -> packet.
template <class Make>
void psx_emit_model_prim(const std::array<const PsxVert*,4>& v, unsigned n, bool two_sided, size_t bucket_limit, Make&& make,
                         size_t bucket_override = SIZE_MAX) {
    for (unsigned k = 0; k < n; ++k) if (!v[k]->ok) { ++g_psx_stats.actor_unsupported; return; }
    std::array<int16_t,4> sx{}, sy{};
    for (unsigned k = 0; k < 4; ++k) { const auto* q = v[k < n ? k : 2]; sx[k] = q->sx; sy[k] = q->sy; }
    const int64_t mac0 = int64_t(sx[0]) * sy[1] + int64_t(sx[1]) * sy[2] + int64_t(sx[2]) * sy[0]
                       - int64_t(sx[0]) * sy[2] - int64_t(sx[1]) * sy[0] - int64_t(sx[2]) * sy[1];
    if (!two_sided && mac0 <= 0) { ++g_psx_stats.actor_culled; return; }
    const uint16_t otz = n == 4 ? l3::psxgpu::gte_avsz4(v[0]->sz, v[1]->sz, v[2]->sz, v[3]->sz)
                                : l3::psxgpu::gte_avsz3(v[0]->sz, v[1]->sz, v[2]->sz);
    if (size_t(otz >> 1) >= bucket_limit) { ++g_psx_stats.actor_culled; return; }
    const auto poly = make(sx, sy, v[2]->ir0);
    const uint8_t len = n == 4 ? 9 : 7;
    const uint32_t packet = g_psx_prims.allocate(len, 12);
    if (n == 4) l3::psxgpu::write_poly_ft4(g_psx_prims.payload(packet), poly);
    else l3::psxgpu::write_poly_ft3(g_psx_prims.payload(packet), poly);
    float* extra = reinterpret_cast<float*>(g_psx_prims.payload(packet) + len);
    for (unsigned k = 0; k < 4; ++k) {
        const auto* q = v[k < n ? k : 2];
        extra[k] = q->depth; extra[4 + 2 * k] = q->nx; extra[5 + 2 * k] = q->ny;
    }
    g_psx_ot.add_prim(g_psx_prims, bucket_override != SIZE_MAX ? bucket_override : size_t(otz >> 1), packet);
    ++g_psx_stats.actor_packets;
}

// The player mesh as (bone, local vertex) pairs shared between primitives,
// so each corner is posed and projected once per frame like the per-part
// vertex pass of 0x80027F78. Built once per mesh.
struct PlayerVertexTable {
    const l3::PlayerVisualPrimitive* data = nullptr;
    size_t size = 0;
    std::vector<std::pair<uint8_t, l3::PbdVertex>> unique;
    std::vector<std::array<uint16_t,4>> corner;
};
const PlayerVertexTable& player_vertex_table(const std::vector<l3::PlayerVisualPrimitive>& visuals) {
    static PlayerVertexTable t;
    if (t.data == visuals.data() && t.size == visuals.size()) return t;
    t = {};
    t.data = visuals.data(); t.size = visuals.size();
    std::map<std::array<int32_t,4>, uint16_t> seen;
    t.corner.resize(visuals.size());
    for (size_t i = 0; i < visuals.size(); ++i) {
        const auto& p = visuals[i];
        for (unsigned k = 0; k < p.vertex_count && k < 4; ++k) {
            const auto& v = p.position[k];
            const std::array<int32_t,4> key{{p.transform_id, v.x, v.y, v.z}};
            auto it = seen.find(key);
            if (it == seen.end()) {
                it = seen.emplace(key, uint16_t(t.unique.size())).first;
                t.unique.push_back({p.transform_id, v});
            }
            t.corner[i][k] = it->second;
        }
    }
    return t;
}

bool psx_emit_player(const std::vector<l3::PlayerVisualPrimitive>& local_visuals, const l3::PlayerPoseMatrices& matrices,
                     const l3::RuntimeSession& session) {
    if (!g_psx_actors || !g_psx_camera || !g_psx_ot.size()) return false;
    const auto& cam = *g_psx_camera;
    const auto pos = session.player_position();
    int16_t px = 0, py = 0; uint16_t psz = 0, pir0 = 0;
    if (!psx_rtps(pos.x, pos.y, pos.z, px, py, psz, &pir0)) return false;
    const uint32_t code = psx_depth_cue(0x24808080u, pir0);
    const uint8_t ramp = cam.area_record ? l3::psxgpu::actor_ramp_80027f78(int32_t(psz) >> 2, *cam.area_record) : 0;
    const auto& work = session.compat_player().bytes;
    const uint16_t source_0116 = uint16_t(work[0x116]) | (uint16_t(work[0x117]) << 8u);
    const auto actor_matrix = l3::build_player_actor_render_matrix(
        {float(pos.x), float(pos.y), float(pos.z)}, session.player_yaw(), source_0116);
    const auto& table = player_vertex_table(local_visuals);
    static std::vector<PsxVert> verts;
    verts.resize(table.unique.size());
    for (size_t u = 0; u < table.unique.size(); ++u) {
        const auto& [bone, v] = table.unique[u];
        if (bone >= matrices.world.size()) return false;
        // Same two float transforms as posing then placing the actor.
        const auto posed = l3::player_pose_transform_point(matrices.world[bone], {float(v.x), float(v.y), float(v.z)});
        const auto w = l3::player_pose_transform_point(actor_matrix, posed);
        verts[u] = psx_project_vert({{w.x, w.y, w.z}});
    }
    for (size_t i = 0; i < local_visuals.size(); ++i) {
        const auto& p = local_visuals[i];
        const unsigned n = p.vertex_count == 3 ? 3u : 4u;
        std::array<const PsxVert*,4> v{};
        for (unsigned k = 0; k < n; ++k) v[k] = &verts[table.corner[i][k]];
        if (n == 3) v[3] = v[2];
        std::array<uint8_t,8> uv{};
        for (unsigned k = 0; k < 4; ++k) { uv[2 * k] = p.uv[k][0]; uv[2 * k + 1] = p.uv[k][1]; }
        psx_emit_model_prim(v, n, false, SIZE_MAX, [&](const auto& sx, const auto& sy, uint16_t) {
            return l3::psxgpu::player_packet_80027be0(code, n == 4, (uint32_t(p.clut) << 16) | p.tpage, ramp, uv, sx, sy);
        });
    }
    return true;
}

// Class-20 actors through the OT (0x80028DE0 -> 0x8002831C -> 0x800289A0).
// Colour: work +0x15E (class 03 work_15e / class 19 shade_15e, else 0x4210)
// depth-cued at the actor point; ramp from its SZ/4. CANDIDATE: the actor
// point is the pose root, the mesh tier (+0x70/+0x74/+0x78 by SZ/4) is the
// loaded one, and the screen/depth visibility test is not modelled.
bool psx_emit_class20(const l3::ImportedActorInstance& actor, const l3::ImportedActorPoseMatrices& pose) {
    // Dynamic class40 owners share the presentation container, but their
    // original draw path is 0x80028F90 rather than this class20 packet path.
    // Class 0x40 cutscene actors (ST07 Teisel) share this flat class-0x20 packet
    // path, with 0x80028F90's unshifted actor point for colour and ramp.
    if (!actor.resource) return false;
    uint16_t c15 = 0x4210;
    if (actor.source_behavior) c15 = actor.source_behavior->work_15e;
    else if (actor.source_reaverbot19) c15 = actor.source_reaverbot19->shade_15e;
    return psx_emit_posed_mesh(*actor.resource, pose, actor.source_class, c15);
}

bool psx_emit_posed_mesh(const l3::ActorMeshResource& mesh, const l3::ImportedActorPoseMatrices& pose, uint8_t source_class, uint16_t c15) {
    if ((source_class != 0x20 && source_class != 0x40) || !g_psx_actors || !g_psx_camera || !g_psx_ot.size() || pose.part_count == 0) return false;
    ++g_psx_stats.class20_actors;
    const auto& cam = *g_psx_camera;
    const auto& root = pose.world[0];
    int16_t ax = 0, ay = 0; uint16_t asz = 0, air0 = 0;
    const int32_t rx = int32_t(std::lround(root.m[3])), ry = int32_t(std::lround(root.m[7])), rz = int32_t(std::lround(root.m[11]));
    if (source_class == 0x40 && g_psx_tr_1f800030) {
        // 0x80028F90: the actor point is raw (not shifted) with translation
        // 0x1F800030; colour/ramp come from its IR0 and SZ (oracle: ST07
        // Teisel +0x15E = 0x4210 at 0x800C3580).
        auto gte = cam.gte;
        for (int r = 0; r < 3; ++r) gte.control[5 + r] = uint32_t((*g_psx_tr_1f800030)[size_t(r)]);
        gte.data[0] = uint32_t(uint16_t(int16_t(rx))) | (uint32_t(uint16_t(int16_t(ry))) << 16);
        gte.data[1] = uint32_t(uint16_t(int16_t(rz)));
        const auto p = l3::source_gte_rtps_0180001(gte);
        if (p.status != l3::SourcePlayerProxyStatus::SourceBackedPartial || p.depth == 0) return false;
        asz = p.depth; air0 = uint16_t(gte.data[8]);
    } else if (!psx_rtps(rx, ry, rz, ax, ay, asz, &air0)) return false;
    const uint32_t colour = psx_depth_cue(l3::psxgpu::class20_colour_8002831c(c15), air0);
    const uint8_t ramp = cam.area_record ? l3::psxgpu::actor_ramp_80027f78(int32_t(asz) >> 2, *cam.area_record) : 0;
    static std::vector<PsxVert> verts;
    for (size_t i = 0; i < pose.part_count; ++i) {
        if (!pose.draw_enabled[i]) continue;
        const auto& part = mesh.model.parts[i];
        const uint32_t word = mesh.bindings[i].material_word;
        verts.assign(part.vertices.size(), PsxVert{});
        const auto vert = [&](uint8_t index) -> const PsxVert* {
            auto& pv = verts[index];
            if (!pv.done) {
                const auto& src = part.vertices[index];
                const auto w = l3::player_pose_transform_point(pose.world[i], {float(src.x), float(src.y), float(src.z)});
                pv = psx_project_vert({{w.x, w.y, w.z}});
            }
            return &pv;
        };
        for (const auto& tri : part.triangles) {
            std::array<const PsxVert*,4> v{{vert(tri.index[0]), vert(tri.index[1]), vert(tri.index[2]), nullptr}};
            v[3] = v[2];
            std::array<uint8_t,8> uv{};
            for (unsigned k = 0; k < 6; ++k) uv[k] = tri.uv[k];
            psx_emit_model_prim(v, 3, false, 2048, [&](const auto& sx, const auto& sy, uint16_t) {
                return l3::psxgpu::class20_packet_800289a0(colour, false, word, ramp, uv, sx, sy);
            });
        }
        for (const auto& quad : part.quads) {
            const std::array<const PsxVert*,4> v{{vert(quad.index[0]), vert(quad.index[1]), vert(quad.index[2]), vert(quad.index[3])}};
            psx_emit_model_prim(v, 4, false, 2048, [&](const auto& sx, const auto& sy, uint16_t) {
                return l3::psxgpu::class20_packet_800289a0(colour, true, word, ramp, quad.uv, sx, sy);
            });
        }
    }
    return true;
}

// One shadow of 0x8002CBDC: the centre (x, floor, z) projected raw with
// translation 0x1F800030 gives depth = SZ3 / 4 (cull above 0x1F800006 or
// below 48); corners at heading -+ half_angle (rsin/rcos 0x8007A060 /
// 0x8007A12C, radius r): P0 = c + r(sin, cos)(h - a), P1 = (h + a),
// P2 = 2c - P1, P3 = 2c - P0, projected with the shifted camera. The
// original adds r*sin >> (12 - shift) to the shifted centre; here the world
// offset r*sin >> 12 is shifted by psx_rtps (a rounding difference only).
void psx_emit_shadow(int16_t x, int16_t floor_y, int16_t z, int32_t radius, int32_t half_angle, uint16_t heading, uint16_t type,
                     const l3::ReferenceTables& refs) {
    if (!g_psx_camera || !g_psx_tr_1f800030 || !g_psx_ot.size()) return;
    auto gte = g_psx_camera->gte;
    for (int r = 0; r < 3; ++r) gte.control[5 + r] = uint32_t((*g_psx_tr_1f800030)[size_t(r)]);
    gte.data[0] = uint32_t(uint16_t(x)) | (uint32_t(uint16_t(floor_y)) << 16);
    gte.data[1] = uint32_t(uint16_t(z));
    const auto c = l3::source_gte_rtps_0180001(gte);
    if (c.status != l3::SourcePlayerProxyStatus::SourceBackedPartial) return;
    const int32_t depth = int32_t(c.depth) >> 2;
    const auto far = session_far_1f800006();
    if ((far && int32_t(*far) < depth) || depth < 48 || depth >= 577) return;
    const int32_t h = int32_t(heading & 0xFFFu);
    const auto offset = [&](int32_t angle, int32_t& ox, int32_t& oz) {
        ox = (l3::reference_rsin_8007a060(refs, angle) * radius) >> 12;
        oz = (l3::reference_rcos_8007a12c(refs, angle) * radius) >> 12;
    };
    int32_t x0, z0, x1, z1;
    offset(h - half_angle, x0, z0); offset(h + half_angle, x1, z1);
    const float fy = float(floor_y);
    const PsxVert p0 = psx_project_vert({{float(x + x0), fy, float(z + z0)}});
    const PsxVert p1 = psx_project_vert({{float(x + x1), fy, float(z + z1)}});
    const PsxVert p2 = psx_project_vert({{float(x - x1), fy, float(z - z1)}});
    const PsxVert p3 = psx_project_vert({{float(x - x0), fy, float(z - z0)}});
    psx_emit_model_prim({{&p0, &p1, &p2, &p3}}, 4, true, SIZE_MAX, [&](const auto& sx, const auto& sy, uint16_t) {
        return *l3::psxgpu::shadow_packet_8002cbdc(depth, type, sx, sy);
    }, size_t(depth >> 1));
}

// A class-0x80 sprite of 0x80029C18 (draw pass 0x80029B10, table
// 0x800898D0[0]) for flags without 0x20 (rotation) or 0x08 (flat colour):
// view = R * pos + TR (raw pos with 0x1F800030 at shift 0, else pos <<
// shift with the camera translation); drawn for view z in 192..far * 4;
// half size s = scale << shift; RTPT of (vx - s, vy - s), (vx + s, vy - s)
// and the centre (identity rotation, no translation): xy2 = 2c - xy1,
// xy3 = 2c - xy0; colour = DPCS(colour word) at the centre's IR0; uv (u, v),
// +31 across/down; CLUT/TPAGE from the material word; bucket vz >> 3.
void psx_emit_sprite_80029c18(const std::array<int16_t,3>& pos, uint16_t scale, uint8_t u, uint8_t v,
                              uint32_t material, uint32_t colour) {
    if (!g_psx_camera || !g_psx_tr_1f800030 || !g_psx_ot.size()) return;
    const auto& cam = *g_psx_camera;
    const uint8_t sh = cam.lod_1f800074 & 31;
    const auto R = [&](int r, int c) { const size_t k = size_t(r * 3 + c);
        const uint32_t w = cam.gte.control[k / 2]; return int64_t(int16_t(uint16_t(k & 1 ? w >> 16 : w))); };
    const int64_t p[3] = {int64_t(pos[0]) << sh, int64_t(pos[1]) << sh, int64_t(pos[2]) << sh};
    int32_t vw[3];
    for (int r = 0; r < 3; ++r) {
        const int64_t tr = sh ? int32_t(cam.gte.control[5 + r]) : (*g_psx_tr_1f800030)[size_t(r)];
        vw[r] = int32_t(tr + ((R(r, 0) * p[0] + R(r, 1) * p[1] + R(r, 2) * p[2]) >> 12));
    }
    const auto far = session_far_1f800006();
    if ((far && int32_t(*far) * 4 < vw[2]) || vw[2] < 192) return;
    const int32_t s = int32_t(scale) << sh;
    auto gte = cam.gte;
    gte.control[0] = 0x1000u; gte.control[1] = 0; gte.control[2] = 0x1000u; gte.control[3] = 0; gte.control[4] = 0x1000u;
    gte.control[5] = gte.control[6] = gte.control[7] = 0;
    const auto rtps = [&](int32_t x, int32_t y, PsxVert& out) {
        gte.data[0] = uint32_t(uint16_t(int16_t(x))) | (uint32_t(uint16_t(int16_t(y))) << 16);
        gte.data[1] = uint32_t(uint16_t(int16_t(vw[2])));
        const auto q = l3::source_gte_rtps_0180001(gte);
        out.done = true; out.ok = q.status == l3::SourcePlayerProxyStatus::SourceBackedPartial && q.depth != 0;
        out.sx = int16_t(uint16_t(q.screen_xy)); out.sy = int16_t(uint16_t(q.screen_xy >> 16)); out.sz = q.depth;
        out.ir0 = uint16_t(gte.data[8]);
    };
    PsxVert v0, v1, c;
    rtps(vw[0] - s, vw[1] - s, v0); rtps(vw[0] + s, vw[1] - s, v1); rtps(vw[0], vw[1], c);
    if (!v0.ok || !v1.ok || !c.ok) return;
    // The 3DS depth/xy extras: the world centre's (every corner shares its depth).
    const PsxVert centre3d = psx_project_vert({{float(pos[0]), float(pos[1]), float(pos[2])}});
    PsxVert v2 = c, v3 = c;
    v2.sx = int16_t(2 * c.sx - v1.sx); v2.sy = int16_t(2 * c.sy - v1.sy);
    v3.sx = int16_t(2 * c.sx - v0.sx); v3.sy = int16_t(2 * c.sy - v0.sy);
    for (PsxVert* q : {&v0, &v1, &v2, &v3}) { q->depth = centre3d.depth; q->nx = centre3d.nx; q->ny = centre3d.ny; }
    const uint32_t code = psx_depth_cue(colour, c.ir0);
    psx_emit_model_prim({{&v0, &v1, &v2, &v3}}, 4, true, SIZE_MAX, [&](const auto& sx, const auto& sy, uint16_t) {
        l3::psxgpu::PolyFt4 poly; poly.code_rgb = (code & 0x00FFFFFFu) | (colour & 0xFF000000u);
        const uint8_t u1 = uint8_t(u + 31), v1b = uint8_t(v + 31);
        const std::array<uint8_t,8> uv{{u, v, u1, v, u, v1b, u1, v1b}};
        for (size_t k = 0; k < 4; ++k) { poly.x[k] = sx[k]; poly.y[k] = sy[k]; poly.u[k] = uv[2 * k]; poly.v[k] = uv[2 * k + 1]; }
        poly.clut = uint16_t(material >> 16); poly.tpage = uint16_t(material);
        return poly;
    }, size_t(vw[2] >> 3));
}

// The scene class-40 actor through the OT (0x80028F90 -> 0x80029608).
// Visibility at the actor point work+0x14 (raw, not shifted): SZ3>>2 against
// 0x1F800006 (far), 48>>shift (near) and SX/SY windows -352..672/-136..888;
// flag 0x40 keeps an actor nearer than 0x1F800006 without the other tests.
// Colour +0x15E (BGR555) DPCS at that point's IR0; ramp 0x800C0DC0[(d/128)&31].
// Per part: rotation = sat16(R_cam * M_col >> 12) (MVMVA per column of the
// work+0x240 matrix), translation = TR_cam + (R_cam * work+0x180) >> 12, then
// RTPT of the raw mesh vertices; flat POLY_FT3/FT4, NCLIP > 0, bucket OTZ>>1.
// Holds (returns false) for +0x15E == 0 (per-part colours +0x186 not ported).
bool psx_emit_class40(const l3::SourceEventPhase5Bytes<1444>& work, const l3::ActorMeshResource& mesh,
                      const l3::SourceSceneActor40IntegerPose& pose,const l3::SourceSceneActor40Matrices& world) {
    if (!g_psx_actors || !g_psx_camera || !g_psx_ot.size()) return false;
    const auto& cam = *g_psx_camera;
    const auto rd16 = [&](size_t o) { return int16_t(uint16_t(work.raw[o] | (work.raw[o + 1] << 8))); };
    for (size_t o : {size_t(0), size_t(0x14), size_t(0x15), size_t(0x16), size_t(0x17), size_t(0x18), size_t(0x19), size_t(0x15e), size_t(0x15f)})
        if (!work.known[o]) return false;
    const uint16_t c15 = uint16_t(rd16(0x15e));
    if (c15 == 0) return false;
    ++g_class40_trace.calls;
    if (!g_psx_tr_1f800030) { ++g_class40_trace.held; g_class40_trace.reason = 1; return false; }
    // The actor point uses translation 0x1F800030 (ctc2 from 0x1F800030), not 0x1F80001C.
    auto gte = cam.gte;
    for (int r = 0; r < 3; ++r) gte.control[5 + r] = uint32_t((*g_psx_tr_1f800030)[size_t(r)]);
    gte.data[0] = (uint32_t(uint16_t(rd16(0x14)))) | (uint32_t(uint16_t(rd16(0x16))) << 16);
    gte.data[1] = uint32_t(uint16_t(rd16(0x18)));
    const auto p = l3::source_gte_rtps_0180001(gte);
    if (p.status != l3::SourcePlayerProxyStatus::SourceBackedPartial) return false;
    const int32_t depth = int32_t(p.depth) >> 2;
    g_class40_trace.depth = uint32_t(depth);
    const int16_t ax = int16_t(uint16_t(p.screen_xy)), ay = int16_t(uint16_t(p.screen_xy >> 16));
    const uint16_t air0 = uint16_t(gte.data[8]);
    const auto far = session_far_1f800006();
    const bool keep_near = (work.raw[0] & 0x40u) && far && depth < int32_t(*far);
    if (!keep_near) {
        if (far && int32_t(*far) < depth) { ++g_class40_trace.culled; g_class40_trace.reason = 2; return true; }
        if (depth < (48 >> (cam.lod_1f800074 & 31))) { ++g_class40_trace.culled; g_class40_trace.reason = 3; return true; }
        if (uint16_t(ax + 352) >= 1025u || uint16_t(ay + 136) >= 1025u) { ++g_class40_trace.culled; g_class40_trace.reason = 4; return true; }
    }
    const uint32_t colour = psx_depth_cue(l3::psxgpu::class20_colour_8002831c(c15), air0);
    const uint8_t ramp = cam.area_record ? l3::psxgpu::actor_ramp_80027f78(depth, *cam.area_record) : 0;
    const auto R = [&](int r, int c) { const size_t k = size_t(r * 3 + c);
        const uint32_t w = cam.gte.control[k / 2]; return int32_t(int16_t(uint16_t(k & 1 ? w >> 16 : w))); };
    const auto sat = [](int64_t v) { return int32_t(v < -32768 ? -32768 : v > 32767 ? 32767 : v); };
    static std::vector<PsxVert> verts;
    for (size_t i = 0; i < pose.part_count && i < mesh.model.parts.size(); ++i) {
        const auto& ip = pose.parts[i];
        if (!world.draw_enabled[i]) continue;
        ++g_class40_trace.parts;
        const auto M = [&](int r, int c) { const size_t o = size_t(r * 3 + c) * 2;
            return int32_t(int16_t(uint16_t(ip.matrix[o] | (ip.matrix[o + 1] << 8)))); };
        std::array<int32_t,9> C{};
        for (int c = 0; c < 3; ++c) for (int r = 0; r < 3; ++r)
            C[size_t(r * 3 + c)] = sat((int64_t(R(r, 0)) * M(0, c) + int64_t(R(r, 1)) * M(1, c) + int64_t(R(r, 2)) * M(2, c)) >> 12);
        std::array<int32_t,3> T{};
        for (int r = 0; r < 3; ++r)
            T[size_t(r)] = int32_t(cam.gte.control[5 + r]) + int32_t((int64_t(R(r, 0)) * ip.position[0] + int64_t(R(r, 1)) * ip.position[1] + int64_t(R(r, 2)) * ip.position[2]) >> 12);
        auto part_gte = cam.gte;
        part_gte.control[0] = uint32_t(uint16_t(C[0])) | (uint32_t(uint16_t(C[1])) << 16);
        part_gte.control[1] = uint32_t(uint16_t(C[2])) | (uint32_t(uint16_t(C[3])) << 16);
        part_gte.control[2] = uint32_t(uint16_t(C[4])) | (uint32_t(uint16_t(C[5])) << 16);
        part_gte.control[3] = uint32_t(uint16_t(C[6])) | (uint32_t(uint16_t(C[7])) << 16);
        part_gte.control[4] = uint32_t(int32_t(int16_t(C[8])));
        for (int r = 0; r < 3; ++r) part_gte.control[5 + r] = uint32_t(T[size_t(r)]);
        const auto& part = mesh.model.parts[i];
        const uint32_t word = mesh.bindings[i].material_word;
        verts.assign(part.vertices.size(), PsxVert{});
        const auto vert = [&](uint8_t index) -> const PsxVert* {
            auto& pv = verts[index];
            if (!pv.done) {
                pv.done = true;
                const auto& src = part.vertices[index];
                auto g = part_gte;
                g.data[0] = uint32_t(uint16_t(src.x)) | (uint32_t(uint16_t(src.y)) << 16);
                g.data[1] = uint32_t(uint16_t(src.z));
                const auto q = l3::source_gte_rtps_0180001(g);
                pv.ok = q.status == l3::SourcePlayerProxyStatus::SourceBackedPartial && q.depth != 0;
                pv.sx = int16_t(uint16_t(q.screen_xy)); pv.sy = int16_t(uint16_t(q.screen_xy >> 16)); pv.sz = q.depth;
                pv.ir0 = uint16_t(g.data[8]);
                // 3DS depth/position extra from the presented pose (world units).
                const auto w = l3::player_pose_transform_point(world.world[i], {float(src.x), float(src.y), float(src.z)});
                const auto e = world_vertex_uv(w.x, w.y, w.z);
                const C3D_FVec ve = Mtx_MultiplyFVec4(&g_frame_view, FVec4_New(e.x, e.y, e.z, 1.f));
                const C3D_FVec c = Mtx_MultiplyFVec4(&g_frame_projection, ve);
                const float inv = c.w != 0.f ? 1.f / c.w : 0.f;
                pv.depth = c.z * inv; pv.nx = c.x * inv; pv.ny = c.y * inv;
            }
            return &pv;
        };
        for (const auto& tri : part.triangles) {
            std::array<const PsxVert*,4> v{{vert(tri.index[0]), vert(tri.index[1]), vert(tri.index[2]), nullptr}};
            v[3] = v[2];
            std::array<uint8_t,8> uv{};
            for (unsigned k = 0; k < 6; ++k) uv[k] = tri.uv[k];
            psx_emit_model_prim(v, 3, false, SIZE_MAX, [&](const auto& sx, const auto& sy, uint16_t) {
                return l3::psxgpu::class20_packet_800289a0(colour, false, word, ramp, uv, sx, sy);
            });
        }
        for (const auto& quad : part.quads) {
            const std::array<const PsxVert*,4> v{{vert(quad.index[0]), vert(quad.index[1]), vert(quad.index[2]), vert(quad.index[3])}};
            psx_emit_model_prim(v, 4, false, SIZE_MAX, [&](const auto& sx, const auto& sy, uint16_t) {
                return l3::psxgpu::class20_packet_800289a0(colour, true, word, ramp, quad.uv, sx, sy);
            });
        }
    }
    g_class40_trace.reason = 0;
    return true;
}

// One E0 / effect mesh through the OT (0x8002A160 -> 0x8002A6E8): flat
// modulation & 0x02FFFFFF depth-cued per primitive (IR0 after vertex 2),
// NCLIP > 0, bucket AVSZ OTZ >> 1. CANDIDATE: work flags taken as 0 (no
// 0x40 two-sided / 0x08 no-cue / 0x80 ramp form); ramp from the mesh
// origin's SZ/4; the mesh tier is the caller's.
template<class Transform>
bool psx_emit_e0_mesh(const l3::SceneE0MeshResource& mesh, uint32_t modulation, const Transform& transform) {
    if (!g_psx_actors || !g_psx_camera || !g_psx_ot.size() || mesh.part.vertices.empty()) return false;
    const auto& cam = *g_psx_camera;
    static std::vector<PsxVert> verts;
    verts.assign(mesh.part.vertices.size(), PsxVert{});
    const auto vert = [&](uint8_t index) -> const PsxVert* {
        auto& pv = verts[index];
        if (!pv.done) {
            const auto p = transform(mesh.part.vertices[index]);
            pv = psx_project_vert({{float(p[0]), float(p[1]), float(p[2])}});
        }
        return &pv;
    };
    const auto* origin = vert(0);
    if (!origin->ok) return false;
    const uint16_t ramp = cam.area_record ? l3::psxgpu::e0_ramp_8002a3ec(0, int32_t(origin->sz) >> 2, *cam.area_record) : 0;
    for (const auto& tri : mesh.part.triangles) {
        std::array<const PsxVert*,4> v{{vert(tri.index[0]), vert(tri.index[1]), vert(tri.index[2]), nullptr}};
        v[3] = v[2];
        std::array<uint8_t,8> uv{};
        for (unsigned k = 0; k < 6; ++k) uv[k] = tri.uv[k];
        psx_emit_model_prim(v, 3, false, SIZE_MAX, [&](const auto& sx, const auto& sy, uint16_t ir0) {
            return l3::psxgpu::mesh_packet_8002a6e8(psx_depth_cue(modulation, ir0), false, mesh.material_word, ramp, uv, sx, sy);
        });
    }
    for (const auto& quad : mesh.part.quads) {
        const std::array<const PsxVert*,4> v{{vert(quad.index[0]), vert(quad.index[1]), vert(quad.index[2]), vert(quad.index[3])}};
        psx_emit_model_prim(v, 4, false, SIZE_MAX, [&](const auto& sx, const auto& sy, uint16_t ir0) {
            return l3::psxgpu::mesh_packet_8002a6e8(psx_depth_cue(modulation, ir0), true, mesh.material_word, ramp, quad.uv, sx, sy);
        });
    }
    ++g_psx_stats.e0_meshes;
    return true;
}

struct TerrainFaceStats { uint32_t drawn = 0, black = 0, skipped = 0, unsupported = 0, batches_unclassified = 0, depth_cued = 0, ramped = 0,
    cell_culled = 0, see_through = 0, off_screen = 0; uint32_t lod[3] = {0, 0, 0}; };
static TerrainFaceStats g_terrain_face_stats;
static uint32_t g_terrain_see_through_held = 0; // previous frame, set by draw_terrain_see_through

// faces == nullptr keeps the previous draw-everything behaviour.
// cells (when valid) drops quads whose cell 0x80021834 rejected this frame.
void draw_terrain(const l3::TerrainFaceCamera* faces = nullptr, uint8_t positive_mode = 0,
                  int32_t back_face_threshold = l3::kObservedArea1BackFaceThreshold,
                  const l3::TerrainCellVisibility* cells = nullptr) {
    g_terrain_face_stats = {};
    if (!use_uv_renderer()) {
        configure_texenv_0143();
        configure_terrain_attributes_0143();
        for (size_t first=0; first<g_terrain_vertex_count_0143;) {
            size_t n=std::min<size_t>(kDrawBatchVertices,g_terrain_vertex_count_0143-first);
            n-=n%3u; if(n==0)break;
            ++g_runtime_diag.draw_calls;
            g_submitted_vertices+=static_cast<uint32_t>(n);
            C3D_DrawArrays(GPU_TRIANGLES,(int)first,(int)n); first+=n;
        }
        draw_terrain_overlay();
        return;
    }

    if (!use_material_batches()) {
        configure_texenv_uv(false);
        configure_terrain_attributes_uv(g_terrain_vbo_uv);
        for (size_t first=0; first<g_terrain_vertex_count_uv;) {
            size_t n=std::min<size_t>(kDrawBatchVertices,g_terrain_vertex_count_uv-first);
            n-=n%3u; if(n==0)break;
            ++g_runtime_diag.draw_calls;
            g_submitted_vertices+=static_cast<uint32_t>(n);
            C3D_DrawArrays(GPU_TRIANGLES,(int)first,(int)n); first+=n;
        }
        draw_terrain_overlay();
        return;
    }

    for (auto& batch : g_terrain_batches) {
        const bool face_colors = faces && batch.indices && batch.colors;
        uint32_t previous_packet = 0, previous_negative = 0, ended_cell = UINT32_MAX;
        configure_terrain_attributes_uv(batch.vbo, face_colors ? batch.colors : nullptr);
        if (batch.texture_ready) C3D_TexBind(0,const_cast<C3D_Tex*>(&batch.texture));
        configure_texenv_uv(batch.texture_ready);
        batch.black_count = 0;
        batch.see_through_count = 0;
        if (faces && batch.indices) {
            // Original per-quad face test (0x80025900 / 0x80024F30 family
            // rules) with the 0x1F800008 camera; see terrain_visibility.h.
            const size_t q = batch.quads.size();
            size_t drawn = 0, black = 0, see = 0;
            // 16-bit indices: an oversized batch draws chunk by chunk with the
            // vertex/colour streams rebased; its black and see-through faces
            // join the main list there (CANDIDATE).
            constexpr size_t kChunkQuads = 65532u / 6u;
            const bool chunked = q > kChunkQuads;
            size_t chunk_base = 0, chunk_first_drawn = 0;
            const auto flush_chunk = [&] {
                if (drawn > chunk_first_drawn) {
                    configure_terrain_attributes_uv(batch.vbo + 6u * chunk_base, face_colors ? batch.colors + 18u * chunk_base : nullptr);
                    ++g_runtime_diag.draw_calls;
                    g_submitted_vertices += static_cast<uint32_t>(6u * (drawn - chunk_first_drawn));
                    C3D_DrawElements(GPU_TRIANGLES, int(6u * (drawn - chunk_first_drawn)), C3D_UNSIGNED_SHORT,
                                     batch.indices + 6u * chunk_first_drawn);
                }
                chunk_first_drawn = drawn;
            };
            for (size_t k = 0; k < q; ++k) {
                if (chunked && k - chunk_base == kChunkQuads) { flush_chunk(); chunk_base = k; }
                const auto& quad = batch.quads[k];
                if (cells && cells->valid) {
                    const auto& bits = quad.negative ? cells->negative_visible : cells->idx_visible;
                    if (quad.cell < bits.size() && !bits[quad.cell]) { ++g_terrain_face_stats.cell_culled; continue; }
                }
                // 0x800267AC: one descriptor LOD per IDX; 0x8002196C: per
                // negative cell from its centre depth (Mid without cell data).
                const bool neg_depth = quad.negative && cells && cells->valid && quad.cell < cells->negative_depth.size();
                const bool near_replay = neg_depth && cells->negative_depth[quad.cell] < 0x401;
                {
                    unsigned lod = 1u;
                    if (!quad.negative && cells && cells->valid && quad.cell < cells->idx_lod.size()) lod = cells->idx_lod[quad.cell];
                    if (neg_depth) lod = l3::terrain_lod_800267ac(cells->negative_depth[quad.cell]);
                    if (!(quad.lods & (1u << lod))) continue;
                    ++g_terrain_face_stats.lod[lod];
                }
                // 0x8002235C: a back face without bit 30 or 29 ends the cell's stream.
                if (near_replay && quad.cell == ended_cell) continue;
                const auto r = l3::classify_terrain_face(*faces, quad.x, quad.y, quad.z, quad.prefix,
                    quad.negative, positive_mode, back_face_threshold);
                if (face_colors) {
                    // Drawn faces take their depth-cued RGB/128; black and
                    // unsupported faces stay at unity.
                    const bool cue = r.face == l3::TerrainFace::Draw;
                    // Ramp step k selects the CLUT k palettes to the right; its
                    // fitted per-channel scale stands in for that palette.
                    const auto* ks = (cue && batch.ramp && r.ramp) ? &batch.ramp->scale_q12[r.ramp] : nullptr;
                    const auto scale = [&](unsigned c) { return ks ? float((*ks)[c]) / 4096.f : 1.f; };
                    const float cr = cue ? float(r.rgb & 255u) / 128.f * scale(0) : 1.f;
                    const float cg = cue ? float((r.rgb >> 8) & 255u) / 128.f * scale(1) : 1.f;
                    const float cb = cue ? float((r.rgb >> 16) & 255u) / 128.f * scale(2) : 1.f;
                    if (ks) ++g_terrain_face_stats.ramped;
                    float* c = batch.colors + 18u * k;
                    for (unsigned i = 0; i < 6u; ++i) { c[3*i] = cr; c[3*i+1] = cg; c[3*i+2] = cb; }
                    if (cue && r.rgb != 0x808080u) ++g_terrain_face_stats.depth_cued;
                }
                // Negative-cell faces (0x80021B14): drawn faces with a known
                // CLUT/TPAGE binding become packets; special (bit-7) cells
                // have none and stay 3D.
                // Cells with centre depth < 0x401 go through the near replay
                // renderer 0x8002235C (0x800221E0): the same packets from the
                // Near descriptor, but a back face without bit 30 or bit 29
                // ends the cell's stream. Special (bit-7) near cells use the
                // subdivider 0x80022A94 (unported) and stay 3D.
                if (quad.negative && r.face == l3::TerrainFace::Skip && r.mac0 <= 0 && !(quad.prefix & 0x40000000u)) {
                    if (near_replay && !(quad.prefix & 0x20000000u)) { ended_cell = quad.cell; ++g_psx_stats.near_stream_end; continue; }
                    if (!(quad.prefix & 0x10000000u)) previous_negative = 0;   // s1 / t1 = 0
                }
                if (near_replay && r.face == l3::TerrainFace::Draw) ++g_psx_stats.negative_near;
                if (g_psx_terrain && quad.negative && r.face == l3::TerrainFace::Draw) {
                    if (!(batch.key >> 32)) {
                        uint8_t ramp = 0;
                        if (cells && cells->valid && faces->area_record && quad.cell < cells->negative_depth.size())
                            ramp = l3::psxgpu::terrain_negative_ramp_8002196c(cells->negative_depth[quad.cell], *faces->area_record);
                        psx_emit_negative_face(quad, r, batch.material_word, ramp, previous_negative);
                        ++g_terrain_face_stats.drawn;
                        continue;
                    }
                    ++g_psx_stats.negative_3d;
                }
                // Positive drawn/black faces go out as 0x80026158 POLY_FT4
                // packets through the GP0 translator, unless the original
                // would subdivide them and the subdivider cannot project a midpoint.
                if (g_psx_terrain && !quad.negative && !(batch.key >> 32) &&
                    (r.face == l3::TerrainFace::Draw || r.face == l3::TerrainFace::Black)) {
                    std::optional<l3::TerrainSubdivision> sub;
                    const bool split = l3::psxgpu::terrain_needs_subdivision_8002602c(r.mac0, r.sx, r.sy);
                    if (split) sub = l3::terrain_subdivide_8002466c(*faces, quad.x, quad.y, quad.z, quad.uv, r);
                    if (!split || sub) {
                        psx_emit_terrain_face(quad, r, batch.material_word, faces->see_through_1f80007c, previous_packet,
                                              sub ? &*sub : nullptr);
                        if (r.face == l3::TerrainFace::Black) ++g_terrain_face_stats.black;
                        else { ++g_terrain_face_stats.drawn; if (r.see_through) ++g_terrain_face_stats.see_through; }
                        continue;
                    }
                    ++g_psx_stats.subdivide_fallback;
                }
                uint16_t* out = nullptr;
                switch (r.face) {
                case l3::TerrainFace::Draw:
                    // 0x1F80007C faces wait for draw_terrain_see_through.
                    if (r.see_through && !chunked) { out = batch.indices + 6u * (q - 1u - see++); ++g_terrain_face_stats.see_through; }
                    else out = batch.indices + 6u * drawn++;
                    ++g_terrain_face_stats.drawn; break;
                case l3::TerrainFace::Unsupported: out = batch.indices + 6u * drawn++; ++g_terrain_face_stats.unsupported; break;
                case l3::TerrainFace::Black:
                    out = chunked ? batch.indices + 6u * drawn++ : batch.indices + 6u * (q + black++);
                    ++g_terrain_face_stats.black; break;
                case l3::TerrainFace::Skip: ++g_terrain_face_stats.skipped; if (r.off_screen) ++g_terrain_face_stats.off_screen; break;
                }
                if (out) for (unsigned i = 0; i < 6u; ++i) out[i] = uint16_t(6u * (k - chunk_base) + i);
            }
            GSPGPU_FlushDataCache(batch.indices, q * 12u * sizeof(uint16_t));
            if (face_colors) GSPGPU_FlushDataCache(batch.colors, q * 18u * sizeof(float));
            batch.black_count = black;
            batch.see_through_count = see;
            if (chunked) { flush_chunk(); continue; }
            if (drawn) {
                ++g_runtime_diag.draw_calls;
                g_submitted_vertices += static_cast<uint32_t>(6u * drawn);
                C3D_DrawElements(GPU_TRIANGLES, int(6u * drawn), C3D_UNSIGNED_SHORT, batch.indices);
            }
            continue;
        }
        if (faces) ++g_terrain_face_stats.batches_unclassified;
        for (size_t first=0; first<batch.mid_vertex_count;) {
            size_t n=std::min<size_t>(kDrawBatchVertices,batch.mid_vertex_count-first);
            n-=n%3u; if(n==0)break;
            ++g_runtime_diag.draw_calls;
            g_submitted_vertices+=static_cast<uint32_t>(n);
            C3D_DrawArrays(GPU_TRIANGLES,(int)first,(int)n); first+=n;
        }
    }
    // Back faces the original fills with 0x2C010101.
    for (const auto& batch : g_terrain_batches) {
        if (!batch.black_count) continue;
        configure_terrain_attributes_uv(batch.vbo);
        if (batch.texture_ready) C3D_TexBind(0,const_cast<C3D_Tex*>(&batch.texture));
        configure_texenv_black_uv(batch.texture_ready);
        ++g_runtime_diag.draw_calls;
        g_submitted_vertices += static_cast<uint32_t>(6u * batch.black_count);
        C3D_DrawElements(GPU_TRIANGLES, int(6u * batch.black_count), C3D_UNSIGNED_SHORT,
                         batch.indices + 6u * batch.quads.size());
    }
    draw_terrain_overlay();
}

// Faces with 0x1F80007C (ABE) from the 0x80024F30 / 0x80025900 see-through
// rule, after the actors so Mega Man shows through. A textured semi-
// transparent PS1 primitive blends only its STP texels (retained alpha 128)
// with the TPAGE ABR; STP-0 texels stay opaque. Same two passes as the scene
// E0 plan. Without the retained STP mask (no texture, alpha gate off) the
// faces are drawn opaque as before. Original OT order among semi-transparent
// primitives is not reproduced (CANDIDATE).
void draw_terrain_see_through(const C3D_Mtx& projection, const C3D_Mtx& view) {
    g_terrain_see_through_held = 0;
    if (!use_material_batches()) return;
    psx_draw_ot(true);   // semi-transparent terrain packets, in OT order
    bool bound = false;
    for (const auto& batch : g_terrain_batches) {
        if (!batch.see_through_count) continue;
        if (!bound) {
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_u_projection, &projection);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_u_model_view, &view);
            bound = true;
        }
        configure_terrain_attributes_uv(batch.vbo, batch.colors);
        if (batch.texture_ready) C3D_TexBind(0, const_cast<C3D_Tex*>(&batch.texture));
        configure_texenv_uv(batch.texture_ready);
        const auto plan = l3::plan_scene_e0_material(0x02808080u, batch.material_word,
            alpha_requested(), batch.texture_ready, batch.texture_ready);
        const int count = int(6u * batch.see_through_count);
        const uint16_t* first = batch.indices + 6u * (batch.quads.size() - batch.see_through_count);
        if (plan.status != l3::SceneE0MaterialPlanStatus::Ready || !plan.semi_transparent) {
            g_terrain_see_through_held += uint32_t(batch.see_through_count);
            ++g_runtime_diag.draw_calls;
            g_submitted_vertices += uint32_t(count);
            C3D_DrawElements(GPU_TRIANGLES, count, C3D_UNSIGNED_SHORT, first);
            continue;
        }
        for (size_t pass_index = 0; pass_index < plan.pass_count; ++pass_index) {
            const auto& pass = plan.passes[pass_index];
            const bool stp = pass.texels == l3::SceneE0TexelPass::StpOnly;
            C3D_AlphaTest(true, stp ? GPU_EQUAL : GPU_GREATER, 128);
            const bool quarter = pass.source == l3::SceneE0BlendFactor::Quarter;
            C3D_BlendingColor(quarter ? 0x40404040u : 0x80808080u);
            const auto factor = [](l3::SceneE0BlendFactor value) -> GPU_BLENDFACTOR {
                switch (value) { case l3::SceneE0BlendFactor::Zero: return GPU_ZERO;
                case l3::SceneE0BlendFactor::One: return GPU_ONE;
                default: return GPU_CONSTANT_ALPHA; }
            };
            C3D_AlphaBlend(pass.equation == l3::SceneE0BlendEquation::DestinationMinusSource ?
                GPU_BLEND_REVERSE_SUBTRACT : GPU_BLEND_ADD, GPU_BLEND_ADD,
                factor(pass.source), factor(pass.destination), GPU_ONE, GPU_ZERO);
            C3D_DepthTest(true, GPU_GEQUAL, stp ? GPU_WRITE_COLOR : GPU_WRITE_ALL);
            ++g_runtime_diag.draw_calls;
            g_submitted_vertices += uint32_t(count);
            C3D_DrawElements(GPU_TRIANGLES, count, C3D_UNSIGNED_SHORT, first);
        }
    }
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
    C3D_BlendingColor(0); C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
    C3D_AlphaTest(alpha_requested(), GPU_GREATER, 0);
}

// Title screen and menu (ROCK_NEO front end 0x80013420, frontend_title.cpp)
// before the game starts. The 2D packets go through the GP0 translator with
// the title pages from DEMO_DAT (materials/frontend.l3mc). Not ported yet
// (FRONTEND_TITLE.md): the ruin/Servbot scene behind the logo, the fades
// (0x80017C30: requests are logged, the fade counter reads 0), title sounds,
// CONTINUE / OPTION and the attract demo, which return to the title.
// Diagnostic: the top framebuffer (BGR8, 240x400 column-major) to the SD
// card, so an unattended Azahar run can be looked at afterwards.
void dump_top_framebuffer(const char* tag, uint32_t frame) {
    u16 w = 0, h = 0;
    const u8* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &w, &h);
    if (!fb || !w || !h) return;
    // The GPU wrote it: drop stale CPU cache lines before reading.
    GSPGPU_InvalidateDataCache(const_cast<u8*>(fb), u32(w) * h * 3u);
    char path[128];
    std::snprintf(path, sizeof(path), "sdmc:/3ds/Legends3DS/shot_%s_%05lu_%ux%u.bgr", tag, (unsigned long)frame, unsigned(w), unsigned(h));
    if (FILE* f = std::fopen(path, "wb")) { std::fwrite(fb, 1, size_t(w) * h * 3u, f); std::fclose(f); }
}

// The title Servbot parade (docs/research_01516/FRONTEND_TITLE.md): the
// DEMO_DAT.EBD class-20 model, scripts and camera from servbots.l3ts, drawn
// through the class-20 OT path into the scene OT that 0x800137D4 splices
// into front-end entry 32 ahead of the logo.
struct TitleServbotScene {
    l3::EbdDirectory ebd;
    l3::TitleServbotScripts scripts;
    l3::ReferenceTables refs;
    l3::TerrainFaceCamera camera;
    l3::TitleServbotParade parade;
    std::shared_ptr<const l3::ActorMeshResource> mesh;
    std::shared_ptr<const l3::ActorAnimationBank> bank;
    std::array<l3::ImportedActorInstance, 16> actors;
    std::array<bool, 16> drawn{};
};

std::unique_ptr<TitleServbotScene> load_title_servbot_scene() {
    auto s = std::make_unique<TitleServbotScene>();
    s->ebd = l3::load_l3ebd_directory(read_binary(data_path("frontend/title.l3ebd")), true);
    s->scripts = l3::load_title_servbot_scripts(read_binary(data_path("frontend/servbots.l3ts")));
    if (!s->scripts.camera) throw std::runtime_error("servbots.l3ts has no camera block");
    s->refs = l3::load_l3reference(read_binary(data_path("reference.l3ref")), true);
    const auto rows = l3::find_ebd_entries(s->ebd, 0x20, 0);
    if (rows.size() != 1) throw std::runtime_error("title.l3ebd: expected one class 0x20/0 row");
    s->mesh = std::make_shared<const l3::ActorMeshResource>(l3::decode_ebd_actor_mesh(s->ebd, rows[0]));
    static constexpr uint8_t kRequests[] = {0, 1, 2, 9};   // the scripts' command-5 requests
    s->bank = std::make_shared<const l3::ActorAnimationBank>(l3::decode_ebd_actor_animation_bank(
        s->ebd, rows[0], *s->mesh, kRequests, sizeof(kRequests), 256 * 1024));
    const auto pose = l3::decode_ebd_actor_pose(s->ebd, rows[0], *s->mesh, 0, 0);
    // 0x80038370 (cooked) -> 0x80037FB4: the camera words at 0x1F800008.
    const auto& c = *s->scripts.camera;
    const auto view = l3::source_gameplay_camera_80037fb4(s->refs, c.target, c.distance, c.yaw, c.pitch, 0, 0);
    s->camera = l3::make_terrain_face_camera(view.camera_1f800008, nullptr);
    s->camera.screen_x_min = -40; s->camera.screen_width = 400;   // 400-px top screen
    for (size_t i = 0; i < s->actors.size(); ++i) {
        auto& a = s->actors[i];
        a.original_pool_slot = i; a.source_class = 0x20; a.subtype = 0; a.row = uint32_t(rows[0]);
        a.floor_query_required = false; a.pose_selected_by_retail_state = true;
        a.resource = s->mesh; a.animation_bank = s->bank; a.pose = pose;
        a.animation_cursor = l3::actor_sequence_begin(0, pose.sequencing_record);
    }
    return s;
}

// One update of the parade inside 0x800137D4's order: the spawner, then the
// draw (0x80028DE0) of what the previous callbacks left, then the class
// callbacks (0x80031AA4) and their animation requests (0x800322A8/0x80032488).
void step_title_servbots(TitleServbotScene& s, uint8_t frontend_state, int16_t fade,
                         l3::SourceAudioQueue& audio) {
    l3::TitleServbotFrame out;
    l3::title_servbot_spawn_80015428(s.parade, frontend_state, fade, out);
    for (size_t i = 0; i < s.actors.size(); ++i) {
        const auto& slot = s.parade.slots[i];
        // Work +0 bit 1 (set by the init) gates the draw: a slot spawned this
        // update is not drawn yet. CANDIDATE: the draw path's own tests.
        s.drawn[i] = slot.active && slot.state != 0;
        if (!s.drawn[i]) continue;
        auto& a = s.actors[i];
        a.source_origin = slot.raw; a.heading = uint16_t(slot.heading & 0xFFF); a.raw_scale = slot.scale;
    }
    l3::title_servbot_update_800153ec(s.parade, s.scripts, s.refs, out);
    for (const uint8_t id : out.sounds) (void)l3::enqueue_source_audio_8001a008(audio, id, 0, 0);
    for (size_t i = 0; i < s.actors.size(); ++i) {
        const auto& slot = s.parade.slots[i];
        auto& a = s.actors[i];
        if (!slot.active || slot.anim_ac == 0xFF || !a.pose || !a.animation_cursor) continue;
        if (out.animation_restart[i]) (void)l3::actor_animation_reset(*s.bank, slot.anim_ac, *a.pose, *a.animation_cursor);
        else (void)l3::actor_animation_step(*s.bank, *a.pose, *a.animation_cursor);
    }
}

// Pre-title narration, ST01 event 71 (docs/research_01516/INTRO_EVENT71.md):
// the event handler 0x8010049C and the C0 text crawl 0x801008C0, which the
// area loader spawns on the event's first tick (oracle), and the background
// layers (0x80022FD4 at stage init, 0x80023144 per update, driven by the
// record callback 0x801002E4), and the narration XA the phase-1 command
// 0x2000001E plays (started the tick after; oracle: LBA 121149 at timeline
// tick 1, i.e. 34 sectors = 6.8 ticks of stream by then; while it plays,
// ticks follow its DSP position, as in the opening), and the airship (class
// 0x20/0x0A, 0x8010080C) seen through the static scene camera. Not ported
// yet: the Start skip 0x8001DE84 and the camera program's fog.
void run_intro_event71(bool scripted) {
    const auto path = data_path("materials/intro.l3mc");
    if (FILE* present = std::fopen(path.c_str(), "rb")) std::fclose(present);
    else { boot_log(MML_BOOT_DATA, "INTRO_EVENT71=0 intro.l3mc absent"); return; }
    const auto cache = l3::load_l3material_cache(read_binary(path), true);
    for (const auto& e : cache.entries) {
        if (!e.resolved) continue;
        GpuMaterial m; m.material_word = e.material_word; g_frontend_materials.push_back(m);
        auto& owned = g_frontend_materials.back(); owned.texture_ready = upload_material_texture(&e, owned.texture);
    }
    psx_resolver_reset();
    l3::SourceBgLayers layers{};
    std::optional<std::array<uint8_t,40>> area_record;   // L3BG v3: ST01 0x80100DA8[0] (fog toward 0x404040)
    {
        l3::SourceBgProfile bg;
        bool bg_ready = false;
        try {
            const auto bytes = read_binary(data_path("intro_bg.l3bg"), l3::kSourceBgProfileBytes + 40);
            bg_ready = l3::load_source_bg_profile(bytes, bg);
            area_record = l3::source_bg_area_record(bytes);
        }
        catch (const std::exception& error) { boot_log(MML_BOOT_DATA, error.what()); }
        if (bg_ready) l3::init_source_bg_layers_80022fd4(bg, layers);
        boot_log(MML_BOOT_DATA, bg_ready ? "INTRO_BG=1 intro_bg.l3bg" : "INTRO_BG=0 intro_bg.l3bg absent or rejected");
    }
    NativeXaAudio xa;
    { char xa_path[256]; std::snprintf(xa_path, sizeof(xa_path), "%saudio/intro_xa.l3xa", kDataRoot);
      const bool ready = xa.open(xa_path);
      char line[160]; std::snprintf(line, sizeof(line), "INTRO_XA=%u intro_xa.l3xa %s", unsigned(ready), xa.error());
      boot_log(MML_BOOT_DATA, line); }
    bool xa_clock_bound = false, xa_start_pending = false; uint64_t xa_clock_frames = 0, xa_clock_remainder = 0;
    // The airship: ST01_00.EBD class 0x20/0x0A, the scene camera of program
    // 0x80100F30 (0x20: shift 0; 0x10: target 0; 0x11: yaw 0, pitch 0,
    // distance 2000), drawn like the title's class-0x20 Servbots.
    struct IntroAirship {
        l3::EbdDirectory ebd; l3::ReferenceTables refs; l3::TerrainFaceCamera camera;
        std::shared_ptr<const l3::ActorMeshResource> mesh;
        std::shared_ptr<const l3::ActorAnimationBank> bank;
        l3::ImportedActorInstance actor;
    };
    std::unique_ptr<IntroAirship> airship;
    try {
        auto a = std::make_unique<IntroAirship>();
        a->ebd = l3::load_l3ebd_directory(read_binary(data_path("intro/intro.l3ebd")), true);
        // The pose unpacker reads a fixed 32-word window; ST01_00's only pose
        // starts 28 bytes before the end of the EBD, so on the PS1 the window
        // runs into whatever RAM follows. The two parts use the first 14 bytes
        // (real data); the zero tail stands in for the unused remainder.
        a->ebd.source_payload.resize(a->ebd.source_payload.size() + l3::kActorPackedPoseBytes);
        a->refs = l3::load_l3reference(read_binary(data_path("reference.l3ref")), true);
        const auto rows = l3::find_ebd_entries(a->ebd, 0x20, 0x0A);
        if (rows.size() != 1) throw std::runtime_error("intro.l3ebd: expected one class 0x20/0x0A row");
        a->mesh = std::make_shared<const l3::ActorMeshResource>(l3::decode_ebd_actor_mesh(a->ebd, rows[0]));
        static constexpr uint8_t kRequests[] = {0};   // 0x800322A8(a0, 0, 0)
        a->bank = std::make_shared<const l3::ActorAnimationBank>(l3::decode_ebd_actor_animation_bank(
            a->ebd, rows[0], *a->mesh, kRequests, sizeof(kRequests), 256 * 1024));
        const auto pose = l3::decode_ebd_actor_pose(a->ebd, rows[0], *a->mesh, 0, 0);
        const auto view = l3::source_gameplay_camera_80037fb4(a->refs, {{0, 0, 0}}, 2000, 0, 0, 0, 0);
        a->camera = l3::make_terrain_face_camera(view.camera_1f800008, area_record ? &*area_record : nullptr);
        a->camera.screen_x_min = -40; a->camera.screen_width = 400;   // 400-px top screen
        auto& actor = a->actor;
        actor.original_pool_slot = 0; actor.source_class = 0x20; actor.subtype = 0x0A; actor.row = uint32_t(rows[0]);
        actor.floor_query_required = false; actor.pose_selected_by_retail_state = true;
        actor.resource = a->mesh; actor.animation_bank = a->bank; actor.pose = pose;
        actor.animation_cursor = l3::actor_sequence_begin(0, pose.sequencing_record);
        actor.heading = l3::kSourceIntroAirshipHeading; actor.raw_scale = l3::kSourceIntroAirshipScale;
        if (actor.pose && actor.animation_cursor) (void)l3::actor_animation_reset(*a->bank, 0, *actor.pose, *actor.animation_cursor);
        airship = std::move(a);
        boot_log(MML_BOOT_DATA, "INTRO_AIRSHIP=1 intro.l3ebd class 0x20/0x0A");
    } catch (const std::exception& error) {
        char line[160]; std::snprintf(line, sizeof(line), "INTRO_AIRSHIP=0 %s", error.what());
        boot_log(MML_BOOT_DATA, line);
    }
    l3::SourceIntroAirship ship;
    bool ship_spawned = false;
    boot_log(MML_BOOT_DATA, "INTRO_EVENT71=1 crawl 0x801008C0, event 0x8010049C, BG 0x80023144, XA 0x2000001E, airship 0x8010080C");
    l3::SourceFadeContext fade;
    for (size_t i : {8u, 9u, 10u, 11u}) { fade.work_80098a68.raw[i] = 0; fade.work_80098a68.known[i] = 1; }
    l3::SourceFadeSchedulerIntentQueue fade_intents; fade_intents.initialized = true;
    l3::SourceFadeCallbackState fade_callback;
    std::optional<l3::SourceFadeStartupProfile> fade_profile;
    try { fade_profile = l3::load_source_fade_startup_profile(read_binary(data_path("source_fade.l3fd"), 4096)); }
    catch (const std::exception& error) { boot_log(MML_BOOT_DATA, error.what()); }
    constexpr uint8_t kEndpointHold1f800001 = 2;
    l3::SourceIntroEvent71State event;
    l3::SourceC0Work crawl; crawl.raw[8] = 0; crawl.known[8] = 1;
    bool crawl_live = true;
    std::vector<l3::FrontendPacket> packets;
    l3::GameplayClock clock;
    u64 last_tick = svcGetSystemTick();
    uint32_t tick = 0;
    bool skipped = false;
    consoleClear();   // loaders above print NEG/IDX lines; the bottom screen stays blank here
    while (aptMainLoop() && !event.done) {
        hidScanInput();
        if (scripted) { u32 down = 0, held = 0, up = 0; circlePosition cp{}; if (!diagnostic_autoplay_frame(down, held, up, cp)) break; }
        // 3DS QoL (not in the original event 71): Start skips to the title.
        else if (hidKeysDown() & KEY_START) { skipped = true; break; }
        const u64 now = svcGetSystemTick();
        uint64_t elapsed_us = (now - last_tick) / CPU_TICKS_PER_USEC;
        last_tick = now;
        xa.pump();
        if (xa.observation().playing) {   // 1260 frames (37800 / 30) per tick
            const uint64_t position = xa.position_frames();
            if (xa_clock_bound && position >= xa_clock_frames) {
                xa_clock_remainder += (position - xa_clock_frames) * 1000000u;
                elapsed_us = xa_clock_remainder / 37800u; xa_clock_remainder %= 37800u;
            }
            xa_clock_bound = true; xa_clock_frames = position;
        } else xa_clock_bound = false;
        clock.advance(elapsed_us, false);
        while (!event.done && clock.consume()) {
            const int16_t busy = int16_t(uint16_t(fade.work_80098a68.raw[10] | (fade.work_80098a68.raw[11] << 8)));
            const uint8_t phase = event.phase;
            const auto step = l3::step_source_intro_event71_8010049c(event, busy, &layers);
            if (step.fade_type) {
                const auto started = l3::consume_source_fade_startup_80017c30_mode0(fade, fade_profile ? &*fade_profile : nullptr, &fade_intents, step.fade_type);
                hardware_test_trace("# intro_fade,tick=%lu,type=%u,status=%u", (unsigned long)tick, unsigned(step.fade_type), unsigned(started.status));
            }
            if (xa_start_pending) {
                xa_start_pending = false;
                const bool started = xa.start();
                hardware_test_trace("# intro_xa_start,tick=%lu,command=2000001e,xa_started=%u,%s", (unsigned long)tick, unsigned(started), xa.error());
            }
            if (step.cd_command) xa_start_pending = true;
            // The constructor (phase 4, 0x80100400) spawns the airship; its
            // class update runs after the event in the same tick.
            if (step.fade_type == 2) ship_spawned = true;
            if (ship_spawned && airship) {
                l3::update_source_intro_airship_8010080c(ship, step.airship_action1);
                auto& actor = airship->actor;
                actor.source_origin = ship.position;
                if (actor.pose && actor.animation_cursor) (void)l3::actor_animation_step(*airship->bank, *actor.pose, *actor.animation_cursor);
            }
            // 0x80023144 after the event update; 40 px each side widen it to
            // the 400-px top screen (port presentation; the layers wrap).
            const auto bg_update = l3::update_source_bg_layers_80023144(layers);
            packets = l3::draw_source_bg_layers_80023144(layers, 40);
            std::reverse(packets.begin(), packets.end());   // AddPrim prepends: last added draws first
            // Oracle: black (stage loading) until the type-2 fade-in of phase 4.
            const bool visible = event.phase >= 5;
            if (!visible) packets.clear();
            if (bg_update.camera_held && tick == 0) hardware_test_trace("# intro_bg,camera_layers_held=%u", unsigned(bg_update.camera_held));
            if (crawl_live) {
                const auto frame = l3::update_source_intro_crawl_801008c0(crawl);
                if (visible) for (size_t i = 0; i < frame.count; ++i) packets.push_back(l3::source_intro_crawl_packet_80100a70(frame.strips[i]));
                if (frame.released) crawl_live = false;
            }
            if (fade_intents.count && !fade_callback.running)
                (void)l3::acknowledge_source_fade_scheduler_intent(fade, fade_intents, fade_callback, kEndpointHold1f800001);
            else if (fade_callback.running)
                (void)l3::advance_source_fade_callback(fade, fade_callback, kEndpointHold1f800001);
            if (phase != event.phase || tick % 300u == 0u)
                hardware_test_trace("# intro_event71,tick=%lu,phase=%u,timeline=%lu,crawl_scroll=%d,packets=%lu,fade_busy=%d,bg_x=%d:%d:%d:%d",
                    (unsigned long)tick, unsigned(event.phase), (unsigned long)event.timeline_ticks,
                    int(int16_t(uint16_t(crawl.raw[0x1A] | (crawl.raw[0x1B] << 8)))), (unsigned long)packets.size(), int(busy),
                    int(layers[0].x), int(layers[1].x), int(layers[2].x), int(layers[3].x));
            if (ship_spawned && (phase != event.phase || tick % 300u == 0u))
                hardware_test_trace("# intro_airship,tick=%lu,sub=%u,x=%d,y=%d,z=%d,released=%u",
                    (unsigned long)tick, unsigned(ship.sub), int(ship.position[0]), int(ship.position[1]), int(ship.position[2]), unsigned(ship.released));
            ++tick;
        }
        (void)acquire_gpu_frame("intro");
        C3D_RenderTargetClear(g_top_target, C3D_CLEAR_ALL, kClearColor, 0);
        if (!C3D_FrameDrawOn(g_top_target)) throw std::runtime_error("intro: C3D_FrameDrawOn rejected");
        psx_begin_frame();
        C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
        const bool xy = g_psx_xy_from_gte; g_psx_xy_from_gte = true;
        // Three walks, as the title: screen entries 35..33 (background), the
        // spliced scene OT (the airship), then entries 32..30 (crawl).
        const auto add_packets = [&](bool behind_scene) {
            for (const auto& fp : packets) {
                if ((fp.bucket > 32) != behind_scene) continue;
                const uint32_t packet = g_psx_prims.allocate(fp.length, 12);
                for (unsigned k = 0; k < fp.length; ++k) g_psx_prims.payload(packet)[k] = fp.words[k];
                float* extra = reinterpret_cast<float*>(g_psx_prims.payload(packet) + fp.length);
                for (unsigned k = 0; k < 12; ++k) extra[k] = 0.f;
                g_psx_ot.add_prim(g_psx_prims, fp.bucket, packet);
            }
        };
        add_packets(true);
        psx_draw_ot(false, true);
        g_psx_prims.clear(); g_psx_ot.clear_r(kPsxOtBuckets);
        if (airship && ship.initialized && !ship.released && event.phase >= 5) {
            g_psx_camera = airship->camera;
            (void)psx_emit_class20(airship->actor, l3::build_imported_actor_pose_matrices(airship->actor));
            psx_draw_ot(false, true);
            g_psx_camera.reset();
            g_psx_prims.clear(); g_psx_ot.clear_r(kPsxOtBuckets);
        }
        add_packets(false);
        psx_draw_ot(false, true);
        g_psx_prims.clear(); g_psx_ot.clear_r(kPsxOtBuckets);
        g_psx_xy_from_gte = xy;
        draw_source_fade_uv(l3::describe_source_fade_presentation(fade));
        C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
        submit_gpu_frame();
    }
    hardware_test_trace("# intro_event71_end,tick=%lu,done=%u,skipped=%u,xa_frames=%llu", (unsigned long)tick, unsigned(event.done),
        unsigned(skipped), (unsigned long long)xa.position_frames());
    xa.close();
    (void)acquire_gpu_frame("intro release"); submit_gpu_frame(false);
    require_gpu_idle_for_release();
    for (auto& m : g_frontend_materials) release_gpu_texture(m.texture, m.texture_ready);
    std::vector<GpuMaterial>().swap(g_frontend_materials);
    psx_resolver_reset();
}

// Title attract scene, ST07 event 10 (docs/research_01516/ATTRACT_EVENT10.md):
// the handler on the shared scene runtime (attract.l3cs), the ST07 terrain of
// the area each shot requests (areas 1-4; area 0 is the exterior), the
// background layers (re-initialised by each area load, as the stage init
// 0x801000B0 does), the XA of 0x20000005 and the Gesellschaft (class 0x20 /
// 0x0B variant 0, 0x80102B28: spawned by the phase-0 record 0x80105B8C at its
// position, scale (512, 512, 512), animation request 0; it lives in the
// exterior area). ST00's terrain is released while it plays; restore()
// rebuilds it. The Servbots (class 0x20/0x00, 0x8010205C) of every interior
// shot: the callbacks' record lists, their behaviours 0x8010663C[id]; the
// bridge's static classes 0x28 (Tron) / 0x2B (Bon) and Teisel (class 0x40 /
// 0x0B with his face, drawn through the class-0x20 path). Not ported yet: the
// shot-2:0 objects, shadows 0x8002C8CC, fade 20, the areas' fog/depth cue.
void run_attract_event10(bool scripted, const std::function<void()>& restore) {
    l3::SourceScenePackage package;
    l3::SourceAttractProfile profile;
    l3::SourceBgProfile bg;
    l3::RuntimeMap map;
    l3::St00RenderSource render;
    l3::ReferenceTables refs;
    l3::SourceSceneViewProfile view_profile;
    try {
        if (!l3::load_source_scene_package(read_binary(data_path("attract/attract.l3cs"), l3::kSourceScenePackageMaxBytes), package) ||
            !l3::bind_source_attract_profile(package, profile))
            throw std::runtime_error("attract.l3cs absent or rejected");
        if (!l3::load_source_bg_profile(read_binary(data_path("attract/attract_bg.l3bg"), l3::kSourceBgProfileBytes + 40), bg))
            throw std::runtime_error("attract_bg.l3bg rejected");
        const auto map_bytes = read_binary(data_path("attract/st07.l3map"));
        const auto render_bytes = read_binary(data_path("attract/st07.l3render"));
        map = l3::load_l3map(map_bytes, true);
        render = l3::load_l3render(render_bytes, true);
        // The stage init's IDX seeds (raw6 = 1 in ST07): without them every
        // cell picks the empty +8 contact list and floor queries fail.
        const auto init = l3::load_map_initialization(read_binary(data_path("attract/st07.l3init"), l3::kMapInitializationMaxFileBytes), true);
        (void)l3::apply_map_initialization(map, render, init, l3::crc32(map_bytes.data(), map_bytes.size()),
                                           l3::crc32(render_bytes.data(), render_bytes.size()));
        refs = l3::load_l3reference(read_binary(data_path("reference.l3ref")), true);
        view_profile = l3::load_source_scene_view_profile(read_binary(data_path("source_scene_view.l3sv"), l3::kSourceSceneViewProfileBytes));
    } catch (const std::exception& error) {
        char line[160]; std::snprintf(line, sizeof(line), "ATTRACT_EVENT10=0 %s", error.what());
        boot_log(MML_BOOT_DATA, line);
        return;
    }
    log_stack_depth("attract_load");
    // The cast's EBD and the Gesellschaft.
    l3::EbdDirectory cast;
    std::shared_ptr<const l3::ActorMeshResource> ship_mesh;
    std::shared_ptr<const l3::ActorAnimationBank> ship_bank;
    l3::ImportedActorInstance ship;
    bool ship_ready = false, ship_live = false;
    try {
        cast = l3::load_l3ebd_directory(read_binary(data_path("attract/attract.l3ebd")), true);
        const auto rows = l3::find_ebd_entries(cast, 0x20, 0x0B);
        const auto* record = [&]() -> const l3::SourceSceneSpawnRecord* {
            for (const auto& r : package.spawns) if (r.token == 0x80105B8Cu) return &r;
            return nullptr; }();
        if (rows.size() != 1 || !record) throw std::runtime_error("attract: ship row or spawn record missing");
        ship_mesh = std::make_shared<const l3::ActorMeshResource>(l3::decode_ebd_actor_mesh(cast, rows[0]));
        static constexpr uint8_t kRequests[] = {0};   // 0x800322A8(a0, 0, 0)
        ship_bank = std::make_shared<const l3::ActorAnimationBank>(l3::decode_ebd_actor_animation_bank(
            cast, rows[0], *ship_mesh, kRequests, sizeof(kRequests), 256 * 1024));
        const auto pose = l3::decode_ebd_actor_pose(cast, rows[0], *ship_mesh, 0, 0);
        ship.original_pool_slot = 0; ship.source_class = 0x20; ship.subtype = 0x0B; ship.row = uint32_t(rows[0]);
        ship.floor_query_required = false; ship.pose_selected_by_retail_state = true;
        ship.resource = ship_mesh; ship.animation_bank = ship_bank; ship.pose = pose;
        ship.animation_cursor = l3::actor_sequence_begin(0, pose.sequencing_record);
        // rec[12..17]: the 0x8001E968 position; 0x80102B5C: +0x158 = 0x0200 x3.
        const auto rd = [&](size_t o) { return int16_t(uint16_t(record->bytes[o] | (record->bytes[o + 1] << 8))); };
        ship.source_origin = {{rd(12), rd(14), rd(16)}};
        ship.raw_scale = {{512, 512, 512}}; ship.heading = 0;
        ship_ready = true;
    } catch (const std::exception& error) {
        char line[160]; std::snprintf(line, sizeof(line), "ATTRACT_SHIP=0 %s", error.what());
        boot_log(MML_BOOT_DATA, line);
    }
    // The Servbot (class 0x20/0x00) with every request the records use.
    struct LiveServbot { l3::SourceAttractServbot logic; l3::ImportedActorInstance actor; bool needs_floor = true, shadow = false; };
    std::vector<LiveServbot> servbots;
    std::shared_ptr<const l3::ActorMeshResource> servbot_mesh;
    std::shared_ptr<const l3::ActorAnimationBank> servbot_bank;
    std::optional<l3::ActorPoseResource> servbot_pose;
    size_t servbot_row = 0;
    try {
        const auto rows = l3::find_ebd_entries(cast, 0x20, 0x00);
        if (rows.size() != 1 || profile.records.size() < 29 || profile.servbot_behaviours.size() < 25)
            throw std::runtime_error("attract: Servbot row, records or behaviours missing");
        servbot_row = rows[0];
        servbot_mesh = std::make_shared<const l3::ActorMeshResource>(l3::decode_ebd_actor_mesh(cast, rows[0]));
        static constexpr uint8_t kRequests[] = {0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 0x10, 0x11, 0x12, 0x13, 0x14};
        servbot_bank = std::make_shared<const l3::ActorAnimationBank>(l3::decode_ebd_actor_animation_bank(
            cast, rows[0], *servbot_mesh, kRequests, sizeof(kRequests), 512 * 1024));
        servbot_pose = l3::decode_ebd_actor_pose(cast, rows[0], *servbot_mesh, 0, 0);
    } catch (const std::exception& error) {
        servbot_mesh.reset();
        char line[160]; std::snprintf(line, sizeof(line), "ATTRACT_SERVBOT=0 %s", error.what());
        boot_log(MML_BOOT_DATA, line);
    }
    // The bridge's static cast, classes 0x28 / 0x2B.
    struct CastClass { std::shared_ptr<const l3::ActorMeshResource> mesh; std::shared_ptr<const l3::ActorAnimationBank> bank;
                       std::optional<l3::ActorPoseResource> pose; size_t row = 0; };
    std::array<CastClass,2> cast_classes{};   // [0] 0x28, [1] 0x2B
    struct LiveStatic { l3::SourceAttractStatic logic; l3::ImportedActorInstance actor; size_t kind = 0; bool needs_floor = true; };
    std::vector<LiveStatic> statics;
    for (size_t k = 0; k < 2; ++k) try {
        const uint8_t cls = k ? 0x2B : 0x28, request = k ? 0 : 19;
        const auto rows = l3::find_ebd_entries(cast, 0x20, cls);
        if (rows.size() != 1) throw std::runtime_error("attract: bridge cast row missing");
        auto& cc = cast_classes[k];
        cc.row = rows[0];
        cc.mesh = std::make_shared<const l3::ActorMeshResource>(l3::decode_ebd_actor_mesh(cast, rows[0]));
        const uint8_t requests[] = {request};
        cc.bank = std::make_shared<const l3::ActorAnimationBank>(l3::decode_ebd_actor_animation_bank(
            cast, rows[0], *cc.mesh, requests, 1, 512 * 1024));
        cc.pose = l3::decode_ebd_actor_pose(cast, rows[0], *cc.mesh, 0, 0);
    } catch (const std::exception& error) {
        cast_classes[k].mesh.reset();
        char line[160]; std::snprintf(line, sizeof(line), "ATTRACT_CAST=0 %s", error.what());
        boot_log(MML_BOOT_DATA, line);   // the scene plays without them
    }
    // Teisel (class 0x40/0x0B): his own mesh copy, since the face writes its UVs.
    struct LiveTeisel { l3::SourceAttractTeisel logic; l3::ImportedActorInstance actor; bool needs_floor = true; };
    std::optional<LiveTeisel> teisel;
    std::shared_ptr<l3::ActorMeshResource> teisel_mesh;
    std::shared_ptr<const l3::ActorAnimationBank> teisel_bank;
    std::optional<l3::ActorPoseResource> teisel_pose;
    size_t teisel_row = 0; uint32_t teisel_descriptor = 0;
    try {
        const auto rows = l3::find_ebd_entries(cast, 0x40, 0x0B);
        if (rows.size() != 1 || profile.teisel_face.size() < 72) throw std::runtime_error("attract: Teisel row or face scripts missing");
        teisel_row = rows[0];
        teisel_descriptor = cast.load_base + cast.entries[rows[0]].resource_offset[0];
        const auto mesh = l3::decode_ebd_scene_actor40_mesh(cast, rows[0]);
        static constexpr uint8_t kRequests[] = {0};   // 0x800322A8(a0, 0, 0)
        teisel_bank = std::make_shared<const l3::ActorAnimationBank>(l3::decode_ebd_scene_actor40_animation_bank(
            cast, rows[0], mesh, kRequests, sizeof(kRequests), 1024 * 1024));
        teisel_pose = l3::decode_ebd_scene_actor40_pose(cast, rows[0], mesh, 0, 0);
        teisel_mesh = std::make_shared<l3::ActorMeshResource>(mesh);
    } catch (const std::exception& error) {
        teisel_mesh.reset();
        char line[160]; std::snprintf(line, sizeof(line), "ATTRACT_TEISEL=0 %s", error.what());
        boot_log(MML_BOOT_DATA, line);
    }
    // Background pages: the front-end material slot, as the narration uses.
    // attract_fx.l3mc: the smoke sprite (its palette comes from another container);
    // attract_shadow.l3mc: the shadow sprite (palette from ST02_00, kept apart).
    for (const char* rel : {"attract/attract_bg.l3mc", "attract/attract_fx.l3mc", "attract/attract_shadow.l3mc"}) try {
        const auto cache = l3::load_l3material_cache(read_binary(data_path(rel)), true);
        for (const auto& e : cache.entries) {
            if (!e.resolved) continue;
            GpuMaterial m; m.material_word = e.material_word; g_frontend_materials.push_back(m);
            auto& owned = g_frontend_materials.back(); owned.texture_ready = upload_material_texture(&e, owned.texture);
        }
    } catch (const std::exception& error) { boot_log(MML_BOOT_DATA, error.what()); }
    release_all_render_resources();   // area 0 (the exterior) has no terrain
    psx_resolver_reset();
    l3::SourceBgLayers layers{};
    l3::init_source_bg_layers_80022fd4(bg, layers);   // stage init, area 0
    NativeXaAudio xa;
    { char xa_path[256]; std::snprintf(xa_path, sizeof(xa_path), "%saudio/attract_xa.l3xa", kDataRoot);
      const bool ready = xa.open(xa_path);
      char line[160]; std::snprintf(line, sizeof(line), "ATTRACT_XA=%u attract_xa.l3xa %s", unsigned(ready), xa.error());
      boot_log(MML_BOOT_DATA, line); }
    boot_log(MML_BOOT_DATA, "ATTRACT_EVENT10=1 handler 0x80100330, ST07 areas 1-4, BG, XA 0x20000005; actors not ported");
    l3::SourceFadeContext fade;
    for (size_t i : {8u, 9u, 10u, 11u}) { fade.work_80098a68.raw[i] = 0; fade.work_80098a68.known[i] = 1; }
    l3::SourceFadeSchedulerIntentQueue fade_intents; fade_intents.initialized = true;
    l3::SourceFadeCallbackState fade_callback;
    std::optional<l3::SourceFadeStartupProfile> fade_profile;
    try { fade_profile = l3::load_source_fade_startup_profile(read_binary(data_path("source_fade.l3fd"), 4096)); }
    catch (const std::exception& error) { boot_log(MML_BOOT_DATA, error.what()); }
    constexpr uint8_t kEndpointHold1f800001 = 2;
    constexpr std::array<uint16_t,3> kFarByShift{{3584, 1664, 768}};   // 0x8001EC0C op 0x20..0x22
    l3::SourceAttractEvent10State event;
    l3::MaterialCache terrain_cache;
    int area = 0, pending_area = -1;
    bool visible = false, xa_start_pending = false, xa_started = false, xa_clock_bound = false;
    uint64_t xa_clock_frames = 0, xa_clock_remainder = 0;
    uint16_t pending_start = 0;
    std::vector<l3::FrontendPacket> packets;
    // Fade type 20 (the natural end): the iris wipe 0x80018BB8, then black.
    l3::SourceIrisWipe iris; l3::SourceIrisFrame iris_frame; bool iris_black = false;
    l3::SourceAttractFxPool fx;   // class 0x80 type 8: chimney smoke, steam
    l3::GameplayClock clock;
    u64 last_tick = svcGetSystemTick();
    uint32_t tick = 0;
    consoleClear();   // loaders above print NEG/IDX lines; the bottom screen stays blank here
    while (aptMainLoop() && !event.done) {
        hidScanInput();
        u32 down = hidKeysDown();
        if (scripted) { u32 held = 0, up = 0; circlePosition cp{}; if (!diagnostic_autoplay_frame(down, held, up, cp)) break; }
        if (down & KEY_START) pending_start = 1;
        const u64 now = svcGetSystemTick();
        uint64_t elapsed_us = (now - last_tick) / CPU_TICKS_PER_USEC;
        last_tick = now;
        xa.pump();
        if (xa.observation().playing) {   // 1260 frames (37800 / 30) per tick
            const uint64_t position = xa.position_frames();
            if (xa_clock_bound && position >= xa_clock_frames) {
                xa_clock_remainder += (position - xa_clock_frames) * 1000000u;
                elapsed_us = xa_clock_remainder / 37800u; xa_clock_remainder %= 37800u;
            }
            xa_clock_bound = true; xa_clock_frames = position;
        } else xa_clock_bound = false;
        clock.advance(elapsed_us, false);
        while (!event.done && clock.consume()) {
            const int16_t busy = int16_t(uint16_t(fade.work_80098a68.raw[10] | (fade.work_80098a68.raw[11] << 8)));
            if (xa_start_pending) {
                xa_start_pending = false; xa_started = xa.start();
                hardware_test_trace("# attract_xa_start,tick=%lu,command=20000005,xa_started=%u,%s", (unsigned long)tick, unsigned(xa_started), xa.error());
            }
            const uint8_t phase = event.phase;
            const uint8_t e8 = event.event.e8, e9 = event.event.e9;
            // 0x8001D878: the CD command has completed once its stream started.
            const auto step = l3::step_source_attract_event10_80100330(event, profile, layers, xa_started || !xa.observation().ready,
                                                                      busy, pending_start != 0);
            pending_start = 0;
            // The phase-0 record spawns the ship (0x8001EAE8); its class update
            // follows the event in the same tick: init (request 0), then
            // 0x80032488 each tick.
            if (step.cd_command && ship_ready) {
                ship_live = true;
                if (ship.pose && ship.animation_cursor) (void)l3::actor_animation_reset(*ship_bank, 0, *ship.pose, *ship.animation_cursor);
            } else if (ship_live && ship.pose && ship.animation_cursor) (void)l3::actor_animation_step(*ship_bank, *ship.pose, *ship.animation_cursor);
            // Callback releases (event+0x24 slots) and record spawns.
            if (step.release_slots) { servbots.clear(); statics.clear(); teisel.reset(); }
            if (step.spawn_first >= 0 && servbot_mesh)
                for (int k = step.spawn_first; k < step.spawn_first + int(step.spawn_count) && k < int(profile.records.size()); ++k) {
                    LiveTeisel lt;
                    if (l3::spawn_source_attract_teisel(profile.records[size_t(k)], lt.logic)) {
                        if (!teisel_mesh) continue;
                        auto& a = lt.actor;
                        a.original_pool_slot = lt.logic.slot; a.source_class = 0x40; a.subtype = 0x0B; a.row = uint32_t(teisel_row);
                        a.floor_query_required = false; a.pose_selected_by_retail_state = true;
                        a.resource = teisel_mesh; a.animation_bank = teisel_bank; a.pose = teisel_pose;
                        a.animation_cursor = l3::actor_sequence_begin(0, teisel_pose->sequencing_record);
                        a.source_origin = lt.logic.raw; a.heading = lt.logic.heading; a.raw_scale = {{512, 512, 512}};
                        teisel = std::move(lt);
                        continue;
                    }
                    LiveStatic st;
                    if (l3::spawn_source_attract_static(profile.records[size_t(k)], st.logic)) {
                        st.kind = st.logic.object_class == 0x28 ? 0 : 1;
                        const auto& cc = cast_classes[st.kind];
                        if (!cc.mesh) continue;
                        auto& a = st.actor;
                        a.original_pool_slot = st.logic.slot; a.source_class = 0x20; a.subtype = st.logic.object_class; a.row = uint32_t(cc.row);
                        a.floor_query_required = false; a.pose_selected_by_retail_state = true;
                        a.resource = cc.mesh; a.animation_bank = cc.bank; a.pose = cc.pose;
                        a.animation_cursor = l3::actor_sequence_begin(0, cc.pose->sequencing_record);
                        a.source_origin = st.logic.raw; a.heading = st.logic.heading; a.raw_scale = {{512, 512, 512}};
                        if (a.pose && a.animation_cursor) (void)l3::actor_animation_reset(*cc.bank, st.logic.request, *a.pose, *a.animation_cursor);
                        statics.push_back(std::move(st));
                        continue;
                    }
                    LiveServbot b;
                    if (!l3::spawn_source_attract_servbot(profile.records[size_t(k)], profile, b.logic)) continue;   // class 0x40/0x0B: not ported
                    auto& a = b.actor;
                    a.original_pool_slot = b.logic.slot; a.source_class = 0x20; a.subtype = 0; a.row = uint32_t(servbot_row);
                    a.floor_query_required = false; a.pose_selected_by_retail_state = true;
                    a.resource = servbot_mesh; a.animation_bank = servbot_bank; a.pose = servbot_pose;
                    a.animation_cursor = l3::actor_sequence_begin(0, servbot_pose->sequencing_record);
                    a.source_origin = b.logic.raw; a.heading = b.logic.heading; a.raw_scale = b.logic.scale();
                    servbots.push_back(std::move(b));
                }
            // Their class updates follow the event (event+0x10 after this tick's timeline).
            if (teisel) {
                const auto ts = l3::update_source_attract_teisel_8010384c(teisel->logic, profile, event.event);
                auto& a = teisel->actor;
                if (a.pose && a.animation_cursor) {
                    if (ts.reset) (void)l3::actor_animation_reset(*teisel_bank, 0, *a.pose, *a.animation_cursor);
                    else if (ts.step) (void)l3::actor_animation_step(*teisel_bank, *a.pose, *a.animation_cursor);
                }
                // 0x8002D320 face copies into the slots drawing parts 16 / 18.
                for (size_t c = 0; c < ts.copy_count; ++c)
                    for (size_t slot = 0; slot < teisel_mesh->bindings.size() && slot < teisel_mesh->model.parts.size(); ++slot)
                        if (teisel_mesh->bindings[slot].mesh_index == ts.copies[c].destination_part)
                            (void)l3::apply_source_face_uv_8002d320(teisel_mesh->model.parts[slot], cast.source_payload.data(),
                                cast.source_payload.size(), cast.load_base, teisel_descriptor, ts.copies[c].source_part, ts.copies[c].offset);
                if (ts.copy_count)
                    hardware_test_trace("# attract_teisel_face,tick=%lu,copies=%lu,shot=%u:%u,c10=%lu",
                        (unsigned long)tick, (unsigned long)ts.copy_count, unsigned(event.event.e9), unsigned(event.event.e8), (unsigned long)event.event.c10);
            }
            for (auto& st : statics) {
                auto& a = st.actor;
                if (st.needs_floor) continue;   // the spawn tick's update was the init (request above)
                if (a.pose && a.animation_cursor) (void)l3::actor_animation_step(*cast_classes[st.kind].bank, *a.pose, *a.animation_cursor);
            }
            for (auto& b : servbots) {
                const auto anim = l3::update_source_attract_servbot_8010205c(b.logic, event.event.c10, refs);
                auto& a = b.actor;
                if (a.pose && a.animation_cursor) {
                    if (anim.reset) (void)l3::actor_animation_reset(*servbot_bank, anim.request, *a.pose, *a.animation_cursor);
                    else if (anim.step) (void)l3::actor_animation_step(*servbot_bank, *a.pose, *a.animation_cursor);
                }
                a.source_origin = b.logic.raw; a.heading = b.logic.heading;
                b.shadow = anim.shadow;
            }
            if (step.cd_command) xa_start_pending = true;
            if (step.fx_clear) fx.objects.clear();
            if (step.fx_spawn) l3::spawn_source_attract_fx(fx, step.fx_spawn);
            l3::update_source_attract_fx(fx, event.event);   // the object pass after the handler
            // The iris advances one pass per tick; its first pass only builds the ring.
            if (iris.state) {
                iris_frame = l3::step_source_iris_80018bb8(iris);
                if (iris_frame.done) {
                    iris_black = true;
                    fade.work_80098a68.raw[10] = fade.work_80098a68.raw[11] = 0;
                }
            }
            if (step.fade_type) {
                l3::SourceFadeStartupResult started;
                const bool mode0 = step.fade_type <= 11 && !(step.fade_type & 4);
                if (mode0) started = l3::consume_source_fade_startup_80017c30_mode0(fade, fade_profile ? &*fade_profile : nullptr, &fade_intents, step.fade_type);
                if (step.fade_type == 20 && !iris.state) {   // 0x80017C30 case 20: busy 0xFFFF, mode 2
                    l3::start_source_iris_80018bb8(iris); iris_frame = {};
                    fade.work_80098a68.raw[10] = fade.work_80098a68.raw[11] = 0xFF;
                    fade.work_80098a68.known[10] = fade.work_80098a68.known[11] = 1;
                }
                if (step.fade_type == 2) visible = true;   // black (stage loading) until the fade-in
                hardware_test_trace("# attract_fade,tick=%lu,type=%u,status=%u,ported=%u", (unsigned long)tick, unsigned(step.fade_type), unsigned(started.status), unsigned(mode0 || step.fade_type == 20));
            }
            if (step.area_request >= 0) pending_area = step.area_request;
            if (fade_intents.count && !fade_callback.running)
                (void)l3::acknowledge_source_fade_scheduler_intent(fade, fade_intents, fade_callback, kEndpointHold1f800001);
            else if (fade_callback.running)
                (void)l3::advance_source_fade_callback(fade, fade_callback, kEndpointHold1f800001);
            (void)l3::update_source_bg_layers_80023144(layers);
            if (phase != event.phase || e8 != event.event.e8 || e9 != event.event.e9 || step.area_request >= 0 || step.actor_callbacks) {
                const auto v = l3::source_camera_view(event.camera);
                hardware_test_trace("# attract_event10,tick=%lu,phase=%u,shot=%u:%u,area_request=%d,actor_callbacks=%u,target=%d:%d:%d,yaw=%d,pitch=%d,distance=%d,camera_unsupported=%u",
                    (unsigned long)tick, unsigned(event.phase), unsigned(event.event.e9), unsigned(event.event.e8), int(step.area_request),
                    unsigned(step.actor_callbacks), int(v.target[0]), int(v.target[1]), int(v.target[2]), int(v.yaw), int(v.pitch), int(v.distance),
                    unsigned(event.camera.unsupported));
            }
            ++tick;
        }
        // An area load (0x80100CD4 -> the stage loader): the area's terrain and
        // the stage init's background re-initialisation.
        if (pending_area >= 0 && pending_area != area) {
            (void)acquire_gpu_frame("attract area"); submit_gpu_frame(false);
            require_gpu_idle_for_release();
            terrain_cache = {};
            try {
                char rel[64]; std::snprintf(rel, sizeof(rel), "attract/area_%02d.l3mc", pending_area);
                terrain_cache = l3::load_l3material_cache(read_binary(data_path(rel)), false);
                g_terrain_ramp_dir = "attract";
                rebuild_terrain_batches(map, render, &terrain_cache, size_t(pending_area));
                g_terrain_ramp_dir = "materials";
                area = pending_area;
            } catch (const std::exception& error) {
                g_terrain_ramp_dir = "materials";
                release_all_render_resources(); area = 0;
                boot_log(MML_BOOT_DATA, error.what());
            }
            l3::init_source_bg_layers_80022fd4(bg, layers);
            ship_live = false;   // the area-1 callback releases the exterior's actors
            psx_resolver_reset();
            hardware_test_trace("# attract_area,tick=%lu,area=%d,batches=%lu", (unsigned long)tick, area, (unsigned long)g_terrain_batches.size());
        }
        pending_area = -1;
        // The cast's init stores work+0x78 = 0: 0x80048E6C with null (all-zero) bounds.
        static const l3::RetailPlayerBounds kNullBounds = [] { l3::RetailPlayerBounds b; b.x0 = b.x1 = b.z0 = b.z1 = b.y0 = b.y1 = 0; return b; }();
        if (teisel && teisel->needs_floor && area > 0) {   // 0x801038A4 floor query
            teisel->needs_floor = false;
            const auto floor = l3::sample_actor_floor_80048e6c(map, size_t(area), teisel->logic.raw[0], teisel->logic.raw[1], teisel->logic.raw[2], kNullBounds);
            if (floor.floor_y) { teisel->logic.raw[1] = int16_t(teisel->logic.raw[1] + *floor.floor_y); teisel->actor.source_origin = teisel->logic.raw; }
            hardware_test_trace("# attract_teisel,tick=%lu,pos=%d:%d:%d,floor=%d", (unsigned long)tick,
                int(teisel->logic.raw[0]), int(teisel->logic.raw[1]), int(teisel->logic.raw[2]), floor.floor_y ? int(*floor.floor_y) : 99999);
        }
        for (auto& st : statics) {   // 0x80102DD8 / 0x80102EFC floor query, as the Servbots'
            if (!st.needs_floor || area <= 0) continue;
            st.needs_floor = false;
            const auto floor = l3::sample_actor_floor_80048e6c(map, size_t(area), st.logic.raw[0], st.logic.raw[1], st.logic.raw[2], kNullBounds);
            if (floor.floor_y) { st.logic.raw[1] = int16_t(st.logic.raw[1] + *floor.floor_y); st.actor.source_origin = st.logic.raw; }
            hardware_test_trace("# attract_cast,tick=%lu,class=%02x,slot=%u,request=%u,pos=%d:%d:%d,floor=%d",
                (unsigned long)tick, unsigned(st.logic.object_class), unsigned(st.logic.slot), unsigned(st.logic.request),
                int(st.logic.raw[0]), int(st.logic.raw[1]), int(st.logic.raw[2]), floor.floor_y ? int(*floor.floor_y) : 99999);
        }
        // 0x8010212C's floor query (y += floor), against the area the shot
        // loads (the port loads it before the next draw; CANDIDATE timing).
        for (auto& b : servbots) {
            if (!b.needs_floor || area <= 0) continue;
            b.needs_floor = false;
            const auto floor = l3::sample_actor_floor_80048e6c(map, size_t(area), b.logic.raw[0], b.logic.raw[1], b.logic.raw[2], kNullBounds);
            if (floor.floor_y) {
                b.logic.raw[1] = int16_t(b.logic.raw[1] + *floor.floor_y);
                b.logic.fixed[1] = int32_t(uint32_t(int32_t(b.logic.raw[1])) << 16);
                b.actor.source_origin = b.logic.raw;
            }
            hardware_test_trace("# attract_servbot,tick=%lu,slot=%u,id=%u,behaviour=%08lx,pos=%d:%d:%d,heading=%u,floor=%d,floor_status=%u",
                (unsigned long)tick, unsigned(b.logic.slot), unsigned(b.logic.id), (unsigned long)b.logic.behaviour,
                int(b.logic.raw[0]), int(b.logic.raw[1]), int(b.logic.raw[2]), unsigned(b.logic.heading),
                floor.floor_y ? int(*floor.floor_y) : 99999, unsigned(floor.status));
        }
        {   // DIAGNOSTIC: diagnostic_shots.txt saves the previous attract frame every 120 ticks (at most 30).
            static int shots = -1;
            if (shots < 0) { shots = 0; if (FILE* f = std::fopen("sdmc:/3ds/Legends3DS/diagnostic_shots.txt", "r")) { std::fclose(f); shots = 30; } }
            if (shots > 0 && tick % 120u == 60u) { --shots; dump_top_framebuffer("attract", tick); }
        }
        (void)acquire_gpu_frame("attract");
        C3D_RenderTargetClear(g_top_target, C3D_CLEAR_ALL, kClearColor, 0);
        if (!C3D_FrameDrawOn(g_top_target)) throw std::runtime_error("attract: C3D_FrameDrawOn rejected");
        C3D_BindProgram(&g_shader_program);
        psx_begin_frame();
        packets = visible ? l3::draw_source_bg_layers_80023144(layers, 40) : std::vector<l3::FrontendPacket>{};
        std::reverse(packets.begin(), packets.end());   // AddPrim prepends: last added draws first
        if (iris_frame.draw) for (const auto& p : l3::build_source_iris_packets(iris_frame, refs, true)) packets.push_back(p);
        const bool xy = g_psx_xy_from_gte; g_psx_xy_from_gte = true;
        const auto add_packets = [&](bool behind_scene) {
            for (const auto& fp : packets) {
                if ((fp.bucket > 32) != behind_scene) continue;
                const uint32_t packet = g_psx_prims.allocate(fp.length, 12);
                for (unsigned k = 0; k < fp.length; ++k) g_psx_prims.payload(packet)[k] = fp.words[k];
                float* extra = reinterpret_cast<float*>(g_psx_prims.payload(packet) + fp.length);
                for (unsigned k = 0; k < 12; ++k) extra[k] = 0.f;
                g_psx_ot.add_prim(g_psx_prims, fp.bucket, packet);
            }
        };
        // Screen entries 35..33 (background), the scene OT (terrain), entries 32..30.
        C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
        add_packets(true);
        psx_draw_ot(false, true);
        g_psx_prims.clear(); g_psx_ot.clear_r(kPsxOtBuckets);
        const bool terrain = area > 0 && !g_terrain_batches.empty();
        if (visible && (terrain || ship_live || !servbots.empty() || !statics.empty() || teisel)) {
            const auto v = l3::source_camera_view(event.camera);
            const auto camera = l3::source_gameplay_camera_80037fb4(refs, v.target, v.distance, v.yaw, v.pitch, v.shift, 0);
            // The area record (0x800C0DC0): fog 0x8007A1CC at +0x24 toward far colour +32..34.
            const auto* record = size_t(area) < profile.area_records.size() ? &profile.area_records[size_t(area)] : nullptr;
            auto faces = l3::make_terrain_face_camera(camera.camera_1f800008, record);
            faces.lod_1f800074 = v.shift; faces.screen_x_min = -40; faces.screen_width = 400;
            static l3::TerrainCellVisibility cells;
            cells.valid = false;
            l3::TerrainCellViewInput cv;
            cv.camera_1f800008 = camera.camera_1f800008;
            cv.translation_1f800030 = l3::terrain_cell_translation_1f800030(camera.camera_1f800008, camera.eye_800a39f0);
            cv.eye_x_1f800028 = int16_t(camera.eye_800a39f0[0]); cv.eye_z_1f80002c = int16_t(camera.eye_800a39f0[2]);
            cv.pitch_800a3a10 = camera.rotation_800a3a10[0]; cv.yaw_800a3a12 = camera.rotation_800a3a10[1];
            cv.target_x_800a39a0 = v.target[0]; cv.target_z_800a39a8 = v.target[2]; cv.lod_1f800074 = v.shift;
            if (terrain) l3::compute_terrain_cell_visibility(map, size_t(area), refs, cv, cells);
            // Matrices for any batch drawn directly (as gameplay's scene path).
            const auto frame = l3::compose_source_scene_view_frame(view_profile, refs, v.target, v.yaw, v.pitch, v.distance, v.shift,
                                                                   384u, int32_t(160u << 16), int32_t(120u << 16));
            C3D_Mtx view, projection;
            for (size_t row = 0; row < 4; ++row) view.r[row] = FVec4_New(frame.native_view_row_major[row * 4],
                frame.native_view_row_major[row * 4 + 1], frame.native_view_row_major[row * 4 + 2], frame.native_view_row_major[row * 4 + 3]);
            Mtx_PerspTilt(&projection, C3D_AngleFromDegrees(frame.vertical_fov_degrees), l3::kFrontendAspect, l3::kFrontendNear, l3::kFrontendFar, false);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_u_projection, &projection);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_u_model_view, &view);
            C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
            g_psx_camera = faces;
            g_psx_far_1f800006 = kFarByShift[v.shift < 3 ? v.shift : 0];
            g_psx_tr_1f800030 = cv.translation_1f800030;
            if (terrain) draw_terrain(&faces, 0, l3::kObservedArea1BackFaceThreshold, &cells);
            if (ship_live) {
                const auto before = g_psx_stats;
                const bool emitted = psx_emit_class20(ship, l3::build_imported_actor_pose_matrices(ship));
                static uint32_t last_ship_trace = UINT32_MAX;
                if (tick / 60u != last_ship_trace) {   // about once per two seconds
                    last_ship_trace = tick / 60u;
                    hardware_test_trace("# attract_ship,tick=%lu,emitted=%u,packets=%lu,culled=%lu,unsupported=%lu,origin=%d:%d:%d,camera_target=%d:%d:%d,distance=%d",
                        (unsigned long)tick, unsigned(emitted), (unsigned long)(g_psx_stats.actor_packets - before.actor_packets),
                        (unsigned long)(g_psx_stats.actor_culled - before.actor_culled), (unsigned long)(g_psx_stats.actor_unsupported - before.actor_unsupported),
                        int(ship.source_origin[0]), int(ship.source_origin[1]), int(ship.source_origin[2]), int(v.target[0]), int(v.target[1]), int(v.target[2]), int(v.distance));
                }
            }
            for (const auto& b : servbots)
                if (b.actor.pose) (void)psx_emit_class20(b.actor, l3::build_imported_actor_pose_matrices(b.actor));
            for (const auto& st : statics)
                if (st.actor.pose) (void)psx_emit_class20(st.actor, l3::build_imported_actor_pose_matrices(st.actor));
            if (teisel && teisel->actor.pose) (void)psx_emit_class20(teisel->actor, l3::build_imported_actor_pose_matrices(teisel->actor));
            // Shadows 0x8002C8CC (queued by the updates, drawn by 0x8002CB18):
            // y = max(0x80048E6C, work y); Servbots radius 80 at scale 1024
            // else 40 (0x80102238..), Tron/Bon 48 (0x80102E8C / 0x80102FB0);
            // all scale 512 (the half angle), type 0.
            const auto shadow = [&](const std::array<int16_t,3>& p, int32_t radius, uint16_t heading) {
                const auto floor = l3::sample_actor_floor_80048e6c(map, size_t(area), p[0], p[1], p[2], kNullBounds);
                const int16_t y = floor.floor_y && *floor.floor_y >= p[1] ? *floor.floor_y : p[1];
                psx_emit_shadow(p[0], y, p[2], radius, 512, heading, 0, refs);
            };
            if (area > 0) {
                for (const auto& b : servbots) if (b.shadow && !b.needs_floor) shadow(b.logic.raw, b.logic.big == 1 ? 80 : 40, b.logic.heading);
                for (const auto& st : statics) if (!st.needs_floor) shadow(st.logic.raw, 48, st.logic.heading);
            }
            for (const auto& o : fx.objects)
                if (!o.emitter && o.visible) psx_emit_sprite_80029c18(o.pos, o.scale, o.u, o.v, o.material, o.colour);
            const auto unresolved_before = g_psx_stats.unresolved;
            psx_draw_ot(false);
            if (ship_live && g_psx_stats.unresolved != unresolved_before && tick % 60u == 0u)
                hardware_test_trace("# attract_ship_unresolved,tick=%lu,count=%lu", (unsigned long)tick, (unsigned long)(g_psx_stats.unresolved - unresolved_before));
            psx_draw_ot(true);
            g_psx_camera.reset(); g_psx_tr_1f800030.reset();
            C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
            g_psx_prims.clear(); g_psx_ot.clear_r(kPsxOtBuckets);
        }
        add_packets(false);
        psx_draw_ot(false, true);
        g_psx_prims.clear(); g_psx_ot.clear_r(kPsxOtBuckets);
        g_psx_xy_from_gte = xy;
        draw_source_fade_uv(l3::describe_source_fade_presentation(fade));
        if (iris_black) (void)draw_source_subtract_uv(255, 255, 255, 320, 240);
        C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
        submit_gpu_frame();
    }
    hardware_test_trace("# attract_event10_end,tick=%lu,done=%u,skipped=%u", (unsigned long)tick, unsigned(event.done), unsigned(event.flags_0a & 1));
    xa.close();
    (void)acquire_gpu_frame("attract release"); submit_gpu_frame(false);
    require_gpu_idle_for_release();
    for (auto& m : g_frontend_materials) release_gpu_texture(m.texture, m.texture_ready);
    std::vector<GpuMaterial>().swap(g_frontend_materials);
    psx_resolver_reset();
    restore();   // ST00's terrain/player/actor materials back
}

// Returns NewGame, Attract (title timeout, 0x80013420) or None (no front end).
l3::FrontendResult run_frontend_title(bool scripted) {
    // The bottom screen is blank on the title and the attract demo (the original has no second
    // screen); clear the boot console that would otherwise stay up there.
    consoleClear();
    const auto path = data_path("materials/frontend.l3mc");
    if (FILE* present = std::fopen(path.c_str(), "rb")) std::fclose(present);
    else { boot_log(MML_BOOT_DATA, "FRONTEND_TITLE=0 frontend.l3mc absent"); return l3::FrontendResult::None; }
    const auto cache = l3::load_l3material_cache(read_binary(path), true);
    for (const auto& e : cache.entries) {
        if (!e.resolved) continue;
        GpuMaterial m; m.material_word = e.material_word; g_frontend_materials.push_back(m);
        auto& owned = g_frontend_materials.back(); owned.texture_ready = upload_material_texture(&e, owned.texture);
    }
    // OPTION (state 6): the message windows 0x80053B40 over the EXE's
    // message data, drawn with the FONT.BIN page (both optional).
    std::unique_ptr<l3::MessageWindows> windows;
    try {
        const auto font = l3::load_l3material_cache(read_binary(data_path("materials/font.l3mc")), true);
        for (const auto& e : font.entries) {
            if (!e.resolved) continue;
            GpuMaterial m; m.material_word = e.material_word; g_frontend_materials.push_back(m);
            auto& owned = g_frontend_materials.back(); owned.texture_ready = upload_material_texture(&e, owned.texture);
        }
        windows = std::make_unique<l3::MessageWindows>(l3::load_exe_excerpt(read_binary(data_path("frontend/option.l3ex"))));
        windows->set_settings(g_option_settings);
        boot_log(MML_BOOT_DATA, "FRONTEND_OPTION=1 font.l3mc option.l3ex message windows 0x80053B40");
    } catch (const std::exception& error) {
        char line[160]; std::snprintf(line, sizeof(line), "FRONTEND_OPTION=0 %s", error.what());
        boot_log(MML_BOOT_DATA, line);
    }
    psx_resolver_reset();
    boot_log(MML_BOOT_DATA, "FRONTEND_TITLE=1 state machine 0x80013420; CONTINUE -> load screen 0x800665FC(0)");
    // Fades 0x80017C30 types 2 (title in) and 10 (title out), callback
    // 0x80017E94, subtract tile: the ported source_fade module. 0x80013420
    // stores 0x1F800001 = 2, the callback's endpoint hold. Boot leaves no
    // fade running (0x80098A70/72 = 0). Type 22 (mode 2) is not ported yet.
    l3::SourceFadeContext fade;
    for (size_t i : {8u, 9u, 10u, 11u}) { fade.work_80098a68.raw[i] = 0; fade.work_80098a68.known[i] = 1; }
    l3::SourceFadeSchedulerIntentQueue fade_intents; fade_intents.initialized = true;
    l3::SourceFadeCallbackState fade_callback;
    std::optional<l3::SourceFadeStartupProfile> fade_profile;
    try { fade_profile = l3::load_source_fade_startup_profile(read_binary(data_path("source_fade.l3fd"), 4096)); }
    catch (const std::exception& error) { boot_log(MML_BOOT_DATA, error.what()); }
    constexpr uint8_t kEndpointHold1f800001 = 2;
    // Title sounds (0x8001A008 -> 0x8001A110): common.vab + ee_title.vab.
    NativeSfx title_sfx;
    { char sfx_path[256]; std::snprintf(sfx_path, sizeof(sfx_path), "%saudio/sfx_title.l3sb", kDataRoot);
      const bool ready = title_sfx.open(sfx_path);
      boot_log(MML_BOOT_DATA, ready ? "FRONTEND_SFX=1 sfx_title.l3sb" : "FRONTEND_SFX=0 sfx_title.l3sb absent"); }
    l3::SourceAudioQueue title_audio; l3::initialize_source_audio_queue_80019e14(title_audio);
    std::unique_ptr<TitleServbotScene> servbots;
    try { servbots = load_title_servbot_scene(); boot_log(MML_BOOT_DATA, "FRONTEND_SERVBOTS=1 title.l3ebd servbots.l3ts"); }
    catch (const std::exception& error) {
        char line[160]; std::snprintf(line, sizeof(line), "FRONTEND_SERVBOTS=0 %s", error.what());
        boot_log(MML_BOOT_DATA, line);
    }
    l3::FrontendState state;
    uint8_t last_state = 0xFF, last_sub = 0xFF;
    uint32_t frame = 0;   // front-end updates
    bool new_game = false, attract = false, continue_game = false;
    // The front end updates once per two VBlanks like gameplay (oracle: the
    // title's work changes every second frame); each 3DS frame redraws the
    // last update's packets. Presses wait for the next update.
    l3::GameplayClock clock;
    u64 last_tick = svcGetSystemTick();
    uint16_t pending = 0;
    l3::FrontendFrame f;
    l3::SourceFadeType22 fade22;   // NEW GAME (type 22, mode 2 step 6)
    uint8_t fade22_subtract = 0;
    while (aptMainLoop() && !new_game && !attract && !continue_game) {
        hidScanInput();
        u32 down = hidKeysDown(), held_keys = hidKeysHeld();
        if (scripted) {
            u32 held = 0, up = 0; circlePosition cp{};
            if (!diagnostic_autoplay_frame(down, held, up, cp)) break;
            held_keys = held;
        }
        if (down & KEY_START) pending |= 0x0008u;
        if (down & KEY_B) pending |= 0x4000u;      // Cross
        if (down & KEY_A) pending |= 0x4000u;      // 3DS confirm
        if (down & KEY_X) pending |= 0x1000u;      // Triangle (back)
        if (down & KEY_DUP) pending |= 0x0010u;
        if (down & KEY_DDOWN) pending |= 0x0040u;
        if (down & KEY_DLEFT) pending |= 0x0080u;
        if (down & KEY_DRIGHT) pending |= 0x0020u;
        const u64 now = svcGetSystemTick();
        clock.advance((now - last_tick) / CPU_TICKS_PER_USEC, false);
        last_tick = now;
        while (!new_game && clock.consume()) {
        l3::FrontendInput in;
        in.pressed = pending; pending = 0;
        in.fade_80098a72 = int16_t(uint16_t(fade.work_80098a68.raw[10] | (fade.work_80098a68.raw[11] << 8)));
        // 0x80098A58 bit 30: a message choice was made (OPTION Close).
        state.exit_80098a58 = windows && (windows->flags_80098a58 & 0x40000000u);
        f = l3::frontend_step_80013420(state, in);
        if (windows) {
            // The message windows: cleared by 0x80053A30, opened by state 6's
            // 0x8005382C(0, 0x8008B69C, -1), run once per update after the
            // state (CANDIDATE order: the only one in which state 6 sees the
            // choice bit before the next tick clears it).
            if (f.calls_80053a30) windows->clear_80053a30();
            if (f.calls_8005382c) windows->open_8005382c(0, l3::kOptionMessage8008b69c, 255);
            uint16_t held_psx = 0;
            if (held_keys & KEY_START) held_psx |= 0x0008u;
            if (held_keys & (KEY_A | KEY_B)) held_psx |= 0x4000u;
            if (held_keys & KEY_X) held_psx |= 0x1000u;
            if (held_keys & KEY_DUP) held_psx |= 0x0010u;
            if (held_keys & KEY_DDOWN) held_psx |= 0x0040u;
            if (held_keys & KEY_DLEFT) held_psx |= 0x0080u;
            if (held_keys & KEY_DRIGHT) held_psx |= 0x0020u;
            auto mf = windows->tick_80053b40(held_psx, in.pressed);
            for (auto& p : mf.packets) f.packets.push_back(p);
            for (const auto& snd : mf.sounds) f.sounds.push_back(snd);
            g_option_settings = windows->settings();
            if (mf.unported_opcodes)
                hardware_test_trace("# frontend_option_unported,frame=%lu,count=%u", (unsigned long)frame, unsigned(mf.unported_opcodes));
        }
        l3::frontend_backdrop_widescreen(f.packets);   // 400-px top screen
        for (const uint8_t type : f.fades) {
            l3::SourceFadeStartupResult started;
            // Types 1/2/9/10 are mode 0 (0x80017C74); type 22 (NEW GAME) is
            // mode 2, sequence 4, step 6 (source_fade.h). Busy != 0 is a no-op.
            const bool mode0 = type <= 11 && !(type & 4);
            if (mode0) started = l3::consume_source_fade_startup_80017c30_mode0(fade, fade_profile ? &*fade_profile : nullptr, &fade_intents, type);
            else if (type == 22 && in.fade_80098a72 == 0) {
                l3::start_source_fade_type22(fade22);
                fade.work_80098a68.raw[10] = fade.work_80098a68.raw[11] = 0xFF;   // busy 0xFFFF
            }
            hardware_test_trace("# frontend_fade,frame=%lu,type=%u,status=%u,ported=%u",
                (unsigned long)frame, unsigned(type), unsigned(started.status), unsigned(mode0 || type == 22));
        }
        for (const auto& sound : f.sounds)
            (void)l3::enqueue_source_audio_8001a008(title_audio, sound[0], sound[1], 0);
        // The scene (0x800137D4) runs with the backdrop packet 0x80013FB8.
        const bool scene = std::any_of(f.packets.begin(), f.packets.end(),
                                       [](const l3::FrontendPacket& p) { return p.bucket == 35; });
        if (servbots && scene) step_title_servbots(*servbots, state.state, in.fade_80098a72, title_audio);
        if (title_sfx.ready()) {
            (void)title_sfx.consume(title_audio, l3::SourceSoundListener{});
            title_sfx.tick(44100u / 30u);
        } else l3::finish_source_audio_queue_batch_8001a1d0(title_audio);
        if (fade22.state) {
            const auto f22 = l3::step_source_fade_type22_800194c4(fade22);
            fade22_subtract = f22.subtract;
            if (f22.done) fade.work_80098a68.raw[10] = fade.work_80098a68.raw[11] = 0;   // CANDIDATE
        }
        // The fade callback thread: one pass per update.
        if (fade_intents.count && !fade_callback.running)
            (void)l3::acknowledge_source_fade_scheduler_intent(fade, fade_intents, fade_callback, kEndpointHold1f800001);
        else if (fade_callback.running)
            (void)l3::advance_source_fade_callback(fade, fade_callback, kEndpointHold1f800001);
        if (state.state != last_state || state.substate != last_sub || f.result != l3::FrontendResult::None) {
            hardware_test_trace("# frontend,frame=%lu,state=%u,substate=%u,selection=%d,result=%u,fades=%u,sounds=%u,packets=%u",
                (unsigned long)frame, unsigned(state.state), unsigned(state.substate), int(state.selection),
                unsigned(f.result), unsigned(f.fades.size()), unsigned(f.sounds.size()), unsigned(f.packets.size()));
            last_state = state.state; last_sub = state.substate;
            char label[160];
            std::snprintf(label, sizeof(label), "frontend frame=%lu state=%u sub=%u sel=%d result=%u prev_packets=%lu unresolved=%lu runs=%lu",
                (unsigned long)frame, unsigned(state.state), unsigned(state.substate), int(state.selection), unsigned(f.result),
                (unsigned long)g_psx_last_stats.packets, (unsigned long)g_psx_last_stats.unresolved, (unsigned long)g_psx_last_stats.runs);
            boot_log(MML_BOOT_DATA, label);
            if (scripted) dump_top_framebuffer("title", frame);   // previous frame on screen
        }
        if (servbots && frame % 60u == 0u) {
            unsigned live = 0, drawn = 0;
            for (size_t i = 0; i < servbots->actors.size(); ++i) { live += servbots->parade.slots[i].active; drawn += servbots->drawn[i]; }
            hardware_test_trace("# frontend_servbots,frame=%lu,wave=%d,phase=%d,timer=%d,live=%u,drawn=%u,class20_last=%lu",
                (unsigned long)frame, int(servbots->parade.wave_08), int(servbots->parade.phase_0a),
                int(servbots->parade.timer_06), live, drawn, (unsigned long)g_psx_last_stats.class20_actors);
        }
        ++frame;
        switch (f.result) {
            case l3::FrontendResult::NewGame: new_game = true; break;
            case l3::FrontendResult::Attract: attract = true; break;   // main.cpp plays the attract scene
            case l3::FrontendResult::Continue: continue_game = true; break;   // state 5 (0x80013CA0)
            case l3::FrontendResult::Option:
                hardware_test_trace("# frontend_unported,frame=%lu,result=%u,returning_to_title=1",
                    (unsigned long)frame, unsigned(f.result));
                state = l3::FrontendState{};
                break;
            default: break;
        }
        }
        (void)acquire_gpu_frame("front end");
        C3D_RenderTargetClear(g_top_target, C3D_CLEAR_ALL, kClearColor, 0);
        if (!C3D_FrameDrawOn(g_top_target)) throw std::runtime_error("front end: C3D_FrameDrawOn rejected");
        psx_begin_frame();
        // Three walks keep the original order: front-end entries 35..33, the
        // spliced scene OT (far to near), then entry 32 (logo) down to 30.
        const auto add_packets = [&](bool behind_scene) {
            for (const auto& fp : f.packets) {
                if ((fp.bucket > 32) != behind_scene) continue;
                const uint32_t packet = g_psx_prims.allocate(fp.length, 12);
                for (unsigned k = 0; k < fp.length; ++k) g_psx_prims.payload(packet)[k] = fp.words[k];
                float* extra = reinterpret_cast<float*>(g_psx_prims.payload(packet) + fp.length);
                for (unsigned k = 0; k < 12; ++k) extra[k] = 0.f;
                g_psx_ot.add_prim(g_psx_prims, fp.bucket, packet);
            }
        };
        C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
        const bool xy = g_psx_xy_from_gte; g_psx_xy_from_gte = true;
        add_packets(true);
        psx_draw_ot(false, true);   // one walk in OT order: semi packets keep their place
        if (servbots && std::any_of(f.packets.begin(), f.packets.end(),
                                    [](const l3::FrontendPacket& p) { return p.bucket == 35; })) {
            g_psx_prims.clear(); g_psx_ot.clear_r(kPsxOtBuckets);
            g_psx_camera = servbots->camera;
            for (size_t i = 0; i < servbots->actors.size(); ++i)
                if (servbots->drawn[i])
                    (void)psx_emit_class20(servbots->actors[i], l3::build_imported_actor_pose_matrices(servbots->actors[i]));
            psx_draw_ot(false, true);
            g_psx_camera.reset();
        }
        g_psx_prims.clear(); g_psx_ot.clear_r(kPsxOtBuckets);
        add_packets(false);
        psx_draw_ot(false, true);
        g_psx_xy_from_gte = xy;
        C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
        draw_source_fade_uv(l3::describe_source_fade_presentation(fade));
        if (fade22.state) (void)draw_source_subtract_uv(fade22_subtract, fade22_subtract, fade22_subtract, 320, 240);
        C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
        submit_gpu_frame();
    }
    // The last title frame may still be queued: finish it before the pages go.
    (void)acquire_gpu_frame("front end release"); submit_gpu_frame(false);
    require_gpu_idle_for_release();
    for (auto& m : g_frontend_materials) release_gpu_texture(m.texture, m.texture_ready);
    std::vector<GpuMaterial>().swap(g_frontend_materials);
    psx_resolver_reset();
    return new_game ? l3::FrontendResult::NewGame : attract ? l3::FrontendResult::Attract
         : continue_game ? l3::FrontendResult::Continue : l3::FrontendResult::None;
}

// The 3DS key that turns left/right under the installed control profile
// (diagnostic routes steer by turning): L/R for Turn 0, the D-pad for Turn 1.
u32 autoplay_turn_key(bool left) {
    if (g_option_settings.turn_800c1b64) return left ? KEY_DLEFT : KEY_DRIGHT;
    return left ? KEY_L : KEY_R;
}

uint16_t make_psx_held(u32 keys, const circlePosition& cp) {
    uint16_t m = 0;
    if (keys & KEY_DUP) m |= 0x0010u;
    if (keys & KEY_DDOWN) m |= 0x0040u;
    // 1:1 PS1 pad: D-pad / circle pad = directions, L/R = L1/R1. Which pair
    // turns and which slides is the installed control profile (0x800425FC,
    // table 0x8008A04C), picked by the OPTION Turn byte 0x800C1B64: 0 (boot
    // default, 0x80013360) L1/R1 turn + D-pad slide; 1 the reverse.
    constexpr uint16_t left = 0x0080u, right = 0x0020u;
    if (keys & KEY_DLEFT) m |= left;
    if (keys & KEY_DRIGHT) m |= right;
    if (keys & KEY_L) m |= 0x0400u;
    if (keys & KEY_R) m |= 0x0800u;
    // ZL/ZR (New 3DS, Azahar) = L2/R2: R2 is the look mask +0x140 of profile 0
    // (action 14, 0x80040AEC). An old 3DS has no ZL/ZR, so it has no look.
    if (keys & KEY_ZL) m |= 0x0100u;
    if (keys & KEY_ZR) m |= 0x0200u;
    if (keys & KEY_B) m |= 0x4000u;
    if (keys & KEY_A) m |= 0x2000u; // Circle: profile-0 +0x134/+0x136 (door/check action).
    if (cp.dy > 28) m |= 0x0010u;
    if (cp.dy < -28) m |= 0x0040u;
    if (cp.dx < -28) m |= left;
    if (cp.dx > 28) m |= right;
    return m;
}


// Hold L+R at launch for a physical-device top-screen bisect. These are
// diagnostic colors, not a gameplay screenshot or a replacement renderer.
void top_screen_cpu_probe() {
    consoleClear();std::printf("LEGENDS3DS " MML_CHECKPOINT_VERSION "\nTOP SCREEN TEST 1/2\n\nAutomatic display diagnostic.\nTop should show red/green/blue.\nA: continue to GPU test\nSTART: exit\n");
    gfxFlushBuffers();
    while(aptMainLoop()){
        hidScanInput();const auto keys=hidKeysDown();
        if(keys&KEY_START)throw std::runtime_error("top screen CPU test stopped");
        if(keys&KEY_A)break;
        u16 width=0,height=0;auto* fb=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,&width,&height);
        if(!fb||!width||!height)throw std::runtime_error("top screen CPU framebuffer unavailable");
        const size_t pixels=size_t(width)*height;
        for(size_t i=0;i<pixels;++i){const size_t band=(i/width)*3u/height;
            fb[3*i+0]=band==2?255:0;fb[3*i+1]=band==1?255:0;fb[3*i+2]=band==0?255:0;}
        if(R_FAILED(GSPGPU_FlushDataCache(fb,pixels*3u)))throw std::runtime_error("top CPU cache flush failed");
        gfxScreenSwapBuffers(GFX_TOP,false);gspWaitForVBlank();
    }
}
void top_screen_gpu_probe() {
    consoleClear();std::printf("LEGENDS3DS " MML_CHECKPOINT_VERSION "\nTOP SCREEN TEST 2/2\n\nTop should be bright cyan.\nNo geometry/shader/fade involved.\nA: selected renderer\nX: safe0143 | B: textures off\nLEFT: UV terrain | RIGHT: UV player\nSTART: exit\n");
    gfxFlushBuffers();
    while(aptMainLoop()){
        hidScanInput();const auto keys=hidKeysDown();
        if(keys&KEY_START)throw std::runtime_error("top screen GPU test stopped");
        if(keys&KEY_DLEFT){mml_renderer_gate_set(&g_renderer_gate,MML_RENDER_BATCHING_TEXTURES_OFF);g_hardware_scene_draw=HardwareSceneDraw::TerrainOnly;break;}
        if(keys&KEY_DRIGHT){mml_renderer_gate_set(&g_renderer_gate,MML_RENDER_BATCHING_TEXTURES_OFF);g_hardware_scene_draw=HardwareSceneDraw::PlayerOnly;break;}
        if(keys&KEY_X){mml_renderer_gate_set(&g_renderer_gate,MML_RENDER_0143_FALLBACK);break;}
        if(keys&KEY_B){mml_renderer_gate_set(&g_renderer_gate,MML_RENDER_BATCHING_TEXTURES_OFF);break;}
        if(keys&KEY_A)break;
        (void)acquire_gpu_frame("cyan clear");
        C3D_RenderTargetClear(g_top_target,C3D_CLEAR_ALL,0x00FFFFFFu,0);
        // Clear/transfer only: do not bind unused 3D framebuffer state.
        // Citro3D1.7.1 exposes used on its public render-target structure.
        g_top_target->used=true;
        submit_gpu_frame();
    }
    consoleClear();
}
void init_gpu_target(bool& gpu_ready) {
    if (!C3D_Init(kGpuCommandBufferBytes)) throw std::runtime_error("C3D_Init failed");
    gpu_ready=true;
    boot_log(MML_BOOT_C3D, "citro3d");

    g_top_target = C3D_RenderTargetCreate(240,400,GPU_RB_RGBA8,GPU_RB_DEPTH24_STENCIL8);
    if (!g_top_target) throw std::runtime_error("top render target allocation failed");
    C3D_RenderTargetSetOutput(g_top_target,GFX_TOP,GFX_LEFT,DISPLAY_TRANSFER_FLAGS);
}
void init_gpu(bool& gpu_ready) {
    if(!gpu_ready)init_gpu_target(gpu_ready);
    (void)acquire_gpu_frame("shader and resource initialization",false);
    const bool uv = use_uv_renderer();
    const u8* shader_bytes = uv ? vshader_uv_shbin : vshader0143_shbin;
    const u32 shader_size = uv ? vshader_uv_shbin_size : vshader0143_shbin_size;
    g_shader_dvlb = DVLB_ParseFile(const_cast<u32*>(reinterpret_cast<const u32*>(shader_bytes)), shader_size);
    if (!g_shader_dvlb) throw std::runtime_error("shader parse failed");
    if (R_FAILED(shaderProgramInit(&g_shader_program))) throw std::runtime_error("shader program initialization failed");
    g_shader_program_ready=true;
    if (R_FAILED(shaderProgramSetVsh(&g_shader_program,&g_shader_dvlb->DVLE[0]))) throw std::runtime_error("vertex shader initialization failed");
    C3D_BindProgram(&g_shader_program);
    boot_log(MML_BOOT_SHADER, uv ? "uv shader" : "0143 shader");

    g_u_projection = shaderInstanceGetUniformLocation(g_shader_program.vertexShader,"projection");
    g_u_model_view = shaderInstanceGetUniformLocation(g_shader_program.vertexShader,"modelView");
    if(g_u_projection<0||g_u_model_view<0)throw std::runtime_error("required shader matrix uniform missing");
    hardware_test_trace("# native_shader_uniforms,projection=%d,model_view=%d,renderer=%u",
        g_u_projection,g_u_model_view,unsigned(g_renderer_gate.active));
    Mtx_PerspTilt(&g_projection,C3D_AngleFromDegrees(g_view_settings.vertical_fov_degrees),l3::kFrontendAspect,l3::kFrontendNear,l3::kFrontendFar,false);
    C3D_CullFace(GPU_CULL_NONE);
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    if (alpha_requested()) C3D_AlphaTest(true, GPU_GREATER, 0);
    if (uv) configure_texenv_uv(false); else configure_texenv_0143();
}

void shutdown_gpu() {
    // Submit any partial frame before draining it. The following acquisition
    // waits for previous draw/transfer completion before a single free occurs.
    if(g_gpu_frame_open)submit_gpu_frame();
    (void)acquire_gpu_frame("GPU resource shutdown",false);
    // This acquired frame has no target, state commands or draw. Close the
    // CPU frame without claiming a new GPU resource lease.
    submit_gpu_frame(false);
    release_all_render_resources();
    if (g_shader_program_ready) shaderProgramFree(&g_shader_program);
    g_shader_program_ready=false;
    if (g_shader_dvlb) DVLB_Free(g_shader_dvlb);
    g_shader_dvlb=nullptr;
    if (g_top_target) C3D_RenderTargetDelete(g_top_target);
    g_top_target=nullptr;
    C3D_Fini();
}

void wait_for_exit_on_error(const std::string& message) {
    std::printf("\x1b[0;0HLegends3DS " MML_CHECKPOINT_VERSION " ERROR\n\n%s\n\nRenderer: %s\nBoot stage: %u\nError code: 0x%08lX\n\nExpected cooked data at:\n%s\n\nPress START to exit.\n",
                message.c_str(), renderer_stage_name(g_renderer_gate.active),
                unsigned(g_boot_diag.stage), (unsigned long)g_boot_diag.error_code, kDataRoot);
    // Error reporting must remain responsive even if a display clock stopped.
    while (aptMainLoop()) { hidScanInput(); if (hidKeysDown() & KEY_START) break; gfxFlushBuffers(); svcSleepThread(1000000); }
}

std::string area_materials_path(size_t area, bool player) {
    char rel[96];
    std::snprintf(rel, sizeof(rel), player ? "materials/player_area_%02lu.l3mc" : "materials/area_%02lu.l3mc",
                  (unsigned long)area);
    return stage_path(rel);
}

l3::MaterialCache load_area_materials(size_t area, bool player, uint64_t remaining,
                                     uint64_t& resident) {
    const auto bytes=read_binary(area_materials_path(area,player));
    resident=l3::preflight_area_material_cache(bytes,remaining);
    return l3::load_l3material_cache(bytes,false);
}

// Swaps in ebd/area_NN<v>.l3ebd for map area n (its actor materials follow through g_area_variant).
bool apply_area_variant(l3::RuntimeSession& session,size_t area,char v) {
    if(area>=g_area_variant.size())return false;
    try{
        char rel[48];std::snprintf(rel,sizeof(rel),"ebd/area_%02lu%c.l3ebd",static_cast<unsigned long>(area),v);
        const auto p=stage_path(rel);
        FILE* f=std::fopen(p.c_str(),"rb");if(!f)return false;std::fclose(f);
        const size_t n=session.replace_map_area_ebd(area,l3::load_l3ebd_directory(read_binary(p),true));
        g_area_variant[area]=v;
        hardware_test_trace("# area_variant,stage=%u,area=%lu,variant=%c,locations=%lu",unsigned(g_stage),(unsigned long)area,v,(unsigned long)n);
        return true;
    }catch(const std::exception&){g_area_variant[area]=0;return false;}
}

void rebuild_actor_materials(size_t area,uint64_t remaining) {
    release_actor_materials();
    if(!actor_textures_requested()||!g_sidecars_bound)return;
    try{
        char rel[96];
        if(area<g_area_variant.size()&&g_area_variant[area])
            std::snprintf(rel,sizeof(rel),"materials/actor_area_%02lu%c.l3mc",static_cast<unsigned long>(area),g_area_variant[area]);
        else std::snprintf(rel,sizeof(rel),"materials/actor_area_%02lu.l3mc",static_cast<unsigned long>(area));
        const auto bytes=read_binary(stage_path(rel));
        const auto cache=l3::load_actor_material_cache(bytes,std::min(remaining,l3::kActorMaterialDecodedLimit));
        g_actor_materials.reserve(cache.entries.size());
        size_t over_budget=0;
        for(const auto& e:cache.entries){
            if(!e.resolved)continue;
            // A page past the area's GPU texture budget stays untextured on its
            // own; the rest of the cache is kept (the cook sizes it to fit).
            if(g_owned_texture_bytes>kAreaTextureLimit-kTexturePageBytes){++over_budget;continue;}
            GpuMaterial m;m.material_word=e.material_word;g_actor_materials.push_back(m);
            auto& owned=g_actor_materials.back();owned.texture_ready=upload_material_texture(&e,owned.texture);
        }
        char label[200];std::snprintf(label,sizeof(label),
            "actor_materials area=%lu pages=%lu gpu_bytes=%lu cache_decoded_policy=1048576 allocator_overhead=EXCLUDED shade=UNKNOWN alpha=UNKNOWN",
            static_cast<unsigned long>(area),static_cast<unsigned long>(g_actor_materials.size()),
            static_cast<unsigned long>(g_actor_materials.size()*kTexturePageBytes));
        boot_log(MML_BOOT_DATA,label);
        if(over_budget){std::snprintf(label,sizeof(label),"actor_materials over_budget=%lu (untextured)",(unsigned long)over_budget);boot_log(MML_BOOT_DATA,label);}
    }catch(const std::exception& error){
        release_actor_materials();boot_log(MML_BOOT_DATA,error.what());
        boot_log(MML_BOOT_DATA,"actor texture optional cache rejected; flat gray fallback retained");
    }
}

// The area's background layers (0x80022FD4 at area setup): bg/area_NN.l3bg
// and its pages materials/bg_area_NN.l3mc. Absent files: no layers.
void rebuild_stage_bg(size_t area) {
    if(!g_sidecars_bound)return;
    char bg_rel[64],mc_rel[64];
    std::snprintf(bg_rel,sizeof(bg_rel),"bg/area_%02lu.l3bg",(unsigned long)area);
    std::snprintf(mc_rel,sizeof(mc_rel),"materials/bg_area_%02lu.l3mc",(unsigned long)area);
    const auto bg_path=stage_path(bg_rel);
    FILE* f=std::fopen(bg_path.c_str(),"rb");if(!f)return;std::fclose(f);
    try{
        l3::SourceBgProfile profile;
        if(!l3::load_source_bg_profile(read_binary(bg_path,512u*1024u),profile))throw std::runtime_error("stage bg L3BG rejected");
        l3::init_source_bg_layers_80022fd4(profile,g_stage_bg_layers);
        g_stage_bg_camera_state={};g_stage_bg_prev_eye.reset();
        const auto cache=l3::load_l3material_cache(read_binary(stage_path(mc_rel)),false);
        for(const auto& e:cache.entries){
            if(!e.resolved)continue;
            GpuMaterial m;m.material_word=e.material_word;g_stage_bg_materials.push_back(m);
            auto& owned=g_stage_bg_materials.back();owned.texture_ready=upload_material_texture(&e,owned.texture);
        }
        g_stage_bg_active=true;
        char label[128];std::snprintf(label,sizeof(label),"stage_bg area=%lu pages=%lu source=80022FD4+80023144",
            (unsigned long)area,(unsigned long)g_stage_bg_materials.size());
        boot_log(MML_BOOT_DATA,label);
    }catch(const std::exception& error){
        g_stage_bg_layers={};g_stage_bg_active=false;boot_log(MML_BOOT_DATA,error.what());
    }
}

void preflight_current_terrain(const l3::RuntimeMap& map,
                               const l3::St00RenderSource& render, size_t area) {
    validate_area_vertex_budget(map,render,area);
    if (!use_uv_renderer() || !use_material_batches()) return;
    uint64_t resident=0, pages=0;
    for (const bool player : {false,true}) {
        if (player ? !player_textures_requested() : !terrain_textures_requested()) continue;
        // Keep only one bounded sidecar input buffer during admission. The
        // outgoing decoded caches stay intact until all sidecars are admitted.
        const auto bytes=read_binary(area_materials_path(area,player));
        resident+=l3::preflight_area_material_cache(bytes,kAreaMaterialDecodedLimit-resident);
        const auto h=l3::inspect_l3material_cache(bytes,false);
        pages+=(player || all_terrain_textures_requested()) ? h.resolved_count : std::min<uint32_t>(h.resolved_count,1u);
        if (pages>kAreaTextureLimit/kTexturePageBytes)
            throw std::runtime_error("area combined terrain/player texture policy exceeded");
    }
}

void rebuild_current_terrain(const l3::RuntimeMap& map,
                             const l3::St00RenderSource& render,
                             l3::MaterialCache* terrain_cache,
                             l3::MaterialCache* player_cache,
                             size_t area) {
    preflight_current_terrain(map,render,area);
    // Drop the outgoing GPU and CPU material residency before decoding the next
    // area's caches. The map/render package remains shared until package unload.
    release_all_render_resources();
    *terrain_cache={};
    *player_cache={};
    if (!use_uv_renderer()) {
        rebuild_terrain_0143(map, render, area);
        return;
    }
    if (!use_material_batches()) {
        rebuild_terrain_uv_flat(map, render, area);
        rebuild_actor_materials(area,kAreaMaterialDecodedLimit);
        rebuild_stage_bg(area);
        return;
    }

    uint64_t terrain_resident=0, player_resident=0;
    if (terrain_textures_requested()) {
        *terrain_cache = load_area_materials(area,false,kAreaMaterialDecodedLimit,terrain_resident);
        rebuild_terrain_batches(map, render, terrain_cache, area);
        if (g_texture_count) boot_log(MML_BOOT_FIRST_TEXTURE, "terrain texture upload");
    } else {
        rebuild_terrain_batches(map, render, nullptr, area);
    }

    if (player_textures_requested()) {
        *player_cache = load_area_materials(area,true,kAreaMaterialDecodedLimit-terrain_resident,player_resident);
        rebuild_player_materials(player_cache);
    }
    rebuild_actor_materials(area,kAreaMaterialDecodedLimit-terrain_resident-player_resident);
    rebuild_stage_bg(area);
}

} // namespace

// Main phase 9's own packets: the closing curtain 0x80016E90 (sub 1) and,
// from sub 2, a black screen with the GAME OVER POLY_FT4 0x80016DAC (subs
// 3..5), through the PS1 packet path the front end uses.
void draw_game_over_overlay(const l3::SourceGameOverState& go) {
    if(go.sub>=2)(void)draw_source_subtract_uv(255,255,255,320,240);   // nothing else is drawn
    std::vector<std::array<uint32_t,9>> packets;std::vector<uint8_t> lengths;
    const auto xy=[](int x,int y){return uint32_t(uint16_t(int16_t(x)))|(uint32_t(uint16_t(int16_t(y)))<<16);};
    if(go.sub==1){
        for(const auto& r:l3::source_game_over_curtain_80016e90(go.timer_08)){
            packets.push_back({{0x28000000u,xy(r.x0,r.y0),xy(r.x1,r.y0),xy(r.x0,r.y1),xy(r.x1,r.y1),0,0,0,0}});lengths.push_back(5);
        }
    }
    if(go.sub>=3&&go.sub<=5){
        const auto& q=l3::kSourceGameOverQuad;
        const uint32_t clut=l3::kSourceGameOverMaterialWord>>16,tpage=l3::kSourceGameOverMaterialWord&0xffffu;
        packets.push_back({{0x2c808080u,xy(q.x0,q.y0),(clut<<16)|0x0000u,xy(q.x1,q.y0),(tpage<<16)|0x00ffu,
                            xy(q.x0,q.y1),0x8000u,xy(q.x1,q.y1),0x80ffu}});lengths.push_back(9);
    }
    if(packets.empty())return;
    g_psx_prims.clear();g_psx_ot.clear_r(kPsxOtBuckets);
    for(size_t i=0;i<packets.size();++i){
        const uint32_t packet=g_psx_prims.allocate(lengths[i],12);
        for(unsigned k=0;k<lengths[i];++k)g_psx_prims.payload(packet)[k]=packets[i][k];
        float* extra=reinterpret_cast<float*>(g_psx_prims.payload(packet)+lengths[i]);
        for(unsigned k=0;k<12;++k)extra[k]=0.f;
        g_psx_ot.add_prim(g_psx_prims,30,packet);
    }
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    const bool from_gte=g_psx_xy_from_gte;g_psx_xy_from_gte=true;
    psx_draw_ot(false,true);
    g_psx_xy_from_gte=from_gte;
    g_psx_prims.clear();g_psx_ot.clear_r(kPsxOtBuckets);
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
}


int main() {
    { volatile char top = 0; g_stack_top_estimate = reinterpret_cast<uintptr_t>(&top); }
    gfxInitDefault();
    gfxSet3D(false); // Only the left eye is rendered; explicitly own 2D output.
    gfxSetScreenFormat(GFX_TOP,GSP_BGR8_OES);
    gfxSetDoubleBuffering(GFX_TOP,true);
    consoleInit(GFX_BOTTOM,nullptr);
    mml_renderer_gate_init(&g_renderer_gate);
    mml_boot_diag_init(&g_boot_diag, __stacksize__);
    mml_diag_init(&g_runtime_diag, 0u, __stacksize__); // no invented frame-time pass threshold
    reset_boot_log();
    boot_log(MML_BOOT_GFX, "gfx + bottom console");

    hidScanInput();
    load_diagnostic_autoplay();
    if(g_autoplay.active)boot_log(MML_BOOT_GFX,"DIAGNOSTIC_AUTOPLAY=1 scripted input; display probes skipped");
    const bool top_screen_probe=!g_autoplay.active&&(MML_CHECKPOINT_DISPLAY_TEST ||
        (hidKeysHeld()&(KEY_L|KEY_R))==(KEY_L|KEY_R));
    mml_renderer_gate_set(&g_renderer_gate, choose_boot_stage(hidKeysHeld()));
    // Optional independent diagnostic gates. SELECT always overrides this file.
    if (!(hidKeysHeld() & KEY_SELECT)) {
        if (FILE* flags = std::fopen("sdmc:/3ds/Legends3DS/renderer_flags.txt", "r")) {
            unsigned mask = 0; char trailing = 0;
            const int fields = std::fscanf(flags, "%x %c", &mask, &trailing);
            std::fclose(flags);
            if (fields != 1 || !mml_renderer_gate_mask(&g_renderer_gate, mask))
                mml_renderer_gate_set(&g_renderer_gate, MML_RENDER_0143_FALLBACK);
        }
    }
    if(!MML_CHECKPOINT_DISPLAY_TEST &&
       !hardware_test_launch(g_renderer_gate,g_terrain_xyz_candidate)){gfxExit();return 0;}
    load_gameplay_profile();
    load_actor_animation_gate();
    load_actor_state_gate();
    load_actor_rng_candidate_gate();
    load_actor_texture_gate();
    hardware_test_begin(terrain_xyz_active());
    std::printf("\x1b[0;0HLEGENDS3DS " MML_CHECKPOINT_VERSION "\n\nRenderer: %s\n\nBoot bisect keys:\nSELECT 0143 fallback | L logging\nR UV | Left batching | Up one tex\nRight all terrain | X player tex\nY alpha | no key full animation\n\nLoading...\n",
                renderer_stage_name(g_renderer_gate.active));
    boot_log(MML_BOOT_GFX, "renderer gate selected");

    bool gpu_ready=false;
    try {
        // Run before any game package or shader admission: the display tests
        // remain usable even with no cooked assets installed.
        if(top_screen_probe){
            boot_log(MML_BOOT_GFX,"automatic CPU top-screen test");
            top_screen_cpu_probe();
            init_gpu_target(gpu_ready);
            top_screen_gpu_probe();
            boot_log(MML_BOOT_C3D,"GPU clear test completed by user");
        }
        // The probe may select X/B after startup flags were sampled. Bind
        // the matching camera only once that final renderer choice is owned.
        load_view_calibration();
        // A stage request (0x800C356C = 2 naming another stage) returns here
        // after the outgoing stage's resources are released: the whole
        // session and renderer are rebuilt from the new stage's data, as the
        // original reloads the overlay, map and area set.
        // DIAGNOSTIC stage boot (source_stage_load.h): straight into a later
        // stage, with no carry, when its cooked data is present.
        if(FILE* f=std::fopen("sdmc:/3ds/Legends3DS/diagnostic_stage_01516.txt","r")) {
            char text[96]{};const size_t got=std::fread(text,1,sizeof(text)-1,f);std::fclose(f);
            const auto boot=l3::parse_diagnostic_stage_boot(std::string(text,got));
            FILE* present=boot?std::fopen(data_path(l3::stage_asset_path(boot->stage,"st00.l3map").c_str()).c_str(),"rb"):nullptr;
            if(present){std::fclose(present);g_stage=boot->stage;g_stage_arrival=*boot;g_stage_carry=l3::diagnostic_stage_boot_carry();}
            hardware_test_trace("# diagnostic_stage_boot,accepted=%u,stage=%u,area=%u",unsigned(present!=nullptr),
                unsigned(boot?boot->stage:0),unsigned(boot?boot->area:0));
        }
    stage_reload:
        g_continue_pending=false;
        if(g_stage!=0){g_source_event_boot=false;g_new_game_opening=false;}
        hardware_test_trace("# stage_load,stage=%u,arrival=%u,area=%u",unsigned(g_stage),unsigned(g_stage_arrival.has_value()),
            unsigned(g_stage_arrival?g_stage_arrival->area:0));
        hardware_test_trace("# top_draw_plan,mode=%u,renderer=%u,0=all,1=terrain_only,2=player_only,empty_immediate_batches=SKIPPED",
            unsigned(g_hardware_scene_draw),unsigned(g_renderer_gate.active));
        l3::RuntimeMap boot_map;
        l3::St00RenderSource render;
        bool package_loaded = false;
        std::vector<l3::TutorialRuntimeArea> packaged_areas;
        std::optional<l3::St00SpawnCatalog> spawn_catalog;
        if (FILE* present = g_stage==0 ? std::fopen(kAreaPackagePath, "rb") : nullptr) {
            std::fclose(present);
            const u64 load_start = svcGetSystemTick();
            hardware_test_area_event("package_before", 0, 0, 0, 0, 0);
            try {
                l3::AreaPackageLimits limits;
                limits.max_file_bytes = 8u * 1024u * 1024u;
                limits.max_section_bytes = kRuntimeFileLimit;
                limits.max_decoded_bytes = 4u * 1024u * 1024u;
                limits.max_load_peak_bytes = 8u * 1024u * 1024u;
                limits.max_map_areas = 256;
                auto package = l3::load_area_package(kAreaPackagePath, limits);
                // Admit every expansion before committing. Empty structural
                // areas are skipped by diagnostic selection, not a bad package.
                bool has_terrain=false;
                for (size_t i=0;i<package.map.areas.size();++i)
                    has_terrain=validate_area_vertex_budget(package.map,package.render,i)!=0 || has_terrain;
                if (!has_terrain) throw std::runtime_error("package has no bound terrain");
                g_package_bytes = package.diagnostics.file_bytes;
                g_package_decoded_estimate = package.diagnostics.decoded_estimated_bytes;
                g_package_peak_estimate = package.diagnostics.load_peak_estimated_bytes;
                // Isolated legacy adapter: only the exact already-cooked map/render
                // pair may use the tutorial's independently supplied flow/materials.
                g_sidecars_bound = section_matches_file(package, 2, data_path("st00.l3map")) &&
                                   section_matches_file(package, 3, data_path("st00.l3render"));
                // 0.0.15.5: the generalized boot package has no section35. With
                // byte-identical sidecar map/render, apply the sidecar's original
                // startup initialization, exactly as the loose path below does.
                // Through 0.0.15.4 the package ran Area 1 without its 994 writes
                // (host tests always applied them): the floor before the first
                // door was absent and Mega Man fell out of the world.
                if (g_sidecars_bound && !package.diagnostics.map_initialization_writes) {
                    const auto initialization_path=data_path("st00.l3init");
                    if(FILE* input=std::fopen(initialization_path.c_str(),"rb")) {
                        std::fclose(input);
                        try {
                            const auto initialization=l3::load_map_initialization(
                                read_binary(initialization_path,l3::kMapInitializationMaxFileBytes),true);
                            if(!l3::apply_sidecar_map_initialization(package,initialization))
                                boot_log(MML_BOOT_DATA,"sidecar map initialization refused; package geometry retained");
                        } catch(const std::exception& error) {
                            boot_log(MML_BOOT_DATA,error.what());
                            boot_log(MML_BOOT_DATA,"sidecar map initialization UNKNOWN; package geometry retained");
                        }
                    } else boot_log(MML_BOOT_DATA,"sidecar map initialization absent UNKNOWN");
                }
                char initialization_message[112];
                std::snprintf(initialization_message,sizeof(initialization_message),
                    "map initialization profile=%lu writes=%lu temporary=%llu; absent=UNKNOWN",
                    static_cast<unsigned long>(package.diagnostics.map_initialization_profile),
                    static_cast<unsigned long>(package.diagnostics.map_initialization_writes),
                    static_cast<unsigned long long>(package.diagnostics.map_initialization_temporary_bytes));
                boot_log(MML_BOOT_DATA,initialization_message);
                boot_map = std::move(package.map);
                render = std::move(package.render);
                g_negative_materials = std::move(package.negative_materials);
                packaged_areas = std::move(package.runtime_areas);
                spawn_catalog=std::move(package.spawns);
                package.unload();
                package_loaded = true;
                g_content_source = "PACKAGE";
                hardware_test_area_event("package_loaded", 0,
                    (svcGetSystemTick() - load_start) / CPU_TICKS_PER_USEC,
                    g_package_bytes, g_package_decoded_estimate, g_package_peak_estimate);
                boot_log(MML_BOOT_DATA, g_sidecars_bound ? "package map/render; exact local sidecars" :
                         "package map/render; other bindings UNKNOWN");
            } catch (const std::exception& error) {
                // An invalid optional package never blocks the trusted loose boot.
                boot_log(MML_BOOT_DATA, error.what());
                hardware_test_area_event("package_rejected", 0,
                    (svcGetSystemTick() - load_start) / CPU_TICKS_PER_USEC, 0, 0, 0);
                g_sidecars_bound = true;
                g_package_bytes = g_package_decoded_estimate = g_package_peak_estimate = 0;
            }
        }
        if (!package_loaded) {
            const auto map_bytes=read_binary(stage_path("st00.l3map"));
            const auto render_bytes=read_binary(stage_path("st00.l3render"));
            boot_map = l3::load_l3map(map_bytes, true);
            render = l3::load_l3render(render_bytes, true);
            const auto initialization_path=stage_path("st00.l3init");
            if(FILE* input=std::fopen(initialization_path.c_str(),"rb")) {
                const bool seek_ok=std::fseek(input,0,SEEK_END)==0;
                const long length=seek_ok?std::ftell(input):-1;
                std::fclose(input);
                try {
                    if(length<0||static_cast<uint64_t>(length)>l3::kMapInitializationMaxFileBytes)
                        throw std::runtime_error("loose map initialization exceeds finite cap");
                    const auto initialization=l3::load_map_initialization(read_binary(initialization_path,l3::kMapInitializationMaxFileBytes),true);
                    const auto applied=l3::apply_map_initialization(boot_map,render,initialization,
                        l3::crc32(map_bytes.data(),map_bytes.size()),l3::crc32(render_bytes.data(),render_bytes.size()));
                    char message[80];
                    std::snprintf(message,sizeof(message),"loose map initialization writes=%lu",
                        static_cast<unsigned long>(applied.write_count));
                    boot_log(MML_BOOT_DATA,message);
                } catch(const std::exception& error) {
                    boot_log(MML_BOOT_DATA,error.what());
                    boot_log(MML_BOOT_DATA,"loose map initialization UNKNOWN; safe geometry retained");
                }
            } else boot_log(MML_BOOT_DATA,"loose map initialization absent UNKNOWN");
        }
        // Ground-tile (negative cell) bindings: st00.l3nm for ST00, the stage's own
        // negative.l3nm elsewhere (cooked only for measured overlays, ST03).
        if (terrain_xyz_active() && g_sidecars_bound && g_negative_materials.empty()) {
            const auto path = stage_path("st00.l3nm");
            if (FILE* f = std::fopen(path.c_str(), "rb")) {
                std::fclose(f);
                try {
                    auto bindings=l3::load_l3negative_materials(read_binary(path),true);
                    if (bindings.size()!=boot_map.areas.size()) throw std::runtime_error("negative material/map area count mismatch");
                    g_negative_materials=std::move(bindings);
                } catch (const std::exception& error) {
                    boot_log(MML_BOOT_DATA,error.what());
                    // Optional unknown textures never prevent geometry or safe boot.
                }
            }
        }
        if (!g_sidecars_bound) {
            // A different geometry package does not inherit tutorial palettes or
            // event bindings merely because it reuses the same material words.
            const uint32_t unbound_mask = g_renderer_gate.feature_mask &
                ~(MML_RF_TERRAIN | MML_RF_ALL_TERRAIN | MML_RF_PLAYER | MML_RF_ALPHA);
            if (!mml_renderer_gate_mask(&g_renderer_gate, unbound_mask))
                mml_renderer_gate_set(&g_renderer_gate, MML_RENDER_0143_FALLBACK);
        }
        init_gpu(gpu_ready);

        const auto refs=l3::load_l3reference(read_binary(data_path("reference.l3ref")),true);
        const auto actor_metadata=load_actor_source_metadata();
        // GTE projection for the player lease/lock-on path: InitGeom 0x8007A4F0
        // then 0x80011F48 (OFX/OFY 160/120, H 384). Those are the only EXE
        // writers of OFX/OFY/H (none in ST00). DQA/DQB keep the InitGeom
        // values; later fog writers only change IR0, which 0x80034EB8 ignores.
        if(actor_metadata.scene_view) {
            l3::SourceProjectionControls player_projection;
            l3::source_projection_init_geom_8007a4f0(player_projection);
            (void)l3::initialize_source_scene_projection_80011f48(player_projection,*actor_metadata.scene_view);
            g_boot_projection=player_projection;
            hardware_test_trace("# source_player_projection,bound=%u,owner=8007A4F0+80011F48,dq=INITGEOM",
                unsigned(l3::bind_source_projection_controls(g_source_player_gte,player_projection)));
        }
        std::optional<l3::SourceAngleSteps> actor_angle_steps;
        if (g_sidecars_bound) {
            const auto path = data_path("actor_angle.l3ref");
            if (FILE* file = std::fopen(path.c_str(), "rb")) {
                // A fixed 81-byte read bounds both malformed input and load
                // memory. This optional data never blocks the trusted boot.
                std::array<uint8_t, l3::kActorAnglePackageBytes + 1> bytes{};
                const size_t count = std::fread(bytes.data(), 1, bytes.size(), file);
                const bool read_failed = std::ferror(file) != 0;
                std::fclose(file);
                try {
                    if (read_failed) throw std::runtime_error("actor angle read failed");
                    actor_angle_steps = l3::load_l3actor_angle(bytes.data(), count);
                    boot_log(MML_BOOT_DATA, "actor angle query data CRC valid; full AI/lock-on unbound");
                } catch (const std::exception& error) {
                    boot_log(MML_BOOT_DATA, error.what());
                }
            } else boot_log(MML_BOOT_DATA, "actor angle data absent; non-axis heading UNKNOWN");
        }
        std::vector<l3::MmlMessageFile> messages;
        std::vector<l3::TutorialRuntimeArea> areas;
        if (!packaged_areas.empty()) {
            areas.resize(boot_map.areas.size());
            for (size_t i=0;i<areas.size();++i) areas[i].area_index=i;
            for (auto& area:packaged_areas) areas.at(area.area_index)=std::move(area);
            std::vector<l3::TutorialRuntimeArea>().swap(packaged_areas);
            boot_log(MML_BOOT_DATA,"package runtime table/list/EBD bound");
        } else if (g_sidecars_bound) {
            const auto flow=read_binary(stage_path("st00.l3flow"));
            const size_t flow_areas=g_stage==0?kTutorialAreaCount:l3::inspect_l3st00_flow(flow,true).area_count;
            for(size_t i=0;i<flow_areas;++i){
                char rel[64];
                std::snprintf(rel,sizeof(rel),"ebd/area_%02lu.l3ebd",(unsigned long)i);
                // A stage area whose container is not identified yet has no
                // cooked EBD: it binds map data only.
                const auto ebd_path=stage_path(rel);
                if(g_stage!=0){FILE* f=std::fopen(ebd_path.c_str(),"rb");if(!f){areas.emplace_back();areas.back().area_index=i;continue;}std::fclose(f);}
                areas.push_back(l3::load_tutorial_runtime_area(flow,read_binary(ebd_path),i,true));
            }
            // Map areas beyond the overlay's tables bind map data only.
            while(areas.size()<boot_map.areas.size()){areas.emplace_back();areas.back().area_index=areas.size()-1;}
        } else {
            // No guessed table/list/EBD selection: these areas bind map data only.
            areas.resize(boot_map.areas.size());
            for (size_t i=0;i<areas.size();++i) areas[i].area_index=i;
        }
        if(g_stage==0 && g_sidecars_bound && !spawn_catalog){
            const auto path=data_path("st00.l3spawn");
            if(FILE* present=std::fopen(path.c_str(),"rb")){
                std::fclose(present);
                try {spawn_catalog=l3::load_l3st00_spawn(read_binary(path),true);}
                catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
            }
        }
        // Field stages: the overlay's own E0/00 table (stages/stNN/spawn.l3spawn).
        if(g_stage!=0 && !spawn_catalog){
            const auto path=stage_path("spawn.l3spawn");
            if(FILE* present=std::fopen(path.c_str(),"rb")){
                std::fclose(present);
                try {spawn_catalog=l3::load_l3st00_spawn(read_binary(path),true);}
                catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
                if(spawn_catalog&&spawn_catalog->areas.size()<=areas.size()){
                    for(size_t i=0;i<spawn_catalog->areas.size();++i)areas[i].conditional_spawns=std::move(spawn_catalog->areas[i]);
                    hardware_test_trace("# stage_spawn_catalog,stage=%d,areas=%lu,source=E0/00,behavior=SOURCE_BACKED_PARTIAL",
                        int(g_stage),(unsigned long)spawn_catalog->areas.size());
                }
                spawn_catalog.reset();
            }
        }
        if(spawn_catalog && areas.size()==l3::kSt00SpawnAreaCount){
            for(size_t i=0;i<areas.size();++i)areas[i].conditional_spawns=std::move(spawn_catalog->areas[i]);
            spawn_catalog.reset();
            boot_log(MML_BOOT_DATA,"conditional source spawn catalog bound");
        }
        if (g_stage==0 && g_sidecars_bound) {
            messages.push_back(l3::load_l3message(read_binary(data_path("messages/st00_01.l3msg")),true));
            messages.push_back(l3::load_l3message(read_binary(data_path("messages/st00_02.l3msg")),true));
        }
        // Other stages: one bank per area index (stages/stNN/messages/area_NN.l3msg,
        // the area container's .msg), an empty bank where an area has none.
        if (g_stage!=0) {
            size_t loaded=0;
            for(size_t i=0;i<boot_map.areas.size();++i){
                char rel[40];std::snprintf(rel,sizeof(rel),"messages/area_%02u.l3msg",unsigned(i));
                l3::MmlMessageFile bank;
                if(FILE* f=std::fopen(stage_path(rel).c_str(),"rb")){
                    std::fclose(f);
                    try{bank=l3::load_l3message(read_binary(stage_path(rel)),true);++loaded;}
                    catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
                }
                messages.push_back(std::move(bank));
            }
            hardware_test_trace("# stage_message_banks,stage=%u,areas=%lu,loaded=%lu",unsigned(g_stage),
                (unsigned long)boot_map.areas.size(),(unsigned long)loaded);
            // ST03: Roll's workshop bank (SUPPORT.BIN STFF_FD.MSG) after the area banks.
            g_workshop_bank=-1;
            if(g_stage==3)try{
                messages.push_back(l3::load_l3message(read_binary(stage_path("messages/support.l3msg")),true));
                g_workshop_bank=int(messages.size()-1);
            }catch(const std::exception&){}
            hardware_test_trace("# workshop_bank,index=%d",g_workshop_bank);
        }
        if (areas.empty() || areas.size()!=boot_map.areas.size())
            throw std::runtime_error("area binding count differs from loaded map");
        boot_log(MML_BOOT_DATA, g_sidecars_bound ? "map/render/ref/flow/messages/ebd bound" : "map/render bound; gameplay records unbound");
        size_t ebd_source_bytes=0, ebd_payload_areas=0;
        for(const auto& area:areas) {
            ebd_source_bytes+=area.ebd.source_payload.size();
            if(!area.ebd.source_payload.empty())++ebd_payload_areas;
        }
        char ebd_label[128];
        std::snprintf(ebd_label,sizeof(ebd_label),
            "EBD retained source bytes=%lu payload areas=%lu class20 actor resource subset bound",
            (unsigned long)ebd_source_bytes,(unsigned long)ebd_payload_areas);
        boot_log(MML_BOOT_DATA,ebd_label);

        const std::array<const char*,l3::kPlayerComponentSlots> model_names{{
            "body.l3model","head.l3model","right.l3model","left.l3model","feet.l3model"}};
        std::array<l3::PbdModel,l3::kPlayerComponentSlots> models{};
        for(size_t i=0;i<models.size();++i)
            models[i]=l3::load_l3model(read_binary(data_path((std::string("player/")+model_names[i]).c_str())),true);
        const auto composition=l3::load_l3player_composition(read_binary(data_path("player/player.l3pc")),true);
        const auto animation=l3::load_l3animation(read_binary(data_path("player/main.l3anim")),true);
        // Left-arm keys/poses for requests 0x60..0x7F (PL00L04S/M with the
        // Buster loadout); without it the fire pose is held (main pose only).
        std::optional<l3::PbdAnimation> left_arm_animation;
        if(FILE* f=std::fopen(data_path("player/left.l3anim").c_str(),"rb")){
            std::fclose(f);
            try{left_arm_animation=l3::load_l3animation(read_binary(data_path("player/left.l3anim")),true);}
            catch(const std::exception& e){boot_log(MML_BOOT_DATA,e.what());}
        }
        l3::SourcePlayerAnimationBanks fire_banks;fire_banks.main=&animation;
        if(left_arm_animation)fire_banks.left_arm_04=&*left_arm_animation;
        l3::SourceOverlayTrack fire_overlay;
        const auto skeleton=l3::load_l3skeleton(read_binary(data_path("player/main.l3skel")),true);
        const auto source_buster_profile=l3::load_source_buster_profile(
            read_binary(data_path("player/buster.l3bp")),true);
        l3::SourceBusterPlayer source_buster_player;
        // Tutorial loadout via the 0x8003BE6C restore branch: +170 = 0,
        // +171 = 1 (MEASURED in PCSX-Redux at first tutorial control).
        l3::initialize_source_buster_lanes_8003be6c(
            source_buster_profile,source_buster_player,0,1);
        // 0.0.15.12 enemy-reward pickups (0x80046B34 / subtype 0x87). Optional
        // owner-local L3RW tables; without them defeat rewards stay queued.
        l3::SourceRewardProfile source_reward_profile;
        {
            const auto path=data_path("reward.l3rw");
            if(FILE* present=std::fopen(path.c_str(),"rb")){
                std::fclose(present);
                if(!l3::load_source_reward_profile(read_binary(path),source_reward_profile))
                    boot_log(MML_BOOT_DATA,"reward.l3rw rejected; rewards held");
                else boot_log(MML_BOOT_DATA,"reward pickups 0x80046B34/0x8004602C bound (L3RW)");
            } else boot_log(MML_BOOT_DATA,"reward.l3rw absent; rewards held");
        }
        // Original global80098798 owns the shared24-slot projection leases.
        // The inherited native frontend has already reserved its low8 bits;
        // retain this owner across frames and reset it with the child pools.
        std::optional<uint32_t> source_buster_proxy_mask=0xffu;
        auto local_visuals=l3::build_player_visuals(models,composition,nullptr);
        // 0x8002786C set 0 (plain arms): the cooked *_set0 arm banks replace
        // set 2's (BUSTER_ARM_MESH_SET.md). Swapped on area entry below.
        std::vector<l3::PlayerVisualPrimitive> other_visuals;
        bool set0_cooked=false;
        {
            auto models0=models;
            for(const auto& [slot,name]:{std::pair<l3::PlayerComponentSlot,const char*>{l3::PlayerComponentSlot::RightArm,"right_set0.l3model"},
                                         {l3::PlayerComponentSlot::LeftArm,"left_set0.l3model"}}){
                const auto path=data_path((std::string("player/")+name).c_str());
                if(FILE* f=std::fopen(path.c_str(),"rb")){std::fclose(f);
                    try{models0[size_t(slot)]=l3::load_l3model(read_binary(path),true);set0_cooked=true;}
                    catch(const std::exception& e){boot_log(MML_BOOT_DATA,e.what());}}
            }
            if(set0_cooked)other_visuals=l3::build_player_visuals(models0,composition,nullptr);
            boot_log(MML_BOOT_PLAYER,set0_cooked?"ARM_SETS=2 (0x8002786C sets 2 and 0)":"ARM_SETS=1 (set 2 only; *_set0 arms absent)");
        }
        uint8_t active_arm_set=2;
        l3::SourcePlayerLoadout arm_loadout;   // tutorial: +0x44E = 1 (MEASURED), +0x173 = 1
        int arm_area_key=-1;
        // Retain only the source head-part UV templates. Actual native draw
        // primitives are reset when the original phase-7 caller requests it.
        // NEW GAME -> opening. The original menu starts stage 0 with flag 1540,
        // whose ST00 poll entry starts event 1 (0x801010C4): Area 0 scene,
        // phases 0..6, then the phase-7 hand-off 0x80101274 into Area 1. When
        // the title will run and every cooked event-1 asset is present, boot
        // the same source event path SOURCE_EVENT_BOOT=1 selects, with its
        // scene owners, instead of the direct hand-off spawn. opening_skip.txt
        // keeps the old direct hand-off (tutorial-route tests).
        bool title_will_run=false;
        if(g_stage==0&&g_sidecars_bound&&use_uv_renderer()){
            const auto present=[](const char* p){FILE* f=std::fopen(p,"r");if(!f)return false;std::fclose(f);return true;};
            title_will_run=!present("sdmc:/3ds/Legends3DS/diagnostic_spawn_01414.txt")&&
                (!g_autoplay.active||present("sdmc:/3ds/Legends3DS/diagnostic_title.txt"));
            const bool assets=actor_metadata.event_poll&&actor_metadata.event_phase2&&actor_metadata.event_command&&
                actor_metadata.fade_startup&&actor_metadata.event_phase5&&actor_metadata.event_phase6;
            if(title_will_run&&assets&&!present("sdmc:/3ds/Legends3DS/opening_skip.txt")&&!g_source_event_boot){
                g_new_game_opening=true;g_source_event_boot=true;
                g_source_scene_e0=g_source_scene_actor40=g_source_scene_textures=g_source_scene_camera=true;
            }
            // The C0 palette objects (0x80017478) run in every ST00 area, not
            // only after the opening: Continue and autoplay starts reach the
            // tutorial areas through transition_to_location, which respawns
            // each area's C0 records, so load the profile for any ST00 start.
            {
                try{
                    l3::SourcePaletteC0Profile profile;
                    if(present(data_path("source_palette_c0.l3c0").c_str())&&present(data_path("materials/palette_bank_00.l3pb").c_str())&&
                       l3::load_source_palette_c0_profile(read_binary(data_path("source_palette_c0.l3c0"),l3::kSourcePaletteC0ProfileBytes),profile)&&
                       l3::load_source_palette_bank(read_binary(data_path("materials/palette_bank_00.l3pb"),l3::kSourcePaletteBankBytes),g_palette_buffer))
                        g_palette_c0=profile;
                    if(g_palette_c0)(void)l3::parse_source_scene_face_profile(g_palette_c0->face_block.data(),g_palette_c0->face_block.size(),g_face_profile);
                }catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
                boot_log(MML_BOOT_DATA,g_palette_c0?"PALETTE_C0=1 0x80017478 subtypes 3/4, buffer 0x800AD168":"PALETTE_C0=0 profile/bank absent");
            }
            boot_log(MML_BOOT_DATA,g_new_game_opening?"NEW_GAME_OPENING=1 ST00 event1 0x801010C4 phases0..7 then handoff 0x80101274"
                :assets?"NEW_GAME_OPENING=0 direct handoff":"NEW_GAME_OPENING=0 event1 assets absent; direct handoff");
        }
        const auto head_uv_baseline=g_source_event_boot?l3::capture_source_event_head_uv_baseline(
            models[static_cast<size_t>(l3::PlayerComponentSlot::Head)],local_visuals):
            std::optional<l3::SourceEventHeadUvBaseline>{};
        if(g_source_event_boot)hardware_test_trace("# source_head_uv_owner,admitted=%u,records=%lu,full_face_animation=false",
            unsigned(head_uv_baseline.has_value()),(unsigned long)(head_uv_baseline?head_uv_baseline->record_count():0));
        auto player_material_words=l3::collect_player_visual_material_words(local_visuals);
        for(const auto w:l3::collect_player_visual_material_words(other_visuals))
            if(std::find(player_material_words.begin(),player_material_words.end(),w)==player_material_words.end())
                player_material_words.push_back(w);
        std::vector<l3::PosedPlayerVisualPrimitive> player_pose_storage(std::max(local_visuals.size(),other_visuals.size()));
        const auto& fallback_action=choose_probe_action(animation);
        boot_log(MML_BOOT_PLAYER, "player model/composition/animation/skeleton");

        L3QolSettings qol{}; l3_qol_settings_defaults(&qol);
        l3::RuntimeSession session(std::move(boot_map),std::move(areas[0]),std::move(messages),qol);
        session.set_stage(g_stage);   // 0x800C1B60
        // Data's Save (ST03 message op 0xAC, main phase 6): the 3DS save file stands in for the
        // memory card (CANDIDATE: no card/slot screen, one slot; the native .l3sv format has no stage
        // field, so the checkpoint id carries stage << 8 | area behind a marker bit).
        session.set_save_writer([&session](const l3::RuntimeSaveState& st)->bool{
            std::vector<uint8_t> bytes;
            try{bytes=l3::cook_l3save(st);}catch(...){return false;}
            const char* tmp="sdmc:/3ds/Legends3DS/save_01516.l3sv.tmp";const char* dst="sdmc:/3ds/Legends3DS/save_01516.l3sv";
            FILE* f=std::fopen(tmp,"wb");if(!f)return false;
            const bool ok=std::fwrite(bytes.data(),1,bytes.size(),f)==bytes.size();
            if(std::fclose(f)!=0||!ok){std::remove(tmp);return false;}
            std::remove(dst);   // rename onto an existing file fails on the SD devoptab
            if(std::rename(tmp,dst)!=0){std::remove(tmp);return false;}
            hardware_test_trace("# data_save,written=1,bytes=%lu,area=%u,hp=%u",(unsigned long)bytes.size(),unsigned(st.area_id),unsigned(st.hp));
            // The memory-card block itself (0x80065064 + 0x80065384), slot 1, beside the native file.
            static std::optional<l3::ExeExcerpt> save_exe;
            try{if(!save_exe)save_exe=l3::load_exe_excerpt(read_binary(data_path("frontend/option.l3ex")));}catch(...){}
            std::array<uint8_t,l3::kSourceSaveBlockBytes> block{};
            auto in=session.source_save_block_inputs(0);
            in.globals_800c1b10[0x55]=g_option_settings.free_look_800c1b65;in.globals_800c1b10[0x56]=g_option_settings.lock_on_800c1b66;
            in.globals_800c1b10[0x58]=g_option_settings.sound_800c1b68;in.globals_800c1b10[0x59]=g_option_settings.map_800c1b69;
            if(save_exe&&l3::build_source_save_block_80065064(*save_exe,in,block)){
                if(FILE* bf=std::fopen("sdmc:/3ds/Legends3DS/save_01516_slot1.blk","wb")){
                    const bool bok=std::fwrite(block.data(),1,block.size(),bf)==block.size();std::fclose(bf);
                    hardware_test_trace("# data_save_block,written=%u,stage=%u,title_time=%u",unsigned(bok),unsigned(block[0x100]),unsigned(session.frame_counter()/30u));
                }
            } else hardware_test_trace("# data_save_block,written=0,reason=excerpt");
            return true;
        });
        // This native entry is a fresh diagnostic session, not a restored retail
        // save. The original fresh initializer proves selector1 only here.
        session.initialize_fresh_source_statistics_8001326c();
        // New Game (stage 0 from the title): main phases 0 and 1 set the baseline flags.
        // Later stages keep them through the stage carry (apply_stage_load).
        if(g_stage==0){
            session.initialize_source_game_start_flags_80015634();
            if(!g_source_event_boot)session.apply_skipped_opening_event1_end();
            hardware_test_trace("# game_start_flags,source=80015634,opening=%u,f1fe=%u,f527=%u,f5c0=%u",unsigned(g_source_event_boot),
                unsigned(session.story_flag(0x1FE)),unsigned(session.story_flag(0x527)),unsigned(session.story_flag(0x5C0)));
        }
        if(g_palette_c0)session.bind_scene_e0_uv_frames(&g_palette_c0->e0_uv_frames);
        session.set_reference_tables(refs);
        session.set_actor_angle_steps(actor_angle_steps?&*actor_angle_steps:nullptr);
        // 0.0.15.15: ST00 E0/06 tutorial message triggers (owner-local L3TR).
        if(g_stage==0&&g_sidecars_bound){
            const auto path=data_path("st00.l3tr");
            if(FILE* present=std::fopen(path.c_str(),"rb")){
                std::fclose(present);
                try{
                    session.bind_tutorial_triggers(std::make_shared<const l3::TutorialTriggerCatalog>(
                        l3::load_l3tutorial_triggers(read_binary(path),true)));
                    boot_log(MML_BOOT_DATA,"tutorial triggers E0/06 0x80114424 bound (L3TR)");
                }catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
            }
        }
        // 0.0.15.0: one combat owner. When the source actor/Buster path is active
        // (enhanced renderer + ACTOR_STATE_FIELDS + SOURCE_ACTOR_PROXY) the
        // historical candidate projectile and candidate lock-on are retired. The
        // 0143 safe path keeps the historical candidate behavior unchanged.
        const bool source_combat_active=g_source_actor_proxy&&actor_state_fields_requested();
        session.set_candidate_combat_enabled(!source_combat_active);
        boot_log(MML_BOOT_DATA,source_combat_active
            ?"COMBAT_OWNER=SOURCE Buster80035724/800433C0 hit/defeat; candidate projectile+lock-on retired; lock-on80034EB8 camera owner UNKNOWN"
            :"COMBAT_OWNER=CANDIDATE historical projectile path (source combat inactive)");
        for(size_t i=1;i<areas.size();++i) session.register_area(i,std::move(areas[i]));
        std::vector<l3::TutorialRuntimeArea>().swap(areas);
        const auto& map = session.active_map();
        g_current_area=next_diagnostic_area(map,render,0);
        auto spawn=first_positive_cell_center(map,g_current_area);
        uint16_t inspection_yaw=0;
        // 0.0.15.0 M2: without the source opening scene, begin where the
        // original first gives Mega Man to the player (0x80101274 handoff:
        // Area 1). The earlier first-positive-cell diagnostic spawn placed
        // him inside a solid Area 0 block, which the contact solver could
        // not resolve and which led to the reported map-edge escape.
        // 0.0.15.4: the handoff must precede the terrain-XYZ inspection entry.
        // Through 0.0.15.3 it was an else-branch of that default-on renderer
        // path, so the enhanced build never reached it and booted into the
        // Area 0 inspection camera instead.
        bool handoff_spawn=false;
        if(g_stage==0&&!g_source_event_boot) {
            constexpr auto& handoff=l3::kSourceSt00OpeningHandoff;
            if(handoff.destination_area<map.areas.size()&&
               validate_area_vertex_budget(map,render,handoff.destination_area)) {
                g_current_area=handoff.destination_area;
                spawn={handoff.x,handoff.y,handoff.z};inspection_yaw=handoff.heading;handoff_spawn=true;
                boot_log(MML_BOOT_DATA,"BOOT_SPAWN=SOURCE_HANDOFF_80101274 area1 opening_scene=SKIPPED");
            } else boot_log(MML_BOOT_DATA,"BOOT_SPAWN=DIAGNOSTIC handoff area unavailable");
        }
        if(g_stage_arrival) {
            // 0x80015EE8 at the stage request's transition lanes.
            g_current_area=g_stage_arrival->area;
            spawn={g_stage_arrival->position[0],g_stage_arrival->position[1],g_stage_arrival->position[2]};
            inspection_yaw=g_stage_arrival->heading;handoff_spawn=true;
            boot_log(MML_BOOT_DATA,"BOOT_SPAWN=STAGE_REQUEST 0x80015EE8 lanes");
        }
        if (!handoff_spawn && terrain_xyz_active()) { const auto entry=inspection_entry(map,render,g_current_area); spawn={entry.origin.x,entry.origin.y,entry.origin.z}; inspection_yaw=entry.yaw; }
        load_diagnostic_spawn(map,render,g_current_area,spawn,inspection_yaw);
        if (g_current_area) session.transition_to_area(g_current_area,spawn,inspection_yaw);
        // New Game life: PSXRecomp reads +0x6E = +0xB0 = 80 at the Area 1
        // hand-off and on reaching Area 3 (savestates 7, 8 and 2).
        session.reset_player(spawn,inspection_yaw,80,80);
        if(g_stage_arrival&&g_stage_carry) {
            const bool applied=session.apply_stage_load(*g_stage_carry,*g_stage_arrival);
            if(g_continue_block&&applied){
                // 0x8003BE6C's from-save stores (life = max life is in the carry already).
                session.restore_player_from_save_block(g_continue_block->data());   // money: the carry
                hardware_test_trace("# continue,applied=1,stage=%u,area=%u,hp=%u",unsigned(g_stage),unsigned(session.map_area_index()),unsigned(session.hp()));
            }
            g_continue_block.reset();
            // Stage-local flags 0x600..0x7FF before / after the load (0x8001D928 clears them).
            unsigned carried_local=0,kept_local=0;
            for(uint16_t f=0x600;f<0x800;++f){
                if(g_stage_carry->story_flags[f>>3]&(1u<<(f&7u)))++carried_local;
                if(session.story_flag(f))++kept_local;
            }
            hardware_test_trace("# stage_arrival,stage=%u,area=%u,x=%d,y=%d,z=%d,heading=%u,applied=%u,hp=%u,local_flags_before=%u,local_flags_after=%u",
                unsigned(g_stage),unsigned(session.map_area_index()),int(session.player_position().x),
                int(session.player_position().y),int(session.player_position().z),unsigned(session.player_yaw()),
                unsigned(applied),unsigned(session.hp()),carried_local,kept_local);
        }
        g_stage_carry.reset();g_stage_arrival.reset();
        // DIAGNOSTIC only (slice checks from a diagnostic boot): story flags in
        // diagnostic_flags_01516.txt (hex numbers) are set once, at the first
        // stage load. Not a retail state; every use is traced as CANDIDATE.
        {
            static bool diagnostic_flags_done=false;
            if(!diagnostic_flags_done){
                diagnostic_flags_done=true;
                if(FILE* f=std::fopen("sdmc:/3ds/Legends3DS/diagnostic_flags_01516.txt","r")){
                    unsigned flag=0,count=0;
                    while(std::fscanf(f,"%x",&flag)==1&&count<256){
                        if(flag<l3::kL3StoryFlagBytes*8u){session.set_story_flag(uint16_t(flag),true);++count;}
                    }
                    std::fclose(f);
                    hardware_test_trace("# diagnostic_flags,count=%u,stage=%u,evidence=CANDIDATE_DIAGNOSTIC_STATE",count,unsigned(g_stage));
                }
            }
        }
        // Stage 5 area 0: ST05_00B (EBD 00B, the dog) loads once flag 2 is set (CANDIDATE rule from the
        // oracle saves: m3_16 without flag 2 has 00A; m3_21 / m3_24 / m3_25 with it have 00B).
        g_area_variant={};
        if(g_stage==5&&session.story_flag(2))(void)apply_area_variant(session,0,'b');
        // Stage 5 area 1: ST05_01C (EBD 01c: the mech and Tron) after event 6 (session.st05_area1_variant_c).
        if(g_stage==5&&session.st05_area1_variant_c())(void)apply_area_variant(session,1,'c');
        auto player_track=l3::pbd_main_body_track_begin(animation,
            session.compat_player().bytes[0xAC], session.compat_player().bytes[0xA4]);

        l3::MaterialCache terrain_materials{};
        l3::MaterialCache player_materials{};
        set_e007_gate_cells(session.active_area(), map, g_current_area);
        rebuild_current_terrain(map, render, &terrain_materials, &player_materials, g_current_area);
        // The cooked event tables are ST00's (poll 0x8011ADxx, events 1/3/2).
        if(g_stage==0&&actor_metadata.event_poll)session.bind_source_event_profile(*actor_metadata.event_poll,0);
        if(g_stage==0&&actor_metadata.event_phase2)session.bind_source_event_phase2_package(*actor_metadata.event_phase2);
        if(g_stage==0&&actor_metadata.event_command)session.bind_source_event_command_package(*actor_metadata.event_command);
        // Stage initialization stores 2 at 0x1F800001 (0x8001201C/0x80013440):
        // a boot straight into an area (diagnostic spawn, a stage reload) has no
        // area change to rebind it, and fades would hold at their endpoint.
        if(actor_metadata.fade_startup&&session.bind_source_fade_profile(*actor_metadata.fade_startup))
            session.bind_source_fade_scheduler_budget(2);
        // ST00 post-win events 3 and 2 (tools/cook_cutscene.py via the tutorial pack).
        if(g_stage==0)for(const unsigned ev:{3u,2u}) {
            char name[32];std::snprintf(name,sizeof(name),"st00_event%u.l3cs",ev);
            bool bound=false;
            try {
                l3::SourceScenePackage package;l3::SourcePostWinProfile profile;
                bound=l3::load_source_scene_package(read_binary(data_path(name),l3::kSourceScenePackageMaxBytes),package)&&
                      l3::bind_source_post_win_profile(package,uint8_t(ev),profile)&&
                      session.bind_source_post_win_profile(std::move(profile));
            } catch(const std::exception&) {}
            hardware_test_trace("# source_post_win_profile,event=%u,bound=%u",ev,unsigned(bound));
        }
        // Stage events beyond ST00: ST02 event 4 (stages/st02/event4.l3cs).
        if(g_stage==2) {
            bool bound=false;
            try {
                l3::SourceScenePackage package;l3::SourcePostWinProfile profile;
                bound=l3::load_source_scene_package(read_binary(stage_path("event4.l3cs"),l3::kSourceScenePackageMaxBytes),package)&&
                      l3::bind_source_post_win_profile(package,4,profile)&&session.bind_source_post_win_profile(std::move(profile));
            } catch(const std::exception&) {}
            hardware_test_trace("# source_post_win_profile,stage=2,event=4,bound=%u",unsigned(bound));
        }
        // Stage init door locks (stages/stNN/doors.l3door), stages other than 0 and 3.
        if(g_stage!=0&&g_stage!=3) {
            bool bound=false;
            try{if(const auto locks=l3::load_stage_door_locks(read_binary(stage_path("doors.l3door"),4096))){session.bind_stage_door_locks(*locks);bound=true;}}
            catch(const std::exception&){}
            hardware_test_trace("# stage_door_locks,stage=%u,bound=%u",unsigned(g_stage),unsigned(bound));
        }
        // ST04 field objects (stages/st04/stage.l3sd): the townspeople's sets and the generic NPC tables.
        if(g_stage==4) {
            bool bound=false;
            try{if(const auto blocks=l3::load_stage_data(read_binary(stage_path("stage.l3sd"),65536))){
                l3::St03Event8Profile profile;if(l3::bind_field_profile(*blocks,l3::kSt04FieldProfile,profile)){session.bind_field_objects_profile(std::move(profile));bound=true;}}}
            catch(const std::exception&){}
            hardware_test_trace("# st04_profile,bound=%u",unsigned(bound));
        }
        // ST05 field objects (stages/st05/stage.l3sd) and event 0x0C (stages/st05/event12.l3cs).
        if(g_stage==5) {
            bool bound=false,ev12=false;
            try{if(const auto blocks=l3::load_stage_data(read_binary(stage_path("stage.l3sd"),65536))){
                l3::St03Event8Profile profile;if(l3::bind_field_profile(*blocks,l3::kSt05FieldProfile,profile)){session.bind_field_objects_profile(std::move(profile));bound=true;}
                // S10: the tank path / speed tables (0x80131448, 920 bytes).
                for(const auto& b:*blocks)if(b.token==0x80131448u)if(auto td=l3::load_st05_tank_data(b.bytes))session.bind_st05_tank_data(std::move(*td));}}
            catch(const std::exception&){}
            try{l3::SourceScenePackage package;l3::St05Event12Profile e;
                if(l3::load_source_scene_package(read_binary(stage_path("event12.l3cs"),l3::kSourceScenePackageMaxBytes),package)&&l3::bind_st05_event12(package,e)){
                    session.bind_st05_event12_profile(std::move(e));ev12=true;}}
            catch(const std::exception&){}
            bool ev5=false;
            try{l3::SourceScenePackage package;l3::St05Event5Profile e;
                if(l3::load_source_scene_package(read_binary(stage_path("event5.l3cs"),l3::kSourceScenePackageMaxBytes),package)&&l3::bind_st05_event5(package,e)){
                    session.bind_st05_event5_profile(std::move(e));ev5=true;}}
            catch(const std::exception&){}
            bool ev14=false;
            try{l3::SourceScenePackage package;l3::St05Event14Profile e;
                if(l3::load_source_scene_package(read_binary(stage_path("event14.l3cs"),l3::kSourceScenePackageMaxBytes),package)&&l3::bind_st05_event14(package,e)){
                    session.bind_st05_event14_profile(std::move(e));ev14=true;}}
            catch(const std::exception&){}
            bool ev6=false;
            try{l3::SourceScenePackage package;l3::St05Event6Profile e;
                if(l3::load_source_scene_package(read_binary(stage_path("event6.l3cs"),l3::kSourceScenePackageMaxBytes),package)&&l3::bind_st05_event6(package,e)){
                    session.bind_st05_event6_profile(std::move(e));ev6=true;}}
            catch(const std::exception&){}
            hardware_test_trace("# st05_profile,bound=%u,event12=%u,event5=%u,event14=%u,event6=%u",unsigned(bound),unsigned(ev12),unsigned(ev5),unsigned(ev14),unsigned(ev6));
        }
        // ST06 field objects (stages/st06/stage.l3sd).
        if(g_stage==6) {
            bool bound=false;
            try{if(const auto blocks=l3::load_stage_data(read_binary(stage_path("stage.l3sd"),65536))){
                l3::St03Event8Profile profile;if(l3::bind_field_profile(*blocks,l3::kSt06FieldProfile,profile)){session.bind_field_objects_profile(std::move(profile));bound=true;}}}
            catch(const std::exception&){}
            unsigned ev13=0,ev11=0;l3::St06EventProfile ep;
            try{l3::SourceScenePackage package;ev13=l3::load_source_scene_package(read_binary(stage_path("event13.l3cs"),l3::kSourceScenePackageMaxBytes),package)&&l3::bind_st06_event(package,ep);}catch(const std::exception&){}
            try{l3::SourceScenePackage package;ev11=l3::load_source_scene_package(read_binary(stage_path("event11.l3cs"),l3::kSourceScenePackageMaxBytes),package)&&l3::bind_st06_event(package,ep);}catch(const std::exception&){}
            try{l3::SourceScenePackage package;if(l3::load_source_scene_package(read_binary(stage_path("event98.l3cs"),l3::kSourceScenePackageMaxBytes),package))(void)l3::bind_st06_event(package,ep);}catch(const std::exception&){}
            if(ev13||ev11)session.bind_st06_event_profile(std::move(ep));
            hardware_test_trace("# st06_profile,bound=%u,event13=%u,event11=%u",unsigned(bound),ev13,ev11);
        }
        // ST09 field objects (stages/st09/stage.l3sd): set 0, the trapped man.
        if(g_stage==9) {
            bool bound=false;
            try{if(const auto blocks=l3::load_stage_data(read_binary(stage_path("stage.l3sd"),65536))){
                l3::St03Event8Profile profile;if(l3::bind_st09_profile(*blocks,profile)){
                    // Event 0x17, the rescue (stages/st09/event23.l3cs).
                    bool rescue=false;
                    try{l3::SourceScenePackage package;
                        rescue=l3::load_source_scene_package(read_binary(stage_path("event23.l3cs"),l3::kSourceScenePackageMaxBytes),package)&&
                               l3::bind_st09_event17(package,profile);}catch(const std::exception&){}
                    hardware_test_trace("# st09_event17_profile,bound=%u",unsigned(rescue));
                    session.bind_field_objects_profile(std::move(profile));bound=true;}}}
            catch(const std::exception&){}
            hardware_test_trace("# st09_profile,bound=%u",unsigned(bound));
        }
        // ST0C field objects (stages/st0c/stage.l3sd): the ruin guard.
        if(g_stage==0x0C) {
            bool bound=false;
            try{if(const auto blocks=l3::load_stage_data(read_binary(stage_path("stage.l3sd"),65536))){
                l3::St03Event8Profile profile;if(l3::bind_st0c_profile(*blocks,profile)){session.bind_field_objects_profile(std::move(profile));bound=true;}}}
            catch(const std::exception&){}
            hardware_test_trace("# st0c_profile,bound=%u",unsigned(bound));
        }
        // ST03 event 8 (stages/st03/event8.l3cs), scene 0 only.
        if(g_stage==3) {
            bool bound=false;
            try {
                l3::SourceScenePackage package;l3::St03Event8Profile profile;
                bound=l3::load_source_scene_package(read_binary(stage_path("event8.l3cs"),l3::kSourceScenePackageMaxBytes),package)&&
                      l3::bind_st03_event8_profile(package,profile)&&session.bind_st03_event8_profile(std::move(profile));
            } catch(const std::exception&) {}
            hardware_test_trace("# st03_event8_profile,bound=%u",unsigned(bound));
            // S6: events 0x60 / 0x61 (stages/st03/event96.l3cs, event97.l3cs) and the workshop bank.
            l3::St03S6Profile s6;unsigned b60=0,b61=0;
            try{l3::SourceScenePackage package;
                b60=l3::load_source_scene_package(read_binary(stage_path("event96.l3cs"),l3::kSourceScenePackageMaxBytes),package)&&l3::bind_st03_s6_event(package,s6);}
            catch(const std::exception&){}
            try{l3::SourceScenePackage package;
                b61=l3::load_source_scene_package(read_binary(stage_path("event97.l3cs"),l3::kSourceScenePackageMaxBytes),package)&&l3::bind_st03_s6_event(package,s6);}
            catch(const std::exception&){}
            if(b60||b61)session.bind_st03_s6_profile(std::move(s6));
            if(g_workshop_bank>=0)session.bind_workshop_bank(uint16_t(g_workshop_bank));
            hardware_test_trace("# st03_s6_profile,event60=%u,event61=%u,workshop_bank=%d",b60,b61,g_workshop_bank);
        }
        if(g_stage==0&&actor_metadata.event_phase5) {
            session.bind_source_event_phase5_profile(*actor_metadata.event_phase5);
            const auto admitted=session.bind_source_event_phase5_resources();
            // The bind cleared the C0 pool the initial area entry spawned. The
            // opening spawns its own through event 1; any other start (Continue,
            // autoplay, stage requests) gets the area's records back here.
            if(!g_new_game_opening)(void)session.respawn_area_c0_objects();
            hardware_test_trace("# source_scene_resources,status=%u,admitted=%u,binding_count=%lu,resident_EBD_SHA256_verified=%u",
                unsigned(admitted),unsigned(session.source_event_phase5_resources().admitted()),
                (unsigned long)session.source_event_phase5_resources().binding_count(),
                unsigned(session.source_event_phase5_resources().admitted()));
        }
        if(g_stage==0&&actor_metadata.event_phase6) {
            const bool admitted=session.bind_source_event_phase6_profile(*actor_metadata.event_phase6);
            hardware_test_trace("# source_scene_profile,format=L3P6,admitted=%u,bytes=1180,full_scene_complete=false",unsigned(admitted));
        }
        if(g_source_event_boot&&actor_metadata.prop_lift) {
            const bool admitted=session.bind_source_prop_lift_profile(*actor_metadata.prop_lift);
            hardware_test_trace("# source_prop_lift_profile,format=L3PL,bytes=384,admitted=%u,rng_owner=UNKNOWN",unsigned(admitted));
        }
        if(g_source_event_boot&&actor_metadata.effect_dispatch) {
            const bool admitted=session.bind_source_effect_dispatch_profile(*actor_metadata.effect_dispatch);
            hardware_test_trace("# source_lower80_profile,format=L3E2,bytes=384,admitted=%u,table_owner=EXPLICIT_OVERLAY_LEASE,rng_owner=UNKNOWN",
                unsigned(admitted));
        }
        std::optional<l3::SceneE0Resources> scene_e0;
        if(g_source_event_boot&&g_source_scene_e0&&use_uv_renderer()&&actor_metadata.event_phase5) {
            try {
                scene_e0=l3::load_scene_e0_resources(session.active_area().ebd,*actor_metadata.event_phase5,
                    session.source_event_phase5_resources(),128u*1024u);
                hardware_test_trace("# source_scene_E0_cache,resources=%lu,decoded_bytes=%lu,budget_bytes=131072,texture=UNKNOWN,render_parity=false",
                    (unsigned long)scene_e0->resource_count(),(unsigned long)scene_e0->decoded_bytes());
            } catch(const std::exception& error) {boot_log(MML_BOOT_DATA,error.what());}
        }
        if(scene_e0&&g_source_scene_textures&&actor_metadata.event_phase5) {
            try {
                const auto words=l3::collect_scene_e0_material_words(*actor_metadata.event_phase5,*scene_e0);
                const auto cache=l3::load_scene_e0_material_snapshot(read_binary(data_path("materials/scene_e0_initial.l3sm"),
                    l3::kSceneE0MaterialDecodedLimit+4096),actor_metadata.event_phase5->ebd_source_digest,words);
                g_scene_materials.reserve(cache.entries.size());
                size_t held=0;
                for(const auto& e:cache.entries) {
                    if(!e.resolved){++held;continue;}
                    GpuMaterial m;m.material_word=e.material_word;g_scene_materials.push_back(m);
                    auto& owned=g_scene_materials.back();owned.texture_ready=upload_material_texture(&e,owned.texture);
                    if(!owned.texture_ready)++held;
                }
                hardware_test_trace("# source_scene_materials,resolved_pages=%lu,held=%lu,gpu_bytes=%lu,initial_upload_only=true,live_palette=UNKNOWN",
                    (unsigned long)g_scene_materials.size(),(unsigned long)held,(unsigned long)(g_scene_materials.size()*kTexturePageBytes));
            } catch(const std::exception& error){release_scene_materials();boot_log(MML_BOOT_DATA,error.what());}
        }
        unsigned last_source_view_status=UINT32_MAX;
        std::optional<l3::SourceSceneActor40Resources> scene_actor40;
        bool scene_actor40_prefix_ready=false,scene_actor40_pose_ready=false;
        unsigned last_actor40_pose_status=UINT32_MAX;
        unsigned last_actor40_update_status=UINT32_MAX;
        if(g_source_event_boot&&g_source_scene_actor40&&use_uv_renderer()&&actor_metadata.event_phase5) {
            try{scene_actor40=l3::decode_source_scene_actor40_phase5_resources(*actor_metadata.event_phase5,
                session.source_event_phase5_resources(),session.active_area().ebd,512u*1024u);
                // IDs are the unchanged ST00 state0..12 call-site arguments.
                // They name original requests, not inferred animation labels.
                const uint8_t requests[]={16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,34,48};
                try{
                    l3::prepare_source_scene_actor40_request_bank(*scene_actor40,session.active_area().ebd,
                        requests,sizeof(requests),512u*1024u);
                    auto descriptor=scene_actor40->descriptor_copy;
                    descriptor[16]=20;descriptor[28]=21; // original state4 draw-slot stores
                    l3::prepare_source_scene_actor40_mesh_variant(*scene_actor40,session.active_area().ebd,descriptor,512u*1024u);
                }catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
                hardware_test_trace("# source_actor40_cache,parts=%lu,mesh_bytes=%lu,pose_records=%lu,pose_bytes=%lu,requests=%lu,total_decoded_bytes=%lu,cap=524288,dispatch=8010D824,initializer=8010C930,later_states=SOURCE_BACKED_PARTIAL",
                    (unsigned long)scene_actor40->mesh.model.parts.size(),(unsigned long)scene_actor40->mesh.footprint.decoded_bytes,
                    (unsigned long)scene_actor40->pose_sequence.poses.size(),(unsigned long)scene_actor40->pose_sequence.decoded_bytes,
                    (unsigned long)(scene_actor40->additional_requests.requests.size()+1),
                    (unsigned long)l3::source_scene_actor40_decoded_bytes(*scene_actor40));
            }catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
        }
        if(scene_actor40&&g_source_scene_textures&&actor_metadata.event_phase5) {
            try {
                std::vector<uint32_t> words;
                for(const auto& binding:scene_actor40->mesh.bindings)words.push_back(binding.material_word);
                std::sort(words.begin(),words.end());words.erase(std::unique(words.begin(),words.end()),words.end());
                const auto cache=l3::load_scene_e0_material_snapshot(read_binary(data_path("materials/scene_actor40_initial.l3sm"),
                    l3::kSceneE0MaterialDecodedLimit+4096),actor_metadata.event_phase5->ebd_source_digest,words);
                g_scene_actor40_materials.reserve(cache.entries.size());size_t held=0;
                for(const auto& entry:cache.entries){if(!entry.resolved){++held;continue;}
                    GpuMaterial material;material.material_word=entry.material_word;g_scene_actor40_materials.push_back(material);
                    auto& owned=g_scene_actor40_materials.back();owned.texture_ready=upload_material_texture(&entry,owned.texture);
                    if(!owned.texture_ready)++held;}
                hardware_test_trace("# source_actor40_materials,pages=%lu,held=%lu,gpu_bytes=%lu,initial_upload_only=true,live_palette=UNKNOWN,shade=UNKNOWN",
                    (unsigned long)g_scene_actor40_materials.size(),(unsigned long)held,(unsigned long)(g_scene_actor40_materials.size()*kTexturePageBytes));
            }catch(const std::exception& error){release_scene_actor40_materials();boot_log(MML_BOOT_DATA,error.what());}
        }
        NativeXaAudio xa_audio;l3::XaNativeCdState xa_transport;
        // Message voice clips (opcode 0x8F -> 0x8001D58C), cooked from the owner
        // disc by tools/cook_xa_voice.py. Optional: absent bank = silent text.
        NativeVoice voice;
        // Effect requests (0x8008241C handler 2) with the stage's VAB tones,
        // cooked by tools/cook_sfx_bank.py. Optional: absent bank = silent.
        NativeSfx sfx;
        // The in-game Start sub-screen (0x8005EC34) on the bottom screen,
        // drawn by the CPU message-window rasterizer (port presentation; the
        // original shows it on the TV). Optional: missing data = no menu.
        std::unique_ptr<l3::SubScreenMenu> subscreen;
        l3::MessageFont subscreen_pages;
        std::vector<unsigned char> subscreen_rgb, subscreen_rgb2;   // PS1-style double buffer (never cleared)
        try {
            subscreen=std::make_unique<l3::SubScreenMenu>(l3::load_exe_excerpt(read_binary(data_path("frontend/option.l3ex"))));
            subscreen_pages.add(l3::load_l3material_cache(read_binary(data_path("materials/font.l3mc")),true));
            subscreen_pages.add(l3::load_l3material_cache(read_binary(data_path("materials/subscreen.l3mc")),true));
            // SUB01.TIM (SUB_KEY.BIN): the Special Items grid and icons. Optional.
            try{subscreen_pages.add(l3::load_l3material_cache(read_binary(data_path("materials/subscreen_key.l3mc")),true));}
            catch(const std::exception&){boot_log(MML_BOOT_DATA,"SUBSCREEN_KEY=0 subscreen_key.l3mc absent");}
            // SUB02U.TIM (SUB_WPN.BIN): the Buster Parts header, labels and gauges. Optional.
            try{subscreen_pages.add(l3::load_l3material_cache(read_binary(data_path("materials/subscreen_wpn.l3mc")),true));}
            catch(const std::exception&){boot_log(MML_BOOT_DATA,"SUBSCREEN_WPN=0 subscreen_wpn.l3mc absent");}
            subscreen_rgb.assign(320u*240u*3u,0);subscreen_rgb2.assign(320u*240u*3u,0);
            boot_log(MML_BOOT_DATA,"SUBSCREEN=1 option.l3ex font.l3mc subscreen.l3mc (Start menu on the bottom screen)");
        } catch(const std::exception& error) {
            subscreen.reset();
            char line[160];std::snprintf(line,sizeof(line),"SUBSCREEN=0 %s",error.what());boot_log(MML_BOOT_DATA,line);
        }
        bool subscreen_open=false;uint16_t subscreen_pending=0;uint64_t subscreen_hash=0;
        // Data's Save: the phase-6 memory-card screen (0x800665FC) on the bottom screen, with the
        // 3DS files save_01516_slotN.blk as memory card 1 (CANDIDATE placement and card model).
        std::unique_ptr<l3::SourceSaveScreen> save_screen;l3::GameplayClock save_clock;uint16_t save_pending=0;
        // Shop counters (generic NPC behaviours 6 / 8): their talk on the message windows, bottom screen.
        std::unique_ptr<l3::MessageWindows> shop_windows;l3::GameplayClock shop_clock;uint16_t shop_pending=0;
        if(subscreen)session.set_save_screen_host(true);
        l3::GameplayClock subscreen_clock;
        {
            char path[256];std::snprintf(path,sizeof(path),"%saudio/sfx_st00.l3sb",kDataRoot);
            const bool ready=sfx.open(path);
            hardware_test_trace("# source_sfx_open,ready=%u,requests=%lu,linear=%lu,reason=%s,consumer=0x8001A110,envelope=SPU_ADSR_PER_TICK",
                unsigned(ready),(unsigned long)sfx.requests(),(unsigned long)sfx.linear_bytes(),sfx.error());
        }
        // Area music (0x80019D18 -> 0x8008241C handler 1, libsnd SEP), cooked
        // by tools/cook_music_bank.py. Optional: absent bank = no music.
        NativeMusic music;
        {
            char path[256];std::snprintf(path,sizeof(path),"%saudio/music_st00.l3mu",kDataRoot);
            const bool ready=g_stage==0&&music.open(path);   // only ST00's bank is cooked
            hardware_test_trace("# source_music_open,ready=%u,bytes=%lu,reason=%s,consumer=0x8001AC58,sequencer=SsSeqCalledTbyT_60Hz,mix=SOFTWARE_SPU_REVERB",
                unsigned(ready),(unsigned long)music.bank_bytes(),music.error());
        }
        // 0x80019D18 at the end of an area load: queue the area's request, or
        // stop the sequences (0x8001B33C) when the area has none (0xFFFF).
        auto area_music_80019d18=[&](size_t area){
            if(!music.ready())return;
            const uint16_t id=music.area_request(area);
            if(id==0xFFFF){music.stop_all();hardware_test_trace("# source_music_request,area=%lu,request=none,source=0x80019D18",(unsigned long)area);return;}
            const auto status=l3::enqueue_source_audio_8001a008(session.source_audio_queue(),id,0,0);
            hardware_test_trace("# source_music_request,area=%lu,request=0x%x,queued=%u,source=0x80019D18",
                (unsigned long)area,unsigned(id),unsigned(status==l3::SourceAudioQueueStatus::Queued));
        };
        music.stage_loaded();   // 0x8001F23C -> 0x80019F94 stage reverb entry
        area_music_80019d18(g_current_area);
        {
            char path[256];std::snprintf(path,sizeof(path),"%saudio/voice_st00.l3vb",kDataRoot);
            const bool ready=voice.open(path);
            hardware_test_trace("# source_voice_open,ready=%u,clips=%lu,linear=%lu,reason=%s,source=0x8001D58C,decoder=COLD_ZERO_CANDIDATE",
                unsigned(ready),(unsigned long)voice.clips(),(unsigned long)voice.linear_bytes(),voice.error());
        }
        uint32_t scene_overlay_receipts=0;
        uint32_t last_audio_logged_frame=UINT32_MAX;
        bool source_xa_requested=false;
        if(auto* cfg=std::fopen("sdmc:/3ds/Legends3DS/source_audio.cfg","rb")){
            char data[64]{};const auto n=std::fread(data,1,63,cfg);const bool extra=std::fgetc(cfg)!=EOF;std::fclose(cfg);
            unsigned enabled=0;char trailing=0;
            source_xa_requested=!extra&&!std::memchr(data,0,n)&&std::sscanf(data,"SOURCE_XA_AUDIO=%u %c",&enabled,&trailing)==1&&enabled==1;
        }
        if(g_new_game_opening)source_xa_requested=true;   // phase 2 CD command needs its XA receipts
        if(source_xa_requested&&actor_metadata.event_command){
            char path[256];std::snprintf(path,sizeof(path),"%saudio/stream_%lu.l3xa",kDataRoot,
                (unsigned long)actor_metadata.event_command->profile.id);
            const auto start=svcGetSystemTick();const bool ready=xa_audio.open(path);
            xa_transport.retained_response=actor_metadata.event_command->cold_context.response_80098a98;
            xa_transport.retained_known=actor_metadata.event_command->cold_context.response_known;
            hardware_test_trace("# source_xa_open,ready=%u,result=%08lx,linear=%lu,index=%lu,load_us=%llu,reason=%s,native_protocol=CANDIDATE,hardware=HARDWARE_PENDING",
                unsigned(ready),(unsigned long)xa_audio.dsp_result(),(unsigned long)xa_audio.linear_bytes(),
                (unsigned long)xa_audio.stream().resident_index_bytes(),(unsigned long long)((svcGetSystemTick()-start)/CPU_TICKS_PER_USEC),xa_audio.error());
        }

        if(g_source_event_boot) {
            const bool fresh=session.initialize_fresh_source_event_subset_st00();
            if(fresh)session.initialize_source_main_loop_pads_from_executable_boot_800177cc();
            hardware_test_trace("# source_event_boot_subset,committed=%u,full_original_boot=false",unsigned(fresh));
            if(fresh&&actor_metadata.scene_view)hardware_test_trace("# source_projection_boot,committed=%u,caller=80011F48,fresh_only=true",
                unsigned(session.initialize_source_scene_projection_from_executable_boot(*actor_metadata.scene_view)));
        }
        if(g_actor_rng_candidate && actor_metadata.rng) {
            const auto status=l3::install_source_rng_service(g_actor_rng,*actor_metadata.rng,l3::SourceRngMode::CandidateOpenBios);
            hardware_test_trace("# source_rng_install,status=%u,scope=%u,warnings=%lu,observed_returns=%lu,other_consumers=%lu,retail_parity=false",
                unsigned(status),unsigned(actor_metadata.rng->scope),(unsigned long)actor_metadata.rng->warnings,
                (unsigned long)actor_metadata.rng->actual_rand_returns,(unsigned long)actor_metadata.rng->observed_consumer_count);
        }
        auto actors=load_active_actors(session,actor_metadata);
        if(g_source_actor_proxy)for(auto& actor:actors.actors)
            (void)l3::initialize_imported_actor_fresh_pose_proxy_subset(actor);
        if(actor_state_fields_requested()){hardware_test_actor_action2_probe(actors,session.active_map(),session.map_area_index(),refs);hardware_test_actor_action4_probe(actors,session.active_map(),session.map_area_index(),refs);}
        l3::ActorReloadRevisionState actor_revisions{session.conditional_spawn_revision(),
            session.conditional_spawn_revision(),std::nullopt};
        mockup_hud_invalidate();
        boot_log(MML_BOOT_TERRAIN_VBO, terrain_xyz_active()?"IDX + GRID XYZ terrain resources built":"legacy terrain resources built");
        hardware_test_geometry_event(terrain_xyz_active(),g_current_area,g_area_primitive_count,g_area_min_y,g_area_max_y);
        l3::RuntimeVec3i last_valid=spawn;
        l3::MockupUiState ui_state{};
        bool select_ui_used=false;
        uint32_t ui_hold_frames=0;
        if(g_source_event_boot&&g_source_loop_replay) {
            try {
                const auto bytes=read_binary(data_path("source_loop_snapshot.l3ls"),l3::kSourceLoopSnapshotBytes);
                l3::SourceLoopSnapshot snapshot;
                const auto status=l3::load_l3source_loop_snapshot(bytes.data(),bytes.size(),snapshot);
                const bool bound=status==l3::SourceLoopSnapshotStatus::Ready&&session.bind_source_loop_snapshot_replay(snapshot);
                hardware_test_trace("# source_loop_replay_profile,status=%u,bound=%u,counter_seeded=false,scope=RECORDED_OPENBIOS_CONSTRUCTOR,retail_chronology=false",unsigned(status),unsigned(bound));
            }catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
        }
        if(g_source_event_boot&&g_source_scene_rng_replay){
            try{
                const auto bytes=read_binary(data_path("source_scene_rng.l3sr"),l3::kSourceEventRandomTapeHeaderBytes+
                    l3::kSourceEventRandomTapeMaximumRecords*l3::kSourceEventRandomTapeRecordBytes);
                l3::SourceEventRandomTapeProfile profile;
                const auto status=l3::load_l3source_event_random_tape(bytes.data(),bytes.size(),profile);
                const bool bound=status==l3::SourceEventRandomTapeStatus::Ready&&session.bind_source_scene_rng_replay(profile);
                hardware_test_trace("# source_scene_rng_profile,status=%u,bound=%u,records=%lu,scope=RECORDED_OPENBIOS_SCENE,retail_chronology=false",
                    unsigned(status),unsigned(bound),(unsigned long)profile.record_count);
            }catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
        }
        // Title and menu first, unless a diagnostic autoplay/spawn run. With
        // diagnostic_title.txt the autoplay script drives the title too.
        if(g_stage==0&&g_sidecars_bound&&use_uv_renderer()){
            bool spawn_file=false,title_file=false;
            if(FILE* f=std::fopen("sdmc:/3ds/Legends3DS/diagnostic_spawn_01414.txt","r")){std::fclose(f);spawn_file=true;}
            if(FILE* f=std::fopen("sdmc:/3ds/Legends3DS/diagnostic_title.txt","r")){std::fclose(f);title_file=true;}
            if(!spawn_file&&(!g_autoplay.active||title_file)){
                // Oracle cold boot: narration (event 71), then the title.
                // Not after a game over: the original goes straight to the title.
                if(!g_autoplay.active&&!g_skip_intro_once)run_intro_event71(false);
                g_skip_intro_once=false;
                // Title timeouts alternate the attract scenes (oracle): ST07
                // event 10, then the narration, then event 10 again.
                bool attract_bonne=true;
                // CONTINUE (title state 5, 0x80013CA0): sub 2/3 run 0x800665FC(0) (load mode) until it
                // returns; sub 4 starts the game from the block when 0x800C1B92 & 1, else the title again.
                const auto run_continue_load=[&]()->std::optional<std::vector<uint8_t>>{
                    std::unique_ptr<l3::SourceSaveScreen> screen;
                    try{screen=std::make_unique<l3::SourceSaveScreen>(l3::load_exe_excerpt(read_binary(data_path("frontend/option.l3ex"))));}
                    catch(...){hardware_test_trace("# continue,result=no_excerpt");return std::nullopt;}
                    std::array<l3::SaveSlotRecord,5> slots{};
                    for(int i=0;i<5;++i){
                        char path[64];std::snprintf(path,sizeof path,"sdmc:/3ds/Legends3DS/save_01516_slot%d.blk",i+1);
                        std::vector<uint8_t> blk;try{blk=read_binary(path);}catch(...){}
                        if(blk.empty())continue;
                        if(blk.size()<0x1F00||!l3::source_save_block_valid(blk.data(),blk.size())){slots[size_t(i)].status=3;continue;}
                        slots[size_t(i)].status=0;slots[size_t(i)].stage=blk[0x100];
                        std::copy(blk.begin()+0x101,blk.begin()+0x109,slots[size_t(i)].time_glyphs.begin());
                    }
                    screen->begin(slots,true);
                    mockup_hud_init();
                    hardware_test_trace("# continue,open=1");
                    const auto pad_bits=[](u32 k){
                        uint16_t m=0;
                        if(k&(KEY_A|KEY_B))m|=0x4000u;
                        if(k&KEY_X)m|=0x1000u;
                        if(k&(KEY_DUP|KEY_CPAD_UP))m|=0x0010u;
                        if(k&(KEY_DDOWN|KEY_CPAD_DOWN))m|=0x0040u;
                        if(k&(KEY_DLEFT|KEY_CPAD_LEFT))m|=0x0080u;
                        if(k&(KEY_DRIGHT|KEY_CPAD_RIGHT))m|=0x0020u;
                        return m;
                    };
                    l3::GameplayClock clock;u64 last=svcGetSystemTick();uint16_t pending=0;uint64_t hash=0;
                    std::optional<std::vector<uint8_t>> block;
                    std::optional<l3::MessageWindowFrame> last_frame;
                    while(aptMainLoop()){
                        hidScanInput();u32 down=hidKeysDown(),held=hidKeysHeld();
                        if(g_autoplay.active){u32 up=0;circlePosition cp{};if(!diagnostic_autoplay_frame(down,held,up,cp))return std::nullopt;}
                        pending|=pad_bits(down);
                        const u64 now=svcGetSystemTick();clock.advance((now-last)/CPU_TICKS_PER_USEC,false);last=now;
                        while(clock.consume()){
                            const uint16_t tick_pressed=pending;
                            auto t=screen->tick(pad_bits(held),pending);pending=0;
                            {static uint32_t ticks=0;++ticks;
                             if(tick_pressed||ticks%60u==0u)hardware_test_trace("# continue,tick=%lu,held=%04x,pressed=%04x,sub=%u,step=%u,flags=%08lx",
                                 (unsigned long)ticks,unsigned(pad_bits(held)),unsigned(tick_pressed),unsigned(screen->sub()),unsigned(screen->step()),
                                 (unsigned long)screen->windows().flags_80098a58);}
                            {static int was=-1;const int ss=screen->sub()*256+screen->step();
                             if(ss!=was){was=ss;hardware_test_trace("# continue,sub=%u,step=%u",unsigned(screen->sub()),unsigned(screen->step()));}}
                            if(t.read_slot){
                                // 0x80064EA4(card 1, name[slot], 0x800B5DB0, 0x1F00), then 0x80065E08 on a read that succeeded.
                                char path[64];std::snprintf(path,sizeof path,"sdmc:/3ds/Legends3DS/save_01516_slot%u.blk",unsigned(*t.read_slot)+1u);
                                std::vector<uint8_t> blk;try{blk=read_binary(path);}catch(...){}
                                int result=-1;
                                if(blk.size()>=0x1F00)result=l3::restore_source_save_block(blk.data(),blk.size())?0:3;
                                if(result==0)block=std::move(blk);
                                screen->read_result(result);
                                hardware_test_trace("# continue,read_slot=%u,result=%d",unsigned(*t.read_slot)+1u,result);
                            }
                            if(t.done){
                                mockup_hud_set_fullscreen(nullptr,0);mockup_hud_invalidate();
                                hardware_test_trace("# continue,open=0,loaded=%u",unsigned(t.loaded));
                                if(t.loaded&&block)return block;
                                return std::nullopt;
                            }
                            last_frame=std::move(t.frame);
                        }
                        // Rasterize once per loop pass, not per update: per-update rasterizing
                        // cost more than an update's 33 ms on device, so the clock's debt grew
                        // into ~27 updates per pass (Azahar trace) and the screen ran too fast.
                        if(last_frame){
                            auto& target=(++hash&1)?subscreen_rgb2:subscreen_rgb;
                            std::fill(target.begin(),target.end(),0);
                            (void)l3::rasterize_message_windows(last_frame->packets,subscreen_pages,target.data());
                            mockup_hud_set_fullscreen(target.data(),hash);
                            last_frame.reset();
                        }
                        mockup_hud_draw(l3::MockupUiState{},l3::BottomScreenModel{},l3::MockupMapView{},nullptr);
                        gfxScreenSwapBuffers(GFX_BOTTOM,false);
                        gspWaitForVBlank();
                    }
                    return std::nullopt;
                };
                for(;;){
                    const auto r=run_frontend_title(g_autoplay.active);
                    if(r==l3::FrontendResult::Attract){
                        if(attract_bonne)run_attract_event10(false,[&]{
                            rebuild_current_terrain(map,render,&terrain_materials,&player_materials,g_current_area);});
                        else run_intro_event71(false);
                        attract_bonne=!attract_bonne;
                        continue;
                    }
                    if(r==l3::FrontendResult::Continue&&subscreen){
                        if(auto blk=run_continue_load()){
                            const auto restored=l3::restore_source_save_block(blk->data(),blk->size());
                            const auto cont=l3::source_continue_from_save(*restored);
                            const auto next_map=data_path(l3::stage_asset_path(cont.arrival.stage,"st00.l3map").c_str());
                            FILE* present=std::fopen(next_map.c_str(),"rb");
                            if(present&&cont.arrival.stage!=0){
                                std::fclose(present);
                                g_stage_arrival=cont.arrival;g_stage_carry=cont.carry;g_continue_block=std::move(*blk);
                                g_continue_pending=true;
                                // 0x80065DB4..: OPTION bytes 0x800C1B64..6B come back from the block.
                                const auto& c=restored->globals_800c1b10;
                                g_option_settings.turn_800c1b64=c[0x54];g_option_settings.free_look_800c1b65=c[0x55];
                                g_option_settings.lock_on_800c1b66=c[0x56];g_option_settings.sound_800c1b68=c[0x58];
                                g_option_settings.map_800c1b69=c[0x59];
                                hardware_test_trace("# continue,boot=1,stage=%u,area=%u,x=%d,y=%d,z=%d,heading=%u,life=%u",
                                    unsigned(cont.arrival.stage),unsigned(cont.arrival.area),int(cont.arrival.position[0]),
                                    int(cont.arrival.position[1]),int(cont.arrival.position[2]),unsigned(cont.arrival.heading),unsigned(cont.carry.hp));
                                break;
                            }
                            if(present)std::fclose(present);
                            hardware_test_trace("# continue,boot=0,stage=%u,reason=stage_data_absent",unsigned(cont.arrival.stage));
                        }
                        consoleInit(GFX_BOTTOM,nullptr);   // the title's bottom screen again
                        continue;
                    }
                    break;
                }
            }
        }
        // OPTION settings chosen on the title (0x800C1B64..69): Turn picks the
        // control profile (0x8003BF2C -> 0x800425FC), Sound the mono mix
        // (0x8001A344). Free Look (0x80041F1C) picks the R2 look pitch mask;
        // Lock-On (0x8003F224) only matters with a lock target (not ported).
        session.set_turn_setting_800c1b64(g_option_settings.turn_800c1b64);
        session.set_free_look_800c1b65(g_option_settings.free_look_800c1b65);
        sfx.set_mono(g_option_settings.sound_800c1b68!=0);
        hardware_test_trace("# option_settings,turn=%u,free_look=%u,sound=%u,map=%u,lock_on=%u",
            unsigned(g_option_settings.turn_800c1b64),unsigned(g_option_settings.free_look_800c1b65),
            unsigned(g_option_settings.sound_800c1b68),unsigned(g_option_settings.map_800c1b69),unsigned(g_option_settings.lock_on_800c1b66));
        l3::GameplayClock gameplay_clock;
        u64 previous_update_clock=svcGetSystemTick();
        // Opening: game ticks follow the XA playback position (see below).
        bool xa_clock_bound=false;uint64_t xa_clock_frames=0,xa_clock_remainder=0;
        // 3DS QoL (not in the original, which has no skip in ST00 event 1):
        // Start fast-forwards the opening through its own ticks, voice muted,
        // so it still ends in the event's phase-7 hand-off.
        bool opening_skip=false;
        bool pending_fire=false,pending_lock=false,pending_dialogue=false,pending_left=false,pending_right=false;
        uint16_t pending_psx_pressed=0;
        uint64_t last_rng_mismatch_generation=0;
        unsigned last_scene_status=~0u,last_scene_waits=~0u;
        uint32_t last_scene_callback=~0u;
        uint64_t actor_packet_commits=0;
        std::optional<uint64_t> failed_source_handoff_generation;
        std::optional<uint64_t> failed_door_generation;
        std::optional<l3::SourceEventCdRequest> applied_mix_request;
        uint64_t applied_mix_digest=0;
        size_t applied_mix_count=0,applied_mix_index=0;
        const auto clear_applied_mix=[&] {
            applied_mix_request.reset();applied_mix_digest=0;
            applied_mix_count=applied_mix_index=0;
        };

        bool stage_request_held=false;
        while(aptMainLoop()) {
            // Game over finished: tear the stage down and rebuild from the title.
            if(g_return_to_title||g_continue_pending)break;
            // Stage change: the hand-off named another stage. Leave the loop;
            // the teardown below releases this stage and boot reloads.
            if(const auto stage_request=session.source_stage_request()) {
                const auto next_map=data_path(l3::stage_asset_path(stage_request->stage,"st00.l3map").c_str());
                if(FILE* f=std::fopen(next_map.c_str(),"rb")) {
                    std::fclose(f);
                    g_stage_carry=session.make_stage_carry();
                    g_stage_arrival=l3::source_stage_arrival(*stage_request);
                    hardware_test_trace("# stage_request,frame=%lu,from=%u,stage=%u,area=%u,x=%d,y=%d,z=%d,heading=%u,source=%08lx",
                        (unsigned long)session.frame_counter(),unsigned(g_stage),unsigned(stage_request->stage),unsigned(stage_request->area),
                        int(stage_request->spawn[0]),int(stage_request->spawn[1]),int(stage_request->spawn[2]),
                        unsigned(stage_request->heading),(unsigned long)stage_request->source_function);
                    break;
                }
                if(!stage_request_held)hardware_test_trace("# stage_request_held,stage=%u,reason=stage_data_absent",unsigned(stage_request->stage));
                stage_request_held=true;
            }
            const u64 frame_start=svcGetSystemTick();
            g_runtime_diag.draw_calls=0;
            g_submitted_vertices=0;
            hidScanInput(); u32 down=hidKeysDown(), held=hidKeysHeld(), up_keys=hidKeysUp();
            const bool opening_active=g_new_game_opening&&session.source_event_work()&&session.source_event_work()->active00();
            if(opening_active&&!g_autoplay.active&&(down&KEY_START)&&!opening_skip){
                opening_skip=true;down&=~u32(KEY_START);xa_audio.set_muted(true);
                hardware_test_trace("# opening_skip,frame=%lu,phase=%u",(unsigned long)session.frame_counter(),
                    unsigned(session.source_event_work()->phase04()));
            }
            if(opening_skip&&!opening_active){
                opening_skip=false;if(xa_audio.observation().playing)(void)xa_audio.pause();xa_audio.set_muted(false);
                hardware_test_trace("# opening_skip_end,frame=%lu",(unsigned long)session.frame_counter());
            }
            circlePosition autoplay_circle{};
            if(g_autoplay.active) {
                const size_t step_before=g_autoplay.index;const uint32_t used_before=g_autoplay.used;
                if(!diagnostic_autoplay_frame(down,held,up_keys,autoplay_circle)) {
                    hardware_test_trace("# diagnostic_autoplay_end,frame=%lu,evidence=FRONTEND_DIAGNOSTIC",(unsigned long)session.frame_counter());
                    break;
                }
                auto& autoplay_step=g_autoplay.steps[g_autoplay.index];
                static uint32_t autoplay_quiet=0,autoplay_tick=0;
                if(used_before==0||g_autoplay.index!=step_before){autoplay_quiet=0;autoplay_tick=0;}
                ++autoplay_tick;
                const auto finish_step=[&]{g_autoplay.used=autoplay_step.frames;};
                // A every 12 frames; on a choice, Right on the 6th frame then A.
                // A choice is always answered with its last option (radio "No",
                // "Read instructions again?" "No", box message 11). Right is pressed
                // until it is selected, then A: pressing A first could pick an
                // option that replays the message forever.
                const auto talk_keys=[&]()->u32{
                    if(!session.dialogue().active)return 0;
                    const uint32_t phase=autoplay_tick%12u;
                    const auto& dlg=session.dialogue();
                    // Talk steps move to the last choice; "ffffd 1" keeps the first (the junk shop's Yes).
                    const bool keep_first=autoplay_step.keys==kAutoplayTalk&&autoplay_step.cx==1;
                    if(!keep_first&&dlg.waiting_for_choice&&size_t(dlg.choice)+1<dlg.choice_targets.size())
                        return phase%6u==3u?u32(KEY_DRIGHT):0u;
                    return phase==0?u32(KEY_A):0u;
                };
                static size_t autoplay_area=0;
                if(used_before==0||g_autoplay.index!=step_before)autoplay_area=session.map_area_index();
                if(autoplay_step.keys==kAutoplayDoor&&
                   (session.player_position().z>=autoplay_step.cy||session.map_area_index()!=autoplay_area)){
                    finish_step();held=0;down=0;up_keys=g_autoplay.previous;g_autoplay.previous=0;
                } else if(autoplay_step.keys==kAutoplayTalk){
                    held=talk_keys();
                    if(session.dialogue().active)autoplay_quiet=0;else if(++autoplay_quiet>=20)finish_step();
                    down=held&~g_autoplay.previous;up_keys=g_autoplay.previous&~held;g_autoplay.previous=held;
                } else if(autoplay_step.keys==kAutoplayArmor){
                    // DIAGNOSTIC / CANDIDATE: armor for routes that must get past a fight.
                    g_autoplay_armor=int8_t(autoplay_step.cx);finish_step();held=0;down=0;
                    up_keys=g_autoplay.previous;g_autoplay.previous=0;
                    hardware_test_trace("# autoplay_armor,frame=%lu,armor=%d,evidence=DIAGNOSTIC_CANDIDATE",(unsigned long)session.frame_counter(),int(g_autoplay_armor));
                } else if(autoplay_step.keys==kAutoplayWaitFlag){
                    held=talk_keys();
                    if(session.story_flag(uint16_t(autoplay_step.cx)))finish_step();
                    down=held&~g_autoplay.previous;up_keys=g_autoplay.previous&~held;g_autoplay.previous=held;
                } else if(autoplay_step.keys==kAutoplayFight||autoplay_step.keys==kAutoplayShootAt||autoplay_step.keys==kAutoplayFightDodge){
                    const auto pp=session.player_position();
                    const auto& pw=session.compat_player().bytes;
                    const int heading=int(uint16_t(pw[0x56]|(uint16_t(pw[0x57])<<8))&0xfff);
                    std::optional<std::array<int,2>> best;long best_d=long(autoplay_step.cx)*autoplay_step.cx;
                    if(autoplay_step.keys==kAutoplayShootAt)best={{int(autoplay_step.cx),int(autoplay_step.cy)}};
                    else for(const auto& e:g_autoplay_enemies){
                        const long dx=e[0]-int(pp.x),dz=e[1]-int(pp.z),d=dx*dx+dz*dz;
                        if(d<=best_d){best_d=d;best=e;}
                    }
                    u32 keys=talk_keys();
                    if(autoplay_tick%60u==0u&&autoplay_step.keys!=kAutoplayShootAt){
                        char list[160]="";size_t n=0;
                        for(size_t i=0;i<g_autoplay_enemies.size()&&i<6&&n<sizeof list;++i)
                            n+=size_t(std::snprintf(list+n,sizeof list-n,"%d:%d;",g_autoplay_enemies[i][0],g_autoplay_enemies[i][1]));
                        hardware_test_trace("# autoplay_target,frame=%lu,pos=%d:%d,heading=%d,best=%d:%d,enemies=%s,evidence=FRONTEND_DIAGNOSTIC",
                            (unsigned long)session.frame_counter(),int(pp.x),int(pp.z),heading,best?(*best)[0]:0,best?(*best)[1]:0,list);
                    }
                    if(best&&!session.dialogue().active){
                        autoplay_quiet=0;
                        const int tx=(*best)[0]-int(pp.x),tz=(*best)[1]-int(pp.z);
                        if(autoplay_step.keys==kAutoplayFight)
                            keys|=autoplay_fight_keys(tx,tz,heading,autoplay_step.cy,g_autoplay_boss_slam,autoplay_tick);
                        else if(autoplay_step.keys==kAutoplayFightDodge&&!g_option_settings.turn_800c1b64){
                            keys|=autoplay_fight_keys(tx,tz,heading,autoplay_step.cy,false,autoplay_tick);
                            // S11: while the mech runs behaviour 7 (ground wave 0x8011BF0C, turning only 2 / tick
                            // via 0x8011D0E8) keep sliding the way it began, to leave the wave's line.
                            static bool wave_was=false;static u32 wave_dir=KEY_DRIGHT;
                            const bool wave=session.st05_mech()&&session.st05_mech()->behaviour_09==7;
                            const u32 slide=((autoplay_tick/40u)&1u)?u32(KEY_DLEFT):u32(KEY_DRIGHT);
                            if(wave&&!wave_was)wave_dir=slide;
                            wave_was=wave;
                            keys|=wave?wave_dir:slide;
                        }
                        else keys|=autoplay_fight_keys(tx,tz,heading,0,false,autoplay_tick)&~u32(KEY_DUP|KEY_DDOWN);
                        // Slam (substate 6): the boss's heading is fixed for the whole windup (0x80109638
                        // never turns); its three floor shockwaves lie ahead on that line with radius up to
                        // ~228 (+0x20 player) and a jump does not clear them (oracle, slot 9). Slide off the
                        // line, toward +x first (the -479 wall is the near one at the spawn), calibrating the
                        // key by the measured x displacement every 6 frames; no fire while sliding.
                        // CANDIDATE route behaviour, not a source constant. Turn keys stay (profile 0).
                        static bool slam_was=false,key_left=true;static int want=1,slide_frames=0,sx=0;
                        const bool slam_now=autoplay_step.keys==kAutoplayFight&&g_autoplay_boss_slam&&!g_option_settings.turn_800c1b64;
                        if(slam_now){
                            if(!slam_was){sx=int(pp.x);slide_frames=0;}
                            // Judge every 18 frames, not 6: at the 30 Hz update a slide had not started
                            // within 6 frames, so dx read 0, the key flipped every 6 frames and Mega Man
                            // never left the slam line (Azahar, 1e75a3b: x stayed -256 for 40 frames).
                            if(++slide_frames%18==0){
                                const int dx=int(pp.x)-sx;
                                if(dx>=-4&&dx<=4){want=-want;key_left=!key_left;}     // blocked: go the other way
                                else if((dx>0)!=(want>0))key_left=!key_left;          // wrong way: other key
                                sx=int(pp.x);
                            }
                            // Keep sliding until clear of the shockwave line (radius scale/2 + 0x20 = 260 at
                            // full scale; CANDIDATE margin 280), then hold still. No fire in substate 6.
                            const int lateral=int(pp.x)-g_autoplay_boss_x;
                            const bool clear=(lateral<0?-lateral:lateral)>=280;
                            keys&=~u32(KEY_DUP|KEY_DDOWN|KEY_DLEFT|KEY_DRIGHT|KEY_Y);
                            if(!clear)keys|=(key_left?KEY_DLEFT:KEY_DRIGHT);
                        }
                        slam_was=slam_now;
                    } else if(!best&&++autoplay_quiet>=60)finish_step();
                    held=keys;down=held&~g_autoplay.previous;up_keys=g_autoplay.previous&~held;g_autoplay.previous=held;
                } else if(autoplay_step.keys==kAutoplaySteerToPickup||autoplay_step.keys==kAutoplaySteerToPoint||autoplay_step.keys==kAutoplaySteerUntil||
                          autoplay_step.keys==kAutoplayDoor) {
                    const auto pp=session.player_position();
                    const auto& pw=session.compat_player().bytes;
                    const int heading=int(uint16_t(pw[0x56]|(uint16_t(pw[0x57])<<8))&0xfff);
                    u32 steer=0;
                    std::optional<std::array<int,2>> goal;
                    if(autoplay_step.keys!=kAutoplaySteerToPickup)goal={{int(autoplay_step.cx),int(autoplay_step.cy)}};
                    // Door: line up on the door's x first (the action check 0x800411DC
                    // needs it within 208 units), stepping back south if off-line.
                    if(autoplay_step.keys==kAutoplayDoor&&std::abs(int(pp.x)-int(autoplay_step.cx))>40)
                        goal={{int(autoplay_step.cx),int(pp.z)-160}};
                    if(autoplay_step.keys==kAutoplaySteerToPickup)for(const auto& e:g_children.effect_pool().slots)if(e[0]&&e[2]==0x87){
                        goal={{int(int16_t(uint16_t(e[0x38]|(e[0x39]<<8)))),int(int16_t(uint16_t(e[0x3c]|(e[0x3d]<<8))))}};break;}
                    // S10: the dropped key counts as a pickup.
                    if(autoplay_step.keys==kAutoplaySteerToPickup&&!goal)if(const auto kp=session.st05_key_free_position())goal={{int((*kp)[0]),int((*kp)[2])}};
                    if(goal){
                        const int tx=(*goal)[0]-int(pp.x);
                        const int tz=(*goal)[1]-int(pp.z);
                        // Forward motion is (-sin h, -cos h): face atan2(-x, -z).
                        const int want=int(std::lround(std::atan2(double(-tx),double(-tz))*4096.0/6.283185307179586))&0xfff;
                        int gap=(want-heading)&0xfff;if(gap>2048)gap-=4096;
                        const int mag=gap<0?-gap:gap;
                        if(g_autoplay.last_turned&&g_autoplay.last_gap>=0&&mag>g_autoplay.last_gap+2)g_autoplay.turn_sign=-g_autoplay.turn_sign;
                        g_autoplay.last_gap=mag;g_autoplay.last_turned=mag>48;
                        // A door step ends only when z passes cy (or the area changes);
                        // stopping inside the arrival radius left Mega Man short of it.
                        const bool arrived=autoplay_step.keys!=kAutoplayDoor&&tx*tx+tz*tz<24*24;
                        if(!arrived&&mag>48)steer|=autoplay_turn_key((gap>0)==(g_autoplay.turn_sign>0));
                        if(!arrived&&mag<128)steer|=KEY_DUP;
                        if(autoplay_step.keys==kAutoplayDoor){
                            steer=session.dialogue().active?talk_keys():steer|(autoplay_tick%16u==8u?u32(KEY_A):0u);
                        }
                        if(autoplay_step.keys==kAutoplaySteerUntil){
                            if(session.dialogue().active)steer=talk_keys();
                            else if(tx*tx+tz*tz<64*64)finish_step();
                        }
                    }
                    held=steer;down=held&~g_autoplay.previous;up_keys=g_autoplay.previous&~held;g_autoplay.previous=held;
                }
                if(g_autoplay.index!=step_before||used_before==0)
                    hardware_test_trace("# diagnostic_autoplay,frame=%lu,step=%lu,keys=%03lx,circle=%d:%d,evidence=FRONTEND_DIAGNOSTIC",
                        (unsigned long)session.frame_counter(),(unsigned long)g_autoplay.index,(unsigned long)held,
                        int(autoplay_circle.dx),int(autoplay_circle.dy));
            }
            // Start opens the original sub-screen (main phase 4, paused) on the
            // bottom screen; Select+Start quits (the old Start-to-exit).
            if((down&KEY_START)&&(held&KEY_SELECT)) break;
            if(subscreen&&!subscreen_open&&(down&KEY_START)&&!opening_skip&&
               !(g_new_game_opening&&session.source_event_work()&&session.source_event_work()->active00())&&
               !session.dialogue().active&&!session.cutscene_active()&&
               session.camera().owner==l3::RuntimeCameraOwner::Gameplay){
                subscreen_open=true;subscreen->windows().set_settings(g_option_settings);subscreen->enter();subscreen_pending=0;subscreen_clock.reset();
                down&=~u32(KEY_START);held&=~u32(KEY_START);
                std::fill(subscreen_rgb.begin(),subscreen_rgb.end(),0);std::fill(subscreen_rgb2.begin(),subscreen_rgb2.end(),0);
                hardware_test_trace("# subscreen,frame=%lu,open=1",(unsigned long)session.frame_counter());
            }
            if(subscreen_open){
                const auto bits=[](u32 k){
                    uint16_t m=0;
                    if(k&KEY_START)m|=0x0008u;
                    if(k&KEY_SELECT)m|=0x0001u;
                    if(k&(KEY_A|KEY_B))m|=0x4000u;   // Cross (confirm)
                    if(k&KEY_X)m|=0x1000u;           // Triangle (back)
                    if(k&(KEY_DUP|KEY_CPAD_UP))m|=0x0010u;
                    if(k&(KEY_DDOWN|KEY_CPAD_DOWN))m|=0x0040u;
                    if(k&(KEY_DLEFT|KEY_CPAD_LEFT))m|=0x0080u;
                    if(k&(KEY_DRIGHT|KEY_CPAD_RIGHT))m|=0x0020u;
                    if(k&KEY_L)m|=0x0400u;
                    if(k&KEY_R)m|=0x0800u;
                    return m;
                };
                subscreen_pending|=bits(down);
                const u64 now_tick=svcGetSystemTick();
                subscreen_clock.advance((now_tick-previous_update_clock)/CPU_TICKS_PER_USEC,false);
                while(subscreen_open&&subscreen_clock.consume()){
                    l3::SubScreenValues values;
                    const auto status=session.bottom_screen_model();
                    values.life_800b521e=int16_t(status.hp);values.life_max_800b5260=int16_t(status.hp_max);
                    values.zenny_800c1b2c=uint32_t(std::max<int32_t>(0,status.money));
                    values.play_time_800c1b1c=uint32_t(session.frame_counter());   // CANDIDATE: session updates, not the save clock
                    values.story_flag=[&session](uint16_t bit){return session.story_flag(bit);};   // 0x800BE378 bit array
                    // 0x800BE420 = story flag bytes 168..175: normal item id owned = flag 1344 + id.
                    for(int id=0;id<64;++id)if(session.story_flag(uint16_t(1344+id)))values.owned_items_800be420[size_t(id>>3)]|=uint8_t(0x80u>>(id&7));
                    const auto frame=subscreen->update(bits(held),subscreen_pending,values);
                    subscreen_pending=0;
                    for(const auto& snd:frame.sounds)(void)l3::enqueue_source_audio_8001a008(session.source_audio_queue(),snd[0],snd[1],0);
                    if(sfx.ready()){(void)sfx.consume(session.source_audio_queue(),l3::SourceSoundListener{});sfx.tick(44100u/30u);}
                    else l3::finish_source_audio_queue_batch_8001a1d0(session.source_audio_queue());
                    // The sub-screen never clears: each update draws over the
                    // buffer from two updates earlier (the PS1 double buffer).
                    auto& target=(++subscreen_hash&1)?subscreen_rgb2:subscreen_rgb;
                    (void)l3::rasterize_message_windows(frame.packets,subscreen_pages,target.data());
                    mockup_hud_set_fullscreen(target.data(),subscreen_hash);
                    if(frame.clear_story_flag>=0)session.set_story_flag(uint16_t(frame.clear_story_flag),false);   // 0x8001DCD0: item used up
                    if(frame.item_used)   // effects 0x8005D9C4 / +1274 / 0x800BBD94/96 have no port subsystem yet
                        hardware_test_trace("# subscreen,item_used=%u,energy=%d,t94=%u,t96=%u",unsigned(frame.item_used),
                            int(frame.weapon_energy_1274),unsigned(frame.timer_800bbd94),unsigned(frame.timer_800bbd96));
                    if(frame.life_800b521e>=0||frame.byte_800b531a>=0||frame.byte_800b531b>=0||frame.byte_800b531c>=0||frame.warp_800c1b60>=0)
                        // Special Items use: life / reserve, equipment bytes, warp target (no port subsystem yet).
                        hardware_test_trace("# subscreen,special_use,life=%d,reserve=%d,531a=%d,531b=%d,531c=%d,warp=%d/%d",
                            int(frame.life_800b521e),int(frame.byte_800c1b8c),int(frame.byte_800b531a),int(frame.byte_800b531b),
                            int(frame.byte_800b531c),int(frame.warp_800c1b60),int(frame.warp_800c1b61));
                    if(frame.settings_applied){
                        // 0x80060BFC: the control profile follows the Turn byte.
                        g_option_settings=subscreen->windows().settings();
                        session.set_turn_setting_800c1b64(g_option_settings.turn_800c1b64);
                        session.set_free_look_800c1b65(g_option_settings.free_look_800c1b65);
                        sfx.set_mono(g_option_settings.sound_800c1b68!=0);
                    }
                    if(frame.exited){
                        subscreen_open=false;mockup_hud_set_fullscreen(nullptr,0);mockup_hud_invalidate();
                        hardware_test_trace("# subscreen,frame=%lu,open=0,turn=%u,free_look=%u,sound=%u,map=%u,lock_on=%u",
                            (unsigned long)session.frame_counter(),unsigned(g_option_settings.turn_800c1b64),
                            unsigned(g_option_settings.free_look_800c1b65),unsigned(g_option_settings.sound_800c1b68),
                            unsigned(g_option_settings.map_800c1b69),unsigned(g_option_settings.lock_on_800c1b66));
                    }
                }
                down=0;held=0;   // the paused game sees no input
            }
            if(auto req=session.take_window_talk()){
                try{
                    shop_windows=std::make_unique<l3::MessageWindows>(l3::load_exe_excerpt(read_binary(data_path("frontend/option.l3ex"))));
                    shop_windows->map_range(0x80160000u,session.raw_message_bank(req->bank));   // load address CANDIDATE
                    shop_windows->story_flag=[&session](uint16_t f){return session.story_flag(f);};
                    shop_windows->set_story_flag=[&session](uint16_t f,bool on){session.set_story_flag(f,on);};
                    shop_windows->phase_800c1b10=3;
                    shop_windows->set_settings(g_option_settings);
                    if(!shop_windows->open_8005382c(0,0x80160000u,uint8_t(req->block))){shop_windows.reset();session.finish_window_talk();}
                    else{shop_clock.reset();shop_pending=0;
                        hardware_test_trace("# shop_talk,frame=%lu,open=1,bank=%u,block=%u",(unsigned long)session.frame_counter(),unsigned(req->bank),unsigned(req->block));}
                }catch(const std::exception&){shop_windows.reset();session.finish_window_talk();}
            }
            if(shop_windows&&!subscreen){shop_windows.reset();session.finish_window_talk();}   // no font pages: no window host
            if(shop_windows&&subscreen){
                const auto pad_bits=[](u32 k){
                    uint16_t m=0;
                    if(k&(KEY_A|KEY_B))m|=0x4000u;
                    if(k&KEY_X)m|=0x1000u;
                    if(k&(KEY_DUP|KEY_CPAD_UP))m|=0x0010u;
                    if(k&(KEY_DDOWN|KEY_CPAD_DOWN))m|=0x0040u;
                    if(k&(KEY_DLEFT|KEY_CPAD_LEFT))m|=0x0080u;
                    if(k&(KEY_DRIGHT|KEY_CPAD_RIGHT))m|=0x0020u;
                    return m;
                };
                shop_pending|=pad_bits(down);
                shop_clock.advance((svcGetSystemTick()-previous_update_clock)/CPU_TICKS_PER_USEC,false);
                while(shop_windows&&shop_clock.consume()){
                    auto& w=*shop_windows;
                    w.zenny_800c1b2c=uint32_t(std::max<int32_t>(0,session.source_money_800c1b2c()));
                    w.life_max_800b5260=int16_t(session.hp_max());
                    for(size_t b=0;b<w.flags_800be378.size();++b){uint8_t v=0;for(int k=0;k<8;++k)if(session.story_flag(uint16_t(b*8+size_t(k))))v|=uint8_t(0x80u>>k);w.flags_800be378[b]=v;}
                    auto frame=w.tick_80053b40(pad_bits(held),shop_pending);shop_pending=0;
                    session.set_money_800c1b2c(int32_t(w.zenny_800c1b2c));
                    if(frame.shop_bought==0x23)session.raise_life_max(16);   // 0x800572C8: max life +16, life to max
                    if(frame.shop_bought>=0||frame.shop_sold>=0)   // 0x24/0x25 canteen bytes and the 0x80061320 re-equip: no port state yet
                        hardware_test_trace("# shop,frame=%lu,bought=%d,sold=%d,zenny=%lu",(unsigned long)session.frame_counter(),
                            int(frame.shop_bought),int(frame.shop_sold),(unsigned long)w.zenny_800c1b2c);
                    for(const auto& snd:frame.sounds)(void)l3::enqueue_source_audio_8001a008(session.source_audio_queue(),snd[0],snd[1],0);
                    if(sfx.ready()){(void)sfx.consume(session.source_audio_queue(),l3::SourceSoundListener{});sfx.tick(44100u/30u);}
                    else l3::finish_source_audio_queue_batch_8001a1d0(session.source_audio_queue());
                    auto& target=(++subscreen_hash&1)?subscreen_rgb2:subscreen_rgb;
                    std::fill(target.begin(),target.end(),0);
                    (void)l3::rasterize_message_windows(frame.packets,subscreen_pages,target.data());
                    mockup_hud_set_fullscreen(target.data(),subscreen_hash);
                    if(!(w.flags_80098a58&0x80000000u)){   // every window closed: the talk runner ends
                        shop_windows.reset();session.finish_window_talk();mockup_hud_set_fullscreen(nullptr,0);mockup_hud_invalidate();
                        hardware_test_trace("# shop_talk,frame=%lu,open=0",(unsigned long)session.frame_counter());
                    }
                }
                down=0;held=0;
            }
            if(session.save_screen_open()&&subscreen){
                const auto pad_bits=[](u32 k){
                    uint16_t m=0;
                    if(k&(KEY_A|KEY_B))m|=0x4000u;   // Cross (confirm)
                    if(k&KEY_X)m|=0x1000u;           // Triangle (back)
                    if(k&(KEY_DUP|KEY_CPAD_UP))m|=0x0010u;
                    if(k&(KEY_DDOWN|KEY_CPAD_DOWN))m|=0x0040u;
                    if(k&(KEY_DLEFT|KEY_CPAD_LEFT))m|=0x0080u;
                    if(k&(KEY_DRIGHT|KEY_CPAD_RIGHT))m|=0x0020u;
                    return m;
                };
                if(!save_screen){
                    try{save_screen=std::make_unique<l3::SourceSaveScreen>(l3::load_exe_excerpt(read_binary(data_path("frontend/option.l3ex"))));}
                    catch(...){save_screen.reset();}
                    if(save_screen){
                        // 0x8006689C reads each file's first 0x180 bytes; a block that fails the checks is broken.
                        std::array<l3::SaveSlotRecord,5> slots{};
                        for(int i=0;i<5;++i){
                            char path[64];std::snprintf(path,sizeof path,"sdmc:/3ds/Legends3DS/save_01516_slot%d.blk",i+1);
                            std::vector<uint8_t> blk;try{blk=read_binary(path);}catch(...){}
                            if(blk.empty())continue;
                            if(blk.size()<0x1F00||!l3::source_save_block_valid(blk.data(),blk.size())){slots[size_t(i)].status=3;continue;}
                            slots[size_t(i)].status=0;slots[size_t(i)].stage=blk[0x100];   // +0x109 = 0: valid (0x80066AF4)
                            std::copy(blk.begin()+0x101,blk.begin()+0x109,slots[size_t(i)].time_glyphs.begin());
                        }
                        save_screen->begin(slots);save_clock.reset();save_pending=0;
                        hardware_test_trace("# save_screen,frame=%lu,open=1",(unsigned long)session.frame_counter());
                    } else session.finish_save_screen();
                }
                if(save_screen){
                    save_pending|=pad_bits(down);
                    save_clock.advance((svcGetSystemTick()-previous_update_clock)/CPU_TICKS_PER_USEC,false);
                    while(save_screen&&save_clock.consume()){
                        auto t=save_screen->tick(pad_bits(held),save_pending);save_pending=0;
                        {static int ss_was=-1;const int ss=save_screen->sub()*256+save_screen->step();
                         if(ss!=ss_was){ss_was=ss;hardware_test_trace("# save_screen,frame=%lu,sub=%u,step=%u,flags=%08lx,unported=%u",
                            (unsigned long)session.frame_counter(),unsigned(save_screen->sub()),unsigned(save_screen->step()),
                            (unsigned long)save_screen->windows().flags_80098a58,unsigned(t.frame.unported_opcodes));}}
                        for(const auto& snd:t.frame.sounds)(void)l3::enqueue_source_audio_8001a008(session.source_audio_queue(),snd[0],snd[1],0);
                        if(sfx.ready()){(void)sfx.consume(session.source_audio_queue(),l3::SourceSoundListener{});sfx.tick(44100u/30u);}
                        else l3::finish_source_audio_queue_batch_8001a1d0(session.source_audio_queue());
                        if(t.write_slot){
                            // 0x80065064 + 0x80065384 + 0x80064D74(card 1, slot): the block, then the native file.
                            std::array<uint8_t,l3::kSourceSaveBlockBytes> block{};
                            auto in=session.source_save_block_inputs(*t.write_slot);
                            in.globals_800c1b10[0x55]=g_option_settings.free_look_800c1b65;in.globals_800c1b10[0x56]=g_option_settings.lock_on_800c1b66;
                            in.globals_800c1b10[0x58]=g_option_settings.sound_800c1b68;in.globals_800c1b10[0x59]=g_option_settings.map_800c1b69;
                            int result=-1;
                            if(l3::build_source_save_block_80065064(save_screen->windows().excerpt(),in,block)){
                                char path[64];std::snprintf(path,sizeof path,"sdmc:/3ds/Legends3DS/save_01516_slot%u.blk",unsigned(*t.write_slot)+1u);
                                if(FILE* bf=std::fopen(path,"wb")){
                                    const bool bok=std::fwrite(block.data(),1,l3::kSourceSaveTransferBytes,bf)==l3::kSourceSaveTransferBytes;
                                    if(std::fclose(bf)==0&&bok)result=0;
                                }
                            }
                            if(result==0){
                                try{const auto bytes=l3::cook_l3save(session.native_save_state());
                                    if(FILE* nf=std::fopen("sdmc:/3ds/Legends3DS/save_01516.l3sv","wb")){std::fwrite(bytes.data(),1,bytes.size(),nf);std::fclose(nf);}}catch(...){}
                            }
                            std::array<uint8_t,8> glyphs{};std::copy(block.begin()+0x101,block.begin()+0x109,glyphs.begin());
                            save_screen->write_result(result,block[0x100],glyphs);
                            hardware_test_trace("# save_screen,frame=%lu,write_slot=%u,result=%d,stage=%u",(unsigned long)session.frame_counter(),unsigned(*t.write_slot)+1u,result,unsigned(block[0x100]));
                        }
                        auto& target=(++subscreen_hash&1)?subscreen_rgb2:subscreen_rgb;
                        std::fill(target.begin(),target.end(),0);
                        (void)l3::rasterize_message_windows(t.frame.packets,subscreen_pages,target.data());
                        mockup_hud_set_fullscreen(target.data(),subscreen_hash);
                        if(t.done){
                            save_screen.reset();session.finish_save_screen();mockup_hud_set_fullscreen(nullptr,0);mockup_hud_invalidate();
                            hardware_test_trace("# save_screen,frame=%lu,open=0",(unsigned long)session.frame_counter());
                        }
                    }
                }
                down=0;held=0;   // phase 6: the game sees no input
            }
            if(g_render_submissions==1)boot_log(MML_BOOT_FIRST_FRAME,"waiting for first 3D GPU submission");
            const u64 gpu_wait_us=acquire_gpu_frame("gameplay frame");
            if(g_render_submissions==1)boot_log(MML_BOOT_FIRST_FRAME,"first 3D GPU submission synchronized");
            const u32 released_keys=up_keys;
            const bool ui_focus=(held&KEY_SELECT)!=0;
            if(down&KEY_SELECT) {select_ui_used=false;ui_hold_frames=0;}
            if(ui_focus) {
                const auto pp=session.player_position();
                const auto ui_view=l3::make_mockup_map_view(session.active_map(),session.map_area_index(),pp.x,pp.z,session.player_yaw());
                const auto command=[&](l3::MockupUiCommand c) {(void)l3::mockup_ui_command(ui_state,ui_view,c);select_ui_used=true;};
                if(down&KEY_X) command(l3::MockupUiCommand::ZoomMap);
                if(down&KEY_B) command(l3::MockupUiCommand::CenterPlayer);
                if(down&KEY_A) command(l3::MockupUiCommand::ToggleVisible);
                const u32 pan=(ui_hold_frames++%8u==0u)?held:down;
                if(pan&KEY_DLEFT) command(l3::MockupUiCommand::PanLeft);
                if(pan&KEY_DRIGHT) command(l3::MockupUiCommand::PanRight);
                if(pan&KEY_DUP) command(l3::MockupUiCommand::PanUp);
                if(pan&KEY_DDOWN) command(l3::MockupUiCommand::PanDown);
            }
            const u32 touch_up=hidKeysUp()&KEY_TOUCH;
            if((down|held|touch_up)&KEY_TOUCH) {
                touchPosition touch{};
                if((down|held)&KEY_TOUCH) hidTouchRead(&touch);
                const auto touch_player=session.player_position();
                const auto touch_map=l3::make_mockup_map_view(session.active_map(),
                    session.map_area_index(),touch_player.x,touch_player.z);
                const auto phase=(down&KEY_TOUCH)?l3::MockupTouchPhase::Begin:
                    touch_up?l3::MockupTouchPhase::End:l3::MockupTouchPhase::Move;
                (void)l3::mockup_ui_touch_event(ui_state,touch_map,phase,touch.px,touch.py);
            }
            const auto source_handoff = g_source_event_boot ? session.source_area_handoff()
                : std::optional<l3::SourceEventHandoffTransitionIntent>{};
            if(!source_handoff)failed_source_handoff_generation.reset();
            const bool source_area_transition = source_handoff &&
                failed_source_handoff_generation != source_handoff->source_generation &&
                session.can_commit_source_area_handoff();
            if (source_handoff && !source_area_transition && session.frame_counter()%60u == 0u)
                hardware_test_trace("# source_area_handoff_held,frame=%lu,destination=%u,command_status=%u,source_request_retained=true",
                    (unsigned long)session.frame_counter(),unsigned(source_handoff->destination_area),
                    unsigned(session.source_event_command_result().status));
            // Player door event 0x80050C2C case 3: event 0 runs in tick() and
            // offers the load at substate 6 (356C = 1); this commit is the loader.
            // ST00 post-win event 3 (0x80102058) requests area 4 the same way
            // (356C = 2); it shares the door's commit plumbing below.
            const auto door_only=source_area_transition?std::optional<l3::SourceEventHandoffTransitionIntent>{}
                : session.source_door_transition();
            const bool post_win=!source_area_transition&&!door_only&&session.source_post_win_transition().has_value();
            const auto door_handoff=post_win?session.source_post_win_transition():door_only;
            if(!door_handoff)failed_door_generation.reset();
            const bool door_transition=door_handoff&&failed_door_generation!=door_handoff->source_generation&&
                (post_win?session.can_commit_source_post_win_transition():session.can_commit_source_door_transition());
            if(source_area_transition || door_transition || ((released_keys&KEY_SELECT) && !select_ui_used)) {
                const u64 transition_start=svcGetSystemTick();
                hardware_test_area_event(source_area_transition?"source_transition_before":
                    door_transition?"door_transition_before":"transition_before",g_current_area,0,
                    g_package_bytes,g_package_decoded_estimate,g_package_peak_estimate);
                const size_t outgoing_area=g_current_area;
                const uint16_t outgoing_music=music.ready()?music.area_request(outgoing_area):0xFFFF;
                const size_t outgoing_primitives=g_area_primitive_count;
                const int32_t outgoing_min_y=g_area_min_y,outgoing_max_y=g_area_max_y;
                size_t next_area=outgoing_area;
                l3::RuntimeVec3i next_spawn{};
                uint16_t next_yaw=0;
                l3::ActorAreaRuntime next_actors;
                bool resources_changed=false,restoration_failed=false;
                try {
                    l3::transition_area_resources([&] {
                        next_area=source_area_transition?source_handoff->destination_area:
                            door_transition?door_handoff->destination_area:
                            next_diagnostic_area(map,render,(outgoing_area+1u)%map.areas.size());
                        const auto* binding=session.registered_area(next_area);
                        if (!binding) throw std::runtime_error("selected area has no runtime registration");
                        next_spawn=source_area_transition?l3::RuntimeVec3i{source_handoff->spawn[0],source_handoff->spawn[1],source_handoff->spawn[2]}:
                            door_transition?l3::RuntimeVec3i{door_handoff->spawn[0],door_handoff->spawn[1],door_handoff->spawn[2]}:
                            first_positive_cell_center(map,next_area);
                        if (source_area_transition) {
                            next_yaw=uint16_t(source_handoff->raw[10])|(uint16_t(source_handoff->raw[11])<<8);
                        } else if (door_transition) {
                            next_yaw=uint16_t(door_handoff->raw[10])|(uint16_t(door_handoff->raw[11])<<8);
                        } else if (terrain_xyz_active()) {
                            const auto entry=inspection_entry(map,render,next_area);
                            next_spawn={entry.origin.x,entry.origin.y,entry.origin.z};next_yaw=entry.yaw;
                        }
                        preflight_current_terrain(map,render,next_area);
                        // Actor mesh admission is capped at 512KiB per area;
                        // only these bounded CPU actors coexist during staging.
                        next_actors=load_area_actors(*binding,map,next_area,actor_metadata,session.source_stats_selector());
                        resources_changed=true;
                        set_e007_gate_cells(*binding,map,next_area);
                        rebuild_current_terrain(map,render,&terrain_materials,&player_materials,next_area);
                    }, [&] {
                        // RuntimeSession copies fallible work before changing
                        // collision, actor-table identity or pending events.
                        if (!(source_area_transition?session.commit_source_area_handoff():
                              door_transition?(post_win?session.commit_source_post_win_transition():session.commit_source_door_transition()):
                              session.transition_to_area(next_area,next_spawn,next_yaw)))
                            throw std::runtime_error("selected area transition rejected");
                        // The door arrival is event 0's offset from the request.
                        if (door_transition) {next_spawn=session.player_position();next_yaw=session.player_yaw();}
                        // The committed replacement invalidates the command
                        // owner. A rejected staging attempt retains its audio.
                        xa_audio.close();xa_transport={};clear_applied_mix();
                        hardware_test_trace("# source_xa_unload,linear=%lu,index=%lu,source_handoff=%u,reason=committed_area_replacement,retail_overlap_verified=false",
                            (unsigned long)xa_audio.linear_bytes(),
                            (unsigned long)xa_audio.stream().resident_index_bytes(),unsigned(source_area_transition));
                        g_children.initialize();
                        source_buster_proxy_mask=0xffu;
                    }, [&] {
                        l3::unload_imported_actors(next_actors);
                        if (resources_changed) {
                            // Old3DS avoids two GPU/cache sets at once. Rebuild
                            // the old view from owner-local data on rejection.
                            try {
                                set_e007_gate_cells(session.active_area(),map,outgoing_area);
                                rebuild_current_terrain(map,render,&terrain_materials,&player_materials,outgoing_area);
                            } catch (const std::exception& restore_error) {
                                restoration_failed=true;
                                release_all_render_resources();terrain_materials={};player_materials={};
                                boot_log(MML_BOOT_DATA,restore_error.what());
                                throw std::runtime_error("area transition restoration failed; partial resources released");
                            }
                        }
                        g_area_primitive_count=outgoing_primitives;
                        g_area_min_y=outgoing_min_y;g_area_max_y=outgoing_max_y;
                    });
                    l3::unload_imported_actors(actors);
                    actors=std::move(next_actors);
                    // Presentation resources belong to the outgoing area,
                    // independent of the recorded simulation phase gate.
                    // That gate becomes inactive on replacement and may never
                    // call service_scene_actors again. Retire only after the
                    // fallible transition has committed; failed staging keeps
                    // the old scene and its textures available for restoration.
                    if(!session.source_event_phase5_resources().resident_in(session.active_area().ebd)) {
                        const bool retired=scene_actor40.has_value()||scene_e0.has_value()||
                            !g_scene_actor40_materials.empty()||!g_scene_materials.empty();
                        scene_actor40.reset();scene_e0.reset();
                        scene_actor40_prefix_ready=scene_actor40_pose_ready=false;
                        release_scene_actor40_materials();release_scene_materials();
                        if(retired)hardware_test_area_event("outgoing_scene_released",next_area,0,
                            g_package_bytes,g_package_decoded_estimate,g_package_peak_estimate);
                    }
                    // This native area adapter creates source work through
                    // seed_fresh_stage_runtime_work, rather than reusing live
                    // pool slots. The opt-in diagnostic explicitly admits the
                    // original fresh pool/shift stores for those new owners.
                    // It does not establish natural retail transition order.
                    if(g_source_actor_proxy)for(auto& actor:actors.actors)
                        (void)l3::initialize_imported_actor_fresh_pose_proxy_subset(actor);
                    actor_revisions={session.conditional_spawn_revision(),
                        session.conditional_spawn_revision(),std::nullopt};
                    if(g_stage==0&&actor_metadata.event_poll)session.bind_source_event_profile(*actor_metadata.event_poll,0);
                    // The fade work and the 0x1F800001 budget are globals the area
                    // change does not touch; the native owner drops them with the
                    // area, so rebind the profile and the fresh ST00 budget 2
                    // (CANDIDATE: no other writer of 0x1F800001 is known).
                    if(actor_metadata.fade_startup&&session.bind_source_fade_profile(*actor_metadata.fade_startup))
                        session.bind_source_fade_scheduler_budget(2);
                    g_current_area=next_area;spawn=next_spawn;inspection_yaw=next_yaw;
                    // 0x80019C20 fades the music when the destination's differs;
                    // 0x80019D18 then queues it (the same request keeps playing).
                    // An event area cut (356C = 0xFF, ST02 0x801002C8) skips the
                    // music change (0x8001F408).
                    const bool event_cut=door_transition&&door_handoff->raw[12]==0xFFu;
                    if(event_cut)hardware_test_trace("# source_event_area_cut,frame=%lu,stage=%u,area=%u",
                        (unsigned long)session.frame_counter(),unsigned(g_stage),unsigned(next_area));
                    if(music.ready()&&!event_cut){
                        const uint16_t incoming=music.area_request(next_area);
                        if(incoming!=0xFFFF&&incoming!=outgoing_music)music.fade_out();
                        area_music_80019d18(next_area);
                    }
                    hardware_test_actor_event(g_current_area,actors);
                    mockup_hud_invalidate();
                    pending_fire=pending_lock=pending_dialogue=false;
                    pending_psx_pressed=0;
                    hardware_test_geometry_event(terrain_xyz_active(),g_current_area,g_area_primitive_count,g_area_min_y,g_area_max_y);
                    hardware_test_area_event(source_area_transition?"source_transition_after":
                        door_transition?"door_transition_after":"transition_after",g_current_area,
                        (svcGetSystemTick()-transition_start)/CPU_TICKS_PER_USEC,
                        g_package_bytes,g_package_decoded_estimate,g_package_peak_estimate);
                    last_valid=spawn;
                    gameplay_clock.reset();
                    previous_update_clock=svcGetSystemTick();
                } catch (const std::exception& error) {
                    boot_log(MML_BOOT_DATA,error.what());
                    // A retained source request must not retry a failed disk/GPU
                    // replacement every frame. Keep the old area and intent;
                    // a fresh source lease or relaunch can retry preparation.
                    if(source_area_transition)failed_source_handoff_generation=source_handoff->source_generation;
                    if(door_transition)failed_door_generation=door_handoff->source_generation;
                    hardware_test_area_event(restoration_failed?"transition_restore_failed":"transition_rejected",
                        outgoing_area,(svcGetSystemTick()-transition_start)/CPU_TICKS_PER_USEC,
                        g_package_bytes,g_package_decoded_estimate,g_package_peak_estimate);
                    if (restoration_failed) throw;
                    // Rejected loading is still a loading pause. Restoration
                    // time must not become movement catch-up in the old area.
                    pending_fire=pending_lock=pending_dialogue=false;
                    pending_psx_pressed=0;gameplay_clock.reset();
                    previous_update_clock=svcGetSystemTick();
                }
            }

            circlePosition cp{}; hidCircleRead(&cp);
            if(g_autoplay.active)cp=autoplay_circle;
            l3::RuntimeInputFrame in{};
            // L+R together = R2 look (pad_shoulder_look.h); ZR still works.
            const uint16_t raw_held_psx=make_psx_held(held,cp);
            in.held_psx_mask=l3::fold_shoulder_look_held(raw_held_psx);
            in.pressed_psx_mask=l3::fold_shoulder_look_pressed(make_psx_held(down,circlePosition{}),raw_held_psx);
            in.fire_pressed=(down&KEY_Y)!=0;
            in.fire_held=(held&KEY_Y)!=0;
            in.lock_pressed=(down&KEY_X)!=0;
            in.lock_held=(held&KEY_X)!=0;
            in.advance_dialogue=(down&KEY_A)!=0;
            in.dialogue_left=(down&(KEY_DLEFT|KEY_CPAD_LEFT))!=0;
            in.dialogue_right=(down&(KEY_DRIGHT|KEY_CPAD_RIGHT))!=0;
            const u64 update_start=svcGetSystemTick();
            const u64 update_clock=svcGetSystemTick();
            uint64_t elapsed_us=(update_clock-previous_update_clock)/CPU_TICKS_PER_USEC;
            // On the PS1 the scene timeline (one tick per two VBlanks) and the
            // XA stream (150 sectors/s) both run off hardware clocks; the oracle
            // measures 5.000 sectors per tick, i.e. 37800/30 = 1260 frames per
            // tick. While the opening's XA plays, its DSP position is the clock,
            // so the 3DS audio rate cannot drift from the lip-sync cues.
            if(opening_skip){
                elapsed_us=16u*33334u;xa_clock_bound=false;
            } else if(g_new_game_opening&&session.source_event_work()&&session.source_event_work()->active00()&&
               xa_audio.observation().playing){
                const uint64_t position=xa_audio.position_frames();
                if(xa_clock_bound&&position>=xa_clock_frames){
                    xa_clock_remainder+=(position-xa_clock_frames)*1000000u;
                    elapsed_us=xa_clock_remainder/37800u;xa_clock_remainder%=37800u;
                }
                xa_clock_bound=true;xa_clock_frames=position;
            } else xa_clock_bound=false;
            gameplay_clock.advance(elapsed_us,ui_focus||subscreen_open);
            previous_update_clock=update_clock;
            if (ui_focus) {
                pending_fire=pending_lock=pending_dialogue=false;pending_psx_pressed=0;
            }
            else {
                pending_psx_pressed|=in.pressed_psx_mask;
                pending_fire=pending_fire||in.fire_pressed;
                pending_lock=pending_lock||in.lock_pressed;
                pending_dialogue=pending_dialogue||in.advance_dialogue;
                pending_left=pending_left||in.dialogue_left;pending_right=pending_right||in.dialogue_right;
            }
            // Bounded catch-up retains debt; no variable-delta physics or render-rate animation.
            for (unsigned step=0;step<(opening_skip?16u:4u) && gameplay_clock.consume();++step) {
                in.fire_pressed=pending_fire;in.lock_pressed=pending_lock;in.advance_dialogue=pending_dialogue;
                in.dialogue_left=pending_left;in.dialogue_right=pending_right;pending_left=pending_right=false;
                in.pressed_psx_mask=pending_psx_pressed;pending_psx_pressed=0;
                pending_fire=pending_lock=pending_dialogue=false;
                g_game_over_freeze=false;
                if(g_game_over.active){
                    l3::SourceGameOverInputs go_in;
                    // A fade started this update is still a queued scheduler intent
                    // (0x80012E10); count it as busy until the callback ends.
                    go_in.fade_busy_80098a72=session.source_fade_busy_80098a72()?session.source_fade_busy_80098a72():
                        int16_t(session.source_fade_intents().count||session.source_fade_callback_state().running?1:0);
                    go_in.busy_800a8788=0;                                     // CANDIDATE: CD/XA idle
                    go_in.start_pressed=(in.pressed_psx_mask&0x8u)!=0;
                    go_in.jingle_playing=music.playing(0);
                    const uint8_t sub_before=uint8_t(g_game_over.sub);
                    const auto go=l3::step_source_game_over_80016798(g_game_over,go_in);
                    if(go.endpoint_hold_1f800001)session.bind_source_fade_scheduler_budget(go.endpoint_hold_1f800001);
                    if(go.fade){const auto fs=session.start_source_fade_80017c30(*go.fade);
                        hardware_test_trace("# game_over_fade,frame=%lu,type=%u,status=%u,committed=%u",(unsigned long)session.frame_counter(),
                            unsigned(*go.fade),unsigned(fs.status),unsigned(fs.committed));}
                    if(go.stop_music)music.stop_all();
                    if(go.load_gameover){
                        // Sub 2 reads GAMEOVER.BIN (Cd_read_comb 0x19) on every stage; its VAB 36 / SEP 41
                        // carry the jingle request 0x41. The native ST00 bank holds them (cook_music_bank.py
                        // EXTRA_REQUESTS); stages without a cooked bank open it here, so sub 4 waits for the
                        // jingle (0x8001A0A8(0)). The stage reverb is not re-applied (CANDIDATE).
                        if(!music.ready()){
                            char path[256];std::snprintf(path,sizeof(path),"%saudio/music_st00.l3mu",kDataRoot);
                            const bool ready=music.open(path);
                            hardware_test_trace("# game_over_music_open,frame=%lu,ready=%u,reason=%s",
                                (unsigned long)session.frame_counter(),unsigned(ready),music.error());
                        }
                        try{
                            const auto cache=l3::load_l3material_cache(read_binary(data_path("materials/gameover.l3mc")),true);
                            for(const auto& e:cache.entries){
                                if(!e.resolved)continue;
                                GpuMaterial m;m.material_word=e.material_word;g_frontend_materials.push_back(m);
                                auto& owned=g_frontend_materials.back();owned.texture_ready=upload_material_texture(&e,owned.texture);
                            }
                            psx_resolver_reset();
                        }catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
                    }
                    if(go.sound){const auto q=l3::enqueue_source_audio_8001a008(session.source_audio_queue(),*go.sound,0,0);
                        hardware_test_trace("# game_over_sound,frame=%lu,sound=%u,queued=%u",(unsigned long)session.frame_counter(),unsigned(*go.sound),unsigned(q));}
                    if(go.cd_8001d854)music.fade_out();
                    if(go.clear_flag_1fe)session.set_story_flag(0x1fe,false);
                    if(go.to_front_end&&!g_game_over_front_end_logged){
                        g_game_over_front_end_logged=true;g_return_to_title=true;
                        hardware_test_trace("# game_over_front_end,frame=%lu,return_to_title=1",(unsigned long)session.frame_counter());
                    }
                    g_game_over_freeze=!go.update_pass;
                    static unsigned long game_over_steps=0;++game_over_steps;   // the frame counter holds while frozen
                    if(sub_before!=uint8_t(g_game_over.sub))
                        hardware_test_trace("# game_over,frame=%lu,step=%lu,sub=%d,timer08=%d,fade=%d,jingle=%u",(unsigned long)session.frame_counter(),
                            game_over_steps,int(g_game_over.sub),int(g_game_over.timer_08),int(go_in.fade_busy_80098a72),unsigned(go_in.jingle_playing));
                }
                const auto actor_gameplay_owned=[&]{
                    // Tutorial messages keep gameplay; their handlers pause the
                    // object classes through 0x8002EE90 (mode 1). CANDIDATE consumer:
                    // the native class-0x20 loop holds while paused.
                    return !g_game_over_freeze&&!(session.dialogue().active&&session.dialogue().gates_gameplay)&&
                        session.tutorial_pause_mode()!=1&&!session.cutscene_active()&&
                        session.camera().owner==l3::RuntimeCameraOwner::Gameplay;
                };
                // ST00 event3 writes the scripted entry position while its
                // camera owns presentation. PSXRecomp slot-2 frames 7354..7382
                // keep the pad neutral (FFFF) while z advances 16 units/fixed
                // update to -1632, then remains there. Keep event ownership
                // through the recovered presentation cycle: handing the player
                // back earlier lets the still-live door-arrival state restore
                // the room spawn on the following update.
                in.source_event_player_position.reset();
                for(const auto& actor:actors.actors)
                    if(l3::source_area3_boss_forces_player_entry(actor,session.player_position().z)){
                        auto scripted=session.player_position();
                        scripted.z=std::min<int32_t>(-1632,scripted.z+16);
                        in.held_psx_mask=in.pressed_psx_mask=0;
                        in.source_event_player_position=scripted;
                        in.fire_pressed=in.lock_pressed=in.advance_dialogue=false;
                        in.dialogue_left=in.dialogue_right=false;break;
                    }
                const bool actor_tick_admitted=(retail_actor_animation_requested()||actor_state_fields_requested())&&actor_gameplay_owned();
                if (retail_animation_requested()) (void)l3::runtime_animation_prepare(animation,player_track,session);
                if(source_xa_requested&&session.source_event_command_result().pending_request){
                    const auto& command=session.source_event_command_result();
                    const auto& request=*command.pending_request;
                    const bool pause_request=request.source_function==0x8001d254u&&request.command==9;
                    bool prefix_ready=!pause_request;
                    if(pause_request&&command.pending_mix_program){
                        const auto& program=*command.pending_mix_program;
                        const auto digest=l3::source_event_cd_mix_program_digest(program);
                        const bool same_request=applied_mix_request&&
                            applied_mix_request->source_function==request.source_function&&
                            applied_mix_request->command==request.command&&
                            applied_mix_request->parameter_bytes==request.parameter_bytes&&
                            applied_mix_request->parameters==request.parameters;
                        const bool new_prefix=!same_request||applied_mix_digest!=digest||applied_mix_count!=program.count;
                        if(new_prefix){
                            clear_applied_mix();applied_mix_request=request;
                            applied_mix_digest=digest;applied_mix_count=program.count;
                        }
                        // Preserve exact source ordering: any older queued mix,
                        // then this admitted 127/254-call prefix, then pause.
                        // No timers or assumed DSP completion supply a receipt.
                        const size_t previous_applied=applied_mix_index;
                        if(program.count<=program.records.size()&&session.source_event_cd_mix_intents().count==0){
                            while(applied_mix_index<program.count&&
                                  xa_audio.apply_diagonal_mix(program.records[applied_mix_index].values))
                                ++applied_mix_index;
                            prefix_ready=applied_mix_index==program.count;
                        }
                        if(new_prefix||previous_applied!=applied_mix_index)
                            hardware_test_trace("# source_native_mix_prefix,frame=%lu,applied=%lu,count=%lu,digest=%016llx,pause_allowed=%u",
                                (unsigned long)session.frame_counter(),(unsigned long)applied_mix_index,
                                (unsigned long)program.count,(unsigned long long)digest,unsigned(prefix_ready));
                    }else if(!pause_request)clear_applied_mix();
                    if(prefix_ready){
                        const auto r=l3::service_native_xa_cd_request(xa_transport,xa_audio.stream(),request,xa_audio.observation());
                        if(r.request_start)(void)xa_audio.start();
                        if(r.request_pause){
                            const bool paused=xa_audio.pause();
                            hardware_test_trace("# source_native_pause,frame=%lu,requested=true,backend_paused=%u,prefix_count=%lu,receipt_deferred_until_observation=true",
                                (unsigned long)session.frame_counter(),unsigned(paused),(unsigned long)applied_mix_index);
                        }
                        if(r.receipt){
                            l3::SourceEventCommandInputs receipts;receipts.receipt_count=1;receipts.receipts[0]=*r.receipt;
                            if(pause_request){
                                receipts.receipts[0].applied_mix_prefix_count=static_cast<uint16_t>(applied_mix_index);
                                receipts.receipts[0].applied_mix_prefix_digest=applied_mix_digest;
                            }
                            (void)session.deliver_source_event_cd_receipts(receipts);
                        }
                    }
                }else clear_applied_mix();
                const auto service_scene_actors=[&] {
                if(scene_actor40) {
                    if(!session.source_event_phase5_resources().resident_in(session.active_area().ebd)){scene_actor40.reset();scene_actor40_prefix_ready=scene_actor40_pose_ready=false;release_scene_actor40_materials();}
                    else if(!scene_actor40_pose_ready){
                        const auto result=session.service_diagnostic_scene_actor40_initializer(*scene_actor40);
                        scene_actor40_prefix_ready=scene_actor40_pose_ready=result.committed;
                        if(unsigned(result.status)!=last_actor40_pose_status||result.committed){
                            const auto& globals=session.source_scene_actor40_initializer_globals();
                            hardware_test_trace("# source_actor40_initializer,frame=%lu,status=%u,committed=%u,parts=%u,work08_ack=%u,mirror_bytes=12,fixed_position_written=false,global70=%08lx,global74=%08lx,chronology=CANDIDATE",
                                (unsigned long)session.frame_counter(),unsigned(result.status),unsigned(result.committed),unsigned(result.pose_parts),
                                unsigned(result.committed),(unsigned long)globals.word_80122470.value_or(0),(unsigned long)globals.word_80122474.value_or(0));
                            last_actor40_pose_status=unsigned(result.status);
                        }
                    }
                    else {
                        const auto result=session.service_diagnostic_scene_actor40_update(*scene_actor40);
                        // 0x8010C820 tail: face cues and scripts, UV copies 0x8002D320.
                        if(g_face_profile.loaded&&session.source_event_work()){
                            const auto& ev=*session.source_event_work();
                            if(ev.known[8]&&ev.known[9]&&ev.known[0x1c]&&ev.known[0x1d]&&ev.known[0x1e]&&ev.known[0x1f]){
                                std::array<l3::SourceFaceUvCopy,4> copies{};
                                const uint16_t h08=uint16_t(ev.raw[8]|(ev.raw[9]<<8));
                                const uint32_t w1c=uint32_t(ev.raw[0x1c])|(uint32_t(ev.raw[0x1d])<<8)|(uint32_t(ev.raw[0x1e])<<16)|(uint32_t(ev.raw[0x1f])<<24);
                                const size_t n=l3::step_source_scene_face_8010c820(g_face_state,g_face_profile,h08,w1c,copies);
                                const auto& ebd=session.active_area().ebd;
                                const auto apply=[&](l3::ActorMeshResource& mesh,const std::array<uint8_t,96>& descriptor,const l3::SourceFaceUvCopy& c){
                                    for(size_t slot=0;slot<mesh.model.parts.size()&&slot<24;++slot)if(descriptor[slot*4]==c.destination_part)
                                        (void)l3::apply_source_face_uv_8002d320(mesh.model.parts[slot],ebd.source_payload.data(),ebd.source_payload.size(),
                                            ebd.load_base,scene_actor40->descriptor_token,c.source_part,c.offset);};
                                for(size_t i=0;i<n;++i){
                                    apply(scene_actor40->mesh,scene_actor40->descriptor_copy,copies[i]);
                                    if(scene_actor40->mesh_variant)apply(scene_actor40->mesh_variant->mesh,scene_actor40->mesh_variant->descriptor,copies[i]);
                                    hardware_test_trace("# source_face,frame=%lu,part=%u,source=%u,offset=%08lx,source_fn=8010C820",
                                        (unsigned long)session.frame_counter(),unsigned(copies[i].destination_part),unsigned(copies[i].source_part),(unsigned long)copies[i].offset);
                                }
                            }
                        }
                        if(result.request_reset||unsigned(result.status)!=last_actor40_update_status||session.frame_counter()%60u==0u){
                            hardware_test_trace("# source_actor40_update,frame=%lu,status=%u,committed=%u,state=%u,substate=%u,request=%u,shadow_pending=%u,timed_cues_pending=%u,tail_status=%u,player_mirrors=%u,chronology=CANDIDATE",
                                (unsigned long)session.frame_counter(),unsigned(result.status),unsigned(result.committed),
                                unsigned(result.state),unsigned(result.substate),unsigned(result.request),
                                unsigned(result.shadow_pending),unsigned(result.timed_cues_pending),
                                result.tail_status?unsigned(*result.tail_status):255u,unsigned(result.final_player_mirrors_applied));
                            const auto& work=session.source_event_phase5_context().pool40.slots[0];
                            const auto raw_short=[&](size_t at){const uint16_t value=uint16_t(work.raw[at])|(uint16_t(work.raw[at+1])<<8);
                                return value<32768u?int(value):int(value)-65536;};
                            hardware_test_trace("# source_actor40_position,frame=%lu,state=%u,substate=%u,x=%d,y=%d,z=%d,request=%u,halfword_owner=80030150,physics_1to1=false",
                                (unsigned long)session.frame_counter(),unsigned(work.raw[9]),unsigned(work.raw[10]),
                                raw_short(20),raw_short(22),raw_short(24),unsigned(work.raw[172]));
                            last_actor40_update_status=unsigned(result.status);
                        }
                    }
                }
                // Original80015E04 lower-family80 sweep follows class40
                // and precedes the80015E0C E0 sweep. Unknown RNG stays held.
                if(g_source_event_boot) {
                    l3::SourceEffectDispatchInputProvider provider;
                    // Preserve strict reference replay: never fill a missing
                    // recorded result with a generated candidate sample.
                    if(g_actor_rng.admitted()&&!g_source_scene_rng_replay){
                        provider.effect2_candidate_rng=&g_actor_rng;
                        provider.candidate_update={session.frame_counter(),g_actor_update_ordinal,l3::SourceRngUpdatePhase::Effect2Callback};
                        provider.effect34_candidate_rng=&g_actor_rng;
                        provider.candidate34_update={session.frame_counter(),g_actor_update_ordinal,l3::SourceRngUpdatePhase::Effect34Callback};
                    }
                    const auto pass=session.service_diagnostic_scene_lower_effects(provider);
                    if(pass.children||pass.released||session.frame_counter()%60u==0u) {
                        hardware_test_trace("# source_lower80_update,frame=%lu,status=%u,visited=%u,callbacks=%u,committed=%u,held=%u,children=%u,released=%u,rng_consumed=%u,chronology=CANDIDATE",
                            (unsigned long)session.frame_counter(),unsigned(pass.status),unsigned(pass.visited),
                            unsigned(pass.callbacks),unsigned(pass.committed),unsigned(pass.held),
                            unsigned(pass.children),unsigned(pass.released),unsigned(pass.rng_consumed));
                        for(size_t i=0;i<pass.held;++i) {
                            const auto& h=pass.holds[i];
                            hardware_test_trace("# source_lower80_hold,frame=%lu,slot=%u,subtype=%u,callback=%08lx,kind=%u,status=%u,missing_offset=%u,missing_offset_known=%u,needs_rng_receipts=%u,unknowns_preserved=true",
                                (unsigned long)session.frame_counter(),unsigned(h.slot),unsigned(h.subtype),
                                (unsigned long)h.callback,unsigned(h.kind),unsigned(h.consumer_status),
                                h.missing_offset?unsigned(*h.missing_offset):255u,unsigned(h.missing_offset.has_value()),
                                unsigned(h.kind==l3::SourceEffectDispatchHoldKind::Effect2&&h.consumer_status==unsigned(l3::SourceEffect2Status::NeedsRngReceipts)));
                        }
                    }
                }
                if(scene_e0) {
                    if(!scene_e0->resident_in(session.active_area().ebd)||!session.source_event_phase5_resources().resident_in(session.active_area().ebd)){scene_e0.reset();release_scene_materials();}
                    else {
                        const auto prop_rng_before=g_actor_rng.native_global_ordinal();
                        const auto pass=session.service_diagnostic_scene_e0_updates(*scene_e0,g_actor_rng.admitted()&&!g_source_scene_rng_replay?&g_actor_rng:nullptr);
                        // 0x8011381C rewrites the shared Near mesh's quad UVs in place.
                        for(const auto& r:pass.slots)if(r.committed&&r.uv_write)
                            if(auto* mesh=scene_e0->find_mutable(r.uv_write->resource_token,r.uv_write->variant,l3::SceneE0MeshTier::Near))
                                for(size_t q=0;q<2&&q<mesh->part.quads.size();++q)
                                    mesh->part.quads[1-q].uv=r.uv_write->quad1_quad0[q];
                        if(g_actor_rng.native_global_ordinal()!=prop_rng_before&&session.frame_counter()%60u==0u)
                            hardware_test_trace("# source_prop_rng_candidate,frame=%lu,ordinal_before=%llu,ordinal_after=%llu,scope=SHARED_OPENBIOS_CANDIDATE,retail_chronology=false",
                                (unsigned long)session.frame_counter(),(unsigned long long)prop_rng_before,
                                (unsigned long long)g_actor_rng.native_global_ordinal());
                        if(session.frame_counter()%60u==0u){
                            for(const size_t slot:{size_t(0),size_t(2),size_t(14)}){
                                const auto& prop=session.source_event_phase5_context().pool_e0.slots[slot];
                                const auto half=[&](size_t offset){const uint16_t raw=uint16_t(prop.raw[offset])|(uint16_t(prop.raw[offset+1])<<8);
                                    return raw<32768u?int(raw):int(raw)-65536;};
                                const auto& result=pass.slots[slot];
                                hardware_test_trace("# source_prop,frame=%lu,slot=%u,status=%u,committed=%u,handler=%08lx,state=%u,substate=%u,xyz=%d/%d/%d,position_known=%u%u%u%u%u%u",
                                    (unsigned long)session.frame_counter(),unsigned(slot),unsigned(result.status),unsigned(result.committed),
                                    (unsigned long)result.source_function,unsigned(prop.raw[9]),unsigned(prop.raw[10]),half(56),half(58),half(60),
                                    unsigned(prop.known[56]),unsigned(prop.known[57]),unsigned(prop.known[58]),unsigned(prop.known[59]),unsigned(prop.known[60]),unsigned(prop.known[61]));
                            }
                        }
                        if(session.frame_counter()%60u==0u)for(size_t slot=0;slot<pass.slots.size();++slot){
                            const auto& r=pass.slots[slot];
                            if(r.status==l3::SceneE0Status::NotScheduled||r.committed)continue;
                            hardware_test_trace("# source_scene_E0_hold,frame=%lu,slot=%lu,status=%u,function=%08lx,missing=%d",
                                (unsigned long)session.frame_counter(),(unsigned long)slot,unsigned(r.status),(unsigned long)r.source_function,
                                r.missing_offset?int(*r.missing_offset):-1);
                        }
                        if(pass.initialized_count||session.frame_counter()%60u==0u)
                            hardware_test_trace("# source_scene_E0_update,frame=%lu,status=%u,initialized=%lu,updated=%lu,held=%lu,chronology=CANDIDATE,later_behavior=SOURCE_BACKED_PARTIAL",
                                (unsigned long)session.frame_counter(),unsigned(pass.status),
                                (unsigned long)pass.initialized_count,(unsigned long)pass.updated_count,(unsigned long)pass.held_count);
                    }
                }
                if(g_palette_c0){const auto pass=session.service_source_palette_c0(g_palette_buffer,*g_palette_c0);
                    if(session.frame_counter()%60u==0u)
                        hardware_test_trace("# source_palette_c0,frame=%lu,updated=%u,released=%u,held=%u,source=80017478",
                            (unsigned long)session.frame_counter(),unsigned(pass.updated),unsigned(pass.released),unsigned(pass.held));}
                if(g_source_event_boot){const auto pass=session.service_diagnostic_scene_effects();
                    if(pass.updated||pass.released||session.frame_counter()%60u==0u)
                        hardware_test_trace("# source_scene_effect80_update,frame=%lu,status=%u,committed=%u,updated=%u,released=%u,chronology=CANDIDATE",
                            (unsigned long)session.frame_counter(),unsigned(pass.status),unsigned(pass.committed),
                            unsigned(pass.updated),unsigned(pass.released));}
                };
                // Original family sweeps precede the event constructor. In
                // recorded replay mode no actor update is run on its constructor
                // tick; the first one sees the following counter after the tail.
                if((g_source_loop_replay||g_source_scene_rng_replay)&&session.source_recorded_scene_admitted()&&
                   session.source_main_loop_recorded_phase_gate().status==l3::SourceMainLoopPhaseStatus::ReadyForUpdate)
                    service_scene_actors();
                if(!g_source_loop_replay&&!g_source_scene_rng_replay)service_scene_actors();
                const auto old_event_status=session.source_event_result().status;
                const auto old_event_phase=session.source_event_work()?session.source_event_work()->phase04():0;
                const auto old_event_id=session.source_event_work()?session.source_event_work()->event01():0;
                const auto old_command_status=session.source_event_command_result().status;
                const auto old_command_phase=session.source_event_command_queue().phase_800989c4;
                // Y is only the native frontend edge. The original animation
                // callback which later asserts player+174 bits10/20 remains
                // untraced, so this admission is CANDIDATE and is logged below.
                // Buster firing chain (source_player_fire). 0x8003C4EC runs the
                // lane 0x80042F78 (0x8003CA00) before the action handler, whose
                // 0x80040B68 call is made after the session's action update
                // here (CANDIDATE frame placement); 0x8003C418 then steps the
                // overlay track. The native Y button stands in for the Square
                // mask at +0x13A (frontend mapping).
                auto& fire_work=session.source_fire_player_work();
                const uint16_t fire_pad=(in.fire_held||in.fire_pressed)?
                    uint16_t(fire_work.bytes[0x13a]|(fire_work.bytes[0x13b]<<8)):uint16_t(0);
                const int16_t fire_counter=source_buster_player.lanes[1].counter_4fa.value_or(0);
                if(g_source_actor_proxy){
                    // Loadout +0x170/+0x171 (0x8001F3C8 copies them on every area entry).
                    fire_work.bytes[0x170]=uint8_t(source_buster_player.lanes[0].selection_170_or_171);
                    fire_work.bytes[0x171]=uint8_t(source_buster_player.lanes[1].selection_170_or_171);
                    if((fire_work.bytes[0x174]&0xc0u)==0x80u)
                        (void)l3::source_buster_lane_80042f78(fire_work,fire_overlay,fire_banks,fire_pad,
                            fire_counter,source_buster_profile);
                    // 0x8005C8A4 refills the Buster counter (CANDIDATE: once per frame).
                    if(source_buster_player.lanes[1].counter_4fa){
                        int16_t counter=*source_buster_player.lanes[1].counter_4fa;
                        static uint8_t refill_timer_0f=0;
                        if(l3::source_buster_refill_8005c8a4(fire_work,counter,refill_timer_0f,source_buster_profile))
                            source_buster_player.lanes[1].counter_4fa=counter;
                    }
                }
                bool source_buster_fire_pressed=false;
                {
                    // E0/06 type 6 reads live class-0x20 +14/+18.
                    std::vector<std::array<int16_t,2>> live;
                    g_autoplay_enemies.clear();
                    bool boss_slam=false;
                    // Every live class-0x20 work counts: subtype 3 keeps +14/+18 in its
                    // behaviour state, 0x19 and 0x1F in source_origin.
                    for(const auto& actor:actors.actors){
                        // Autoplay only: the Area 3 boss is a fight target too.
                        if(g_autoplay.active&&actor.source_area3_boss&&!actor.source_released&&!actor.source_hidden){
                            g_autoplay_enemies.push_back({{int(actor.source_origin[0]),int(actor.source_origin[2])}});
                            const auto& b=*actor.source_area3_boss;
                            if(b.health_6e>0&&b.substate_09==6&&b.phase_0a<=3){boss_slam=true;g_autoplay_boss_x=int(actor.source_origin[0]);}
                            static int last_boss_hp=-1;
                            if(b.health_6e!=last_boss_hp){last_boss_hp=b.health_6e;
                                hardware_test_trace("# boss_hp,frame=%lu,hp=%d,evidence=FRONTEND_DIAGNOSTIC",(unsigned long)session.frame_counter(),int(b.health_6e));}
                        }
                        if(actor.source_released||actor.source_class!=0x20)continue;
                        std::array<int16_t,2> xz{};
                        if(actor.source_behavior)xz={{actor.source_behavior->raw_14[0],actor.source_behavior->raw_14[2]}};
                        else if(actor.source_reaverbot19||actor.source_popout)xz={{actor.source_origin[0],actor.source_origin[2]}};
                        else continue;
                        live.push_back(xz);
                        if(g_autoplay.active&&!actor.source_hidden&&actor.subtype!=0x35)
                            g_autoplay_enemies.push_back({{int(xz[0]),int(xz[1])}});
                    }
                    // Autoplay only: S10's live tanks are fight targets too (their pool works, not class-0x20 actors).
                    if(g_autoplay.active&&session.stage()==5){
                        const auto& tanks=session.st05_tanks();const auto& objs=session.st03_objects();
                        // Only the key holder's tank while a rider holds the key (killing it drops the key)
                        // and it is within 4000; otherwise every tank (the holder drives off out of range).
                        auto holder=session.st05_key_holder_slot();
                        if(holder&&objs[*holder].w.live){
                            const long dx=objs[*holder].w.raw_14[0]-int(session.player_position().x),dz=objs[*holder].w.raw_14[2]-int(session.player_position().z);
                            if(dx*dx+dz*dz>4000L*4000L)holder.reset();
                        }
                        for(size_t q=0;q<tanks.size();++q)if(tanks[q]&&tanks[q]->state_08!=0xFF&&objs[q].w.live&&(!holder||*holder==q))
                            g_autoplay_enemies.push_back({{int(objs[q].w.raw_14[0]),int(objs[q].w.raw_14[2])}});
                    }
                    // Autoplay only: S11's mech is a fight target too.
                    if(g_autoplay.active&&session.st05_mech()&&session.st05_mech()->life_6e>0)
                        g_autoplay_enemies.push_back({{int(session.st05_mech()->pos_14[0]),int(session.st05_mech()->pos_14[2])}});
                    g_autoplay_boss_slam=boss_slam;
                    session.set_tutorial_class20_positions(std::move(live));
                }
                const bool dialogue_was_active=session.dialogue().active;
                // The bank wrote last frame's hits on the player into +0x188.
                if(g_player_proxy_target.packet_00){
                    session.deliver_player_hit_target(g_player_proxy_target.packet_00,g_player_proxy_target.flags_04,
                        g_player_proxy_target.point_08,g_player_proxy_target.word_0e);
                    hardware_test_trace("# player_hit,frame=%lu,packet=%08lx,hp=%u,action=%u",(unsigned long)session.frame_counter(),
                        (unsigned long)g_player_proxy_target.packet_00,unsigned(session.hp()),unsigned(session.compat_player().bytes[9]));
                    g_player_proxy_target.packet_00=0;
                }
                if(g_padlog<0){FILE* f=std::fopen("sdmc:/3ds/Legends3DS/diagnostic_padlog.txt","r");g_padlog=f?1:0;if(f)std::fclose(f);}
                if(g_padlog==1&&!g_game_over_freeze){
                    const auto& pl=session.compat_player();
                    // Key: pad edges plus action/phase (+9/+0xA), so every
                    // action change is logged too.
                    const uint64_t key=(uint64_t(in.held_psx_mask)<<32)|(uint64_t(in.pressed_psx_mask)<<16)|
                                       (uint64_t(pl.bytes[9])<<8)|pl.bytes[0x0A];
                    if(key!=g_padlog_last||session.frame_counter()%30u==0u){
                        g_padlog_last=key;const auto& cam=session.source_gameplay_camera();
                        hardware_test_trace("# pad,frame=%lu,held=%04x,pressed=%04x,stage=%u,area=%u,pos=%d:%d:%d,heading=%u,hp=%u,state=%u/%u,phase=%u,look=%u,cam_yaw=%ld,cam_dist=%ld,pitch108=%d",
                            (unsigned long)session.frame_counter(),unsigned(in.held_psx_mask),unsigned(in.pressed_psx_mask),
                            unsigned(session.stage()),unsigned(g_current_area),int(session.player_position().x),int(session.player_position().y),
                            int(session.player_position().z),unsigned(uint16_t(pl.bytes[0x56]|(pl.bytes[0x57]<<8))),unsigned(session.hp()),
                            unsigned(pl.bytes[8]),unsigned(pl.bytes[9]),unsigned(pl.bytes[0x0A]),unsigned(cam.look_mode_800a3960),
                            long(cam.yaw_800a3968),long(cam.distance_800a3964),int(int16_t(pl.bytes[0x108]|(pl.bytes[0x109]<<8))));
                    }
                }
                if(session.stage()==9){   // the trapped man's class-20 pool scan (0x801080B8)
                    std::vector<std::array<int16_t,2>> enemies;
                    for(const auto& a:actors.actors)if(a.source_class==0x20&&a.subtype!=0x13&&!a.source_released)
                        enemies.push_back({{a.source_origin[0],a.source_origin[2]}});
                    session.set_field_enemies(std::move(enemies));
                }
                if(g_autoplay.active&&g_autoplay_armor)session.set_diagnostic_armor_16c(g_autoplay_armor);
                if(!g_game_over_freeze)session.tick(in,g_actor_rng.admitted()&&!g_source_scene_rng_replay?&g_actor_rng:nullptr);
                // S10 trace: tank states / life, the key and the player's life on every change.
                if(session.stage()==5&&session.map_area_index()==1){
                    static std::string s10_was;char buf[200];size_t at=0;
                    const auto& tanks=session.st05_tanks();
                    for(size_t q=0;q<tanks.size()&&at<150;++q)if(tanks[q])
                        at+=size_t(std::snprintf(buf+at,sizeof(buf)-at,"%zu:%u:%u:%u:%d;",q,unsigned(tanks[q]->index_03),unsigned(tanks[q]->state_08),unsigned(tanks[q]->behaviour_09),int(tanks[q]->life_6e)));
                    if(at){
                        const auto holder=session.st05_key_holder_slot();
                        std::snprintf(buf+at,sizeof(buf)-at,",key=%u,holder=%d,hp=%u",unsigned(session.st05_key_behaviour()),holder?int(*holder):-1,unsigned(session.hp()));
                        if(s10_was!=buf){s10_was=buf;hardware_test_trace("# st05_s10,frame=%lu,tanks=%s",(unsigned long)session.frame_counter(),buf);}
                    }
                }
                // S11 trace: the mech's state on every behaviour / sub change and every 60 frames.
                if(session.stage()==5){
                    static uint32_t mech_key=0xFFFFFFFFu;
                    if(const auto& mo=session.st05_mech()){
                        const auto& m=*mo;
                        const uint32_t key=(uint32_t(m.state_08)<<24)|(uint32_t(m.behaviour_09)<<16)|(uint32_t(m.sub_0a)<<8)|m.anim_ac;
                        static unsigned hp_was=0xFFFFu;const bool hp_changed=session.hp()!=hp_was;hp_was=session.hp();
                        if(key!=mech_key||hp_changed||session.frame_counter()%60==0)
                            hardware_test_trace("# st05_mech,frame=%lu,state=%u,behaviour=%u,sub=%u,anim=%u,pos=%d/%d/%d,heading=%u,life=%d,flags=%03x,zone=%u,target=%u,player_zone=%u,slot=%d,model=%u,life_hits=%d,shots=%lu,player_hp=%u",
                                (unsigned long)session.frame_counter(),unsigned(m.state_08),unsigned(m.behaviour_09),unsigned(m.sub_0a),unsigned(m.anim_ac),
                                int(m.pos_14[0]),int(m.pos_14[1]),int(m.pos_14[2]),unsigned(m.heading&0xFFFu),int(m.life_6e),unsigned(m.flags_440),
                                unsigned(m.mech_zone),unsigned(m.target_zone_52e),unsigned(m.player_zone),session.st05_mech_slot()?int(*session.st05_mech_slot()):-1,
                                unsigned(session.st05_mech_has_model()),int(4096-m.life_6e),(unsigned long)session.st05_mech_shot_count(),unsigned(session.hp()));
                        mech_key=key;
                    } else if(mech_key!=0xFFFFFFFFu){hardware_test_trace("# st05_mech_gone,frame=%lu",(unsigned long)session.frame_counter());mech_key=0xFFFFFFFFu;}
                }
                for(const auto& e:session.take_st05_mech_shot_ends())
                    hardware_test_trace("# st05_mech_shot_end,frame=%lu,type=%u,min_dist=%ld,ticks=%u,hit=%u,end=%d/%d/%d,player=%ld/%ld/%ld,admitted=%u,gate=%06lx",
                        (unsigned long)session.frame_counter(),unsigned(e.type),(long)e.min_dist,unsigned(e.ticks),unsigned(e.hit),
                        int(e.end[0]),int(e.end[1]),int(e.end[2]),(long)session.player_position().x,(long)session.player_position().y,
                        (long)session.player_position().z,unsigned(session.player_hit_proxy_admitted()),(unsigned long)session.player_hit_gate_bits());
                // S11: event 6's end reloads area 1 as ST05_01C (the mech's EBD and textures), before the
                // next object update allocates the mech (CANDIDATE: the loader runs mid-stage here).
                if(!g_game_over_freeze&&session.stage()==5&&session.map_area_index()==1&&g_area_variant[1]!='c'&&
                   session.st05_area1_variant_c()&&apply_area_variant(session,1,'c'))
                    rebuild_current_terrain(map,render,&terrain_materials,&player_materials,g_current_area);
                if(!g_game_over_freeze&&session.stage()==9){
                    {   // The 0x800411DC gates (talk): +0x174 & 0xC0, +0x177, held & action, +0x74.
                        const auto& pb=session.compat_player().bytes;
                        const uint32_t gates=(uint32_t(pb[0x174])<<24)|(uint32_t(pb[0x177])<<16)|(uint32_t(pb[0x74])<<8)|
                            (((uint32_t(pb[0x11C]|(pb[0x11D]<<8))&uint32_t(pb[0x136]|(pb[0x137]<<8)))!=0u)?1u:0u);
                        const uint32_t extra=(uint32_t(pb[8])<<1)^(uint32_t(pb[9])<<4)^(uint32_t(pb[0xBD])<<9)^
                            (uint32_t(session.camera().owner)<<20)^(session.dialogue().active?0x40000000u:0u)^(uint32_t(in.held_psx_mask)<<3);
                        const uint32_t key=gates^extra;
                        static uint32_t key_was=0xFFFFFFFFu;
                        if(key!=key_was)hardware_test_trace("# st09_action_gates,frame=%lu,b174=%02x,b177=%02x,b74=%02x,held=%04x,action=%04x,npc=%d,state=%u/%u,bd=%02x,camera_owner=%u,dialogue=%u,pad_in=%04x",
                            (unsigned long)session.frame_counter(),unsigned(pb[0x174]),unsigned(pb[0x177]),unsigned(pb[0x74]),
                            unsigned(pb[0x11C]|(pb[0x11D]<<8)),unsigned(pb[0x136]|(pb[0x137]<<8)),
                            session.player_check_npc()?int(*session.player_check_npc()):-1,unsigned(pb[8]),unsigned(pb[9]),unsigned(pb[0xBD]),
                            unsigned(session.camera().owner),unsigned(session.dialogue().active),unsigned(in.held_psx_mask));
                        key_was=key;
                    }
                    for(size_t i=0;i<session.st09_trapped().size();++i){
                        if(!session.st09_trapped()[i])continue;
                        const auto& t=session.st09_trapped_ticks()[i];const auto& m=*session.st09_trapped()[i];
                        static uint8_t last_action=0xFF;
                        if(t.message||t.flag_set||t.request||m.action_09!=last_action)
                            hardware_test_trace("# st09_trapped_man,frame=%lu,slot=%lu,enemies_in_box=%u,flags_348=%04x,timer=%d,message=%d,flag=%d,action=%u,callback=801080B8,behavior=SOURCE_BACKED_PARTIAL",
                                (unsigned long)session.frame_counter(),(unsigned long)i,unsigned(t.enemies_in_box),unsigned(m.flags_348),int(m.timer_34c),
                                t.message?int(*t.message):-1,t.flag_set?int(*t.flag_set):-1,unsigned(m.action_09));
                        last_action=m.action_09;
                    }
                }
                if(!g_game_over_freeze&&session.stage()==3){
                    // The police car's dust (0x80110ACC): effect 1/0x83/1 with the point at +0x1C; the
                    // loop stops at the first full pool, like the original's null check.
                    uint32_t dust=0;
                    for(const auto& t:session.st03_object_ticks())
                        for(uint8_t i=0;i<t.dust_count;++i){
                            const std::array<int16_t,4> lanes{{t.dust_points[i][0],t.dust_points[i][1],t.dust_points[i][2],0}};
                            if(!g_children.spawn_effect_80031618(1,0x83,1,0x1C,lanes,3))break;
                            ++dust;
                        }
                    if(dust&&session.frame_counter()%120u==0u)hardware_test_trace("# st03_car_dust,frame=%lu,effects=%lu",(unsigned long)session.frame_counter(),(unsigned long)dust);
                }
                if(session.consume_game_over_request()&&!g_game_over.active){
                    g_game_over={};g_game_over.active=true;
                    hardware_test_trace("# game_over,frame=%lu,sub=0,trigger=player_state2",(unsigned long)session.frame_counter());
                }
                {
                    // ST00 post-win events 3/2. Their XA voice streams (0x20000001/2)
                    // are not cooked yet: the CD request is acknowledged so
                    // 0x8001D878 passes, and the stream is reported missing.
                    if(const auto cd=session.pending_source_post_win_cd()){
                        session.acknowledge_source_post_win_cd(*cd);
                        hardware_test_trace("# source_post_win_cd,frame=%lu,request=%08lx,xa=not_installed",
                            (unsigned long)session.frame_counter(),(unsigned long)*cd);
                    }
                    static uint8_t last_event=0,last_phase=0xff;static size_t last_record=SIZE_MAX;
                    const auto& pw=session.source_post_win_event();const auto& ps=session.source_post_win_step();
                    if(pw.active&&(pw.event!=last_event||pw.phase!=last_phase||pw.record!=last_record||ps.fade_type||
                        ps.constructed||session.frame_counter()%120u==0u))
                        hardware_test_trace("# source_post_win,frame=%lu,event=%u,phase=%u,record=%lu,c10=%lu,e8=%u,e9=%u,callback=%08lx,fade=%u,constructed=%u,spawns=%u,camera_pc=%lu,ticks=%lu",
                            (unsigned long)session.frame_counter(),unsigned(pw.event),unsigned(pw.phase),(unsigned long)pw.record,
                            (unsigned long)pw.counters.c10,unsigned(pw.counters.e8),unsigned(pw.counters.e9),(unsigned long)ps.callback,
                            unsigned(ps.fade_type),unsigned(ps.constructed),unsigned(ps.spawn_count),(unsigned long)pw.camera.pc,(unsigned long)pw.ticks);
                    if(ps.handoff)
                        hardware_test_trace("# source_post_win_handoff,frame=%lu,event=%u,stage=%u,area=%u,cleared_flag=%03x,ported_load=%u",
                            (unsigned long)session.frame_counter(),unsigned(pw.event),unsigned(ps.handoff->stage),unsigned(ps.handoff->area),
                            unsigned(ps.handoff->cleared_flag),unsigned(ps.handoff->stage==0));
                    // Event 3's constructor 0x80101F7C stores 2 to 0x800C3588: class-40
                    // slot 0's state byte, the boss's release state 0x80107F00.
                    if(ps.constructed&&pw.event==3)
                        for(auto& actor:actors.actors)if(actor.source_area3_boss&&!actor.source_released){
                            actor.source_area3_boss->state_08=2;
                            hardware_test_trace("# source_area3_boss_release,frame=%lu,writer=80101F7C",(unsigned long)session.frame_counter());
                        }
                    if(pw.active){last_event=pw.event;last_phase=pw.phase;last_record=pw.record;}
                    else {last_phase=0xff;last_record=SIZE_MAX;}
                }
                if(g_source_actor_proxy){
                    const uint8_t shot_before=fire_work.bytes[0x174]&0x30u;
                    if(const auto context=l3::source_fire_context_for_action(fire_work.bytes[0x09]))
                        (void)l3::source_fire_input_80040b68(fire_work,*context,fire_pad,fire_counter,source_buster_profile);
                    const bool overlay_ok=l3::source_overlay_update_8003c418(fire_work,fire_overlay,fire_banks);
                    // 0x80034EB8 reads +174 bit 0x20 raised by the lane this frame.
                    source_buster_fire_pressed=(shot_before&0x20u)!=0;
                    if(source_buster_fire_pressed||((fire_work.bytes[0x174]&0xc0u)&&session.frame_counter()%30u==0u))
                        hardware_test_trace("# source_buster_fire,frame=%lu,174=%02x,178=%u,104=%02x,100=%u,106=%u,overlay=%u,shot=%u,owner=80040B68+80042F78+800323FC",
                            (unsigned long)session.frame_counter(),unsigned(fire_work.bytes[0x174]),unsigned(fire_work.bytes[0x178]),
                            unsigned(fire_work.bytes[0x104]),unsigned(fire_work.bytes[0x100]),unsigned(fire_work.bytes[0x106]),
                            unsigned(overlay_ok),unsigned(source_buster_fire_pressed));
                }
                // The Area 3 boss is normal gameplay content, not a diagnostic
                // actor-state gate: run its callback 0x801076E8 every resident
                // fixed update (rand() at RA 0x80107774, detection +0x504,
                // proxy radius 0xD0). Player/camera ownership only gates the
                // event position above.
                for(auto& actor:actors.actors)if(!g_game_over_freeze&&actor.source_area3_boss&&!actor.source_released){
                    const auto& st=*actor.source_area3_boss;
                    const auto pp=session.player_position();
                    const auto target=l3::sample_imported_actor_target(actor,pp.x,pp.z,
                        actor_angle_steps?&*actor_angle_steps:nullptr);
                    std::optional<uint16_t> sample;
                    l3::SourceRngUpdateTransaction boss_rng;bool boss_rng_begun=false;
                    if(g_actor_rng.admitted()&&l3::begin_source_rng_update(g_actor_rng,boss_rng,
                        {session.frame_counter(),g_actor_update_ordinal,l3::SourceRngUpdatePhase::Class03Callbacks})==l3::SourceRngStatus::Ready){
                        boss_rng_begun=true;
                        const auto staged=l3::stage_source_rng_class03(boss_rng,{l3::kSourceClass40BossRngCallerRa,
                            l3::kSourceClass40BossWork,l3::kSourceClass40BossRngSlot,st.state_08,st.substate_09,st.phase_0a});
                        if(staged.status==l3::SourceRngStatus::Ready)sample=staged.sample32a;
                    }
                    const auto detection_before=actor.source_detection40;
                    std::optional<bool> detected;int detection_status=-1,detector_status=-1;
                    if(st.state_08==1&&target&&actor_metadata.detection&&actor.source_record40&&
                       pp.x>=INT16_MIN&&pp.x<=INT16_MAX&&pp.y>=INT16_MIN&&pp.y<=INT16_MAX&&pp.z>=INT16_MIN&&pp.z<=INT16_MAX){
                        l3::ActorDetectionPreparationInputs prepare;
                        prepare.source.distance_work80=target->source_work_80;
                        prepare.source.actor_raw={st.raw_14[0],st.raw_14[1],st.raw_14[2]};
                        prepare.source.player_raw={static_cast<int16_t>(pp.x),static_cast<int16_t>(pp.y),static_cast<int16_t>(pp.z)};
                        prepare.source.heading56=st.heading_56;
                        prepare.source.reference=&refs;
                        prepare.source.profile=(*actor_metadata.detection)[actor.source_detection40.profile_352];
                        prepare.source.global_800bbd96=session.actor_detection_globals().halfword_800bbd96;
                        prepare.source.scratch_1f800075=session.active_area().source_render_scratch_75;
                        prepare.map=&session.active_map();prepare.area_index=session.map_area_index();
                        prepare.normalization_lookup=actor_metadata.normalization?&*actor_metadata.normalization:nullptr;
                        prepare.segment_bounds=actor_metadata.bounds;
                        const auto prepared=l3::prepare_actor_detection_800364b0(actor.source_detection40,prepare);
                        detection_status=int(prepared.status);detector_status=int(prepared.detector.status);
                        if(prepared.status==l3::ActorDetectionPreparationStatus::Ready){
                            detected=prepared.detector.detected;actor.source_detection40=prepared.next;
                        }
                    }
                    l3::Class20_03MotionWorld world;
                    world.map=&session.active_map();world.area_index=session.map_area_index();
                    world.references=&refs;world.bounds={-192,192,-192,192,-300,0};world.object_class=0x40; // +0x78 = 0x8011C0A4
                    l3::Class40_02Inputs in;
                    in.world=&world;in.random_sample=sample;
                    if(target)in.work_80=target->source_work_80;
                    const auto& pw=session.compat_player().bytes;
                    const auto rd16=[&](size_t at){return int16_t(uint16_t(pw[at])|(uint16_t(pw[at+1])<<8));};
                    const auto rd32=[&](size_t at){return int32_t(uint32_t(pw[at])|(uint32_t(pw[at+1])<<8)|(uint32_t(pw[at+2])<<16)|(uint32_t(pw[at+3])<<24));};
                    in.player_raw={rd16(0x14),rd16(0x16),rd16(0x18)};
                    in.player_fixed={rd32(0x1c),rd32(0x20),rd32(0x24)};
                    in.player_heading=uint16_t(rd16(0x56))&0xfffu;
                    in.angle_steps=actor_angle_steps?&*actor_angle_steps:nullptr;
                    in.detected_8003648c=detected;
                    in.stage_800c1b60=0;                                   // ST00
                    // The port has no player damage yet, so 0x800B521E is never
                    // negative here (0x80042208 always admits the defeat).
                    in.player_hp_800b521e=int16_t(session.hp());
                    in.arms_allocated=true;                               // class-60 pool has free slots in Area 3
                    in.sound_consumer_ready=true;
                    const uint8_t substate_before=st.substate_09;
                    const int16_t hp_before=st.health_6e;
                    // The proxy is registered after the frame's queue reset below.
                    const auto tick=l3::tick_source_area3_boss_801076e8(actor,in,refs,nullptr,0xffu);
                    if(tick.committed&&sample)(void)l3::commit_source_rng_update(g_actor_rng,boss_rng);
                    else if(boss_rng_begun)l3::rollback_source_rng_update(boss_rng);
                    if(!tick.committed){actor.source_detection40=detection_before;}
                    else {
                        const auto& now=*actor.source_area3_boss;
                        const std::array<uint32_t,2> at{{uint32_t(uint16_t(now.raw_14[0]))|(uint32_t(uint16_t(now.raw_14[1]))<<16),
                                                         uint32_t(uint16_t(now.raw_14[2]))|(uint32_t(uint16_t(now.raw_14[3]))<<16)}};
                        for(uint8_t i=0;i<tick.result.sound_count;++i)
                            (void)l3::enqueue_source_audio_8001a050(session.source_audio_queue(),tick.result.sounds[i],at);
                        for(uint8_t i=0;i<tick.result.shockwave_count;++i)
                            (void)g_children.spawn_effect_80031618(5,0x80,0x42,0x38,tick.result.shockwaves[i].point_38,4);
                        if(tick.result.camera_shake_800398f8){
                            const auto& eye=session.source_gameplay_camera().eye_800a39f0;
                            const int64_t dx=int64_t(int16_t(eye[0]))-now.raw_14[0],dy=int64_t(int16_t(eye[1]))-now.raw_14[1],
                                          dz=int64_t(int16_t(eye[2]))-now.raw_14[2];
                            const auto d=uint32_t(std::sqrt(double(dx*dx+dy*dy+dz*dz)));   // 0x8007A578
                            if(const auto shake=l3::source_camera_shake_800398f8(0x1e,2000,5000,d))session.set_camera_shake_800a395f(*shake);
                        }
                        if(tick.result.set_flag_606)session.set_story_flag(0x606,true);
                        if(tick.result.player_lock_800b55f9)session.set_player_lock_800b55f9();
                    }
                    if(tick.committed&&(substate_before!=actor.source_area3_boss->substate_09||hp_before!=actor.source_area3_boss->health_6e||
                        tick.result.set_flag_606||tick.result.released||session.frame_counter()%120u==0u))
                        hardware_test_trace("# source_area3_boss,frame=%lu,state=%u,substate=%u,phase=%u,hp=%d,flags=%04x,detected=%d,proxy=%u,shock=%u,flag606=%u,released=%u,pos=%d:%d:%d,pose=%u,behavior=SOURCE_BACKED_PARTIAL",
                            (unsigned long)session.frame_counter(),unsigned(actor.source_area3_boss->state_08),
                            unsigned(actor.source_area3_boss->substate_09),unsigned(actor.source_area3_boss->phase_0a),
                            int(actor.source_area3_boss->health_6e),unsigned(actor.source_area3_boss->flags_4e0),
                            detected?int(*detected):-1,unsigned(actor.source_boss40_pending_proxy.has_value()),unsigned(tick.result.shockwave_count),
                            unsigned(tick.result.set_flag_606),unsigned(tick.result.released),
                            int(actor.source_origin[0]),int(actor.source_origin[1]),int(actor.source_origin[2]),
                            actor.pose?unsigned(actor.pose->request):255u);
                    else if(!tick.committed&&session.frame_counter()%120u==0u)
                        hardware_test_trace("# source_area3_boss_hold,frame=%lu,status=%u,target=%u,record=%u,prepare=%d,detector=%d",
                            (unsigned long)session.frame_counter(),unsigned(actor.last_boss40_status),unsigned(bool(target)),
                            unsigned(bool(actor.source_record40)),detection_status,detector_status);
                }
                // WCA collision evidence: the first few wall contacts per area dump
                // the live candidate cells (packed, IDX, raw6, descriptor, contact
                // list and its group count) so they can be compared with the
                // cooked map.
                {
                    static size_t wall_area=SIZE_MAX;static unsigned wall_dumps=0;
                    if(wall_area!=session.map_area_index()){wall_area=session.map_area_index();wall_dumps=0;}
                    const auto& pc=session.player_contact();
                    if(pc.wall_contact&&wall_dumps<4){
                        ++wall_dumps;
                        const auto pos=session.player_position();
                        for(int dz2=-1;dz2<=1;dz2+=2)for(int dx2=-1;dx2<=1;dx2+=2){
                            const auto cell=l3::runtime_map_find_cell(session.active_map(),session.map_area_index(),pos.x+dx2*256,pos.z+dz2*256);
                            if(!cell)continue;
                            const auto* idx=l3::runtime_map_cell_idx(session.active_map(),*cell);
                            const auto* list=l3::runtime_map_cell_contact_list(session.active_map(),*cell);
                            const auto li=l3::runtime_map_cell_contact_list_index(session.active_map(),*cell);
                            hardware_test_trace("# wall_cell,frame=%lu,pos=%d:%d:%d,cell=%lu,grid=%u:%u,packed=%d,idx_y=%d,raw6=%d,desc=%d,list=%d,groups=%lu,result=%ld",
                                (unsigned long)session.frame_counter(),int(pos.x),int(pos.y),int(pos.z),(unsigned long)cell->cell_index,
                                unsigned(cell->grid_x),unsigned(cell->grid_z),int(cell->packed_cell),idx?int(idx->y):-99999,idx?int(idx->raw6):-1,
                                idx?int(idx->descriptor_index):-1,li?int(*li):-1,list?(unsigned long)list->group_count:0ul,long(pc.result));
                        }
                    }
                }
                // Every change of the story flags 0x000..0x9FF (tutorial and
                // M3, e.g. 0x03/0x0A/0x384), with where Mega Man stood;
                // tools/compare_recomp_3ds.py diffs these against the oracle.
                {
                    static std::array<uint8_t,0xA00> seen{};static bool seeded=false;
                    const auto pos=session.player_position();
                    for(uint16_t i=0;i<0xA00;++i){
                        const uint8_t now=session.story_flag(i)?1:0;
                        if(seeded&&now!=seen[i])
                            hardware_test_trace("# story_flag,frame=%lu,flag=0x%03x,value=%u,area=%u,pos=%d:%d:%d,dialogue=%u",
                                (unsigned long)session.frame_counter(),unsigned(i),unsigned(now),unsigned(g_current_area),
                                int(pos.x),int(pos.y),int(pos.z),unsigned(session.dialogue().active));
                        seen[i]=now;
                    }
                    seeded=true;
                }
                if(session.tutorial_triggers_active()&&(session.dialogue().active!=dialogue_was_active||
                   session.frame_counter()%60u==0u))
                    hardware_test_trace("# source_tutorial,frame=%lu,status=%u,cell=%d:%d,dialogue=%u,block=%u,choice=%u,pause=%lu,bd=%02x,flag1552=%u,flag1570=%u,unsupported=%d,wait=%u%u%u%u%u",
                        (unsigned long)session.frame_counter(),unsigned(session.tutorial_trigger_tick().status),
                        int(session.tutorial_triggers().cell_x()),int(session.tutorial_triggers().cell_z()),
                        unsigned(session.dialogue().active),unsigned(session.dialogue().ref.block),unsigned(session.dialogue().choice),
                        (unsigned long)session.tutorial_pause_mode(),unsigned(session.compat_player().bytes[0xBD]),
                        unsigned(session.story_flag(0x610)),unsigned(session.story_flag(0x622)),
                        session.tutorial_trigger_tick().unsupported_type?int(*session.tutorial_trigger_tick().unsupported_type):-1,
                        unsigned(session.dialogue().waiting_for_audio),unsigned(session.dialogue().waiting_for_advance),
                        unsigned(session.dialogue().waiting_for_script),unsigned(session.dialogue().waiting_for_choice),unsigned(session.dialogue().wait_frames!=0));
                // Message AUDIO: the original starts the XA clip and continues the
                // text once the drive reports playback (0x800548C4/0x8001D878).
                for(const auto& request:session.take_audio_requests()){
                    const bool started=voice.play(request.command_id);
                    hardware_test_trace("# source_voice,frame=%lu,request=%lx,started=%u,reason=%s",
                        (unsigned long)session.frame_counter(),(unsigned long)request.command_id,unsigned(started),voice.error());
                }
                // 0x80031618 calls of the E0 objects, in callback order.
                for(const auto& fx:session.take_e0_effect_requests()){
                    const uint32_t id=g_children.spawn_effect_80031618(fx.work00,fx.subtype02,fx.parameter03,
                        fx.lane_offset,fx.lanes,fx.lane_count);
                    hardware_test_trace("# effect_spawn,frame=%lu,source=%08lx,work0=%u,subtype=%02x,param=%02x,id=%08lx,pos=%d:%d:%d",
                        (unsigned long)session.frame_counter(),(unsigned long)fx.source,unsigned(fx.work00),unsigned(fx.subtype02),
                        unsigned(fx.parameter03),(unsigned long)id,int(fx.lanes[0]),int(fx.lanes[1]),int(fx.lanes[2]));
                }
                // 0x80047228(this, +0x38, record): the box's L3CB E0/05 row word00. The
                // box calls it inside its callback, before trigger 16 pauses objects.
                for(const auto& reward:session.take_e005_reward_requests()){
                    const auto* profile=actor_metadata.combat&&session.source_stats_selector()
                        ? l3::find_source_combat_profile(*actor_metadata.combat,*session.source_stats_selector(),0xE0,5,reward.record,0)
                        : nullptr;
                    const bool queued=profile&&profile->reward_word00&&g_children.enqueue_reward_80047228(reward.point,*profile->reward_word00);
                    hardware_test_trace("# e005_reward,frame=%lu,record=%u,word00=%08lx,queued=%u,flag620=%u",
                        (unsigned long)session.frame_counter(),unsigned(reward.record),
                        profile&&profile->reward_word00?(unsigned long)*profile->reward_word00:0ul,unsigned(queued),unsigned(session.story_flag(0x620)));
                }
                for(const auto clip:session.take_tutorial_voice_requests())
                    if(session.frame_counter()%30u==0u)hardware_test_trace("# source_tutorial_voice,frame=%lu,clip=%lu,playback=UNPORTED",
                        (unsigned long)session.frame_counter(),(unsigned long)clip);
                if(session.source_event_result().random_callback_consumed_count&&g_actor_rng.admitted()&&!g_source_scene_rng_replay)
                    hardware_test_trace("# source_event_rng_candidate,frame=%lu,calls=%u,ordinal_after=%llu,scope=SHARED_OPENBIOS_CANDIDATE,retail_chronology=false",
                        (unsigned long)session.frame_counter(),unsigned(session.source_event_result().random_callback_consumed_count),
                        (unsigned long long)g_actor_rng.native_global_ordinal());
                if (g_source_event_boot && head_uv_baseline) {
                    if (const auto generation = session.source_handoff_display_generation()) {
                        const auto receipt = l3::restore_source_event_head_uv_8002d004(
                            *head_uv_baseline, local_visuals, &session, *generation);
                        const bool admitted = receipt && session.bind_source_handoff_display_receipt(*receipt);
                        hardware_test_trace("# source_head_uv_handoff,frame=%lu,reset=%u,admitted=%u,records=%lu,generation=%llu,next_original_tick=true,scene_complete=false",
                            (unsigned long)session.frame_counter(),unsigned(receipt.has_value()),unsigned(admitted),
                            (unsigned long)head_uv_baseline->record_count(),(unsigned long long)*generation);
                    }
                }
                if(session.source_event_command_result().transport_receipts_consumed||
                   !session.source_event_command_result().pending_request)clear_applied_mix();
                // Snapshot the first held context before cleanup/tail drift.
                // A new tape generation rearms this diagnostic; no owners change.
                if(g_source_scene_rng_replay&&
                   session.source_scene_rng_replay_status()==l3::SourceEventRandomTapeStatus::ContextMismatch) {
                    const auto& tape=session.source_scene_rng_replay();
                    if(tape.generation()!=last_rng_mismatch_generation&&tape.cursor()<tape.profile().record_count) {
                        last_rng_mismatch_generation=tape.generation();
                        const auto& expected=tape.profile().records[tape.cursor()];
                        const auto& scene=session.source_event_phase5_context();
                        const auto scratch=session.source_event_phase6_context().scratch_half_1f800002;
                        hardware_test_trace("# source_scene_rng_first_mismatch,frame=%lu,generation=%llu,cursor=%lu,scratch_known=%u,scratch=%u,expected_scratch=%u,boundary=AFTER_EVENT_BEFORE_CLEANUP_AND_TAIL,stores=0,cursor_advanced=false",
                            (unsigned long)session.frame_counter(),(unsigned long long)tape.generation(),
                            (unsigned long)tape.cursor(),unsigned(scratch.has_value()),unsigned(scratch.value_or(0)),unsigned(expected.scratch_half));
                        uint32_t actor_token=0;unsigned actor_token_known=0;
                        if(const auto& work=session.source_event_work()) {
                            for(size_t i=0;i<4;++i) {
                                actor_token|=uint32_t(work->raw[36+i])<<(8*i);
                                if(work->known[36+i])actor_token_known|=1u<<i;
                            }
                        }
                        hardware_test_trace("# source_scene_rng_first_identity,frame=%lu,live=%08lx,live_known=%x,expected=%08lx",
                            (unsigned long)session.frame_counter(),(unsigned long)actor_token,actor_token_known,
                            (unsigned long)expected.source_actor);
                        const uint32_t base=0x800c3580u,stride=1444u;
                        if(actor_token_known==15u&&actor_token>=base&&(actor_token-base)%stride==0&&
                           (actor_token-base)/stride<scene.pool40.slots.size()) {
                            const auto& actor=scene.pool40.slots[(actor_token-base)/stride];
                            const auto word_at=[&](size_t at){return uint32_t(actor.raw[at])|(uint32_t(actor.raw[at+1])<<8)|
                                (uint32_t(actor.raw[at+2])<<16)|(uint32_t(actor.raw[at+3])<<24);};
                            const auto half_at=[&](size_t at){const uint16_t value=uint16_t(actor.raw[at])|(uint16_t(actor.raw[at+1])<<8);
                                return value<32768u?int(value):int(value)-65536;};
                            const auto known_mask=[&](size_t at,size_t count){unsigned value=0;
                                for(size_t i=0;i<count;++i){if(actor.known[at+i])value|=1u<<i;}
                                return value;};
                            hardware_test_trace("# source_scene_rng_first_actor,frame=%lu,identity=%08lx,half_xyz=%d/%d/%d,half_known=%02x,fixed_xyz=%08lx/%08lx/%08lx,fixed_known=%03x,state08=%u,state09=%u,sub10=%u,requestAC=%u,sequenceA4=%u,countdownA5=%u,field_known=%x/%x/%x/%x/%x/%x",
                                (unsigned long)session.frame_counter(),(unsigned long)actor_token,
                                half_at(20),half_at(22),half_at(24),known_mask(20,6),
                                (unsigned long)word_at(28),(unsigned long)word_at(32),(unsigned long)word_at(36),known_mask(28,12),
                                unsigned(actor.raw[8]),unsigned(actor.raw[9]),unsigned(actor.raw[10]),unsigned(actor.raw[172]),
                                unsigned(actor.raw[164]),unsigned(actor.raw[165]),known_mask(8,1),known_mask(9,1),known_mask(10,1),
                                known_mask(172,1),known_mask(164,1),known_mask(165,1));
                        }
                        hardware_test_trace("# source_scene_rng_first_pool,frame=%lu,allocation=%08lx/%08lx,allocation_known=%u/%u,pending=%08lx/%08lx,pending_known=%u/%u,expected=%08lx/%08lx",
                            (unsigned long)session.frame_counter(),(unsigned long)scene.pool80.used[0].value_or(0),
                            (unsigned long)scene.pool80.used[1].value_or(0),unsigned(scene.pool80.used[0].has_value()),unsigned(scene.pool80.used[1].has_value()),
                            (unsigned long)scene.pool80_pending_release_800988c8[0].value_or(0),
                            (unsigned long)scene.pool80_pending_release_800988c8[1].value_or(0),
                            unsigned(scene.pool80_pending_release_800988c8[0].has_value()),unsigned(scene.pool80_pending_release_800988c8[1].has_value()),
                            (unsigned long)expected.pool80_before[0],(unsigned long)expected.pool80_before[1]);
                        for(size_t i=0;i<scene.pool80.slots.size();++i) {
                            const auto& used=scene.pool80.used[i/32];
                            if(!used||!(*used&(0x80000000u>>(i&31u))))continue;
                            const auto& slot=scene.pool80.slots[i];
                            const unsigned known=(slot.known[0]?1u:0u)|(slot.known[2]?2u:0u)|
                                (slot.known[8]?4u:0u)|(slot.known[13]?8u:0u);
                            hardware_test_trace("# source_scene_rng_first_slot,frame=%lu,slot=%lu,raw00=%u,raw02=%u,raw08=%u,raw0D=%u,known_mask=%x",
                                (unsigned long)session.frame_counter(),(unsigned long)i,unsigned(slot.raw[0]),unsigned(slot.raw[2]),
                                unsigned(slot.raw[8]),unsigned(slot.raw[13]),known);
                        }
                    }
                }
                if(g_source_event_boot&&session.source_event_phase5_resources().resident_in(session.active_area().ebd)){
                    const auto pass=session.service_diagnostic_scene_effect_releases();
                    if(!pass.committed||session.frame_counter()%60u==0u)
                        hardware_test_trace("# source_scene_effect80_cleanup,frame=%lu,status=%u,committed=%u,allocation_known=%u/%u,chronology=CANDIDATE",
                            (unsigned long)session.frame_counter(),unsigned(pass.status),unsigned(pass.committed),
                            unsigned(session.source_event_phase5_context().pool80.used[0].has_value()),
                            unsigned(session.source_event_phase5_context().pool80.used[1].has_value()));}
                if(g_source_event_boot&&session.frame_counter()%60u==0u)
                    hardware_test_trace("# source_pad_decoder,frame=%lu,status=%u,committed=%u,predicate_pressed=%u,decoder=80012298,native_digital_adapter=CANDIDATE,scratch_seed=false",
                        (unsigned long)session.frame_counter(),unsigned(session.source_main_loop_pad_result().status),
                        unsigned(session.source_main_loop_pad_result().committed),unsigned(session.source_event_phase6_context().input_800c0c2a.value_or(0)));

                if(g_source_scene_rng_replay&&session.frame_counter()%60u==0u){
                    const auto& tape=session.source_scene_rng_replay();
                    const auto position=session.player_position();
                    hardware_test_trace("# source_scene_rng_replay,frame=%lu,status=%u,constructor_admitted=%u,cursor=%lu,records=%lu,actual_calls=%u,player_x=%ld,player_y=%ld,player_z=%ld,chronology=CANDIDATE",
                        (unsigned long)session.frame_counter(),unsigned(session.source_scene_rng_replay_status()),unsigned(session.source_recorded_scene_admitted()),
                        (unsigned long)tape.cursor(),(unsigned long)tape.profile().record_count,unsigned(session.source_event_result().random_callback_consumed_count),
                        long(position.x),long(position.y),long(position.z));
                }
                if(g_source_scene_rng_replay&&session.source_scene_rng_replay_status()==l3::SourceEventRandomTapeStatus::ContextMismatch&&
                   session.frame_counter()%60u==0u){
                    const auto& tape=session.source_scene_rng_replay();
                    if(tape.cursor()<tape.profile().record_count){
                        const auto& expected=tape.profile().records[tape.cursor()];
                        const auto& scene=session.source_event_phase5_context();const auto& actor=scene.pool40.slots[0];
                        const auto short_at=[&](size_t offset){const unsigned bits=unsigned(actor.raw[offset])|(unsigned(actor.raw[offset+1])<<8);
                            return bits<=32767u?int(bits):int(bits)-65536;};
                        const auto signed_bits=[](uint16_t bits){return bits<=32767u?int(bits):int(bits)-65536;};
                        hardware_test_trace("# source_scene_rng_mismatch,frame=%lu,actual_actor=%d/%d/%d,recorded_actor=%d/%d/%d,actual_pool=%08lx/%08lx,recorded_pool=%08lx/%08lx,actual_half=%u,recorded_half=%u,stores=0,cursor_advanced=false",
                            (unsigned long)session.frame_counter(),short_at(20),short_at(22),short_at(24),
                            signed_bits(expected.position[0]),signed_bits(expected.position[1]),signed_bits(expected.position[2]),
                            (unsigned long)scene.pool80.used[0].value_or(0),(unsigned long)scene.pool80.used[1].value_or(0),
                            (unsigned long)expected.pool80_before[0],(unsigned long)expected.pool80_before[1],
                            unsigned(session.source_event_phase6_context().scratch_half_1f800002.value_or(0)),unsigned(expected.scratch_half));
                    }
                }
                if(g_source_loop_replay&&(session.source_loop_snapshot_admitted()||session.frame_counter()%60u==0u)) {
                    if(session.frame_counter()%60u==0u||session.source_event_result().phase5_consumer_status)
                        hardware_test_trace("# source_loop_replay,frame=%lu,status=%u,admitted=%u,counter_known=%u,counter=%u,recorded_boundary=true,retail_chronology=false",
                            (unsigned long)session.frame_counter(),unsigned(session.source_loop_snapshot_status()),unsigned(session.source_loop_snapshot_admitted()),
                            unsigned(session.source_event_phase6_context().scratch_half_1f800002.has_value()),unsigned(session.source_event_phase6_context().scratch_half_1f800002.value_or(0)));
                }
                const auto& event_result=session.source_event_result();
                if(session.frame_counter()==1 || event_result.status!=old_event_status ||
                   (session.source_event_work()&&(session.source_event_work()->phase04()!=old_event_phase||
                    session.source_event_work()->event01()!=old_event_id)) ||
                   (g_source_event_boot&&session.frame_counter()%60==0))
                    hardware_test_trace("# source_event,frame=%lu,area=%lu,status=%u,committed=%u,event=%u,phase=%u,consumer=%08lx",
                        (unsigned long)session.frame_counter(),(unsigned long)session.map_area_index(),
                        unsigned(event_result.status),unsigned(event_result.committed),
                        session.source_event_work()?unsigned(session.source_event_work()->event01()):0u,
                        session.source_event_work()?unsigned(session.source_event_work()->phase04()):0u,
                        (unsigned long)(event_result.request?event_result.request->source_function:0));
                if(event_result.fade_consumer_status) {
                    hardware_test_trace("# source_fade,frame=%lu,status=%u,committed=%u,phase=%u,pending_scheduler=%lu,callback=80017e94,presentation_complete=false",
                        (unsigned long)session.frame_counter(),unsigned(*event_result.fade_consumer_status),
                        unsigned(event_result.committed),session.source_event_work()?unsigned(session.source_event_work()->phase04()):0u,
                        (unsigned long)session.source_fade_intents().count);
                }
                if(event_result.phase5_consumer_status) {
                    const auto& scene=session.source_event_phase5_context();
                    hardware_test_trace("# source_scene_constructor,frame=%lu,status=%u,committed=%u,phase=%u,pool40=%08lx,pool80=%08lx,poolE0=%08lx,record_resources=OWNER_EBD,script_callback_prefix=SOURCE_BACKED_PARTIAL,scene_render_complete=false",
                        (unsigned long)session.frame_counter(),unsigned(*event_result.phase5_consumer_status),
                        unsigned(event_result.committed),session.source_event_work()?unsigned(session.source_event_work()->phase04()):0u,
                        (unsigned long)scene.pool40.used[0].value_or(0),
                        (unsigned long)scene.pool80.used[0].value_or(0),
                        (unsigned long)scene.pool_e0.used[0].value_or(0));
                }
                if(event_result.phase6_consumer_status) {
                    const auto& script=session.source_event_phase6_context();
                    const unsigned waits=unsigned(script.awaiting_camera_8001ec0c)|
                        (unsigned(script.awaiting_timeline_8001f070)<<1)|(unsigned(script.awaiting_caller_801011e8)<<2);
                    const bool report=last_scene_status!=unsigned(*event_result.phase6_consumer_status)||
                        last_scene_callback!=event_result.script_callback||last_scene_waits!=waits||session.frame_counter()%60==0;
                    if(report){
                    last_scene_status=unsigned(*event_result.phase6_consumer_status);
                    last_scene_callback=event_result.script_callback;last_scene_waits=waits;
                    hardware_test_trace("# source_scene_callback,frame=%lu,status=%u,committed=%u,callback=%08lx,awaiting_camera=%u,awaiting_timeline=%u,awaiting_caller=%u,next_consumer=%08lx,scene_complete=false",
                        (unsigned long)session.frame_counter(),unsigned(*event_result.phase6_consumer_status),
                        unsigned(event_result.committed),(unsigned long)event_result.script_callback,
                        unsigned(script.awaiting_camera_8001ec0c),
                        unsigned(script.awaiting_timeline_8001f070),unsigned(script.awaiting_caller_801011e8),
                        (unsigned long)(event_result.request?event_result.request->source_function:0));
                    hardware_test_trace("# source_scene_camera,frame=%lu,fog_controls_known=%u,dqa=%08lx,dqb=%08lx,source_shift_known=%u,source_shift=%u,renderer_binding_record=source_scene_view",
                        (unsigned long)session.frame_counter(),unsigned(script.projection.dqa.has_value()&&script.projection.dqb.has_value()),
                        (unsigned long)script.projection.dqa.value_or(0),(unsigned long)script.projection.dqb.value_or(0),
                        unsigned(script.byte_1f800074.has_value()),unsigned(script.byte_1f800074.value_or(0)));
                    if(session.source_event_work()){
                        const auto& work=*session.source_event_work();
                        const auto word=[&](size_t at)noexcept->std::optional<uint32_t>{
                            uint32_t value=0;for(size_t i=0;i<4;++i){if(!work.known[at+i])return {};value|=uint32_t(work.raw[at+i])<<(8*i);}return value;};
                        const auto clock=word(16),timeline=word(164);
                        hardware_test_trace("# source_scene_progress,frame=%lu,event_clock_known=%u,event_clock=%lu,timeline_known=%u,timeline=%08lx,counter_owner_known=%u,counter=%u,needs_counter=%u,sparse_sample=true",
                            (unsigned long)session.frame_counter(),unsigned(clock.has_value()),(unsigned long)clock.value_or(0),
                            unsigned(timeline.has_value()),(unsigned long)timeline.value_or(0),unsigned(script.scratch_half_1f800002.has_value()),
                            unsigned(script.scratch_half_1f800002.value_or(0)),unsigned(*event_result.phase6_consumer_status==l3::SourceEventPhase6Status::NeedsInputWord));
                    }
                    }
                }
                if(event_result.command_receipt_count) {
                    const auto command=session.source_event_command_request();
                    hardware_test_trace("# source_command,frame=%lu,receipts=%u,queued=%lu,function=%08lx,type=%08lx,word04=%08lx,word08=%08lx,word0c=%08lx,playback=false,CD_status_is_not_scene_completion=true",
                        (unsigned long)session.frame_counter(),unsigned(event_result.command_receipt_count),
                        (unsigned long)session.source_event_command_queue().count,
                        (unsigned long)(command?command->source_function:0),
                        (unsigned long)(command?command->words[0]:0),(unsigned long)(command?command->words[1]:0),
                        (unsigned long)(command?command->words[2]:0),(unsigned long)(command?command->words[3]:0));
                }
                if(source_xa_requested){
                    const auto& mix=session.source_event_cd_mix_intents();size_t applied=0;
                    while(applied<mix.count&&xa_audio.apply_diagonal_mix(mix.records[applied].values))++applied;
                    if(applied)(void)session.acknowledge_source_event_cd_mix(applied);
                }
                const auto& command_result=session.source_event_command_result();
                if(g_source_event_boot&&(session.frame_counter()==1||command_result.popped||
                   command_result.status!=old_command_status||
                   session.source_event_command_queue().phase_800989c4!=old_command_phase||session.frame_counter()%60==0)) {
                    const auto& context=session.source_event_command_context();
                    hardware_test_trace("# source_command_service,frame=%lu,status=%u,committed=%u,popped=%u,phase=%ld,pending_CD=%u,param_count=%u,params=%u:%u:%u:%u,CD_status_raw=%ld,transport_receipts=%u,source_request=%08lx,missing=%08lx,native_transport=%s",
                        (unsigned long)session.frame_counter(),unsigned(command_result.status),unsigned(command_result.committed),unsigned(command_result.popped),
                        session.source_event_command_queue().phase_800989c4?long(*session.source_event_command_queue().phase_800989c4):-1L,
                        command_result.pending_request?unsigned(command_result.pending_request->command):0u,
                        command_result.pending_request?unsigned(command_result.pending_request->parameter_bytes):0u,
                        command_result.pending_request?unsigned(command_result.pending_request->parameters[0]):0u,
                        command_result.pending_request?unsigned(command_result.pending_request->parameters[1]):0u,
                        command_result.pending_request?unsigned(command_result.pending_request->parameters[2]):0u,
                        command_result.pending_request?unsigned(command_result.pending_request->parameters[3]):0u,
                        context.byte_80098ab8?long(*context.byte_80098ab8):-1L,unsigned(command_result.transport_receipts_consumed),
                        (unsigned long)(command_result.pending_source_request?*command_result.pending_source_request:0),
                        (unsigned long)(command_result.missing_source_address?*command_result.missing_source_address:0),
                        xa_audio.observation().ready?"NATIVE_XA_PLAYBACK_CANDIDATE":"UNBOUND");
                }
                if(actor_revisions.observed_source_revision!=session.conditional_spawn_revision()){
                    const u64 spawn_start=svcGetSystemTick();
                    // Group changes are loading work; steady-state tick/render
                    // does not decode or allocate actor resources.
                    bool committed=false;
                    const auto source_revision=session.conditional_spawn_revision();
                    const auto failed=[&](const char* reason){
                        char label[320];
                        std::snprintf(label,sizeof(label),
                            "LOAD_FAILURE source_revision=%lu committed_actor_revision=%lu presentation=STALE hardware=HARDWARE_PENDING reason=%s",
                            static_cast<unsigned long>(source_revision),
                            static_cast<unsigned long>(actor_revisions.committed_actor_revision),reason);
                        boot_log(MML_BOOT_DATA,label);
                    };
                    try {
                        committed=l3::reload_imported_actors_for_revision(actors,actor_revisions,
                            source_revision,[&]{return load_active_actors(session,actor_metadata);});
                    } catch(const std::exception& error){failed(error.what());}
                    catch(...){failed("non-standard actor loader exception");}
                    // A failed source revision is consumed once. Its logical
                    // group may already differ; only old presentation survives.
                    if(committed&&actor_state_fields_requested()){hardware_test_actor_action2_probe(actors,session.active_map(),session.map_area_index(),refs);hardware_test_actor_action4_probe(actors,session.active_map(),session.map_area_index(),refs);}
                    hardware_test_area_event(committed?"conditional_spawn":"conditional_spawn_LOAD_FAILURE_STALE_PRESENTATION",
                        g_current_area,
                        (svcGetSystemTick()-spawn_start)/CPU_TICKS_PER_USEC,
                        actors.decoded_resource_bytes,actors.actors.size(),source_revision);
                }
                // This diagnostic lifecycle advances initial pose0 on the first
                // admitted native tick. Original allocation-frame timing and
                // pause ownership remain unknown; stale presentation is held.
                if(session.frame_counter()%120u==0u)
                    hardware_test_trace("# actor_gate,frame=%lu,admitted=%u,owned=%u,revision_failed=%u,dialogue_gate=%u,pause=%u,cutscene=%u,camera_gameplay=%u,game_over=%u",
                        (unsigned long)session.frame_counter(),unsigned(actor_tick_admitted),unsigned(actor_gameplay_owned()),
                        unsigned(actor_revisions.failed_source_revision.has_value()),unsigned(session.dialogue().active&&session.dialogue().gates_gameplay),
                        unsigned(session.tutorial_pause_mode()),unsigned(session.cutscene_active()),
                        unsigned(session.camera().owner==l3::RuntimeCameraOwner::Gameplay),unsigned(g_game_over.active));
                if(actor_tick_admitted&&actor_gameplay_owned()&&!actor_revisions.failed_source_revision) {
                    if(actor_state_fields_requested()) {
                        const auto pp=session.player_position();
                        ++g_actor_update_ordinal;
                        g_children.reset_frame_queues();
                        // Effect-128 state-1 proxies (the boss's shockwaves damage
                        // the player through these). CANDIDATE: registered from
                        // the effects' last tick, one frame after the original.
                        if(g_source_actor_proxy&&actor_metadata.hit_proxy_rules&&actor_metadata.hit_proxy_rules->effect128_damage_80097ddc)
                            for(size_t slot=0;slot<l3::source_effect_capacity;++slot)
                                if(auto r=l3::source_effect128_proxy_80044200(g_children.effect_pool(),slot,
                                       *actor_metadata.hit_proxy_rules->effect128_damage_80097ddc,&g_effect_shared_target)){
                                    r->mask_80098798=0xffu;r->owners_800be478=g_children.proxy_owner_pointers();
                                    (void)l3::source_hit_proxy_register_800341bc(g_children.hit_proxy_bank(),*r);
                                }
                        // The player's 0x8003C36C proxy (radius 0x20, word 0x02000000).
                        if(g_source_actor_proxy&&g_player_point_3e8&&session.player_hit_proxy_admitted()){
                            l3::SourceHitProxyRegistration registration;
                            const auto& p=*g_player_point_3e8;
                            registration.pointed_words={{uint32_t(uint16_t(p[0]))|(uint32_t(uint16_t(p[1]))<<16),uint32_t(uint16_t(p[2]))}};
                            registration.a1=0x20;registration.a2=0;registration.a3=0;
                            registration.stack10=session.compat_player().bytes[1];
                            registration.stack18=0x02000000u;registration.stack1c=0x00800000u;registration.stack20=0;
                            registration.target=&g_player_proxy_target;registration.mask_80098798=0xffu;
                            registration.owners_800be478=g_children.proxy_owner_pointers();
                            if(l3::source_hit_proxy_register_800341bc(g_children.hit_proxy_bank(),registration).status==
                               l3::SourceHitProxyStatus::SourceBackedPartial)g_children.publish_proxy_owner_points();
                        }
                        // The Area 3 boss ticked earlier this frame (event-owned);
                        // its 0x800341BC record joins this frame's queue here.
                        if(g_source_actor_proxy)for(auto& actor:actors.actors)
                            if(actor.source_area3_boss&&l3::register_source_area3_boss_proxy(actor,g_children.hit_proxy_bank(),0xffu,
                                g_children.proxy_owner_pointers()))g_children.publish_proxy_owner_points();
                        // ST00 E0/08 targets register their 0x800341BC proxies
                        // (radius 0x50, 0x04000000) on the shared hit records.
                        for(const auto& request:session.e008_proxy_requests()){
                            l3::SourceHitProxyRegistration registration;
                            const auto& p=request.point;
                            registration.pointed_words={{uint32_t(uint16_t(p[0]))|(uint32_t(uint16_t(p[1]))<<16),uint32_t(uint16_t(p[2]))}};
                            registration.a1=0x50;registration.a2=0;registration.a3=0x8000;
                            registration.stack10=uint8_t(0xE0u|request.slot);registration.stack18=0x04000000u;
                            registration.stack1c=0x00800000u;registration.stack20=0;
                            registration.target=&session.e008_hit_targets()[request.record];registration.mask_80098798=0xffu;
                            registration.owners_800be478=g_children.proxy_owner_pointers();
                            (void)l3::source_hit_proxy_register_800341bc(g_children.hit_proxy_bank(),registration);
                            g_children.publish_proxy_owner_points();
                        }
                        // S10 tanks: 0x800341BC at 0x80113968 (radius 200, a3 0x8000, stack10 = +1,
                        // stack18 0x04880000, stack1c 0x00800000, stack20 0).
                        for(const auto& request:session.st05_tank_proxy_requests()){
                            l3::SourceHitProxyRegistration registration;
                            const auto& p=request.point;
                            registration.pointed_words={{uint32_t(uint16_t(p[0]))|(uint32_t(uint16_t(p[1]))<<16),uint32_t(uint16_t(p[2]))}};
                            registration.a1=200;registration.a2=0;registration.a3=0x8000;
                            registration.stack10=uint8_t(0x20u|request.slot);registration.stack18=0x04880000u;
                            registration.stack1c=0x00800000u;registration.stack20=0;
                            registration.target=&session.st05_tank_hit_targets()[request.slot];registration.mask_80098798=0xffu;
                            registration.owners_800be478=g_children.proxy_owner_pointers();
                            (void)l3::source_hit_proxy_register_800341bc(g_children.hit_proxy_bank(),registration);
                            g_children.publish_proxy_owner_points();
                        }
                        // S11 mech: 0x8011D830 (radius 200, a3 0x8000, stack10 = +1, stack18 = class byte 10
                        // (32) | 0x04880000, stack1c 0x00800000, stack20 0), targets +0x450 + 16 k.
                        if(session.st05_mech_slot())for(const auto& request:session.st05_mech_proxy_requests()){
                            l3::SourceHitProxyRegistration registration;
                            const auto& p=request.point;
                            registration.pointed_words={{uint32_t(uint16_t(p[0]))|(uint32_t(uint16_t(p[1]))<<16),uint32_t(uint16_t(p[2]))}};
                            registration.a1=200;registration.a2=0;registration.a3=0x8000;
                            registration.stack10=0x40u;   // mech +1 (oracle m3_32: 0x40)registration.stack18=0x04880000u|uint32_t(l3::St05MechClass{}.word10);
                            registration.stack1c=0x00800000u;registration.stack20=0;
                            registration.target=&session.st05_mech_hit_targets()[request.part];registration.mask_80098798=0xffu;
                            registration.owners_800be478=g_children.proxy_owner_pointers();
                            (void)l3::source_hit_proxy_register_800341bc(g_children.hit_proxy_bank(),registration);
                            g_children.publish_proxy_owner_points();
                        }
                        // ST00 E0/05 boxes: radius 0xA0 at y-0x80, mode/word from
                        // 0x8011CB00/0x8011CAF8, stack1c 0, stack20 0x80 (0x801140BC).
                        for(const auto& request:session.e005_proxy_requests()){
                            auto& box=session.e005_boxes_mutable()[request.box];
                            l3::SourceHitProxyRegistration registration;
                            const auto& p=request.point;
                            registration.pointed_words={{uint32_t(uint16_t(p[0]))|(uint32_t(uint16_t(p[1]))<<16),uint32_t(uint16_t(p[2]))}};
                            registration.a1=0xA0;registration.a2=0;registration.a3=request.mode;
                            registration.stack10=uint8_t(0xE0u|box.slot);registration.stack18=request.word;
                            registration.stack1c=0;registration.stack20=0x80;
                            registration.target=&box.target;registration.mask_80098798=0xffu;
                            registration.owners_800be478=g_children.proxy_owner_pointers();
                            (void)l3::source_hit_proxy_register_800341bc(g_children.hit_proxy_bank(),registration);
                            g_children.publish_proxy_owner_points();
                        }
                        // E0/00 sees a cleared pool slot on its next update and
                        // raises that spawn record's flag (0x80111AD4).
                        const size_t static_objects=session.active_area().flow.objects.records.size();
                        for(auto& actor:actors.actors)
                            if(actor.source_released&&!actor.source_release_reported){
                                actor.source_release_reported=true;
                                if(actor.source_index>=static_objects){
                                    session.note_conditional_object_released(actor.source_index-static_objects);
                                    hardware_test_trace("# conditional_defeat_flag,frame=%lu,source_index=%lu,record=%lu",
                                        (unsigned long)session.frame_counter(),(unsigned long)actor.source_index,
                                        (unsigned long)(actor.source_index-static_objects));
                                }
                            }
                        for(auto& actor:actors.actors) {
                            const auto target=l3::sample_imported_actor_target(actor,pp.x,pp.z,
                                actor_angle_steps ? &*actor_angle_steps : nullptr);
                            if(!target)continue;
                            if(actor.source_reaverbot19) {
                                // ST00 subtype 0x19 (0x80104864): rand() at RA 0x801048F0,
                                // 0x8003648C while flags 0x20, then the callback.
                                const auto& st=*actor.source_reaverbot19;
                                std::optional<uint16_t> sample;
                                l3::SourceRngUpdateTransaction rb_rng;bool rb_begun=false;
                                if(g_actor_rng.admitted()&&actor.original_pool_slot<16u&&
                                   (actor.source_dispatch_flag0&actor.source_dispatch_flag6&1u)&&
                                   l3::begin_source_rng_update(g_actor_rng,rb_rng,
                                    {session.frame_counter(),g_actor_update_ordinal,l3::SourceRngUpdatePhase::Class03Callbacks})==l3::SourceRngStatus::Ready) {
                                    rb_begun=true;
                                    const auto staged=l3::stage_source_rng_class03(rb_rng,
                                        {l3::kSourceClass19RngCallerRa,0x8009f108u+uint32_t(actor.original_pool_slot)*0x3c0u,
                                         uint8_t(actor.original_pool_slot),st.state_08,st.action_09,st.phase_0a});
                                    if(staged.status==l3::SourceRngStatus::Ready)sample=staged.sample32a;
                                }
                                const auto detection_before=actor.source_detection19;
                                std::optional<bool> detected;
                                if((st.flags_348&0x20u)&&actor_metadata.detection&&
                                   pp.x>=INT16_MIN&&pp.x<=INT16_MAX&&pp.y>=INT16_MIN&&pp.y<=INT16_MAX&&pp.z>=INT16_MIN&&pp.z<=INT16_MAX) {
                                    l3::ActorDetectionPreparationInputs prepare;
                                    prepare.source.distance_work80=target->source_work_80;
                                    prepare.source.actor_raw={st.raw_14[0],st.raw_14[1],st.raw_14[2]};
                                    prepare.source.player_raw={static_cast<int16_t>(pp.x),static_cast<int16_t>(pp.y),static_cast<int16_t>(pp.z)};
                                    prepare.source.heading56=st.heading_56;
                                    prepare.source.reference=&refs;
                                    prepare.source.profile=(*actor_metadata.detection)[actor.source_detection19.profile_352];
                                    prepare.source.global_800bbd96=session.actor_detection_globals().halfword_800bbd96;
                                    prepare.source.scratch_1f800075=session.active_area().source_render_scratch_75;
                                    prepare.map=&session.active_map();prepare.area_index=session.map_area_index();
                                    prepare.normalization_lookup=actor_metadata.normalization?&*actor_metadata.normalization:nullptr;
                                    prepare.segment_bounds=actor_metadata.bounds;
                                    const auto prepared=l3::prepare_actor_detection_800364b0(actor.source_detection19,prepare);
                                    if(prepared.status==l3::ActorDetectionPreparationStatus::Ready){
                                        detected=prepared.detector.detected;actor.source_detection19=prepared.next;
                                    }
                                }
                                l3::Class20_03MotionWorld world;
                                world.map=&session.active_map();world.area_index=session.map_area_index();
                                world.references=&refs;world.bounds={-32,32,-32,32,-32,0};world.object_class=0x20;
                                l3::Class20_19Inputs in;
                                in.world=&world;in.random_sample=sample;in.work_80=target->source_work_80;
                                const auto& pw=session.compat_player().bytes;
                                const auto rd16=[&](size_t at){return int16_t(uint16_t(pw[at])|(uint16_t(pw[at+1])<<8));};
                                const auto rd32=[&](size_t at){return int32_t(uint32_t(pw[at])|(uint32_t(pw[at+1])<<8)|(uint32_t(pw[at+2])<<16)|(uint32_t(pw[at+3])<<24));};
                                in.player_raw={rd16(0x14),rd16(0x16),rd16(0x18)};
                                in.player_fixed={rd32(0x1c),rd32(0x20),rd32(0x24)};
                                in.player_heading=uint16_t(rd16(0x56))&0xfffu;
                                in.angle_steps=actor_angle_steps?&*actor_angle_steps:nullptr;
                                in.detected_8003648c=detected;
                                in.wake_flag_set=st.wake_flag_37c?session.story_flag(st.wake_flag_37c):
                                    (st.state_08==0&&st.raw_14[3]?session.story_flag(uint16_t(st.raw_14[3])):false);
                                in.sound_consumer_ready=true;
                                const uint8_t action_before=st.action_09;
                                const auto rb=l3::tick_imported_actor_reaverbot19(actor,in,refs,
                                    g_source_actor_proxy?&g_children.hit_proxy_bank():nullptr,0xffu,g_children.proxy_owner_pointers());
                                g_children.publish_proxy_owner_points();
                                if(rb.committed&&sample)(void)l3::commit_source_rng_update(g_actor_rng,rb_rng);
                                else if(rb_begun)l3::rollback_source_rng_update(rb_rng);
                                if(!rb.committed)actor.source_detection19=detection_before;
                                if(rb.committed&&rb.result.defeat_reward_80047148&&actor.source_record19&&actor.source_point_180_known){
                                    l3::EnemyDefeatDelivery delivery;
                                    auto& audio=session.source_audio_queue();
                                    if(g_children.prepare_enemy_defeat_delivery(actor.source_point_180,actor.source_record19->word00_reward,audio,delivery,actor.source_reaverbot19->raw_14)==
                                       l3::ChildRuntimeStatus::SourceBackedPartial&&g_children.validate_enemy_defeat_delivery(delivery,audio)){
                                        audio=delivery.staged_audio();(void)g_children.commit_enemy_defeat_delivery(delivery);
                                    }
                                }
                                if(rb.committed&&(action_before!=actor.source_reaverbot19->action_09||rb.result.released_80031824||
                                    rb.result.sound_count||session.frame_counter()%120u==0u))
                                    hardware_test_trace("# reaverbot19,frame=%lu,source_index=%lu,state=%u,action=%u,phase=%u,hp=%d,flags=%04x,hidden=%u,detected=%d,sound=%x,proxy=%u,released=%u,pos=%d:%d:%d",
                                        (unsigned long)session.frame_counter(),(unsigned long)actor.source_index,
                                        unsigned(actor.source_reaverbot19->state_08),unsigned(actor.source_reaverbot19->action_09),
                                        unsigned(actor.source_reaverbot19->phase_0a),
                                        actor.source_reaverbot19->health_6e?int(*actor.source_reaverbot19->health_6e):-1,
                                        unsigned(actor.source_reaverbot19->flags_348),unsigned(actor.source_hidden),
                                        detected?int(*detected):-1,rb.result.sound_count?unsigned(rb.result.sounds[0]):0u,
                                        unsigned(rb.proxy_registered),unsigned(rb.result.released_80031824),
                                        int(actor.source_origin[0]),int(actor.source_origin[1]),int(actor.source_origin[2]));
                                else if(!rb.committed&&session.frame_counter()%120u==0u)
                                    hardware_test_trace("# reaverbot19_hold,frame=%lu,source_index=%lu,status=%u",
                                        (unsigned long)session.frame_counter(),(unsigned long)actor.source_index,unsigned(actor.last_reaverbot19_status));
                                continue;
                            }
                            if(actor.source_popout) {
                                // ST00 subtype 0x1F (0x801062EC): one shared rand() per
                                // frame at RA 0x80106378, then the callback. The frame
                                // after it rewrites itself, subtype-3 state 0 runs.
                                const size_t index=size_t(&actor-actors.actors.data());
                                const bool morph_frame=actor.source_popout->morph_to_class20_03;
                                std::optional<uint16_t> sample;
                                l3::SourceRngUpdateTransaction popout_rng;
                                bool rng_begun=false;
                                if(g_actor_rng.admitted()&&actor.original_pool_slot<16u&&
                                   (actor.source_dispatch_flag0&actor.source_dispatch_flag6&1u)&&
                                   l3::begin_source_rng_update(g_actor_rng,popout_rng,
                                    {session.frame_counter(),g_actor_update_ordinal,l3::SourceRngUpdatePhase::Class03Callbacks})==l3::SourceRngStatus::Ready) {
                                    rng_begun=true;
                                    const auto& p=*actor.source_popout;
                                    // CANDIDATE: the subtype-3 prologue draw (0x801022F8) on its state-0 frame.
                                    const auto staged=l3::stage_source_rng_class03(popout_rng,
                                        {morph_frame?l3::kSourceClass03RngCallerRa:l3::kSourceClass1FRngCallerRa,
                                         0x8009f108u+uint32_t(actor.original_pool_slot)*0x3c0u,
                                         uint8_t(actor.original_pool_slot),morph_frame?uint8_t(0):p.state_08,
                                         morph_frame?uint8_t(0):p.action_09,morph_frame?uint8_t(0):p.phase_0a});
                                    if(staged.status==l3::SourceRngStatus::Ready)sample=staged.sample32a;
                                }
                                if(morph_frame) {
                                    bool morphed=false;
                                    try {
                                        morphed=l3::morph_imported_actor_popout_to_class20_03(actors,index,session.active_area().ebd);
                                        if(morphed) {
                                            auto& m=actors.actors[index];
                                            if(actor_metadata.combat)(void)l3::bind_imported_actor_combat_profile(m,*actor_metadata.combat,session.source_stats_selector());
                                            prepare_actor_animation_banks(actors,session.active_area().ebd);
                                            if(g_source_actor_proxy)(void)l3::initialize_imported_actor_fresh_pose_proxy_subset(m);
                                        }
                                    } catch(const std::exception& error){boot_log(MML_BOOT_DATA,error.what());}
                                    if(sample)(void)l3::commit_source_rng_update(g_actor_rng,popout_rng);
                                    else if(rng_begun)l3::rollback_source_rng_update(popout_rng);
                                    const auto& m=actors.actors[index];
                                    hardware_test_trace("# popout_1f,frame=%lu,source_index=%lu,event=morph,ok=%d,subtype=%u,hp=%d,pos=%d:%d:%d",
                                        (unsigned long)session.frame_counter(),(unsigned long)m.source_index,int(morphed),unsigned(m.subtype),
                                        m.source_behavior&&m.source_behavior->health_6e?int(*m.source_behavior->health_6e):-1,
                                        int(m.source_origin[0]),int(m.source_origin[1]),int(m.source_origin[2]));
                                    continue;
                                }
                                const uint8_t before=actor.source_popout->action_09;
                                const auto popout=l3::tick_imported_actor_popout_1f(actor,refs,sample,target->source_work_80,
                                    g_source_actor_proxy?&g_children.hit_proxy_bank():nullptr,0xffu,g_children.proxy_owner_pointers());
                                if(g_source_actor_proxy)g_children.publish_proxy_owner_points();
                                if(popout.committed&&sample)(void)l3::commit_source_rng_update(g_actor_rng,popout_rng);
                                else if(rng_begun)l3::rollback_source_rng_update(popout_rng);
                                if(popout.committed&&(before!=actor.source_popout->action_09||popout.morph_pending))
                                    hardware_test_trace("# popout_1f,frame=%lu,source_index=%lu,event=action,action=%u,work80=%lu,scale_z=%ld,pos=%d:%d:%d",
                                        (unsigned long)session.frame_counter(),(unsigned long)actor.source_index,
                                        unsigned(actor.source_popout->action_09),(unsigned long)target->source_work_80,
                                        long(actor.source_popout->scale_z_384),
                                        int(actor.source_origin[0]),int(actor.source_origin[1]),int(actor.source_origin[2]));
                                continue;
                            }
                            l3::Class20_03CallbackInputs source;
                            source.action.work_80=target->source_work_80;
                            if(target->source_heading_80031198 && *target->source_heading_80031198<=4095u)
                                source.action.target_heading_80031198=static_cast<uint16_t>(*target->source_heading_80031198);
                            if(target->source_player_to_actor_angle_80031198)
                                source.angle_player_to_actor_80031198=static_cast<uint16_t>(*target->source_player_to_actor_angle_80031198);
                            const auto& player_work=session.compat_player().bytes;
                            source.player_heading_800b5206=static_cast<uint16_t>(player_work[0x56]|(uint16_t(player_work[0x57])<<8));
                            source.action.packet_33c=0; // Declared diagnostic premise; no hit delivery.
                            if(actor.source_behavior) {
                                const uint16_t id=static_cast<uint16_t>(actor.source_behavior->work_362);
                                if(id<2048u)source.action.predicate_8001da58=session.story_flag(id);
                            }
                            source.combat_record_byte_a=actor.source_combat_byte_a;
                            std::optional<l3::ImportedActorDetectionPreparation> detection;
                            if(actor.source_behavior && actor.source_behavior->detection_profile_352 &&
                               pp.x>=INT16_MIN&&pp.x<=INT16_MAX&&pp.y>=INT16_MIN&&pp.y<=INT16_MAX&&
                               pp.z>=INT16_MIN&&pp.z<=INT16_MAX) {
                                const auto& state=*actor.source_behavior;
                                l3::ActorDetectionWork work{state.detection_origin_34c,
                                    *state.detection_profile_352,state.detection_phase_353,
                                    state.detection_vector_354,state.detection_countdown_35a,state.detection_offset_35b};
                                l3::ActorDetectionPreparationInputs prepare;
                                prepare.source.distance_work80=target->source_work_80;
                                prepare.source.actor_raw={state.raw_14[0],state.raw_14[1],state.raw_14[2]};
                                prepare.source.player_raw={static_cast<int16_t>(pp.x),static_cast<int16_t>(pp.y),static_cast<int16_t>(pp.z)};
                                prepare.source.heading56=state.behavior.heading_56;
                                prepare.source.reference=&refs;
                                if(actor_metadata.detection)prepare.source.profile=(*actor_metadata.detection)[work.profile_352];
                                prepare.source.global_800bbd96=session.actor_detection_globals().halfword_800bbd96;
                                prepare.source.scratch_1f800075=session.active_area().source_render_scratch_75;
                                prepare.map=&session.active_map();prepare.area_index=session.map_area_index();
                                prepare.normalization_lookup=actor_metadata.normalization?&*actor_metadata.normalization:nullptr;
                                prepare.segment_bounds=actor_metadata.bounds;
                                const auto prepared=l3::prepare_actor_detection_800364b0(work,prepare);
                                if(actor.last_detection_preparation_status!=prepared.status &&
                                   prepared.status!=l3::ActorDetectionPreparationStatus::Ready) {
                                    const auto& segment=prepared.segment0.status!=l3::RuntimeContactStatus::SourceBackedPartial
                                        ?prepared.segment0:prepared.segment1;
                                    hardware_test_line("# detector_hold,frame=%lu,area=%lu,source_index=%lu,prep=%u,phase=%u,countdown=%u,actor=%d:%d:%d,player=%d:%d:%d,origin=%d:%d:%d,vector=%d:%d:%d,work80=%lu,heading=%u,updated=%d:%d:%d,midpoint=%d:%d:%d,cell=%lu,group=%lu,primitive=%lu,code=%lu",
                                        (unsigned long)session.frame_counter(),(unsigned long)session.map_area_index(),
                                        (unsigned long)actor.source_index,unsigned(prepared.status),unsigned(work.phase_353),unsigned(work.countdown_35a),
                                        int(state.raw_14[0]),int(state.raw_14[1]),int(state.raw_14[2]),int(pp.x),int(pp.y),int(pp.z),
                                        int(work.origin_34c[0]),int(work.origin_34c[1]),int(work.origin_34c[2]),
                                        int(work.vector_354[0]),int(work.vector_354[1]),int(work.vector_354[2]),
                                        (unsigned long)target->source_work_80,unsigned(state.behavior.heading_56),
                                        int(prepared.updated_point[0]),int(prepared.updated_point[1]),int(prepared.updated_point[2]),
                                        int(prepared.midpoint[0]),int(prepared.midpoint[1]),int(prepared.midpoint[2]),
                                        (unsigned long)segment.unsupported_cell_index,(unsigned long)segment.unsupported_group_index,
                                        (unsigned long)segment.unsupported_primitive_index,(unsigned long)segment.unsupported_code);
                                }
                                actor.last_detection_preparation_status=prepared.status;
                                actor.last_detection_status=prepared.detector.status;
                                if(prepared.status==l3::ActorDetectionPreparationStatus::Ready)
                                    detection=l3::prepare_imported_actor_detection(actor,prepared.source);
                            }
                            l3::SourceRngUpdateTransaction rng_transaction;
                            if(g_actor_rng.admitted() && actor.source_behavior && actor.original_pool_slot<16u &&
                               actor.source_class==0x20 && actor.subtype==3 &&
                               (actor.source_dispatch_flag0&actor.source_dispatch_flag6&1u)) {
                                if(l3::begin_source_rng_update(g_actor_rng,rng_transaction,
                                    {session.frame_counter(),g_actor_update_ordinal,l3::SourceRngUpdatePhase::Class03Callbacks})==l3::SourceRngStatus::Ready) {
                                    const auto& state=actor.source_behavior->behavior;
                                    const auto sample=l3::stage_source_rng_class03(rng_transaction,
                                        {l3::kSourceClass03RngCallerRa,0x8009f108u+uint32_t(actor.original_pool_slot)*0x3c0u,
                                         uint8_t(actor.original_pool_slot),actor.source_behavior->state_08,state.action_09,state.phase_0a});
                                    if(sample.status==l3::SourceRngStatus::Ready)source.source_random_sample=sample.sample32a;
                                }
                            }
                            l3::ImportedActorProxyTailContext proxy_tail;
                            proxy_tail.references=&refs;
                            proxy_tail.bank=&g_children.hit_proxy_bank();
                            proxy_tail.shadows=&g_children.shadow_queue();
                            proxy_tail.map=&session.active_map();
                            proxy_tail.area_index=session.map_area_index();
                            // Preserve the existing diagnostic proxy mask. This
                            // is not a newly recovered retail mask owner.
                            proxy_tail.mask_80098798=0xffu;
                            // Leased targets need the 0x800BE478 owner table to re-register.
                            proxy_tail.owners_800be478=g_children.proxy_owner_pointers();
                            const auto* proxy_tail_ptr=g_source_actor_proxy?&proxy_tail:nullptr;
                            const uint32_t pending_actor_packet=actor.source_proxy_target.packet_00;
                            l3::ImportedActorBehaviorTick actor_tick;
                            if(actor.source_behavior&&actor.source_behavior->behavior.action_09==2) {
                                const auto movement=l3::prepare_imported_actor_action2_contact(actor,
                                    session.active_map(),session.map_area_index(),refs);
                                actor_tick=l3::tick_imported_actor_state1(actor,source,&movement,
                                    detection?&*detection:nullptr,&session.source_audio_queue(),nullptr,nullptr,nullptr,&g_children,&refs,nullptr,proxy_tail_ptr);
                            } else if(actor.source_behavior&&actor.source_behavior->behavior.action_09==3) {
                                const auto movement=l3::prepare_imported_actor_action3_contact(actor,
                                    session.active_map(),session.map_area_index(),refs,source.action.target_heading_80031198);
                                actor_tick=l3::tick_imported_actor_state1(actor,source,nullptr,
                                    detection?&*detection:nullptr,&session.source_audio_queue(),&movement,nullptr,nullptr,&g_children,&refs,nullptr,proxy_tail_ptr);
                            } else if(actor.source_behavior&&actor.source_behavior->behavior.action_09==4) {
                                const auto movement=l3::prepare_imported_actor_action4_contact(actor,
                                    session.active_map(),session.map_area_index(),refs);
                                actor_tick=l3::tick_imported_actor_state1(actor,source,nullptr,
                                    detection?&*detection:nullptr,&session.source_audio_queue(),nullptr,nullptr,&movement,&g_children,&refs,nullptr,proxy_tail_ptr);
                            } else if(actor.source_behavior&&actor.source_behavior->behavior.action_09==9) {
                                const auto movement=l3::prepare_imported_actor_action9_contact(actor,
                                    session.active_map(),session.map_area_index(),refs,source.action.work_80,
                                    source.action.target_heading_80031198,detection?std::optional<bool>(detection->result.detected):std::nullopt);
                                actor_tick=l3::tick_imported_actor_state1(actor,source,nullptr,
                                    detection?&*detection:nullptr,&session.source_audio_queue(),nullptr,&movement,nullptr,&g_children,&refs,nullptr,proxy_tail_ptr);
                            } else if(actor.source_behavior&&(actor.source_behavior->behavior.action_09==7||actor.source_behavior->behavior.action_09==8)) {
                                source.reaction_profile=actor_metadata.reaction?&*actor_metadata.reaction:nullptr;
                                const auto reaction=l3::prepare_imported_actor_reaction_contact(actor,session.active_map(),session.map_area_index(),refs,
                                    source.reaction_profile,actor_angle_steps?&*actor_angle_steps:nullptr,source.action.target_heading_80031198,&session.source_audio_queue());
                                actor_tick=l3::tick_imported_actor_state1(actor,source,nullptr,detection?&*detection:nullptr,
                                    &session.source_audio_queue(),nullptr,nullptr,nullptr,&g_children,&refs,&reaction,proxy_tail_ptr);
                            } else actor_tick=l3::tick_imported_actor_state1(actor,source,nullptr,
                                detection?&*detection:nullptr,&session.source_audio_queue(),nullptr,nullptr,nullptr,&g_children,&refs,nullptr,proxy_tail_ptr);
                            if(proxy_tail_ptr)g_children.publish_proxy_owner_points();
                            const bool packet_consumed=pending_actor_packet&&actor_tick.committed&&actor_tick.proxy_finalized;
                            if(packet_consumed)++actor_packet_commits;
                            if(g_source_actor_proxy&&((packet_consumed&&actor_packet_commits<=3u)||session.frame_counter()%60u==0u))
                                hardware_test_trace("# source_actor_contact_commit,frame=%lu,slot=%lu,work00=%lu,packet_before=%08lx,packet_after=%08lx,body=%u,committed=%u,proxy_finalized=%u,proxy_registered=%u,clear_receipts=%llu,mask=FRONTEND_DIAGNOSTIC,retail_encounter=false",
                                    (unsigned long)session.frame_counter(),(unsigned long)actor.original_pool_slot,
                                    (unsigned long)actor.source_behavior->work_00,(unsigned long)pending_actor_packet,
                                    (unsigned long)actor.source_proxy_target.packet_00,unsigned(actor_tick.status),
                                    unsigned(actor_tick.committed),unsigned(actor_tick.proxy_finalized),unsigned(actor_tick.proxy_registered),
                                    (unsigned long long)actor_packet_commits);
                            if(rng_transaction.active()) {
                                if(rng_transaction.call_count()) {
                                    const auto call=rng_transaction.calls()[0];
                                    if(actor_tick.committed) {
                                        const auto status=l3::commit_source_rng_update(g_actor_rng,rng_transaction);
                                        if(status!=l3::SourceRngStatus::Ready)throw std::runtime_error("source RNG transaction publication failed");
                                    } else l3::rollback_source_rng_update(rng_transaction);
                                    if(session.frame_counter()%60u==0u)
                                        hardware_test_trace("# actor_rng_candidate,frame=%lu,update=%llu,slot=%u,ordinal=%llu,seed_before=%lu,seed_after=%lu,sample=%u,committed=%u,body=%u,retail_parity=false",
                                            (unsigned long)session.frame_counter(),(unsigned long long)g_actor_update_ordinal,unsigned(call.actor.slot),
                                            (unsigned long long)call.native_global_ordinal,(unsigned long)call.seed_before32,(unsigned long)call.seed_after32,
                                            unsigned(call.sample32a),unsigned(actor_tick.committed),unsigned(actor_tick.status));
                                } else l3::rollback_source_rng_update(rng_transaction);
                            }
                            if(actor_tick.committed&&actor_tick.notify_detection_global)session.notify_actor_detection();
                            if(actor_tick.defeated)
                                hardware_test_trace("# source_enemy_defeat,frame=%lu,slot=%lu,effect128_65=%u,effect_exhausted=%u,reward80047228=%u,reward_queue=%lu,released80031824=true,sound161=%u,reward_effect135_rng_consumer=UNKNOWN,hardware_verified=false",
                                    (unsigned long)session.frame_counter(),(unsigned long)actor.original_pool_slot,
                                    unsigned(actor_tick.defeat_effect_allocated),unsigned(actor_tick.defeat_effect_exhausted),
                                    unsigned(actor_tick.reward_enqueued),(unsigned long)g_children.enemy_reward_queue().count,
                                    unsigned(actor_tick.source_audio_queued||actor_tick.source_audio_dropped));
                            if(actor_tick.committed&&g_source_actor_proxy&&!actor_tick.proxy_finalized) {
                                const auto proxy=l3::tick_imported_actor_pose_proxy(actor,refs,g_children.hit_proxy_bank(),0xffu,
                                    g_children.proxy_owner_pointers());
                                g_children.publish_proxy_owner_points();
                                if(session.frame_counter()%60u==0u)
                                    hardware_test_trace("# source_actor_proxy,frame=%lu,slot=%lu,pose=%u,tail=%u,committed=%u,registered=%u,full=%u,point=%d:%d:%d,player_Buster_GTE=UNKNOWN",
                                        (unsigned long)session.frame_counter(),(unsigned long)actor.original_pool_slot,
                                        unsigned(proxy.pose_status),unsigned(proxy.proxy.status),unsigned(proxy.committed),
                                        unsigned(proxy.proxy.registered),unsigned(proxy.proxy.bank_full),
                                        actor.source_behavior->proxy_position_180[0],actor.source_behavior->proxy_position_180[1],
                                        actor.source_behavior->proxy_position_180[2]);
                            }
                        }
                        const auto allocated=g_children.pool().allocated_bitmap;
                        for(size_t child_slot=0;child_slot<l3::class60_pool_capacity;++child_slot) {
                            if(!(allocated&(0x80000000u>>child_slot)))continue;
                            l3::ChildFrameContext context;
                            context.map=&session.active_map();context.area_index=session.map_area_index();
                            context.references=&refs;context.profile=actor_metadata.child6?&*actor_metadata.child6:nullptr;
                            const auto& pw=session.compat_player().bytes;
                            context.player_heading_800b5206=uint16_t(pw[0x56]|(uint16_t(pw[0x57])<<8));
                            // Native fresh logical80033EBC owner. No unported
                            // mask leases/owner pointers are acknowledged here.
                            context.proxy_mask_80098798=0xffu;
                            context.audio=&session.source_audio_queue();
                            const auto identity=0x8009cf88u+uint32_t(child_slot)*268u;
                            const auto tick=g_children.tick(identity,context);
                            if(session.frame_counter()%60u==0u || tick.released)
                                hardware_test_trace("# source_child,frame=%lu,slot=%lu,status=%u,lifecycle=%u,committed=%u,proxy=%u,registry=%u,shadow=%u,mesh=false,effect128_later_consumers=UNKNOWN",
                                    (unsigned long)session.frame_counter(),(unsigned long)child_slot,unsigned(tick.status),unsigned(tick.lifecycle_status),
                                    unsigned(tick.committed),unsigned(tick.proxy_status),unsigned(tick.registry_status),unsigned(tick.shadow_status));
                        }
                        if(g_source_actor_proxy) {
                            l3::SourcePlayerPoseInputs pose_input;
                            pose_input.skeleton=&skeleton;pose_input.reference=&refs;
                            pose_input.scratch_shift_1f800074=0;
                            const auto& player_work=session.compat_player().bytes;
                            // 0x800325D4 takes parts from the overlay bank by +0x106; the
                            // merged bank is passed with selector 0 (same parts).
                            pose_input.limb_pose_selector_106=0;
                            const auto* pose_frame=l3::pbd_main_body_track_frame(animation,player_track);
                            std::optional<l3::PbdMainPoseBank> pose_bank;
                            if(pose_frame){
                                pose_bank=l3::decode_pbd_main_pose_bank(*pose_frame);
                                const uint16_t selector=uint16_t(player_work[0x106]|(player_work[0x107]<<8));
                                if(const auto* overlay=selector?l3::source_overlay_frame(fire_work,fire_overlay,fire_banks):nullptr)
                                    pose_bank=l3::source_merge_overlay_pose_800325d4(*pose_bank,l3::decode_pbd_main_pose_bank(*overlay),selector);
                                pose_input.primary_pose=&*pose_bank;
                            }
                            const auto player_position=session.player_position();
                            if(player_position.x>=INT16_MIN&&player_position.x<=INT16_MAX&&
                               player_position.y>=INT16_MIN&&player_position.y<=INT16_MAX&&
                               player_position.z>=INT16_MIN&&player_position.z<=INT16_MAX)
                                pose_input.player_position_14={{static_cast<int16_t>(player_position.x),
                                    static_cast<int16_t>(player_position.y),static_cast<int16_t>(player_position.z)}};
                            pose_input.heading_56=uint16_t(player_work[0x56]|(uint16_t(player_work[0x57])<<8));
                            pose_input.heading_offset_116=uint16_t(player_work[0x116]|(uint16_t(player_work[0x117])<<8));
                            const auto integer_pose=l3::produce_source_player_integer_pose_800325d4(pose_input);
                            const auto muzzle=l3::source_player_muzzles_800331a0(integer_pose);
                            if(integer_pose.status==l3::SourcePlayerPoseStatus::SourceBackedPartial&&integer_pose.part_count>8)
                                g_player_point_3e8=integer_pose.parts[8].position_3a8;
                            const bool muzzle_bound=l3::bind_source_player_muzzles_80035724(muzzle,source_buster_player);
                            // RuntimeSession owns these current native work
                            // fields even when the event-side known mask does
                            // not. They are the exact scalar owners consumed by
                            // original80035724, not inferred render state.
                            source_buster_player.class_01=player_work[1];
                            source_buster_player.heading_56=pose_input.heading_56;

                            const auto pack_xyz=[](int32_t x,int32_t y,int32_t z) {
                                const auto short_value=[](int32_t value) {
                                    return static_cast<uint16_t>(static_cast<int16_t>(
                                        std::clamp(value,int32_t(INT16_MIN),int32_t(INT16_MAX))));
                                };
                                return std::array<uint32_t,2>{{uint32_t(short_value(x))|
                                    (uint32_t(short_value(y))<<16),uint32_t(short_value(z))}};
                            };
                            l3::SourceBusterFrameContext buster_frame;
                            if(pose_input.player_position_14)
                                buster_frame.owner_position_14=pack_xyz((*pose_input.player_position_14)[0],
                                    (*pose_input.player_position_14)[1],(*pose_input.player_position_14)[2]);
                            if(muzzle_bound&&pose_input.player_position_14) {
                                // +400/+418 are written by an untraced player
                                // aiming owner after the proved pose pass. Keep
                                // this native forward-ray bridge explicit and
                                // replace it when that source writer is found.
                                constexpr int32_t candidate_ray_length=0x800;
                                const auto& direction=refs.trig[pose_input.heading_56&0x0fffu];
                                const int32_t dx=-int32_t((int64_t(direction.sin_q12)*candidate_ray_length)/4096);
                                const int32_t dz=-int32_t((int64_t(direction.cos_q12)*candidate_ray_length)/4096);
                                buster_frame.owner_endpoint_400=pack_xyz(
                                    int16_t(muzzle.muzzle_3c8_part4[0])+dx,
                                    int16_t(muzzle.muzzle_3c8_part4[1]),
                                    int16_t(muzzle.muzzle_3c8_part4[2])+dz);
                                buster_frame.owner_endpoint_418=pack_xyz(
                                    int16_t(muzzle.muzzle_3e0_part7[0])+dx,
                                    int16_t(muzzle.muzzle_3e0_part7[1]),
                                    int16_t(muzzle.muzzle_3e0_part7[2])+dz);
                            }
                            std::optional<uint32_t> source_buster_busy_198=session.source_buster_busy_198();
                            buster_frame.owner_busy_198=&source_buster_busy_198;
                            buster_frame.proxy_mask_80098798=&source_buster_proxy_mask;
                            // The original +78 bounds owner is still unknown.
                            // Admit only the actor-proxy chain in this pass;
                            // never label the clear map receipt as retail map collision.
                            buster_frame.map_collision_80049c24=false;
                            buster_frame.audio=&session.source_audio_queue();
                            // Subtype 0x81 (Square/Y lane +171): weapon row 1 at the
                            // player's +4FC/+4FE levels; its own wall test reads the map.
                            buster_frame.map=&session.active_map();buster_frame.area_index=session.map_area_index();
                            buster_frame.references=&refs;
                            buster_frame.normalization=actor_metadata.normalization?&*actor_metadata.normalization:nullptr;
                            buster_frame.shot81=l3::source_buster_shot81_stats(source_buster_profile,
                                int8_t(player_work[0x4fc]),int8_t(player_work[0x4fe]));
                            const auto buster_tick=g_children.tick_source_busters_80017154(buster_frame);
                            if(source_buster_busy_198)
                                session.set_source_buster_busy_198(*source_buster_busy_198);
                            // 0.0.15.10: 0x1F800008 comes from the matrix half of the
                            // original gameplay producer 0x80037FB4 (session camera).
                            const auto& follow_camera=session.source_gameplay_camera();
                            const auto source_camera=follow_camera.initialized&&
                                session.camera().owner==l3::RuntimeCameraOwner::Gameplay?
                                std::optional<std::array<uint32_t,8>>(follow_camera.camera_1f800008):std::nullopt;
                            l3::SourceBusterSpawn buster_spawn;
                            std::optional<l3::SourcePlayerBusterResult> lock_on;
                            if(source_camera&&muzzle_bound&&pose_input.player_position_14&&actor_metadata.target&&
                               actor_metadata.target->image_target_mode_80097d02) {
                                // Original order: 0x80034EB8 consumes the leases
                                // (0x80035508), selects, then spawns via 0x80035724.
                                l3::SourcePlayerBusterInputs select;
                                // CANDIDATE: the writer of player work+00 bit0 is
                                // untraced; a gameplay-owned player stands in.
                                select.active=true;
                                select.target_mode_49e=*actor_metadata.target->image_target_mode_80097d02;
                                // CANDIDATE, as before: +0x174 bit 0x10 comes from an
                                // untraced animation callback; the Y edge stands in.
                                // 0x80034EB8: +174 bit 0x20 fires lane +171 (stack10 0),
                                // the measured Square shot; bit 0x10 is the +170 lane.
                                select.fire_flags_174=uint8_t(source_buster_fire_pressed?0x20u:0x00u); // lane 0x80042F78 bit
                                select.player_point_14=*pose_input.player_position_14;
                                select.target_profile_8008994c=*actor_metadata.target;
                                select.camera_1f800008=source_camera;
                                lock_on=l3::source_player_select_and_spawn_80034eb8(g_children,
                                    g_source_player_gte,source_buster_player,source_buster_proxy_mask,select);
                                // Lane 0 (+174 bit 0x20) is the Square shot; lane 1 is +170.
                                if(lock_on->spawn_attempted[0])buster_spawn=lock_on->spawns[0];
                                else if(lock_on->spawn_attempted[1])buster_spawn=lock_on->spawns[1];
                            }
                            using LockStatus=l3::SourcePlayerBusterStatus;
                            const bool lock_on_ran=lock_on&&(lock_on->status==LockStatus::SourceBackedPartial||
                                lock_on->status==LockStatus::ProjectionHeld||lock_on->status==LockStatus::BusterHeld);
                            if(!lock_on_ran&&source_buster_fire_pressed&&muzzle_bound)
                                buster_spawn=g_children.spawn_source_buster_80035724(
                                    source_buster_player,0,-1,source_buster_proxy_mask);
                            if(source_buster_fire_pressed||buster_tick.committed||buster_tick.held)
                                hardware_test_trace("# source_buster_runtime,frame=%lu,fire_edge=%u,spawn_status=%u,identity=%08lx,callback_status=%u,committed=%u,held=%u,registered=%u,impacts=%u,map_impacts=%u,released=%u,live=%u,producer=80035724,lane=171,callback=800437A8,damage=%d,range=%d,homing=0x80043B80,retail_cadence=false",
                                    (unsigned long)session.frame_counter(),unsigned(source_buster_fire_pressed),
                                    unsigned(buster_spawn.status),(unsigned long)buster_spawn.source_identity,
                                    unsigned(buster_tick.status),unsigned(buster_tick.committed),unsigned(buster_tick.held),
                                    unsigned(buster_tick.registered),unsigned(buster_tick.impacts),unsigned(buster_tick.map_impacts),unsigned(buster_tick.released),
                                    unsigned(__builtin_popcount(g_children.buster_pool().allocated_800989f0)),
                                    buster_frame.shot81?int(buster_frame.shot81->damage_800375d4):-1,buster_frame.shot81?int(buster_frame.shot81->range_80037634):-1);
                            if(lock_on&&(source_buster_fire_pressed||session.frame_counter()%60u==0u))
                                hardware_test_trace("# source_lock_on,frame=%lu,status=%u,proxy_status=%u,projected=%lu,broad=%ld,window=%ld,player_depth_plus_50=%u,camera=80037FB4,pad_1f8000f2=RETAINED_UNKNOWN,shift=%u,packed_trig_substitutions=%lu,active=CANDIDATE,fire_174=CANDIDATE_Y,target_mode=IMAGE_80097D02_CANDIDATE",
                                    (unsigned long)session.frame_counter(),unsigned(lock_on->status),unsigned(lock_on->proxy_status),
                                    (unsigned long)lock_on->projected_proxies,(long)lock_on->selected_proxy[0],(long)lock_on->selected_proxy[1],
                                    unsigned(lock_on->player_depth_plus_50),unsigned(follow_camera.scratch_shift_1f800074),
                                    (unsigned long)follow_camera.packed_trig_substitutions);
                            // Without the lock-on inputs the leases are consumed
                            // alone, still with the source camera words.
                            const auto leases=lock_on_ran?l3::SourcePlayerLeaseResult{lock_on->proxy_status}:
                                g_children.consume_player_leases(g_source_player_gte,source_camera,source_buster_proxy_mask);
                            if(session.frame_counter()%60u==0u)
                                hardware_test_trace("# source_player_leases,frame=%lu,status=%u,projected=%lu,pose=%u,muzzle=%u,profile=L3BP1,camera_owner=80037FB4,projection_owner=8007A4F0+80011F48,Buster_selection=%s",
                                    (unsigned long)session.frame_counter(),unsigned(leases.status),(unsigned long)leases.projected,
                                    unsigned(integer_pose.status),unsigned(muzzle_bound),lock_on_ran?"80034EB8":"NONE");
                        }
                        if(actor_metadata.hit_proxy_rules) {
                            const auto& bank=g_children.hit_proxy_bank();
                            const size_t bank_rows=bank.count;
                            const bool buster_live=g_children.buster_pool().allocated_800989f0!=0;
                            char rows[256];size_t at=0;rows[0]=0;
                            for(size_t r=0;buster_live&&r<bank_rows&&r<8&&at+32<sizeof rows;++r)
                                at+=size_t(std::snprintf(rows+at,sizeof rows-at,"%08lx@%d:%d:%d/%u;",
                                    (unsigned long)bank.records[r].encoded_identity,int(bank.records[r].point[0]),
                                    int(bank.records[r].point[1]),int(bank.records[r].point[2]),unsigned(bank.records[r].encoded_extent)));
                            const auto pairs=g_children.consume_proxy_pairs(actor_metadata.hit_proxy_rules);
                            if(buster_live||pairs.status!=l3::SourceHitProxyStatus::SourceBackedPartial)
                                hardware_test_trace("# source_proxy_pairs,frame=%lu,status=%u,rows=%lu,admitted=%lu,overlapping=%lu,records=%s",
                                    (unsigned long)session.frame_counter(),unsigned(pairs.status),(unsigned long)bank_rows,
                                    (unsigned long)pairs.admitted_pairs,(unsigned long)pairs.overlapping_pairs,rows);
                        }
                        // Pair packets belong to the next original callback.
                        // Retain them; the body deliberately holds until all
                        // hit/reaction/defeat consumers are available.
                        if(g_source_actor_proxy)for(auto& actor:actors.actors)
                            if(actor.source_proxy_bound&&actor.source_behavior)
                                actor.source_behavior->packet_33c=actor.source_proxy_target.packet_00;
                        l3::SourceEffect128Inputs effect_inputs;
                        effect_inputs.audio=&session.source_audio_queue();
                        if(g_actor_rng.admitted()&&!g_source_scene_rng_replay){
                            effect_inputs.rng=&g_actor_rng;effect_inputs.rng_frame=session.frame_counter();
                            effect_inputs.source_generation=session.frame_counter()+1;
                        }
                        effect_inputs.impact82_timers_8008a240=source_buster_profile.impact82_timers_8008a240;
                        const EffectFloorUser floor_user{&session.active_map(),session.map_area_index()};
                        effect_inputs.floor_query=&effect_floor_query;effect_inputs.floor_user=&floor_user;
                        effect_inputs.ebd=&session.active_area().ebd;effect_inputs.references=&refs;
                        const auto effects=g_children.tick_effects(effect_inputs);
                        if(effects.held||effects.released)
                            hardware_test_trace("# effect_tick,frame=%lu,committed=%u,released=%u,held=%u,first_hold=%u,proxy_800341bc_skipped=%u",
                                (unsigned long)session.frame_counter(),unsigned(effects.committed),unsigned(effects.released),
                                unsigned(effects.held),unsigned(effects.first_hold),unsigned(effects.proxies_skipped));
                        // 0x80047228 -> 0x80046B34, then subtype-0x87 pickups.
                        if(source_reward_profile.loaded&&g_actor_rng.admitted()&&!g_source_scene_rng_replay) {
                            for(int n=0;n<8&&g_children.enemy_reward_queue().count;++n) {
                                const auto ex=g_children.expand_next_enemy_reward(source_reward_profile,refs,g_actor_rng,session.frame_counter());
                                if(ex.status!=l3::SourceRewardStatus::SourceBackedPartial)break;
                                hardware_test_trace("# source_reward_expand,frame=%lu,spawned=%u,discarded=%u,pool_full=%u,source=0x80046B34,rng=CANDIDATE_SHARED",
                                    (unsigned long)session.frame_counter(),unsigned(ex.spawned),unsigned(ex.discarded),unsigned(ex.pool_full));
                            }
                            const auto pp=session.player_position();
                            l3::SourceRewardWorld reward_world;reward_world.map=&session.active_map();reward_world.area_index=session.map_area_index();
                            reward_world.player={int16_t(pp.x),int16_t(pp.y),int16_t(pp.z)};
                            reward_world.stats_selector_800c1b6b=int8_t(session.source_stats_selector().value_or(1));
                            reward_world.audio=&session.source_audio_queue();
                            int32_t money=session.source_money_800c1b2c();int16_t hp=int16_t(session.hp());
                            const auto pickups=g_children.tick_reward_pickups(source_reward_profile,refs,g_actor_rng,
                                session.frame_counter(),reward_world,money,hp,int16_t(session.hp_max()));
                            if(pickups.collected)session.apply_source_reward_collection(money,hp);
                            if(pickups.collected||pickups.released||(pickups.updated&&session.frame_counter()%15u==0u))
                            {
                                // First live pickup's +38/3A/3C and state, for placement checks.
                                int px=0,py=0,pz=0,pst=-1;
                                for(const auto& e:g_children.effect_pool().slots)if(e[0]&&e[2]==0x87){
                                    px=int16_t(uint16_t(e[0x38]|(e[0x39]<<8)));py=int16_t(uint16_t(e[0x3a]|(e[0x3b]<<8)));
                                    pz=int16_t(uint16_t(e[0x3c]|(e[0x3d]<<8)));pst=e[8];break;}
                                hardware_test_trace("# source_reward_pickups,frame=%lu,updated=%u,held=%u,collected=%u,released=%u,money=%ld,hp=%u,money_awarded=%ld,energy_awarded=%ld,first=%d:%d:%d,state=%d,player=%d:%d:%d",
                                    (unsigned long)session.frame_counter(),unsigned(pickups.updated),unsigned(pickups.held),unsigned(pickups.collected),
                                    unsigned(pickups.released),(long)session.source_money_800c1b2c(),unsigned(session.hp()),
                                    (long)pickups.money_awarded,(long)pickups.energy_awarded,px,py,pz,pst,
                                    int(reward_world.player[0]),int(reward_world.player[1]),int(reward_world.player[2]));
                            }
                        }
                        if((effects.committed||effects.held) && session.frame_counter()%60u==0u)
                            hardware_test_trace("# source_effects,frame=%lu,considered=%lu,committed=%lu,held=%lu,retail_playback=false",
                                (unsigned long)session.frame_counter(),(unsigned long)(effects.committed+effects.held),
                                (unsigned long)effects.committed,(unsigned long)effects.held);
                        g_children.consume_pending_releases();
                    } else (void)l3::tick_imported_actor_request0(actors);
                }
                if (retail_animation_requested()) (void)l3::runtime_animation_finish(animation,player_track,session);
                if((g_source_loop_replay||g_source_scene_rng_replay)&&session.source_recorded_scene_admitted())
                    (void)session.service_source_main_loop_tail_80011ecc();
                else if(g_new_game_opening) {
                    // 0x1F800002: main-loop counter, +1 per loop at 0x80011ECC.
                    // Its value depends on boot/title time; the phase-6 shake
                    // (0x8010102C, bit 1) reads it. Bound once when phase 6
                    // begins, to the oracle's 657 there (counter = 657 +
                    // event+10 in record 0, 2943 + event+10 in record 10). CANDIDATE.
                    if(session.source_event_phase6_context().scratch_half_1f800002)
                        (void)session.service_source_main_loop_tail_80011ecc();
                    else if(session.source_event_work()&&session.source_event_work()->phase04()==6)
                        session.bind_source_main_loop_half_snapshot_1f800002(657);
                }
                // 0x8001A110 runs after the main update (0x80011E78): every queued
                // effect request keys its SPU voices, then the queue resets.
                // Handler-1 records (sequenced music) dispatch inside the same
                // 0x8001A110 pass; the effect consumer below resets the queue.
                const size_t music_records=music.consume(session.source_audio_queue());
                if(music_records)
                    hardware_test_trace("# source_music,frame=%lu,records=%lu,slot0=%d:%u,volume=%u,source=0x8001AC58",
                        (unsigned long)session.frame_counter(),(unsigned long)music_records,int(music.player().slot(0).access),
                        unsigned(music.player().slot(0).request),unsigned(music.player().volume_ad152()));
                if(sfx.ready()){
                    const auto& work=session.compat_player().bytes;
                    l3::SourceSoundListener listener;
                    listener.x=int16_t(uint16_t(work[0x14]|work[0x15]<<8));listener.z=int16_t(uint16_t(work[0x18]|work[0x19]<<8));
                    listener.heading=uint16_t(work[0x56]|work[0x57]<<8);
                    char ids[64];size_t at=0;ids[0]=0;
                    const auto& queue=session.source_audio_queue();
                    for(size_t i=0;i<queue.count&&at<56;++i)
                        at+=size_t(std::snprintf(ids+at,sizeof(ids)-at,"%x;",unsigned(queue.records[i].raw[2]|queue.records[i].raw[3]<<8)));
                    const auto consumed=sfx.consume(session.source_audio_queue(),listener);
                    if(consumed.key_ons||consumed.unknown||consumed.rejected)
                        hardware_test_trace("# source_sfx,frame=%lu,ids=%s,key_ons=%lu,unknown=%lu,rejected=%lu,listener=%d:%d:%u,source=0x8001A110",
                            (unsigned long)session.frame_counter(),ids,(unsigned long)consumed.key_ons,(unsigned long)consumed.unknown,
                            (unsigned long)consumed.rejected,int(listener.x),int(listener.z),unsigned(listener.heading));
                    sfx.tick(44100u/30u);
                } else l3::finish_source_audio_queue_batch_8001a1d0(session.source_audio_queue());
            }
            hardware_test_clock_event(gameplay_clock);
            // An explicit native presentation scheduler pass, independent of
            // catch-up movement ticks. Original-vs-native cadence is unproven.
            // The post-win events (3/2) own fades in every boot mode.
            const bool post_win_fades=session.source_post_win_event().active||
                session.source_fade_callback_state().running||session.source_fade_intents().count;
            if((g_source_event_boot||post_win_fades||g_game_over.active)&&use_uv_renderer()&&!ui_focus) {
                const auto fade=session.service_source_fade_scheduler();
                if(fade.committed||session.source_fade_callback_state().running) {
                    const auto image=session.source_fade_presentation();
                    hardware_test_trace("# source_fade_callback,frame=%lu,status=%u,committed=%u,ack=%u,running=%u,iterations=%lu,terminated=%u,presentation=%u,grayscale=%u,native_scheduler_pass=true,cadence=SOURCE_BACKED_PARTIAL",
                        (unsigned long)session.frame_counter(),unsigned(fade.status),unsigned(fade.committed),
                        unsigned(fade.native_scheduler_acknowledged),unsigned(session.source_fade_callback_state().running),
                        (unsigned long)session.source_fade_callback_state().committed_iterations,
                        unsigned(fade.source_callback_terminated),unsigned(image.status),unsigned(image.grayscale));
                }
            }
            mml_diag_phase(&g_runtime_diag,MML_PHASE_UPDATE,static_cast<uint32_t>((svcGetSystemTick()-update_start)/CPU_TICKS_PER_USEC));
            g_frame_split.update+=svcGetSystemTick()-update_start;

            const auto cell_position=session.player_position();
            if(l3::runtime_map_find_cell(session.active_map(),session.map_area_index(),cell_position.x,cell_position.z)) last_valid=cell_position;
            else (void)session.recover_player_position_diagnostic(last_valid);

            const auto pp=session.player_position();
            auto inspection_position=pp;auto inspection_yaw=session.player_yaw();
            bool inspect_scene_actor=false;
            // Explicit diagnostic proof view only. Keep source camera mode
            // untouched; this does not publish player wrapper stores, move the
            // actor or establish retail camera/lifecycle parity.
            if(g_hardware_scene_draw==HardwareSceneDraw::All&&g_source_scene_actor40_only&&!g_source_scene_camera&&scene_actor40&&scene_actor40_pose_ready&&
               session.source_event_phase5_resources().resident_in(session.active_area().ebd)) {
                const auto& work=session.source_event_phase5_context().pool40.slots[0];
                bool known=true;for(size_t offset=20;offset<26;++offset)known&=work.known[offset]!=0;
                known&=work.known[86]!=0&&work.known[87]!=0;
                if(known) {
                    const auto half=[&](size_t offset){const auto bits=uint16_t(work.raw[offset])|(uint16_t(work.raw[offset+1])<<8);return int32_t(bits<32768?int32_t(bits):int32_t(bits)-65536);};
                    inspection_position={half(20),half(22),half(24)};inspection_yaw=uint16_t(half(86))&0xfffu;inspect_scene_actor=true;
                }
            }
            auto camera=l3::frontend_follow_camera(
                l3::frontend_world_point(float(inspection_position.x),float(inspection_position.y),float(inspection_position.z)),
                inspection_yaw,g_view_settings);
            // 0.0.15.9: the original follow camera (0x80038894 eye and look-at)
            // replaces the rigid native follow whenever gameplay owns the view.
            const auto& source_follow=session.source_gameplay_camera();
            const bool source_follow_view=!inspect_scene_actor&&source_follow.initialized&&
                source_follow.follow_frames_80098668>0&&session.camera().owner==l3::RuntimeCameraOwner::Gameplay;
            if(source_follow_view) {
                camera.eye=l3::frontend_world_point(float(source_follow.eye_800a39f0[0]),
                    float(source_follow.eye_800a39f0[1]),float(source_follow.eye_800a39f0[2]));
                camera.target=l3::frontend_world_point(float(source_follow.target_800a39a0[0]),
                    float(source_follow.target_800a39a0[1]),float(source_follow.target_800a39a0[2]));
                if(session.frame_counter()%120u==0u)
                    hardware_test_trace("# source_follow_camera,frame=%lu,eye=%ld,%ld,%ld,target=%ld,%ld,%ld,yaw=%ld,distance=%ld,unsupported_eye_tests=%lu,source=0x80038894",
                        (unsigned long)session.frame_counter(),(long)source_follow.eye_800a39f0[0],(long)source_follow.eye_800a39f0[1],
                        (long)source_follow.eye_800a39f0[2],(long)source_follow.target_800a39a0[0],(long)source_follow.target_800a39a0[1],
                        (long)source_follow.target_800a39a0[2],(long)(source_follow.yaw_800a3968&0xfff),(long)source_follow.distance_800a3964,
                        (unsigned long)source_follow.unsupported_eye_tests);
            }
            if(inspect_scene_actor&&session.frame_counter()%60u==0u)
                hardware_test_trace("# source_actor40_inspection_camera,frame=%lu,x=%ld,y=%ld,z=%ld,camera=FRONTEND_DIAGNOSTIC,retail_camera=false,source_actor_moved=false",
                    (unsigned long)session.frame_counter(),(long)inspection_position.x,(long)inspection_position.y,(long)inspection_position.z);
            const C3D_FVec eye=FVec3_New(camera.eye.x,camera.eye.y,camera.eye.z);
            const C3D_FVec at=FVec3_New(camera.target.x,camera.target.y,camera.target.z);
            const C3D_FVec up=FVec3_New(0.0f,1.0f,0.0f);
            C3D_Mtx view{};Mtx_LookAt(&view,eye,at,up,false);
            C3D_Mtx frame_projection=g_projection;
            bool source_camera_bound=false;
            if(g_palette_c0&&g_palette_buffer.changed_rows){recolour_runtime_palette_pages(g_palette_buffer.changed_rows);g_palette_buffer.changed_rows=0;}
            g_scene_view_frame.reset();
            if(g_source_event_boot&&g_source_scene_camera&&use_uv_renderer()&&actor_metadata.scene_view&&
               session.source_event_phase5_resources().resident_in(session.active_area().ebd)) {
                (void)session.apply_source_scene_tracked_camera_target();
                auto source_view=l3::produce_source_scene_view_8001e550({&*actor_metadata.scene_view,&refs,
                    &session.source_event_phase5_context(),&session.source_event_phase6_context(),
                    session.source_event_phase5_resources().resident_in(session.active_area().ebd)});
                if(source_view.frame&&(source_view.frame->center_x_pixels!=200.f||source_view.frame->center_y_pixels!=120.f)) {
                    source_view.status=l3::SourceSceneViewStatus::UnsupportedOptics;source_view.frame.reset();
                }
                g_scene_view_frame=source_view.frame;
                if(source_view.frame) {
                    const auto& f=*source_view.frame;
                    for(size_t row=0;row<4;++row)view.r[row]=FVec4_New(f.native_view_row_major[row*4],
                        f.native_view_row_major[row*4+1],f.native_view_row_major[row*4+2],f.native_view_row_major[row*4+3]);
                    Mtx_PerspTilt(&frame_projection,C3D_AngleFromDegrees(f.vertical_fov_degrees),
                        l3::kFrontendAspect,l3::kFrontendNear,l3::kFrontendFar,false);
                    source_camera_bound=true;
                }
                if(unsigned(source_view.status)!=last_source_view_status||session.frame_counter()%60u==0u) {
                    last_source_view_status=unsigned(source_view.status);
                    hardware_test_trace("# source_scene_view,frame=%lu,status=%u,bound=%u,missing_camera_offset=%u,focal_pixels=%.1f,source_window=320x240,frontend=400x240,clip=CANDIDATE,unsupported=FRONTEND_DIAGNOSTIC,parity=false",
                        (unsigned long)session.frame_counter(),unsigned(source_view.status),unsigned(source_camera_bound),
                        unsigned(source_view.missing_camera_offset.value_or(0xffffu)),source_view.frame?double(source_view.frame->focal_pixels):0.);
                }
            }


            // Stage events (S5-S9): the event's camera program owns the view
            // while it runs (0x8001EC0C -> 0x8001E550 -> 0x80038324 -> 0x80037FB4),
            // composed with the boot projection.
            g_stage_scene_camera=false;
            if(!source_camera_bound&&!g_source_event_boot&&use_uv_renderer()&&actor_metadata.scene_view&&g_boot_projection) {
                if(const auto v=session.stage_event_camera_view()) {
                    const auto f=l3::compose_source_scene_view_frame(*actor_metadata.scene_view,refs,v->target,v->yaw,v->pitch,
                        v->distance,v->shift,384u,int32_t(160u<<16),int32_t(120u<<16));
                    g_scene_view_frame=f;
                    for(size_t row=0;row<4;++row)view.r[row]=FVec4_New(f.native_view_row_major[row*4],
                        f.native_view_row_major[row*4+1],f.native_view_row_major[row*4+2],f.native_view_row_major[row*4+3]);
                    Mtx_PerspTilt(&frame_projection,C3D_AngleFromDegrees(f.vertical_fov_degrees),
                        l3::kFrontendAspect,l3::kFrontendNear,l3::kFrontendFar,false);
                    source_camera_bound=true;g_stage_scene_camera=true;
                    if(session.frame_counter()%60u==0u)
                        hardware_test_trace("# stage_scene_camera,frame=%lu,event=%u,pc=%lu,tracked=%u,target=%ld/%ld/%ld,yaw=%d,pitch=%d,distance=%d,shift=%u",
                            (unsigned long)session.frame_counter(),unsigned(session.st03_event8().event),(unsigned long)session.st03_event8().camera.pc,
                            unsigned(session.st03_event8().camera.tracked),(long)v->target[0],(long)v->target[1],(long)v->target[2],
                            int(v->yaw),int(v->pitch),int(v->distance),unsigned(v->shift));
                }
            }

            // 0.0.15.8: door objects swap IDX descriptors (0x8003AC24); show
            // the live descriptor without rebuilding the area. The door-leaf
            // rotation of state 2 (0x801126DC) is UNKNOWN/unported, so the
            // slab switches at the IDX write.
            if(session.idx_descriptor_generation()!=g_terrain_patch_generation){
                patch_terrain_descriptors(session.active_map(),render,g_current_area);
                g_terrain_patch_generation=session.idx_descriptor_generation();
            }
            const u64 render_start=svcGetSystemTick();
            // Frame ownership was acquired before resource-changing updates.
            C3D_RenderTargetClear(g_top_target,C3D_CLEAR_ALL,kClearColor,0);
            if(!C3D_FrameDrawOn(g_top_target)){
                submit_gpu_frame();
                throw std::runtime_error("top screen: C3D_FrameDrawOn rejected");
            }
            C3D_BindProgram(&g_shader_program);
            // World vertices are (x, -y, z) and Mtx_LookAt is a rotation, so the
            // LookAt path showed the scene mirrored left-right (facing -z the PS1
            // GTE has screen-right = -x). Negate camera-space x to restore the
            // GTE's handedness. The source scene view already carries the exact
            // diag(1,-1,-1)*R*diag(1,-1,1) conversion and is left as is.
            if(!source_camera_bound)
                for(auto& row:frame_projection.r)row.x=-row.x;
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,g_u_projection,&frame_projection);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,g_u_model_view,&view);
            g_frame_view=view;g_frame_projection=frame_projection;g_frame_view_mirrored=!source_camera_bound;
            if(g_hardware_scene_draw!=HardwareSceneDraw::PlayerOnly){
                // The original drops back faces at NCLIP; only the gameplay
                // camera has the 0x1F800008 words the face test needs.
                std::optional<l3::TerrainFaceCamera> faces;
                const auto mode=session.active_area().source_render_scratch_75;
                // The camera words use scratch shift 0x1F800074; cooked terrain is unshifted.
                // The area record (0x8011AC54 + area*40) supplies SetFogNear and
                // FarColor for the depth cue (0x800371A0).
                if(source_follow_view&&!source_camera_bound&&mode&&source_follow.scratch_shift_1f800074==0)
                    faces=l3::make_terrain_face_camera(source_follow.camera_1f800008,&session.active_area().flow.setup_blob);
                // Scene views (0x8001E550 -> 0x80038324 -> 0x80037FB4): the same
                // packet path, with the scene's 0x1F800008 words, its projection
                // controls and its 0x1F800074 shift.
                std::optional<l3::SourceGameplayCameraFrame> scene_camera;
                if(!faces&&source_camera_bound&&g_scene_view_frame&&mode){
                    const auto& f=*g_scene_view_frame;
                    scene_camera=l3::source_gameplay_camera_80037fb4(refs,f.target,f.distance,f.yaw,f.pitch,
                        f.source_shift,source_follow.retained_pad_1f8000f2);
                    faces=l3::make_scene_face_camera(scene_camera->camera_1f800008,&session.active_area().flow.setup_blob,
                        g_stage_scene_camera?*g_boot_projection:session.source_event_phase6_context().projection,f.source_shift);
                }
                if(faces&&!scene_camera){faces->lod_1f800074=source_follow.scratch_shift_1f800074;}
                if(faces){
                    // CANDIDATE: the 400-pixel top screen widens the off-screen test like the cell side cut.
                    faces->screen_x_min=-40;faces->screen_width=400;}
                // 0x1F80007C: ABE while event byte 0x800C4C48 is 0. An unknown
                // byte keeps the gameplay value (CANDIDATE).
                if(faces&&session.source_event_work()&&session.source_event_work()->known[0])
                    faces->see_through_1f80007c=l3::terrain_see_through_code_1f80007c(session.source_event_work()->raw[0]);
                // 0x800238BC: 0x1F8001C0 is the player's view depth this frame.
                int32_t threshold=l3::kObservedArea1BackFaceThreshold;
                if(faces){
                    const auto& pw=session.compat_player().bytes;
                    const auto rd=[&](size_t o){return int16_t(uint16_t(pw[o]|(pw[o+1]<<8)));};
                    if(const auto d=l3::terrain_view_depth_1f8001c0(*faces,rd(0x14),rd(0x16),rd(0x18)))threshold=*d;
                }
                // 0x80020BB4 per-cell visibility with the same camera.
                static l3::TerrainCellVisibility cells;
                cells.valid=false;
                if(faces&&g_current_area==session.map_area_index()){
                    l3::TerrainCellViewInput cv;
                    if(scene_camera){
                        // 0x80038324 stores the scene target at 0x800A39A0; 0x80037FB4
                        // writes 0x800A3A10 and the eye.
                        const auto& f=*g_scene_view_frame;
                        cv.camera_1f800008=scene_camera->camera_1f800008;
                        cv.translation_1f800030=l3::terrain_cell_translation_1f800030(scene_camera->camera_1f800008,scene_camera->eye_800a39f0);
                        cv.eye_x_1f800028=int16_t(scene_camera->eye_800a39f0[0]);cv.eye_z_1f80002c=int16_t(scene_camera->eye_800a39f0[2]);
                        cv.pitch_800a3a10=scene_camera->rotation_800a3a10[0];cv.yaw_800a3a12=scene_camera->rotation_800a3a10[1];
                        cv.target_x_800a39a0=f.target[0];cv.target_z_800a39a8=f.target[2];cv.lod_1f800074=f.source_shift;
                    }else{
                    cv.camera_1f800008=source_follow.camera_1f800008;
                    cv.translation_1f800030=l3::terrain_cell_translation_1f800030(source_follow.camera_1f800008,source_follow.eye_800a39f0);
                    cv.eye_x_1f800028=int16_t(source_follow.eye_800a39f0[0]);cv.eye_z_1f80002c=int16_t(source_follow.eye_800a39f0[2]);
                    cv.pitch_800a3a10=source_follow.rotation_800a3a10[0];cv.yaw_800a3a12=source_follow.rotation_800a3a10[1];
                    cv.target_x_800a39a0=source_follow.target_800a39a0[0];cv.target_z_800a39a8=source_follow.target_800a39a0[2];
                    cv.lod_1f800074=source_follow.scratch_shift_1f800074;}
                    cv.mode_1f800075=mode.value_or(0);
                    l3::compute_terrain_cell_visibility(session.active_map(),session.map_area_index(),refs,cv,cells);
                }
                // One OT per frame: terrain and the player write packets,
                // drawn after the player (opaque) and after the actors (semi).
                psx_begin_frame();
                // DIAGNOSTIC: diagnostic_shots.txt saves the previous top frame every
                // 240 updates (at most 40) so an unattended run can be looked at.
                {   static int shots=-1;
                    if(shots<0){shots=0;if(FILE* f=std::fopen("sdmc:/3ds/Legends3DS/diagnostic_shots.txt","r")){std::fclose(f);shots=40;}}
                    if(shots>0&&session.frame_counter()%240u==120u){--shots;dump_top_framebuffer("play",session.frame_counter());}
                }
                // 0x80023144 (called before the scene draw): scroll and draw the
                // area's background layers behind everything (OT entries 28+).
                // CANDIDATE: every layer drawn behind the scene (front entries
                // <= 32 too); the 400-px view adds 40 px of columns each side.
                if(g_stage_bg_active&&source_follow_view&&!source_camera_bound){
                    l3::SourceBgCamera cam;
                    cam.eye_x_800a39f0=source_follow.eye_800a39f0[0];cam.eye_z_800a39f8=source_follow.eye_800a39f0[2];
                    const auto prev=g_stage_bg_prev_eye.value_or(std::array<int32_t,2>{{cam.eye_x_800a39f0,cam.eye_z_800a39f8}});
                    cam.prev_x_800a3a00=prev[0];cam.prev_z_800a3a08=prev[1];
                    cam.pitch_800a3a10=int16_t(source_follow.rotation_800a3a10[0]);cam.yaw_800a3a12=int16_t(source_follow.rotation_800a3a10[1]);
                    cam.target_y_800a39a4=source_follow.target_800a39a0[1];
                    cam.rsin_user=&refs;cam.rsin=[](const void* u,int32_t a){return l3::reference_rsin_8007a060(*static_cast<const l3::ReferenceTables*>(u),a);};
                    const auto upd=l3::update_source_bg_layers_80023144(g_stage_bg_layers,&cam,&g_stage_bg_camera_state);
                    g_stage_bg_prev_eye=std::array<int32_t,2>{{cam.eye_x_800a39f0,cam.eye_z_800a39f8}};
                    const auto bg_packets=l3::draw_source_bg_layers_80023144(g_stage_bg_layers,40);
                    const bool xy=g_psx_xy_from_gte;g_psx_xy_from_gte=true;
                    for(auto it=bg_packets.rbegin();it!=bg_packets.rend();++it){   // AddPrim prepends
                        const auto& fp=*it;
                        const uint32_t packet=g_psx_prims.allocate(fp.length,12);
                        for(unsigned k=0;k<fp.length;++k)g_psx_prims.payload(packet)[k]=fp.words[k];
                        float* extra=reinterpret_cast<float*>(g_psx_prims.payload(packet)+fp.length);
                        for(unsigned k=0;k<12;++k)extra[k]=0.f;
                        g_psx_ot.add_prim(g_psx_prims,fp.bucket,packet);
                    }
                    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
                    psx_draw_ot(false,true);
                    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
                    g_psx_xy_from_gte=xy;
                    const auto bg_unresolved=g_psx_stats.unresolved,bg_packets_drawn=g_psx_stats.packets;
                    psx_clear_queue();   // the BG vertices stay valid until the frame is submitted
                    if(session.frame_counter()%120u==0u)
                        hardware_test_trace("# stage_bg,frame=%lu,packets=%lu,drawn=%lu,unresolved=%lu,updated=%u,camera_held=%u,x=%d,y=%d,acc=%ld,source=80022FD4+80023144",
                            (unsigned long)session.frame_counter(),(unsigned long)bg_packets.size(),(unsigned long)bg_packets_drawn,(unsigned long)bg_unresolved,
                            unsigned(upd.updated),unsigned(upd.camera_held),int(g_stage_bg_layers[0].x),int(g_stage_bg_layers[0].y),
                            (long)g_stage_bg_camera_state.accumulator_80098a78);
                }
                g_psx_camera = faces;
                g_psx_far_1f800006 = session.source_event_phase6_context().half_1f800006;
                g_psx_tr_1f800030.reset();
                if(faces)g_psx_tr_1f800030=scene_camera
                    ?l3::terrain_cell_translation_1f800030(scene_camera->camera_1f800008,scene_camera->eye_800a39f0)
                    :l3::terrain_cell_translation_1f800030(source_follow.camera_1f800008,source_follow.eye_800a39f0);
                const u64 terrain_start=svcGetSystemTick();
                draw_terrain(faces?&*faces:nullptr,mode.value_or(0),threshold,&cells);
                g_frame_split.terrain+=svcGetSystemTick()-terrain_start;
                g_models_start=svcGetSystemTick();   // closed at the OT flush
                // Every 10th frame while see-through faces exist, so short views are not missed.
                if(session.frame_counter()%120u==0u||(g_terrain_face_stats.see_through&&session.frame_counter()%10u==0u))
                    hardware_test_trace("# terrain_faces,frame=%lu,classified=%u,mode75=%d,drawn=%lu,black=%lu,skipped=%lu,unsupported=%lu,unclassified_batches=%lu,threshold=%d,depth_cued=%lu,ramped=%lu,ramp_words=%lu,fog=%u,cells=%u,cell_culled=%lu,idx_visible=%lu,neg_visible=%lu,see_through=%lu,see_through_held=%lu,off_screen=%lu,lod=%lu/%lu/%lu,gp0_prev_frame=1,gp0_packets=%lu,gp0_opaque=%lu,gp0_semi=%lu,gp0_runs=%lu,gp0_unresolved=%lu,gp0_chained=%lu,gp0_subdivide_3d=%lu,gp0_subdivided=%lu,gp0_negative=%lu,gp0_negative_tri=%lu,gp0_negative_3d=%lu,gp0_negative_near=%lu,gp0_near_stream_end=%lu,gp0_unfitted_ramp=%lu,gp0_actor=%lu,gp0_actor_culled=%lu,gp0_actor_3d=%lu,gp0_class20=%lu,gp0_e0_meshes=%lu,gp0_xy_error_px=%.2f,source=NCLIP_80025900+DPCS+RAMP+CELLS_80021834+ABE_1F80007C+LOD_800267AC+GP0_80026158+NEG_80021B14+NEAR_8002235C",
                        (unsigned long)session.frame_counter(),unsigned(faces.has_value()),mode?int(*mode):-1,
                        (unsigned long)g_terrain_face_stats.drawn,(unsigned long)g_terrain_face_stats.black,
                        (unsigned long)g_terrain_face_stats.skipped,(unsigned long)g_terrain_face_stats.unsupported,
                        (unsigned long)g_terrain_face_stats.batches_unclassified,int(threshold),
                        (unsigned long)g_terrain_face_stats.depth_cued,(unsigned long)g_terrain_face_stats.ramped,
                        (unsigned long)g_terrain_ramp.size(),unsigned(faces&&faces->far_color.has_value()),
                        unsigned(cells.valid),(unsigned long)g_terrain_face_stats.cell_culled,
                        (unsigned long)cells.positive_cells,(unsigned long)cells.negative_cells,
                        (unsigned long)g_terrain_face_stats.see_through,(unsigned long)g_terrain_see_through_held,
                        (unsigned long)g_terrain_face_stats.off_screen,(unsigned long)g_terrain_face_stats.lod[0],
                        (unsigned long)g_terrain_face_stats.lod[1],(unsigned long)g_terrain_face_stats.lod[2],
                        (unsigned long)g_psx_last_stats.packets,(unsigned long)g_psx_last_stats.opaque,(unsigned long)g_psx_last_stats.semi,
                        (unsigned long)g_psx_last_stats.runs,(unsigned long)g_psx_last_stats.unresolved,(unsigned long)g_psx_last_stats.chained,
                        (unsigned long)g_psx_last_stats.subdivide_fallback,(unsigned long)g_psx_last_stats.subdivided,
                        (unsigned long)g_psx_last_stats.negative,(unsigned long)g_psx_last_stats.negative_triangles,(unsigned long)g_psx_last_stats.negative_3d,
                        (unsigned long)g_psx_last_stats.negative_near,(unsigned long)g_psx_last_stats.near_stream_end,
                        (unsigned long)g_psx_last_stats.unfitted_ramp,(unsigned long)g_psx_last_stats.actor_packets,
                        (unsigned long)g_psx_last_stats.actor_culled,(unsigned long)g_psx_last_stats.actor_unsupported,
                        (unsigned long)g_psx_last_stats.class20_actors,(unsigned long)g_psx_last_stats.e0_meshes,
                        double(g_psx_last_stats.max_xy_error_px));
            }
            // Independent renderer proof filter. A mixed gameplay/scene image
            // cannot prove which imported owner is visible. It defaults OFF and
            // never acknowledges an original player/actor lifecycle operation.
            const bool isolate_scene_actor=g_source_scene_actor40_only&&g_source_scene_actor40&&
                use_uv_renderer()&&scene_actor40&&scene_actor40_prefix_ready&&scene_actor40_pose_ready&&
                session.source_event_phase5_resources().resident_in(session.active_area().ebd);
            // Event 1 phase 1 clears player byte0 bits 0/1 (0x80101138) and
            // phase 7 sets bit 0 again; in between only the scene's class-40
            // Mega Man is drawn (oracle: byte0 = 0 through the scene, 3 at
            // control). Which of the two bits gates the draw: CANDIDATE.
            const bool opening_hides_player=g_new_game_opening&&session.source_event_work()&&
                session.source_event_work()->active00()&&(session.compat_player().bytes[0]&3u)==0;
            // ST03 event 8 scene 2 states 0..3 hide the player (+0 &= ~2, +0xBD |= 0x40) and show
            // it again (+0 |= 2). +0 bit 1 is the draw-list bit of every work (STAGE_LOADING.md);
            // the port keys on the pair so plain gameplay, which does not keep bit 1, is unaffected.
            const bool scene_hides_player=(session.compat_player().bytes[0xBD]&0x40u)&&!(session.compat_player().bytes[0]&2u);
            const bool draw_legacy_player=!isolate_scene_actor&&!opening_hides_player&&!scene_hides_player&&
                g_hardware_scene_draw!=HardwareSceneDraw::TerrainOnly;
            {   // Area entry (0x8001F3C8): the stage's 0x800B55FE store, then 0x8001F4DC; 0x8002786C picks the set.
                const int key=int(session.stage())*256+int(session.map_area_index());
                if(key!=arm_area_key){
                    arm_area_key=key;
                    const uint8_t set=l3::source_area_entry_arm_set(session.stage(),uint8_t(session.map_area_index()),0,   // 0x800C1B62 = 0 (CANDIDATE)
                        [&](uint16_t f){return session.story_flag(f);},arm_loadout);
                    const bool swap=set0_cooked&&set!=active_arm_set&&(set==0||set==2);
                    if(swap){
                        // Keep the live head primitives (face UV state) across the swap.
                        size_t a=0,b=0;
                        const auto head=uint8_t(l3::PlayerComponentSlot::Head);
                        while(a<local_visuals.size()&&b<other_visuals.size()){
                            if(local_visuals[a].component_slot!=head){++a;continue;}
                            if(other_visuals[b].component_slot!=head){++b;continue;}
                            other_visuals[b++]=local_visuals[a++];
                        }
                        std::swap(local_visuals,other_visuals);active_arm_set=set;
                    }
                    hardware_test_trace("# arm_set,frame=%lu,stage=%u,area=%u,mode_44e=%d,sel170=%u,sel171=%u,set=%u,drawn_set=%u,source=8001F4DC+8002786C",
                        (unsigned long)session.frame_counter(),unsigned(session.stage()),unsigned(session.map_area_index()),int(arm_loadout.arm_mode_44e),
                        unsigned(arm_loadout.selection_170),unsigned(arm_loadout.selection_171),unsigned(set),unsigned(active_arm_set));
                }
            }
            const u64 player_start=svcGetSystemTick();
            if(draw_legacy_player) {
                if (use_uv_renderer())
                    draw_player_uv(local_visuals,player_material_words,player_pose_storage,skeleton,fallback_action,animation,player_track,refs,session,
                        l3::source_overlay_frame(session.compat_player(),fire_overlay,fire_banks));
                else draw_player_0143(local_visuals,skeleton,fallback_action,refs,session);
            }
            if(session.frame_counter()%60u==0u&&scene_actor40)
                hardware_test_trace("# source_actor40_visibility_filter,frame=%lu,isolate_selected=%u,legacy_player_drawn=%u,retail_actor_identity=UNKNOWN",
                    (unsigned long)session.frame_counter(),unsigned(g_source_scene_actor40_only),unsigned(draw_legacy_player));
            const u64 actors_start=svcGetSystemTick();g_frame_split.player+=actors_start-player_start;
            if (use_uv_renderer()&&g_hardware_scene_draw==HardwareSceneDraw::All) draw_imported_actors_uv(actors);
            if(session.stage()==5&&session.frame_counter()%60u==0u){
                // S8a: event 0x0C's actors (slot: action/phase/request, position).
                char buf[200];size_t at=0;const auto& acts=session.st05_actors();const auto& objs=session.st03_objects();
                for(size_t i=0;i<acts.size()&&at+40<sizeof(buf);++i)if(acts[i]&&objs[i].w.live)
                    at+=size_t(std::snprintf(buf+at,sizeof(buf)-at,"%lu:%u/%u/%u@%d:%d;",(unsigned long)i,unsigned(objs[i].w.state_09),
                        unsigned(acts[i]->phase_0a),unsigned(acts[i]->request_ac),int(objs[i].w.raw_14[0]),int(objs[i].w.raw_14[2])));
                if(at)hardware_test_trace("# st05_actors,frame=%lu,%s",(unsigned long)session.frame_counter(),buf);
                // S8d: the pole Tron and the dog (slot:+8/+9 or +0x0A@x:z), the actors' busy byte.
                at=0;const auto& trs=session.st05_pole_trons();const auto& dogs=session.st05_dogs();
                for(size_t i=0;i<objs.size()&&at+40<sizeof(buf);++i){
                    if(trs[i]&&objs[i].w.live)at+=size_t(std::snprintf(buf+at,sizeof(buf)-at,"tron%lu:%u/%u@%d:%d;",(unsigned long)i,
                        unsigned(trs[i]->state_08),unsigned(trs[i]->talk_0a),int(objs[i].w.raw_14[0]),int(objs[i].w.raw_14[2])));
                    if(dogs[i]&&objs[i].w.live)at+=size_t(std::snprintf(buf+at,sizeof(buf)-at,"dog%lu:%u/%u@%d:%d;",(unsigned long)i,
                        unsigned(dogs[i]->state_08),unsigned(dogs[i]->step_09),int(objs[i].w.raw_14[0]),int(objs[i].w.raw_14[2])));
                }
                if(at)hardware_test_trace("# st05_s8d,frame=%lu,busy=%u,%s",(unsigned long)session.frame_counter(),unsigned(session.st05_event_busy()),buf);
            }
            if(session.stage()==3||session.stage()==5||session.stage()==6||session.stage()==9){
                static uint8_t last_state=0xFF;static bool last_active=false;
                const auto& e8=session.st03_event8();const auto& s8=session.st03_event8_step();
                if(e8.state!=last_state||e8.active!=last_active||s8.message_count||s8.flag_set){
                    hardware_test_trace("# st03_event8,event=%u,frame=%lu,active=%u,scene=%u,state=%u,record=%lu,message=%u,flag=%d,skipped=%u,ended=%u,set=%d,pos=%d/%d/%d",
                        unsigned(e8.event),(unsigned long)session.frame_counter(),unsigned(e8.active),unsigned(e8.scene),unsigned(e8.state),(unsigned long)e8.record,
                        unsigned(s8.message_count?s8.messages[0]:0),s8.flag_set?int(*s8.flag_set):-1,unsigned(s8.skipped),unsigned(s8.ended),
                        session.st03_area1_object_set()?int(*session.st03_area1_object_set()):-1,
                        int(session.player_position().x),int(session.player_position().y),int(session.player_position().z));
                    last_state=e8.state;last_active=e8.active;
                }
                // S6: Roll at the car / Roll and the officer of event 0x61, and the workshop.
                static uint32_t last_s6=0xFFFFFFFFu;
                const auto& a6=session.st03_s6_actors();const auto& ws=session.st03_workshop();
                uint32_t key=uint32_t(ws.active)|(uint32_t(ws.state)<<1)|(uint32_t(ws.sub)<<5)|(uint32_t(e8.record)<<8);
                for(size_t i=0;i<2;++i)key^=(a6[i]?uint32_t(a6[i]->state_08+1):0u)<<(16+8*i);
                if(key!=last_s6){
                    hardware_test_trace("# st03_s6,frame=%lu,actor0=%d,actor1=%d,workshop=%u,ws_state=%u,ws_sub=%u,record=%lu,e9=%u,dialogue=%u,block=%u,pos=%d/%d/%d",
                        (unsigned long)session.frame_counter(),a6[0]?int(a6[0]->state_08):-1,a6[1]?int(a6[1]->state_08):-1,
                        unsigned(ws.active),unsigned(ws.state),unsigned(ws.sub),(unsigned long)e8.record,unsigned(e8.counters.e9),
                        unsigned(session.dialogue().active),unsigned(session.dialogue().ref.block),
                        int(session.player_position().x),int(session.player_position().y),int(session.player_position().z));
                    last_s6=key;
                }
            }
            if(use_uv_renderer()&&g_hardware_scene_draw==HardwareSceneDraw::All&&session.stage()==2){
                uint8_t slots=0;const size_t drawn=draw_st02_event4_actors_uv(session,slots);
                if(session.frame_counter()%60u==0u&&session.source_post_win_event().event==4)
                    hardware_test_trace("# st02_event4_actors,frame=%lu,drawn=%lu,slots=%02x,area=%u",
                        (unsigned long)session.frame_counter(),(unsigned long)drawn,unsigned(slots),unsigned(session.map_area_index()));
            }
            if(session.stage()==3&&session.frame_counter()%120u==0u){
                const auto& dr=session.source_door_result();const auto& pc=session.player_contact();
                const auto& pw=session.compat_player().bytes;
                hardware_test_trace("# player_probe,frame=%lu,area=%u,pos=%d/%d/%d,raw_y=%d,floor=%d,contact=%u,door_query=%u,state=%u/%u",
                    (unsigned long)session.frame_counter(),unsigned(session.map_area_index()),int(session.player_position().x),
                    int(session.player_position().y),int(session.player_position().z),int(int16_t(uint16_t(pw[0x16]|(pw[0x17]<<8)))),
                    pc.floor_y?int(*pc.floor_y):9999,unsigned(pc.status),unsigned(dr.query_status),unsigned(pw[8]),unsigned(pw[9]));
            }
            {   // Door event 0x80050C2C result on change (types 1 / 3 / 8).
                static int door_was=-1;static uint32_t sample_was=0;
                const auto& dr=session.source_door_result();
                const uint32_t sk=dr.sample?(uint32_t(dr.sample->type)<<24)^uint32_t(uint16_t(dr.sample->x))^(uint32_t(uint16_t(dr.sample->z))<<8):0u;
                const int dk=int(dr.status)*16+int(dr.query_status);
                if(dk!=door_was||sk!=sample_was){
                    const auto pp=session.player_position();
                    hardware_test_trace("# door_event,frame=%lu,status=%s,query=%u,type=%d,sample=%d/%d/%d,record=%d,player=%d/%d/%d,heading=%u",
                        (unsigned long)session.frame_counter(),l3::source_door_status_name(dr.status),unsigned(dr.query_status),
                        dr.sample?int(dr.sample->type):-1,dr.sample?int(dr.sample->x):0,dr.sample?int(dr.sample->y):0,dr.sample?int(dr.sample->z):0,
                        dr.aux_record_index?int(*dr.aux_record_index):-1,int(pp.x),int(pp.y),int(pp.z),unsigned(session.player_yaw()));
                    door_was=dk;sample_was=sk;
                }
            }
            if(session.stage()==3||session.stage()==4||session.stage()==5||session.stage()==6||session.stage()==9||session.stage()==0x0C){
                static bool talk_was=false;static std::optional<size_t> target_was;
                const bool talk=session.st03_talk_active();const auto target=session.player_check_npc();
                if(talk!=talk_was||target!=target_was)
                    hardware_test_trace("# st03_npc_talk,frame=%lu,active=%u,target=%d,dialogue=%u,block=%u",
                        (unsigned long)session.frame_counter(),unsigned(talk),target?int(*target):-1,unsigned(session.dialogue().active),unsigned(session.dialogue().ref.block));
                talk_was=talk;target_was=target;
                {   // Data's menu (diagnostic): dialogue block / choice / advance changes
                    static uint32_t dlg_key_was=0xFFFFFFFFu;
                    const auto& dg=session.dialogue();
                    const uint32_t key=(dg.active?1u<<31:0u)|(uint32_t(dg.ref.block)<<16)|(dg.waiting_for_choice?1u<<15:0u)|(uint32_t(dg.choice)<<8)|(dg.waiting_for_advance?1u:0u);
                    if(key!=dlg_key_was){dlg_key_was=key;
                        hardware_test_trace("# st03_dialogue,frame=%lu,active=%u,block=%u,choice_wait=%u,choice=%u,advance_wait=%u,save_screen=%u",
                            (unsigned long)session.frame_counter(),unsigned(dg.active),unsigned(dg.ref.block),unsigned(dg.waiting_for_choice),
                            unsigned(dg.choice),unsigned(dg.waiting_for_advance),unsigned(session.save_screen_active()));}
                }
                // Per-slot behaviour (scene 2 against the oracle): variant, +9, +0x0A, position.
                static std::array<uint32_t,6> obj_was{};
                const auto& objs=session.st03_objects();
                for(size_t i=0;i<6&&i<objs.size();++i){
                    const auto& o=objs[i];
                    const uint32_t key=o.w.live?(1u<<31)|(uint32_t(o.variant)<<24)|(uint32_t(o.w.state_09)<<16)|(o.generic?0u:uint32_t(o.w.sub_0a)<<8)|uint32_t(o.w.state_08):0u;
                    if(key!=obj_was[i])
                        hardware_test_trace("# st03_slot,frame=%lu,slot=%u,live=%u,class=%02x,variant=%u,s8=%u,s9=%u,sub=%u,pos=%d/%d/%d,heading=%u",
                            (unsigned long)session.frame_counter(),unsigned(i),unsigned(o.w.live),unsigned(o.object_class),unsigned(o.variant),
                            unsigned(o.w.state_08),unsigned(o.w.state_09),unsigned(o.w.sub_0a),int(o.w.raw_14[0]),int(o.w.raw_14[1]),int(o.w.raw_14[2]),unsigned(o.w.rot_54[1]));
                    obj_was[i]=key;
                }
            }
            if(use_uv_renderer()&&g_hardware_scene_draw==HardwareSceneDraw::All&&(session.stage()==3||session.stage()==4||session.stage()==5||session.stage()==6||session.stage()==9||session.stage()==0x0C)){
                uint16_t slots=0;const size_t drawn=draw_st03_objects_uv(session,slots);
                if(session.frame_counter()%60u==0u){
                    uint16_t live=0,generic=0,unported=0;
                    const auto& objs=session.st03_objects();const auto& ticks=session.st03_object_ticks();
                    for(size_t i=0;i<objs.size();++i){if(objs[i].w.live)live|=uint16_t(1u<<i);if(objs[i].generic)generic|=uint16_t(1u<<i);
                        if(ticks[i].behaviour_unported||ticks[i].talk_unported)unported|=uint16_t(1u<<i);}
                    hardware_test_trace("# st03_objects,frame=%lu,set=%d,live=%03x,generic=%03x,drawn=%lu,slots=%03x,unported=%03x,area=%u",
                        (unsigned long)session.frame_counter(),session.st03_area1_object_set()?int(*session.st03_area1_object_set()):-1,
                        unsigned(live),unsigned(generic),(unsigned long)drawn,unsigned(slots),unsigned(unported),unsigned(session.map_area_index()));
                }
            }
            const u64 e0_start=svcGetSystemTick();g_frame_split.actors+=e0_start-actors_start;
            if(scene_e0&&(!scene_e0->resident_in(session.active_area().ebd)||!session.source_event_phase5_resources().resident_in(session.active_area().ebd))){scene_e0.reset();release_scene_materials();}
            if(g_hardware_scene_draw==HardwareSceneDraw::All&&scene_actor40&&scene_actor40_prefix_ready&&scene_actor40_pose_ready&&session.source_event_phase5_resources().resident_in(session.active_area().ebd)) {
                const auto count=draw_source_scene_actor40_uv(session,*scene_actor40,refs);
                if(session.frame_counter()%60u==0u){const auto* pose=l3::select_source_scene_actor40_pose(
                        session.source_event_phase5_context().pool40.slots[0],*scene_actor40);
                    hardware_test_trace("# source_actor40_packets,frame=%lu,calls=%lu,culled=%lu,held=%lu,parts=%lu,depth=%lu,reason=%u,actor_packets=%lu,actor_culled=%lu,source=80028F90",
                        (unsigned long)session.frame_counter(),(unsigned long)g_class40_trace.calls,(unsigned long)g_class40_trace.culled,
                        (unsigned long)g_class40_trace.held,(unsigned long)g_class40_trace.parts,(unsigned long)g_class40_trace.depth,
                        unsigned(g_class40_trace.reason),(unsigned long)g_psx_stats.actor_packets,(unsigned long)g_psx_stats.actor_culled);
                    hardware_test_trace("# source_actor40_draw,frame=%lu,parts=%lu,request=%u,record=%u,shade=UNKNOWN,integer_pose=MATCHES_MEASURED_FIELDS,raster=CANDIDATE,retail_parity=false",
                        (unsigned long)session.frame_counter(),(unsigned long)count,
                        pose?unsigned(pose->request):255u,pose?unsigned(pose->record_index):255u);}
            }
            if(scene_e0&&g_hardware_scene_draw==HardwareSceneDraw::All) {
                const auto submitted=draw_source_scene_e0_uv(session,*scene_e0);
                if(session.frame_counter()%60u==0u)
                    hardware_test_trace("# source_scene_E0_draw,frame=%lu,instances=%lu,LOD=8002A160_DEPTH,texture=INITIAL_BATCH_DIAGNOSTIC,source_camera_bound=%u,retail_parity=false",
                        (unsigned long)session.frame_counter(),(unsigned long)submitted,unsigned(source_camera_bound));
            }
            if(g_hardware_scene_draw==HardwareSceneDraw::All){
                const auto e0_objects=draw_source_e0_objects_uv(session);
                const size_t targets=session.e008_objects().empty()?0:e0_objects.drawn;
                if(e0_objects.drawn+e0_objects.held&&session.frame_counter()%60u==0u)
                    hardware_test_trace("# e0_object_material,frame=%lu,drawn=%lu,textured=%lu,held=%lu,passes=%lu,material=ACTOR_AREA_CACHE,shade=UNKNOWN,OT_order=UNKNOWN",
                        (unsigned long)session.frame_counter(),(unsigned long)e0_objects.drawn,(unsigned long)e0_objects.textured_words,
                        (unsigned long)e0_objects.held,(unsigned long)e0_objects.passes);
                if(targets&&session.frame_counter()%30u==0u){
                    char hp[96];size_t at=0;hp[0]=0;
                    for(const auto& o:session.e008_objects())if(o.target&&at<80)
                        at+=size_t(std::snprintf(hp+at,sizeof(hp)-at,"%02x:s%u:hp%u;",unsigned(o.parameter),unsigned(o.state),unsigned(o.hp_0a)));
                    auto& rec=session.e008_hit_targets();
                    hardware_test_trace("# e008_targets,frame=%lu,%s,record0=%08lx,record1=%08lx",
                        (unsigned long)session.frame_counter(),hp,(unsigned long)rec[0].packet_00,(unsigned long)rec[1].packet_00);
                }
                if(targets&&session.frame_counter()%120u==0u)
                    hardware_test_trace("# e008_draw,frame=%lu,drawn=%lu,check_target=%ld,flag608=%u,flag609=%u,flag60e=%u,presentation=FRONTEND_DIAGNOSTIC",
                        (unsigned long)session.frame_counter(),(unsigned long)targets,
                        session.player_check_target()?long(*session.player_check_target()):-1L,
                        unsigned(session.story_flag(0x608)),unsigned(session.story_flag(0x609)),unsigned(session.story_flag(0x60E)));
                if(!session.e005_boxes().empty()&&session.frame_counter()%30u==0u){
                    const auto& box=session.e005_boxes().front();
                    hardware_test_trace("# e005_box,frame=%lu,drawn=%lu,slot=%u,hp=%d,action=%u,released=%u,flag620=%u,flag621=%u,rng=%u,no_random=%u,scale=%ld,color=%08lx",
                        (unsigned long)session.frame_counter(),(unsigned long)e0_objects.drawn,unsigned(box.slot),int(box.object.hp_44),
                        unsigned(box.object.action_09),unsigned(box.object.released),unsigned(session.story_flag(0x620)),unsigned(session.story_flag(0x621)),
                        unsigned(box.rng_status),unsigned(box.reward_without_random),
                        (long)box.object.matrix_scale_18,(unsigned long)box.object.color_40);
                }
            }
            const u64 fx_start=svcGetSystemTick();g_frame_split.e0+=fx_start-e0_start;
            if(g_hardware_scene_draw==HardwareSceneDraw::All){if(use_uv_renderer())draw_projectiles_uv(session);else draw_projectiles_0143(session);}
            if(source_combat_active&&use_uv_renderer()&&g_hardware_scene_draw==HardwareSceneDraw::All) {
                // The CSV "projectiles" column counts the retired candidate
                // projectiles; source Buster shots are reported here instead.
                if(const auto drawn=draw_source_busters_uv(g_children))
                    hardware_test_trace("# source_buster_draw,frame=%lu,drawn=%lu,segment=8003430C_REGISTRATION,presentation=FRONTEND_DIAGNOSTIC",
                        (unsigned long)session.frame_counter(),(unsigned long)drawn);
                const auto passes=draw_source_draw_passes_uv(g_children,session.active_area().ebd,session.map_area_index(),refs);
                (void)draw_source_reward_pickups_uv(g_children,passes.effect.drawn_slots);
                const auto busy=[](const DrawPassStats& d){size_t n=d.sprites+d.meshes+d.held;for(auto u:d.unported)n+=u;return n;};
                if((busy(passes.buster)||busy(passes.class60)||busy(passes.effect))&&session.frame_counter()%10u==0u){
                    const auto un=[](const DrawPassStats& d){return (unsigned long)(d.unported[4]|(d.unported[5]<<8)|(d.unported[6]<<16)|(uint32_t(d.unported[7])<<24));};
                    hardware_test_trace("# draw_pass,frame=%lu,buster=%lu/%lu/%lu,class60=%lu/%lu/%lu,effect=%lu/%lu/%lu,unported_buster=%08lx,unported_class60=%08lx,unported_effect=%08lx,meshes=%lu,source=80029A38+80029B10",
                        (unsigned long)session.frame_counter(),
                        (unsigned long)passes.buster.sprites,(unsigned long)passes.buster.meshes,(unsigned long)passes.buster.held,
                        (unsigned long)passes.class60.sprites,(unsigned long)passes.class60.meshes,(unsigned long)passes.class60.held,
                        (unsigned long)passes.effect.sprites,(unsigned long)passes.effect.meshes,(unsigned long)passes.effect.held,
                        un(passes.buster),un(passes.class60),un(passes.effect),(unsigned long)g_effect_meshes.size());
                }
            }
            // The OT holds terrain, Mega Man, class-20 actors and E0 meshes:
            // opaque packets now, semi-transparent ones in the see-through pass.
            const u64 flush_start=svcGetSystemTick();g_frame_split.fx+=flush_start-fx_start;
            if (g_models_start) { g_frame_split.models+=flush_start-g_models_start; g_models_start=0; }
            if (g_psx_camera) psx_draw_ot(false);
            if(use_uv_renderer()&&g_hardware_scene_draw!=HardwareSceneDraw::PlayerOnly)
                draw_terrain_see_through(frame_projection,view);
            g_frame_split.flush+=svcGetSystemTick()-flush_start;
            const auto scene_overlay=g_source_event_boot&&g_hardware_scene_draw==HardwareSceneDraw::All?session.source_event_scene_overlay():std::nullopt;
            const bool scene_overlay_submitted=scene_overlay&&scene_overlay->subtract_from_scene&&
                scene_overlay->source_function==0x80100614u&&
                draw_source_subtract_uv(scene_overlay->r,scene_overlay->g,scene_overlay->b,
                    scene_overlay->width,scene_overlay->height);
            if(g_game_over.active&&use_uv_renderer())draw_game_over_overlay(g_game_over);
            // A door's fade-out holds black until its load commits; a queued
            // fade keeps the plane until the scheduler takes it.
            if((g_source_event_boot||g_game_over.active||session.source_post_win_event().active||session.source_post_win_handoff()||
                session.source_fade_callback_state().running||session.source_fade_intents().count||session.source_fade_holds_screen())&&
                use_uv_renderer()&&g_hardware_scene_draw==HardwareSceneDraw::All){
                if(const auto* bands=session.source_fade_bands())draw_source_subtract_rows_uv(*bands);
                draw_source_fade_uv(session.source_fade_presentation());
            }
            submit_gpu_frame();
            if(g_render_submissions==0)boot_log(MML_BOOT_FIRST_FRAME,"first 3D GPU submission queued; completion pending");
            ++g_render_submissions;
            if(!g_first_frame_logged || session.frame_counter()%60u==0u)
                hardware_test_trace("# top_gpu_submission,frame=%lu,command_fraction=%.5f,command_capacity_bytes=%lu,renderer=%u,source=completed_submission,physical_parity=false",
                    (unsigned long)session.frame_counter(),double(C3D_GetCmdBufUsage()),
                    (unsigned long)kGpuCommandBufferBytes,unsigned(g_renderer_gate.active));
            if(scene_overlay_submitted) {
                const bool accepted=session.acknowledge_source_event_scene_overlay(scene_overlay->lease);
                if(accepted)++scene_overlay_receipts;
                if(scene_overlay_receipts==1u||session.frame_counter()%60u==0u||!accepted)
                    hardware_test_trace("# source_scene_overlay,frame=%lu,serial=%llu,r=%u,g=%u,b=%u,submitted=1,accepted=%u,source_function=80100614,device_parity=false",
                        (unsigned long)session.frame_counter(),(unsigned long long)scene_overlay->lease.serial,
                        unsigned(scene_overlay->r),unsigned(scene_overlay->g),unsigned(scene_overlay->b),unsigned(accepted));
            }
            // Render timing includes the synchronization wait, not GPU execution time alone.
            mml_diag_phase(&g_runtime_diag,MML_PHASE_RENDER,static_cast<uint32_t>(gpu_wait_us+(svcGetSystemTick()-render_start)/CPU_TICKS_PER_USEC));
            ++g_frame_split.frames;g_frame_split.gpu_wait_us+=gpu_wait_us;g_frame_split.render_cpu+=svcGetSystemTick()-render_start;
            if(session.frame_counter()%120u==0u&&g_frame_split.frames){
                const double n=double(g_frame_split.frames),t=double(CPU_TICKS_PER_USEC);
                hardware_test_trace("# frame_split,frame=%lu,frames=%lu,gpu_wait_us=%.0f,render_cpu_us=%.0f,update_us=%.0f,terrain_us=%.0f,models_us=%.0f,ot_flush_us=%.0f,player_us=%.0f,player_emit_us=%.0f,actors_us=%.0f,e0_us=%.0f,fx_us=%.0f",
                    (unsigned long)session.frame_counter(),(unsigned long)g_frame_split.frames,double(g_frame_split.gpu_wait_us)/n,
                    double(g_frame_split.render_cpu)/t/n,double(g_frame_split.update)/t/n,double(g_frame_split.terrain)/t/n,
                    double(g_frame_split.models)/t/n,double(g_frame_split.flush)/t/n,
                    double(g_frame_split.player)/t/n,double(g_frame_split.player_emit)/t/n,double(g_frame_split.actors)/t/n,double(g_frame_split.e0)/t/n,double(g_frame_split.fx)/t/n);
                g_frame_split={};
            }

            if (!g_first_frame_logged) {
                g_first_frame_logged = true;
                boot_log(MML_BOOT_FIRST_FRAME, "first frame submitted; GPU completion pending");
                boot_log(MML_BOOT_READY, "runtime initialized; first GPU sync pending");
                mockup_hud_init();
                {
                    bool ok=false;
                    try { const auto gauge=read_binary(data_path("materials/hud_gauge.l3ui"));
                          ok=mockup_hud_load_gauge(gauge.data(),gauge.size()); } catch(const std::exception&) {}
                    boot_log(MML_BOOT_DATA, ok?"HUD_GAUGE=1 GAUGE01u life gauge on bottom screen":"HUD_GAUGE=0 hud_gauge.l3ui absent or malformed");
                }
            }
            g_runtime_diag.triangles = g_submitted_vertices/3u;
            g_runtime_diag.linear_bytes = g_owned_linear_bytes;
            g_runtime_diag.texture_bytes = g_owned_texture_bytes;
            g_runtime_diag.texture_count = g_texture_count;
            const u64 ui_start=svcGetSystemTick();
            const auto ui_position=session.player_position();
            // OPTION Map Off (0x800C1B69 = 1) skips the map draw 0x8005DE28;
            // here it blanks the bottom-screen map panel (port placement).
            const auto ui_map=g_option_settings.map_800c1b69?l3::MockupMapView{}:
                l3::make_mockup_map_view(session.active_map(),session.map_area_index(),ui_position.x,ui_position.z,session.player_yaw());
            l3::mockup_map_update_follow(ui_state,ui_map);
            {
                const auto& d=session.dialogue();
                char text[480];size_t n=0;
                if(d.active&&d.source_controls_inline){
                    for(size_t i=0;i<d.visible_glyphs.size()&&n+8<sizeof(text);++i){
                        const uint8_t g=d.visible_glyphs[i];
                        if(g==0x86){text[n++]='\n';continue;}
                        if(const char* icon=l3::mml_glyph_icon(g)){for(const char* p=icon;*p&&n+1<sizeof(text);++p)text[n++]=*p;continue;}
                        const char c=l3::mml_glyph_ascii(g);if(c)text[n++]=c;
                    }
                }
                text[n]=0;
                mockup_hud_set_dialogue(d.active&&d.source_controls_inline,text,
                    d.waiting_for_choice?int(d.choice_targets.size()):0,int(d.choice),d.waiting_for_advance);
            }
            auto ui_status=session.bottom_screen_model();
            g_hud_target.update(actors,session.map_area_index(),ui_status);
            // S11: the mech's +6E / +B0 (4096) on the target gauge for the whole fight (CANDIDATE, like the
            // Area 3 boss: which actor fills the HUD slot at 0x800BBDC0 is not recovered).
            if(const auto& mech=session.st05_mech();mech&&mech->state_08==1){
                ui_status.target_visible=true;ui_status.target_hp_max=uint16_t(int(l3::St05MechClass{}.life8)<<6);
                ui_status.target_hp=uint16_t(std::clamp<int>(mech->life_6e,0,ui_status.target_hp_max));
            }
            ui_status.hud_anim=uint8_t(session.frame_counter()%12u);
            mockup_hud_draw(ui_state,ui_status,ui_map,&g_runtime_diag);
            gfxScreenSwapBuffers(GFX_BOTTOM,false);
            mml_diag_phase(&g_runtime_diag,MML_PHASE_BOTTOM_UI,static_cast<uint32_t>((svcGetSystemTick()-ui_start)/CPU_TICKS_PER_USEC));
            g_runtime_diag.frame_us=static_cast<uint32_t>((svcGetSystemTick()-frame_start)/CPU_TICKS_PER_USEC);
            if(g_runtime_diag.frame_us>g_runtime_diag.loading_spike_us)g_runtime_diag.loading_spike_us=g_runtime_diag.frame_us;
            if(source_xa_requested){
                xa_audio.pump();
                if(session.frame_counter()%60==0&&session.frame_counter()!=last_audio_logged_frame){
                    last_audio_logged_frame=session.frame_counter();const auto observation=xa_audio.observation();
                    hardware_test_trace("# source_xa_playback,frame=%lu,ready=%u,playing=%u,started=%u,failed=%u,played_frames=%llu,sector=%lu,linear=%lu,index=%lu,underruns=%lu,max_read_us=%lu,dropped_dsp_frames=%lu,position_basis=COMPLETED_BUFFERS,retail_parity=false,reason=%s",
                        (unsigned long)session.frame_counter(),unsigned(observation.ready),unsigned(observation.playing),unsigned(observation.ever_started),unsigned(observation.failed),
                        (unsigned long long)observation.played_frames,(unsigned long)xa_audio.stream().sector_for_frame(observation.played_frames),
                        (unsigned long)xa_audio.linear_bytes(),(unsigned long)xa_audio.stream().resident_index_bytes(),(unsigned long)xa_audio.underruns(),
                        (unsigned long)xa_audio.max_read_us(),observation.ready?(unsigned long)ndspGetDroppedFrames():0ul,xa_audio.error());
                }
            }
            music.pump();
            if(music.ready()&&session.frame_counter()%300==0)
                hardware_test_trace("# source_music_state,frame=%lu,playing=%u,request=0x%x,key_ons=%lu,loops=%lu,voices=%lu,errors=%lu,underruns=%lu,reverb=%u:%d",
                    (unsigned long)session.frame_counter(),unsigned(music.player().slot(0).playing),unsigned(music.player().slot(0).request),
                    (unsigned long)music.player().key_ons(),(unsigned long)music.player().loops(),(unsigned long)music.player().sounding_voices(),
                    (unsigned long)music.player().errors(),(unsigned long)music.underruns(),
                    unsigned(music.player().reverb_type()),int(music.player().reverb_out()));
            {   // DIAGNOSTIC (diagnostic_shots.txt present): the top framebuffer every 240 updates,
                // at most 40 shots, so an unattended Azahar run can be looked at afterwards.
                static int shots_enabled=-1;static unsigned shots_taken=0;static uint64_t shots_last=~0ull;
                if(shots_enabled<0){FILE* f=std::fopen("sdmc:/3ds/Legends3DS/diagnostic_shots.txt","r");shots_enabled=f?1:0;if(f)std::fclose(f);}
                const uint64_t fc=session.frame_counter();
                if(shots_enabled==1&&shots_taken<40u&&fc%240u==0u&&fc!=shots_last){
                    shots_last=fc;++shots_taken;dump_top_framebuffer("play",uint32_t(fc));}
            }
            hardware_test_sample(session,g_runtime_diag,frame_start,held,down,g_current_area);
            hardware_test_actor_target_event(session, actors,
                actor_angle_steps ? &*actor_angle_steps : nullptr);
            if(actor_state_fields_requested())hardware_test_actor_state_event(session,actors);
        }
        xa_audio.close();
        hardware_test_area_event("unload_before",g_current_area,0,
            g_package_bytes,g_package_decoded_estimate,g_package_peak_estimate);
        l3::unload_imported_actors(actors);
        scene_e0.reset();
        shutdown_gpu(); gpu_ready=false;
        terrain_materials={}; player_materials={}; render={};
        session.release_inactive_locations();
        hardware_test_area_event("gpu_unloaded",g_current_area,0,
            g_package_bytes,g_package_decoded_estimate,g_package_peak_estimate);
        if(g_return_to_title) {
            // A fresh boot of stage 0 (no arrival, no carry): the title runs and NEW GAME
            // builds a new session, so life, the player work and the flags start over.
            g_return_to_title=false;g_skip_intro_once=true;
            g_stage=0;g_stage_arrival.reset();g_stage_carry.reset();
            g_game_over={};g_game_over_freeze=false;g_game_over_front_end_logged=false;
            g_source_event_boot=g_source_event_boot_config;g_new_game_opening=false;
            g_children.initialize();
            l3::NegativeMaterialTables().swap(g_negative_materials);
            hardware_test_trace("# return_to_title,stage=0");
            goto stage_reload;
        }
        if(g_stage_arrival) {
            g_stage=g_stage_arrival->stage;
            g_children.initialize();
            l3::NegativeMaterialTables().swap(g_negative_materials);
            goto stage_reload;
        }
    } catch(const std::exception& e) {
        consoleInit(GFX_BOTTOM,nullptr);
        boot_fail(0x014B0001u, e.what());
        // Report first: a stuck GPU queue must not hide the error by hanging
        // in resource destruction. Timed-out resources remain owned until exit.
        if(gpu_ready&&!g_gpu_wait_failed){
            try{shutdown_gpu();gpu_ready=false;}
            catch(const std::exception& cleanup_error){boot_log(MML_BOOT_C3D,cleanup_error.what());}
        }
        wait_for_exit_on_error(e.what());
    }
    l3::NegativeMaterialTables().swap(g_negative_materials);
    hardware_test_area_event("cpu_scope_unloaded",g_current_area,0,0,0,0);
    hardware_test_end();
    gfxExit();
    return 0;
}
