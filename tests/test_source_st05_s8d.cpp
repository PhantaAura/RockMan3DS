// S8d (source_st05_s8d.h): Tron behind the pole, the dog and event 5.
// Expected order from the oracle run from m3_24 (2026-12-07, STAGE_LOADING.md
// "S8d"): the dog's 0x640 sequence -> 0x641; event 5: the dog +8 = 5, 9, 6 and
// released; Tron +8 = 4, 2, 3 and released; then the end (0x47F).
#include "legends3ds/source_st05_s8d.h"
#include <cstdio>
#include <vector>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    // Area 0 state 1.
    {
        uint8_t st = 1; bool f641 = false;
        auto flag = [&](uint16_t f) { return f == 0x641 && f641; };
        CHECK(!st05_area0_state1_80106dc4(st, flag).start_event5 && st == 1);
        f641 = true;
        CHECK(st05_area0_state1_80106dc4(st, flag).start_event5 && st == 255);
    }
    // Tron's talk: line 1 (sets 0x640 through the text), then line 11 (the dog).
    {
        St05PoleTron t; St05PoleTronInputs in;
        (void)step_st05_pole_tron(t, in); CHECK(t.state_08 == 1);
        in.player_targets_me = true;
        auto x = step_st05_pole_tron(t, in); CHECK(x.event_busy && x.clear_player_target && x.player_hide);
        in.player_targets_me = false;
        x = step_st05_pole_tron(t, in); CHECK(x.message == 1);
        in.window_open = true; x = step_st05_pole_tron(t, in); CHECK(!x.message);
        in.window_open = false; (void)step_st05_pole_tron(t, in);
        x = step_st05_pole_tron(t, in); CHECK(x.message == 11);
        (void)step_st05_pole_tron(t, in);
        x = step_st05_pole_tron(t, in); CHECK(x.event_free && x.player_show && t.talk_09 == 0);
    }
    // The dog without 0x640: line 11.
    {
        St05Dog d; St05DogInputs in; in.rand = 1; in.rand2 = 1;
        (void)step_st05_dog(d, in);
        in.player_targets_me = true; auto x = step_st05_dog(d, in);
        CHECK(d.state_08 == 3 && x.player_toggle); in.player_targets_me = false;
        x = step_st05_dog(d, in); CHECK(x.event_busy);
        x = step_st05_dog(d, in); CHECK(x.message == 11);
        (void)step_st05_dog(d, in); x = step_st05_dog(d, in); CHECK(x.event_free && d.state_08 == 1);
    }
    // The dog with 0x640: lock, sound 11, the push, line 4, 170 frames + the growl, 0x641.
    {
        St05Dog d; St05DogInputs in; in.rand = 1; in.rand2 = 1; in.flag_640 = true;
        (void)step_st05_dog(d, in);
        in.player_targets_me = true; (void)step_st05_dog(d, in); in.player_targets_me = false;
        CHECK(d.state_08 == 4);
        auto x = step_st05_dog(d, in); CHECK(!x.player_lock);
        in.player_ready = true; x = step_st05_dog(d, in); CHECK(x.player_lock && x.music == 16);
        x = step_st05_dog(d, in); CHECK(x.sound_8001a008 == 11 && d.step_09 == 1);
        in.distance = 100; in.rsin = 4096; in.rcos = 0;
        x = step_st05_dog(d, in); CHECK(x.event_busy && d.close_348 && d.push[0] == -672 && d.push[1] == 0);
        x = step_st05_dog(d, in); CHECK(x.player_push && x.player_anim_448 == 13 && d.step_09 == 2);
        in.distance = 130; x = step_st05_dog(d, in); CHECK(d.step_09 == 3 && x.player_anim_448 == 130);
        std::vector<uint8_t> lines; bool f641 = false, freed = false;
        for (int i = 0; i < 400 && !freed; ++i) {
            in.window_open = d.step_09 == 4 && d.count_0f < 120;
            x = step_st05_dog(d, in);
            if (x.message) lines.push_back(*x.message);
            if (x.flag_set == 0x641) f641 = true;
            if (x.event_free) freed = true;
        }
        CHECK((lines == std::vector<uint8_t>{4}) && f641 && freed && d.state_08 == 1);
    }
    // Event 5 on the 0x641 timeline (0x8012E740's headers and callbacks).
    {
        St05Event5Profile p; p.loaded = true;
        p.ta.token = kSt05Event5TimelineA;
        p.ta.records = {{0x00D20000u, 0x80100B5Cu}, {0x003C0001u, 0x80100BDCu}, {0x00530004u, 0x8010127Cu},
                        {0x00AE0101u, 0x80100C9Cu}, {0x009E0201u, 0x80100D90u}, {0x00960301u, 0x80100E08u},
                        {0x00780401u, 0x8010105Cu}, {0x005A0501u, 0x801011A0u}, {0x00013C3Cu, 0x801016E8u}, {0x000000FFu, 0}};
        p.tb = p.ta;
        St03Event8 ev; ev.active = true; ev.event = 5;
        St05Event5Inputs in; in.flag_641 = true; in.tron_live = true;
        std::vector<uint8_t> dog, tron, lines; bool dog_rel = false, tron_rel = false, ended = false, end_rel_tron = true;
        for (int f = 0; f < 3000 && !ended; ++f) {
            in.player_ready = f > 2;
            const auto s = step_st05_event5_80101420(ev, p, in);
            if (s.dog_state) dog.push_back(*s.dog_state);
            if (s.tron_state) tron.push_back(*s.tron_state);
            for (uint8_t m = 0; m < s.base.message_count; ++m) lines.push_back(s.base.messages[m]);
            if (s.release_dog && !s.base.ended) dog_rel = true;
            if (s.release_tron && !s.base.ended) { tron_rel = true; in.tron_live = false; }
            if (s.base.ended) { ended = true; end_rel_tron = s.release_tron; CHECK(s.player_teleport_end && s.base.player_release); }
        }
        CHECK((dog == std::vector<uint8_t>{5, 9, 6}));
        CHECK((tron == std::vector<uint8_t>{4, 2, 3}));
        CHECK((lines == std::vector<uint8_t>{7, 8, 9, 5}));
        CHECK(dog_rel && tron_rel && ended && !end_rel_tron);
    }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("source_st05_s8d: ok\n");
    return 0;
}
