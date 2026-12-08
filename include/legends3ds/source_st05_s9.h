#pragma once
// S9 in ST05 area 1 (docs/research_01516/STAGE_LOADING.md, "S9"): Roll stays
// with the police, Mega Man runs in, the Servbots ("We're the Bonnes!") and
// MISSION START. Area 1's update 0x80106E38 starts event 0x0E (handler
// 0x80103A58) scene 1 (0x80103B10, states 0x801000CC). The scene installs
// tasks (0x80137E18: 8 x 12 bytes, +0 active, +2 state, +4 function, +8
// count; 0x8010602C(slot, n) from table 0x80130638, 0x80106074 stops one,
// 0x80106098 clears all) that the handler runs after the scene, slots 0..7 in
// order. The tasks talk to each other through temp flags 0x607..0x60F, so
// they read and write the story flags directly (St05Event14Flags).
// Scene objects are *(0x80138038 + 4 * i) (ST05's set objects, as ST03's
// 0x8011CB30). Original addresses are identity tokens.
#include "legends3ds/source_st03_event8.h"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>

namespace l3 {

constexpr uint32_t kSt05Event14Timeline = 0x80130224u, kSt05Event14Camera = 0x801302ACu;   // scene 1
constexpr uint32_t kSt05Event14RecordCallback = 0x80105BF0u;   // 0x8001EC0C + 0x8001F070

// Area 1 (0x80106E38) states 0 / 1; states 2..5 are S10 and reported.
struct St05Area1Step {
    std::optional<uint8_t> event14_scene;   // 0x8001DDE4(14) with 0x800C4C4C = scene
    bool door_row_14 = false;               // 0x8001E4C4(0x801309B4, 0x80130A2C)
    bool call_80107cec = false, map_write_8003ac9c = false;   // reported, not run
    bool s10_unported = false;
};
template <class FlagFn>
St05Area1Step st05_area1_80106e38(uint8_t& state_04, FlagFn flag) {
    St05Area1Step out;
    switch (state_04) {
    case 0:
        out.map_write_8003ac9c = true;
        if (flag(89)) { state_04 = 5; out.s10_unported = true; break; }
        if (flag(9)) { state_04 = 3; out.s10_unported = true; break; }
        out.event14_scene = 1; out.door_row_14 = true; out.call_80107cec = true; state_04 = 1;
        break;
    case 1:
        if (!flag(0x611)) break;
        out.event14_scene = 2; state_04 = 2;   // scene 2 is S10 (not ported)
        break;
    default: if (state_04 != 255) out.s10_unported = true; break;
    }
    return out;
}

struct St05Event14Profile { bool loaded = false; SourceSceneTimeline timeline; SourceSceneCameraProgram camera; };
bool bind_st05_event14(const SourceScenePackage& package, St05Event14Profile& out);

struct St05Event14Task { bool active = false; uint8_t fn = 0, state = 0; uint16_t count = 0; };
struct St05Event14Tasks { std::array<St05Event14Task,8> slot{}; };

struct St05Event14Flags {
    std::function<bool(uint16_t)> get;
    std::function<void(uint16_t, bool)> set;
};
struct St05Event14Inputs {
    bool player_ready = false;      // 0x80042238 (state 0 only)
    bool subphase_2 = false;        // 0x800C1B11 == 2
    bool window_open = false;       // 0x80098A58 & 0x08000000
    bool window_talking = false;    // 0x80098A58 & 0x00200000 (CANDIDATE mapping, as S9 ST03)
    bool player_anim_ended = false; // player +0xA7 < 0
    bool window_bit31 = false;      // 0x80098A58 < 0 (scene 2; CANDIDATE: a window is open)
    bool start_pressed = false;
};
struct St05Event14ObjectWrite {
    std::optional<uint8_t> state_09, sub_0a;   // +9 writes also clear +0x0A
    std::optional<uint16_t> word_0c;
    uint8_t byte_0f_or = 0, byte_0f_and = 0xFF;
    std::optional<uint16_t> heading_56;
    std::optional<uint8_t> copy_pose_from;     // +0x14..+0x1B, +0x1C..+0x2B from slot k, y -= 396,
                                               // heading +0x56 = 0x80031198(self, player)
};
struct St05Event14Step {
    std::array<uint8_t,4> messages{}; uint8_t message_count = 0;
    std::optional<uint16_t> sound_8001a008;
    std::optional<St03PlayerTarget> player;
    bool player_hold_pose = false;                 // scene 2: +8 = 3, +9 = 1, +0xBD |= 0x10, targets = pose
    bool call_8005d7c0 = false;                    // scene 2 (reported, not run)
    std::optional<uint8_t> player_anim_448;
    std::optional<int16_t> player_heading_add;
    std::optional<int16_t> player_move_8002ff34;   // 0x8002FF34(player, n, 0, 0)
    std::array<St05Event14ObjectWrite,6> objects{};
    uint16_t release_slots = 0;                    // 0x80105F2C(i)
    bool release_set = false;                      // 0x80105D08
    std::optional<uint8_t> spawn_set;              // 0x80105C18(n)
    bool camera_reset_8001e6c0 = false, flag_8009395c = false;
    bool skipped = false, player_release = false, ended = false;
    bool scene_unported = false;
};
// One tick of 0x80103A58 for scene 1 or 2 (scene 0 reports scene_unported).
// Scene 2 (0x801038C4, S10's start): hold the player, +0x448 = 53, clear
// 0x60A, message 40 (the tank-gauge card), wait for the window, then release,
// flags 0x620 and 0x52D.
St05Event14Step step_st05_event14(St03Event8& ev, St05Event14Tasks& tasks, const St05Event14Profile& p,
                                  const St05Event14Inputs& in, const St05Event14Flags& flags);

// ---- Roll, class 5 variant 3 in ST05 (0x8010FE10; states 0x80131320) ------
// Class 5's row 0x8012D8E4 (pointer table 0x8012D9C4). Init 0x8010FE4C:
// animation 2, +8 = 1, +9 = 0. State 1 (0x8010FF58) runs behaviour[+9]
// (0x8013132C): 0 idle; 1 anim 19 -> behaviour 4 when it ends; 2 anim 17 ->
// anim 0 + flag 0x61F when it ends; 3 anim 18 -> 0; 4 talk loop (anim 8 while
// the window talks); 5 (0x80110214) turn toward the player at 32 for 40
// ticks, anim 0, then the head (+0x352) for 20. State 2 (0x801100BC)
// releases her.
struct St05RollV3 { uint8_t state_08 = 0, behaviour_09 = 0, sub_0a = 0, anim_ac = 0, anim_ad = 0; uint16_t step_64 = 0, count_34c = 0; int16_t head_352 = 0; };
struct St05RollV3Inputs {
    bool anim_ended = false, window_talking = false;
    int16_t turn_to_player = 0;        // 0x80031BEC(self, player, +0x56, +0x64)
    int16_t head_turn_to_player = 0;   // 0x80031BEC(self, player, +0x56 + +0x352, +0x64)
};
struct St05RollV3Tick {
    std::optional<uint8_t> anim_request; bool anim_advance = false;
    std::optional<uint16_t> flag_set;
    std::optional<int16_t> heading_add;
    bool released = false;
};
St05RollV3Tick step_st05_roll_v3(St05RollV3& r, const St05RollV3Inputs& in) noexcept;

} // namespace l3
