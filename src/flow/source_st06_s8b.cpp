#include "legends3ds/source_st06_s8b.h"
#include "legends3ds/class20_03_behavior.h"
#include "legends3ds/source_angle.h"
#include "legends3ds/source_st03_s6.h"

namespace l3 {
namespace {
// 0x8012539C: the guard's walk points {x, y, z, turn step} by +0x0D; 0x801253B4: squared radii.
constexpr std::array<std::array<int16_t,4>,2> kGuardPoints{{{{507, -769, 2671, 32}}, {{600, -769, 2100, 32}}}};
constexpr std::array<uint32_t,2> kGuardRadii{{2048u, 32768u}};
constexpr std::array<int16_t,3> kGuardHeadTarget{{100, -769, 2021}};   // 0x801253AC
std::optional<int16_t> turn_to(const std::array<int16_t,3>& from, int16_t tx, int16_t tz, uint16_t h, int16_t step,
                               const std::array<int32_t,12>* steps) noexcept {
    const auto a = source_heading_80031198(from[0], from[2], tx, tz, steps);
    if (!a) return std::nullopt;
    return class20_03_turn_step(uint16_t(*a), h, step);
}
void msg(St03Event8Step& o, uint8_t b) noexcept { if (o.message_count < o.messages.size()) o.messages[o.message_count++] = b; }
void clr(St06EventStep& o, uint16_t n) noexcept { if (o.flag_clear_count < o.flags_clear.size()) o.flags_clear[o.flag_clear_count++] = n; }
bool f(const std::array<bool,0x20>& a, uint16_t n) noexcept { return n >= 0x600 && n < 0x620 && a[n - 0x600]; }
void cset(St06ControllerTick& t, uint16_t n) noexcept { if (t.flag_set_count < t.flags_set.size()) t.flags_set[t.flag_set_count++] = n; }
void cclr(St06ControllerTick& t, uint16_t n) noexcept { if (t.flag_clear_count < t.flags_clear.size()) t.flags_clear[t.flag_clear_count++] = n; }
} // namespace

St06GuardTick step_st06_guard(St06Guard& g, const St06GuardInputs& in) noexcept {
    St06GuardTick out;
    if ((g.flags_348 & 2u) && in.player_targets_me) { out.flag_set = 0x605; out.clear_player_target = true; }   // 0x80112488
    auto& ph = g.phase_0a;
    switch (in.action_09) {   // 0x80125374
    case 0: if (ph == 0) { ph = 1; g.request_ac = 0; } break;                          // 0x801121C8
    case 1:                                                                             // 0x801121E8
        if (ph == 0) { ph = 1; g.request_ac = 0; }
        else if (ph == 1) { if (in.window_up) { g.request_ac = 8; ph = 2; } }
        else if (ph == 2 && in.animation_finished) { ph = 1; g.request_ac = 0; }
        break;
    case 2: {                                                                           // 0x8011227C (the head)
        if (ph == 0) { ph = 1; g.request_ac = 0; g.turn_64 = 32; }
        if (ph != 1) break;
        const auto d = turn_to(in.self, kGuardHeadTarget[0], kGuardHeadTarget[2], uint16_t((in.heading + g.head_352) & 0xFFF),
                               int16_t(g.turn_64), in.angle_steps);
        if (!d) break;
        g.head_352 = uint16_t((g.head_352 + uint16_t(*d)) & 0xFFF);
        if (*d == 0) { g.request_ac = 0; ++ph; out.flag_set = 0x609; }
        break;
    }
    default: {                                                                          // 3: 0x8011232C (walk to a point)
        const auto& pt = kGuardPoints[in.point_0d < 2 ? in.point_0d : 0];
        if (ph == 0) { ph = 1; g.request_ac = 1; g.speed_44 = 44; g.turn_64 = uint16_t(pt[3]); break; }
        if (ph != 1) break;
        if (in.anim_a6 != 0) out.sound = 215;
        if (const auto d = turn_to(in.self, pt[0], pt[2], in.heading, int16_t(g.turn_64), in.angle_steps)) out.heading_add = d;
        out.walk = g.speed_44;
        const int32_t dx = in.self[0] - pt[0], dz = in.self[2] - pt[2];
        if (uint32_t(dx * dx + dz * dz) < kGuardRadii[in.point_0d < 2 ? in.point_0d : 0]) {
            g.request_ac = 0; g.speed_44 = 0; ++ph; out.flag_set = 0x608;
        }
        break;
    }
    }
    return out;
}

St06ControllerTick step_st06_controller(St06Controller& c, const std::array<bool,0x20>& a, bool window_open) noexcept {
    St06ControllerTick t;
    if (!c.live) return t;
    if (c.kind == 0) {                                     // 0x80101DAC (the player)
        switch (c.state) {
        case 0: ++c.state; [[fallthrough]];
        case 1: {
            St03PlayerTarget p; p.position = {{600, -769, 2100}}; p.walk = true; p.heading = 2448; t.player = p;
            ++c.state; break;
        }
        case 2: if (f(a, 0x607)) { cclr(t, 0x607); c.count = 32; ++c.state; } break;
        case 3: if (--c.count == 0) { t.player_anim_448 = 13; c.count = 16; ++c.state; } break;
        case 4:
            if (--c.count == 0) { t.player_anim_448 = 48; cclr(t, 0x608); ++c.state; }
            else t.player_heading_add = -48;
            break;
        default: break;
        }
    } else if (c.kind == 1) {                              // 0x80101F1C (guard 3)
        switch (c.state) {
        case 0: t.guard3_heading = 512; ++c.state; break;
        case 1: if (f(a, 0x608)) { cclr(t, 0x608); cset(t, 0x607); t.guard3_action = 3; t.guard3_point = 0; ++c.state; } break;
        case 2: if (f(a, 0x608)) { cclr(t, 0x608); cclr(t, 0x607); t.guard3_action = 3; t.guard3_point = 1; t.guard3_heading = 0; ++c.state; } break;
        case 3: if (f(a, 0x608)) { cclr(t, 0x608); t.guard3_action = 1; t.message = 11; ++c.state; } break;
        case 4: if (!window_open) { cset(t, 0x604); ++c.state; } break;
        default: break;
        }
    } else {                                               // 0x8010205C (guard 4)
        switch (c.state) {
        case 0: c.count = 600; ++c.state; [[fallthrough]];
        case 1: if (--c.count == 0) { t.guard4_action = 2; ++c.state; } break;
        case 2: if (f(a, 0x609)) { cclr(t, 0x609); ++c.state; } break;
        default: break;
        }
    }
    return t;
}

bool bind_st06_event(const SourceScenePackage& package, St06EventProfile& out) {
    if (!package.loaded || package.stage != 6) return false;
    if (package.event == 13) {
        const auto* t = package.timeline(kSt06Event13Timeline); const auto* c = package.camera(kSt06Event13Camera);
        if (!t || !c) return false;
        out.t13 = *t; out.c13 = *c; out.loaded13 = true; return true;
    }
    if (package.event == 98) {
        const auto* t = package.timeline(kSt06Event98Timeline); const auto* c = package.camera(kSt06Event98Camera);
        if (!t || !c) return false;
        size_t n = 0;
        for (const auto& sp : package.spawns) {
            if (sp.token < kSt06Event98Spawns || sp.token >= kSt06Event98Spawns + 80 || (sp.token - kSt06Event98Spawns) % 20) continue;
            auto& o = out.spawns98[(sp.token - kSt06Event98Spawns) / 20];
            const auto& r = sp.bytes;
            o.slot = r[0]; o.object_class = r[1]; o.subtype = r[2]; o.family = r[3]; o.byte_04 = r[4];
            o.word_08 = {r[8], r[9], r[10], r[11]};
            const auto s16 = [&](size_t i) { return int16_t(uint16_t(r[i] | (r[i + 1] << 8))); };
            o.position = {s16(12), s16(14), s16(16)}; o.heading = uint16_t(r[18] | (r[19] << 8));
            ++n;
        }
        if (n != 4) return false;
        out.t98 = *t; out.c98 = *c; out.loaded98 = true; return true;
    }
    if (package.event == 11) {
        const auto* h = package.timeline(kSt06Event11HoldTimeline); const auto* t = package.timeline(kSt06Event11Timeline);
        if (!h || !t) return false;
        size_t n = 0;
        for (const auto& s : package.spawns) {
            if (s.token != kSt06Event11Spawns && s.token != kSt06Event11Spawns + 20) continue;
            auto& o = out.spawns11[s.token == kSt06Event11Spawns ? 0 : 1];
            const auto& r = s.bytes;
            o.slot = r[0]; o.object_class = r[1]; o.subtype = r[2]; o.family = r[3]; o.byte_04 = r[4];
            o.word_08 = {r[8], r[9], r[10], r[11]};
            const auto s16 = [&](size_t i) { return int16_t(uint16_t(r[i] | (r[i + 1] << 8))); };
            o.position = {s16(12), s16(14), s16(16)}; o.heading = uint16_t(r[18] | (r[19] << 8));
            ++n;
        }
        if (n != 2) return false;
        out.t11hold = *h; out.t11 = *t; out.loaded11 = true;
        out.cameras11 = true;
        for (size_t k = 0; k < kSt06Event11Cameras.size(); ++k) {
            const auto* c = package.camera(kSt06Event11Cameras[k]);
            if (!c) { out.cameras11 = false; break; }
            out.c11[k] = *c;
        }
        return true;
    }
    return false;
}

namespace {
void reset_counters(St03Event8& ev) noexcept { ev.counters.e8 = ev.counters.e9 = 0; ev.counters.c10 = ev.counters.c18 = ev.counters.c1c = 0; }
bool timeline_step_at_end(St03Event8& ev) noexcept {   // the record callback 0x80101A38, then "at the end?"
    if (!ev.timeline || ev.record >= ev.timeline->records.size() || uint8_t(ev.timeline->records[ev.record][0]) == 0xFFu) return true;
    step_source_timeline_8001f070(ev.counters, ev.record, *ev.timeline);
    return ev.record >= ev.timeline->records.size() || uint8_t(ev.timeline->records[ev.record][0]) == 0xFFu;
}
} // namespace

St06EventStep step_st06_event13_80101af4(St03Event8& ev, const St06EventProfile& p, const St06EventInputs& in) noexcept {
    St06EventStep out;
    if (!ev.active) return out;
    if (!p.loaded13) { out.base.unsupported_scene = true; return out; }
    switch (ev.state) {   // 0x80101AF4
    case 0:
        if (!in.player_ready) break;
        reset_counters(ev); out.base.camera_reset_8001e6c0 = true;
        ev.camera_program = &p.c13; ev.camera = {}; ev.timeline = &p.t13; ev.record = 0;
        msg(out.base, 10);
        clr(out, 0x607); clr(out, 0x608); clr(out, 0x609); clr(out, 0x604);
        out.spawn_controllers = true; ++ev.state;
        break;
    case 1: if (!in.window_open) { out.base.flag_set = 0x608; ++ev.state; } break;
    case 2: if (in.flag_604) { clr(out, 0x604); out.fade = 10; ++ev.state; } break;
    case 3:
        if (in.fade_busy) break;
        out.stop_controllers = true;              // 0x801023D0(0..2), 0x80102238 (the event's objects)
        out.area_cut = std::array<uint8_t,2>{{6, 1}};   // 0x800C356E = 6, 0x356F = 1
        out.base.flag_8009395c = true; out.base.player_release = true;
        ev.active = false; out.base.ended = true;
        return out;
    default: break;
    }
    // The record callback 0x80102124 (camera + timeline) while the scene runs.
    if (ev.state != 0 && ev.camera_program) step_source_camera_program_8001ec0c(ev.camera, *ev.camera_program, ev.counters);
    if (ev.state != 0) (void)timeline_step_at_end(ev);
    return out;
}

St06EventStep step_st06_event11_801012cc(St03Event8& ev, const St06EventProfile& p, const St06EventInputs& in) noexcept {
    St06EventStep out;
    if (!ev.active) return out;
    if (!p.loaded11) { out.base.unsupported_scene = true; return out; }
    auto& sub = ev.byte_07;   // event +5
    // Record callback 0x80101A38: the camera (0x8001EC0C), then the timeline.
    const auto record = [&] {
        if (ev.camera_program) step_source_camera_program_8001ec0c(ev.camera, *ev.camera_program, ev.counters);
        return timeline_step_at_end(ev);
    };
    const auto camera = [&](size_t k) {   // 0x800BC7F0 = table 0x80122894[k]
        ev.camera_program = p.cameras11 ? &p.c11[k] : nullptr; ev.camera = {};
    };
    if (ev.scene == 0) {      // 0x8010130C
        if (sub == 0) {
            out.base.camera_reset_8001e6c0 = true; camera(0);   // 0x80101370
            ev.timeline = &p.t11hold; ev.record = 0; out.spawn11 = true;
            ev.countdown = 0; ++sub;
        }
        if (sub == 1 && in.player_ready) {
            St03PlayerTarget t; t.position = {{0, -1, -140}}; t.walk = true; t.heading = 2048; out.base.player = t;
            ev.scene = 1; sub = 0;
        }
        if (ev.timeline) (void)record();
        return out;
    }
    const bool start_ok = !(ev.ticks & 0x80u);   // +0x0B bit 7 (the skip ran / the last message)
    bool end = false;
    // 0x8001F1DC, the next camera program (subs 0/3/6/13/16 -> 0/1/2/3/0), timeline 0x80122754.
    const auto next_tl = [&] {
        camera(sub == 3 ? 1 : sub == 6 ? 2 : sub == 13 ? 3 : 0);
        reset_counters(ev); ev.timeline = &p.t11; ev.record = 0; ++sub;
    };
    switch (sub) {   // table 0x80100004
    case 0: (void)record(); if (in.subphase_2 && in.actors_ready) next_tl(); break;
    case 1: case 4: case 7: case 14: case 17:
        if (sub == 4) out.base.player_hide = true;
        if (sub == 7) out.base.player_show = true;
        end = record();
        if (end) ++sub;
        break;
    case 2: msg(out.base, 12); out.talker = 1; ++sub; break;
    case 3: case 6: case 13: case 16: if (!in.window_open) { if (sub == 16) out.base.player_anim_448 = 0; next_tl(); } break;
    case 5: msg(out.base, 13); out.talker = 2; ++sub; break;
    case 8: msg(out.base, 14); out.talker = 1; ++sub; break;
    case 9: case 11: if (!in.window_open) ++sub; break;
    case 10: msg(out.base, 15); out.talker = 2; ++sub; break;
    case 12: msg(out.base, 16); out.talker = 1; ++sub; break;
    case 15: msg(out.base, 17); out.talker = 2; ++sub; break;
    case 18: msg(out.base, 18); out.talker = 1; ++sub; break;
    case 19: ev.ticks |= 0x80u; if (!in.window_open) sub = 21; break;
    case 20: if (!in.fade_busy) { out.fade = 1; ++sub; } break;
    case 21: if (!in.fade_busy) ++sub; break;
    case 22:
        out.base.player_release = true; out.base.flag_8009395c = true;   // 0x80042314, 0x8003697C, 0x80039820
        out.release11 = true; out.place_npcs = true;                    // 0x80031824 x2, 0x801010E4
        ev.active = false; out.base.ended = true;
        return out;
    default: break;
    }
    if (start_ok && in.start_pressed && sub < 20) {   // the skip
        out.fade = 9; out.base.skipped = true; sub = 20; ev.ticks |= 0x81u;
    }
    return out;
}

St06ChaserTick step_st06_chaser(St06Chaser& c, const St06ChaserInputs& in) noexcept {
    St06ChaserTick out;
    const bool tron = c.kind == St06ChaserKind::Tron;
    const auto steps = [&] {
        if (in.anim_a6 == 0) return;
        out.sound = 274; if ((in.rand & 3) == 0) out.sound2 = 369;   // 0x8001A050 / 0x8001A008 (Tron); the dog: same ids
    };
    switch (c.action_09) {   // Tron 0x801003E4, the dog 0x801003F8
    case 0:
        if (in.fade_busy) break;
        if (tron) { out.message = 18; out.sound = 367; }
        ++c.action_09;
        break;
    case 1: if (!in.window_open) { c.speed_44 = 512; c.count_0c = 160; ++c.action_09; } break;
    case 2:
        if (--c.count_0c == 0) { if (tron) out.next_record = true; c.count_0c = 3; c.speed_44 = 0; ++c.action_09; }
        if (tron) steps();
        break;
    case 3:
        if (tron) steps();
        if (in.event_e9 != 2) break;
        if (tron) out.message = 20;
        out.teleport = std::array<int16_t,3>{{490, -1, int16_t(tron ? -4977 : -4877)}};
        c.speed_44 = 320; c.count_0c = 222; ++c.action_09;
        break;
    case 4:
        if (--c.count_0c == 0) out.released = true;   // +8 = 2: the release state
        steps();
        break;
    default: break;
    }
    out.walk = c.speed_44;
    return out;
}

St06EventStep step_st06_event98_801081b0(St03Event8& ev, const St06EventProfile& p, const St06EventInputs& in) noexcept {
    St06EventStep out;
    if (!ev.active) return out;
    if (!p.loaded98) { out.base.unsupported_scene = true; return out; }
    auto& d = ev.byte_07;   // the player script's +0x0D (0x80107F24); +0x0E in countdown
    const auto script = [&] {
        switch (d) {   // 0x801001CC
        case 0: { St03PlayerTarget t; t.position = {{518, -769, 2319}}; t.heading = 0; out.base.player = t;
                  out.base.player_anim_448 = 48; ++d; break; }
        case 1: if (ev.counters.e9 == 1) ++d; break;
        case 2: msg(out.base, 19); out.base.player_anim_448 = 50; ++d; break;
        case 3: if (!in.window_open) { out.cd_8001d648 = true; ev.countdown = 10; ++d; } break;
        case 4: if (--ev.countdown == 0) { st03_event_next_record_8001f158(ev); ++d; } break;
        default: break;
        }
    };
    switch (ev.state) {   // 0x801001E4
    case 0:
        if (!in.player_ready) break;
        reset_counters(ev); out.base.camera_reset_8001e6c0 = true;
        ev.camera_program = &p.c98; ev.camera = {}; ev.timeline = &p.t98; ev.record = 0;
        out.spawn98 = true; d = 0; ev.countdown = 0;
        step_source_camera_program_8001ec0c(ev.camera, p.c98, ev.counters);
        ++ev.state;
        break;
    case 1: case 2:
        if (ev.state == 1) {
            if (uint8_t(ev.timeline->records[ev.record][0]) == 0xFFu) ++ev.state;
            if (in.start_pressed) ev.state = 10;
        }
        script();
        step_source_camera_program_8001ec0c(ev.camera, p.c98, ev.counters);
        (void)timeline_step_at_end(ev);
        if (ev.state == 2) ev.state = 11;
        break;
    case 10:
        out.base.skipped = true; out.release98 = 0x3; ++ev.state;   // 0x80053AA4, 0x8001D494, 0x8003697C; Tron, the dog
        break;
    case 11:
        out.release98 = uint16_t(out.release98 | 0xC);              // the two guards
        out.base.player_release = true; out.base.flag_8009395c = true;
        ev.active = false; out.base.ended = true; out.area_state_zero = true;
        break;
    default: break;
    }
    return out;
}

} // namespace l3
