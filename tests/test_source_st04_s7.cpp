// S7 (source_st04_s7.h): the sneak line and the kids' scene, with a
// synthetic angle table (as in test_class20_19). Expected order from the
// oracle run from m3_14 (STAGE_LOADING.md "S7"): 0x60F, talks 72..77 with
// 0x611..0x615, then 0x20 and set 28.
#include "legends3ds/source_st04_s7.h"
#include <cstdio>
#include <vector>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    std::array<int32_t,12> steps{}; for (size_t i = 0; i < steps.size(); ++i) steps[i] = int32_t(i * 40);
    // Area 0 states 10..12.
    {
        uint8_t st = 10, b5 = 0;
        St04SneakInputs in; in.player_z = 3600; in.player_action = 1;
        auto s = st04_area0_sneak_step(st, b5, in); CHECK(st == 10);
        in.player_z = 3575;
        s = st04_area0_sneak_step(st, b5, in); CHECK(st == 11 && b5 == 0);
        s = st04_area0_sneak_step(st, b5, in); CHECK(st == 11 && !s.flag_set);   // waits for 0x80042238
        in.player_ready = true;
        s = st04_area0_sneak_step(st, b5, in); CHECK(st == 12 && s.flag_set == 0x60F && s.player_state_30);
        in.flag_60f = true;
        s = st04_area0_sneak_step(st, b5, in); CHECK(st == 12 && !s.object_set);
        in.flag_32 = true;
        s = st04_area0_sneak_step(st, b5, in); CHECK(st == 255 && s.object_set == 28 && s.call_8010207c);
        // Walking normally: 0x610; with neither flag state 12 goes back to 10.
        st = 10; b5 = 0; in = {}; in.player_z = 3500; in.player_action = 0; in.player_ready = true;
        s = st04_area0_sneak_step(st, b5, in); CHECK(st == 11 && b5 == 1);
        s = st04_area0_sneak_step(st, b5, in); CHECK(s.flag_set == 0x610);
        s = st04_area0_sneak_step(st, b5, in); CHECK(st == 10 && b5 == 0);
    }
    // The scene: three kids on a shared flag set.
    std::array<St04Kid,3> kids{{make_st04_kid(St04KidKind::Jim), make_st04_kid(St04KidKind::Bensley), make_st04_kid(St04KidKind::Osh)}};
    std::array<St04KidInputs,3> in{};
    const std::array<std::array<int16_t,3>,3> pos{{{{-3584, -1, 3068}}, {{-3712, -1, 3280}}, {{-3456, -1, 3280}}}};
    for (int i = 0; i < 3; ++i) { in[i].self = pos[i]; in[i].angle_steps = &steps; in[i].player = {{-3600, -1, 3600}}; }
    kids[1].point_c4 = kids[2].point_c4 = pos[0];
    bool f60f = false, f32 = false; std::array<bool,7> f61{};
    std::vector<uint8_t> talks; int released = 0; bool talk_busy = false; int busy_left = 0;
    for (int f = 0; f < 2000 && released < 3; ++f) {
        if (f == 5) f60f = true;
        if (busy_left && --busy_left == 0) talk_busy = false;
        for (int i = 0; i < 3; ++i) {
            if (kids[i].state_08 == 255) continue;
            auto& x = in[i];
            x.flag_60f = f60f; x.flag_32 = f32; x.flag_611 = f61; x.talk_busy = talk_busy;
            const auto t = step_st04_kid(kids[i], x);
            if (t.heading_add) x.heading = uint16_t((x.heading + *t.heading_add) & 0xFFF);
            if (t.talk) { talks.push_back(*t.talk); talk_busy = true; busy_left = 3; }
            for (uint8_t k = 0; k < t.flag_set_count; ++k) {
                const uint16_t fl = t.flags_set[k];
                if (fl == 0x20) f32 = true; else if (fl >= 0x611 && fl <= 0x617) f61[fl - 0x611] = true;
            }
            if (t.released) { ++released; kids[i].state_08 = 255; }
        }
    }
    CHECK((talks == std::vector<uint8_t>{72, 73, 74, 75, 76, 77}));
    CHECK(f32 && f61[0] && f61[1] && f61[2] && f61[3] && f61[4]);
    CHECK(released == 3);
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("source_st04_s7: ok\n");
    return 0;
}
