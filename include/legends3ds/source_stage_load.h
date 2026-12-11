#pragma once
// Stage loading beyond ST00 (docs/research_01516/STAGE_LOADING.md).
//
// The original changes stage when a hand-off writes 0x800C356C = 2 with a
// stage byte 356E that differs from the current stage 0x800C1B60 (ST00
// event 2: 356E = 2, 356F = 0, 3560..3565 = 0, 356A = 0). The stage loader
// then reloads the stage overlay, map and area set, sets 0x800C1B60/61 to the
// requested stage/area and spawns the player through 0x80015EE8 at the
// transition lanes. Story flags, life and the statistics selector live in
// globals the loader does not touch, so they survive the load.
//
// The port mirrors this by rebuilding the whole RuntimeSession (and the 3DS
// renderer resources) from the new stage's cooked data and carrying that
// state across. The main-phase bytes the original passes through on the way
// (0x800C1B10/11) are not traced; only the in-game value 03 02 is observed.
#include "legends3ds/save_state.h"
#include "legends3ds/source_event_pipeline.h"
#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace l3 {

// One stage-change request, read from the 0x800C3560.. transition lanes.
struct SourceStageRequest {
    uint8_t stage = 0;                 // 356E
    uint8_t area = 0;                  // 356F
    std::array<int16_t,3> spawn{};     // 3560..3565
    uint16_t heading = 0;              // 356A..356B
    uint32_t source_function = 0;      // the event handler that wrote the lanes
    uint64_t generation = 0;
};

// The 0x800C3560.. lanes as the post-win hand-off records them (raw[0..5]
// xyz, raw[10..11] heading, raw[14] stage, raw[15] area).
SourceStageRequest source_stage_request_from_lanes(const std::array<uint8_t,18>& raw,
                                                   uint32_t source_function, uint64_t generation) noexcept;

// What the stage loader leaves alone.
struct SourceStageCarry {
    std::array<uint8_t,kL3StoryFlagBytes> story_flags{};
    uint16_t hp = 0, hp_max = 0;
    uint32_t frames = 0;
    std::optional<uint8_t> stats_selector;
    uint8_t player_00 = 0, player_06 = 0;   // player +0 / +6, kept across the load
    // 0x800C1B92: the stage loader passes bit 0 to 0x8001D928. Its three
    // writers (0x80013460, 0x800135B8, 0x80013C7C) store 0 or 0x80, so the
    // stage-local flags are cleared on every stage load in normal play.
    uint8_t byte_800c1b92 = 0;
    // 0x800C1B2C money: an EXE global, so it persists across a stage load.
    std::optional<int32_t> money_800c1b2c;
};

// 0x8001D928(keep), called by the stage loader 0x8001F23C (from the main
// loop's load phase 0x80015804) with keep = byte 0x800C1B92 & 1. keep == 0
// zeroes the 16 words at 0x800BE438 (the flag bank 0x800BE378 + 0xC0):
// story flags 0x600..0x7FF (the door-lock bits 0x7C0..0x7FF are re-applied
// by each stage's area set-up). It then zeroes 0x800C4C48 and 0x80098AF8,
// 0x80098AFC, 0x80098B00, which the runtime's stage reload already starts
// fresh. Flags use the runtime's byte layout (bit n in byte n >> 3).
inline void source_stage_flag_clear_8001d928(std::array<uint8_t,kL3StoryFlagBytes>& flags, uint8_t byte_800c1b92) noexcept {
    if (byte_800c1b92 & 1u) return;
    for (size_t i = 0x600u >> 3; i < (0x800u >> 3) && i < flags.size(); ++i) flags[i] = 0;
}

// Where the player starts in the new stage (0x80015EE8 with the lanes).
struct SourceStageArrival {
    uint8_t stage = 0, area = 0;       // 0x800C1B60 / 0x800C1B61 after the load
    std::array<int16_t,3> position{};
    uint16_t heading = 0;
};
SourceStageArrival source_stage_arrival(const SourceStageRequest& request) noexcept;

// CONTINUE (title state 5 -> load -> main 0x80015634 "from save"): the stage request
// 0x80065AA8 writes (saved stage/area/position/heading, mode 2) and what the loads keep:
// flags 0x8001D8C0 (runtime layout), life = max life (0x8003BE6C), play time 0x800C1B1C,
// money 0x800C1B2C, and 0x800C1B92 bit 0 set (0x80067768), so 0x8001D928 keeps 0x600..0x7FF.
struct SourceContinue { SourceStageCarry carry; SourceStageArrival arrival; };
struct SourceSaveRestore;
SourceContinue source_continue_from_save(const SourceSaveRestore& restore) noexcept;

// DIAGNOSTIC stage boot (diagnostic_stage_01516.txt), for testing stages past
// ST00 without playing to them: "stage S area A" with an optional
// "x y z heading". Boot then loads stage S as a stage request would, with a
// fresh session's state (no carry: story flags, life and the visit byte are
// defaults, not what the original would hold). Not original behaviour.
std::optional<SourceStageArrival> parse_diagnostic_stage_boot(const std::string& text) noexcept;

// The carry a diagnostic stage boot applies: life 80/80 and player +0 = +6 = 3,
// the values the psxrecomp oracle holds at every ST03..ST05 save (m3_26..m3_32).
// +0 bit 0 is what lets the event release 0x80042314 return the player to
// state 1; a fresh work (+0 = 0) left +8 = 3 after the first event, which keeps
// the player's hit proxy (+8 == 1) closed. Story flags stay empty (the
// diagnostic flag file sets them). DIAGNOSTIC, values VERIFIED from the oracle.
SourceStageCarry diagnostic_stage_boot_carry() noexcept;

// Cooked-pack layout: ST00 lives at the pack root (historic names st00.*);
// every other stage under stages/stNN/ with generic names (map.l3map,
// render.l3render, init.l3init, flow.l3flow); ebd/ and materials/ keep their
// relative names. Returns the path relative to the pack root.
std::string stage_asset_path(uint8_t stage, const std::string& st00_relative);

} // namespace l3
