#pragma once
// S6 in ST03 area 2 (docs/research_01516/STAGE_LOADING.md, "S6 research"):
// Roll at the support car (class 5 v6, 0x8010AEEC), event 0x60 (0x80104B80),
// Roll's workshop first visit (main phase 5, r3_sup.bin 0x801D816C),
// event 0x61 (0x80104FF4) with Roll (class 5 v7, 0x8010B370) and the
// officer (class 0x24 v5, 0x8010CC94). The steps report their writes for
// the runtime to apply. Original addresses are identity tokens.
#include "legends3ds/source_st03_event8.h"
#include <array>
#include <cstdint>
#include <optional>

namespace l3 {

constexpr uint32_t kSt03RollCarRecord = 0x80116754u;       // class 5 v6 at (5870,-1,19954), slot 0
constexpr uint32_t kSt03Event60Timeline = 0x80116768u, kSt03Event60Camera = 0x801166C0u;
constexpr uint32_t kSt03Event61Timeline = 0x80116810u, kSt03Event61Camera = 0x80116794u;
constexpr uint32_t kSt03Event61Spawns = 0x801167E8u;       // Roll v7 (slot 0), officer v5 (slot 1)
constexpr std::array<int16_t,3> kSt03CarPoint{{5687, -1, 20026}};   // 0x80100294 = 0x80100108

// ---- Area 2's update 0x80100BF8 after the first pass ------------------------
// State 0 with flag 12 also releases slot 0 and spawns 0x80116754 when 0x22
// is set and 0x45 is not (st03_area2_setup_step reports it as
// respawn_slot0). States 3..5:
//   3: flag 0x1A -> msg 103, release the set, set 10, state 255;
//   4: event 0x60 (keeping 0x800C4C6C), state 5;
//   5: flag 0x45 -> release *(0x800C4C6C) when live, event 0x61, flag 0x46, 255.
struct St03Area2LateStep {
    std::optional<uint8_t> message;   // 0x80053A08(0, n)
    bool release_set = false;         // 0x80103BA0(0)
    std::optional<uint8_t> object_set;
    std::optional<uint8_t> start_event;   // 0x8001DDE4(n)
    bool release_slot0 = false;       // 0x80031824(*(0x800C4C6C)) when +0 != 0
    std::optional<uint16_t> flag_set;
};
template <class FlagFn>
St03Area2LateStep st03_area2_late_step(uint8_t& state_04, FlagFn flag) {
    St03Area2LateStep out;
    switch (state_04) {
    case 3:
        if (!flag(0x1A)) break;
        out.message = 103; out.release_set = true; out.object_set = 10; state_04 = 255;
        break;
    case 4: out.start_event = 0x60; state_04 = 5; break;
    case 5:
        if (!flag(0x45)) break;
        out.release_slot0 = true; out.start_event = 0x61; out.flag_set = 0x46; state_04 = 255;
        break;
    default: break;
    }
    return out;
}

// ---- The scripted actors ---------------------------------------------------
enum class St03S6Kind : uint8_t { RollCar, RollCard, OfficerCard };

struct St03S6Actor {
    St03S6Kind kind = St03S6Kind::RollCar;
    uint8_t state_08 = 0;     // +8
    uint8_t sub_0a = 0;       // +0x0A countdown
    uint16_t turn_64 = 0;     // +0x64 turn step (init: Roll 128, officer 64)
};

struct St03S6ActorInputs {
    bool player_targets_me = false;      // player +0x184 == this work
    bool window_open = false;            // 0x80098A58 & 0x08000000
    uint8_t event_e9 = 0;                // 0x800C4C51 (event +9)
    bool event_active = false;           // 0x800C4C48 != 0
    bool flag_1a = false;                // 0x8001DA58(0x1A)
    std::array<int16_t,3> self{};        // +0x14
    uint16_t heading = 0;                // +0x56
    std::array<int16_t,3> player{};      // 0x800B51C4
    std::array<int16_t,3> slot0{};       // *(0x800C4C6C) +0x14
    int8_t anim_a6 = 0;                  // +0xA6
    uint8_t anim_a4 = 0;                 // +0xA4 (officer walk sound keys 7 / 23)
    const SourceAngleSteps* angle_steps = nullptr;
};

struct St03S6ActorTick {
    bool init = false;                       // the variant's init (model, scale, floor y, request 0/1)
    std::optional<uint8_t> anim_request;     // 0x800322A8(work, n, 0)
    std::optional<int16_t> heading_add;      // +0x56 += n (& 0xFFF)
    std::optional<uint8_t> message;          // 0x80053A08(0, n)
    bool next_record = false;                // 0x8001F158
    std::optional<uint8_t> area_state;       // 0x800989FC = n
    bool clear_player_target = false;        // *(0x800B5334) = 0
    std::optional<int16_t> walk;             // 0x8002FEA4(work, n, 0, 0)
    std::optional<uint16_t> sound;           // 0x8001A050(n, +0x14)
    bool released = false;                   // 0x80031824
    std::optional<uint8_t> become_generic;   // Roll v7 state 8: +4 = 0, +0x0C = n
    bool angle_missing = false;
};

St03S6Actor make_st03_s6_actor(St03S6Kind kind) noexcept;
// Roll v6 0x8010AFC0, Roll v7 0x8010B444, officer v5 0x8010CD68 (one tick).
St03S6ActorTick step_st03_s6_actor(St03S6Actor& a, const St03S6ActorInputs& in) noexcept;

// ---- Events 0x60 / 0x61 -----------------------------------------------------
struct St03S6Profile {
    bool loaded60 = false, loaded61 = false;
    SourceSceneTimeline t60, t61;
    SourceSceneCameraProgram c60, c61;
    std::array<St03ObjectRecord,2> spawns61{};   // 0x801167E8, 0x801167FC
    std::optional<St03ObjectRecord> roll_car;    // 0x80116754
};
bool bind_st03_s6_event(const SourceScenePackage& package, St03S6Profile& out);

struct St03S6EventInputs {
    bool player_ready = false;        // 0x80042238
    bool start_pressed = false;       // 0x8001DE84
    bool window_open = false;         // 0x80098A58 & 0x08000000
    std::array<int16_t,3> player{};   // +0x14
    uint16_t player_heading = 0;      // +0x56
    std::array<int16_t,3> slot0{}, slot1{};   // *(0x800C4C6C) / *(0x800C4C70) +0x14
    const SourceAngleSteps* angle_steps = nullptr;
};
struct St03S6EventStep {
    St03Event8Step base;              // player target, messages, release, flags, end
    bool player_state_30 = false;     // player +8 = 3, +9 = 0, +0x0C = 0 (0x80104AD4 / 0x80104F1C)
    bool player_target_only = false;  // targets written without +8/+9 (the scripts' state 0)
    bool clear_player_talk = false;   // player +0x184 = 0
    std::optional<int16_t> player_forward;   // 0x8002FF34(player, n, 0, 0) on the targets
    bool spawn61 = false;             // 0x8001EAE8 x2, +6 &= ~0x20
    bool workshop = false;            // 0x800C1B91 = 1 (main phase 5)
    bool skip60_slot0 = false;        // *(0x800C4C6C) +6 &= ~1
    bool release_slot1 = false;       // 0x80031824(*(0x800C4C70))
    std::optional<uint8_t> slot0_state08;   // *(0x800C4C6C) +8 = n
    bool flag_800a395c = false;
};
// 0x8001F158: the next timeline record (the actors advance the event's timeline).
void st03_event_next_record_8001f158(St03Event8& ev) noexcept;
// 0x8001DDE4(0x60 / 0x61): event +1 = id, +4 = 0. The player script's
// +0x0D / +0x0E are kept in byte_07 / countdown.
St03Event8 start_st03_s6_event(uint8_t event) noexcept;
St03S6EventStep step_st03_event60_80104b80(St03Event8& ev, const St03S6Profile& p, const St03S6EventInputs& in) noexcept;
St03S6EventStep step_st03_event61_80104ff4(St03Event8& ev, const St03S6Profile& p, const St03S6EventInputs& in) noexcept;

// ---- Roll's workshop, main phase 5 (r3_sup.bin) -----------------------------
// State 0x801DC208 / sub 0x801DC209. Only the first visit (flag 0x24) is
// ported: state 1 -> 5 (block 30 and its menu loop), sub 3 equips special
// weapon 11, state 2 (block 28), then 0x801DC210 = 1 ends the phase. The
// other visits (message 0's menu) are reported.
struct St03Workshop {
    bool active = false;
    uint8_t state = 0, sub = 0;
    bool done = false;                // 0x801DC210 != 0
};
struct St03WorkshopInputs {
    bool flag_24 = false;
    bool window_open = false;         // 0x80098A58 bit 31 (slot 0 busy)
};
struct St03WorkshopStep {
    std::optional<uint8_t> open_block;   // 0x8005382C(0, 0x801E4000, n)
    std::optional<uint16_t> flag_clear;
    bool equip_weapon11 = false;     // player +0x170..+0x173 = 11,1,11,1; +0x44E/+0x44F = 1 (0x801DBE18)
    bool unported_menu = false;      // a visit without flag 0x24 (message 0's menu)
    bool finished = false;
};
St03Workshop start_st03_workshop() noexcept;
St03WorkshopStep step_st03_workshop_801d816c(St03Workshop& w, const St03WorkshopInputs& in) noexcept;

} // namespace l3
