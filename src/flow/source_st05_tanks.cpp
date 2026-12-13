#include "legends3ds/source_st05_tanks.h"
#include "legends3ds/class20_03_behavior.h"
#include <cstdlib>
#include <cmath>

namespace l3 {
namespace {

const St05TankNode& node(const St05TankData& d, uint8_t index, uint8_t n) noexcept { return d.paths[index < 3 ? index : 0][n < 14 ? n : 0]; }
int32_t dist2(int16_t x, int16_t z, const St05TankNode& n) noexcept { const int32_t dx = x - n.x, dz = z - n.z; return dx * dx + dz * dz; }
bool in_box(int16_t x, int16_t z, const St05TankNode& n) noexcept {   // unsigned (x - (n.x - w/2)) < w, same for z
    const uint32_t ux = uint32_t(int32_t(x) - (int32_t(n.x) - (n.w >> 1))), uz = uint32_t(int32_t(z) - (int32_t(n.z) - (n.h >> 1)));
    return ux < uint32_t(int32_t(n.w)) && uz < uint32_t(int32_t(n.h));
}
uint8_t quadrant(uint16_t heading) noexcept { return uint8_t(((heading + 512) & 0xFFF) >> 10); }
void set_target(St05Tank& t, const St05TankData& d) noexcept {
    const auto& c = node(d, t.index_03, t.blk.cur_node); t.blk.target_x = c.x; t.blk.target_z = c.z;
}
// Move to the next node through link k of the current one (b1 / b2's 0x80114E88 / 0x801155EC).
void advance(St05Tank& t, const St05TankData& d, int k) noexcept {
    const auto& c = node(d, t.index_03, t.blk.cur_node);
    t.blk.prev_node = t.blk.cur_node; t.blk.prev_id_49 = int8_t(c.id);
    const int8_t next = c.links[size_t(k & 3)];
    if (next >= 0) t.blk.cur_node = uint8_t(next);
    set_target(t, d);
}
// 0x80116528: turn around on the current segment.
void reverse_segment(St05Tank& t, const St05TankData& d) noexcept {
    const auto& c = node(d, t.index_03, t.blk.cur_node), &p = node(d, t.index_03, t.blk.prev_node);
    t.blk.prev_id_49 = int8_t(c.id); t.blk.target_x = p.x; t.blk.target_z = p.z;
    std::swap(t.blk.cur_node, t.blk.prev_node);
    t.blk.dir_4a = int8_t((t.blk.dir_4a + 2) & 3);
}
int pick(const std::array<uint8_t,4>& cand, int count, uint16_t rand_02) noexcept {
    const int r = (rand_02 & 3) % count; int s = 0;
    for (int k = 0; k < 4; ++k) { s += cand[size_t(k)]; if (r < s) return k; }
    return 4;
}
// 0x80115E98: choose the next link (4 = none).
int choose_80115e98(St05Tank& t, const St05TankData& d, const St05TankInputs& in) noexcept {
    std::array<uint8_t,4> cand{}; int count = 0;
    const auto& c = node(d, t.index_03, t.blk.cur_node);
    bool done = false;
    if (t.index_03 == 1) {   // tank 1 heads for the player's quadrant when it can
        const uint8_t q = quadrant(in.heading_to_player); const int8_t l = c.links[q];
        if (l != -1 && l != t.blk.prev_id_49 && !(t.blk.blocked_50 & (0x8000u >> q))) { cand[q] = 1; count = 1; done = true; }
    }
    if (!done) {
        for (int k = 0; k < 4; ++k) {
            const int8_t l = c.links[size_t(k)];
            if (l == -1 || l == t.blk.prev_id_49 || (t.blk.blocked_50 & (0x8000u >> k))) continue;
            cand[size_t(k)] = 1; ++count;
        }
        if (t.index_03 == 0) {   // tank 0 avoids it
            const uint8_t q = quadrant(in.heading_to_player);
            if (cand[q] && count >= 2) { cand[q] = 0; --count; }
        }
    }
    t.blk.blocked_50 = 0;   // 0x80116034 (branch delay slot: always)
    return count == 0 ? 4 : pick(cand, count, t.blk.rand_02);
}
// 0x801160F8: a side link of the current node when the straight one exists (4 = none).
int choose_801160f8(const St05Tank& t, const St05TankData& d) noexcept {
    std::array<uint8_t,4> cand{}; int count = 0;
    const auto& c = node(d, t.index_03, t.blk.cur_node);
    const int left = (t.blk.dir_4a - 1) & 3, right = (t.blk.dir_4a + 1) & 3;
    if (c.links[size_t(left)] != -1) { cand[size_t(left)] = 1; ++count; }
    if (c.links[size_t(right)] != -1) { cand[size_t(right)] = 1; ++count; }
    if (c.links[size_t(t.blk.dir_4a & 3)] == -1 || count == 0) return 4;
    return pick(cand, count, t.blk.rand_02);
}
int16_t half_max(const St05TankData& d, uint8_t i) noexcept { return int16_t(d.max_speed[i < 3 ? i : 0] >> 1); }
void decel_walk(St05Tank& t, St05TankStep& out, int16_t limit, bool reverse) noexcept {
    if (t.speed_44 > limit) t.speed_44 = int16_t(t.speed_44 - t.accel_4c);
    out.walk = reverse ? int16_t(-t.speed_44) : t.speed_44;
}
void accel_walk(St05Tank& t, const St05TankData& d, St05TankStep& out, bool reverse) noexcept {
    if (t.speed_44 < d.max_speed[t.index_03 < 3 ? t.index_03 : 0]) t.speed_44 = int16_t(t.speed_44 + t.accel_4c);
    out.walk = reverse ? int16_t(-t.speed_44) : t.speed_44;
}
void done(St05Tank& t) noexcept { t.blk.flags |= kTankBlkDone; }

void b0(St05Tank& t, St05TankStep& out) noexcept {   // 0x8011466C
    if (t.sub_0a == 0) { t.sub_0a = 1; t.anim_ac = 0; t.speed_44 = 0; t.blk.count_04 = 60; t.blk.count_08 = 0; t.blk.flags &= uint16_t(~kTankBlkReverse); out.anim_request = 0; }
    if (--t.blk.count_04 < 0) done(t);
}
void b1(St05Tank& t, const St05TankData& d, const St05TankInputs& in, St05TankStep& out) noexcept {   // 0x80131424[index]
    t.sub_0a = t.index_03;
    if (t.sub_0b == 0) {
        t.sub_0b = 1; t.accel_4c = int16_t(d.accel[t.index_03 < 3 ? t.index_03 : 0] >> 1); t.blk.count_08 = 0;
        t.blk.flags &= uint16_t(t.index_03 == 0 ? ~0x110u : ~0x100u);   // + 0x80036470(+0x32C) for 0 / 2
    }
    if (dist2(in.x, in.z, node(d, t.index_03, t.blk.cur_node)) <= 0x1FFFFF) {
        const int k = choose_80115e98(t, d, in);
        advance(t, d, k);
        if ((k & 3) != t.blk.dir_4a) { t.behaviour_09 = 3; t.sub_0a = 0; t.sub_0b = 0; out.rider.byte_0e_or |= 4; }
        t.blk.dir_4a = int8_t(k & 3);
        if (t.index_03 == 0) t.blk.flags &= uint16_t(~kTankBlkFloor);
    } else {
        t.heading_56 = uint16_t((t.heading_56 + in.turn_to_target_2048) & 0xFFF);
    }
    accel_walk(t, d, out, false);
    if (t.index_03 == 1 || t.blk.count_52 != 0 || !(t.blk.flags & kTankBlkFloor)) return;
    if (t.index_03 == 2 && in.player_dist2_80 > 0x120000) return;
    t.blk.flags |= 0x21;
    if (t.index_03 == 0) reverse_segment(t, d);
}
void b2(St05Tank& t, const St05TankData& d, const St05TankInputs& in, St05TankStep& out) noexcept {   // 0x80131430[index]: 0x80115430 / 0x801157E4
    t.sub_0a = t.index_03;
    const auto& prev = node(d, t.index_03, t.blk.prev_node);
    switch (t.sub_0b) {
    case 0:
        t.sub_0b = 2; t.blk.flags |= kTankBlkReverse; t.accel_4c = int16_t(d.accel[t.index_03 < 3 ? t.index_03 : 0] >> 1);
        if (t.blk.flags & kTankBlkTurnBack) {
            const int k = (t.blk.dir_4a + 2) & 3;
            if (prev.links[size_t(k)] != -1) {
                t.sub_0b = 3; t.blk.blocked_50 |= uint16_t(0x8000u >> ((t.blk.dir_4b + 2) & 3));
                goto sub3;
            }
        }
        t.blk.flags &= uint16_t(~kTankBlkTurnBack);
        [[fallthrough]];
    case 2:
        if (dist2(in.x, in.z, node(d, t.index_03, t.blk.cur_node)) <= 0x1FFFFF) {
            int k = choose_801160f8(t, d);
            if (k != 4) { t.sub_0b = 3; k = t.blk.dir_4a; }
            else {
                k = choose_80115e98(t, d, in);
                if (int8_t(k) != t.blk.dir_4a) { t.behaviour_09 = 4; t.sub_0a = 0; t.sub_0b = 0; t.blk.flags |= kTankBlkTurnBack; out.rider.byte_0e_or |= 4; }
            }
            advance(t, d, k);
            t.blk.dir_4b = t.blk.dir_4a; t.blk.dir_4a = int8_t(k & 3);
        } else {
            t.heading_56 = uint16_t((t.heading_56 + in.turn_to_target_2048) & 0xFFF);   // toward the target from heading + 2048
        }
        accel_walk(t, d, out, true);
        return;
    case 3:
    sub3:
        if (dist2(in.x, in.z, prev) > 0x200000) {
            t.sub_0b = 4; t.anim_ac = 6; out.anim_request = 6; t.speed_44 = 0; t.blk.count_04 = 10;
            goto sub4;
        }
        accel_walk(t, d, out, true);
        return;
    case 4:
    sub4:
        if (--t.blk.count_04 >= 0) return;
        t.behaviour_09 = 5; t.sub_0a = 0; t.sub_0b = 0; t.blk.flags &= uint16_t(~kTankBlkFire);
        if (!(t.blk.flags & kTankBlkTurnBack)) t.blk.blocked_50 |= uint16_t(0x8000u >> ((t.blk.dir_4a + 2) & 3));
        reverse_segment(t, d); t.blk.count_52 = 120; t.blk.flags &= uint16_t(~kTankBlkTurnBack);
        return;
    default: return;
    }
}
// b3 0x8011476C (forward) / b4 0x8011493C (reverse): into the reached node's box, then turn to the target.
void b34(St05Tank& t, const St05TankData& d, const St05TankInputs& in, St05TankStep& out, bool reverse) noexcept {
    if (t.sub_0a == 0) {
        t.sub_0a = 1; t.blk.count_08 = 0;
        if (reverse) t.blk.flags |= kTankBlkReverse; else t.blk.flags &= uint16_t(~kTankBlkReverse);
    }
    if (t.sub_0a == 1) {
        if (!in_box(in.x, in.z, node(d, t.index_03, t.blk.prev_node))) { decel_walk(t, out, half_max(d, 0), reverse); return; }   // 0x8013179C[0] / 2
        t.sub_0a = 2;
    }
    if (t.sub_0a == 2 && !reverse && ((t.heading_56 - in.heading_to_target + 512) & 0xFFF) < 1024) t.sub_0a = 3;
    t.heading_56 = uint16_t((t.heading_56 + in.turn_to_target) & 0xFFF);
    out.walk = reverse ? int16_t(-t.speed_44) : t.speed_44;
    if (in.turn_to_target == 0) { done(t); out.rider.byte_0e_and &= uint8_t(~4u); }
}
void b5(St05Tank& t, const St05TankData& d, St05TankStep& out) noexcept {   // 0x80114AE0
    if (t.sub_0a == 0) {
        t.sub_0a = 1; t.anim_ac = 3; out.anim_request = 3; t.speed_44 = half_max(d, t.index_03);
        t.blk.count_04 = 5; t.blk.count_08 = 0; t.blk.flags &= uint16_t(~kTankBlkReverse);
    }
    if (--t.blk.count_04 < 0) { done(t); t.anim_ac = 4; out.anim_request = 4; }
}
void b67(St05Tank& t, const St05TankData& d, St05TankStep& out, bool reverse) noexcept {   // 0x80114B8C / 0x80114CA0: brake
    if (t.sub_0a == 0) {
        t.sub_0a = 1; t.anim_ac = 5; out.anim_request = 5; t.blk.count_08 = 0;
        if (reverse) t.blk.flags |= kTankBlkReverse; else t.blk.flags &= uint16_t(~kTankBlkReverse);
    }
    if (t.sub_0a == 1) {
        if (t.speed_44 > half_max(d, t.index_03)) { decel_walk(t, out, half_max(d, t.index_03), reverse); return; }
        t.sub_0a = 2; t.anim_ac = 6; out.anim_request = 6; t.speed_44 = 0; t.blk.count_04 = 10;
    }
    if (--t.blk.count_04 < 0) done(t);
}
void b8(St05Tank& t, St05TankStep& out) noexcept {   // 0x80115CA4: the wreck
    if (t.sub_0a == 0) {
        t.sub_0a = 1; t.anim_ac = 13; out.anim_request = 13; t.blk.count_04 = 60; t.blk.count_08 = 0;
        out.rider.behaviour_09 = 2; t.blk.flags &= uint16_t(~kTankBlkReverse);
    }
    if (--t.blk.count_04 >= 0) return;
    out.explode = true;   // 0x80031618 (5, 0x80, 0x42), +0x0E / +0x0F = 0, +0 &= ~3, 0x80047148(work, +0x14)
    if (t.blk.flags & kTankBlkNoPath) out.release_self = true;
    t.state_08 = 0xFF;    // inactive (+0 &= ~3: the object is no longer run)
}
void b9(St05Tank& t, const St05TankInputs& in, St05TankStep& out) noexcept {   // 0x80115B98: hide until the player is away
    switch (t.sub_0a) {
    case 0: t.sub_0a = 1; t.anim_ac = 6; out.anim_request = 6; t.speed_44 = 0; t.blk.count_04 = 10; t.blk.count_08 = 0;
            out.rider.byte_0e_or |= 5; t.blk.flags &= uint16_t(~kTankBlkReverse); [[fallthrough]];
    case 1: if (--t.blk.count_04 >= 0) return; t.sub_0a = 2; t.blk.count_04 = 120; [[fallthrough]];
    case 2: if (--t.blk.count_04 >= 0) return; t.sub_0a = 3; [[fallthrough]];
    case 3: if (in.player_dist2_80 > 0x120000) { done(t); out.rider.byte_0e_and &= uint8_t(~5u); } return;
    default: return;
    }
}
void b10(St05Tank& t, const St05TankInputs& in, St05TankStep& out) noexcept {   // 0x80115DD8: wait for the key pass
    switch (t.sub_0a) {
    case 0: t.sub_0a = 1; t.anim_ac = 6; out.anim_request = 6; t.speed_44 = 0; t.blk.count_04 = 10; t.blk.count_08 = 0;
            t.blk.flags &= uint16_t(~kTankBlkReverse); [[fallthrough]];
    case 1: if (--t.blk.count_04 >= 0) return; t.sub_0a = 2; [[fallthrough]];
    case 2: if ((in.rider_0c & 0x420000u) != 0x20000u) done(t); return;
    default: return;
    }
}
void behaviour(St05Tank& t, const St05TankData& d, const St05TankInputs& in, St05TankStep& out) noexcept {   // 0x801313F8
    switch (t.behaviour_09) {
    case 0: b0(t, out); break;
    case 1: b1(t, d, in, out); break;
    case 2: if (t.index_03 != 1) b2(t, d, in, out); break;   // 0x80131430[1] is 0
    case 3: b34(t, d, in, out, false); break;
    case 4: b34(t, d, in, out, true); break;
    case 5: b5(t, d, out); break;
    case 6: b67(t, d, out, false); break;
    case 7: b67(t, d, out, true); break;
    case 8: b8(t, out); break;
    case 9: b9(t, in, out); break;
    case 10: b10(t, in, out); break;
    default: break;
    }
}
// 0x80116254 (states 1 / 5) and 0x80116380 (states 4 / 6).
void hit(St05Tank& t, const St05TankInputs& in, St05TankStep& out, bool mission) noexcept {
    const uint32_t dmg = in.damage_31c & 0xFFFFFFu;
    if (dmg == 0) return;
    if (!(in.damage_31c & 0x38000000u)) { out.sound_at = 163; return; }
    out.rider.byte_0f_or |= 1;
    bool down;
    if (mission) { t.blk.hp_54 -= int32_t(dmg); down = t.blk.hp_54 <= 0; }
    else if (t.life_6e > 0) { t.life_6e = int16_t(t.life_6e - int16_t(dmg)); down = t.life_6e <= 0; }
    else down = true;
    if (!down || (in.rider_0e & 0x80)) out.sound_at = 160;
    else if (mission) {
        out.sound_at = 162; out.flags_set.push_back(0x605);
        if (!in.flag_610) { out.message = 5; out.flags_set.push_back(0x610); out.reset_key_pass = true; }
    } else {
        out.sound_at = 162; t.behaviour_09 = 8; t.sub_0a = 0;
        t.blk.flags = uint16_t((t.blk.flags & ~kTankBlkHit) | kTankBlkDying); out.rider.byte_0e_set = 64;
    }
    out.flash = true; out.rider.byte_0f_or |= 2;
}
void countdowns(St05Tank& t) noexcept {
    if (t.blk.count_0a) --t.blk.count_0a;
    if (t.blk.count_52) --t.blk.count_52;
}
// 0x801004B8: the next behaviour once the current one is done (state 1).
void next_behaviour(St05Tank& t, const St05TankData& d, const St05TankInputs& in, St05TankStep&) noexcept {
    switch (t.behaviour_09) {
    case 1: t.behaviour_09 = d.first_behaviour[t.index_03 < 3 ? t.index_03 : 0]; break;
    case 2: case 8: t.behaviour_09 = 0; break;
    case 3: t.behaviour_09 = 1; break;
    case 4: t.behaviour_09 = 2; break;
    case 5: t.behaviour_09 = (t.blk.flags & kTankBlkFire) ? 2 : 1; break;
    case 6: case 7: t.behaviour_09 = 5; break;
    case 9: {   // 0x80031DCC: the player in a 1024-wide view (CANDIDATE: an angle test) -> turn around
        const bool seen = ((in.heading_to_player - t.heading_56 + 512) & 0xFFF) < 1024;
        (void)seen; t.blk.flags &= uint16_t(~kTankBlkFire); t.behaviour_09 = 5;
        break;
    }
    case 10: t.blk.flags &= uint16_t(~0x80u); t.behaviour_09 = 5; break;
    default: t.behaviour_09 = 0; break;
    }
    t.sub_0a = 0; t.sub_0b = 0; t.blk.flags &= uint16_t(~kTankBlkDone);
}

} // namespace

std::optional<St05TankData> load_st05_tank_data(const std::vector<uint8_t>& b) noexcept {
    if (b.size() < 920) return std::nullopt;
    St05TankData d; d.loaded = true;
    const auto s16 = [&](size_t o) { return int16_t(uint16_t(b[o] | (b[o + 1] << 8))); };
    for (size_t p = 0; p < 3; ++p)
        for (size_t n = 0; n < 14; ++n) {
            const size_t o = p * 280 + n * 20;
            auto& e = d.paths[p][n];
            e.id = s16(o); e.pad = s16(o + 2); e.x = s16(o + 4); e.z = s16(o + 6); e.w = s16(o + 8); e.h = s16(o + 10);
            for (size_t k = 0; k < 4; ++k) e.links[k] = int8_t(b[o + 12 + k]);
            e.b16 = b[o + 16]; e.b17 = b[o + 17]; e.b18 = b[o + 18]; e.b19 = b[o + 19];
        }
    const size_t t = 0x80131790u - 0x80131448u;   // pointer table (3 words), then the halfword / byte tables
    for (size_t i = 0; i < 3; ++i) {
        d.max_speed[i] = s16(t + 12 + 2 * i); d.accel[i] = s16(t + 20 + 2 * i); d.turn[i] = s16(t + 28 + 2 * i);
        d.start_cur[i] = b[t + 36 + i]; d.start_dir[i] = b[t + 39 + i]; d.start_prev[i] = b[t + 42 + i];
        d.first_behaviour[i] = b[t + 56 + i];
    }
    for (size_t i = 0; i < 6; ++i) d.pairs[i] = b[t + 48 + i];
    return d;
}

St05TankStep init_st05_tank_801139ec(St05Tank& t, uint8_t byte_03, uint8_t byte_0c, const St05TankData& d) noexcept {
    St05TankStep out;
    t = {};
    if (byte_03 & 0x20) { t.state_08 = 6; t.blk.flags = 8; }
    else if (byte_03 & 0x40) { t.state_08 = 4; t.blk.flags = 520; }
    else if (byte_03 & 0x80) { t.state_08 = 5; t.blk.flags = 0; }
    else { t.state_08 = 1; t.behaviour_09 = 5; t.blk.flags = 8; }
    t.heading_56 = uint16_t((uint16_t(byte_0c) << 9) & 0xE00);
    t.index_03 = uint8_t(byte_03 & 31);
    const uint8_t i = t.index_03 < 3 ? t.index_03 : 0;
    if (!(t.blk.flags & kTankBlkNoPath)) { t.speed_44 = d.max_speed[i]; t.accel_4c = d.accel[i]; t.turn_66 = d.turn[i]; }
    t.byte_0c = uint8_t(byte_0c & 0xF0);
    t.blk.flags |= 6;
    if (!(t.blk.flags & kTankBlkNoPath)) {
        t.blk.cur_node = d.start_cur[i]; t.blk.prev_node = d.start_prev[i]; set_target(t, d);
        t.blk.prev_id_49 = 3; t.blk.dir_4a = int8_t(d.start_dir[i]);
    }
    t.blk.b48 = 0; t.blk.count_52 = 0; t.blk.hp_54 = 320; t.blk.blocked_50 = 0; t.blk.dir_4b = 0;
    t.anim_ac = 0; out.anim_request = 0;
    return out;
}

St05TankStep step_st05_tank(St05Tank& t, const St05TankData& d, const St05TankInputs& in) noexcept {
    St05TankStep out;
    t.blk.rand_02 = in.rand;
    if (in.floor) t.blk.flags |= kTankBlkFloor; else t.blk.flags &= uint16_t(~kTankBlkFloor);
    switch (t.state_08) {
    case 1:   // 0x80113E74 (the key pass between riders is the runtime's: st05 key-pass globals)
        if (t.blk.flags & kTankBlkHit) hit(t, in, out, false);
        behaviour(t, d, in, out);
        if (t.blk.flags & kTankBlkDone) next_behaviour(t, d, in, out);
        countdowns(t);
        break;
    case 5:   // 0x801143D8: the intro tanks
        if (t.blk.flags & kTankBlkHit) hit(t, in, out, false);
        behaviour(t, d, in, out);
        if (t.blk.flags & kTankBlkDone) { t.behaviour_09 = 0; t.sub_0a = 0; t.blk.flags &= uint16_t(~kTankBlkDone); }
        countdowns(t);
        break;
    case 4: case 6: {   // 0x801144D4: hold fire until the split
        if (t.blk.flags & kTankBlkHit) {   // 0x80116380, its 0x801164A4 tail included
            hit(t, in, out, true);
            if (in.flag_605 || !out.flags_set.empty()) { t.state_08 = 1; t.behaviour_09 = 5; t.sub_0a = 0; out.rider.behaviour_09 = 0; out.gauge = true; }
        }
        behaviour(t, d, in, out);   // this tick still runs the (new) behaviour
        if (t.blk.flags & kTankBlkDone) { t.behaviour_09 = 0; t.sub_0a = 0; t.blk.flags &= uint16_t(~kTankBlkDone); }
        countdowns(t);
        break;
    }
    case 2:   // 0x801145D0
        out.release_self = true; out.rider.state_08 = 2;
        if (in.rider_0f & 0x40) out.release_key = true;
        break;
    case 7: b0(t, out); break;
    default: break;
    }
    return out;
}

} // namespace l3

namespace l3 {
St05KeyStep step_st05_key(St05Key& k, const St05KeyInputs& in) noexcept {
    St05KeyStep out;
    if (k.state_08 == 0) { k.state_08 = 1; k.behaviour_09 = 1; k.sub_0a = 0; k.drawn = true; }   // 0x80122A9C
    k.y = in.pos[1];
    switch (k.behaviour_09) {
    case 0:   // 0x80122C54
        if (k.sub_0a == 0) { k.count_c0 = 60; k.drawn = true; k.sub_0a = 1; }
        if (k.sub_0a == 1) {
            if (--k.count_c0 >= 0) { out.y_set = int16_t(k.y - 2); break; }
            k.vel[1] = 16; k.sub_0a = 2; k.base_y = k.y; k.bob_c4 = 0;
        }
        if (k.sub_0a == 2) {
            if (k.bob_c4 == 64) k.bob_c4 = 0;
            if (k.pitch) k.pitch=uint16_t((k.pitch-16)&4095);
            if (k.roll!=0x400) k.roll=uint16_t((k.roll+16)&4095);
            k.heading = uint16_t((k.heading + 32) & 0xFFF);
            out.y_set = int16_t(k.base_y + ((int32_t(k.vel[1]) * in.sin_800bbcf8) >> 12));
            k.bob_c4 = int16_t((k.bob_c4 + 1) & 63);
        }
        break;
    case 1: k.drawn = false; break;   // 0x80122E60
    case 5: k.drawn = true; break;    // 0x80122E74
    case 2:   // 0x80122E88
        if (k.sub_0a == 0) { k.sub_0a = 1; k.spin_66 = 1024; k.drawn = true; }
        for (size_t c = 0; c < 3; ++c) k.vel[c] = int16_t(k.vel[c] + k.acc[c]);
        out.move = std::array<int32_t,3>{{int32_t(k.vel[0]) * 256, int32_t(k.vel[1]) * 256, int32_t(k.vel[2]) * 256}};
        if (in.ground) {
            if (k.spin_66 == 0) { k.done_bc1 = true; break; }
            k.acc[0] = k.acc[2] = 0; k.vel[0] = int16_t(k.vel[0] >> 1); k.vel[2] = int16_t(k.vel[2] >> 1);
            k.heading = uint16_t((k.heading + k.spin_66) & 0xFFF); k.proxy_bc2 = true; k.spin_66 = int16_t(k.spin_66 - 32);
        }
        break;
    case 3:   // 0x80122FE4
        if (k.sub_0a == 0) { k.sub_0a = 1; k.vel[1] = -50; k.acc[1] = 4; k.drawn = true; }
        if (k.sub_0a == 1) {
            out.y_set = int16_t(k.y + k.vel[1]); k.vel[1] = int16_t(k.vel[1] + k.acc[1]);
            if (in.ground) { k.sub_0a = 2; k.done_bc1 = true; }
        }
        break;
    case 4:   // 0x80123094
        if (k.sub_0a == 0) { out.release = true; out.flag_set = 0x611; ++k.sub_0a; }
        return out;
    default: break;
    }
    if (k.behaviour_09 == 0) {   // 0x80122DD4: the pickup test
        const int32_t dy = std::abs(int32_t(in.pos[1]) - in.player[1]);
        const int32_t dx = in.pos[0] - in.player[0], dz = in.pos[2] - in.player[2];
        if (dy < 128 && dx * dx + dz * dz < 1024) { out.sound_8001a008 = 5; k.behaviour_09 = 4; k.sub_0a = 0; }
    }
    if (k.done_bc1) { k.behaviour_09 = 0; k.sub_0a = 0; k.done_bc1 = false; }   // 0x80122BF8
    return out;
}
} // namespace l3

namespace l3 {
// 0x8010A21C -> 0x80030934 / 0x800309E0, speed 24, no distance cap.
// CANDIDATE: integer magnitude via sqrt in place of the PS1 SquareRoot0.
int16_t launch_st05_key(St05Key& k, const std::array<int16_t,3>& from,
                        const std::array<int16_t,3>& to) noexcept {
    const int32_t x=to[0]-from[0], y=to[1]-from[1], z=to[2]-from[2];
    const double planar=double(x)*x+double(z)*z;
    const int32_t dist=int32_t(std::sqrt(planar+double(y)*y)), flat=int32_t(std::sqrt(planar));
    k.state_08=1; k.behaviour_09=2; k.sub_0a=0;
    k.acc={{0,256,0}}; k.vel={};
    if (!dist) return 0;
    k.vel[0]=int16_t(24*x*256/dist);
    k.vel[1]=int16_t(flat ? 24*y*256/flat - 256*(flat>>1)/24 : 24*y*256);
    k.vel[2]=int16_t(24*z*256/dist);
    return int16_t(dist/24);
}

namespace {
// Muku and 0x80031CA4 snap within two steps of the target.
int turn_rider(uint16_t& angle, uint16_t target, int step) noexcept {
    const int d=class20_03_turn_step(target,angle,int16_t(step));
    angle=uint16_t((angle+d)&4095);
    return d;
}
}

St05RiderStep init_st05_rider_80111cec(St05Rider& r, uint8_t index, bool tank_0f_bit4) noexcept {
    St05RiderStep out;
    r = {}; r.index_03 = uint8_t(index & 31);
    if (tank_0f_bit4) { r.state_08 = 5; r.behaviour_09 = 4; }
    else { r.state_08 = 1; r.behaviour_09 = r.index_03 == 2 ? 3 : 1; }
    out.anim_request = 0;
    return out;
}
St05RiderStep step_st05_rider(St05Rider& r, uint16_t tank_heading, uint8_t shooter) noexcept {
    St05RiderStep out;
    if (r.gone) return out;
    switch (r.behaviour_09) {
    case 0:   // 0x80112264 -> 0x80112284
    case 1:   // 0x80112284 (the turn to the tank's seat via 0x8002FFC4 is reduced to its end state)
        if (r.sub_0a == 0) { r.sub_0a = 1; out.anim_request = 0; r.count_04 = 32; }
        if (r.sub_0a == 1) { if (--r.count_04 < 0) { r.sub_0a = 2; r.heading = tank_heading; } }
        if (r.block_100 || (r.byte_0f & 1) || (r.byte_0e & 1)) r.done = true;
        break;
    case 2:   // 0x80112444
        if (r.sub_0a == 0) { r.hop=-1; r.sub_0a = 1; out.anim_request = 10; r.count_04 = 60; r.heading = tank_heading; }
        if (r.count_04 == 43) { out.eject_second = true; out.sound_at = 228; }
        if (--r.count_04 >= 0) break;
        if (r.byte_0f & 0x40) out.drop_key = true;
        out.explode = true; r.byte_0f = 0; r.gone = true; out.release = true;
        return out;
    case 3:   // 0x801126CC: the initial, rotating shooter
        if (!r.sub_0a) { r.sub_0a=1; out.alert_all=true; }
        if (r.sub_0a==1) {
            r.arm=class20_03_turn_step(r.aim_heading,r.heading,2048)<0 ? 0 : 1;
            r.sub_0a=2;
        }
        if (r.sub_0a==2) {
            const int turn=turn_rider(r.heading,r.aim_heading,32);
            const int pitch=turn_rider(r.arm_pitch[r.arm],r.aim_pitch,16);
            if (!r.cool_360 && std::abs(turn)<32 && std::abs(pitch)<16) {
                r.sub_0a=3; r.count_04=kSt05RiderBurst[r.index_03<3 ? r.index_03 : 0];
            }
            break;
        }
        if (r.sub_0a == 3) {
            turn_rider(r.arm_pitch[r.arm],r.aim_pitch,16);
            if (shooter == r.index_03 && r.cool_360 == 0 && r.player_dist2 <= 0xC7FFFFu) { out.fire = true; out.sound_at = 227; r.cool_360 = 5; }
            if (r.count_04) { --r.count_04; break; }
            if (shooter == r.index_03) { r.sub_0a = 4; r.count_04 = 30; break; }
            r.done = true; r.byte_0f = uint8_t(r.byte_0f & ~1u);
            break;
        }
        if (r.sub_0a == 4) {
            if (--r.count_04 >= 0) break;
            out.next_shooter = true; r.done = true; r.byte_0f = uint8_t(r.byte_0f & ~1u);
        }
        break;
    case 4: { // 0x801134E0
        if (!r.sub_0a && !(r.tank_flags & 8)) break;
        if (r.sub_0a<2) {
            ++r.sub_0a; r.cool_360=7;
            out.sound_at=0xe1; out.second_sound=0xe2;
        }
        const int turn=turn_rider(r.heading,r.aim_heading,128);
        const int left=turn_rider(r.arm_pitch[0],r.aim_pitch,128);
        const int right=turn_rider(r.arm_pitch[1],r.aim_pitch,128);
        if (!turn && !left && !right) { r.behaviour_09=5; r.sub_0a=0; }
        break;
    }
    case 5: // 0x8011366C: the two cues are separate writes by the tank.
        if (!r.sub_0a) {
            if (r.tank_flags&32) { r.state_08=1; r.behaviour_09=3; break; }
            if (!(r.tank_flags&16)) break;
        }
        if (r.sub_0a<2) {
            ++r.sub_0a; out.anim_request=1; r.count_04=8;
            r.tank_flags &= ~16u; out.sound_at=0xdf; break;
        }
        if (r.sub_0a==2) {
            if (!(r.tank_flags&16)) break;
            r.tank_flags &= ~16u;
        }
        if (r.sub_0a<4) { r.sub_0a=4; out.anim_request=2; r.count_04=8; out.sound_at=0xe0; }
        if (--r.count_04<0) { out.anim_request=0; r.sub_0a=0; }
        break;
    case 6: { // 0x80112B58, range and burst tables 0x801313C8 and 0x801313D8
        constexpr uint32_t range[]={0x480000,0xc80000,0x320000};
        const unsigned i=r.index_03<3 ? r.index_03 : 0;
        if (!r.sub_0a) { r.sub_0a=1; r.throw_wait=90; }
        if (r.sub_0a==1) {
            r.arm=class20_03_turn_step(r.aim_heading,r.heading,2048)<0 ? 0 : 1;
            r.sub_0a=2;
        }
        const int pitch=turn_rider(r.arm_pitch[r.arm],r.aim_pitch,16);
        if (r.sub_0a==2) {
            const int turn=turn_rider(r.heading,r.aim_heading,32);
            if (!r.cool_360 && std::abs(turn)<32 && std::abs(pitch)<16) {
                r.sub_0a=3; r.count_04=kSt05RiderBurst[i];
            }
        } else {
            if (!r.cool_360 && r.player_dist2<range[i]) {
                out.fire=true; out.sound_at=227; r.cool_360=5;
            }
            if (--r.count_04<0) { r.sub_0a=1; r.cool_360=45; r.done=!r.block_100; }
        }
        // 0x80031DCC: the player's half angle is 0x800 (full circle).
        if (!(r.byte_0f&0x40) && !r.no_throw && !r.throw_wait) {
            if (!r.throw_phase && r.player_dist2<=0x200000 &&
                ((0x600+r.aim_heading-tank_heading)&4095)>0xc00) {
                r.throw_phase=1; r.byte_0e|=0x88; r.throw_timer=8;
                out.anim_request=1; out.second_sound=0xdf;
            }
            if (r.throw_phase==1 && --r.throw_timer==0) {
                r.throw_phase=2; r.hop=1;
            } else if (r.throw_phase==2 && ++r.hop>31) {
                r.hop=-1; r.throw_phase=3; r.throw_timer=8; out.anim_request=2;
            } else if (r.throw_phase==3 && --r.throw_timer==0) {
                r.throw_phase=0; r.throw_wait=90; r.byte_0e&=~0x88u; out.anim_request=0;
            }
        }
        if (r.throw_wait) --r.throw_wait;
        break;
    }
    case 8:   // 0x801132AC: the holder
        if (r.sub_0a == 0) { r.sub_0a = 1; out.anim_request = 1; r.byte_0e |= 0x80; r.count_04 = 8; }
        if (r.sub_0a == 1) {
            const int turn=turn_rider(r.heading,r.partner_heading,32);
            if (r.count_04) { --r.count_04; break; }
            if (turn || !r.partner_ready) break;                 // partner +0x0E & 0x50
            r.sub_0a = 2; r.hop = 0;                     // the second object: +9 = 18
        }
        if (r.sub_0a == 2) {   // 0x8010A21C, run here: 15 up, throw, 8, 8, +0x0D = 1
            ++r.hop;
            if (r.hop == 16) { out.throw_key = true; r.byte_0f = uint8_t(r.byte_0f & ~0x40u); }
            if (r.hop <= 31) break;
            r.hop = -1; r.sub_0a = 3; out.anim_request = 2; r.count_04 = 8; r.byte_0e |= 0x10; break;
        }
        if (r.sub_0a == 3) {
            if (--r.count_04 >= 0) break;
            out.anim_request = 0; r.byte_0e = uint8_t(r.byte_0e & 0x7F & 0xED); r.done = true;
        }
        break;
    case 7:   // 0x80113100: the receiver (subs 0x8010048C)
        if (r.sub_0a == 0) { r.sub_0a = 1; out.anim_request = 1; }
        if (r.sub_0a == 1) {
            if (turn_rider(r.heading,r.partner_heading,32)) break;
            r.sub_0a = 2; r.byte_0e |= 0x10;
        }
        if (r.sub_0a == 2) {
            if (r.partner_ready) r.sub_0a=3;
            if (r.catch_ca) --r.catch_ca;
            break;
        }
        if (r.sub_0a == 3) {
            if (r.catch_ca) { --r.catch_ca; break; }
            if (!r.partner_threw) break;
            out.caught=true; r.sub_0a = 4; out.anim_request = 2; r.byte_0f |= 0x40; r.count_04 = 8; break;   // + key +9 = 1 (hidden)
        }
        if (r.sub_0a == 4) {
            if (--r.count_04 >= 0) break;
            out.anim_request = 0; r.byte_0e = uint8_t(r.byte_0e & 0xED); r.done = true;
        }
        break;
    default: break;
    }
    if (r.cool_360) --r.cool_360;   // 0x8011211C
    if (r.done) {   // 0x80100434
        if (r.throw_phase) {
            r.hop=-1; r.throw_phase=0; r.byte_0e&=~0x88u; out.anim_request=0;
        }
        const bool alert = (r.byte_0e & 1) || r.block_100 || (r.byte_0f & 1);
        switch (r.behaviour_09) {
        case 0: case 6: case 8: r.behaviour_09 = alert ? 6 : 0; break;
        case 1: case 3: r.behaviour_09 = alert ? 3 : 1; break;
        case 7: r.behaviour_09 = alert ? 6 : 0; out.pass_done = true; break;   // 0x80112030
        default: break;
        }
        r.byte_0f = uint8_t(r.byte_0f & ~1u); r.sub_0a = 0; r.done = false;
        if (r.state_08==5) r.behaviour_09=1;
    }
    return out;
}
} // namespace l3
