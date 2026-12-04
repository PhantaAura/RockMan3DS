// 0x800B55FE stage writes + 0x8001F4DC + 0x8002786C. Expected sets match the
// psxrecomp oracle (US disc) reads: ST00/ST02/ST09 set 2 (Buster left arm),
// ST03/ST04/ST0C set 0 (plain arms) with flag 26 clear.
#include "legends3ds/source_arm_set.h"
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
void require(bool b, const char* s) { if (!b) throw std::runtime_error(s); }
struct Flags {
    std::set<uint16_t> on;
    l3::SourceArmFlagFn fn() const { return [this](uint16_t f) { return on.count(f) != 0; }; }
};
uint8_t enter(l3::SourcePlayerLoadout& l, uint8_t stage, uint8_t area, const Flags& f, uint8_t b62 = 0) {
    return l3::source_area_entry_arm_set(stage, area, b62, f.fn(), l);
}
}

int main() {
    try {
        Flags none; Flags f3; f3.on = {3};
        l3::SourcePlayerLoadout l;   // tutorial: +0x44E = 1, +0x173 = 1
        require(enter(l, 0x00, 1, none) == 2, "ST00 keeps the Buster set");
        require(enter(l, 0x02, 0, none) == 2, "ST02 has no store: Buster set");
        // Oracle m3_01: ST03 area 1, flag 3 set, flag 26 clear -> 0x800B55FE unchanged?
        // The store happens on the way in from ST02 (area 0/2 store 0 first);
        // area 1 with flag 3 set keeps the previous value.
        require(enter(l, 0x03, 0, f3) == 0 && l.arm_mode_44e == 0, "ST03 area 0 without flag 26: plain arms");
        require(enter(l, 0x03, 1, f3) == 0 && l.selection_171 == 0 && l.selection_170 == 0, "ST03 area 1: plain arms");
        require(enter(l, 0x04, 0, f3) == 0, "ST04: plain arms");
        require(enter(l, 0x0C, 0, f3) == 0, "ST0C without flag 26: plain arms");
        require(enter(l, 0x09, 0, f3) == 2 && l.selection_171 == 1, "ST09 ruin: Buster set again");
        // ST03 area 1, neither flag: stores 0.
        l3::SourcePlayerLoadout fresh;
        require(enter(fresh, 0x03, 1, none) == 0, "ST03 area 1 without flag 3 stores 0");
        Flags f26; f26.on = {3, 26};
        require(enter(fresh, 0x03, 2, f26) == 2, "ST03 area 2 with flag 26: Buster set");
        require(enter(fresh, 0x0C, 0, f26) == 2, "ST0C with flag 26: Buster set");
        require(enter(fresh, 0x03, 3, f26) == 0, "ST03 area 3+: plain arms");
        // ST05 area 0 writes +0x170/+0x171 directly and +0x44E = -1 (rule keeps them).
        Flags f520; f520.on = {520};
        require(enter(fresh, 0x05, 0, f520) == 0 && fresh.selection_170 == 4 && fresh.arm_mode_44e == -1, "ST05 flag 520");
        Flags f565; f565.on = {565};
        require(enter(fresh, 0x05, 0, f565) == 2 && fresh.selection_171 == 1, "ST05 flag 565");
        require(enter(fresh, 0x05, 1, none) == 2, "ST05 area 1 without flag 9 stores 1");
        require(enter(fresh, 0x06, 2, none) == 2 && enter(fresh, 0x06, 1, none) == 0, "ST06 area 2 only");
        require(enter(fresh, 0x0F, 0, none) == 0, "ST0F stores 0");
        // Special weapon: +0x44F set -> +0x170 = +0x172 -> set 1.
        l3::SourcePlayerLoadout w; w.weapon_flag_44f = 1; w.weapon_172 = 3;
        require(enter(w, 0x09, 0, none) == 1, "special weapon arm set 1");
        std::cout << "source_arm_set: ok\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
