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
