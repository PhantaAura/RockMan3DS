// S11 mech shots (source_st05_mech_shot.h): the launches 0x80030EE8 / 0x80030934 and item class 1's
// init / flight / end.
#include "legends3ds/source_st05_mech_shot.h"
#include <cstdio>
#include <cstdlib>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    // Straight: 96 a tick toward a point 960 away along +z -> vz = 96 << 8, 10 ticks.
    {
        St05MechShot r; r.start = {{0, -500, 0}}; r.aim = {{0, -500, 960}}; r.a2 = 96; r.launch_934 = false;
        auto s = make_st05_mech_shot(r);
        CHECK(s.vel_44[2] == 96 * 256 && s.vel_44[0] == 0 && s.ticks_4a == 10 && s.acc_4c[1] == 0);
        auto t = step_st05_item_shot(s, 0, false);
        CHECK(s.state_08 == 1 && s.radius_98 == 32 && s.damage_0e == 4 && s.life_0b == 240 && t.proxy);
        for (int k = 0; k < 10; ++k) t = step_st05_item_shot(s, 0, false);
        CHECK(s.pos_14[2] == 960 && s.pos_14[1] == -500 && s.live);
        t = step_st05_item_shot(s, 0x02000000u, false); CHECK(s.state_08 == 2);   // hit -> end
        t = step_st05_item_shot(s, 0, false); CHECK(t.released && !s.live);
    }
    // Arc (missile): gravity 256 brings it down near the aim after about ticks_4a ticks.
    {
        St05MechShot r; r.type_0f = 1; r.start = {{0, -600, 0}}; r.aim = {{0, -80, 2000}}; r.a2 = 40; r.launch_934 = true;
        auto s = make_st05_mech_shot(r);
        CHECK(s.acc_4c[1] == 256 && s.vel_44[1] < 0 && s.ticks_4a > 0);
        (void)step_st05_item_shot(s, 0, false);
        int k = 0; St05ItemShotTick t;
        while (s.live && k < 240) { t = step_st05_item_shot(s, 0, false); ++k; if (s.live) CHECK(t.trail); }
        CHECK(!s.live && t.released && std::abs(s.pos_14[2] - 2000) < 200);   // landed (y >= 0) near the aim
    }
    // Range clamp: a3 != 0 caps the horizontal distance used for the lift.
    {
        St05ItemShot a, b; a.pos_14 = b.pos_14 = {{0, -600, 0}};
        source_launch_80030934(a, {{0, -80, 4000}}, 120, 0); source_launch_80030934(b, {{0, -80, 4000}}, 120, 2560);
        CHECK(a.vel_44[2] == b.vel_44[2] && a.vel_44[1] != b.vel_44[1]);
    }
    // Wall at init -> straight to the end state.
    { St05MechShot r; r.start = {{0, -100, 0}}; r.aim = {{100, -100, 0}}; r.a2 = 96; auto s = make_st05_mech_shot(r); (void)step_st05_item_shot(s, 0, true); CHECK(s.state_08 == 2); }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("source_st05_mech_shot: ok\n");
    return 0;
}
