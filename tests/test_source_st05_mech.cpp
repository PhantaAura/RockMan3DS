// S11 mech, part 1 (source_st05_mech.h): init modes, the floor zones, the
// drop-in (state 3 / 5 -> 3 -> landing at y -1, animation 19) and behaviour 0.
#include "legends3ds/source_st05_mech.h"
#include <cstdio>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    CHECK(st05_mech_zone(1024, 8448, 16) == 1);     // (x >> 9, z >> 9) = (2, 16): zone 1 {0, 15, 4, 19}
    CHECK(st05_mech_zone(-6000, 8448, 4) == 0);     // (-12, 16): zone 0 {-13, 15, -9, 19}
    CHECK(st05_mech_zone(9000, -9000, 16) == 16);   // none
    St05Mech m; (void)init_st05_mech_8011adb4(m, 0, 0x02, 40); CHECK(m.state_08 == 1 && m.life_6e == 2560 && m.heading == 1024);
    St05Mech d; (void)init_st05_mech_8011adb4(d, 1, 0, 40); CHECK(d.state_08 == 3);
    // Drop-in: +9 = 5 places it high, then it falls and lands.
    d.behaviour_09 = 5; St05MechInputs in; in.pos = {{1024, -10240, 8448}};
    auto s = step_st05_mech(d, in); CHECK(s.place && (*s.place)[1] == -10240 && d.behaviour_09 == 3);
    bool landed = false;
    for (int f = 0; f < 400 && !landed; ++f) {
        s = step_st05_mech(d, in); if (s.fall_dy) in.pos[1] = int16_t(in.pos[1] + *s.fall_dy);
        if (s.place) { in.pos = *s.place; landed = s.landing_dust; }
    }
    CHECK(landed && in.pos[1] == -1 && d.behaviour_09 == 0 && d.anim_ac == 19);
    // State 1 behaviour 0: 15 ticks, then behaviour 1.
    for (int f = 0; f < 16; ++f) (void)step_st05_mech(m, in);
    CHECK(m.behaviour_09 == 1);
    // Hits: a weak part (0) and another (2); the stagger after 320 weak damage; death only in zone 1.
    {
        St05Mech h; (void)init_st05_mech_8011adb4(h, 0, 0, 64); St05MechClass c; CHECK(h.life_6e == 4096);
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
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("source_st05_mech: ok\n");
    return 0;
}
