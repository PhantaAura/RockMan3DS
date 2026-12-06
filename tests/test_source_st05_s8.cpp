// S8a (source_st05_s8.h): area 0's trigger, event 0x0C's eleven states and its
// four controllers on a synthetic timeline (0x80130184: one hold + end).
#include "legends3ds/source_st05_s8.h"
#include "legends3ds/source_st03_s6.h"
#include <cstdio>
#include <vector>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    {
        std::vector<uint16_t> on; const auto flag = [&](uint16_t f) { for (auto x : on) if (x == f) return true; return false; };
        uint8_t st = 0; auto a = st05_area0_update_80106ccc(st, flag);
        CHECK(a.start_event == 0x0C && st == 255);
        st = 0; on = {5}; a = st05_area0_update_80106ccc(st, flag); CHECK(a.object_set == 1 && !a.start_event);
        st = 0; on = {2}; a = st05_area0_update_80106ccc(st, flag); CHECK(a.object_set == 2 && a.tron_dog_unported && st == 1);
    }
    St05Event12Profile p; p.loaded = true;
    p.timeline.token = kSt05Event12Timeline; p.timeline.records = {{{0xFFFF0000u, 0x80105BF0u}}, {{0xFFu, 0u}}};
    p.camera.token = kSt05Event12Camera;
    auto ev = start_st03_s6_event(0x0C);
    St05Event12Inputs in; in.player_ready = true; in.subphase_2 = true;
    std::array<St05Controller,4> ctl{};
    std::array<bool,0x20> f600{};
    std::vector<uint8_t> msgs; std::vector<std::pair<int,uint8_t>> actions; bool ended = false, flag5 = false;
    for (int fr = 0; fr < 2000 && !ended; ++fr) {
        const auto s = step_st05_event12_801052d8(ev, p, in);
        for (uint8_t i = 0; i < s.flag_clear_count; ++i) f600[s.flags_clear[i] - 0x600] = false;
        for (uint8_t i = 0; i < s.flag_set_count; ++i) f600[s.flags_set[i] - 0x600] = true;
        if (s.spawn_controllers) for (uint8_t k = 0; k < 4; ++k) ctl[k] = {true, k, 0, 0};
        for (uint8_t i = 0; i < s.base.message_count; ++i) msgs.push_back(s.base.messages[i]);
        if (s.base.flag_set == 5) flag5 = true;
        if (s.base.ended) { ended = true; CHECK(s.release_set && s.spawn_set == 1 && s.stop_controllers); }
        for (int k = 0; k < 4; ++k) {
            const auto t = step_st05_controller(ctl[k], f600);
            if (t.flag_clear) f600[*t.flag_clear - 0x600] = false;
            if (t.object_action) actions.push_back({k, *t.object_action});
        }
    }
    CHECK((msgs == std::vector<uint8_t>{15, 16, 17, 18}));
    CHECK(ended && flag5);
    // Tron (controller 0) takes 0x606 three times here: +9 = 1, 0, 2.
    int tron = 0; for (auto& a : actions) if (a.first == 0) ++tron;
    CHECK(tron == 3);
    // A Servbot (+3 = 1) told to walk off (action 2) reaches (1659, -1, -315) and sets 0x61B.
    {
        std::array<int32_t,12> steps{}; for (size_t i = 0; i < steps.size(); ++i) steps[i] = int32_t(i * 40);
        auto sb = make_st05_actor(St05ActorKind::Servbot, 1);
        St05ActorInputs ai; ai.action_09 = 2; ai.self = {{1659, -1, -900}}; ai.angle_steps = &steps;
        std::optional<uint16_t> done; int walked = 0;
        for (int fr = 0; fr < 400 && !done; ++fr) {
            const auto t = step_st05_actor(sb, ai);
            if (t.heading_add) ai.heading = uint16_t((ai.heading + *t.heading_add) & 0xFFF);
            if (t.walk) { ++walked; ai.self[2] = int16_t(ai.self[2] + 8); }   // stand-in for 0x8002FEA4 toward +z
            if (t.flag_set) done = t.flag_set;
        }
        CHECK(sb.request_ac == 0 && walked > 0 && done == 0x61B);
        auto tron = make_st05_actor(St05ActorKind::Tron, 0);
        St05ActorInputs ti; ti.action_09 = 1;
        step_st05_actor(tron, ti); CHECK(tron.request_ac == 17);
        ti.animation_finished = true; ti.rand = 5; step_st05_actor(tron, ti); CHECK(tron.request_ac == 0 && tron.timer_36c == 21);
    }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("source_st05_s8: ok\n");
    return 0;
}
