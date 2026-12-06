#pragma once
// S8b in stage 6 (docs/research_01516/STAGE_LOADING.md, "S8b map"): the
// plaza's area 0 update 0x80100804, the door guard (class 0x24 v3,
// 0x80111EA8), event 0x0D (0x80101A60, scene 0x80101AF4, controllers
// 0x80123188), City Hall's area 1 update 0x80100924 and event 0x0B
// (0x801012CC). Original addresses are identity tokens.
#include "legends3ds/source_st03_event8.h"
#include <array>
#include <cstdint>
#include <optional>

namespace l3 {

constexpr uint32_t kSt06Event13Timeline = 0x80123130u, kSt06Event13Camera = 0x80123140u;
constexpr uint32_t kSt06Event11HoldTimeline = 0x80122744u, kSt06Event11Timeline = 0x80122754u;
constexpr uint32_t kSt06Event11Spawns = 0x8012271Cu;   // the Mayor (0x25 v0x0B), Barrell (0x14 v0x0B)

// ---- Area updates -----------------------------------------------------------
struct St06Area0Step {
    std::optional<uint8_t> object_set;
    bool guards_to_v3 = false;        // slots 3 / 4: +4 = 3 (slot 3: +3 = 1), +8 = +0x0C = 0
    bool event98_unported = false;    // flag 2 -> event 0x62 (+ flag 0x47; S8c)
    std::optional<uint16_t> flag_set;
    bool start_event13 = false;
};
template <class FlagFn>
St06Area0Step st06_area0_update_80100804(uint8_t& state_04, FlagFn flag) {
    St06Area0Step out;
    switch (state_04) {
    case 0:
        if (flag(0x47)) { out.object_set = 1; state_04 = 255; }
        else if (flag(2)) { out.event98_unported = true; out.flag_set = 0x47; state_04 = 255; }
        else { out.object_set = 0; state_04 = 1; }   // a0 = 2 >> 3 after 0x8001DA58
        break;
    case 1: out.guards_to_v3 = true; state_04 = 2; break;
    case 2: if (flag(0x605)) { out.start_event13 = true; state_04 = 3; } break;
    default: break;
    }
    return out;
}
struct St06Area1Step { bool place_npcs = false; std::optional<uint16_t> flag_set; bool start_event11 = false; };
template <class FlagFn>
St06Area1Step st06_area1_update_80100924(uint8_t& state_04, FlagFn flag) {
    St06Area1Step out;
    if (state_04 != 0) return out;
    state_04 = 255;
    if (flag(44)) return out;
    if (flag(2)) { out.place_npcs = true; return out; }   // 0x801010E4(0x8012271C)
    out.flag_set = 2; out.start_event11 = true;
    return out;
}

// ---- The door guard (class 0x24 v3) -------------------------------------------
struct St06Guard {
    uint8_t phase_0a = 0, request_ac = 0;
    uint16_t flags_348 = 2;          // init: talk on
    int16_t speed_44 = 0;
    uint16_t turn_64 = 0;
    uint16_t head_352 = 0;           // +0x352
};
struct St06GuardInputs {
    uint8_t action_09 = 0, point_0d = 0;
    bool player_targets_me = false;
    bool window_up = false;          // 0x80098A58 & 0x00200000
    bool animation_finished = false;
    int8_t anim_a6 = 0;
    std::array<int16_t,3> self{};
    uint16_t heading = 0;
    const std::array<int32_t,12>* angle_steps = nullptr;
};
struct St06GuardTick {
    bool clear_player_target = false;
    std::optional<uint16_t> flag_set;
    std::optional<int16_t> heading_add, walk;
    std::optional<uint16_t> sound;
};
St06GuardTick step_st06_guard(St06Guard& g, const St06GuardInputs& in) noexcept;

// ---- Event 0x0D (the plaza) -----------------------------------------------------
struct St06Controller { bool live = false; uint8_t kind = 0, state = 0; uint16_t count = 0; };
struct St06ControllerTick {
    std::optional<St03PlayerTarget> player;      // kind 0
    std::optional<uint8_t> player_anim_448;
    std::optional<int16_t> player_heading_add;
    std::array<uint16_t,2> flags_set{}; uint8_t flag_set_count = 0;
    std::array<uint16_t,2> flags_clear{}; uint8_t flag_clear_count = 0;
    std::optional<uint8_t> guard3_action, guard3_point, guard4_action;   // +9 (+0x0A = 0), +0x0D
    std::optional<uint16_t> guard3_heading;      // +0x56
    std::optional<uint8_t> message;
};
St06ControllerTick step_st06_controller(St06Controller& c, const std::array<bool,0x20>& f600, bool window_open) noexcept;

struct St06EventProfile {
    bool loaded13 = false, loaded11 = false;
    SourceSceneTimeline t13, t11hold, t11;
    SourceSceneCameraProgram c13;
    std::array<St03ObjectRecord,2> spawns11{};
};
bool bind_st06_event(const SourceScenePackage& package, St06EventProfile& out);

struct St06EventInputs {
    bool player_ready = false, window_open = false, fade_busy = false, subphase_2 = false, start_pressed = false;
    bool actors_ready = false;   // event 0x0B: both spawned actors' +8 != 0
    bool flag_604 = false;       // event 0x0D state 2
};
struct St06EventStep {
    St03Event8Step base;
    std::array<uint16_t,4> flags_clear{}; uint8_t flag_clear_count = 0;
    bool spawn_controllers = false, stop_controllers = false;
    std::optional<uint8_t> fade;             // 0x80017C30(n)
    std::optional<std::array<uint8_t,2>> area_cut;   // stage, area (0x800C356E / 0x356F)
    bool spawn11 = false, release11 = false, place_npcs = false;
    std::optional<uint8_t> talker;           // event 0x0B +0x0A: 1 = the Mayor, 2 = Barrell (request 8 while a window is up)
};
St06EventStep step_st06_event13_80101af4(St03Event8& ev, const St06EventProfile& p, const St06EventInputs& in) noexcept;
St06EventStep step_st06_event11_801012cc(St03Event8& ev, const St06EventProfile& p, const St06EventInputs& in) noexcept;

} // namespace l3
