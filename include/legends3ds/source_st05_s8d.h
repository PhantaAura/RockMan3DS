#pragma once
// S8d in stage 5 (docs/research_01516/STAGE_LOADING.md, "S8d"): with flag 2
// set and flag 1 clear, area 0's update 0x80106CCC calls 0x801016F0 (Tron
// behind the pole, family 0x40 class 9 v5 = 0x8011DDF8, and the dog, class
// 0x2A v0 = 0x801178EC), then state 1 waits for 0x641 / 0x642 -> event 5
// (0x80101420), flag 1, door row 13, release objects 1 / 2.
// Original addresses are identity tokens. The camera calls 0x80039FAC /
// 0x80039E18 / 0x80039C54, Tron's face textures (0x8002D404 / 0x8002D320),
// the dust effect 0x80031618 and the dog's hop velocities are reported, not
// applied (CANDIDATE: camera_busy is false in the runtime).
#include "legends3ds/source_st03_event8.h"
#include <array>
#include <cstdint>
#include <optional>

namespace l3 {

constexpr std::array<int16_t,3> kSt05PoleTronPos{{1836, -1, 5215}};   // 0x801016F0: 0x072C, 0xFFFF, 0x145F
constexpr std::array<int16_t,3> kSt05DogPos{{2028, -1, 5215}};        // 0x07EC
constexpr uint32_t kSt05Event5TimelineA = 0x8012E740u, kSt05Event5CameraA = 0x8012E4DCu;   // flag 0x641
constexpr uint32_t kSt05Event5TimelineB = 0x8012E790u, kSt05Event5CameraB = 0x8012E60Cu;   // flag 0x642 only

// Area 0 state 1 (0x80106DC4).
struct St05Area0State1Step { bool start_event5 = false; };
template <class FlagFn>
St05Area0State1Step st05_area0_state1_80106dc4(uint8_t& state_04, FlagFn flag) {
    St05Area0State1Step out;
    if (state_04 != 1 || (!flag(0x641) && !flag(0x642))) return out;
    out.start_event5 = true; state_04 = 255;   // + flag 1, door row 13, 0x80105E2C(1), (2)
    return out;
}

// What either actor asks of the runtime this tick.
struct St05S8dTick {
    bool event_busy = false;     // 0x800C4C48 = 1, 0x800C4C49 = 255 (a handlerless "event")
    bool event_free = false;     // both = 0
    bool clear_player_target = false;   // player +0x184 = 0
    bool player_hide = false, player_show = false;   // player +0 &= ~2 / |= 2
    bool player_toggle = false;  // player +0 ^= 2
    bool player_bd20_set = false, player_bd20_clear = false;   // player +0xBD bit 0x20
    bool player_lock = false;    // player +8 = 3, +9 = 0
    std::optional<uint8_t> player_anim_448;
    std::optional<uint16_t> player_heading_442;
    std::optional<std::array<int32_t,2>> player_push;   // +0x428 / +0x430 += n << 8, shorts again
    bool camera_unported = false;
    std::optional<uint8_t> message;   // 0x80053A08(0, n)
    std::optional<uint8_t> anim_request;   // 0x800322A8(work, n, 0)
    std::optional<int16_t> walk;           // 0x8002FEA4(work, n, 0, 0)
    std::optional<int16_t> heading_add;
    std::optional<uint16_t> heading_set;
    std::optional<uint16_t> sound_at;      // 0x8001A050(n, work + 0x14)
    std::optional<uint16_t> sound_8001a008;
    std::optional<uint16_t> music;         // 0x8001D854(n)
    std::optional<int16_t> word_800ad146;
    std::optional<uint16_t> flag_set;
    std::optional<std::array<int16_t,2>> teleport_xz;   // dog state 5 (+0x1C / +0x24, y kept)
    std::optional<int32_t> z_fixed_add;    // dog state 6: +0x24 += n
    bool visible = false;                  // +0 |= 2
};

// ---- Tron behind the pole (0x8011DDF8; states 0x80131A5C) -------------------
struct St05PoleTron {
    uint8_t state_08 = 0, talk_09 = 0, talk_0a = 0, idx_0d = 0, frame_0e = 0, count_0f = 0;
    bool talk_on_524 = false;   // +0x524: 0x8002C8CC(32, 512) registration
};
struct St05PoleTronInputs {
    bool player_targets_me = false, camera_busy = false, window_open = false;
    uint8_t anim_a4 = 0;   // +0xA4 (footsteps 4 / 10 -> sound 274)
};
St05S8dTick step_st05_pole_tron(St05PoleTron& t, const St05PoleTronInputs& in) noexcept;

// ---- The dog (0x801178EC; states 0x80131868, state 4's steps 0x801318D8) ----
struct St05Dog {
    uint8_t state_08 = 0, step_09 = 0, sub_0b = 0, sub_0c = 0, idx_0d = 0, frame_0e = 0, count_0f = 0;
    int16_t turn_b4 = 0;
    bool close_348 = false;
    std::array<int32_t,2> push{};   // 0x80138098 (x), 0x801380AC (z)
    int16_t z_speed_48 = 0;
};
struct St05DogInputs {
    bool player_targets_me = false, flag_640 = false, player_ready = false, cd_busy = false;
    bool camera_busy = false, window_open = false;
    uint16_t rand = 0, rand2 = 0;  // 0x8007FE50 (state 1 idx 0 draws twice)
    uint32_t distance = 0;         // 0x80118D74(player, dog): 3D, sqrt 0x8007A578
    uint16_t heading = 0;          // +0x56
    uint16_t heading_to_player = 0, heading_player_to_dog = 0;   // 0x80031198
    int16_t turn_to_player = 0;    // 0x80031BEC(dog, player, +0x56, 128)
    int32_t rsin = 0, rcos = 0;    // 0x8007A060 / 0x8007A12C of heading_to_player
};
St05S8dTick step_st05_dog(St05Dog& d, const St05DogInputs& in) noexcept;

// ---- Event 5 (0x80101420; scene 0x80100004) --------------------------------
struct St05Event5Profile {
    bool loaded = false;
    SourceSceneTimeline ta, tb; SourceSceneCameraProgram ca, cb;
};
bool bind_st05_event5(const SourceScenePackage& package, St05Event5Profile& out);
struct St05Event5Inputs {
    bool player_ready = false, window_open = false, cd_busy = false, start_pressed = false;
    bool flag_641 = false;
    bool tron_live = false;
};
struct St05Event5Step {
    St03Event8Step base;
    bool player_hold = false;                 // player +8 = 3, +9 = 0, +0x448 = 48
    std::optional<St03PlayerTarget> player_targets;   // +0x428 / +0x438 / +0x442 only
    bool player_toggle = false, player_teleport_end = false, player_step_09 = false;
    bool heading_to_tron = false;             // player +0x442 = 0x80031198(player, Tron)
    bool release_tron = false, release_dog = false;
    std::optional<uint8_t> tron_state, dog_state;      // +8 = n (+9 or +0x0F = 0)
    bool tron_state2_setup = false;           // +0x0D = 9, +0x0E = 15
    bool tron_back = false;                   // +0x14 -= 128, fixed = shorts << 16
    std::optional<int16_t> tron_heading_add; std::optional<uint16_t> tron_heading_set;
    bool tron_z_back = false;                 // +0x18 -= 64 (short only)
    bool tron_sound_273 = false;              // when Tron's +0xA6 == 1
    std::optional<uint16_t> music;
    std::optional<int16_t> word_800ad146;
};
// ev.byte_07 holds +0x0A (bit 0 skip, 16 Tron released, 32 dog released; r5's face index).
St05Event5Step step_st05_event5_80101420(St03Event8& ev, const St05Event5Profile& p, const St05Event5Inputs& in) noexcept;
constexpr uint16_t kSt05Event5EndFlag = 0x47Fu;   // oracle: event bytes 00 FF at the end (0x380 + 0xFF)

} // namespace l3
