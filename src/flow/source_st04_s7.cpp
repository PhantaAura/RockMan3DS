#include "legends3ds/source_st04_s7.h"
#include "legends3ds/class20_03_behavior.h"
#include "legends3ds/source_angle.h"

namespace l3 {

St04SneakStep st04_area0_sneak_step(uint8_t& state_04, uint8_t& byte_05, const St04SneakInputs& in) noexcept {
    St04SneakStep out;
    switch (state_04) {
    case 10:                                              // 0x8010077C
        if (in.player_z >= 3584) break;
        state_04 = 11; byte_05 = in.player_action != 1 ? 1 : 0;
        break;
    case 11:                                              // 0x801007B4
        if (!in.player_ready) break;
        out.player_state_30 = true;
        out.flag_set = byte_05 == 0 ? 0x60F : 0x610;
        state_04 = 12;
        break;
    case 12:                                              // 0x80100814
        if (!in.flag_60f && !in.flag_610) { state_04 = 10; byte_05 = 0; break; }
        if (!in.flag_32) break;
        out.call_8010207c = true; out.object_set = 28; state_04 = 255;
        break;
    default: break;
    }
    return out;
}

St04Kid make_st04_kid(St04KidKind kind) noexcept { St04Kid k; k.kind = kind; return k; }

namespace {
void set_flag(St04KidTick& out, uint16_t f) noexcept { if (out.flag_set_count < out.flags_set.size()) out.flags_set[out.flag_set_count++] = f; }
bool flag61(const St04KidInputs& in, uint16_t f) noexcept { return f >= 0x611 && f <= 0x617 && in.flag_611[f - 0x611]; }
// 0x80031BEC(from, to, heading, step) as a delta; nullopt without the angle table.
std::optional<int16_t> turn(const std::array<int16_t,3>& from, const std::array<int16_t,3>& to, uint16_t heading,
                            int16_t step, const std::array<int32_t,12>* steps) noexcept {
    const auto h = source_heading_80031198(from[0], from[2], to[0], to[2], steps);
    if (!h) return std::nullopt;
    return class20_03_turn_step(uint16_t(*h), heading, step);
}
// The shared walk-out of states 24/25 (Bensley, Osh): turn to +0xC4; at
// delta 0 request 2, +0x44 = 320, +9 = 1, +0x0A = 40. Then 40 frames of walk.
void walk_out(St04Kid& k, const St04KidInputs& in, St04KidTick& out, uint8_t turn_state) noexcept {
    if (k.state_08 == turn_state) {
        if (!in.flag_32) return;
        const auto d = turn(in.self, k.point_c4, in.heading, int16_t(k.turn_64), in.angle_steps);
        if (!d) return;
        out.heading_add = *d;
        if (*d != 0) return;
        out.anim_request = 2; k.speed_44 = 320; k.sub_0a = 40; ++k.state_08;
    } else if (k.state_08 == turn_state + 1) {
        if (--k.sub_0a == 0) { ++k.state_08; return; }
        out.walk = k.speed_44;
        if (in.anim_a4 == 3 || in.anim_a4 == 10) out.sound = 268;
    } else if (k.state_08 == turn_state + 2) out.released = true;
}
} // namespace

St04KidTick step_st04_kid(St04Kid& k, const St04KidInputs& in) noexcept {
    St04KidTick out;
    if (k.kind == St04KidKind::Jim) {                     // 0x801061D8, table 0x801000A0
        if (k.state_08 >= 21 && in.start_pressed) {       // the skip
            set_flag(out, 0x618); set_flag(out, 0x20); out.close_windows = true; k.state_08 = 29;
        }
        switch (k.state_08) {
        case 0: out.init = true; out.anim_request = 0; ++k.state_08; break;   // 0x80106568
        case 1: if (in.flag_60f) { k.point_c4 = {{-3256, -1, 4381}}; k.state_08 = 20; } break;
        case 20: {
            // 0x8001E6C0(0, 0, 0) and the camera block 0x800BC730 (+0x10..: (-3560, -200, 3035),
            // +0x40 = 0, +0x44 = 384 << 16, +0x48 = 512 << 16): not applied (CANDIDATE).
            out.camera_unported = true;
            const auto d = turn(in.player, in.self, in.player_heading, 2048, in.angle_steps);
            out.player_anim_448 = 48;
            if (d) out.player_heading_add = *d;
            ++k.state_08;
            break;
        }
        case 21: if (!in.camera_busy) { out.talk = 72; out.anim_request = 8; ++k.state_08; } break;
        case 22: if (!in.talk_busy) { set_flag(out, 0x611); ++k.state_08; } break;
        case 23: if (flag61(in, 0x615)) { out.talk = 77; out.anim_request = 8; ++k.state_08; } break;
        case 24: if (!in.talk_busy) ++k.state_08; break;
        case 25: {
            const auto d = turn(in.self, k.point_c4, in.heading, int16_t(k.turn_64), in.angle_steps);
            if (!d) break;
            out.heading_add = *d;
            if (*d == 0) { k.speed_44 = 320; k.sub_0a = 20; ++k.state_08; set_flag(out, 0x20); }
            break;
        }
        case 26: if (--k.sub_0a == 0) { out.anim_request = 2; k.sub_0a = 60; ++k.state_08; } break;
        case 27:
            if (--k.sub_0a == 0) { k.sub_0a = 30; out.hide_self = true; ++k.state_08; break; }
            out.walk = k.speed_44;
            if (in.anim_a4 == 3 || in.anim_a4 == 10) out.sound = 268;
            break;
        case 28: if (--k.sub_0a == 0) ++k.state_08; break;
        case 29:
            if (in.camera_busy) break;
            out.camera_unported = true;                   // 0x800A395C = 1, 0x80039820
            out.player_release = true; out.player_show = true; out.released = true;
            break;
        default: break;
        }
        return out;
    }
    if (in.flag_618 && k.state_08 < 26) k.state_08 = 26;   // Bensley / Osh: the skip ends them
    if (k.kind == St04KidKind::Bensley) {                 // 0x80105C08, table 0x80100034
        switch (k.state_08) {
        case 0: out.init = true; out.anim_request = 0; ++k.state_08; break;   // 0x80106048
        case 1:
            if (in.flag_610) {                            // seen: 0x80039FAC toward the player, player hidden
                out.camera_unported = true; out.player_hide = true; k.state_08 = 10;
            } else if (in.flag_60f) { k.point_c4 = {{-3712, -1, 4381}}; k.state_08 = 20; }
            break;
        case 10: {
            const auto d = turn(in.self, {{-3600, -1, 4300}}, in.heading, int16_t(k.turn_64), in.angle_steps);
            if (!d) break;
            out.heading_add = *d;
            if (*d != 0 || in.camera_busy) break;
            out.message = 78; out.anim_request = 8;
            out.player_target = std::array<int16_t,3>{{-3600, -1, 3600}};
            ++k.state_08;
            break;
        }
        case 11:
            if (in.window_open) break;
            out.camera_unported = true; out.player_show = true; ++k.state_08;   // 0x80039E18
            break;
        case 12: {
            const auto d = turn(in.self, k.point_c4, in.heading, int16_t(k.turn_64), in.angle_steps);
            if (!d) break;
            out.heading_add = *d;
            if (*d != 0 || in.camera_busy) break;
            out.player_release = true; out.flag_clear = 0x610; set_flag(out, 0x60E); k.state_08 = 1;
            break;
        }
        case 20: if (flag61(in, 0x612)) { out.talk = 74; out.anim_request = 8; ++k.state_08; } break;
        case 21: if (!in.talk_busy) { set_flag(out, 0x613); ++k.state_08; } break;
        case 22: if (flag61(in, 0x614)) { out.talk = 76; out.anim_request = 8; ++k.state_08; } break;
        case 23: if (!in.talk_busy) { set_flag(out, 0x615); ++k.state_08; } break;
        default: walk_out(k, in, out, 24); break;
        }
        return out;
    }
    // Osh, 0x80107990 (table 0x80100130).
    switch (k.state_08) {
    case 0: out.init = true; out.anim_request = 0; ++k.state_08; break;   // 0x80107C24
    case 1:
        if (!in.flag_60f) break;
        out.player_target = std::array<int16_t,3>{{-3600, -1, 3600}};
        k.point_c4 = {{-3456, -1, 4381}}; k.state_08 = 20;
        break;
    case 20: if (flag61(in, 0x611)) { out.talk = 73; out.anim_request = 8; ++k.state_08; } break;
    case 21: if (!in.talk_busy) { set_flag(out, 0x612); ++k.state_08; } break;
    case 22: if (flag61(in, 0x613)) { out.talk = 75; out.anim_request = 8; ++k.state_08; } break;
    case 23: if (!in.talk_busy) { set_flag(out, 0x614); ++k.state_08; } break;
    default: walk_out(k, in, out, 24); break;
    }
    return out;
}

} // namespace l3
