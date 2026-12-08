#include "legends3ds/source_st05_s8.h"

namespace l3 {
namespace {
bool f(const std::array<bool,0x20>& a, uint16_t n) noexcept { return n >= 0x600 && n < 0x620 && a[n - 0x600]; }
void set(St05Event12Step& o, uint16_t n) noexcept { if (o.flag_set_count < o.flags_set.size()) o.flags_set[o.flag_set_count++] = n; }
void clr(St05Event12Step& o, uint16_t n) noexcept { if (o.flag_clear_count < o.flags_clear.size()) o.flags_clear[o.flag_clear_count++] = n; }
void msg(St05Event12Step& o, uint8_t b) noexcept { if (o.base.message_count < o.base.messages.size()) o.base.messages[o.base.message_count++] = b; }
} // namespace

St05ControllerTick step_st05_controller(St05Controller& c, const std::array<bool,0x20>& a) noexcept {
    St05ControllerTick out;
    if (!c.live) return out;
    const auto take = [&](uint16_t n) { if (!f(a, n)) return false; out.flag_clear = n; return true; };
    switch (c.kind) {
    case 0:                                   // 0x8010573C (Tron): 0x606 -> +9 = 1, 0, 2, 3
        if (c.state < 4 && take(0x606)) {
            static constexpr uint8_t act[4] = {1, 0, 2, 3};
            out.object_action = act[c.state]; ++c.state;
        }
        break;
    case 1:                                   // 0x8010582C: 0x607 -> 1, 1, 2; then 0x61A ends it
        if (c.state < 3) { if (take(0x607)) { out.object_action = c.state < 2 ? 1 : 2; ++c.state; } }
        else if (c.state == 3 && f(a, 0x61A)) { out.release_object = true; out.stop = true; out.flag_set = 0x61D; c.live = false; }
        break;
    case 2:                                   // 0x80105944
        switch (c.state) {
        case 0: case 1: if (take(0x608)) { out.object_action = 1; ++c.state; } break;
        case 2: if (take(0x608)) { c.count = 60; ++c.state; } break;
        case 3: if (--c.count == 0) { out.object_action = 2; c.count = 240; ++c.state; } break;
        case 4:
            if (--c.count == 0) { out.object_action = 3; ++c.state; }
            else if (f(a, 0x60E)) ++c.state;
            break;
        case 5: if (f(a, 0x61B)) { out.object_action = 0; ++c.state; } break;
        default: break;
        }
        break;
    default:                                  // 3: 0x80105AA8
        if (c.state < 2) { if (take(0x609)) { out.object_action = 1; ++c.state; } break; }
        if (c.state == 2) { if (take(0x609)) { c.count = 30; ++c.state; } break; }
        if (c.state == 3 && --c.count == 0) { out.object_action = 2; ++c.state; }
        if (c.state >= 3 && f(a, 0x61C)) { out.release_object = true; out.stop = true; out.flag_set = 0x61E; c.live = false; }
        break;
    }
    return out;
}

bool bind_st05_event12(const SourceScenePackage& package, St05Event12Profile& out) {
    if (!package.loaded || package.stage != 5 || package.event != 12) return false;
    const auto* t = package.timeline(kSt05Event12Timeline);
    const auto* c = package.camera(kSt05Event12Camera);
    if (!t || !c || t->records.empty()) return false;
    out.timeline = *t; out.camera = *c; out.loaded = true;
    return true;
}

St05Event12Step step_st05_event12_801052d8(St03Event8& ev, const St05Event12Profile& p, const St05Event12Inputs& in) noexcept {
    St05Event12Step out;
    if (!ev.active) return out;
    if (!p.loaded) { out.base.unsupported_scene = true; return out; }
    ++ev.ticks;
    switch (ev.state) {   // table 0x80100224
    case 0:
        if (!in.player_ready) break;
        out.music_8001d854 = 16;
        ev.counters.e8 = ev.counters.e9 = 0; ev.counters.c10 = ev.counters.c18 = ev.counters.c1c = 0;   // 0x8001F1DC
        out.base.camera_reset_8001e6c0 = true;
        ev.camera_program = &p.camera; ev.camera = {};
        ev.timeline = &p.timeline; ev.record = 0;
        ++ev.state; out.word_800ad146 = 100;
        [[fallthrough]];
    case 1: {
        // Player 3/1 at (5654, -1, -1408), heading 1172, +0x448 = 48, +0xBD |= 0x10.
        St03PlayerTarget t; t.position = kSt05Event12Target; t.walk = true; t.heading = 1172; out.base.player = t;
        out.spawn_set = 0; out.spawn_controllers = true;
        for (uint16_t n = 0x606; n <= 0x609; ++n) clr(out, n);
        ev.countdown = 30; ++ev.state;
        break;
    }
    case 2: if (in.subphase_2) ++ev.state; break;
    case 3: if (--ev.countdown < 0) { ++ev.state; set(out, 0x606); msg(out, 15); } break;
    case 4: if (!in.window_open) { ev.countdown = 7; ++ev.state; msg(out, 16); set(out, 0x606); set(out, 0x607); } break;
    case 5: if (--ev.countdown < 0) ++ev.state; break;
    case 6: if (!in.window_open) { ev.countdown = 70; ++ev.state; set(out, 0x607); set(out, 0x608); set(out, 0x609); } break;
    case 7: if (--ev.countdown == 0) { ++ev.state; msg(out, 17); } break;
    case 8: if (!in.window_open) { ++ev.state; msg(out, 18); set(out, 0x606); set(out, 0x60E); } break;
    case 9: if (!in.window_open) { ev.countdown = 136; ++ev.state; } break;
    case 10:
        if (in.cd_busy || --ev.countdown >= 0) break;
        out.stop_controllers = true; out.base.player_release = true;
        ev.active = false; out.base.ended = true;            // event +0 = 0 (0x8001D9F0: 0x38C)
        out.release_set = true; out.spawn_set = 1;            // 0x80105D08, 0x80105C18(1)
        out.base.flag_set = 5; out.music_8001d854 = 32; out.word_800ad146 = 127;
        out.base.flag_8009395c = false;
        return out;
    default: break;
    }
    // States 1..9: the record callback 0x80105BF0 (0x8001EC0C + 0x8001F070).
    if (ev.state != 0 && ev.state < 10 && ev.timeline && ev.record < ev.timeline->records.size() &&
        uint8_t(ev.timeline->records[ev.record][0]) != 0xFFu) {
        if (ev.camera_program) step_source_camera_program_8001ec0c(ev.camera, *ev.camera_program, ev.counters);
        step_source_timeline_8001f070(ev.counters, ev.record, *ev.timeline);
    }
    if (ev.state >= 3 && ev.state < 10 && in.start_pressed) {   // the skip
        out.skip = true; out.base.skipped = true; ev.state = 10; ev.countdown = 0;
    }
    return out;
}

} // namespace l3

#include "legends3ds/class20_03_behavior.h"
#include "legends3ds/source_angle.h"

namespace l3 {
namespace {
constexpr std::array<int16_t,3> kTronTurnPoint{{5500, -1, -100}};   // 0x80131858
constexpr std::array<int16_t,3> kTronExit{{1659, -1, -315}};        // 0x80131860
struct ServbotPoint { std::array<int16_t,3> p; uint16_t turn; };
constexpr std::array<ServbotPoint,3> kServbotExits{{                 // 0x80130B24
    {{{-6083, -1, -781}}, 32}, {{{1659, -1, -315}}, 80}, {{{8159, -1, -265}}, 32}}};
std::optional<int16_t> turn_to(const std::array<int16_t,3>& from, const std::array<int16_t,3>& to, uint16_t h, int16_t step,
                               const std::array<int32_t,12>* steps) noexcept {
    const auto a = source_heading_80031198(from[0], from[2], to[0], to[2], steps);
    if (!a) return std::nullopt;
    return class20_03_turn_step(uint16_t(*a), h, step);
}
bool near(const std::array<int16_t,3>& a, const std::array<int16_t,3>& b) noexcept {
    const int32_t dx = a[0] - b[0], dz = a[2] - b[2];
    return dx * dx + dz * dz < 2048;
}
} // namespace

St05Actor make_st05_actor(St05ActorKind kind, uint8_t index_03) noexcept {
    St05Actor a; a.kind = kind; a.index_03 = index_03;
    return a;   // the inits (0x80117380 / 0x8010BBFC) request 0 and start state 1
}

St05ActorTick step_st05_actor(St05Actor& a, const St05ActorInputs& in) noexcept {
    St05ActorTick out;
    out.rand_used = true;   // +0x36A = 0x8007FE50() every tick
    auto& ph = a.phase_0a;
    if (a.kind == St05ActorKind::Tron) {
        switch (in.action_09) {   // 0x8013183C
        case 0: if (ph == 0) { ph = 1; a.request_ac = 0; } break;   // 0x801175E8
        case 1:                                                     // 0x80117608
            if (ph == 0) { ph = 1; a.request_ac = 17; }
            else if (ph == 1) { if (in.animation_finished) { a.request_ac = 0; ph = 2; a.timer_36c = int16_t((in.rand & 31) + 16); } }
            else if (ph == 2) { if (--a.timer_36c < 0) { a.request_ac = 17; ph = 1; } }
            break;
        case 2:                                                     // 0x801176C0
            if (ph == 0) { if (in.animation_finished) { ph = 1; a.request_ac = 16; a.turn_64 = 30; } else break; }
            if (ph == 1) {
                const auto d = turn_to(in.self, kTronTurnPoint, in.heading, int16_t(a.turn_64), in.angle_steps);
                if (d && *d != 0) out.heading_add = d; else if (d) ++ph;
            }
            break;
        default:                                                    // 3: 0x8011777C
            if (ph == 0) { ph = 1; a.request_ac = 18; a.timer_36c = 16; }
            else if (ph == 1) { if (--a.timer_36c < 0) { a.request_ac = 1; a.speed_44 = 56; a.turn_64 = 32; ++ph; } }
            else if (ph == 2) {
                if (in.anim_a6 != 0) out.sound = 273;
                if (const auto d = turn_to(in.self, kTronExit, in.heading, int16_t(a.turn_64), in.angle_steps)) out.heading_add = d;
                out.walk = a.speed_44;
                if (near(in.self, kTronExit)) { a.request_ac = 0; a.speed_44 = 0; ++ph; }
            }
            break;
        }
        return out;
    }
    switch (in.action_09) {       // Servbot, 0x80130B08
    case 0:                                                         // 0x8010BE64 (blinking idle)
        if (ph == 0) { ph = 1; a.face_110 = 9; a.request_ac = 0; a.timer_36c = 10; }
        else if (ph == 1) { if (--a.timer_36c < 0) { a.face_110 = 10; a.timer_36c = 5; ph = 2; } }
        else if (ph == 2) { if (--a.timer_36c < 0) { a.face_110 = 9; a.timer_36c = int16_t((in.rand & 63) + 16); ph = 1; } }
        break;
    case 1:                                                         // 0x8010BF3C
        if (ph == 0) { ph = 1; a.request_ac = 19; a.face_110 = 10; }
        else if (ph == 1 && in.animation_finished) { a.request_ac = 0; a.face_110 = 9; ph = 2; }
        break;
    case 2: {                                                       // 0x8010BFF8 (walk off)
        const auto& pt = kServbotExits[a.index_03 < 3 ? a.index_03 : 0];
        if (ph == 0) { ph = 1; a.request_ac = 2; a.speed_44 = 128; a.turn_64 = pt.turn; a.face_110 = 9; a.timer_36c = 10; break; }
        if (ph != 1) break;
        if (--a.timer_36c < 0) {
            if (a.face_110 == 9) { a.face_110 = 10; a.timer_36c = 5; }
            else { a.face_110 = 9; a.timer_36c = int16_t((in.rand & 31) + 16); }
        }
        if (in.anim_a6 != 0) out.sound = 215;
        if (const auto d = turn_to(in.self, pt.p, in.heading, int16_t(a.turn_64), in.angle_steps)) out.heading_add = d;
        out.walk = a.speed_44;
        if (near(in.self, pt.p)) { a.request_ac = 0; a.speed_44 = 0; ++ph; out.flag_set = uint16_t(0x61A + a.index_03); }
        break;
    }
    default:                                                        // 3: 0x8010BFA4
        if (ph == 0) { ph = 1; a.request_ac = 33; out.sound = 218; a.face_110 = 7; }
        break;
    }
    return out;
}

} // namespace l3
