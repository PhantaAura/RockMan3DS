#pragma once
// S11: Tron's mech in ST05 area 1 (docs/research_01516/STAGE_LOADING.md,
// "S11"; shared notes s10_tank_map.md "S11 map"). Family 0x40 class 0 v0 =
// 0x8011A9EC (class table 0x8012DB04, row 0x8012D9A0); states 0x80131988,
// behaviours 0x80131998. Event 6's end allocates it at (1024,-1,8448) with
// +3 = 0 (state 1). Ported so far: the init, the floor zones, the drop-in
// (state 3), the state-1 frame, the hit handler 0x8011DA0C, the chooser
// 0x8011D1E0 with its helpers (0x8011D580 zone pick, 0x8011D6F8 attack pick,
// 0x8011D0E8 turn, EXE 0x80030418 facing test), behaviours 0..11 and the shot
// set-ups 0x8011C9B0 / 0x8011CE1C / 0x8011CC64 (as requests). The mech
// owns +0x14 (short) and +0x1C (16.16) and moves itself (0x8002FEA4).
// Not wired into the runtime yet. Original addresses are identity tokens.
#include "legends3ds/reference_tables.h"
#include "legends3ds/source_angle.h"
#include <array>
#include <cstdint>
#include <optional>

namespace l3 {

// 0x801319D4: 16 floor zones {x0, z0, x1, z1} in units of 512 (position >> 9, as signed bytes).
constexpr std::array<std::array<int8_t,4>,16> kSt05MechZones{{
    {{-13, 15, -9, 19}}, {{0, 15, 4, 19}}, {{12, 15, 16, 19}}, {{0, 5, 4, 9}}, {{-9, 15, 0, 19}}, {{4, 15, 12, 19}},
    {{-13, 0, -9, 15}}, {{-9, 9, 0, 15}}, {{0, 9, 4, 15}}, {{4, 9, 12, 15}}, {{12, 0, 16, 15}}, {{-9, 5, 0, 9}},
    {{4, 5, 12, 9}}, {{-9, 0, 0, 5}}, {{0, -2, 4, 5}}, {{4, 0, 12, 5}}}};
// 0x80131A14: the four mech zones' waypoints {x, y, z, w}; w (+6) summed over the two zones is the
// jump's tick count (64 units a tick).
constexpr std::array<std::array<int16_t,4>,4> kSt05MechWaypoints{{
    {{-5376, -1, 8448, 100}}, {{1024, -1, 8448, 0}}, {{6912, -1, 8448, 92}}, {{1024, -1, 3584, 76}}}};
// 0x80131A34: attacks by distance band (+0x520 << 6 >> 16, i.e. / 1024) and rand & 3.
constexpr std::array<std::array<uint8_t,4>,6> kSt05MechAttacks{{
    {{9, 9, 9, 9}}, {{9, 9, 6, 7}}, {{6, 6, 6, 7}}, {{6, 6, 7, 8}}, {{6, 7, 8, 8}}, {{8, 8, 8, 8}}}};
// 0x8011AB58 / 0x8011AC04: the first zone holding (x, z) among the first n (n if none).
uint8_t st05_mech_zone(int16_t x, int16_t z, uint8_t n) noexcept;

// EXE 0x80030418(self, target, params, out): target +0xC4 - self +0xC4 turned into self's frame
// (RotMatrixY(2048 - heading) on identity, RotTrans). Bits: 1 x < 0, 4 y < 0, 16 z < 0;
// 2 z >= 0 and |x| << (9 - p0) < z; 8 |y| << (9 - p1) < |z|; 32 |z| << (9 - p2) < |x|.
struct SourceFacing { uint32_t bits = 0; int32_t x = 0, y = 0, z = 0; };
SourceFacing source_facing_80030418(const ReferenceTables& refs, const std::array<int16_t,3>& self,
                                    const std::array<int16_t,3>& target, uint16_t heading,
                                    const std::array<int16_t,3>& params) noexcept;

struct St05Mech {
    std::array<int16_t,3> pos_14{};  // +0x14
    std::array<int32_t,3> fixed_1c{};   // +0x1C / +0x20 / +0x24 (16.16)
    int16_t fwd_44 = 0;              // +0x44 (forward speed)
    uint8_t air_74 = 0;              // +0x74 (airborne)
    uint8_t arm_a_52a = 0, arm_b_52b = 0;   // +0x52A / +0x52B (behaviour 6's volley counters)
    uint8_t shots_529 = 0;           // +0x529 (behaviour 6: last sub before 255)
    int16_t timer_526 = 0;           // +0x526 (0x8011C9B0 a3 = << 9)
    int16_t spin_52 = 0;             // +0x52 (behaviour 9's spin rate)
    std::array<int16_t,3> prev_pos_2c{};    // +0x2C (copied from +0x14 at the top of the tick)
    std::array<int32_t,3> prev_fixed_34{};  // +0x34 (from +0x1C)
    uint8_t state_08 = 0, behaviour_09 = 0, sub_0a = 0, entered_0b = 0, variant_03 = 0;
    uint16_t flags_440 = 0;          // +0x440 (init 414)
    int16_t count_444 = 0;           // +0x444
    uint16_t word_448 = 0;           // +0x448 (the proxy word's low half; behaviour 1 clears it)
    int16_t stagger_44a = 0;         // +0x44A: weak-point damage (0x8011DCF4), minus 1 a tick
    int16_t life_6e = 0;             // 0x8009884C[class] +8 * 64
    int16_t vy_46 = 0;               // +0x46
    uint16_t heading = 0;            // +0x56 (behaviour 3 can leave it unmasked, as the original)
    uint8_t player_zone = 16, mech_zone = 3;   // +0x52C (of 16) / +0x52D (of 4; 4 -> 3)
    uint8_t target_zone_52e = 0;     // +0x52E: the zone to go to
    int8_t turn_dir_52f = 0;         // +0x52F
    uint8_t step_528 = 0;            // +0x528
    std::array<int16_t,3> from_4f8{}, to_500{};   // +0x4F8 / +0x500 (walk ends)
    int16_t head_from_4fe = 0, head_to_506 = 0;   // +0x4FE / +0x506
    uint8_t anim_ac = 0;
};
struct St05MechInputs {
    std::array<int16_t,3> player{};  // player +0x14
    std::array<int16_t,3> body_180{};      // mech +0x180 (0x8011D0E8 copies it to +0xC4)
    std::array<int16_t,3> player_point{};  // 0x800B5558 (copied to player +0xC4)
    uint32_t dist_520 = 0xFFFFFFFFu; // +0x520 = sqrt(+0x80)
    uint16_t rand_442 = 0;           // +0x442 = 0x8007FE50() at the top of the tick
    bool anim_done = false;          // +0xA7 == -1
    uint8_t anim_frame_a4 = 0;       // +0xA4
    int16_t player_3aa = 0;          // player +0x3AA (0x8011C9B0's aim height)
    int16_t player_life_6e = 0;      // 0x800B521E (behaviour 11 sets flag 0x660 only while >= 0)
    // World queries (ctx = world_ctx). 0x8011CC64's stop test on the new wave point: 0x80049C54 finds an
    // object and either 0x80037BB4 -> 0x80037738(obj, 400), or the floor 0x80048EA4 < -128 (null: never).
    bool (*wave_blocked)(void* ctx, const std::array<int16_t,3>& point) = nullptr;
    // Behaviour 10: 0x8004B414 (walls; may move +0x14 / +0x1C) and 0x80048E6C (floor y; null keeps y).
    void (*wall_8004b414)(void* ctx, std::array<int16_t,3>& pos, std::array<int32_t,3>& fixed) = nullptr;
    int16_t (*floor_80048e6c)(void* ctx, const std::array<int16_t,3>& pos) = nullptr;
    void* world_ctx = nullptr;
    const ReferenceTables* refs = nullptr;        // RotMatrixY trig (0x80030418)
    const SourceAngleSteps* angle_steps = nullptr;   // 0x80031198
};
// 0x8011C9B0 / 0x8011CE1C: an item-pool shot (0x80031518, +0 = 3, +2 = 1: item class 1 0x801204C4).
struct St05MechShot {
    std::array<int16_t,3> start{}, aim{};   // shot +0x14 (fixed = << 16); aim = mech / player +0xC4
    uint8_t type_0f = 0;             // shot +0x0F
    bool launch_934 = false;         // 0x80030934(shot, player, a2, a3); else 0x80030EE8(shot, player +0xC4, a2)
    int16_t a2 = 0; int32_t a3 = 0;
    uint16_t sound = 0;              // 0x8001A050(n, mech +0x14)
    std::optional<uint8_t> muzzle;   // 0x8011D044(shot, n)
};
struct St05MechStep {
    std::optional<uint8_t> anim_request;          // +0xAC changed (or +0xAD forced to 0)
    std::optional<uint16_t> part_colour;          // +0x186 + 8 k (14 parts) = 8456 (else 16912 a tick)
    bool anim_restart = false;       // +0xAD = 0
    std::optional<uint16_t> sound;                // 0x8001A050(n, +0x14)
    std::optional<St05MechShot> shot;
    std::optional<std::array<int16_t,3>> wave;    // 0x8011CC64: effect (pool 0x80031618, class 7) here
    bool gauge = false;              // 0x8005D4C0 while +0x520 < 6145: 0x800BBD84 = 1 (the alert byte actor
                                     // detection also raises), not the gauge; the name is kept
    bool dust_cf8c = false;          // 0x8011CF8C (landing; every other tick of a jump / turn)
    bool quake = false;              // 0x800398F8(30, 1024, 10240, +0x14) on a hop's landing
    bool defeated_660 = false;       // behaviour 11: 0x8001DA8C(1632) (story flag 0x660) + 0x8001B33C
    std::optional<uint8_t> part_burst;            // behaviour 11: effect (+3 = 2) at part idx, part hidden
    std::optional<std::array<int16_t,3>> big_blast;   // behaviour 11 sub 3: effect (+3 = 36); 0x80052528(m)
    bool hit_check = false;          // 0x8011DA0C (st05_mech_hit_8011da0c, called by the runtime)
    bool chooser = false;            // 0x8011D1E0 ran
    bool behaviour_unported = false;
    bool missing_tables = false;     // refs / angle_steps absent where a test needed them
    bool released = false;           // state 2: 0x8003187C
};
// Class 0's entry in 0x8009884C (0x8008F4DC, EXE data read from oracle RAM m3_32): byte 8 = 64 (life
// * 64), 9 = 80 (stagger * 4), 10 = 32 (the proxy word), 11 = 24 / 12 = 32 (phase thresholds * 64).
struct St05MechClass { uint8_t life8 = 64, stagger9 = 80, word10 = 32, phase11 = 24, phase12 = 32; };
// 0x8011DA0C: the 9 hit words (+0x450 + 16 k; k = 8 is +0x4D0). Returns the sounds it plays.
struct St05MechHit { std::array<uint16_t,9> sounds{}; uint8_t sound_count = 0; bool flashed = false; };
St05MechHit st05_mech_hit_8011da0c(St05Mech& m, const std::array<uint32_t,9>& words, const St05MechClass& c, bool byte_74_is_1) noexcept;
// +0x14 = pos and +0x1C = pos << 16 (how the original places it, e.g. 0x8011B234).
void st05_mech_place(St05Mech& m, const std::array<int16_t,3>& pos) noexcept;
// 0x8002FEA4(m, forward, vertical, 0): heading-relative fixed add, then 0x80030150 per lane. A forward
// move needs refs (else missing_tables and only the vertical lane moves).
void st05_mech_move_8002fea4(St05Mech& m, const ReferenceTables* refs, int16_t forward, int16_t vertical, St05MechStep& out) noexcept;
// 0x8011AB58 / 0x8011AC04 at the end of every tick (after the state): +0x52C / +0x52D.
void st05_mech_zones_8011ab58(St05Mech& m, const std::array<int16_t,3>& player) noexcept;
// State 0 (0x8011ADB4) at the allocation position, then the entry's zone tail.
St05MechStep init_st05_mech_8011adb4(St05Mech& m, uint8_t variant, uint8_t byte_0c, int16_t class_life_byte,
                                     const std::array<int16_t,3>& pos, const std::array<int16_t,3>& player) noexcept;
// 0x8011D580: picks +0x52E from the mech / player zones and rand & 3; true when it did.
bool st05_mech_pick_zone_8011d580(St05Mech& m, uint16_t rand_442) noexcept;
// 0x8011D0E8(m, cone, step): facing test body -> player point; turns +0x56 by step unless bit 2.
uint32_t st05_mech_turn_8011d0e8(St05Mech& m, const St05MechInputs& in, int16_t cone, uint16_t step, St05MechStep& out) noexcept;
// 0x8011D6F8: an attack by distance, or a walk to +0x52E facing the player.
void st05_mech_pick_attack_8011d6f8(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept;
// 0x8011C9B0 (gun, +0x528 picks type / pace), 0x8011CE1C (mortar around the player), 0x8011CC64 (ground wave
// at pos + rsin / rcos(heading + 2048) * (sub + 4) >> 6; clears +0x440 bit 0x40 when it is past the player by
// 512 after sub 61, or when wave_blocked says so).
void st05_mech_gun_8011c9b0(const St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept;
void st05_mech_mortar_8011ce1c(const St05MechInputs& in, St05MechStep& out) noexcept;
void st05_mech_wave_8011cc64(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept;
// 0x8011D1E0: the chooser, run when a behaviour sets +0x440 bit 1.
void st05_mech_chooser_8011d1e0(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept;
St05MechStep step_st05_mech(St05Mech& m, const St05MechInputs& in) noexcept;

} // namespace l3
