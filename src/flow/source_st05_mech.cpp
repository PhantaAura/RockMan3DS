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
    m.from_4f8 = m.pos_14; m.to_500 = {{w[0], w[1], w[2]}};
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
    const auto at = [&](uint8_t zone) { return m.pos_14[0] == kSt05MechWaypoints[zone][0] && m.pos_14[2] == kSt05MechWaypoints[zone][2]; };
    switch (m.behaviour_09) {
    case 1: {   // 0x8011D230: to the own zone's waypoint first, facing the target zone
        const uint8_t tz = m.target_zone_52e, mz = m.mech_zone;
        if (tz == mz) break;
        int32_t a3 = int32_t(uint32_t(mz - tz + 4) << 10); if (tz == 3) a3 += 2048; a3 &= 4095;
        const int32_t h = int16_t(m.heading);
        if (a3 - h < 0 && (a3 - (h - 4096)) < (h - a3)) a3 += 4096;
        const auto& w = kSt05MechWaypoints[mz & 3];
        m.from_4f8 = m.pos_14; m.to_500 = {{w[0], w[1], w[2]}};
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
        m.fwd_44 = 1024; st05_mech_move_8002fea4(m, in.refs, 1024, 0, out);
        m.count_444 = int16_t(m.count_444 - 1);
        if (m.count_444 != 0) break;
        m.fwd_44 = 0;   // snap +0x14 only: the fixed +0x1C keeps the flight's value, as the original
        const auto& w = kSt05MechWaypoints[m.target_zone_52e & 3];
        const std::array<int16_t,3> p{{w[0], w[1], w[2]}};
        m.pos_14 = p;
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
            m.flags_440 = uint16_t((m.flags_440 | 4u) & ~0x82u); m.behaviour_09 = 11; m.sub_0a = 0; m.entered_0b = 0;
            return out;
        }
        m.life_6e = 1;
    }
    if (m.flags_440 & 4u) {
        m.stagger_44a = int16_t(m.stagger_44a + weak);
        if (m.stagger_44a >= int16_t(c.stagger9 * 4)) { m.behaviour_09 = 10; m.sub_0a = 0; m.entered_0b = 0; m.stagger_44a = 0; }
    }
    if (m.life_6e <= int16_t(c.phase11 << 6)) m.flags_440 |= 0x200u;
    if (m.life_6e <= int16_t(c.phase12 << 6)) m.flags_440 |= 0x400u;
    return out;
}

void st05_mech_place(St05Mech& m, const std::array<int16_t,3>& pos) noexcept {
    m.pos_14 = pos;
    for (size_t a = 0; a < 3; ++a) m.fixed_1c[a] = int32_t(uint32_t(uint16_t(pos[a])) << 16);
}

void st05_mech_move_8002fea4(St05Mech& m, const ReferenceTables* refs, int16_t forward, int16_t vertical, St05MechStep& out) noexcept {
    std::array<int32_t,3> d{{0, int32_t(vertical) * 4096, 0}};   // vertical is not turned by RotMatrixY
    if (forward) {
        if (!refs) out.missing_tables = true;
        else { const auto r = reference_player_motion_delta(*refs, m.heading, forward, vertical, 0); d = {{r.dx_fixed, r.dy_fixed, r.dz_fixed}}; }
    }
    for (size_t a = 0; a < 3; ++a) {
        m.fixed_1c[a] = int32_t(uint32_t(m.fixed_1c[a]) + uint32_t(d[a]));
        m.pos_14[a] = reference_fixed_to_short_80030150(m.fixed_1c[a]);
    }
}

void st05_mech_zones_8011ab58(St05Mech& m, const std::array<int16_t,3>& player) noexcept {
    m.player_zone = st05_mech_zone(player[0], player[2], 16);
    m.mech_zone = st05_mech_zone(m.pos_14[0], m.pos_14[2], 4); if (m.mech_zone == 4) m.mech_zone = 3;
}

St05MechStep init_st05_mech_8011adb4(St05Mech& m, uint8_t variant, uint8_t byte_0c, int16_t class_life_byte,
                                     const std::array<int16_t,3>& pos, const std::array<int16_t,3>& player) noexcept {
    St05MechStep out;
    m = {}; m.variant_03 = variant;
    st05_mech_place(m, pos);
    if (variant == 0) m.heading = uint16_t((uint16_t(byte_0c) << 9) & 0xE00);
    m.flags_440 = 414;
    m.life_6e = int16_t(class_life_byte << 6);
    if (variant == 1) m.state_08 = 3; else if (variant == 0 || variant == 2) m.state_08 = 1;
    m.behaviour_09 = 0; m.sub_0a = 0; m.entered_0b = 0;
    m.anim_ac = 0; out.anim_request = 0;
    m.mech_zone = 1; m.target_zone_52e = 1; m.arm_b_52b = 0; m.arm_a_52a = 0; m.count_444 = 15;
    st05_mech_zones_8011ab58(m, player);   // the entry's tail runs after the init state too
    return out;
}

namespace {
// 0x8011B8F8: the hop between two points (+0x4F8 -> +0x500) over 28 ticks (56 when +0x528 is set).
void behaviour5_8011b8f8(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    if (!m.entered_0b) {
        m.entered_0b = 1;
        switch (m.sub_0a) {
        case 0: m.anim_ac = 16; break;
        case 1: m.anim_ac = 17; out.sound = 201; break;
        case 2: m.anim_ac = 18; break;
        default: break;
        }
    } else {
        switch (m.sub_0a) {
        case 0:
            if (!in.anim_done) break;
            ++m.sub_0a; m.entered_0b = 0; m.air_74 = 1;
            m.vy_46 = m.step_528 ? int16_t(-3584) : int16_t(-1792); m.count_444 = 0;
            break;
        case 1: if (in.anim_done) { ++m.sub_0a; m.entered_0b = 0; } break;
        case 3: if (in.anim_done) m.flags_440 |= 1u; break;
        default: break;
        }
    }
    if (!m.air_74) return;
    const int32_t n = m.step_528 ? 56 : 28;
    m.vy_46 = int16_t(m.vy_46 + 128);
    st05_mech_move_8002fea4(m, in.refs, 0, m.vy_46, out);
    const int32_t k = m.count_444;
    m.pos_14[0] = int16_t((k * m.to_500[0] + (n - k) * m.from_4f8[0]) / n);
    m.pos_14[2] = int16_t((k * m.to_500[2] + (n - k) * m.from_4f8[2]) / n);
    int32_t from = m.head_from_4fe, to = m.head_to_506;   // the one 2048+ behind gets +4096
    if (to - from >= 2048) from = int16_t(uint16_t(from + 4096));
    else if (from - to >= 2048) to = int16_t(uint16_t(to + 4096));
    m.heading = uint16_t((k * to + (n - k) * from) / n);
    m.count_444 = int16_t(m.count_444 + 1);
    if (m.pos_14[1] >= 0) {   // landed: on +0x500, +0x1A = 0
        m.pos_14 = m.to_500; out.sound = 202; m.heading = uint16_t(m.head_to_506);
        m.from_4f8 = m.to_500; m.head_from_4fe = m.head_to_506;
        m.sub_0a = 3; m.fwd_44 = 0; m.vy_46 = 0; m.air_74 = 0; m.anim_ac = 19;
        out.dust_cf8c = true; out.quake = true;
    }
    for (size_t a = 0; a < 3; ++a) m.fixed_1c[a] = int32_t(uint32_t(uint16_t(m.pos_14[a])) << 16);
}
} // namespace

namespace {
struct SinCos { int32_t s = 0, c = 0; };
SinCos sincos(const St05MechInputs& in, St05MechStep& out, int32_t angle) noexcept {
    if (!in.refs || !in.refs->scalar_quarter_known) { out.missing_tables = true; return {}; }
    return {reference_rsin_8007a060(*in.refs, angle), reference_rcos_8007a12c(*in.refs, angle)};
}
uint32_t isqrt(uint32_t v) noexcept {   // CANDIDATE: 0x8007A578 as an exact integer sqrt (see source_target_e008.h)
    uint32_t r = 0, b = 1u << 30;
    while (b > v) b >>= 2;
    while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
    return r;
}
uint32_t dist3_800302e4(const std::array<int16_t,3>& a, const std::array<int16_t,3>& b) noexcept {
    uint32_t sum = 0;
    for (size_t k = 0; k < 3; ++k) { const int32_t d = int16_t(uint16_t(b[k] - a[k])); sum += uint32_t(d * d); }
    return isqrt(sum);
}
} // namespace

void st05_mech_gun_8011c9b0(const St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    St05MechShot sh;
    const uint8_t mode = m.step_528;
    sh.type_0f = mode & 1u;
    int32_t spread = 0;
    if (!sh.type_0f) spread = (mode & 2u) ? int32_t(in.rand_442 & 127u) - 64 : int32_t(in.rand_442 & 31u) - 16;
    const auto sc = sincos(in, out, int32_t(int16_t(m.heading)) + int16_t(spread) + 2048);
    sh.aim[0] = int16_t(uint16_t(m.pos_14[0]) + uint16_t(uint32_t(sc.s * int32_t(in.dist_520)) >> 12));
    sh.aim[1] = int16_t(uint16_t(in.player_3aa) + (sh.type_0f ? 80u : 0u));
    sh.aim[2] = int16_t(uint16_t(m.pos_14[2]) + uint16_t(uint32_t(sc.c * int32_t(in.dist_520)) >> 12));
    if (sh.type_0f) sh.start = {{int16_t(in.body_180[0] + ((sc.s * 3) >> 5)), int16_t(in.body_180[1] - 60), int16_t(in.body_180[2] + ((sc.c * 3) >> 5))}};
    else sh.start = {{int16_t(in.body_180[0] + (sc.s >> 4)), int16_t(in.body_180[1] + 256), int16_t(in.body_180[2] + (sc.c >> 4))}};
    if (sh.type_0f) { sh.launch_934 = true; sh.a2 = (mode & 2u) ? 120 : 40; sh.a3 = int32_t(m.timer_526) << 9; sh.sound = 206; }
    else { sh.a2 = (mode & 2u) ? 128 : 96; sh.sound = 227; }
    sh.muzzle = sh.type_0f;
    out.shot = sh;
}

void st05_mech_mortar_8011ce1c(const St05MechInputs& in, St05MechStep& out) noexcept {
    St05MechShot sh;
    sh.type_0f = 1;
    const auto sc = sincos(in, out, int32_t(in.rand_442 & 4095u));
    const int32_t r = int32_t((uint32_t(in.rand_442) << 18) >> 22) + 128;
    sh.aim = {{int16_t(in.player[0] + ((sc.s * r) >> 12)), in.player[1], int16_t(in.player[2] + ((sc.c * r) >> 12))}};
    sh.start = {{in.body_180[0], int16_t(in.body_180[1] - 260), in.body_180[2]}};
    sh.launch_934 = true; sh.a2 = 50; sh.a3 = 0; sh.sound = 206;
    out.shot = sh;
}

void st05_mech_wave_8011cc64(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    const auto sc = sincos(in, out, int32_t(int16_t(m.heading)) + 2048);
    const int32_t k = int32_t(m.sub_0a) + 4;
    const std::array<int16_t,3> pt{{int16_t(uint16_t(m.pos_14[0]) + uint16_t((sc.s * k) >> 6)), int16_t(-1),
                                    int16_t(uint16_t(m.pos_14[2]) + uint16_t((sc.c * k) >> 6))}};
    out.wave = pt;
    if (in.dist_520 + 512u < dist3_800302e4(m.pos_14, pt) && m.sub_0a >= 61) m.flags_440 = uint16_t(m.flags_440 & ~0x40u);
    if (in.wave_blocked && in.wave_blocked(in.world_ctx, pt)) m.flags_440 = uint16_t(m.flags_440 & ~0x40u);
}

namespace {
// 0x8011BCF4: gun volleys. +0x528 picks the arm and pace (0 / 2 bullets, 1 / 3 missiles; 2 fires every tick).
void behaviour6_8011bcf4(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    if (!m.entered_0b) {
        m.entered_0b = 1;
        m.anim_ac = m.sub_0a == 0 ? 64 : (m.sub_0a == 255 ? 66 : 65);
    } else if (m.sub_0a == 0) {
        if (in.anim_done) {
            m.sub_0a = 1; m.entered_0b = 0;
            if (in.rand_442 & 1u) {
                if (m.arm_a_52a == 3 || (m.flags_440 & 0x400u)) { m.step_528 = 2; m.shots_529 = 32; } else { m.step_528 = 0; m.shots_529 = 8; }
                m.arm_a_52a = uint8_t((m.arm_a_52a + 1) & 3);
            } else {
                if (m.arm_b_52b == 3 || (m.flags_440 & 0x400u)) { m.step_528 = 3; m.shots_529 = 8; } else { m.step_528 = 1; m.shots_529 = 4; }
                m.arm_b_52b = uint8_t((m.arm_b_52b + 1) & 3);
            }
        }
    } else if (m.sub_0a == 255) {
        if (in.anim_done) m.flags_440 |= 1u;
    } else if (m.step_528 == 2 || in.anim_done) {
        m.timer_526 = 0;
        st05_mech_gun_8011c9b0(m, in, out);
        m.sub_0a = m.sub_0a < m.shots_529 ? uint8_t(m.sub_0a + 1) : uint8_t(255);
        m.entered_0b = 0; out.anim_restart = true;   // +0xAD = 255
    }
    (void)st05_mech_turn_8011d0e8(m, in, 2, (m.flags_440 & 0x400u) ? 24 : 8, out);
}

// 0x8011BF0C: the ground wave, a step every second tick until 0x8011CC64 clears +0x440 bit 0x40.
void behaviour7_8011bf0c(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    if (!m.entered_0b) {
        m.entered_0b = 1;
        if (m.sub_0a == 0) m.anim_ac = 8;
        else if (m.sub_0a == 1) { out.sound = 207; m.anim_ac = 9; }
        else m.anim_ac = m.sub_0a == 255 ? 10 : 9;
    } else if (m.sub_0a == 0) {
        if (in.anim_done) { m.sub_0a = 1; m.entered_0b = 0; m.count_444 = 0; m.flags_440 |= 0x40u; }
    } else if (m.sub_0a == 255) {
        if (in.anim_done) m.flags_440 |= 1u;
    } else {
        ++m.sub_0a;
        m.count_444 = int16_t(m.count_444 + 1);
        if ((m.count_444 & 1) == 0) {
            st05_mech_wave_8011cc64(m, in, out);
            if (!(m.flags_440 & 0x40u)) { m.sub_0a = 255; m.entered_0b = 0; }
        }
    }
    (void)st05_mech_turn_8011d0e8(m, in, 2, (m.flags_440 & 0x400u) ? 6 : 2, out);
}

// 0x8011C09C: mortar rounds every 4th tick for 60 ticks after animation frame 16.
void behaviour8_8011c09c(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    if (!m.entered_0b) { m.entered_0b = 1; m.anim_ac = 67; }
    else if (m.sub_0a == 0) { if (in.anim_frame_a4 == 16) { m.sub_0a = 1; m.count_444 = 0; } }
    else if (m.sub_0a == 1) {
        m.count_444 = int16_t(m.count_444 + 1);
        if ((m.count_444 & 3) == 0) st05_mech_mortar_8011ce1c(in, out);
        if (m.count_444 >= 61) m.flags_440 |= 1u;
    }
    (void)st05_mech_turn_8011d0e8(m, in, 2, (m.flags_440 & 0x400u) ? 16 : 4, out);
}
} // namespace

namespace {
constexpr std::array<uint8_t,12> kSt05MechDeathParts{{12, 9, 6, 3, 11, 8, 5, 2, 10, 7, 4, 1}};   // 0x80131A4C

void end9(St05Mech& m) noexcept { m.fwd_44 = 0; m.spin_52 = 0; m.sub_0a = 3; m.entered_0b = 0; }   // 0x8011C5AC

// 0x8011C198 (subs 0x80100530): close range. Turn (sub 1), then a spin with shots (2) or shots while
// turning (4); +0x52E is reset to the own zone so the chooser hops back afterwards.
void behaviour9_8011c198(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    if (!m.entered_0b) {
        m.entered_0b = 1;
        switch (m.sub_0a) {
        case 0: m.anim_ac = 2; break;
        case 1: m.anim_ac = 3; out.sound = 204; break;
        case 3: m.anim_ac = 4; break;
        default: break;
        }
        return;
    }
    switch (m.sub_0a) {
    case 0:   // 0x8011C258
        if (!in.anim_done) break;
        m.target_zone_52e = m.mech_zone;
        if (m.flags_440 & 0x400u) { m.count_444 = 120; m.shots_529 = 0; }
        else { m.count_444 = 60; m.shots_529 = uint8_t(in.rand_442 & 3u); }
        m.sub_0a = 1; m.entered_0b = 0;
        break;
    case 1: {   // 0x8011C2A8
        if (m.count_444 & 1) out.dust_cf8c = true;
        m.count_444 = int16_t(m.count_444 - 1);
        if (m.count_444 == 0) { m.sub_0a = 2; m.step_528 = uint8_t(in.rand_442 & 1u); m.count_444 = (in.rand_442 & 1u) ? 112 : 144; }
        const uint32_t bits = st05_mech_turn_8011d0e8(m, in, 2, (m.flags_440 & 0x400u) ? 16 : 8, out);
        if ((bits & 2u) && m.shots_529 == 0) { m.count_444 = 64; m.step_528 = 0; m.sub_0a = 4; }
        break;
    }
    case 2: {   // 0x8011C35C: the spin
        if (m.count_444 & 1) out.dust_cf8c = true;
        if (int16_t(m.count_444) % 10 == 0) out.sound = 205;
        const int16_t old = m.count_444; m.count_444 = int16_t(m.count_444 - 1);
        if (old == 0) { end9(m); break; }
        if (m.step_528) {
            if (m.spin_52 < 128) m.spin_52 = int16_t(m.spin_52 + 4);
            else {
                m.fwd_44 = (m.flags_440 & 0x200u) ? 0 : int16_t(in.rand_442 & 1023u);
                if (m.count_444 >= 48 && in.dist_520 >= 768) { m.timer_526 = 5; st05_mech_gun_8011c9b0(m, in, out); }
            }
        } else {
            if (m.spin_52 < 64) m.spin_52 = int16_t(m.spin_52 + 2);
            else {
                m.fwd_44 = (m.flags_440 & 0x200u) ? 0 : int16_t(in.rand_442 & 511u);
                if (uint16_t(uint16_t(m.count_444) - 48u) < 33u && in.dist_520 >= 768) st05_mech_gun_8011c9b0(m, in, out);
            }
        }
        m.heading = uint16_t((m.heading + uint16_t(m.spin_52)) & 4095u);
        st05_mech_move_8002fea4(m, in.refs, m.fwd_44, 0, out);
        break;
    }
    case 3: if (in.anim_done) m.flags_440 |= 1u; break;   // 0x8011C518
    case 4: {   // 0x8011C53C: shots while turning
        if (m.count_444 & 1) out.dust_cf8c = true;
        (void)st05_mech_turn_8011d0e8(m, in, 2, (m.flags_440 & 0x400u) ? 32 : 16, out);
        const int16_t old = m.count_444; m.count_444 = int16_t(m.count_444 - 1);
        if (old == 0) { end9(m); break; }
        if ((m.count_444 & 3) == 0) st05_mech_gun_8011c9b0(m, in, out);
        break;
    }
    default: break;
    }
}

// 0x8011C5D8: the stagger (28 ticks); re-arms +0x440 bit 4 and asks the chooser at the end.
void behaviour10_8011c5d8(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    if (m.sub_0a == 0) {
        m.sub_0a = 1; m.anim_ac = 32; m.fwd_44 = 0; m.count_444 = 28; m.word_448 = 0; m.flags_440 = uint16_t(m.flags_440 & ~4u);
    } else if (m.sub_0a != 1) return;
    m.count_444 = int16_t(m.count_444 - 1);
    if (m.count_444 <= 0) m.flags_440 |= 5u;
    st05_mech_move_8002fea4(m, in.refs, int16_t(m.fwd_44 << 3), 0, out);
    if (in.wall_8004b414) in.wall_8004b414(in.world_ctx, m.pos_14, m.fixed_1c);
    const int16_t y = in.floor_80048e6c ? in.floor_80048e6c(in.world_ctx, m.pos_14) : m.pos_14[1];
    m.pos_14[1] = y; m.fixed_1c[1] = int32_t(uint32_t(uint16_t(y)) << 16);
    const int32_t dy = int32_t(y) - m.prev_pos_2c[1];
    if (dy > 32 || dy < -32) { m.pos_14 = m.prev_pos_2c; m.fixed_1c = m.prev_fixed_34; }
}

// 0x8011C720: the defeat (story flag 0x660; 1.0 ends here). Parts burst one by one, the body sinks,
// a last blast, then state 2 releases the actor.
void behaviour11_8011c720(St05Mech& m, const St05MechInputs& in, St05MechStep& out) noexcept {
    if (in.player_life_6e >= 0) out.defeated_660 = true;
    switch (m.sub_0a) {
    case 0: {
        const auto& w = kSt05MechWaypoints[1];
        st05_mech_place(m, {{w[0], w[1], w[2]}}); m.sub_0a = 1;
        break;
    }
    case 1:
        m.anim_ac = 32;
        if ((m.entered_0b & 3) == 0) out.part_burst = kSt05MechDeathParts[(m.entered_0b >> 2) % kSt05MechDeathParts.size()];
        m.entered_0b = uint8_t(m.entered_0b + 1);
        if (m.entered_0b >= 48) { m.entered_0b = 0; m.vy_46 = 0; m.sub_0a = 2; }
        break;
    case 2:
        m.vy_46 = int16_t(m.vy_46 + 128);
        st05_mech_move_8002fea4(m, in.refs, 0, m.vy_46, out);
        if (in.body_180[1] >= -100) m.sub_0a = 3;
        break;
    case 3:
        out.big_blast = std::array<int16_t,3>{{m.pos_14[0], int16_t(-1), m.pos_14[2]}};
        m.state_08 = 2; m.behaviour_09 = 0; m.sub_0a = 0; m.entered_0b = 0;
        break;
    default: break;
    }
}
} // namespace

St05MechStep step_st05_mech(St05Mech& m, const St05MechInputs& in) noexcept {
    St05MechStep out;
    const uint8_t anim_before = m.anim_ac;
    m.prev_pos_2c = m.pos_14; m.prev_fixed_34 = m.fixed_1c;   // 0x8011AA24: +0x2C / +0x34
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
        case 5: behaviour5_8011b8f8(m, in, out); break;
        case 6: behaviour6_8011bcf4(m, in, out); break;
        case 7: behaviour7_8011bf0c(m, in, out); break;
        case 8: behaviour8_8011c09c(m, in, out); break;
        case 9: behaviour9_8011c198(m, in, out); break;
        case 10: behaviour10_8011c5d8(m, in, out); break;
        case 11: behaviour11_8011c720(m, in, out); break;
        default: out.behaviour_unported = true; break;
        }
        if (m.flags_440 & 1) {   // 0x8011B020; +0x0A is cleared as a halfword (+0x0B too)
            st05_mech_chooser_8011d1e0(m, in, out); m.sub_0a = 0; m.entered_0b = 0; m.flags_440 = uint16_t(m.flags_440 & ~1u);
        }
        if (m.stagger_44a) --m.stagger_44a;
        break;
    case 2: out.released = true; break;   // 0x8011B094
    case 3:   // 0x8011B0B4: driven from outside (+9 set by a script); subs 0x80100510 by +9
        switch (m.behaviour_09) {
        case 1:   // 0x8011B0F8
            m.anim_ac = 16;
            if (in.anim_frame_a4 == 4) { m.count_444 = 120; m.flags_440 = uint16_t(m.flags_440 & ~0x10u); ++m.behaviour_09; }
            break;
        case 2:   // 0x8011B134
            if (m.count_444 & 1) out.dust_cf8c = true;
            m.count_444 = int16_t(m.count_444 - 1);
            if (m.count_444 == 2) m.flags_440 |= 0x10u;
            if (m.count_444 == 0) { m.vy_46 = -4096; ++m.behaviour_09; }
            m.heading = uint16_t((m.heading + 6) & 4095);
            break;
        case 3:   // 0x8011B1B8: rise / fall with no floor check
            m.anim_ac = 17; m.vy_46 = int16_t(m.vy_46 + 128);
            st05_mech_move_8002fea4(m, in.refs, 0, m.vy_46, out);
            m.fixed_1c[1] = int32_t(uint32_t(uint16_t(m.pos_14[1])) << 16);
            if (m.sub_0a) out.part_colour = 8456;
            break;
        case 4:   // 0x8011B234
            m.flags_440 = uint16_t((m.flags_440 & 0xFE7Fu) | 0x10u);
            st05_mech_place(m, {{2048, -1, 10752}}); m.vy_46 = -5120; m.behaviour_09 = 3; m.heading = 0;
            out.anim_restart = true;   // +0xAD = 0
            break;
        case 5:   // 0x8011B298
            m.flags_440 |= 0x180u;
            st05_mech_place(m, {{1024, -10240, 8448}}); m.behaviour_09 = 3; m.sub_0a = 1; m.vy_46 = 0;
            out.anim_restart = true; out.part_colour = 8456;
            break;
        case 6:   // 0x8011B334: fall and land at y -1
            m.vy_46 = int16_t(m.vy_46 + 128);
            st05_mech_move_8002fea4(m, in.refs, 0, m.vy_46, out);
            if (m.pos_14[1] >= 0) {
                m.pos_14[1] = -1; m.fwd_44 = 0; m.vy_46 = 0; m.anim_ac = 19; out.dust_cf8c = true; m.behaviour_09 = 0;
            }
            m.fixed_1c[1] = int32_t(uint32_t(uint16_t(m.pos_14[1])) << 16);
            break;
        case 7: m.flags_440 &= 0xFE7Fu; m.behaviour_09 = 0; break;   // 0x8011B3A0
        default: break;
        }
        break;
    default: break;
    }
    if (m.anim_ac != anim_before || out.anim_restart) out.anim_request = m.anim_ac;
    st05_mech_zones_8011ab58(m, in.player);   // 0x8011AB58, after the state
    return out;
}

} // namespace l3
