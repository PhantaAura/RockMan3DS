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
        switch (m.behaviour_09) {
        case 0:   // 0x8011B3CC
            if (m.count_444) --m.count_444; else m.behaviour_09 = 1;
            break;
        default: out.behaviour_unported = true; break;
        }
        if (m.flags_440 & 1) { out.chooser = true; m.sub_0a = 0; m.flags_440 = uint16_t(m.flags_440 & ~1u); }
        if (m.count_44a) --m.count_44a;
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
                m.anim_ac = 19; out.anim_request = 19; out.landing_dust = true; m.behaviour_09 = 0;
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
