// S10 tanks (source_st05_tanks.h) on synthetic path data shaped like
// 0x80131448: the init modes by +3, the mission tank's hold-fire hp and the
// split (0x605 + message 5 + 0x610), the intro tank's death (behaviour 8),
// the brake / pause behaviours and the node chooser.
#include "legends3ds/source_st05_tanks.h"
#include <cstdio>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    std::vector<uint8_t> raw(920, 0);
    auto put16 = [&](size_t o, int16_t v) { raw[o] = uint8_t(v); raw[o + 1] = uint8_t(uint16_t(v) >> 8); };
    for (size_t p = 0; p < 3; ++p) for (size_t n = 0; n < 14; ++n) {
        const size_t o = p * 280 + n * 20; put16(o, int16_t(n)); put16(o + 4, int16_t(1024 * int(n))); put16(o + 6, 0);
        put16(o + 8, 1024); put16(o + 10, 1024); for (size_t k = 0; k < 4; ++k) raw[o + 12 + k] = 0xFF;
        raw[o + 12 + 1] = uint8_t(n + 1 < 14 ? n + 1 : 0xFF);   // link east
        raw[o + 12 + 3] = uint8_t(n > 0 ? n - 1 : 0xFF);         // link west
    }
    const size_t t = 0x348;
    const int16_t maxs[3] = {608, 512, 416};
    for (size_t i = 0; i < 3; ++i) { put16(t + 12 + 2 * i, maxs[i]); put16(t + 20 + 2 * i, 32); put16(t + 28 + 2 * i, 24); }
    const uint8_t cur[3] = {6, 0, 5}, dir[3] = {3, 1, 0}, prev[3] = {3, 3, 3}, first[3] = {6, 0, 9};
    for (size_t i = 0; i < 3; ++i) { raw[t + 36 + i] = cur[i]; raw[t + 39 + i] = dir[i]; raw[t + 42 + i] = prev[i]; raw[t + 56 + i] = first[i]; }
    const uint8_t pairs[6] = {0, 1, 0, 2, 1, 2}; for (size_t i = 0; i < 6; ++i) raw[t + 48 + i] = pairs[i];
    const auto d = load_st05_tank_data(raw);
    CHECK(d && d->max_speed[0] == 608 && d->start_cur[2] == 5 && d->first_behaviour[2] == 9 && d->paths[0][3].links[1] == 4);
    if (!d) return 1;

    St05Tank a; (void)init_st05_tank_801139ec(a, 0x20, 0x01, *d); CHECK(a.state_08 == 6 && a.index_03 == 0 && a.heading_56 == 512 && a.blk.hp_54 == 320);
    St05Tank b; (void)init_st05_tank_801139ec(b, 0x82, 0, *d); CHECK(b.state_08 == 5 && b.index_03 == 2);
    St05Tank c; (void)init_st05_tank_801139ec(c, 0x41, 0, *d); CHECK(c.state_08 == 4 && (c.blk.flags & kTankBlkNoPath) && c.speed_44 == 0);

    // Mission tank: 300 damage holds, the next 30 splits (0x605, message 5, 0x610), state 1 / behaviour 5.
    {
        St05TankInputs in; in.damage_31c = 0x08000000u | 300u;
        auto s = step_st05_tank(a, *d, in); CHECK(s.flags_set.empty() && s.sound_at == 160 && s.flash && a.state_08 == 6);
        in.damage_31c = 0x08000000u | 30u;
        s = step_st05_tank(a, *d, in);
        CHECK(s.flags_set.size() == 2 && s.flags_set[0] == 0x605 && s.flags_set[1] == 0x610 && s.message == 5 && s.gauge);
        CHECK(a.state_08 == 1 && a.behaviour_09 == 5);
        // A second split with 0x610 set: 0x605 only, no message.
        St05Tank a2; (void)init_st05_tank_801139ec(a2, 0x21, 0, *d);
        in.damage_31c = 0x08000000u | 400u; in.flag_610 = true;
        s = step_st05_tank(a2, *d, in); CHECK(s.flags_set.size() == 1 && !s.message && a2.state_08 == 1);
        // An untyped hit: sound 163 only.
        St05Tank a3; (void)init_st05_tank_801139ec(a3, 0x22, 0, *d);
        in.damage_31c = 50; s = step_st05_tank(a3, *d, in); CHECK(s.sound_at == 163 && a3.blk.hp_54 == 320);
    }
    // Intro / state-1 tank: life to 0 -> behaviour 8, the wreck after 60 ticks.
    {
        St05Tank k; (void)init_st05_tank_801139ec(k, 0x00, 0, *d); k.life_6e = 64;
        St05TankInputs in; in.damage_31c = 0x08000000u | 64u;
        auto s = step_st05_tank(k, *d, in); CHECK(k.behaviour_09 == 8 && s.rider.byte_0e_set == 64 && (k.blk.flags & kTankBlkDying));
        in.damage_31c = 0; bool exploded = false;
        for (int i = 0; i < 80 && !exploded; ++i) exploded = step_st05_tank(k, *d, in).explode;
        CHECK(exploded && k.state_08 == 0xFF);
    }
    // Behaviour 5 then the next one (state 1 starts with +9 = 5).
    {
        St05Tank k; (void)init_st05_tank_801139ec(k, 0x01, 0, *d); St05TankInputs in;
        CHECK(k.behaviour_09 == 5);
        for (int i = 0; i < 6; ++i) (void)step_st05_tank(k, *d, in);
        CHECK(k.behaviour_09 == 1 && k.anim_ac == 4);   // flag 0x20 clear -> behaviour 1
    }
    // The key: dropped (behaviour 3) to the ground, rises 60 ticks, bobs; the player close -> sound 5, 0x611.
    {
        St05Key k; St05KeyInputs in; in.pos = {{100, -500, 100}}; in.player = {{2000, 0, 2000}};
        (void)step_st05_key(k, in); CHECK(k.behaviour_09 == 1 && !k.drawn);
        k.behaviour_09 = 3; k.sub_0a = 0;
        auto s = step_st05_key(k, in); CHECK(s.y_set == -550 && k.drawn);
        in.ground = true; s = step_st05_key(k, in); CHECK(k.behaviour_09 == 0);
        in.ground = false; int rises = 0;
        for (int f = 0; f < 70; ++f) { s = step_st05_key(k, in); if (s.y_set && *s.y_set == in.pos[1] - 2) ++rises; }
        CHECK(rises == 60 && k.sub_0a == 2);
        in.player = {{110, -400, 110}}; s = step_st05_key(k, in); CHECK(s.sound_8001a008 == 5 && k.behaviour_09 == 4);
        s = step_st05_key(k, in); CHECK(s.flag_set == 0x611 && s.release);
    }
    // Rider: index 1 rides; the tank's wreck (behaviour 2) drops the key it holds after 60 ticks.
    {
        St05Rider r; (void)init_st05_rider_80111cec(r, 1, false); CHECK(r.state_08 == 1 && r.behaviour_09 == 1);
        St05Rider r2; (void)init_st05_rider_80111cec(r2, 2, false); CHECK(r2.behaviour_09 == 3);
        r.byte_0f |= 0x40;
        for (int i = 0; i < 40; ++i) (void)step_st05_rider(r, 1024);
        CHECK(r.heading == 1024 && r.behaviour_09 == 1);
        r.behaviour_09 = 2; r.sub_0a = 0; bool ejected = false, dropped = false;
        for (int i = 0; i < 70 && !dropped; ++i) { const auto s = step_st05_rider(r, 2048); ejected |= s.eject_second; dropped |= s.drop_key; }
        CHECK(ejected && dropped && r.gone);
    }
    // Key pass: riders 0 and 1 (pair 0) close, rider 1 holds the key -> holder 8, receiver 7; the hop
    // throws at tick 15, the receiver catches after its countdown; both done, the key bit moved.
    {
        St05Rider r0, r1; (void)init_st05_rider_80111cec(r0, 0, false); (void)init_st05_rider_80111cec(r1, 1, false);
        r1.byte_0f |= 0x40; St05KeyPass kp;
        std::array<int16_t,3> p0{{0, 0, 0}}, p1{{1000, 0, 0}};
        auto at = [&](size_t idx, St05Rider*& r, std::array<int16_t,3>& pos) { if (idx == 0) { r = &r0; pos = p0; return true; } if (idx == 1) { r = &r1; pos = p1; return true; } return false; };
        const auto pr = st05_key_pass_80113e74(kp, *d, 1, at);
        CHECK(pr && kp.active && r1.behaviour_09 == 8 && r0.behaviour_09 == 7 && r0.partner == 1 && r1.partner == 0);
        CHECK(!st05_key_pass_80113e74(kp, *d, 2, at));   // one pass at a time
        bool threw = false, passed = false;
        for (int f = 0; f < 200 && !passed; ++f) {
            r0.partner_ready = (r1.byte_0e & 0x10) != 0; r1.partner_ready = (r0.byte_0e & 0x50) != 0;
            const auto s1 = step_st05_rider(r1, 0); const auto s0 = step_st05_rider(r0, 0);
            if (s1.throw_key) { threw = true; r0.partner_threw = true; r0.catch_ca = 16; }
            if (s0.pass_done) passed = true;
        }
        CHECK(threw && passed && (r0.byte_0f & 0x40) && !(r1.byte_0f & 0x40));
    }
    // Rider 2 (behaviour 3 from its init) as the shooter: in range it fires every 5 ticks for its burst
    // (0x801313D4[2] = 10 -> shots at ticks 0, 5, 10: the fire check runs before the count), pauses 30, then passes the shooter on.
    {
        St05Rider r; (void)init_st05_rider_80111cec(r, 2, false); r.player_dist2 = 0x100000;
        int shots = 0; bool next = false, alerted = false;
        for (int f = 0; f < 60 && !next; ++f) { const auto st = step_st05_rider(r, 0, 2); shots += st.fire; next |= st.next_shooter; alerted |= st.alert_all; }
        CHECK(alerted && shots == 3 && next);
        St05Rider far; (void)init_st05_rider_80111cec(far, 2, false); far.player_dist2 = 0xD00000; int far_shots = 0;
        for (int f = 0; f < 60; ++f) far_shots += step_st05_rider(far, 0, 2).fire;
        CHECK(far_shots == 0);
    }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("source_st05_tanks: ok\n");
    return 0;
}
