// S10 in ST05 area 1 (source_st05_s10.h): area 1 states 2..5 and event 6 on its
// cooked timelines (0x8012EE28 / 0x8012EE38). Expected from the instructions:
// spawn 0x8012E7FC, the fade, the six records, then the end: area request 1,
// the player at (1024,-1,7136), the mech at (1024,-1,8448), sound 6.
#include "legends3ds/source_st05_s10.h"
#include <cstdio>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    {
        uint8_t st = 2;
        auto a = st05_area1_late_80106e38(st, [](uint16_t) { return false; }); CHECK(!a.start_event6 && st == 2);
        a = st05_area1_late_80106e38(st, [](uint16_t f) { return f == 0x620; }); CHECK(a.start_event6 && a.flag_set == 0x621 && st == 3);
        a = st05_area1_late_80106e38(st, [](uint16_t) { return false; }); CHECK(a.door_row_14 && st == 4);
        a = st05_area1_late_80106e38(st, [](uint16_t) { return false; }); CHECK(st == 4);
    }
    St05Event6Profile p; p.loaded = true;
    p.ta.records = {{0x00D20005u, 0x80101ED0u}, {0x000000FFu, 0}};
    p.tb.records = {{0x00E60100u, 0x80101F1Cu}, {0x00D20200u, 0x80101FC0u}, {0x004B0300u, 0x80102008u}, {0x007D0400u, 0x801020B4u},
                    {0x00E10001u, 0x80102130u}, {0x010E0101u, 0x80102150u}, {0x01860201u, 0x8010216Cu}, {0x00870002u, 0x80102188u},
                    {0x003C0102u, 0x801021D4u}, {0x004B0003u, 0x801021F4u}, {0x00300103u, 0x80102374u}, {0x002D0203u, 0x801023ACu},
                    {0x00640303u, 0x8010249Cu}, {0x005C0004u, 0x801024FCu}, {0x00690104u, 0x80102588u}, {0x00870204u, 0x80102588u},
                    {0x00960304u, 0x80102588u}, {0x001E0404u, 0x80102588u}, {0x00C30504u, 0x80102588u}, {0x010E0604u, 0x80102588u},
                    {0x004B0704u, 0x80102588u}, {0x01130804u, 0x80102588u}, {0x01310904u, 0x80102854u}, {0x00960A04u, 0x801028B8u},
                    {0x000000FFu, 0}};
    for (int skip = 0; skip < 2; ++skip) {
        St05Event6 e; e.ev.active = true; e.ev.event = 6; St05Event6Inputs in; in.player_ready = true;
        size_t spawned = 0; bool area = false, placed = false, mech = false, ended = false, fade = false, last_cb = false; int frames = 0;
        for (; frames < 20000 && !ended; ++frames) {
            in.start_pressed = skip && frames == 50;
            const auto s = step_st05_event6_801017c4(e, p, in);
            spawned += s.spawn_records.size();
            area |= s.area_request == 1; placed |= s.player_place; mech |= s.create_mech; fade |= s.fade_out_8001d58c;
            if (s.record_callback == 0x801028B8u) last_cb = true;
            ended = s.ended;
        }
        CHECK(ended && area && placed && mech);
        if (!skip) CHECK(spawned == 7 && fade && last_cb);
        else CHECK(spawned == 1 && !fade);
    }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("source_st05_s10: ok\n");
    return 0;
}
