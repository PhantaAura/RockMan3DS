#include "legends3ds/source_st05_s9.h"

namespace l3 {
namespace {

uint32_t header(const St03Event8& ev) noexcept {
    return ev.timeline && ev.record < ev.timeline->records.size() ? ev.timeline->records[ev.record][0] : 0xFFu;
}
bool at_end(const St03Event8& ev) noexcept { return uint8_t(header(ev)) == 0xFFu; }
void next_record_8001f158(St03Event8& ev) noexcept {
    if (!ev.timeline || ev.record + 1 >= ev.timeline->records.size()) return;
    ++ev.record;
    const uint32_t h = ev.timeline->records[ev.record][0];
    const uint8_t b8 = uint8_t(h), b9 = uint8_t(h >> 8);
    if (ev.counters.e8 != b8) { ev.counters.c18 = 0; ev.counters.c1c = 0; }
    ev.counters.e8 = b8;
    if (ev.counters.e9 != b9) ev.counters.c1c = 0;
    ev.counters.c10 = 0;
    ev.counters.e9 = b9;
}

struct Ctx {
    St03Event8& ev; St05Event14Tasks& tasks; const St05Event14Inputs& in; const St05Event14Flags& f; St05Event14Step& out;
    bool open;
    bool get(uint16_t n) const { return f.get && f.get(n); }
    void set(uint16_t n) const { if (f.set) f.set(n, true); }
    void clear(uint16_t n) const { if (f.set) f.set(n, false); }
    void msg(uint8_t n) { if (out.message_count < out.messages.size()) out.messages[out.message_count++] = n; open = true; }
    St05Event14ObjectWrite& obj(size_t i) { return out.objects[i < out.objects.size() ? i : 0]; }
    void behaviour(size_t i, uint8_t b) { obj(i).state_09 = b; obj(i).sub_0a = 0; }
    void police(size_t i, uint16_t c, bool flag2) {   // +9 = 2, +0x0C = c, +0x0F bit 2
        behaviour(i, 2); obj(i).word_0c = c;
        if (flag2) obj(i).byte_0f_or = uint8_t(obj(i).byte_0f_or | 2u);
        else obj(i).byte_0f_and = uint8_t(obj(i).byte_0f_and & ~2u);
    }
    void install(size_t slot, uint8_t fn) { auto& t = tasks.slot[slot]; t.active = true; t.state = 0; t.count = 0; t.fn = fn; }
    void stop(size_t slot) { tasks.slot[slot].active = false; }
    void target(std::array<int16_t,3> p, uint16_t heading, bool walk) {
        St03PlayerTarget t; t.position = p; t.heading = heading; t.walk = walk; out.player = t;
    }
    bool talk_anim() {   // the shared "talking" check of tasks 4: +0x448 = 50 while the speaker bit is up
        if (in.window_talking) out.player_anim_448 = 50;
        return !open;
    }
};

// Task 4 (0x80104774, states 0x8010016C): the player.
void task4(Ctx& c, St05Event14Task& t) {
    switch (t.state) {
    case 0: ++t.state; [[fallthrough]];
    case 1: c.target({{5634, -1, -1599}}, 2048, true); ++t.state; break;   // 0x16020000, 0xF9C10000
    case 2: if (!c.get(0x60A)) break; c.clear(0x60A); c.out.player_anim_448 = 12; t.count = 12; ++t.state; break;
    case 3:
        if (--t.count == 0) { c.msg(8); c.out.player_anim_448 = 48; ++t.state; }
        c.out.player_move_8002ff34 = 80;
        break;
    case 4:
        if (!c.talk_anim() || !c.in.player_anim_ended) break;
        next_record_8001f158(c.ev); ++t.state;
        break;
    case 5: c.target({{5634, -1, -1439}}, 1744, false); c.set(0x60B); c.set(0x60D); ++t.state; break;   // 0xFA610000
    case 6: if (!c.get(0x60A)) break; c.clear(0x60A); c.msg(11); ++t.state; break;
    case 7: if (!c.talk_anim()) break; c.set(0x60C); ++t.state; break;
    case 8: if (!c.get(0x60A)) break; c.clear(0x60A); c.msg(13); ++t.state; break;
    case 9: if (!c.talk_anim()) break; c.set(0x60B); ++t.state; break;
    case 10: if (!c.get(0x60A)) break; c.clear(0x60A); c.msg(23); ++t.state; break;
    case 11: if (!c.talk_anim()) break; c.set(0x60B); ++t.state; break;
    case 12: if (!c.get(0x60A)) break; c.out.player_anim_448 = 13; t.count = 12; c.clear(0x60A); ++t.state; break;
    case 13:
        if (--t.count != 0) { c.out.player_heading_add = -48; break; }
        c.set(0x60B); c.out.player_anim_448 = 1; t.count = 108; ++t.state; c.set(0x60C); c.set(0x60D);
        [[fallthrough]];
    case 14:
        if (--t.count != 0) { c.out.player_move_8002ff34 = 512; break; }
        t.count = 90; ++t.state;
        [[fallthrough]];
    case 15:
        if (--t.count != 0) { c.out.player_heading_add = int16_t(c.out.player_heading_add.value_or(0) + 10); c.out.player_move_8002ff34 = 512; }
        else ++t.state;
        break;
    default: break;
    }
}
// Task 5 (0x80104BD0, states 0x801001B4): Roll (slot 0).
void task5(Ctx& c, St05Event14Task& t) {
    switch (t.state) {
    case 0: if (!c.get(0x60B)) return; c.behaviour(0, 1); c.clear(0x60B); c.msg(6); break;
    case 1: if (c.open) return; c.behaviour(0, 0); next_record_8001f158(c.ev); c.set(0x60C); c.set(0x60D); break;
    case 2: if (!c.get(0x60B)) return; c.clear(0x60B); c.obj(0).heading_56 = 3592; break;
    case 3: if (!c.get(0x60B)) return; c.behaviour(0, 4); c.clear(0x60B); c.msg(22); break;
    case 4: if (c.open) return; c.behaviour(0, 0); c.set(0x60A); break;
    case 5: if (!c.get(0x60B)) return; c.behaviour(0, 2); c.clear(0x60B); c.clear(0x619); c.clear(0x61F); c.msg(24); break;
    case 6: if (c.open || !c.get(0x61F)) return; c.msg(25); c.behaviour(0, 3); c.clear(0x61F); break;
    case 7: if (c.open) return; c.set(0x60A); c.set(0x60C); break;
    case 8: if (!c.get(0x60B)) return; c.behaviour(0, 5); break;
    default: return;
    }
    ++t.state;
}
// Task 6 (0x80104E08, states 0x801001DC): the patrolman in slot 1.
void task6(Ctx& c, St05Event14Task& t) {
    switch (t.state) {
    case 0: break;
    case 1: if (!c.get(0x60C)) return; c.behaviour(1, 1); c.clear(0x60C); c.msg(7); break;
    case 2: if (c.open) return; c.behaviour(1, 0); c.set(0x60B); break;
    case 3: if (!c.get(0x60C)) return; c.police(1, 32, false); c.clear(0x60C); break;
    case 4: if (!c.get(0x60C)) return; c.police(1, 2048, true); c.clear(0x60C); c.msg(12); break;
    case 5: if (c.open) return; c.behaviour(1, 0); c.set(0x60A); break;
    case 6: if (!c.get(0x60C)) return; c.police(1, 32, true); c.clear(0x60C); c.msg(14); break;
    case 7: if (c.open) return; c.police(1, 32, false); c.set(0x61D); break;
    default: return;
    }
    ++t.state;
}
// Task 7 (0x80104FFC, states 0x80100204): the patrolman in slot 2.
void task7(Ctx& c, St05Event14Task& t) {
    switch (t.state) {
    case 0: if (!c.get(0x60D)) return; c.police(2, 32, true); c.clear(0x60D); c.clear(0x619); break;
    case 1: c.msg(9); break;
    case 2: if (c.open) return; c.behaviour(2, 0); c.set(0x60A); break;
    case 3: if (!c.get(0x60D)) return; c.police(2, 2048, true); c.clear(0x60D); c.msg(10); break;
    case 4: if (c.open) return; c.behaviour(2, 0); c.set(0x60A); break;
    case 5: if (!c.get(0x60D)) return; c.police(2, 32, false); c.clear(0x60C); break;   // 0x80105144: a0 = 0x60C (sic)
    case 6: if (c.open || !c.get(0x61D)) return; c.police(2, 32, true); c.clear(0x61D); c.msg(15); break;
    case 7: if (c.open) return; c.behaviour(2, 0); c.set(0x60F); return;   // stays; the scene stops it
    default: return;
    }
    ++t.state;
}
// Task 8 (0x80103E68, states 0x801000EC): the player before the Servbots.
void task8(Ctx& c, St05Event14Task& t) {
    switch (t.state) {
    case 0:
        c.target({{1016, -1, 6122}}, 2048, false); c.out.player_anim_448 = 1;   // 0x03F80000, 0x17EA0000
        t.count = 160; ++t.state;
        break;
    case 1: if (--t.count != 0) break; t.count = 160; ++t.state; break;
    case 2:
        if (int16_t(--t.count) != 124) { c.out.player_move_8002ff34 = 512; break; }
        ++t.state; c.out.player_anim_448 = 48;
        [[fallthrough]];
    case 3:
        if (int16_t(--t.count) != 100) break;
        ++t.state; c.out.player_anim_448 = 12;
        [[fallthrough]];
    case 4:
        if (int16_t(--t.count) != 30) { c.out.player_move_8002ff34 = 80; break; }
        ++t.state; c.out.player_anim_448 = 48; c.install(1, 9);
        break;
    default: break;
    }
}
// Tasks 9..11 (0x80104000 / 0x80104250 / 0x801044F4): Servbot k (slot k) and
// its tank (slots 5 / 3 / 4): the tank's +0x0F |= 8, then |= 16; the Servbot
// +0x0A = 1 on the tank (pose copied, y - 396, facing the player), its line,
// and +0x0A = 4 at the end.
void servbot_pop(Ctx& c, size_t servbot, size_t tank) {
    c.obj(servbot).sub_0a = 1; c.obj(servbot).copy_pose_from = uint8_t(tank);
}
void task9(Ctx& c, St05Event14Task& t, size_t slot) {
    switch (t.state) {
    case 0: c.obj(5).byte_0f_or |= 8; t.count = 35; break;
    case 1: if (--t.count != 0) return; next_record_8001f158(c.ev); c.install(2, 10); break;
    case 2: if (!c.get(0x607)) return; c.clear(0x607); c.obj(5).byte_0f_or |= 16; t.count = 16; break;
    case 3: if (--t.count != 0) return; servbot_pop(c, 0, 5); t.count = 16; break;
    case 4: if (--t.count != 0) return; c.msg(0); break;
    case 5: if (c.open) return; next_record_8001f158(c.ev); c.set(0x608); break;
    case 6: if (!c.get(0x607)) return; c.obj(0).sub_0a = 4; c.obj(5).byte_0f_or |= 16; c.stop(slot); return;
    default: return;
    }
    ++t.state;
}
void task10(Ctx& c, St05Event14Task& t, size_t slot) {
    switch (t.state) {
    case 0: t.count = 15; break;
    case 1: if (--t.count != 0) return; c.obj(3).byte_0f_or |= 8; t.count = 20; break;
    case 2: if (--t.count != 0) return; next_record_8001f158(c.ev); c.install(3, 11); break;
    case 3: if (!c.get(0x608)) return; c.clear(0x608); c.obj(3).byte_0f_or |= 16; t.count = 16; break;
    case 4: if (--t.count != 0) return; servbot_pop(c, 1, 3); t.count = 16; break;
    case 5: if (--t.count != 0) return; c.msg(1); break;
    case 6: if (c.open) return; next_record_8001f158(c.ev); c.set(0x609); break;
    case 7: if (!c.get(0x608)) return; t.count = 10; break;
    case 8: if (--t.count != 0) return; c.obj(1).sub_0a = 4; c.obj(3).byte_0f_or |= 16; c.stop(slot); return;
    default: return;
    }
    ++t.state;
}
void task11(Ctx& c, St05Event14Task& t, size_t slot) {
    switch (t.state) {
    case 0: c.obj(4).byte_0f_or |= 8; break;
    case 1: if (!c.get(0x609)) return; c.clear(0x609); c.obj(4).byte_0f_or |= 16; t.count = 16; break;
    case 2: if (--t.count != 0) return; servbot_pop(c, 2, 4); t.count = 16; break;
    case 3: if (--t.count != 0) return; c.msg(2); break;
    case 4: if (c.open) return; next_record_8001f158(c.ev); c.msg(3); break;
    case 5: if (c.open) return; c.set(0x607); c.set(0x608); c.set(0x609); break;
    case 6: if (!c.get(0x609)) return; t.count = 15; break;
    case 7: if (--t.count != 0) return; c.obj(2).sub_0a = 4; c.obj(4).byte_0f_or |= 16; c.stop(slot); c.set(0x60F); return;
    default: return;
    }
    ++t.state;
}

void scene1(Ctx& c, const St05Event14Profile& p) {
    auto& ev = c.ev;
    switch (ev.state) {
    case 0:   // 0x80103B54
        if (!c.in.player_ready) break;
        ev.counters.e8 = ev.counters.e9 = 0; ev.counters.c10 = ev.counters.c18 = ev.counters.c1c = 0;   // 0x8001F1DC
        c.out.camera_reset_8001e6c0 = true;
        ev.camera_program = &p.camera; ev.camera = {}; ev.timeline = &p.timeline; ev.record = 0;
        c.out.spawn_set = 3;
        c.tasks = {};                                  // 0x80106098
        c.install(0, 4); c.install(1, 5); c.install(2, 6); c.install(3, 7);
        ++ev.state;
        break;
    case 1:   // 0x80103BE0
        if (!c.in.subphase_2) break;
        ++ev.state; c.set(0x60C);
        break;
    case 2:   // 0x80103C08
        if (!c.get(0x60F)) break;
        c.out.sound_8001a008 = 3;
        for (size_t s = 0; s < 4; ++s) c.stop(s);
        c.install(0, 8); c.clear(0x60F); c.out.release_set = true; c.out.spawn_set = 4;
        ++ev.state; next_record_8001f158(ev);
        break;
    case 3:   // 0x80103C84: the record with byte 1 == 9
        if (uint8_t(header(ev) >> 8) != 9) break;
        c.set(0x607); ++ev.state;
        break;
    case 4:   // 0x80103CAC
        if (!c.get(0x60F)) break;
        c.clear(0x60F); ev.countdown = 30; ++ev.state;
        break;
    case 5:   // 0x80103CD4
        if (--ev.countdown != 0) break;
        ++ev.state; c.out.flag_8009395c = true;
        c.out.release_slots = uint16_t((1u << 3) | (1u << 4) | (1u << 5)); c.out.release_set = true;
        c.target({{1016, -1, 7587}}, 2048, false); c.out.player_anim_448 = 0;   // 0x03F80000, 0x1DA30000
        c.tasks = {};
        break;
    case 6: c.out.spawn_set = 5; ++ev.state; break;   // 0x80103D68
    case 7:   // 0x80103D84
        c.msg(4); ev.active = false; c.out.ended = true; c.out.player_release = true; c.set(9);
        break;
    default: break;
    }
    if (ev.active && ev.state >= 1 && ev.state < 5 && !at_end(ev) && ev.timeline->records[ev.record][1] == kSt05Event14RecordCallback) {
        if (ev.camera_program) step_source_camera_program_8001ec0c(ev.camera, *ev.camera_program, ev.counters);
        step_source_timeline_8001f070(ev.counters, ev.record, *ev.timeline);
    }
    if (ev.active && ev.state >= 2 && ev.state <= 4 && c.in.start_pressed) {   // 0x80103DE8: the skip
        c.clear(0x60F); c.out.skipped = true; ev.state = 5; ev.countdown = 1;
    }
}

void scene2(Ctx& c) {
    auto& ev = c.ev;
    switch (ev.state) {
    case 0:   // 0x80103928
        if (!c.in.player_ready) break;
        ev.counters.e8 = ev.counters.e9 = 0; ev.counters.c10 = ev.counters.c18 = ev.counters.c1c = 0;
        ++ev.state;
        [[fallthrough]];
    case 1:   // 0x80103950
        c.out.player_hold_pose = true; c.out.player_anim_448 = 53; c.clear(0x60A);
        ev.countdown = 45; ++ev.state; c.out.call_8005d7c0 = true; c.msg(40);
        break;
    case 2: if (c.in.window_bit31) break; ++ev.state; break;   // 0x80103A08
    case 3:   // 0x80103A24
        c.out.player_release = true; ev.active = false; c.out.ended = true; c.set(0x620); c.set(0x52D);
        break;
    default: break;
    }
}

} // namespace

bool bind_st05_event14(const SourceScenePackage& package, St05Event14Profile& out) {
    out = {};
    if (!package.loaded || package.event != 14 || package.stage != 5) return false;
    const auto* t = package.timeline(kSt05Event14Timeline);
    const auto* c = package.camera(kSt05Event14Camera);
    if (!t || !c || t->records.empty()) return false;
    out.timeline = *t; out.camera = *c; out.loaded = true;
    return true;
}

St05Event14Step step_st05_event14(St03Event8& ev, St05Event14Tasks& tasks, const St05Event14Profile& p,
                                  const St05Event14Inputs& in, const St05Event14Flags& flags) {
    St05Event14Step out;
    if (!ev.active) return out;
    ++ev.ticks;
    if ((ev.scene != 1 && ev.scene != 2) || !p.loaded) { out.scene_unported = true; return out; }
    Ctx c{ev, tasks, in, flags, out, in.window_open};
    if (ev.scene == 1) scene1(c, p); else scene2(c);
    for (size_t s = 0; s < tasks.slot.size(); ++s) {   // 0x80103A90: tasks after the scene, in slot order
        auto& t = tasks.slot[s];
        if (!t.active) continue;
        switch (t.fn) {
        case 4: task4(c, t); break;
        case 5: task5(c, t); break;
        case 6: task6(c, t); break;
        case 7: task7(c, t); break;
        case 8: task8(c, t); break;
        case 9: task9(c, t, s); break;
        case 10: task10(c, t, s); break;
        case 11: task11(c, t, s); break;
        default: break;
        }
    }
    return out;
}

St05RollV3Tick step_st05_roll_v3(St05RollV3& r, const St05RollV3Inputs& in) noexcept {
    St05RollV3Tick out;
    if (r.state_08 == 0) {   // 0x8010FE4C
        r.state_08 = 1; r.behaviour_09 = 0; r.sub_0a = 0; r.head_352 = 0;
        r.anim_ac = 2; out.anim_request = 2; r.anim_ad = 2;
    }
    if (r.state_08 == 2) { out.released = true; return out; }   // 0x801100BC
    if (r.state_08 != 1) return out;
    r.anim_ad = r.anim_ac;
    switch (r.behaviour_09) {   // 0x8013132C
    case 0: if (r.sub_0a == 0) { r.sub_0a = 1; r.anim_ac = 0; } break;
    case 1:
        if (r.sub_0a == 0) { r.sub_0a = 1; r.anim_ac = 19; }
        else if (r.sub_0a == 1 && in.anim_ended) { r.behaviour_09 = 4; r.sub_0a = 0; }
        break;
    case 2:
        if (r.sub_0a == 0) { r.sub_0a = 1; r.anim_ac = 17; }
        else if (r.sub_0a == 1 && in.anim_ended) { r.sub_0a = 2; r.anim_ac = 0; out.flag_set = 0x61F; }
        break;
    case 3:
        if (r.sub_0a == 0) { r.sub_0a = 1; r.anim_ac = 18; }
        else if (r.sub_0a == 1 && in.anim_ended) { r.sub_0a = 2; r.anim_ac = 0; }
        break;
    case 4:
        if (r.sub_0a == 0) { r.sub_0a = 1; r.anim_ac = 0; }
        if (r.sub_0a == 1) { if (in.window_talking) { r.anim_ac = 8; r.sub_0a = 2; } }
        else if (r.sub_0a == 2 && in.anim_ended) { r.sub_0a = 1; r.anim_ac = 0; }
        break;
    case 5:   // 0x80110214 (table 0x801003E4)
        switch (r.sub_0a) {
        case 0: r.anim_ac = 1; r.step_64 = 32; r.sub_0a = 1; r.count_34c = 40; [[fallthrough]];
        case 1: out.heading_add = in.turn_to_player; if (--r.count_34c == 0) ++r.sub_0a; break;
        case 2: r.anim_ac = 0; ++r.sub_0a; r.count_34c = 20; break;
        case 3: r.head_352 = int16_t((r.head_352 + in.head_turn_to_player) & 0xFFF); if (--r.count_34c == 0) ++r.sub_0a; break;
        default: break;
        }
        break;
    default: break;
    }
    if (r.anim_ad != r.anim_ac) out.anim_request = r.anim_ac;
    else if (!out.anim_request) out.anim_advance = true;
    return out;
}

} // namespace l3
