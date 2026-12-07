#include "legends3ds/source_st05_s8d.h"
#include "legends3ds/source_st03_s6.h"

namespace l3 {
namespace {
// 0x80131890: the dog's {animation, frames} by +0x0D.
constexpr std::array<std::array<uint8_t,2>,5> kDogAnim{{{{0x10, 30}}, {{0x11, 15}}, {{0x12, 12}}, {{0x13, 6}}, {{0x15, 19}}}};
// 0x80131A70: Tron's {animation, frames} by +0x0D (-1 = keep the current one).
constexpr std::array<std::array<int8_t,2>,18> kTronAnim{{
    {{7, 19}}, {{7, 19}}, {{7, 19}}, {{8, 6}}, {{-1, 15}}, {{10, 15}}, {{-1, 15}}, {{-1, 15}}, {{10, 15}}, {{-1, 15}},
    {{2, 50}}, {{9, 92}}, {{3, 90}}, {{-1, 66}}, {{4, 60}}, {{-1, 87}}, {{5, 12}}, {{-1, 60}}}};
// 0x8012E468: event 5's face-animation index table (halfwords; 0 = jump back by the next entry's low byte).
constexpr std::array<int16_t,58> kFace{{4,4,6,6,5,5,6,6,4,4,5,5,4,4,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,
                                        4,4,6,6,5,5,6,6,4,4,5,5,4,4,6,6,0,16}};

void dog_anim(St05S8dTick& t, uint8_t idx) noexcept { t.anim_request = kDogAnim[idx < 5 ? idx : 0][0]; }
} // namespace

St05S8dTick step_st05_pole_tron(St05PoleTron& t, const St05PoleTronInputs& in) noexcept {
    St05S8dTick out;
    switch (t.state_08) {
    case 0:                                                      // 0x8011DE74
        t.idx_0d = 0; t.frame_0e = uint8_t(kTronAnim[0][1]); out.anim_request = 7; out.visible = true;
        t.talk_09 = 0; t.talk_on_524 = false; ++t.state_08;
        break;
    case 1:                                                      // 0x8011DFD4
        // The idle variants (0x80100570) and the face reaction to the dog's hop are not ported (CANDIDATE: anim 7 loops).
        if (in.player_targets_me) {                              // 0x8011E2CC
            t.talk_09 = 1; t.talk_0a = 0; t.count_0f = 0;
            out.player_bd20_set = true; out.clear_player_target = true; out.player_toggle = true;
        }
        if (t.talk_09 != 1) break;
        switch (t.talk_0a) {                                     // 0x8011E750, table 0x801005D8
        case 0: out.event_busy = true; out.player_hide = true; out.camera_unported = true; t.count_0f = 0; ++t.talk_0a; break;
        case 1: if (!in.camera_busy) { out.message = 1; ++t.talk_0a; } break;   // line 1 sets 0x640 (opcode 0x9A)
        case 2: if (!in.window_open) { t.count_0f = 0; ++t.talk_0a; out.camera_unported = true; } break;   // focus on the dog
        case 3: if (!in.camera_busy) { out.message = 11; ++t.talk_0a; } break;
        case 4: if (!in.window_open) { ++t.talk_0a; out.camera_unported = true; } break;   // 0x80039E18
        case 5:
            if (in.camera_busy) break;
            out.player_bd20_clear = true; out.player_show = true; t.talk_09 = 0; out.event_free = true;
            break;
        default: break;
        }
        break;
    case 2: {                                                    // 0x8011E334: animation chain from +0x0D = 9
        const uint8_t old = t.frame_0e++;
        const uint8_t idx = t.idx_0d < kTronAnim.size() ? t.idx_0d : 17;
        if (int8_t(old) != kTronAnim[idx][1]) break;
        if (idx >= 9 && idx <= 16) {
            const uint8_t next = uint8_t(idx + 1);
            t.idx_0d = next;
            if (kTronAnim[next][0] >= 0) out.anim_request = uint8_t(kTronAnim[next][0]);
            if (idx == 15) t.talk_on_524 = true;                 // 0x8011E3FC: +0x524 = 1
        }
        t.frame_0e = 0;
        break;
    }
    case 3:                                                      // 0x8011E490: run off at 358
        if (in.anim_a4 == 4 || in.anim_a4 == 10) out.sound_at = 274;
        switch (t.idx_0d) {
        case 0: out.anim_request = 6; out.walk = 358; ++t.count_0f; ++t.idx_0d; break;   // + dust 0x80031618
        case 1:
            if (++t.count_0f == 60) { t.count_0f = 0; t.idx_0d = 2; break; }
            out.walk = 358;
            break;
        case 2:
            if (++t.count_0f == 60) { t.count_0f = 0; t.idx_0d = 4; break; }
            out.heading_add = -16; out.walk = 358;
            break;
        default: break;
        }
        break;
    case 4:                                                      // 0x8011E704
        if (t.count_0f == 0) { out.anim_request = 2; ++t.count_0f; }
        break;
    default: break;
    }
    return out;
}

St05S8dTick step_st05_dog(St05Dog& d, const St05DogInputs& in) noexcept {
    St05S8dTick out;
    const auto frames = [&](uint8_t idx) { return kDogAnim[idx < 5 ? idx : 0][1]; };
    switch (d.state_08) {
    case 0:                                                      // 0x801179D4
        out.visible = true; d.idx_0d = 0; d.frame_0e = frames(0); out.anim_request = kDogAnim[0][0];
        ++d.state_08;
        break;
    case 1: {                                                    // 0x80117AD8
        const uint8_t old = d.frame_0e++;
        if (old == frames(d.idx_0d)) {
            switch (d.idx_0d) {
            case 0:
                if ((in.rand & 3) == 0) { d.idx_0d = 1; dog_anim(out, 1); }
                else if ((in.rand2 & 3) == 0) { d.idx_0d = 4; d.state_08 = 2; dog_anim(out, 4); }
                else out.sound_at = 367;
                break;
            case 1: d.idx_0d = 2; dog_anim(out, 2); break;
            case 2: if ((in.rand & 1) == 0) d.idx_0d = 3; dog_anim(out, d.idx_0d); break;
            case 3: d.idx_0d = 0; dog_anim(out, 0); out.sound_at = 367; break;
            default: break;
            }
            d.frame_0e = 0;
        } else if (d.idx_0d == 2 && d.frame_0e == 8) out.sound_at = 369;
        if (in.player_targets_me) {                              // 0x80117C70
            out.clear_player_target = true; d.idx_0d = 0; dog_anim(out, 0);
            if (in.flag_640) { d.state_08 = 4; d.sub_0b = 0; }
            else { d.state_08 = 3; out.player_toggle = true; }
            d.step_09 = 0; out.player_bd20_set = true;
        }
        break;
    }
    case 2:                                                      // 0x80117CFC: the hop (velocities not applied)
        ++d.frame_0e;
        if (d.frame_0e == 8) out.sound_at = 369;
        if (d.frame_0e == frames(d.idx_0d)) { d.idx_0d = 0; d.frame_0e = 0; dog_anim(out, 0); d.state_08 = 1; }
        break;
    case 3:                                                      // 0x80117DFC: no 0x640, a growl
        switch (d.step_09) {
        case 0: out.event_busy = true; out.player_hide = true; out.camera_unported = true; ++d.step_09; break;
        case 1: if (!in.camera_busy) { out.message = 11; ++d.step_09; } break;
        case 2: if (!in.window_open) { out.camera_unported = true; ++d.step_09; } break;
        case 3:
            if (in.camera_busy) break;
            out.player_bd20_clear = true; out.player_show = true; d.state_08 = 1; d.frame_0e = frames(d.idx_0d);
            out.event_free = true;
            break;
        default: break;
        }
        break;
    case 4:                                                      // 0x801186FC: steps 0x801318D8
        switch (d.step_09) {
        case 0:                                                  // 0x80117FC4
            if (d.sub_0b == 0) {
                if (!in.player_ready) break;
                out.player_lock = true; out.player_anim_448 = 0; out.music = 16; out.word_800ad146 = 100; ++d.sub_0b;
            } else if (!in.cd_busy) { out.sound_8001a008 = 11; d.sub_0b = 0; ++d.step_09; }
            break;
        case 1:                                                  // 0x80118090
            out.event_busy = true; out.camera_unported = true;
            d.turn_b4 = in.turn_to_player; out.anim_request = 20;
            if (in.distance < 128) {
                d.close_348 = true;
                d.push = {{-((in.rsin * 168) >> 10), -((in.rcos * 168) >> 10)}};
            } else d.close_348 = false;
            ++d.step_09;
            break;
        case 2:                                                  // 0x8011822C
            if (!in.camera_busy && in.distance >= 128) {
                ++d.step_09; out.player_anim_448 = 130; d.count_0f = 0; dog_anim(out, 0);
                out.player_heading_442 = in.heading_player_to_dog;
                out.heading_set = uint16_t((in.heading_player_to_dog - 2048) & 0xFFF);
                break;
            }
            if (!in.camera_busy) out.heading_set = in.heading_to_player;
            else {
                const int diff = int(in.heading) - int(in.heading_to_player);
                const int a = diff < 0 ? (-diff) & 0xFFF : diff & 0xFFF;
                if (a < 131) out.heading_set = in.heading_to_player; else out.heading_add = d.turn_b4;
            }
            if (in.distance < 128) {
                out.player_push = d.push; out.player_anim_448 = 13; out.player_heading_442 = in.heading_player_to_dog;
            }
            break;
        case 3:                                                  // 0x801183FC
            if (++d.count_0f == 8) { out.message = 4; d.sub_0c = 0; d.frame_0e = 0; d.count_0f = 0; ++d.step_09; }
            break;
        case 4: {                                                // 0x80118460
            const uint8_t old = d.count_0f++;
            if (old < 170) break;
            ++d.frame_0e;
            switch (d.sub_0c) {
            case 0: if (d.frame_0e == 19) { d.idx_0d = 2; d.sub_0c = 1; d.frame_0e = 0; dog_anim(out, 2); } break;
            case 1: if (d.frame_0e == 12) { out.player_anim_448 = 131; d.idx_0d = 2; d.sub_0c = 2; d.frame_0e = 0; dog_anim(out, 2); } break;
            case 2: if (d.frame_0e == 12) { d.idx_0d = 3; d.sub_0c = 3; d.frame_0e = 0; dog_anim(out, 3); } break;
            case 3: if (d.frame_0e == 6) { d.idx_0d = 0; d.sub_0c = 4; d.frame_0e = 0; dog_anim(out, 0); ++d.step_09; } break;
            default: break;
            }
            break;
        }
        case 5: if (!in.window_open) { ++d.step_09; out.flag_set = 0x641; } break;   // 0x80118640
        case 6:                                                  // 0x80118684
            if (in.camera_busy) break;
            out.player_bd20_clear = true; d.state_08 = 1; d.frame_0e = frames(d.idx_0d); out.event_free = true;
            break;
        default: break;
        }
        break;
    case 5:                                                      // 0x80118748: to (0x790, 0x105F), facing 2048
        if (d.step_09 == 0) {
            out.teleport_xz = std::array<int16_t,2>{{0x790, 0x105F}}; out.heading_set = 2048; d.count_0f = 0;
            out.visible = true; ++d.step_09; dog_anim(out, 0);
        }
        break;
    case 6:                                                      // 0x801187DC: turn to 0, run along -z
        if (d.step_09 == 0) { out.anim_request = 20; d.turn_b4 = -128; ++d.step_09; }
        else if (d.step_09 == 1) {
            const int16_t h = int16_t(int(in.heading) + d.turn_b4);
            if (h > 0) out.heading_add = d.turn_b4;
            else { out.heading_set = 0; d.z_speed_48 = -1817; ++d.step_09; }
        } else if (d.step_09 == 2) out.z_fixed_add = int32_t(d.z_speed_48) * 256;
        break;
    case 9:                                                      // 0x80118D1C
        if (d.step_09 == 0) { out.anim_request = 17; ++d.step_09; }
        break;
    default: break;                                              // 7 / 8: the 0x642 path (not ported)
    }
    return out;
}

bool bind_st05_event5(const SourceScenePackage& package, St05Event5Profile& out) {
    if (!package.loaded || package.stage != 5 || package.event != 5) return false;
    const auto* ta = package.timeline(kSt05Event5TimelineA); const auto* tb = package.timeline(kSt05Event5TimelineB);
    const auto* ca = package.camera(kSt05Event5CameraA); const auto* cb = package.camera(kSt05Event5CameraB);
    if (!ta || !tb || !ca || !cb) return false;
    out.ta = *ta; out.tb = *tb; out.ca = *ca; out.cb = *cb; out.loaded = true;
    return true;
}

namespace {
void msg5(St03Event8Step& o, uint8_t b) noexcept { if (o.message_count < o.messages.size()) o.messages[o.message_count++] = b; }
// The current record's callback (0x801013E0) with c10 = +0x10.
void record_callback(St03Event8& ev, St05Event5Step& out, const St05Event5Inputs& in) noexcept {
    if (!ev.timeline || ev.record >= ev.timeline->records.size()) return;
    const uint32_t cb = ev.timeline->records[ev.record][1];
    const uint32_t c = ev.counters.c10;
    auto& a = ev.byte_07;
    switch (cb) {
    case 0x80100B5Cu:                                            // the dog: 5, then 9, then 6
        if (c == 0) out.dog_state = 5; else if (c == 60) out.dog_state = 9; else if (c == 90) out.dog_state = 6;
        break;
    case 0x80100BDCu:
        if (c == 0) {
            out.release_dog = true; a = uint8_t(a | 32);
            St03PlayerTarget t; t.position = {{1836, -1, 4987}}; t.heading = 3072; out.player_targets = t;
            out.base.player_anim_448 = 48;
        }
        if (c == 15) { out.base.player_anim_448 = 128; msg5(out.base, 7); }
        break;
    case 0x8010127Cu:                                            // + Tron's face textures
        if (c == 0) { msg5(out.base, 8); out.tron_state = 4; }
        break;
    case 0x80100C9Cu:
        if (c == 30) {
            out.base.player_heading_442 = 2048; out.player_toggle = true; out.base.player_anim_448 = 48;
            out.tron_state = 2; out.tron_state2_setup = true;
        }
        break;
    case 0x80100D90u:
        if (c == 0) { out.tron_z_back = true; out.base.player_show = true; }
        out.tron_sound_273 = true;
        break;
    case 0x80100E08u:
        if (c == 0) { out.player_toggle = true; a = 0; }
        if (c == 30) msg5(out.base, 9);
        if (c >= 45 && c < 137) {                                // the face index in +0x0A
            int idx = a;
            if (idx < int(kFace.size())) {
                if (kFace[idx] == -1) idx = 0;
                else if (kFace[idx] == 0 && idx + 1 < int(kFace.size())) idx -= uint8_t(kFace[idx + 1]);
            }
            a = uint8_t(idx + 1);
        }
        break;
    case 0x8010105Cu:
        if (c == 0) { out.base.player_show = true; out.base.player_anim_448 = 48; out.tron_back = true; }
        if (c < 10) out.tron_heading_add = 180;
        if (c == 10) { out.tron_heading_set = 1800; out.tron_state = 3; }
        out.heading_to_tron = true;
        break;
    case 0x801011A0u:
        if (c == 0) {
            out.base.player_anim_448 = 129; msg5(out.base, 5);
            if (in.tron_live) { out.release_tron = true; a = uint8_t(a | 16); }
        }
        break;
    case 0x80101228u:                                            // 0x642 timeline: line 14, the dog +8 = 8
        if (c == 0) { msg5(out.base, 14); out.dog_state = 8; }
        break;
    default: break;                                              // 0x80101220 / 0x801016E8: nothing
    }
}
} // namespace

St05Event5Step step_st05_event5_80101420(St03Event8& ev, const St05Event5Profile& p, const St05Event5Inputs& in) noexcept {
    St05Event5Step out;
    if (!ev.active) return out;
    if (!p.loaded) { out.base.unsupported_scene = true; return out; }
    switch (ev.state) {                                          // table 0x80100004
    case 0:                                                      // 0x80101330
        out.base.camera_reset_8001e6c0 = true;
        ev.counters = {}; ev.record = 0; ev.camera = {};
        ev.timeline = in.flag_641 ? &p.ta : &p.tb; ev.camera_program = in.flag_641 ? &p.ca : &p.cb;
        ev.byte_07 = 1;                                          // +0x0A = 1 (skippable), +0x0B = 0, +0x0C = 0
        ++ev.state;
        break;
    case 1:                                                      // 0x80101480
        if (!in.player_ready) break;
        out.player_hold = true; ++ev.state;
        break;
    case 2:                                                      // 0x801014CC
        if (ev.counters.e8 == 0xFFu) { ++ev.state; break; }
        if (in.start_pressed && (ev.byte_07 & 1)) { out.base.skipped = true; ++ev.state; break; }   // 0x80053AA4(0), 0x8001D494(0,1,0)
        record_callback(ev, out, in);
        if (ev.camera_program) step_source_camera_program_8001ec0c(ev.camera, *ev.camera_program, ev.counters);
        if (ev.timeline) step_source_timeline_8001f070(ev.counters, ev.record, *ev.timeline);
        break;
    case 3: if (!in.window_open) { out.music = 16; ++ev.state; } break;   // 0x80101540
    case 4: if (!in.cd_busy) { out.base.sound_8001a008 = 7; ++ev.state; } break;   // 0x80101568
    case 5:                                                      // 0x8010159C
        out.player_teleport_end = true; out.player_step_09 = true; out.base.player_show = true;
        out.base.flag_8009395c = true;                           // 0x800A395C = 1 (camera follow), + 0x80039E18 / 0x80039C54
        out.release_tron = !(ev.byte_07 & 16); out.release_dog = !(ev.byte_07 & 32);
        out.word_800ad146 = 127; out.base.player_release = true;
        ev.active = false; out.base.ended = true;
        break;
    default: break;
    }
    return out;
}

} // namespace l3
