#pragma once
// Player arm set per area: the stage overlays' area-setup writes to
// 0x800B55FE (player +0x44E), the area-entry rule 0x8001F4DC inside
// 0x8001F3C8, and the renderer's set choice 0x8002786C.
// SOURCE_BACKED_PARTIAL: decoded from the instructions of ROCK_NEO.EXE and the
// R3_STxx.BIN overlays; values measured on the psxrecomp oracle (US disc):
// 0x800B55FE = 1 in ST00/ST02/ST09, 0 in ST03/ST04/ST0C (BUSTER_ARM_MESH_SET.md).
#include <cstdint>
#include <functional>

namespace l3 {

// Player work bytes the rule reads and writes.
struct SourcePlayerLoadout {
    uint8_t selection_170 = 0;   // +0x170
    uint8_t selection_171 = 1;   // +0x171
    uint8_t weapon_172 = 0;      // +0x172 (special weapon)
    uint8_t default_173 = 1;     // +0x173 (0x8003BF70: 1 on a new game)
    int8_t arm_mode_44e = 1;     // +0x44E = 0x800B55FE (tutorial value MEASURED; its writer before ST00 is UNKNOWN)
    uint8_t weapon_flag_44f = 0; // +0x44F = 0x800B55FF
};

using SourceArmFlagFn = std::function<bool(uint16_t)>;

// The stage overlay's area-setup store to 0x800B55FE (called through
// 0x80089790[stage] from 0x8001F3C8, before 0x8001F4DC). Stages without a
// store (ST00, ST02, unknown) leave it unchanged. ST05 area 0 also writes
// +0x170/+0x171 directly (and 0x800B55FE = -1 so the rule keeps them).
// byte_800c1b62: the stage's scenario row (the port uses 0, CANDIDATE).
void source_stage_arm_mode_800b55fe(uint8_t stage, uint8_t area, uint8_t byte_800c1b62,
                                    const SourceArmFlagFn& flag, SourcePlayerLoadout& loadout);

// 0x8001F4DC..0x8001F524: +0x44E < 0 keeps +0x170/+0x171; 0 clears both;
// > 0 sets +0x171 = +0x173 and +0x170 = (+0x44F ? +0x172 : 0).
void source_area_entry_loadout_8001f4dc(SourcePlayerLoadout& loadout);

// 0x8002786C: set = +0x171 == 0 ? 0 : (+0x170 == 0 ? 2 : 1).
inline uint8_t source_player_mesh_set_8002786c(const SourcePlayerLoadout& l) {
    return l.selection_171 == 0 ? 0 : (l.selection_170 == 0 ? 2 : 1);
}

// Both steps of 0x8001F3C8 for one area entry; returns the new mesh set.
inline uint8_t source_area_entry_arm_set(uint8_t stage, uint8_t area, uint8_t byte_800c1b62,
                                         const SourceArmFlagFn& flag, SourcePlayerLoadout& loadout) {
    source_stage_arm_mode_800b55fe(stage, area, byte_800c1b62, flag, loadout);
    source_area_entry_loadout_8001f4dc(loadout);
    return source_player_mesh_set_8002786c(loadout);
}

} // namespace l3
