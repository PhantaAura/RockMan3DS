// S11 mech, part 1 (source_st05_mech.h): init modes, the floor zones, the
// drop-in (state 3 / 5 -> 3 -> landing at y -1, animation 19) and behaviour 0.
#include "legends3ds/source_st05_mech.h"
#include <cmath>
#include <cstdio>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static SourceAngleSteps steps() {
    SourceAngleSteps t{};
    for (size_t i = 0; i < t.size(); ++i) t[i] = int32_t(std::lround(std::atan(std::ldexp(1.0, -int(i))) * 4096.0 / 6.283185307179586));
    return t;
}
static ReferenceTables trig() {   // synthetic sin / cos (tests only; the real table is owner data)
    ReferenceTables r;
    for (size_t i = 0; i < r.trig.size(); ++i) {
        const double a = double(i) * 6.283185307179586 / 4096.0;
        r.trig[i] = {int16_t(std::lround(std::sin(a) * 4096.0)), int16_t(std::lround(std::cos(a) * 4096.0))};
    }
    for (size_t i = 0; i < r.scalar_quarter.size(); ++i)
        r.scalar_quarter[i] = int16_t(std::lround(std::sin(double(i) * 6.283185307179586 / 4096.0) * 4096.0));
    r.scalar_quarter_known = true;
    return r;
}

int main() {
    const auto refs = trig(); const auto ang = steps();
    CHECK(st05_mech_zone(1024, 8448, 16) == 1);     // (x >> 9, z >> 9) = (2, 16): zone 1 {0, 15, 4, 19}
    CHECK(st05_mech_zone(-6000, 8448, 4) == 0);     // (-12, 16): zone 0 {-13, 15, -9, 19}
    CHECK(st05_mech_zone(9000, -9000, 16) == 16);   // none
    const std::array<int16_t,3> home{{1024, -1, 8448}}, far_player{{9000, 0, -9000}};
    St05Mech m; (void)init_st05_mech_8011adb4(m, 0, 0x02, 40, home, far_player);
    CHECK(m.state_08 == 1 && m.life_6e == 2560 && m.heading == 1024 && m.mech_zone == 1 && m.target_zone_52e == 1);
    CHECK(m.fixed_1c[2] == (8448 << 16) && m.fixed_1c[1] == int32_t(0xFFFF0000u));
    // State 3 (driven from outside): +9 = 5 places it high (sub 1), 3 only rises / falls, 6 lands at y -1.
    St05Mech d; (void)init_st05_mech_8011adb4(d, 1, 0, 40, home, far_player); CHECK(d.state_08 == 3);
    d.behaviour_09 = 5; St05MechInputs in; in.player = far_player;
    auto s = step_st05_mech(d, in); CHECK(d.pos_14[1] == -10240 && d.behaviour_09 == 3 && s.part_colour && s.anim_restart);
    for (int f = 0; f < 60; ++f) (void)step_st05_mech(d, in);
    CHECK(d.behaviour_09 == 3 && d.pos_14[1] > -10240);   // no floor check in 3
    d.behaviour_09 = 6; bool landed = false;
    for (int f = 0; f < 400 && !landed; ++f) { s = step_st05_mech(d, in); landed = s.dust_cf8c; }
    CHECK(landed && d.pos_14[1] == -1 && d.behaviour_09 == 0 && d.anim_ac == 19 && s.anim_request && *s.anim_request == 19);
    // State 1 behaviour 0: 15 ticks, then behaviour 1.
    for (int f = 0; f < 16; ++f) (void)step_st05_mech(m, in);
    CHECK(m.behaviour_09 == 1);
    // Hits: a weak part (0) and another (2); the stagger after 320 weak damage; death only in zone 1.
    {
        St05Mech h; (void)init_st05_mech_8011adb4(h, 0, 0, 64, home, far_player); St05MechClass c; CHECK(h.life_6e == 4096);
        std::array<uint32_t,9> w{}; w[0] = 0x08000000u | 100u; w[2] = 0x08000000u | 50u;
        auto r = st05_mech_hit_8011da0c(h, w, c, false);
        CHECK(h.life_6e == 3946 && r.sound_count == 2 && r.sounds[0] == 162 && r.sounds[1] == 160 && h.stagger_44a == 100);
        w = {}; w[4] = 0x08000000u | 220u; r = st05_mech_hit_8011da0c(h, w, c, false); CHECK(h.behaviour_09 == 10 && h.stagger_44a == 0);
        h.mech_zone = 3; w = {}; w[1] = 0x08000000u | 5000u; (void)st05_mech_hit_8011da0c(h, w, c, false);
        CHECK(h.life_6e == 1 && (h.flags_440 & 0x600u) == 0x600u);
        h.mech_zone = 1; (void)st05_mech_hit_8011da0c(h, w, c, false); CHECK(h.behaviour_09 == 11 && (h.flags_440 & 4u));
        h.behaviour_09 = 3; const int16_t lf = h.life_6e; r = st05_mech_hit_8011da0c(h, w, c, false);
        CHECK(h.life_6e == lf && r.sounds[0] == 163);
    }
    // Facing test 0x80030418: heading 2048 turns by 0 (identity), so the local frame is the world's.
    {
        auto f = source_facing_80030418(refs, {{0, 0, 0}}, {{100, 0, 1000}}, 2048, {{9, 9, 4}});
        CHECK(f.x == 100 && f.z == 1000 && (f.bits & 2u) && !(f.bits & 1u));
        f = source_facing_80030418(refs, {{0, 0, 0}}, {{-1000, 0, 100}}, 2048, {{9, 9, 4}});
        CHECK((f.bits & 1u) && !(f.bits & 2u) && (f.bits & 32u) == 0);   // |z| << 5 = 3200 > 1000
        f = source_facing_80030418(refs, {{0, 0, 0}}, {{0, 0, -500}}, 2048, {{9, 9, 4}});
        CHECK((f.bits & 16u) && !(f.bits & 2u));
        f = source_facing_80030418(refs, {{0, 0, 0}}, {{0, 0, 1000}}, 0, {{9, 9, 4}});   // a = 2048: rows negated
        CHECK(f.z == -1000 && (f.bits & 16u));
    }
    // Zone pick 0x8011D580.
    {
        St05Mech z; z.mech_zone = 1; z.player_zone = 0; CHECK(st05_mech_pick_zone_8011d580(z, 1) && z.target_zone_52e == 0);
        z.player_zone = 4; z.target_zone_52e = 9; CHECK(!st05_mech_pick_zone_8011d580(z, 1) && z.target_zone_52e == 9);
        CHECK(st05_mech_pick_zone_8011d580(z, 4) && z.target_zone_52e == 0);
        z.player_zone = 14; CHECK(st05_mech_pick_zone_8011d580(z, 3) && z.target_zone_52e == 3);
        z.mech_zone = 3; z.player_zone = 5; CHECK(st05_mech_pick_zone_8011d580(z, 3) && z.target_zone_52e == 1);
        z.player_zone = 9; CHECK(!st05_mech_pick_zone_8011d580(z, 0));
    }
    // Attack pick 0x8011D6F8: band 0 -> 9 always; far (band >= 6) -> behaviour 1; band 2 facing -> 6.
    {
        St05Mech a; a.behaviour_09 = 1; St05MechInputs ai; ai.refs = &refs; ai.angle_steps = &ang; St05MechStep o;
        ai.dist_520 = 500; st05_mech_pick_attack_8011d6f8(a, ai, o); CHECK(a.behaviour_09 == 9);
        a.behaviour_09 = 1; ai.dist_520 = 7000; st05_mech_pick_attack_8011d6f8(a, ai, o); CHECK(a.behaviour_09 == 1);
        ai.dist_520 = 2100; ai.rand_442 = 0; a.heading = 2048; ai.body_180 = {{0, 0, 0}}; ai.player_point = {{0, 0, 2100}};
        st05_mech_pick_attack_8011d6f8(a, ai, o); CHECK(a.behaviour_09 == 6);
        // Not facing: a walk (5) to +0x52E's waypoint.
        a.behaviour_09 = 1; ai.player_point = {{0, 0, -2100}}; a.target_zone_52e = 2; st05_mech_place(a, home);
        st05_mech_pick_attack_8011d6f8(a, ai, o);
        CHECK(a.behaviour_09 == 5 && a.to_500[0] == 6912 && a.from_4f8[0] == 1024 && a.head_from_4fe == 2048);
    }
    // Behaviour 1 -> zone change -> chooser 1 at the own waypoint -> behaviour 3 (the jump 1 -> 0).
    {
        St05MechInputs ji; ji.refs = &refs; ji.angle_steps = &ang; ji.rand_442 = 1;
        ji.player = {{-6000, 0, 8448}}; ji.dist_520 = 7000;
        St05Mech j; (void)init_st05_mech_8011adb4(j, 0, 0, 64, home, ji.player); j.behaviour_09 = 1; j.count_444 = 0; j.heading = 0;
        (void)step_st05_mech(j, ji); CHECK(j.sub_0a == 1);
        (void)step_st05_mech(j, ji); CHECK(j.sub_0a == 2 && j.count_444 == 150);
        auto o = step_st05_mech(j, ji);   // player zone 0 -> target 0 -> chooser: at waypoint 1 -> 3
        CHECK(o.chooser && j.behaviour_09 == 3 && j.target_zone_52e == 0 && j.sub_0a == 0 && j.head_to_506 == 1024);
        o = step_st05_mech(j, ji); CHECK(j.anim_ac == 2 && j.entered_0b == 1);
        for (int k = 0; k < 5; ++k) (void)step_st05_mech(j, ji);
        CHECK(j.heading == uint16_t((4 * 1024) / 14) && j.count_444 == 5);   // k before the increment
        ji.anim_done = true; (void)step_st05_mech(j, ji); ji.anim_done = false;
        CHECK(j.sub_0a == 1 && j.heading == 1024 && j.count_444 == 100);
        o = step_st05_mech(j, ji); CHECK(o.sound && *o.sound == 203 && j.anim_ac == 3);
        for (int k = 0; k < 99; ++k) (void)step_st05_mech(j, ji);
        CHECK(j.sub_0a == 1 && j.pos_14[0] < 1024 - 6000 && j.pos_14[0] > -5376 - 200);   // 64 a tick toward -x
        (void)step_st05_mech(j, ji);
        CHECK(j.pos_14[0] == -5376 && j.pos_14[2] == 8448 && j.sub_0a == 2 && j.mech_zone == 0);
        for (int k = 0; k < 40 && j.sub_0a == 2; ++k) (void)step_st05_mech(j, ji);
        CHECK(j.sub_0a == 3);
        (void)step_st05_mech(j, ji); CHECK(j.anim_ac == 4);
        ji.anim_done = true; ji.dist_520 = 7000; o = step_st05_mech(j, ji);
        CHECK(o.chooser && j.behaviour_09 == 1 && j.count_444 == 10);   // chooser 3 -> 0x8011D6F8 far -> 1
    }
    // Behaviour 5 (the hop) from zone 1 to zone 2's waypoint over 28 ticks.
    {
        St05MechInputs hi; hi.refs = &refs; hi.angle_steps = &ang; hi.player = {{6912, 0, 6000}}; hi.dist_520 = 7000;
        St05Mech h; (void)init_st05_mech_8011adb4(h, 0, 0, 64, home, hi.player);
        h.behaviour_09 = 5; h.from_4f8 = home; h.to_500 = {{6912, -1, 8448}}; h.head_from_4fe = 0; h.head_to_506 = 3072; h.step_528 = 0;
        auto o = step_st05_mech(h, hi); CHECK(h.anim_ac == 16 && h.air_74 == 0);
        hi.anim_done = true; (void)step_st05_mech(h, hi); hi.anim_done = false;
        CHECK(h.sub_0a == 1 && h.air_74 == 1 && h.vy_46 == -1792 + 128 && h.count_444 == 1 && h.pos_14[1] < -1);
        o = step_st05_mech(h, hi); CHECK(o.sound && *o.sound == 201 && h.anim_ac == 17);
        CHECK(h.heading == uint16_t((1 * 3072 + 27 * 4096) / 28));   // k = 1; from 0 becomes 4096 (the short way)
        int ticks = 3; bool landed = false;
        for (; ticks < 80 && !landed; ++ticks) { o = step_st05_mech(h, hi); landed = o.quake; }
        CHECK(landed && h.pos_14[0] == 6912 && h.pos_14[1] == -1 && h.sub_0a == 3 && h.anim_ac == 19 && o.sound && *o.sound == 202);
        CHECK(h.fixed_1c[0] == (6912 << 16) && h.head_from_4fe == 3072 && h.heading == 3072 && h.mech_zone == 2);
        hi.anim_done = true; o = step_st05_mech(h, hi); CHECK(o.chooser && h.behaviour_09 == 1 && h.count_444 == 30);
    }
    // Behaviour 6: rand bit 0 picks arm A (+0x52A: 8 bullets, mode 0) or B (+0x52B: 4 missiles, mode 1).
    {
        St05MechInputs gi; gi.refs = &refs; gi.angle_steps = &ang; gi.player = {{1024, 0, 4000}}; gi.dist_520 = 4448;
        gi.body_180 = {{1024, -900, 8448}}; gi.player_point = {{1024, -300, 4000}}; gi.player_3aa = -400;
        St05Mech g; (void)init_st05_mech_8011adb4(g, 0, 0, 64, home, gi.player); g.behaviour_09 = 6; g.heading = 2048;
        (void)step_st05_mech(g, gi); CHECK(g.anim_ac == 64);
        gi.anim_done = true; gi.rand_442 = 1; (void)step_st05_mech(g, gi);
        CHECK(g.sub_0a == 1 && g.step_528 == 0 && g.shots_529 == 8 && g.arm_a_52a == 1);
        gi.anim_done = false; (void)step_st05_mech(g, gi); CHECK(g.anim_ac == 65);
        int shots = 0; St05MechStep o;
        for (int k = 0; k < 40 && g.sub_0a != 255; ++k) {
            gi.anim_done = (k % 3) == 2; o = step_st05_mech(g, gi);
            if (o.shot) { ++shots; CHECK(o.shot->type_0f == 0 && !o.shot->launch_934 && o.shot->a2 == 96 && o.shot->sound == 227); }
        }
        CHECK(shots == 8 && g.sub_0a == 255);
        // heading ~2048 faces +z (angle 4096 + spread): the aim is about +0x520 along +z from the mech.
        CHECK(o.shot && o.shot->aim[1] == -400 && o.shot->start[1] == -900 + 256 && o.shot->aim[2] > 8448 + 4000);
        gi.anim_done = false; (void)step_st05_mech(g, gi); CHECK(g.anim_ac == 66);   // sub 255's first tick
        gi.anim_done = true; o = step_st05_mech(g, gi); CHECK(o.chooser && g.behaviour_09 == 1 && g.count_444 == 15);
        // Phase 2 (0x400): arm B gives 8 missiles (mode 3), type 1 launches through 0x80030934 with a2 120.
        g.behaviour_09 = 6; g.sub_0a = 0; g.entered_0b = 1; g.flags_440 |= 0x400u; gi.rand_442 = 0; gi.anim_done = true;
        (void)step_st05_mech(g, gi); CHECK(g.step_528 == 3 && g.shots_529 == 8 && g.arm_b_52b == 1);
        (void)step_st05_mech(g, gi); o = step_st05_mech(g, gi);
        CHECK(o.shot && o.shot->type_0f == 1 && o.shot->launch_934 && o.shot->a2 == 120 && o.shot->sound == 206 && o.shot->aim[1] == -320);
    }
    // Behaviour 7: wave points every 2nd tick, moving out (sub + 4) * 64; stopped by wave_blocked.
    {
        struct Ctx { int calls = 0, block_at = 3; } ctx;
        St05MechInputs wi; wi.refs = &refs; wi.angle_steps = &ang; wi.player = {{1024, 0, 2000}}; wi.dist_520 = 6448;
        wi.world_ctx = &ctx; wi.wave_blocked = [](void* c, const std::array<int16_t,3>&) { auto& x = *static_cast<Ctx*>(c); return ++x.calls >= x.block_at; };
        St05Mech w; (void)init_st05_mech_8011adb4(w, 0, 0, 64, home, wi.player); w.behaviour_09 = 7; w.heading = 2048;
        (void)step_st05_mech(w, wi); CHECK(w.anim_ac == 8);
        wi.anim_done = true; (void)step_st05_mech(w, wi); wi.anim_done = false;
        CHECK(w.sub_0a == 1 && (w.flags_440 & 0x40u));
        auto o = step_st05_mech(w, wi); CHECK(o.sound && *o.sound == 207);
        std::array<int16_t,3> last{}; int waves = 0;
        for (int k = 0; k < 20 && w.sub_0a != 255; ++k) { o = step_st05_mech(w, wi); if (o.wave) { ++waves; CHECK((*o.wave)[2] > (waves > 1 ? last[2] : 8448)); last = *o.wave; } }
        CHECK(waves == 3 && w.sub_0a == 255 && !(w.flags_440 & 0x40u) && last[1] == -1);
    }
    // Behaviour 8: waits for animation frame 16, then a mortar round every 4th tick; ends after 61 ticks.
    {
        St05MechInputs mi; mi.refs = &refs; mi.angle_steps = &ang; mi.player = {{1024, -1, 3000}}; mi.dist_520 = 5448;
        mi.body_180 = {{1024, -1200, 8448}};
        St05Mech b; (void)init_st05_mech_8011adb4(b, 0, 0, 64, home, mi.player); b.behaviour_09 = 8;
        (void)step_st05_mech(b, mi); CHECK(b.anim_ac == 67);
        (void)step_st05_mech(b, mi); CHECK(b.sub_0a == 0);
        mi.anim_frame_a4 = 16; (void)step_st05_mech(b, mi); CHECK(b.sub_0a == 1);
        int rounds = 0; St05MechStep o;
        for (int k = 0; k < 61; ++k) {
            mi.rand_442 = uint16_t(k * 997); o = step_st05_mech(b, mi);
            if (o.shot) {
                ++rounds; const int dx = o.shot->aim[0] - 1024, dz = o.shot->aim[2] - 3000;
                CHECK(o.shot->launch_934 && o.shot->a2 == 50 && o.shot->start[1] == -1460 && dx * dx + dz * dz <= 1160 * 1160);
            }
        }
        CHECK(rounds == 15 && o.chooser && b.behaviour_09 == 1 && b.count_444 == 90);
    }
    // Behaviour 9: turn (60 ticks), then the spin with bullets (+0x528 = 0: 144 ticks, shots at 48..80).
    {
        St05MechInputs si; si.refs = &refs; si.angle_steps = &ang; si.player = {{1024, 0, 6000}}; si.dist_520 = 2448;
        si.body_180 = {{1024, -900, 8448}}; si.player_point = {{1024, -300, 6000}}; si.rand_442 = 2;   // +0x529 = 2, +0x528 = 0
        St05Mech n; (void)init_st05_mech_8011adb4(n, 0, 0, 64, home, si.player); n.behaviour_09 = 9; n.heading = 0;
        (void)step_st05_mech(n, si); CHECK(n.anim_ac == 2);
        si.anim_done = true; (void)step_st05_mech(n, si); si.anim_done = false;
        CHECK(n.sub_0a == 1 && n.count_444 == 60 && n.shots_529 == 2 && n.target_zone_52e == 1);
        auto o = step_st05_mech(n, si); CHECK(o.sound && *o.sound == 204 && n.anim_ac == 3);
        for (int k = 0; k < 60; ++k) (void)step_st05_mech(n, si);
        CHECK(n.sub_0a == 2 && n.count_444 == 144 && n.step_528 == 0);
        int shots = 0; bool sound205 = false;
        for (int k = 0; k < 150 && n.sub_0a == 2; ++k) {
            o = step_st05_mech(n, si); if (o.shot) { ++shots; CHECK(o.shot->type_0f == 0); } if (o.sound && *o.sound == 205) sound205 = true;
        }
        CHECK(shots == 33 && sound205 && n.sub_0a == 3 && n.spin_52 == 0 && n.fwd_44 == 0);
        (void)step_st05_mech(n, si); si.anim_done = true; o = step_st05_mech(n, si);
        CHECK(o.chooser && n.behaviour_09 == 5 && n.to_500[0] == 1024);   // hop back to the own zone's waypoint
    }
    // Behaviour 10: 28 ticks; a floor jump over 32 restores the previous position; then the chooser.
    {
        struct W { int16_t floor = -1; } world;
        St05MechInputs ti; ti.refs = &refs; ti.angle_steps = &ang; ti.player = {{1024, 0, 6000}}; ti.dist_520 = 2448;
        ti.world_ctx = &world; ti.floor_80048e6c = [](void* c, const std::array<int16_t,3>&) { return static_cast<W*>(c)->floor; };
        St05Mech t; (void)init_st05_mech_8011adb4(t, 0, 0, 64, home, ti.player); t.behaviour_09 = 10; t.target_zone_52e = 1;
        (void)step_st05_mech(t, ti); CHECK(t.anim_ac == 32 && t.count_444 == 27 && !(t.flags_440 & 4u));
        world.floor = -200; (void)step_st05_mech(t, ti); CHECK(t.pos_14[1] == -1);   // restored
        world.floor = -20; (void)step_st05_mech(t, ti); CHECK(t.pos_14[1] == -20 && t.fixed_1c[1] == int32_t(uint32_t(uint16_t(-20)) << 16));
        St05MechStep o;
        for (int k = 0; k < 30 && !o.chooser; ++k) o = step_st05_mech(t, ti);
        CHECK(o.chooser && (t.flags_440 & 4u) && t.behaviour_09 == 1 && t.count_444 == 1);
    }
    // Behaviour 11 via the hit handler in zone 1: flag 0x660, 12 part bursts, sink, blast, release.
    {
        St05MechInputs di; di.refs = &refs; di.angle_steps = &ang; di.player = {{1024, 0, 6000}}; di.player_life_6e = 10;
        di.body_180 = {{1024, -1500, 8448}};
        St05Mech k; (void)init_st05_mech_8011adb4(k, 0, 0, 64, home, di.player); k.behaviour_09 = 9; k.sub_0a = 2; k.entered_0b = 1;
        std::array<uint32_t,9> w{}; w[1] = 0x08000000u | 5000u;
        (void)st05_mech_hit_8011da0c(k, w, St05MechClass{}, false);
        CHECK(k.behaviour_09 == 11 && k.sub_0a == 0 && k.entered_0b == 0);
        auto o = step_st05_mech(k, di); CHECK(o.defeated_660 && k.sub_0a == 1 && k.pos_14[0] == 1024);
        int bursts = 0; uint8_t first = 0;
        for (int f = 0; f < 48; ++f) { o = step_st05_mech(k, di); if (o.part_burst) { if (!bursts) first = *o.part_burst; ++bursts; } }
        CHECK(bursts == 12 && first == 12 && k.sub_0a == 2);
        (void)step_st05_mech(k, di); CHECK(k.sub_0a == 2);
        di.body_180[1] = -50; (void)step_st05_mech(k, di); CHECK(k.sub_0a == 3);
        o = step_st05_mech(k, di); CHECK(o.big_blast && k.state_08 == 2);
        o = step_st05_mech(k, di); CHECK(o.released);
        di.player_life_6e = -1; St05Mech q; q.state_08 = 1; q.behaviour_09 = 11; q.sub_0a = 1; CHECK(!step_st05_mech(q, di).defeated_660);
    }
    // Chooser 5 / 6..8 / 10.
    {
        St05Mech c; St05MechInputs ci; St05MechStep o;
        c.behaviour_09 = 5; c.flags_440 = 0x40; st05_mech_chooser_8011d1e0(c, ci, o); CHECK(c.behaviour_09 == 3 && !(c.flags_440 & 0x40u));
        c.behaviour_09 = 5; st05_mech_chooser_8011d1e0(c, ci, o); CHECK(c.behaviour_09 == 1 && c.count_444 == 30);
        c.behaviour_09 = 8; st05_mech_chooser_8011d1e0(c, ci, o); CHECK(c.behaviour_09 == 1 && c.count_444 == 90);
        c.behaviour_09 = 10; c.life_6e = 0; c.flags_440 = 0xC0; st05_mech_chooser_8011d1e0(c, ci, o); CHECK(c.behaviour_09 == 11 && c.flags_440 == 0);
        c.behaviour_09 = 10; c.life_6e = 5; c.mech_zone = 2; c.target_zone_52e = 2; st05_mech_chooser_8011d1e0(c, ci, o);
        CHECK(c.behaviour_09 == 1 && c.count_444 == 1);
    }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("source_st05_mech: ok\n");
    return 0;
}
