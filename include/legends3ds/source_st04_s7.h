#pragma once
// S7 in ST04 area 0 (docs/research_01516/STAGE_LOADING.md, "S7"): the area
// update 0x80100594 states 10..12 (the sneak line z < 3584, flags 0x60F /
// 0x610) and the three kids spawned by 0x8001EB98 from 0x8010C9DC: Jim
// (class 0x0F v2, 0x801061D8), Bensley (0x0D v2, 0x80105C08) and Osh
// (0x16 v2, 0x80107990). Original addresses are identity tokens.
#include <array>
#include <cstdint>
#include <optional>

namespace l3 {

constexpr uint32_t kSt04KidSpawns = 0x8010C9DCu;   // four 20-byte records (0x8001EB98)

// ---- Area 0 states 10..12 --------------------------------------------------
struct St04SneakInputs {
    int16_t player_z = 0;          // 0x800B51C8
    uint8_t player_action = 0;     // 0x800B51B9 (1 = the slow walk)
    bool player_ready = false;     // 0x80042238
    bool flag_60f = false, flag_610 = false, flag_32 = false;
};
struct St04SneakStep {
    bool player_state_30 = false;  // +8 = 3, +9 = 0, +0x448 = 48, +0x0C = 0
    std::optional<uint16_t> flag_set;
    bool call_8010207c = false;    // 0x8010207C(2), (3) (reported)
    std::optional<uint8_t> object_set;
};
// state_04 / byte_05: the area block's +4 / +5.
St04SneakStep st04_area0_sneak_step(uint8_t& state_04, uint8_t& byte_05, const St04SneakInputs& in) noexcept;

// ---- The kids --------------------------------------------------------------
enum class St04KidKind : uint8_t { Jim, Bensley, Osh };
struct St04Kid {
    St04KidKind kind = St04KidKind::Jim;
    uint8_t state_08 = 0, sub_0a = 0;
    uint16_t turn_64 = 128;          // +0x64
    int16_t speed_44 = 0;            // +0x44
    std::array<int16_t,3> point_c4{};   // +0xC4
};
struct St04KidInputs {
    std::array<int16_t,3> self{};
    uint16_t heading = 0;
    std::array<int16_t,3> player{};
    uint16_t player_heading = 0;     // +0x56
    bool flag_60f = false, flag_610 = false, flag_32 = false, flag_618 = false;
    std::array<bool,7> flag_611{};   // 0x611..0x617
    bool talk_busy = false;          // 0x800987B0
    bool window_open = false;        // 0x80098A58 & 0x08000000
    bool camera_busy = false;        // 0x8003A13C
    bool start_pressed = false;      // 0x8001DE84
    uint8_t anim_a4 = 0;             // +0xA4 (walk sound keys 3 / 10)
    const std::array<int32_t,12>* angle_steps = nullptr;
};
struct St04KidTick {
    bool init = false;
    std::optional<uint8_t> anim_request;
    std::optional<int16_t> heading_add;
    std::optional<uint8_t> talk;                 // 0x80063BC8(work, 2, 0, n)
    std::optional<uint8_t> message;              // 0x80053A08(0, n)
    std::array<uint16_t,2> flags_set{}; uint8_t flag_set_count = 0;
    std::optional<uint16_t> flag_clear;
    std::optional<int16_t> walk;                 // 0x8002FEA4(work, +0x44, 0, 0)
    std::optional<uint16_t> sound;               // 0x8001A050(268, +0x14)
    std::optional<std::array<int16_t,3>> player_target;   // +0x438 / +0x428 (and +0x184 = 0 with the message)
    std::optional<int16_t> player_heading_add;   // +0x442
    std::optional<uint8_t> player_anim_448;
    bool player_hide = false, player_show = false;   // player +0 &= ~2 / |= 2
    bool player_release = false;                 // 0x80042314
    bool close_windows = false;                  // 0x80053AA4(0) (the skip)
    bool camera_unported = false;                // 0x8001E6C0 + block writes / 0x80039FAC / 0x80039E18 / 0x80039820
    bool hide_self = false;                      // +0 &= ~2
    bool released = false;                       // 0x80031824
};
St04Kid make_st04_kid(St04KidKind kind) noexcept;
St04KidTick step_st04_kid(St04Kid& k, const St04KidInputs& in) noexcept;

} // namespace l3
