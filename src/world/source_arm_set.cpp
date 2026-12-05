#include "legends3ds/source_arm_set.h"

namespace l3 {

void source_stage_arm_mode_800b55fe(uint8_t stage, uint8_t area, uint8_t b62,
                                    const SourceArmFlagFn& flag, SourcePlayerLoadout& l) {
    switch (stage) {
    case 0x03:   // R3_ST03 0x801005E8..0x80100710 (area = 0x800C1B61)
        if (b62 == 0) {
            if (area == 1) {
                // 0x8010064C: flag 26 -> 1 (with 0x800C1B89..8B = 3, 1, 0);
                // else flag 3 clear -> 0 (and player +0 |= 3); else unchanged.
                if (flag(26)) l.arm_mode_44e = 1;
                else if (!flag(3)) l.arm_mode_44e = 0;
            } else if (area == 0 || area == 2) {
                l.arm_mode_44e = flag(26) ? 1 : 0;   // 0x80100634
            } else {
                l.arm_mode_44e = 0;
            }
        } else {
            l.arm_mode_44e = (area <= 2) ? 1 : 0;    // 0x801006B0..0x8010070C
        }
        break;
    case 0x04:   // R3_ST04 0x801003B8
    case 0x0F:   // R3_ST0F 0x80100170
        l.arm_mode_44e = 0;
        break;
    case 0x05:   // R3_ST05 0x801009C0..0x80100AB8
        if (area == 0) {
            if (flag(520)) { l.selection_170 = 4; l.selection_171 = 0; l.arm_mode_44e = -1; }
            else if (flag(565)) { l.selection_171 = 1; l.selection_170 = 0; l.arm_mode_44e = -1; }
            else l.arm_mode_44e = 0;
        } else if (area == 1) {
            if (!flag(9)) l.arm_mode_44e = 1;
        }
        break;
    case 0x06:   // R3_ST06 0x801005F0..0x80100614
        l.arm_mode_44e = (b62 == 0 && area == 2) ? 1 : 0;
        break;
    case 0x09:   // R3_ST09 0x80100548
        l.arm_mode_44e = 1;
        break;
    case 0x0C:   // R3_ST0C 0x80100CF4..0x80100D44
        l.arm_mode_44e = (b62 != 0 || flag(26)) ? 1 : 0;
        break;
    default:     // ST00 / ST02: no store
        break;
    }
}

void source_area_entry_loadout_8001f4dc(SourcePlayerLoadout& l) {
    if (l.arm_mode_44e < 0) return;
    if (l.arm_mode_44e == 0) { l.selection_170 = 0; l.selection_171 = 0; return; }
    l.selection_170 = l.weapon_flag_44f ? l.weapon_172 : 0;
    l.selection_171 = l.default_173;
}

} // namespace l3
