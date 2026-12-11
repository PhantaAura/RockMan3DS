// S8b (source_st06_s8b.h): area 0's guard switch and poll, the guard's talk,
// event 0x0D with its controllers (synthetic world: guard walks arrive at once),
// City Hall's area update and event 0x0B's message order.
#include "legends3ds/source_st06_s8b.h"
#include "legends3ds/source_st03_s6.h"
#include <cstdio>
#include <vector>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    std::vector<uint16_t> on; const auto flag = [&](uint16_t f) { for (auto x : on) if (x == f) return true; return false; };
    uint8_t st = 0;
    auto a = st06_area0_update_80100804(st, flag); CHECK(a.object_set == 0 && st == 1);
    a = st06_area0_update_80100804(st, flag); CHECK(a.guards_to_v3 && st == 2);
    a = st06_area0_update_80100804(st, flag); CHECK(!a.start_event13);
    St06Guard g; St06GuardInputs gi; gi.player_targets_me = true;
    auto gt = step_st06_guard(g, gi); CHECK(gt.flag_set == 0x605 && gt.clear_player_target);
    on.push_back(0x605); a = st06_area0_update_80100804(st, flag); CHECK(a.start_event13 && st == 3);

    St06EventProfile p; p.loaded13 = p.loaded11 = true;
    p.t13.records = {{{0xFFFF0000u, 0x80102124u}}, {{0xFFu, 0u}}};
    p.t11hold.records = {{{0xFFFF0000u, 0x80101A38u}}, {{0xFFu, 0u}}};
    p.t11.records = {{{0x00080000u, 0x80101A38u}}, {{0xFFu, 0u}}};
    auto ev = start_st03_s6_event(13);
    std::array<bool,0x20> f600{}; std::array<St06Controller,3> ctl{};
    St06EventInputs in; in.player_ready = true;
    std::vector<uint8_t> msgs; bool cut = false; int window = 0;
    for (int fr = 0; fr < 2000 && ev.active; ++fr) {
        in.window_open = window > 0; if (window) --window;
        in.flag_604 = f600[4];
        const auto s = step_st06_event13_80101af4(ev, p, in);
        for (uint8_t i = 0; i < s.flag_clear_count; ++i) f600[s.flags_clear[i] - 0x600] = false;
        if (s.base.flag_set) f600[*s.base.flag_set - 0x600] = true;
        if (s.spawn_controllers) for (uint8_t k = 0; k < 3; ++k) ctl[k] = {true, k, 0, 0};
        for (uint8_t i = 0; i < s.base.message_count; ++i) { msgs.push_back(s.base.messages[i]); window = 5; }
        if (s.area_cut) cut = (*s.area_cut)[0] == 6 && (*s.area_cut)[1] == 1;
        for (auto& c : ctl) {
            const auto t = step_st06_controller(c, f600, window > 0);
            for (uint8_t i = 0; i < t.flag_clear_count; ++i) f600[t.flags_clear[i] - 0x600] = false;
            for (uint8_t i = 0; i < t.flag_set_count; ++i) f600[t.flags_set[i] - 0x600] = true;
            if (t.guard3_action == 3) f600[8] = true;          // the guard's walk "arrives" (0x608)
            if (t.message) { msgs.push_back(*t.message); window = 5; }
        }
    }
    CHECK((msgs == std::vector<uint8_t>{10, 11}) && cut && !ev.active);
    uint8_t s1 = 0; on = {}; const auto a1 = st06_area1_update_80100924(s1, flag); CHECK(a1.flag_set == 2 && a1.start_event11);
    auto e11 = start_st03_s6_event(11);
    St06EventInputs i11; i11.player_ready = true; i11.subphase_2 = true; i11.actors_ready = true;
    std::vector<uint8_t> m11; bool done = false;
    for (int fr = 0; fr < 2000 && e11.active; ++fr) {
        const auto s = step_st06_event11_801012cc(e11, p, i11);
        for (uint8_t i = 0; i < s.base.message_count; ++i) m11.push_back(s.base.messages[i]);
        if (s.base.ended) done = s.place_npcs && s.release11;
    }
    CHECK((m11 == std::vector<uint8_t>{12, 13, 14, 15, 16, 17, 18}) && done);
    // Event 0x0B's camera programs (table 0x80122894): program 0 from the scene
    // start, then 1 / 2 / 3 / 0 at the timeline switches of subs 3 / 6 / 13 / 16;
    // the record callback 0x80101A38 runs each one (op 16 stores the target).
    {
        St06EventProfile c = p; c.cameras11 = true;
        for (size_t k = 0; k < 4; ++k)   // op 16 target (k, 0, 0) << 16, then the end marker
            c.c11[k].words = {0x10000000u, uint32_t(k + 1) << 16, 0u, 0u, 0xFFFFFFFFu};
        auto e = start_st03_s6_event(11);
        std::vector<int32_t> seen; size_t last = 99;
        for (int fr = 0; fr < 2000 && e.active; ++fr) {
            (void)step_st06_event11_801012cc(e, c, i11);
            if (!e.camera_program) continue;
            const size_t k = size_t(e.camera_program - c.c11.data());
            if (k != last) { last = k; seen.push_back(int32_t(k)); }
            CHECK(e.camera.pc == 0 || e.camera.target[0] == int32_t((k + 1) << 16));
        }
        CHECK((seen == std::vector<int32_t>{0, 1, 2, 3, 0}));
        // Without cooked cameras the event leaves no stale program behind.
        auto f = start_st03_s6_event(11); f.camera_program = &p.c13;
        (void)step_st06_event11_801012cc(f, p, i11); CHECK(!f.camera_program);
    }
    // Event 0x62: Tron's lines 18 / 20 around the player's 19, then the end.
    {
        St06EventProfile q; q.loaded98 = true;
        q.t98.records = {{{0xFFFF0000u, 0x80107F1Cu}}, {{0xFFFF0100u, 0x80107F1Cu}}, {{0x00DC0200u, 0x80107F1Cu}}, {{0xFFu, 0u}}};
        auto e98 = start_st03_s6_event(98);
        St06Chaser tron{St06ChaserKind::Tron}, dog{St06ChaserKind::Dog};
        St06EventInputs i98; i98.player_ready = true;
        std::vector<uint8_t> m; bool spawned = false, ended = false, released = false;
        for (int fr = 0; fr < 2000 && !ended; ++fr) {
            const auto s = step_st06_event98_801081b0(e98, q, i98);
            spawned |= s.spawn98; ended = s.base.ended; released = s.area_state_zero && (s.release98 & 0xC);
            for (uint8_t i = 0; i < s.base.message_count; ++i) m.push_back(s.base.messages[i]);
            if (!spawned) continue;
            St06ChaserInputs ci; ci.event_e9 = e98.counters.e9;
            const auto t = step_st06_chaser(tron, ci);
            if (t.message) m.push_back(*t.message);
            if (t.next_record) st03_event_next_record_8001f158(e98);
            (void)step_st06_chaser(dog, ci);
        }
        CHECK((m == std::vector<uint8_t>{18, 19, 20}) && ended && released);
    }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("source_st06_s8b: ok\n");
    return 0;
}
