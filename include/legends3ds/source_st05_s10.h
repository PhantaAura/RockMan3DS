#pragma once
// S10 in ST05 area 1 (docs/research_01516/STAGE_LOADING.md, "S10"): the blue
// tank down -> event 0x0E scene 2 (0x620, source_st05_s9.h) -> area 1 state 2
// starts event 6 (handler 0x801017C4, states 0x8010001C): the key is lost,
// the Servbots retreat, Teisel on the Bonne ship, then Tron's mech. Its end
// requests stage 5 area 1 again at (1024,-1,7136) heading 2048 (0x801028D0)
// and allocates the large actor at (1024,-1,8448) (0x80031498: S11's mech,
// entry 0 of 0x800C3580). The dispatcher sets 0x386 (0x380 + 6).
// Original addresses are identity tokens.
#include "legends3ds/source_st03_event8.h"
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace l3 {

constexpr uint32_t kSt05Event6TimelineA = 0x8012EE28u, kSt05Event6CameraA = 0x8012E874u;   // state 0
constexpr uint32_t kSt05Event6TimelineB = 0x8012EE38u, kSt05Event6CameraB = 0x8012E8E8u;   // after the fade
constexpr uint32_t kSt05Event6CameraEnd = 0x8012EDE0u;                                       // state 6 step 1
constexpr std::array<int16_t,3> kSt05Event6Arrival{{1024, -1, 7136}};   // 0x801028D0 / state 6 step 1
constexpr std::array<int16_t,3> kSt05MechPos{{1024, -1, 8448}};         // state 6 step 2

// Area 1 (0x80106E38) states 2..5 (states 0 / 1: st05_area1_80106e38).
struct St05Area1LateStep {
    bool start_event6 = false;              // flag 0x621, 0x8001DDE4(6)
    bool door_row_14 = false, door_row_15 = false;   // 0x80130A2C / 0x80130A34
    bool event7_unported = false;           // flag 89 + event 7 (after the first Tron fight: not ported)
    std::optional<uint8_t> object_set;      // 0x80105C18(6)
    std::optional<uint16_t> flag_set;
};
template <class FlagFn>
St05Area1LateStep st05_area1_late_80106e38(uint8_t& state_04, FlagFn flag) {
    St05Area1LateStep out;
    switch (state_04) {
    case 2: if (!flag(0x620)) break; out.flag_set = 0x621; out.start_event6 = true; state_04 = 3; break;
    case 3: out.door_row_14 = true; state_04 = 4; break;
    case 4: if (!flag(0x660)) break; out.flag_set = 89; out.event7_unported = true; state_04 = 5; break;
    case 5: out.object_set = 6; out.door_row_15 = true; state_04 = 255; break;
    default: break;
    }
    return out;
}

struct St05Event6Profile {
    bool loaded = false;
    SourceSceneTimeline ta, tb;
    SourceSceneCameraProgram ca, cb, cend;
};
bool bind_st05_event6(const SourceScenePackage& package, St05Event6Profile& out);

struct St05Event6 {
    St03Event8 ev;          // +4 state (St03Event8::state), +5 normal-path count, +6 step, +7 once
    uint8_t byte_05 = 0, step_06 = 0, byte_07 = 0;
    std::optional<uint8_t> area_requested;   // 0x800C356F written at step 0; the loader acts once the event ends
};
struct St05Event6Inputs {
    bool player_ready = false;   // 0x80042238 (state 0)
    bool fade_busy = false;      // 0x8001D838() != 0
    bool fade_done = true;       // 0x8001D878() != 0
    bool start_pressed = false;
};
struct St05Event6Step {
    bool camera_reset_8001e6c0 = false;
    std::vector<uint32_t> spawn_records;     // 0x8001EAE8(record): 0x8012E7FC, then 0x8012E7E8 / E810 / E824 / E838 / E84C / E860
    bool release_first_spawn = false;        // 0x8003187C(+0x28)
    std::optional<uint32_t> record_callback; // the current record's callback this tick (presentation; reported)
    uint32_t record_counter = 0;
    bool fade_out_8001d58c = false;
    bool skipped = false;
    std::optional<uint8_t> area_request;     // 0x801028D0(n): stage 5 area n at kSt05Event6Arrival, heading 2048 (reported with ended)
    std::optional<uint16_t> music_8001d854;  // skip path: 64
    std::optional<uint16_t> sound_2ee90;     // 0x8002EE90(342, 128)
    std::optional<uint16_t> sound_8001a008;  // 6 at the end
    bool player_place = false;               // targets (1024,-1,7136), heading 2048, drawn, +9 += 1, +0xBD |= 0x10
    bool create_mech = false;                // 0x80031498 at kSt05MechPos
    bool player_release = false, ended = false, flag_8009395c = false;
};
St05Event6Step step_st05_event6_801017c4(St05Event6& e, const St05Event6Profile& p, const St05Event6Inputs& in) noexcept;

} // namespace l3
