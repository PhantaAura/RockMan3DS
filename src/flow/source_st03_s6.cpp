#include "legends3ds/source_st03_s6.h"
#include "legends3ds/class20_03_behavior.h"
#include "legends3ds/source_angle.h"

namespace l3 {
namespace {

// 0x80031BEC(from, to, heading, step): heading 0x80031198 then the clamp
// 0x80031D5C (class20_03_turn_step). nullopt when the angle table is missing.
std::optional<int16_t> turn_to(const std::array<int16_t,3>& from, const std::array<int16_t,3>& to, uint16_t heading,
                               int16_t step, const SourceAngleSteps* steps) noexcept {
    const auto h = source_heading_80031198(from[0], from[2], to[0], to[2], steps);
    if (!h) return std::nullopt;
    return class20_03_turn_step(uint16_t(*h), heading, step);
}

uint32_t header(const St03Event8& ev) noexcept {
    return ev.timeline && ev.record < ev.timeline->records.size() ? ev.timeline->records[ev.record][0] : 0xFFu;
}

void message(St03Event8Step& out, uint8_t block) noexcept {
    if (out.message_count < out.messages.size()) out.messages[out.message_count++] = block;
}

St03ObjectRecord record_from(const std::array<uint8_t,20>& r) noexcept {
    St03ObjectRecord o;
    o.slot = r[0]; o.object_class = r[1]; o.subtype = r[2]; o.family = r[3]; o.byte_04 = r[4];
    o.word_08 = {r[8], r[9], r[10], r[11]};
    const auto s16 = [&](size_t i) { return int16_t(uint16_t(r[i] | (r[i + 1] << 8))); };
    o.position = {s16(12), s16(14), s16(16)};
    o.heading = uint16_t(r[18] | (r[19] << 8));
    return o;
}

} // namespace

void st03_event_next_record_8001f158(St03Event8& ev) noexcept {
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

St03S6Actor make_st03_s6_actor(St03S6Kind kind) noexcept {
    St03S6Actor a; a.kind = kind;
    a.turn_64 = kind == St03S6Kind::OfficerCard ? 64 : 128;
    return a;
}

St03S6ActorTick step_st03_s6_actor(St03S6Actor& a, const St03S6ActorInputs& in) noexcept {
    St03S6ActorTick out;
    auto turn = [&](const std::array<int16_t,3>& to, int16_t step) -> std::optional<int16_t> {
        const auto d = turn_to(in.self, to, in.heading, step, in.angle_steps);
        if (!d) { out.angle_missing = true; return std::nullopt; }
        out.heading_add = *d;
        return d;
    };
    auto request = [&](uint8_t n) { out.anim_request = n; };
    if (a.kind == St03S6Kind::RollCar) {                 // 0x8010AFC0, table 0x8010029C
        switch (a.state_08) {
        case 0: out.init = true; request(0); ++a.state_08; break;   // 0x8010B2CC
        case 1:
            if (!in.player_targets_me) break;
            out.clear_player_target = true; out.area_state = 4; a.sub_0a = 5; ++a.state_08;
            break;
        case 2:
            if (a.sub_0a != 0) { --a.sub_0a; break; }
            if (const auto d = turn(in.player, int16_t(a.turn_64)); d && *d == 0) ++a.state_08;
            break;
        case 3: out.message = 13; request(8); ++a.state_08; break;
        case 4: if (!in.window_open) { out.next_record = true; ++a.state_08; } break;
        case 5: out.message = 14; ++a.state_08; break;
        case 6: if (!in.window_open) ++a.state_08; break;
        case 7: out.message = 15; request(8); ++a.state_08; break;
        case 8: if (!in.window_open) ++a.state_08; break;
        case 9: out.message = 16; ++a.state_08; break;
        case 10: if (!in.window_open) { out.next_record = true; ++a.state_08; } break;
        case 11: out.message = 17; request(8); ++a.state_08; break;
        case 12: if (!in.window_open) { out.next_record = true; ++a.state_08; } break;
        case 13:
            if (const auto d = turn(kSt03CarPoint, int16_t(a.turn_64)); d && *d == 0) { request(1); ++a.state_08; }
            break;
        case 14:
            if (in.flag_1a) break;
            out.walk = 80;
            if (in.anim_a6 != 0) out.sound = 273;
            break;
        default: break;
        }
        if (in.flag_1a) out.released = true;             // 0x80031824
        return out;
    }
    if (a.kind == St03S6Kind::RollCard) {                // 0x8010B444, table 0x801002D8
        switch (a.state_08) {
        case 0: out.init = true; request(0); ++a.state_08; (void)turn(in.slot0, 2048); break;   // 0x8010B63C
        case 1: if (in.event_e9 == 3) { request(8); out.message = 181; ++a.state_08; } break;
        case 2: if (!in.window_open) { out.next_record = true; ++a.state_08; } break;
        case 3: if (in.event_e9 == 5) { (void)turn(in.player, 2048); ++a.state_08; } break;
        case 4: request(8); out.message = 183; ++a.state_08; break;
        case 5: if (!in.window_open) { out.next_record = true; ++a.state_08; } break;
        case 6: if (in.event_e9 == 7) { request(8); out.message = 185; ++a.state_08; } break;
        case 7: if (!in.window_open) { out.next_record = true; ++a.state_08; } break;
        case 8: if (!in.event_active) out.become_generic = 92; break;   // +4 = 0, +0x0C = 92
        default: break;
        }
        return out;
    }
    // Officer v5, 0x8010CD68, table 0x80100338.
    auto walk = [&] { out.walk = 80; if (in.anim_a4 == 7 || in.anim_a4 == 23) out.sound = 268; };   // 0x8010D0B4
    switch (a.state_08) {
    case 0: out.init = true; request(1); a.sub_0a = 70; ++a.state_08; break;   // 0x8010D020 (request 0) then 1
    case 1:
        walk();
        if (--a.sub_0a == 0) { request(8); out.message = 177; ++a.state_08; }
        break;
    case 2: if (!in.window_open) { request(8); out.message = 178; ++a.state_08; } break;
    case 3: if (!in.window_open) { out.next_record = true; ++a.state_08; } break;
    case 4: if (in.event_e9 == 2) { request(8); out.message = 180; ++a.state_08; } break;
    case 5: if (!in.window_open) { out.next_record = true; ++a.state_08; } break;
    case 6: if (in.event_e9 == 4) { request(8); out.message = 182; ++a.state_08; } break;
    case 7: if (!in.window_open) { request(1); a.sub_0a = 60; ++a.state_08; } break;
    case 8: {
        // 0x80031D5C(2100, +0x56, +0x64), then the walk of state 9 in the same tick.
        const int16_t d = class20_03_turn_step(2100, in.heading, int16_t(a.turn_64));
        out.heading_add = d;
        if (d == 0) ++a.state_08;
    }
        [[fallthrough]];
    case 9:
        walk();
        if (--a.sub_0a == 0) { out.next_record = true; a.state_08 = 10; }
        break;
    case 10: out.released = true; break;
    default: break;
    }
    return out;
}

bool bind_st03_s6_event(const SourceScenePackage& package, St03S6Profile& out) {
    if (!package.loaded || package.stage != 3) return false;
    if (package.event == 0x60) {
        const auto* t = package.timeline(kSt03Event60Timeline);
        const auto* c = package.camera(kSt03Event60Camera);
        if (!t || !c || t->records.empty()) return false;
        out.t60 = *t; out.c60 = *c; out.loaded60 = true;
        if (const auto* d = package.data_at(kSt03RollCarRecord); d && d->bytes.size() >= 20) {
            std::array<uint8_t,20> r{}; for (size_t i = 0; i < 20; ++i) r[i] = d->bytes[i];
            out.roll_car = record_from(r);
        }
        return true;
    }
    if (package.event == 0x61) {
        const auto* t = package.timeline(kSt03Event61Timeline);
        const auto* c = package.camera(kSt03Event61Camera);
        if (!t || !c || t->records.empty()) return false;
        size_t n = 0;
        for (const auto& s : package.spawns)
            if (s.token == kSt03Event61Spawns || s.token == kSt03Event61Spawns + 20) out.spawns61[s.token == kSt03Event61Spawns ? 0 : 1] = record_from(s.bytes), ++n;
        if (n != 2) return false;
        out.t61 = *t; out.c61 = *c; out.loaded61 = true;
        return true;
    }
    return false;
}

St03Event8 start_st03_s6_event(uint8_t event) noexcept {
    St03Event8 ev; ev.active = true; ev.event = event; ev.scene = 0; ev.state = 0;
    return ev;
}

namespace {
void begin(St03Event8& ev, St03S6EventStep& out, const SourceSceneTimeline& t, const SourceSceneCameraProgram& c) noexcept {
    out.base.camera_reset_8001e6c0 = true;             // 0x8001E6C0(0, 0, 0)
    ev.camera_program = &c; ev.camera = {};             // 0x800BC7F0
    ev.timeline = &t; ev.record = 0;                    // event +0xA4
    out.player_state_30 = true;                         // 0x800B51B8 = 3, B9 = 0, BC = 0
    ev.byte_07 = 0; ev.countdown = 0;                   // the script's +0x0D / +0x0E (player bytes)
}
void target(St03S6EventStep& out, const std::array<int16_t,3>& p, uint16_t heading) noexcept {
    St03PlayerTarget t; t.position = p; t.heading = heading; out.base.player = t; out.player_target_only = true;
}
// The script bytes: +0x0D in byte_07, +0x0E in countdown.
uint8_t& script_d(St03Event8& ev) noexcept { return ev.byte_07; }

void script60_801048e0(St03Event8& ev, const St03S6EventInputs& in, St03S6EventStep& out) noexcept {
    auto& d = script_d(ev);
    switch (d) {   // table 0x80100110
    case 0:
        target(out, {{5963, -1, 19872}}, 1316); ++d;
        [[fallthrough]];
    case 1:
        out.base.player_anim_448 = 48; out.clear_player_talk = true; ++d;
        break;
    case 2: if (ev.counters.e9 == 3) ++d; break;
    case 3: {
        const auto h = source_heading_80031198(in.player[0], in.player[2], kSt03CarPoint[0], kSt03CarPoint[2], in.angle_steps);
        if (!h) break;   // no angle table: the turn waits
        const int16_t delta = class20_03_turn_step(uint16_t(*h), in.player_heading, 64);
        out.base.player_heading_add = delta;
        if (delta == 0) { out.base.player_anim_448 = 12; ev.countdown = 10; ++d; }
        break;
    }
    case 4: if (--ev.countdown == 0) ++d; break;
    case 5: out.player_forward = 80; break;               // 0x8002FF34(player, 80, 0, 0)
    default: break;
    }
}

void script61_80104d04(St03Event8& ev, const St03S6EventInputs& in, St03S6EventStep& out) noexcept {
    auto& d = script_d(ev);
    auto turn_player = [&](const std::array<int16_t,3>& to) {
        const auto h = source_heading_80031198(in.player[0], in.player[2], to[0], to[2], in.angle_steps);
        if (h) out.base.player_heading_add = class20_03_turn_step(uint16_t(*h), in.player_heading, 2048);
    };
    switch (d) {   // table 0x80100158
    case 0:
        target(out, {{5879, -1, 20122}}, 3100); out.base.player_anim_448 = 48; out.clear_player_talk = true; ++d;
        break;
    case 1:
        turn_player(in.slot1); ++d;
        [[fallthrough]];
    case 2: if (ev.counters.e9 == 1) { message(out.base, 179); ++d; } break;
    case 3: case 6:
        if (!in.window_open) { ++d; st03_event_next_record_8001f158(ev); }
        break;
    case 4: if (ev.counters.e9 == 5) { turn_player(in.slot0); ++d; } break;
    case 5: if (ev.counters.e9 == 6) { message(out.base, 184); ++d; } break;
    default: break;
    }
}

template <class Script>
St03S6EventStep run_event(St03Event8& ev, const SourceSceneTimeline& t, const SourceSceneCameraProgram& c,
                          const St03S6EventInputs& in, bool spawn, Script script) noexcept {
    St03S6EventStep out;
    if (!ev.active) return out;
    ++ev.ticks;
    switch (ev.state) {
    case 0:
        if (!in.player_ready) break;
        begin(ev, out, t, c);
        out.spawn61 = spawn;
        if (spawn) step_source_camera_program_8001ec0c(ev.camera, c, ev.counters);   // 0x80104FF4 state 0
        ++ev.state;
        break;
    case 1:
    case 2:
        if (ev.state == 1) {
            if (uint8_t(header(ev)) == 0xFFu) ++ev.state;
            if (in.start_pressed) ev.state = 10;
        }
        // The record callback is empty (0x801048D8 / 0x80104CFC); the script, camera and timeline.
        script(ev, in, out);
        if (ev.camera_program) step_source_camera_program_8001ec0c(ev.camera, *ev.camera_program, ev.counters);
        if (ev.timeline) step_source_timeline_8001f070(ev.counters, ev.record, *ev.timeline);
        if (ev.state == 2) ev.state = 11;
        break;
    default: break;
    }
    return out;
}
} // namespace

St03S6EventStep step_st03_event60_80104b80(St03Event8& ev, const St03S6Profile& p, const St03S6EventInputs& in) noexcept {
    if (!p.loaded60) { St03S6EventStep s; s.base.unsupported_scene = true; return s; }
    if (ev.state == 10) {                                 // the skip
        St03S6EventStep out;
        out.base.skipped = true;                          // 0x80053AA4(0), 0x8001D494(0,1,0), 0x8003697C, 0x80039820
        out.flag_800a395c = true; out.skip60_slot0 = true; ev.state = 11;
        return out;
    }
    if (ev.state == 11) {
        St03S6EventStep out;
        out.base.player_release = true; out.workshop = true;   // 0x80042314, 0x800C1B91 = 1
        ev.active = false; out.base.ended = true; out.base.flag_set = 0x45;
        return out;
    }
    return run_event(ev, p.t60, p.c60, in, false, script60_801048e0);
}

St03S6EventStep step_st03_event61_80104ff4(St03Event8& ev, const St03S6Profile& p, const St03S6EventInputs& in) noexcept {
    if (!p.loaded61) { St03S6EventStep s; s.base.unsupported_scene = true; return s; }
    if (ev.state == 10) {
        St03S6EventStep out;
        out.base.skipped = true; out.flag_800a395c = true;
        out.release_slot1 = true; out.base.flag_set = 0x52A; out.slot0_state08 = 8;
        ev.state = 11;
        return out;
    }
    if (ev.state == 11) {
        St03S6EventStep out;
        out.base.player_release = true; out.flag_800a395c = true;   // 0x80042314, 0x8003A264
        ev.active = false; out.base.ended = true;
        return out;
    }
    return run_event(ev, p.t61, p.c61, in, true, script61_80104d04);
}

St03Workshop start_st03_workshop() noexcept { St03Workshop w; w.active = true; return w; }

St03WorkshopStep step_st03_workshop_801d816c(St03Workshop& w, const St03WorkshopInputs& in) noexcept {
    St03WorkshopStep out;
    if (!w.active) return out;
    switch (w.state) {   // table 0x801DC174
    case 0:                                               // 0x801D81B0: set-up, then the load wait
        if (w.sub == 0) ++w.sub;
        else { w.sub = 0; ++w.state; }                   // (0x8001A008(43, 1, 0); presentation)
        break;
    case 1:                                               // 0x801D82DC
        if (w.sub != 0) { out.unported_menu = true; break; }
        if (in.flag_24) { w.state = 5; w.sub = 0; out.flag_clear = 0x24; }
        else { out.open_block = 0; ++w.sub; out.unported_menu = true; }
        break;
    case 5:                                               // 0x801DBD78
        if (w.sub == 0) { out.open_block = 30; ++w.sub; }
        else if (w.sub == 1) { if (!in.window_open) ++w.sub; }
        else if (w.sub == 2) ++w.sub;
        else { out.equip_weapon11 = true; w.state = 2; w.sub = 0; }   // sw 2 -> state 2, sub 0
        break;
    case 2:                                               // 0x801D8390
        if (w.sub == 0) { out.open_block = 28; ++w.sub; }
        else if (w.sub == 1) { if (!in.window_open) ++w.sub; }
        else if (w.sub == 2) { w.done = true; }
        break;
    default: out.unported_menu = true; break;
    }
    if (w.done) { w.active = false; out.finished = true; }
    return out;
}

} // namespace l3
