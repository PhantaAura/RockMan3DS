// S9 in ST03 area 2 (source_st03_s9.h, event 8 scenes 3 / 4 in
// source_st03_event8.cpp). Expected from the instructions and oracle saves
// m3_25 -> m3_26 (+0x17) -> m3_27 (+6, +0xB): scene 3 shows lines 94 and 71
// and sets 0x17; Roll (set 12) sets 0x604; scene 4 shows 95, 53, 54, 55, 57,
// swaps sets 13 / 14 / 15 and ends with 6, 0xB and set 16.
#include "legends3ds/source_st03_event8.h"
#include "legends3ds/source_st03_s9.h"
#include <cstdio>
#include <vector>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static void collect_flags(const St03Event8Step& s, std::vector<uint16_t>& flags) {
    if (s.flag_set) flags.push_back(*s.flag_set);
    for (uint8_t i = 0; i < s.more_flag_count; ++i) flags.push_back(s.more_flags[i]);
}

int main() {
    // Area 2: state 0 with flags 1 and 2 -> scene 3; with 0x17 -> set 12, state 2; state 2 -> scene 4 on 0x604.
    {
        uint8_t st = 0;
        auto a = st03_area2_setup_step(st, [](uint16_t f) { return f == 1 || f == 2; });
        CHECK(a.event8_scene == 3 && st == 2);
        st = 0; a = st03_area2_setup_step(st, [](uint16_t f) { return f == 1 || f == 2 || f == 0x17; });
        CHECK(a.object_set == 12 && st == 2);
        auto b = st03_area2_state2_80100dd0(st, [](uint16_t) { return false; });
        CHECK(!b.event8_scene && st == 2);
        b = st03_area2_state2_80100dd0(st, [](uint16_t f) { return f == 0x604; });
        CHECK(b.event8_scene == 4 && b.clear_604 && st == 2);
        b = st03_area2_state2_80100dd0(st, [](uint16_t f) { return f == 6; });
        CHECK(!b.event8_scene && st == 255);
    }
    // Roll v2 in set 12 (+3 = 4): the talk sets 0x604 and takes the target.
    {
        St03RollV2 r; r.variant_03 = 4; St03RollV2Inputs in;
        auto t = step_st03_roll_v2(r, in); CHECK(r.behaviour_09 == 5 && t.talk_registered);
        in.player_targets_me = true; t = step_st03_roll_v2(r, in);
        CHECK(t.clear_player_target && !t.flag_set && r.sub_0a == 2);   // taken in sub 0; the talk runs next tick
        in.player_targets_me = false; t = step_st03_roll_v2(r, in);
        CHECK(t.flag_set == 0x604 && r.sub_0a == 3);
        in.turn_to_player = 5; t = step_st03_roll_v2(r, in);
        CHECK(t.heading_add == 5 && !t.flag_set);
    }
    // Roll v2 in set 14 (+3 = 2): 0x609 three times, then the turn -> 0x607.
    {
        St03RollV2 r; r.variant_03 = 2; St03RollV2Inputs in;
        auto t = step_st03_roll_v2(r, in); CHECK(r.behaviour_09 == 3 && t.anim_request == 16 && t.anim_frame == 29);
        in.flag_609 = true; t = step_st03_roll_v2(r, in); CHECK(t.flag_clear == 0x609 && t.anim_request == 20);
        in.flag_609 = false; in.anim_ended = true; t = step_st03_roll_v2(r, in); CHECK(t.anim_request == 21);
        in.anim_ended = false; in.flag_609 = true; t = step_st03_roll_v2(r, in); CHECK(t.heading_set == 2048 && t.anim_request == 17);
        t = step_st03_roll_v2(r, in); CHECK(t.anim_request == 1);
        in.flag_609 = false; in.turn_to_point = 64; t = step_st03_roll_v2(r, in); CHECK(t.heading_add == 64 && !t.flag_set);
        in.turn_to_point = 0; t = step_st03_roll_v2(r, in); CHECK(t.flag_set == 0x607 && t.anim_request == 17);
    }
    // Roll v2 in set 15 (+3 = 3): 0x609 -> run at 320 until within sqrt(2048) of 0x801170A4 -> 0x607.
    {
        St03RollV2 r; r.variant_03 = 3; St03RollV2Inputs in;
        (void)step_st03_roll_v2(r, in);
        in.flag_609 = true; auto t = step_st03_roll_v2(r, in); CHECK(t.anim_request == 2 && r.word_34c == 90);
        in.flag_609 = false; in.dist2_run_point = 5000; t = step_st03_roll_v2(r, in); CHECK(t.walk == 320 && !t.flag_set);
        in.dist2_run_point = 100; t = step_st03_roll_v2(r, in); CHECK(t.flag_set == 0x607);
    }
    // Scene 3 on its cooked timeline (0x801162EC).
    St03Event8Profile p; p.loaded = true; p.servbot_loaded = true; p.attack_loaded = true;
    p.servbot.records = {{0xFFFF0000u, 0x80103A88u}, {0x00780100u, 0x80103A88u}, {0x001E0200u, 0x80103A88u}, {0x000000FFu, 0}};
    p.attack.records = {{0xFFFF0000u, 0x80103A88u}, {0xFFFF0100u, 0x80103A88u}, {0xFFFF0200u, 0x80103A88u}, {0x000000FFu, 0}};
    {
        St03Event8 ev = start_st03_event8(3); St03Event8Inputs in;
        std::vector<uint8_t> lines, sets; std::vector<uint16_t> flags; bool ended = false, walked = false;
        for (int f = 0; f < 2000 && !ended; ++f) {
            in.player_ready = true; in.subphase_2 = f > 20; in.message_open = false; in.turn_to_roll = ev.state == 6 && f % 3 ? 32 : 0;
            const auto s = step_st03_event8(ev, p, in);
            CHECK(!s.unsupported_scene);
            for (uint8_t m = 0; m < s.message_count; ++m) lines.push_back(s.messages[m]);
            if (s.spawn_set) sets.push_back(*s.spawn_set);
            if (s.player && s.player->walk && s.player->position[0] == 5899) walked = true;
            collect_flags(s, flags);
            ended = s.ended;
        }
        CHECK(ended && walked);
        CHECK((lines == std::vector<uint8_t>{94, 71}));
        CHECK((sets == std::vector<uint8_t>{11, 12}));
        CHECK((flags == std::vector<uint16_t>{0x17}));
    }
    // Scene 4: Roll's 0x607 answers come from the set-14 / set-15 Roll (simulated here).
    {
        St03Event8 ev = start_st03_event8(4); St03Event8Inputs in;
        std::vector<uint8_t> lines, sets; std::vector<uint16_t> flags, cleared; bool ended = false; int sounds = 0, wait = 0;
        for (int f = 0; f < 4000 && !ended; ++f) {
            in.player_ready = true;
            if ((ev.state == 11 || ev.state == 16) && ++wait > 30) in.flag_607 = true;
            const auto s = step_st03_event8(ev, p, in);
            CHECK(!s.unsupported_scene);
            for (uint8_t m = 0; m < s.message_count; ++m) lines.push_back(s.messages[m]);
            if (s.spawn_set) sets.push_back(*s.spawn_set);
            if (s.sound_at_player) ++sounds;
            collect_flags(s, flags);
            for (uint8_t i = 0; i < s.flag_clear_count; ++i) if (s.flag_clears[i] == 0x607) { cleared.push_back(0x607); in.flag_607 = false; wait = 0; }
            ended = s.ended;
        }
        CHECK(ended);
        CHECK((lines == std::vector<uint8_t>{95, 53, 54, 55, 57}));
        CHECK((sets == std::vector<uint8_t>{13, 14, 15, 16}));
        CHECK(cleared.size() == 2);
        CHECK(sounds == 36);   // 0x801164E4 up to the entry at 130 (the 0 entry never matches)
        CHECK(flags.size() >= 2 && flags[flags.size() - 2] == 6 && flags.back() == 11);
    }
    // ST04 Roll v1: 0xF on spawn, the effect and speed 448, then released at the gate.
    {
        St04RollV1 r; St04RollV1Inputs in; in.dist2_gate = 100000;
        auto t = step_st04_roll_v1(r, in); CHECK(t.flag_set == 15 && t.anim_request == 2 && t.effect_80063bc8 && t.walk == 448 && !t.released);
        in.turn_to_gate = -32; t = step_st04_roll_v1(r, in); CHECK(!t.flag_set && t.heading_add == -32 && t.walk == 448);
        in.dist2_gate = 1000; t = step_st04_roll_v1(r, in); CHECK(t.released);
    }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("source_st03_s9: ok\n");
    return 0;
}
