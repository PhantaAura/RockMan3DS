#pragma once
// S11: Tron's mech in ST05 area 1 (docs/research_01516/STAGE_LOADING.md,
// "S11"; shared notes s10_tank_map.md "S11 map"). Family 0x40 class 0 v0 =
// 0x8011A9EC (class table 0x8012DB04, row 0x8012D9A0); states 0x80131988,
// behaviours 0x80131998. Event 6's end allocates it at (1024,-1,8448) with
// +3 = 0 (state 1). This first part ports the init, the floor zones, the
// drop-in (state 3) and the state-1 frame with behaviour 0; behaviours 1..11,
// the hit handler 0x8011DA0C and the chooser 0x8011D1E0 are not ported yet.
// Original addresses are identity tokens.
#include <array>
#include <cstdint>
#include <optional>

namespace l3 {

// 0x801319D4: 16 floor zones {x0, z0, x1, z1} in units of 512 (position >> 9, as signed bytes).
constexpr std::array<std::array<int8_t,4>,16> kSt05MechZones{{
    {{-13, 15, -9, 19}}, {{0, 15, 4, 19}}, {{12, 15, 16, 19}}, {{0, 5, 4, 9}}, {{-9, 15, 0, 19}}, {{4, 15, 12, 19}},
    {{-13, 0, -9, 15}}, {{-9, 9, 0, 15}}, {{0, 9, 4, 15}}, {{4, 9, 12, 15}}, {{12, 0, 16, 15}}, {{-9, 5, 0, 9}},
    {{4, 5, 12, 9}}, {{-9, 0, 0, 5}}, {{0, -2, 4, 5}}, {{4, 0, 12, 5}}}};
// 0x8011AB58 / 0x8011AC04: the first zone holding (x, z) among the first n (n if none).
uint8_t st05_mech_zone(int16_t x, int16_t z, uint8_t n) noexcept;

struct St05Mech {
    uint8_t state_08 = 0, behaviour_09 = 0, sub_0a = 0, variant_03 = 0;
    uint16_t flags_440 = 0;          // +0x440 (init 414)
    int16_t count_444 = 0;           // +0x444 (behaviour 0's countdown)
    int16_t count_44a = 0;           // +0x44A (decremented every tick)
    int16_t life_6e = 0;             // 0x8009884C[class] +8 * 64
    int16_t vy_46 = 0;               // +0x46
    uint16_t heading = 0;
    uint8_t player_zone = 16, mech_zone = 3;   // +0x52C (of 16) / +0x52D (of 4; 4 -> 3)
    uint8_t anim_ac = 0;
    int16_t stagger_44a = 0;         // +0x44A as the hit handler sums weak-point damage (0x8011DCF4)
};
struct St05MechInputs {
    std::array<int16_t,3> pos{};     // +0x14
    std::array<int16_t,3> player{};
    uint32_t dist_520 = 0xFFFFFFFFu; // +0x520 = sqrt(+0x80)
};
struct St05MechStep {
    std::optional<std::array<int16_t,3>> place;   // +0x14 / +0x1C written
    std::optional<int16_t> fall_dy;               // 0x8002FEA4(work, 0, +0x46, 0)
    std::optional<uint8_t> anim_request;
    bool gauge = false;              // 0x8005D4C0 (the boss gauge) while +0x520 < 6145
    bool landing_dust = false;       // 0x8011CF8C
    bool hit_check = false;          // 0x8011DA0C (not ported)
    bool chooser = false;            // 0x8011D1E0 (not ported)
    bool behaviour_unported = false;
    bool released = false;           // state 2: 0x8003187C
};
// Class 0's entry in 0x8009884C (0x8008F4DC, EXE data read from oracle RAM m3_32): byte 8 = 64 (life
// * 64), 9 = 80 (stagger * 4), 10 = 32 (the proxy word), 11 = 24 / 12 = 32 (phase thresholds * 64).
struct St05MechClass { uint8_t life8 = 64, stagger9 = 80, word10 = 32, phase11 = 24, phase12 = 32; };
// 0x8011DA0C: the 9 hit words (+0x450 + 16 k; k = 8 is +0x4D0). Returns the sounds it plays.
struct St05MechHit { std::array<uint16_t,9> sounds{}; uint8_t sound_count = 0; bool flashed = false; };
St05MechHit st05_mech_hit_8011da0c(St05Mech& m, const std::array<uint32_t,9>& words, const St05MechClass& c, bool byte_74_is_1) noexcept;
St05MechStep init_st05_mech_8011adb4(St05Mech& m, uint8_t variant, uint8_t byte_0c, int16_t class_life_byte) noexcept;
St05MechStep step_st05_mech(St05Mech& m, const St05MechInputs& in) noexcept;

} // namespace l3
