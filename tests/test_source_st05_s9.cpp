// S9 in ST05 area 1 (source_st05_s9.h): event 0x0E scene 1 on its cooked
// timeline 0x80130224. Expected from the instructions and oracle save m3_29:
// patrolman 7, Roll 6, 9, 8, 10, 11, 12, 13, 22, 23, 24, 25, 14, 15, the
// Servbots 0..3, the mission card 4; flags 9, 0x607, 0x608, 0x609 set and
// 0x60A / 0x60C clear at the end.
#include "legends3ds/source_st05_s9.h"
#include <cstdio>
#include <set>
#include <vector>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    {
        uint8_t st = 0;
        auto a = st05_area1_80106e38(st, [](uint16_t) { return false; });
        CHECK(a.event14_scene == 1 && a.door_row_14 && st == 1);
        a = st05_area1_80106e38(st, [](uint16_t f) { return f == 0x611; });
        CHECK(a.event14_scene == 2 && st == 2);
        st = 0; a = st05_area1_80106e38(st, [](uint16_t f) { return f == 9; });
        CHECK(!a.event14_scene && st == 3);
    }
    St05Event14Profile p; p.loaded = true;
    const uint32_t cb = kSt05Event14RecordCallback;
    p.timeline.records = {{0xFFFF0000u, cb}, {0xFFFF0100u, cb}, {0xFFFF0200u, cb}, {0x00A00001u, cb}, {0x00A00101u, cb},
                          {0xFFFF0201u, cb}, {0x00140301u, cb}, {0xFFFF0401u, cb}, {0x001E0501u, cb}, {0x001E0601u, cb},
                          {0x000F0701u, cb}, {0x003C0801u, cb}, {0xFFFF0901u, cb}, {0xFFFF0A01u, cb}, {0xFFFF0B01u, cb},
                          {0xFFFF0C01u, cb}, {0x000000FFu, 0}};
    std::set<uint16_t> flags;   // temp flags 0x600.. are clear after a stage load (m3_27 has none; m3_28's are ST04's)
    St05Event14Flags f;
    f.get = [&](uint16_t n) { return flags.count(n) != 0; };
    f.set = [&](uint16_t n, bool v) { if (v) flags.insert(n); else flags.erase(n); };
    St03Event8 ev; ev.active = true; ev.event = 14; ev.scene = 1;
    St05Event14Tasks tasks; St05Event14Inputs in;
    St05RollV3 roll; bool roll_live = false;
    std::vector<uint8_t> lines; std::vector<uint8_t> sets; bool ended = false; int open_ticks = 0;
    for (int frame = 0; frame < 6000 && !ended; ++frame) {
        in.player_ready = true; in.subphase_2 = frame > 2; in.player_anim_ended = true;
        in.window_open = open_ticks > 0; if (open_ticks) --open_ticks;
        const auto s = step_st05_event14(ev, tasks, p, in, f);
        CHECK(!s.scene_unported);
        for (uint8_t m = 0; m < s.message_count; ++m) { lines.push_back(s.messages[m]); open_ticks = 2; }
        if (s.spawn_set) { sets.push_back(*s.spawn_set); if (*s.spawn_set == 3) { roll = {}; roll_live = true; } else roll_live = false; }
        if (roll_live) {
            if (s.objects[0].state_09) { roll.behaviour_09 = *s.objects[0].state_09; roll.sub_0a = 0; }
            St05RollV3Inputs ri; ri.anim_ended = true;
            const auto k = step_st05_roll_v3(roll, ri);
            if (k.flag_set) flags.insert(*k.flag_set);
        }
        ended = s.ended;
    }
    CHECK(ended);
    CHECK((lines == std::vector<uint8_t>{7, 6, 9, 8, 10, 11, 12, 13, 22, 23, 24, 25, 14, 15, 0, 1, 2, 3, 4}));
    CHECK((sets == std::vector<uint8_t>{3, 4, 5}));
    CHECK(flags.count(9) && flags.count(0x607) && flags.count(0x608) && flags.count(0x609));
    // m3_29: 0x607, 0x608, 0x609, 0x60B, 0x60D are the temp flags left set.
    std::set<uint16_t> temp; for (auto x : flags) if (x >= 0x600 && x < 0x630) temp.insert(x);
    CHECK((temp == std::set<uint16_t>{0x607, 0x608, 0x609, 0x60B, 0x60D}));
    // Scene 2: message 40, then 0x620 and 0x52D.
    {
        St03Event8 e2; e2.active = true; e2.event = 14; e2.scene = 2; St05Event14Tasks t2; St05Event14Inputs i2; i2.player_ready = true;
        std::set<uint16_t> fl{0x60A}; St05Event14Flags g;
        g.get = [&](uint16_t n) { return fl.count(n) != 0; }; g.set = [&](uint16_t n, bool v) { if (v) fl.insert(n); else fl.erase(n); };
        auto s = step_st05_event14(e2, t2, p, i2, g); CHECK(s.message_count == 1 && s.messages[0] == 40 && s.player_hold_pose && !fl.count(0x60A));
        i2.window_bit31 = true; s = step_st05_event14(e2, t2, p, i2, g); CHECK(!s.ended);
        i2.window_bit31 = false; (void)step_st05_event14(e2, t2, p, i2, g); s = step_st05_event14(e2, t2, p, i2, g);
        CHECK(s.ended && fl.count(0x620) && fl.count(0x52D));
    }
    if (failures) { std::printf("lines:"); for (auto l : lines) std::printf(" %u", l); std::printf("\n%d failures\n", failures); return 1; }
    std::printf("source_st05_s9: ok\n");
    return 0;
}
