#pragma once
// S8a in stage 5 (Uptown; docs/research_01516/STAGE_LOADING.md, "S8"):
// area 0's update 0x80106CCC (first pass) and event 0x0C (0x80105220: scene
// 0 = 0x801052D8, eleven states) with its four event controllers
// (0x8010602C kinds 0..3: 0x8010573C, 0x8010582C, 0x80105944, 0x80105AA8)
// that drive set 0's Tron (class 0x28 v1) and three Servbots (class 0 v5)
// through their +9. The objects' own behaviours are not ported (they set
// 0x619..0x61C; reported). Original addresses are identity tokens.
#include "legends3ds/source_st03_event8.h"
#include <array>
#include <cstdint>
#include <optional>

namespace l3 {

constexpr uint32_t kSt05Event12Timeline = 0x80130184u, kSt05Event12Camera = 0x80130194u;
constexpr uint32_t kSt05SetTable = 0x80130668u;   // 28 sets {count, records}
constexpr std::array<int16_t,3> kSt05Event12Target{{5654, -1, -1408}};   // 0x16160000, 0xFFFF0000, 0xFA800000

// Area 0's update 0x80106CCC, state 0 (once 0x1FF is set). Flag 0x208 -> event
// 0x50 (reported); flag 2 -> set 2 (flag 1: release objects 1 and 2; else the
// Tron/dog trigger 0x801016F0 and state 1, S8d); flag 5 -> set 1; none
// of them -> event 0x0C. 0x80107D68's flag-0x200 effect is reported.
struct St05Area0Step {
    std::optional<uint8_t> object_set;
    std::optional<uint8_t> start_event;
    bool release_objects_1_2 = false;
    bool spawn_tron_dog = false;      // 0x801016F0 + state 1 (S8d: source_st05_s8d.h)
    bool event_unported = false;      // event 0x50
};
template <class FlagFn>
St05Area0Step st05_area0_update_80106ccc(uint8_t& state_04, FlagFn flag) {
    St05Area0Step out;
    if (state_04 != 0) return out;
    state_04 = 255;
    if (flag(0x208)) { out.event_unported = true; return out; }
    if (flag(2)) {
        out.object_set = 2;
        if (flag(1)) out.release_objects_1_2 = true;
        else { out.spawn_tron_dog = true; state_04 = 1; }
        return out;
    }
    if (flag(5)) { out.object_set = 1; return out; }
    out.start_event = 0x0C;
    return out;
}

// The four event controllers (slots 0..3 of 0x80137E18; byte +2 = state,
// halfword +8 = countdown). Each drives object slot k (0x80138038 + 4k).
struct St05Controller {
    bool live = false;
    uint8_t kind = 0, state = 0;
    uint16_t count = 0;
};
struct St05ControllerTick {
    std::optional<uint16_t> flag_clear;   // the trigger it consumed
    std::optional<uint8_t> object_action; // object +9 = n, +0x0A = 0
    bool release_object = false;          // 0x80105E2C(slot)
    bool stop = false;                    // 0x80106074(slot)
    std::optional<uint16_t> flag_set;     // 0x61D / 0x61E
};
St05ControllerTick step_st05_controller(St05Controller& c, const std::array<bool,0x20>& f600) noexcept;   // f600[i] = flag 0x600 + i

struct St05Event12Profile { bool loaded = false; SourceSceneTimeline timeline; SourceSceneCameraProgram camera; };
bool bind_st05_event12(const SourceScenePackage& package, St05Event12Profile& out);

struct St05Event12Inputs {
    bool player_ready = false;   // 0x80042238
    bool subphase_2 = false;     // 0x800C1B11 == 2
    bool window_open = false;    // 0x80098A58 & 0x08000000
    bool cd_busy = false;        // 0x80098788
    bool start_pressed = false;  // 0x8001DE84
};
struct St05Event12Step {
    St03Event8Step base;                     // player target, messages, release, flags, end
    std::array<uint16_t,4> flags_set{}; uint8_t flag_set_count = 0;
    std::array<uint16_t,4> flags_clear{}; uint8_t flag_clear_count = 0;
    bool spawn_controllers = false;          // 0x80106098 + 0x8010602C(k, k), k = 0..3
    bool stop_controllers = false;           // 0x80106074(0..3)
    std::optional<uint8_t> spawn_set;        // 0x80105C18(n)
    bool release_set = false;                // 0x80105D08
    bool skip = false;                       // 0x80053A30, 0x80063BA8, 0x8001D494(0,1,0), 0x8001B314
    std::optional<uint16_t> music_8001d854;  // 0x8001D854(n)
    std::optional<int16_t> word_800ad146;    // 0x800AD146 = n
};
// Scene 0 0x801052D8 (event +6 = state, +0x0C = countdown).
St05Event12Step step_st05_event12_801052d8(St03Event8& ev, const St05Event12Profile& p, const St05Event12Inputs& in) noexcept;

} // namespace l3

namespace l3 {
// ---- Event 0x0C's actors (S8a) ---------------------------------------------
// Tron (class 0x28 v1, 0x80117344: init 0x80117380, tick 0x80117490, actions
// 0x8013183C) and the Servbots (class 0 v5, 0x8010BBC0: init 0x8010BBFC, tick
// 0x8010BD0C, actions 0x80130B08). The controllers write +9; the tick runs
// action +9 with phase +0x0A, then 0x800322A8 on a changed request (+0xAC).
enum class St05ActorKind : uint8_t { Tron, Servbot };
struct St05Actor {
    St05ActorKind kind = St05ActorKind::Tron;
    uint8_t index_03 = 0;      // +3 (the Servbot's point / done flag 0x61A + n)
    uint8_t phase_0a = 0;      // +0x0A
    uint8_t request_ac = 0;    // +0xAC
    uint8_t face_110 = 0;      // +0x110 (Servbot eyes: 7 / 9 / 10)
    int16_t timer_36c = 0;     // +0x36C
    int16_t speed_44 = 0;      // +0x44
    uint16_t turn_64 = 0;      // +0x64
};
struct St05ActorInputs {
    uint8_t action_09 = 0;
    std::array<int16_t,3> self{};
    uint16_t heading = 0;
    uint16_t rand = 0;              // 0x8007FE50 (+0x36A, drawn every tick)
    bool animation_finished = false;   // +0xA7 < 0
    int8_t anim_a6 = 0;             // +0xA6
    const std::array<int32_t,12>* angle_steps = nullptr;
};
struct St05ActorTick {
    std::optional<int16_t> heading_add;
    std::optional<int16_t> walk;          // 0x8002FEA4(work, +0x44, 0, 0)
    std::optional<uint16_t> sound;        // 0x8001A008 273 (Tron) / 0x8001A050 215, 218 (Servbot)
    std::optional<uint16_t> flag_set;     // 0x61A + +3
    bool rand_used = false;
};
St05Actor make_st05_actor(St05ActorKind kind, uint8_t index_03) noexcept;
St05ActorTick step_st05_actor(St05Actor& a, const St05ActorInputs& in) noexcept;
} // namespace l3
