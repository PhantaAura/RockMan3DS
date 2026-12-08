#pragma once
// S9 in ST03 area 2 (docs/research_01516/STAGE_LOADING.md, "S9"): after S8
// (flags 1 and 2), area 2's update 0x80100BF8 starts event 8 scene 3 (the
// Servbot takes the car; flag 0x17) and moves to state 2. With 0x17 the
// area spawns set 12, where Roll (class 5 v2, +3 = 4) sets 0x604 when talked
// to; state 2 then starts event 8 scene 4 (Roll runs off; flags 6 and 0xB).
// Roll v2 in sets 13 / 14 / 15 follows scene 4's temp flag 0x609 and reports
// 0x607 back. Original addresses are identity tokens.
#include <array>
#include <cstdint>
#include <optional>

namespace l3 {

// Area 2 state 2 (0x80100DD0): flag 6 -> state 255; else 0x604 -> clear it,
// 0x8001DDE4(8) with 0x800C4C4C = 4.
struct St03Area2State2Step { std::optional<uint8_t> event8_scene; bool clear_604 = false; };
template <class FlagFn>
St03Area2State2Step st03_area2_state2_80100dd0(uint8_t& state_04, FlagFn flag) {
    St03Area2State2Step out;
    if (state_04 != 2) return out;
    if (flag(6)) { state_04 = 255; return out; }
    if (!flag(0x604)) return out;
    out.clear_604 = true; out.event8_scene = 4;
    return out;
}

// ---- Roll, class 5 variant 2 (0x8010A594; states +8 via 0x80117060) ---------
// State 0 (0x8010A5D0) picks the behaviour +9 by +3 (jump table 0x8010024C):
// 0 -> 0, 1 -> 2, 2 -> 3 (animation 16 at frame 29), 3 -> 4, 4 -> 5. State 1
// (0x8010A788) runs behaviour[+9] (0x8011706C) on the sub-step +0x0A, asks
// for animation +0xAC when it changed, and registers 0x8002C8CC(48, 512) /
// 0x80051B68(1) every tick.
constexpr std::array<int16_t,3> kSt03RollTurnPoint{{5784, -1, 19396}};   // 0x8011709C (behaviour 3)
constexpr std::array<int16_t,3> kSt03RollRunPoint{{6145, -1, 24474}};    // 0x801170A4 (behaviour 4)

struct St03RollV2 {
    uint8_t variant_03 = 0;     // +3 (from the set record)
    uint8_t state_08 = 0, behaviour_09 = 0, sub_0a = 0, byte_0b = 0;
    uint8_t anim_ac = 0, anim_ad = 0;   // +0xAC requested, +0xAD last frame's
    uint16_t turn_step_64 = 0;  // +0x64
    uint16_t word_34c = 0;      // +0x348 + 4 (behaviours 3 / 4 write 70 / 90; reader not traced)
};
struct St03RollV2Inputs {
    bool player_targets_me = false;   // player +0x184 == self (cleared when taken)
    bool window_talking = false;      // 0x80098A58 & 0x00200000 (CANDIDATE: the speaker animation bit)
    bool anim_ended = false;          // +0xA7 < 0
    bool anim_a6_1 = false;           // +0xA6 == 1 (behaviour 4: footstep sound 267)
    bool flag_609 = false;
    int16_t turn_to_point = 0;        // 0x80031BEC(self, point, +0x56, step): behaviour 3 (64) / 4 (80)
    int16_t turn_to_player = 0;       // 0x80031BEC(self, player, +0x56, step +0x64) (behaviour 5)
    int16_t turn_to_player_2048 = 0;  // 0x80031BEC(self, player, +0x56, 2048) (behaviour 5 step 2)
    int32_t dist2_run_point = 0x7FFFFFFF;   // dx * dx + dz * dz to 0x801170A4 after the walk
};
struct St03RollV2Tick {
    std::optional<uint8_t> anim_request;    // 0x800322A8(self, n, frame)
    uint8_t anim_frame = 0;
    bool anim_advance = false;              // 0x80032488 (same animation)
    bool clear_player_target = false;       // player +0x184 = 0
    std::optional<uint16_t> flag_set, flag_clear;
    std::optional<int16_t> heading_add;     // +0x56 = (+0x56 + n) & 0xFFF
    std::optional<uint16_t> heading_set;
    std::optional<int16_t> walk;            // 0x8002FEA4(self, n, 0, 0), then 0x8004B414 (collision)
    std::optional<uint16_t> sound_8001a008;
    bool talk_registered = false;           // 0x8002C8CC(48, 512) when drawn, 0x80051B68(1, -1)
};
St03RollV2Tick step_st03_roll_v2(St03RollV2& r, const St03RollV2Inputs& in) noexcept;

// ---- ST04: Roll, class 5 variant 1 (0x80104B6C; states 0x8010C974) ---------
// Set 3 (ST04 area 0 with flag 6) has her at (-3598,-1,8022). Init 0x80104BA8
// draws her, aims +0x368 + 0x0C at (-3580, 2960) (the north gate), +8 = 1,
// +9 = 0 and sets flag 0xF; state 1 (0x80104CB8) runs behaviour[+9]
// (0x8010C980) and releases her (0x80031824) once +0x368 bit 0 is set.
// Behaviour 0 (0x80104E28): sub 0: 0x80063BC8(+0x14, 2, 0, +0x0C) (an effect,
// reported), speed +0x44 = 448; then each tick turn toward the point at 32,
// walk +0x44, and set bit 0 within sqrt(2048). Footsteps 274 on +0xA6 == 1.
// With player +0x71 negative (untraced) she opens message 0 once.
// The variant-1 column is shared by most ST04 classes (rows 0x8010A528..);
// only class 5 is routed here (CANDIDATE for the others).
constexpr std::array<int16_t,2> kSt04RollGate{{-3580, 2960}};   // 0x80104C40 / 0x80104C48
struct St04RollV1 { uint8_t state_08 = 0, behaviour_09 = 0, sub_0a = 0; int16_t speed_44 = 0; bool done = false, message_shown = false; };
struct St04RollV1Inputs {
    int16_t turn_to_gate = 0;          // 0x80031BEC(self, gate, +0x56, 32)
    int32_t dist2_gate = 0x7FFFFFFF;   // after this tick's walk
    bool anim_a6_1 = false;
    bool player_71_negative = false;   // player +0x71 < 0 (CANDIDATE: false in the runtime)
};
struct St04RollV1Tick {
    std::optional<uint16_t> flag_set;
    std::optional<uint8_t> anim_request;   // init: 0x800322A8(self, 2, 0) (the run)
    bool effect_80063bc8 = false;
    std::optional<int16_t> heading_add, walk;
    std::optional<uint16_t> sound_8001a008;
    std::optional<uint8_t> message;
    bool released = false;             // 0x80031824
};
St04RollV1Tick step_st04_roll_v1(St04RollV1& r, const St04RollV1Inputs& in) noexcept;

} // namespace l3
