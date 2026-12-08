#include "legends3ds/source_st03_s9.h"

namespace l3 {
namespace {

void b0(St03RollV2& r) noexcept {                      // 0x8010A8F4
    if (r.sub_0a == 0) { r.sub_0a = 1; r.anim_ac = 0; }
}
void b1(St03RollV2& r, const St03RollV2Inputs& in) noexcept {   // 0x8010A914
    switch (r.sub_0a) {
    case 0: r.sub_0a = 1; r.anim_ac = 0; [[fallthrough]];
    case 1: if (in.window_talking) { r.anim_ac = 8; ++r.sub_0a; } break;
    case 2: if (in.anim_ended) { --r.sub_0a; r.anim_ac = 0; } break;
    default: break;
    }
}
void b2(St03RollV2& r, const St03RollV2Inputs& in, St03RollV2Tick& out) noexcept {   // 0x8010A9A8 (set 13)
    switch (r.sub_0a) {
    case 0: r.sub_0a = 1; r.anim_ac = 0; [[fallthrough]];
    case 1: if (in.flag_609) { out.flag_clear = 0x609; r.anim_ac = 16; ++r.sub_0a; } break;
    default: break;
    }
}
void b3(St03RollV2& r, const St03RollV2Inputs& in, St03RollV2Tick& out) noexcept {   // 0x8010AA28 (set 14; table 0x80100264)
    switch (r.sub_0a) {
    case 0: ++r.sub_0a; [[fallthrough]];
    case 1: if (in.flag_609) { out.flag_clear = 0x609; r.anim_ac = 20; ++r.sub_0a; r.word_34c = 70; } break;
    case 2: if (in.anim_ended) { r.anim_ac = 21; ++r.sub_0a; } break;
    case 3: if (in.flag_609) { out.flag_clear = 0x609; r.anim_ac = 17; out.heading_set = 2048; ++r.sub_0a; } break;
    case 4: if (in.flag_609) { out.flag_clear = 0x609; r.anim_ac = 1; ++r.sub_0a; } break;
    case 5:   // turn toward 0x8011709C at 64
        out.heading_add = in.turn_to_point;
        if (in.turn_to_point == 0) { out.flag_set = 0x607; r.anim_ac = 17; ++r.sub_0a; }
        break;
    default: break;
    }
}
void b4(St03RollV2& r, const St03RollV2Inputs& in, St03RollV2Tick& out) noexcept {   // 0x8010AB8C (set 15)
    switch (r.sub_0a) {
    case 0: r.sub_0a = 1; [[fallthrough]];
    case 1: if (in.flag_609) { out.flag_clear = 0x609; r.anim_ac = 2; ++r.sub_0a; r.word_34c = 90; } break;
    case 2:   // turn toward 0x801170A4 at 80, walk 320, 0x8004B414
        out.heading_add = in.turn_to_point; out.walk = 320;
        if (in.dist2_run_point < 2048) { out.flag_set = 0x607; ++r.sub_0a; }
        if (in.anim_a6_1) out.sound_8001a008 = 267;
        break;
    default: break;
    }
}
void b5(St03RollV2& r, const St03RollV2Inputs& in, St03RollV2Tick& out) noexcept {   // 0x8010ACFC (set 12; table 0x8010027C)
    bool target = in.player_targets_me;
    const auto take = [&] {   // 0x8010AD6C / 0x8010ADA4: +0x184 == self -> 0, sub 2
        if (!target) return false;
        target = false; out.clear_player_target = true; r.sub_0a = 2; return true;
    };
    switch (r.sub_0a) {
    case 0:
        if (in.window_talking) { r.anim_ac = 8; ++r.sub_0a; }
        if (!take()) break;
        if (in.anim_ended) { r.anim_ac = 0; --r.sub_0a; }   // 0x8010AD84 with sub 2
        break;
    case 1:
        if (in.anim_ended) { r.anim_ac = 0; --r.sub_0a; }
        if (!take()) break;
        [[fallthrough]];
    case 2: {   // 0x8010ADBC: the talk
        out.flag_set = 0x604; r.byte_0b = 16; r.anim_ac = 0; ++r.sub_0a;
        const int32_t d = in.turn_to_player_2048;
        r.turn_step_64 = uint16_t(uint32_t(d < 0 ? -d : d) >> 3);
        break;
    }
    case 3:
        out.heading_add = in.turn_to_player;
        if (in.window_talking) { r.anim_ac = 8; ++r.sub_0a; }
        break;
    case 4:
        out.heading_add = in.turn_to_player;
        if (in.anim_ended) { r.anim_ac = 0; --r.sub_0a; }
        break;
    default: break;
    }
}

} // namespace

St03RollV2Tick step_st03_roll_v2(St03RollV2& r, const St03RollV2Inputs& in) noexcept {
    St03RollV2Tick out;
    if (r.state_08 == 0) {   // 0x8010A5D0
        static constexpr std::array<uint8_t,5> kBehaviour{{0, 2, 3, 4, 5}};
        r.state_08 = 1; r.behaviour_09 = r.variant_03 < 5 ? kBehaviour[r.variant_03] : 0; r.sub_0a = 0;
        r.anim_ac = r.variant_03 == 2 ? 16 : 0;
        out.anim_request = r.anim_ac; out.anim_frame = r.variant_03 == 2 ? 29 : 0;
        r.anim_ad = r.anim_ac;   // then 0x8010A788 in the same tick, from the requested animation
    }
    if (r.state_08 != 1) return out;
    r.anim_ad = r.anim_ac;
    switch (r.behaviour_09) {
    case 0: b0(r); break;
    case 1: b1(r, in); break;
    case 2: b2(r, in, out); break;
    case 3: b3(r, in, out); break;
    case 4: b4(r, in, out); break;
    case 5: b5(r, in, out); break;
    default: break;
    }
    if (r.anim_ad != r.anim_ac) { out.anim_request = r.anim_ac; out.anim_frame = 0; }
    else if (!out.anim_request) out.anim_advance = true;
    out.talk_registered = true;
    return out;
}


St04RollV1Tick step_st04_roll_v1(St04RollV1& r, const St04RollV1Inputs& in) noexcept {
    St04RollV1Tick out;
    if (r.state_08 == 0) { r.state_08 = 1; r.behaviour_09 = 0; r.sub_0a = 0; out.flag_set = 15; out.anim_request = 2; }   // 0x80104BA8, then state 1
    if (r.state_08 != 1) return out;
    if (r.behaviour_09 == 0) {   // 0x80104E28
        if (r.sub_0a == 0) { ++r.sub_0a; r.speed_44 = 448; out.effect_80063bc8 = true; }
        if (r.sub_0a == 1) {
            out.heading_add = in.turn_to_gate; out.walk = r.speed_44;
            if (in.dist2_gate < 2048) r.done = true;   // +0x368 |= 1
        }
        if (in.anim_a6_1) out.sound_8001a008 = 274;
        if (in.player_71_negative && !r.message_shown) { r.message_shown = true; out.message = 0; }
    }
    if (r.done) { out.released = true; r.state_08 = 2; }   // 0x80104D64: bit 0 -> 0x80031824
    return out;
}

} // namespace l3
