#include "legends3ds/source_st05_mech.h"

namespace l3 {

uint8_t st05_mech_zone(int16_t x, int16_t z, uint8_t n) noexcept {
    const int16_t zx = int16_t(x >> 9), zz = int16_t(z >> 9);
    for (uint8_t i = 0; i < n && i < kSt05MechZones.size(); ++i) {
        const auto& b = kSt05MechZones[i];
        if (zx < b[0] || zx >= b[2] || zz < b[1] || zz >= b[3]) continue;
        return i;
    }
    return n;
}

SourceFacing source_facing_80030418(const ReferenceTables& refs, const std::array<int16_t,3>& self,
                                    const std::array<int16_t,3>& target, uint16_t heading,
                                    const std::array<int16_t,3>& p) noexcept {
    SourceFacing f;
    const int32_t dx = int16_t(uint16_t(target[0] - self[0])), dy = int16_t(uint16_t(target[1] - self[1])),
                  dz = int16_t(uint16_t(target[2] - self[2]));
    // RotMatrixY 0x8007BC68 on identity: a >= 0 -> rows (c, 0, s) / (-s, 0, c), sin / cos at a & 4095;
    // a < 0 reads -a & 4095 with the sine negated.
    const int32_t a = 2048 - int32_t(int16_t(heading));
    const auto& t = refs.trig[size_t((a >= 0 ? a : -a) & 4095)];
    const int32_t c = t.cos_q12, s = a >= 0 ? t.sin_q12 : -t.sin_q12;
    f.x = (c * dx + s * dz) >> 12; f.y = dy; f.z = (-s * dx + c * dz) >> 12;   // RotTrans, TR = 0
    const auto shl = [](int32_t v, int32_t n) { return int32_t(uint32_t(v) << (uint32_t(n) & 31u)); };
    const int32_t ax = f.x < 0 ? -f.x : f.x, ay = f.y < 0 ? -f.y : f.y, az = f.z < 0 ? -f.z : f.z;
    if (f.x < 0) f.bits |= 1u;
    if (f.y < 0) f.bits |= 4u;
    if (f.z < 0) f.bits |= 16u; else if (shl(ax, 9 - p[0]) < f.z) f.bits |= 2u;
    if (shl(ay, 9 - p[1]) < az) f.bits |= 8u;
    if (shl(az, 9 - p[2]) < ax) f.bits |= 32u;
    return f;
}

namespace {
uint16_t heading_or_zero(const St05MechInputs& in, St05MechStep& out, int16_t ox, int16_t oz, int16_t tx, int16_t tz) noexcept {
    if (const auto h = source_heading_80031198(ox, oz, tx, tz, in.angle_steps)) return uint16_t(*h);
    out.missing_tables = true; return 0;
}
// The walk set-up shared by 0x8011D6F8 / the chooser's 9 and 10: from = +0x14, to = waypoint zone,
// +0x506 = heading waypoint -> player, +0x528 = 0, +0x4FE = +0x56, +9 = 5.
void walk_to(St05Mech& m, const St05MechInputs& in, St05MechStep& out, uint8_t zone) noexcept {
    const auto& w = kSt05MechWaypoints[zone & 3];
    m.from_4f8 = in.pos; m.to_500 = {{w[0], w[1], w[2]}};
    m.head_to_506 = int16_t(heading_or_zero(in, out, w[0], w[2], in.player[0], in.player[2]));
    m.step_528 = 0; m.behaviour_09 = 5; m.head_from_4fe = int16_t(m.heading);
}
} // namespace

bool st05_mech_pick_zone_8011d580(St05Mech& m, uint16_t rand_442) noexcept {
    const bool r0 = (rand_442 & 3u) == 0; const uint8_t pz = m.player_zone;
    int t = -1;
    switch (m.mech_zone) {
    case 0: if (pz == 1 || pz == 5 || pz == 8 || (pz == 4 && r0)) t = 1; break;
    case 1:
        if (pz == 0 || (pz == 4 && r0)) t = 0;
        else if (pz == 2 || (pz == 5 && r0)) t = 2;
        else if (pz == 3 || pz == 14 || (pz == 8 && r0)) t = 3;
        break;
    case 2: if (pz == 1 || pz == 4 || pz == 8 || (pz == 5 && r0)) t = 1; break;
    case 3: if (pz == 1 || pz == 4 || pz == 5 || (pz == 8 && r0)) t = 1; break;
    default: break;
    }
    if (t < 0) return false;
    m.target_zone_52e = uint8_t(t); return true;
}

uint32_t st05_mech_turn_8011d0e8(St05Mech& m, const St05MechInputs& in, int16_t cone, uint16_t step, St05MechStep& out) noexcept {
    if (!in.refs) { out.missing_tables = true; return 0; }
    const uint32_t bits = source_facing_80030418(*in.refs, in.body_180, in.player_point, m.heading, {{cone, 9, 4}}).bits;
    if (bits & 2u) return bits;
    m.heading = uint16_t(((bits & 1u) ? m.heading - step : m.heading + step) & 4095u);
    return bits;
}

void st05_mech_pick_attack_8011d6f8(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    const int32_t band = int32_t(in.dist_520 << 6) >> 16;
    if (band >= 6) { m.behaviour_09 = 1; return; }
    m.behaviour_09 = kSt05MechAttacks[size_t(band)][in.rand_442 & 3u]; m.sub_0a = 0; m.entered_0b = 0;
    if (m.behaviour_09 == 9) return;
    if (st05_mech_turn_8011d0e8(m, in, 9, 0, out) & 2u) return;
    walk_to(m, in, out, m.target_zone_52e); m.sub_0a = 0; m.entered_0b = 0;
}

void st05_mech_chooser_8011d1e0(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    out.chooser = true;
    m.count_444 = 0;
    const auto at = [&](uint8_t zone) { return in.pos[0] == kSt05MechWaypoints[zone][0] && in.pos[2] == kSt05MechWaypoints[zone][2]; };
    switch (m.behaviour_09) {
    case 1: {   // 0x8011D230: to the own zone's waypoint first, facing the target zone
        const uint8_t tz = m.target_zone_52e, mz = m.mech_zone;
        if (tz == mz) break;
        int32_t a3 = int32_t(uint32_t(mz - tz + 4) << 10); if (tz == 3) a3 += 2048; a3 &= 4095;
        const int32_t h = int16_t(m.heading);
        if (a3 - h < 0 && (a3 - (h - 4096)) < (h - a3)) a3 += 4096;
        const auto& w = kSt05MechWaypoints[mz & 3];
        m.from_4f8 = in.pos; m.to_500 = {{w[0], w[1], w[2]}};
        m.head_to_506 = int16_t(a3); m.head_from_4fe = int16_t(m.heading);
        if (at(mz & 3)) { m.behaviour_09 = 3; break; }
        m.behaviour_09 = 5; m.step_528 = 0; m.flags_440 |= 0x40u;
        break;
    }
    case 3: m.count_444 = 10; st05_mech_pick_attack_8011d6f8(m, in, out); break;   // 0x8011D3AC
    case 5:   // 0x8011D380
        if (m.flags_440 & 0x40u) { m.behaviour_09 = 3; m.flags_440 = uint16_t(m.flags_440 & ~0x40u); }
        else { m.behaviour_09 = 1; m.count_444 = 30; }
        break;
    case 6: m.behaviour_09 = 1; m.count_444 = 15; break;   // 0x8011D3C4
    case 7: m.behaviour_09 = 1; m.count_444 = 30; break;   // 0x8011D3D8
    case 8: m.behaviour_09 = 1; m.count_444 = 90; break;   // 0x8011D3EC
    case 9:   // 0x8011D400
        if ((m.flags_440 & 0x200u) && at(1)) { m.behaviour_09 = 1; m.sub_0a = 0; m.entered_0b = 0; m.count_444 = 10; }
        else walk_to(m, in, out, m.target_zone_52e);
        break;
    case 10: {   // 0x8011D47C
        const uint16_t f = m.flags_440;
        m.flags_440 = uint16_t(f & ~0x40u);
        if (m.life_6e <= 0) { m.flags_440 = uint16_t(f & 0xFF3Fu); m.behaviour_09 = 11; m.sub_0a = 0; m.entered_0b = 0; }
        else if (m.mech_zone == m.target_zone_52e) { m.behaviour_09 = 1; m.sub_0a = 0; m.entered_0b = 0; m.count_444 = 1; }
        else walk_to(m, in, out, m.mech_zone);
        break;
    }
    default: break;   // 2, 4 (0x8011D568) and anything past 10
    }
}

namespace {
void behaviour1_8011b3fc(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    switch (m.sub_0a) {
    case 0:
        m.count_444 = int16_t(m.count_444 - 1);
        if (m.count_444 <= 0) { m.anim_ac = 0; m.sub_0a = 1; }
        break;
    case 1: m.sub_0a = 2; m.count_444 = 150; m.word_448 = 0; break;
    case 2:
        if (m.flags_440 & 0x200u) {   // phase 1: attack from zone 1 only
            if (m.mech_zone == 1) st05_mech_pick_attack_8011d6f8(m, in, out);
            else { m.target_zone_52e = 1; m.flags_440 |= 1u; }
        } else if (st05_mech_pick_zone_8011d580(m, in.rand_442)) {
            m.flags_440 |= 1u;
        } else {
            m.count_444 = int16_t(m.count_444 - 1);
            if (m.count_444 > 0) st05_mech_pick_attack_8011d6f8(m, in, out);
            else { m.target_zone_52e = 1; m.flags_440 |= 1u; }
        }
        break;
    default: break;
    }
}

// 0x8011B534: the jump between zones. +0x0B marks a sub's first tick (animation only).
void behaviour3_8011b534(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    if (!m.entered_0b) {
        m.entered_0b = 1;
        switch (m.sub_0a) {
        case 0: m.anim_ac = 2; break;
        case 1: m.anim_ac = 3; out.sound = 203; break;
        case 3: m.anim_ac = 4; break;
        default: break;
        }
        return;
    }
    switch (m.sub_0a) {
    case 0: {   // turn over 14 ticks toward +0x506
        const int32_t k = m.count_444;
        const int32_t sum = k * m.head_to_506 + (14 - k) * m.head_from_4fe;
        m.count_444 = int16_t(m.count_444 + 1);
        m.heading = uint16_t(sum / 14);
        if (!in.anim_done) break;
        ++m.sub_0a; m.entered_0b = 0; m.heading = uint16_t(m.head_to_506);
        m.count_444 = int16_t(kSt05MechWaypoints[m.target_zone_52e & 3][3] + kSt05MechWaypoints[m.mech_zone & 3][3]);
        break;
    }
    case 1: {   // fly forward 1024 a tick, then land on the target waypoint and aim at the player
        if (m.count_444 & 1) out.dust_cf8c = true;
        out.forward = 1024;
        m.count_444 = int16_t(m.count_444 - 1);
        if (m.count_444 != 0) break;
        // +0x44 = 0 after this tick's move; the snap below replaces its result.
        const auto& w = kSt05MechWaypoints[m.target_zone_52e & 3];
        const std::array<int16_t,3> p{{w[0], w[1], w[2]}};
        out.place = p;
        uint32_t bits = 0;
        if (in.refs) bits = source_facing_80030418(*in.refs, p, in.player, m.heading, {{2, 9, 4}}).bits;
        else out.missing_tables = true;
        const uint16_t to = uint16_t((heading_or_zero(in, out, p[0], p[2], in.player[0], in.player[2]) + 4096u) & 4095u);
        int32_t v;
        if (bits & 1u) { m.turn_dir_52f = -1; v = int32_t(m.heading) - (int32_t(to) - 4096); }
        else { m.turn_dir_52f = 1; v = int32_t(to) - (int32_t(m.heading) - 4096); }
        m.count_444 = int16_t((v & 4095) >> 6);
        ++m.sub_0a;   // +0x0B stays set: sub 2 has no first tick
        break;
    }
    case 2:   // turn 64 a tick
        if (m.count_444 & 1) out.dust_cf8c = true;
        m.heading = uint16_t((m.heading + m.turn_dir_52f * 64) & 4095);
        m.count_444 = int16_t(m.count_444 - 1);
        if (m.count_444 <= 0) { ++m.sub_0a; m.entered_0b = 0; }
        break;
    case 3: if (in.anim_done) m.flags_440 |= 1u; break;
    default: break;
    }
}
} // namespace

St05MechHit st05_mech_hit_8011da0c(St05Mech& m, const std::array<uint32_t,9>& words, const St05MechClass& c, bool byte_74_is_1) noexcept {
    St05MechHit out;
    const auto sound = [&](uint16_t n) { if (out.sound_count < out.sounds.size()) out.sounds[out.sound_count++] = n; };
    const int16_t before = m.life_6e;   // +0xB2
    if (m.behaviour_09 == 3) {   // 0x8011DC28: hits only sound
        for (const auto w : words) if ((w & 0xFFFFFFu) && (w & 0x18000000u)) sound(163);
        return out;
    }
    int32_t weak = 0;   // s3
    for (size_t k = 0; k < 8; ++k) {
        const uint32_t dmg = words[k] & 0xFFFFFFu;
        if (!dmg || !(words[k] & 0x18000000u)) continue;
        m.life_6e = int16_t(m.life_6e - int16_t(dmg)); out.flashed = true;   // +0x186.. = 32767 on the part
        if (k == 0 || k == 4) { weak += int32_t(dmg); sound(162); } else sound(160);
    }
    if (const uint32_t dmg = words[8] & 0xFFFFFFu; dmg && (words[8] & 0x18000000u)) {
        m.life_6e = int16_t(m.life_6e - int16_t(dmg)); out.flashed = true; sound(160);
    }
    if (byte_74_is_1) weak = 0;   // 0x8011DC10
    if (before == m.life_6e) return out;
    if (m.life_6e <= 0) {
        if (m.mech_zone == 1) {   // only in zone 1
            m.flags_440 = uint16_t((m.flags_440 | 4u) & ~0x82u); m.behaviour_09 = 11; m.sub_0a = 0;
            return out;
        }
        m.life_6e = 1;
    }
    if (m.flags_440 & 4u) {
        m.stagger_44a = int16_t(m.stagger_44a + weak);
        if (m.stagger_44a >= int16_t(c.stagger9 * 4)) { m.behaviour_09 = 10; m.sub_0a = 0; m.stagger_44a = 0; }
    }
    if (m.life_6e <= int16_t(c.phase11 << 6)) m.flags_440 |= 0x200u;
    if (m.life_6e <= int16_t(c.phase12 << 6)) m.flags_440 |= 0x400u;
    return out;
}

St05MechStep init_st05_mech_8011adb4(St05Mech& m, uint8_t variant, uint8_t byte_0c, int16_t class_life_byte) noexcept {
    St05MechStep out;
    m = {}; m.variant_03 = variant;
    if (variant == 0) m.heading = uint16_t((uint16_t(byte_0c) << 9) & 0xE00);
    m.flags_440 = 414;
    m.life_6e = int16_t(class_life_byte << 6);
    if (variant == 1) m.state_08 = 3; else if (variant == 0 || variant == 2) m.state_08 = 1;
    m.behaviour_09 = 0; m.sub_0a = 0; m.count_444 = 15;
    m.anim_ac = 0; out.anim_request = 0;
    return out;
}

St05MechStep step_st05_mech(St05Mech& m, const St05MechInputs& in) noexcept {
    St05MechStep out;
    // 0x8011AB58: the player's zone (of 16) and the mech's (of 4; none -> 3).
    m.player_zone = st05_mech_zone(in.player[0], in.player[2], 16);
    m.mech_zone = st05_mech_zone(in.pos[0], in.pos[2], 4); if (m.mech_zone == 4) m.mech_zone = 3;
    switch (m.state_08) {
    case 1:   // 0x8011AFA0
        if (in.dist_520 < 6145) out.gauge = true;
        if (m.flags_440 & 2) out.hit_check = true;
        switch (m.behaviour_09) {   // 0x80131998
        case 0:   // 0x8011B3CC
            if (m.count_444) --m.count_444; else m.behaviour_09 = 1;
            break;
        case 1: behaviour1_8011b3fc(m, in, out); break;
        case 2: case 4: break;   // 0x8011B52C / 0x8011B8F0: jr ra
        case 3: behaviour3_8011b534(m, in, out); break;
        default: out.behaviour_unported = true; break;
        }
        if (m.flags_440 & 1) {   // 0x8011B020; +0x0A is cleared as a halfword (+0x0B too)
            st05_mech_chooser_8011d1e0(m, in, out); m.sub_0a = 0; m.entered_0b = 0; m.flags_440 = uint16_t(m.flags_440 & ~1u);
        }
        if (m.stagger_44a) --m.stagger_44a;
        break;
    case 2: out.released = true; break;   // 0x8011B094
    case 3:   // 0x8011B0B4: the drop-in (subs 0x80100510 by +9)
        switch (m.behaviour_09) {
        case 4:   // 0x8011B234
            m.flags_440 = uint16_t((m.flags_440 & 0xFE7Fu) | 0x10u);
            out.place = std::array<int16_t,3>{{2048, -1, 10752}}; m.vy_46 = -5120; m.behaviour_09 = 3; m.heading = 0;
            break;
        case 5:   // 0x8011B298
            m.flags_440 |= 0x180u;
            out.place = std::array<int16_t,3>{{1024, -10240, 8448}}; m.behaviour_09 = 3; m.sub_0a = 1; m.vy_46 = 0;
            break;
        case 3:   // 0x8011B1B8 (falls into 6's landing check when +0x0A is set)
            m.anim_ac = 17; m.vy_46 = int16_t(m.vy_46 + 128); out.fall_dy = m.vy_46;
            if (m.sub_0a == 0) break;
            [[fallthrough]];
        case 6:   // 0x8011B334
            if (m.behaviour_09 == 6) { m.vy_46 = int16_t(m.vy_46 + 128); out.fall_dy = m.vy_46; }
            if (int32_t(in.pos[1]) + (out.fall_dy ? *out.fall_dy : 0) >= 0) {
                out.place = std::array<int16_t,3>{{in.pos[0], -1, in.pos[2]}}; m.vy_46 = 0;
                m.anim_ac = 19; out.anim_request = 19; out.dust_cf8c = true; m.behaviour_09 = 0;
            }
            break;
        case 7: m.flags_440 &= 0xFE7Fu; m.behaviour_09 = 0; break;   // 0x8011B3A0
        default: break;
        }
        break;
    default: break;
    }
    return out;
}

} // namespace l3
