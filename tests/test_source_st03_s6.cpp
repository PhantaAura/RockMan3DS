// S6 (source_st03_s6.h): Roll at the car -> event 0x60 -> workshop -> event
// 0x61, on synthetic timelines shaped like the cooked ones (0x80116768:
// three holds + 50 ticks with byte 1 = 3; 0x80116810: eight holds + one tick
// with byte 1 = 8). A synthetic angle table (as in test_class20_19).
#include "legends3ds/source_st03_s6.h"
#include <cstdio>
#include <vector>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static St03S6Profile profile() {
    St03S6Profile p;
    p.t60.token = kSt03Event60Timeline;
    p.t60.records = {{{0xFFFF0000u, 0x801048D8u}}, {{0xFFFF0100u, 0x801048D8u}}, {{0xFFFF0200u, 0x801048D8u}}, {{0x00320300u, 0x801048D8u}}, {{0xFFu, 0}}};
    p.t61.token = kSt03Event61Timeline;
    for (uint32_t i = 0; i < 8; ++i) p.t61.records.push_back({{0xFFFF0000u | (i << 8), 0x80104CFCu}});
    p.t61.records.push_back({{0x00010800u, 0x80104CFCu}});
    p.t61.records.push_back({{0xFFu, 0}});
    p.c60.token = kSt03Event60Camera; p.c61.token = kSt03Event61Camera;
    p.loaded60 = p.loaded61 = true;
    return p;
}

static SourceAngleSteps steps() { SourceAngleSteps t{}; for (size_t i = 0; i < t.size(); ++i) t[i] = int32_t(i * 40); return t; }

int main() {
    const auto p = profile();
    const auto table = steps();
    // Area 2's late states.
    {
        std::vector<uint16_t> on;
        const auto flag = [&](uint16_t f) { for (auto x : on) if (x == f) return true; return false; };
        uint8_t st = 4;
        auto s = st03_area2_late_step(st, flag);
        CHECK(s.start_event == 0x60 && st == 5);
        s = st03_area2_late_step(st, flag); CHECK(!s.start_event && st == 5);   // waits for 0x45
        on.push_back(0x45);
        s = st03_area2_late_step(st, flag);
        CHECK(s.start_event == 0x61 && s.flag_set == 0x46 && s.release_slot0 && st == 255);
        st = 3; on = {0x1A};
        s = st03_area2_late_step(st, flag);
        CHECK(s.message == 103 && s.release_set && s.object_set == 10 && st == 255);
    }
    // Roll at the car + event 0x60.
    auto roll = make_st03_s6_actor(St03S6Kind::RollCar);
    St03S6ActorInputs ai; ai.angle_steps = &table;
    ai.self = {{5870, -1, 19954}}; ai.player = {{5870, -1, 20100}};   // the player straight down +z
    auto k = step_st03_s6_actor(roll, ai); CHECK(k.init && k.anim_request == 0 && roll.state_08 == 1);
    k = step_st03_s6_actor(roll, ai); CHECK(!k.area_state);
    ai.player_targets_me = true;
    k = step_st03_s6_actor(roll, ai); CHECK(k.area_state == 4 && k.clear_player_target && roll.state_08 == 2);
    ai.player_targets_me = false;
    auto ev = start_st03_s6_event(0x60);
    St03S6EventInputs ei; ei.player = ai.player; ei.angle_steps = &table;
    std::vector<uint8_t> msgs;
    bool workshop = false; std::optional<uint16_t> flag_set; bool ended = false;
    int forward = 0;
    for (int f = 0; f < 600 && ev.active; ++f) {
        ei.player_ready = true;
        const auto s = step_st03_event60_80104b80(ev, p, ei);
        if (f == 0) CHECK(s.player_state_30 && ev.state == 1);
        if (s.player_forward) ++forward;
        // Player state 3 copies the target heading +0x442 into +0x56 each frame.
        if (s.base.player && s.base.player->heading) ei.player_heading = *s.base.player->heading;
        if (s.base.player_heading_add) ei.player_heading = uint16_t((ei.player_heading + *s.base.player_heading_add) & 0xFFF);
        if (s.workshop) workshop = true;
        if (s.base.flag_set) flag_set = s.base.flag_set;
        if (s.base.ended) ended = true;
        ai.event_e9 = ev.counters.e9; ai.event_active = ev.active;
        k = step_st03_s6_actor(roll, ai);
        if (k.heading_add) ai.heading = uint16_t((ai.heading + *k.heading_add) & 0xFFF);
        if (k.message) msgs.push_back(*k.message);
        if (k.next_record) st03_event_next_record_8001f158(ev);
    }
    CHECK((msgs == std::vector<uint8_t>{13, 14, 15, 16, 17}));
    CHECK(workshop && ended && flag_set == 0x45 && !ev.active);
    CHECK(forward > 0);                                   // the player walks into the car (script state 5)
    CHECK(roll.state_08 >= 13);
    // Flag 0x1A releases her.
    ai.flag_1a = true; k = step_st03_s6_actor(roll, ai); CHECK(k.released);
    // The workshop, first visit.
    {
        auto w = start_st03_workshop();
        St03WorkshopInputs wi; wi.flag_24 = true;
        std::vector<uint8_t> blocks; bool equip = false, cleared = false, fin = false;
        for (int f = 0; f < 20 && w.active; ++f) {
            const auto s = step_st03_workshop_801d816c(w, wi);
            if (s.open_block) blocks.push_back(*s.open_block);
            if (s.flag_clear == 0x24) { cleared = true; wi.flag_24 = false; }
            equip |= s.equip_weapon11; fin |= s.finished;
        }
        CHECK((blocks == std::vector<uint8_t>{30, 28}) && equip && cleared && fin);
    }
    // Event 0x61 with Roll v7 (slot 0) and the officer (slot 1).
    {
        auto ev61 = start_st03_s6_event(0x61);
        auto r7 = make_st03_s6_actor(St03S6Kind::RollCard);
        auto off = make_st03_s6_actor(St03S6Kind::OfficerCard);
        St03S6ActorInputs ri, oi; ri.angle_steps = oi.angle_steps = &table;
        ri.self = {{5870, -1, 19954}}; oi.self = {{5870, -1, 20300}};
        ri.player = oi.player = {{5870, -1, 20122}};
        St03S6EventInputs e; e.angle_steps = &table; e.player = ri.player; e.slot0 = ri.self; e.slot1 = oi.self;
        std::vector<uint8_t> m;
        bool spawned = false, ended61 = false, generic = false, off_released = false;
        for (int f = 0; f < 800; ++f) {
            e.player_ready = true;
            if (ev61.active) {
                const auto s = step_st03_event61_80104ff4(ev61, p, e);
                spawned |= s.spawn61; ended61 |= s.base.ended;
                for (uint8_t i = 0; i < s.base.message_count; ++i) m.push_back(s.base.messages[i]);
            }
            if (!spawned) continue;
            for (int a = 0; a < 2; ++a) {
                auto& in = a ? oi : ri; auto& act = a ? off : r7;
                if (a && off_released) continue;
                in.event_e9 = ev61.counters.e9; in.event_active = ev61.active; in.slot0 = ri.self;
                const auto t = step_st03_s6_actor(act, in);
                if (t.heading_add) in.heading = uint16_t((in.heading + *t.heading_add) & 0xFFF);
                if (t.message) m.push_back(*t.message);
                if (t.next_record) st03_event_next_record_8001f158(ev61);
                if (t.released) off_released = true;
                if (t.become_generic == 92) generic = true;
            }
            if (generic) break;
        }
        CHECK(spawned && ended61 && off_released && generic);
        CHECK((m == std::vector<uint8_t>{177, 178, 179, 180, 181, 182, 183, 184, 185}));
    }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("source_st03_s6: ok\n");
    return 0;
}
