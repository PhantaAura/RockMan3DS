#include "legends3ds/source_st05_s10.h"

namespace l3 {
namespace {

uint32_t header(const St03Event8& ev) noexcept {
    return ev.timeline && ev.record < ev.timeline->records.size() ? ev.timeline->records[ev.record][0] : 0xFFu;
}
void begin(St03Event8& ev, const SourceSceneTimeline& t, const SourceSceneCameraProgram& c) noexcept {
    ev.counters = {}; ev.camera = {}; ev.camera_program = &c; ev.timeline = &t; ev.record = 0;
    ev.counters.e8 = uint8_t(header(ev)); ev.counters.e9 = uint8_t(header(ev) >> 8);
}
// 0x80101BE4 (the record's own callback, reported) + 0x8001EC0C + 0x8001F070.
void run_record(St03Event8& ev, St05Event6Step& out, bool timeline_step = true) noexcept {
    if (!ev.timeline || ev.record >= ev.timeline->records.size()) return;
    if (ev.counters.e8 != 0xFF) { out.record_callback = ev.timeline->records[ev.record][1]; out.record_counter = ev.counters.c10; }
    if (ev.camera_program) step_source_camera_program_8001ec0c(ev.camera, *ev.camera_program, ev.counters);
    if (timeline_step) step_source_timeline_8001f070(ev.counters, ev.record, *ev.timeline);
}

} // namespace

bool bind_st05_event6(const SourceScenePackage& package, St05Event6Profile& out) {
    out = {};
    if (!package.loaded || package.event != 6 || package.stage != 5) return false;
    const auto* ta = package.timeline(kSt05Event6TimelineA); const auto* tb = package.timeline(kSt05Event6TimelineB);
    const auto* ca = package.camera(kSt05Event6CameraA); const auto* cb = package.camera(kSt05Event6CameraB);
    const auto* ce = package.camera(kSt05Event6CameraEnd);
    if (!ta || !tb || !ca || !cb || !ce || ta->records.empty() || tb->records.empty()) return false;
    out.ta = *ta; out.tb = *tb; out.ca = *ca; out.cb = *cb; out.cend = *ce; out.loaded = true;
    return true;
}

St05Event6Step step_st05_event6_801017c4(St05Event6& e, const St05Event6Profile& p, const St05Event6Inputs& in) noexcept {
    St05Event6Step out;
    auto& ev = e.ev;
    if (!ev.active || !p.loaded) return out;
    ++ev.ticks;
    switch (ev.state) {
    case 0:   // 0x80101800: 0x801019DC, then +4 += 1
        if (!in.player_ready) break;
        out.camera_reset_8001e6c0 = true;
        out.spawn_records.push_back(0x8012E7FCu);
        begin(ev, p.ta, p.ca);
        ++ev.state;
        break;
    case 1:   // 0x80101828
        if (ev.counters.e8 == 0xFF) { ++ev.state; ++e.byte_05; break; }
        if (in.start_pressed) { ev.state = 6; e.byte_05 = 0; e.step_06 = 0; out.skipped = true; }
        run_record(ev, out);
        break;
    case 2: if (in.fade_busy) break; ++ev.state; break;             // 0x80101890
    case 3: out.fade_out_8001d58c = true; ++ev.state; break;         // 0x801018A8: 0x8001D58C(0x20000000)
    case 4:   // 0x801018B8
        if (!in.fade_done) break;
        out.release_first_spawn = true;
        out.camera_reset_8001e6c0 = true;                            // 0x80101A70
        for (uint32_t r : {0x8012E7E8u, 0x8012E810u, 0x8012E824u, 0x8012E838u, 0x8012E84Cu, 0x8012E860u}) out.spawn_records.push_back(r);
        begin(ev, p.tb, p.cb); ev.counters.e8 = 1;                   // +8 = 1
        ++ev.state;
        [[fallthrough]];
    case 5:   // 0x801018EC (the overlay 0x80102944 and the shake 0x8012EF00 are presentation)
        if (ev.counters.e8 == 0xFF) { ++ev.state; break; }
        if (in.start_pressed) { ev.state = 6; e.step_06 = 0; out.skipped = true; }
        run_record(ev, out);
        break;
    case 6:   // 0x80101C24
        switch (e.step_06) {
        case 0:
            if (e.byte_05 != 0) { e.area_requested = 1; ++e.step_06; break; }   // + 0x8001D494(0, 1, 0)
            if (!e.byte_07) { e.byte_07 = 1; out.music_8001d854 = 64; }       // + 0x80017C30(10)
            if (in.fade_busy) break;                                          // 0x80098A72 / 0x80098788 / 0x8001D838
            e.area_requested = 1; ++e.step_06;                                // + 0x80017C30(2)
            break;
        case 1:
            out.sound_2ee90 = 342; ev.camera_program = &p.cend; run_record(ev, out);
            out.player_place = true; ++e.step_06;
            break;
        case 2:
            out.create_mech = true; out.player_release = true; out.flag_8009395c = true;   // + 0x80039820
            out.sound_8001a008 = 6; ev.active = false; out.ended = true; out.area_request = e.area_requested;
            break;
        default: break;
        }
        break;
    default: break;
    }
    return out;
}

} // namespace l3
