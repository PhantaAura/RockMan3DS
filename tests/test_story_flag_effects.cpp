// The original story-flag setter 0x8001DA8C writes more than the one bit. The
// expected table below was produced by running the setter's own instructions
// (0x8001DA8C..0x8001DCCC of the EXE) for every flag 0..0x7FF in a small MIPS
// interpreter; the junk-shop reward (0x558 -> 0x5D8) is the case the story needs.
#include "legends3ds/runtime_session.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace l3;

namespace {
int failures = 0;
void require(bool ok, const char* what) { if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); ++failures; } }

std::vector<uint16_t> sets_of(uint16_t f) {
    const auto fx = source_story_flag_set_effects_8001da8c(f);
    return std::vector<uint16_t>(fx.set.begin(), fx.set.begin() + fx.set_count);
}
std::vector<uint16_t> clears_of(uint16_t f) {
    const auto fx = source_story_flag_set_effects_8001da8c(f);
    return std::vector<uint16_t>(fx.clear.begin(), fx.clear.begin() + fx.clear_count);
}
RuntimeSession make_session() {
    RuntimeMap map;
    RuntimeMapArea a; a.start_x = 63; a.start_z = 63; a.width = 2; a.height = 2; a.cell_count = 4; map.areas.push_back(a);
    map.cells.assign(4, int16_t(-32768));
    TutorialRuntimeArea runtime; L3QolSettings settings{}; l3_qol_settings_defaults(&settings);
    return RuntimeSession(std::move(map), std::move(runtime), {}, settings);
}
} // namespace

int main() {
    // Mirror (+0x80) ranges: 0x500..0x51F, 0x540..0x543, 0x558..0x57F.
    for (uint16_t f = 0; f < 0x800; ++f) {
        const bool mirror = (f >= 0x500 && f <= 0x51F) || (f >= 0x540 && f <= 0x543) || (f >= 0x558 && f <= 0x57F);
        const auto s = sets_of(f);
        if (mirror) require(s.size() == 1 && s[0] == f + 0x80 && clears_of(f).empty(), "mirror range");
        else if (f != 0x2A && f != 0x51 && f != 0x528 && f != 0x53A && f != 0x53B && f != 0x53C)
            require(s.empty() && clears_of(f).empty(), "no side effect outside the listed flags");
    }
    require(sets_of(0x558) == std::vector<uint16_t>{0x5D8}, "the Mine Parts Kit (0x558) also sets 0x5D8");
    require(sets_of(0x520).empty() && sets_of(0x52A).empty() && sets_of(0x544).empty() && sets_of(0x557).empty() &&
            sets_of(0x580).empty(), "0x520..0x53F (but 0x528/0x53A..C), 0x544..0x557 and >= 0x580 have none");
    require(sets_of(0x528) == std::vector<uint16_t>({0x582, 0x583, 0x584, 0x585, 0x586, 0x587, 0x5C1, 0x5C2}), "0x528");
    require(sets_of(0x53A) == std::vector<uint16_t>{0x5BB} && clears_of(0x53A) == std::vector<uint16_t>{0x5BA}, "0x53A");
    require(sets_of(0x53B) == std::vector<uint16_t>{0x5BC} && clears_of(0x53B) == std::vector<uint16_t>{0x5BB}, "0x53B");
    require(sets_of(0x53C).empty() && clears_of(0x53C) == std::vector<uint16_t>{0x5BC}, "0x53C");
    require(sets_of(0x2A) == std::vector<uint16_t>({0x580, 0x581, 0x5C3}), "0x2A");
    require(sets_of(0x51) == std::vector<uint16_t>({0x5BA, 0x588, 0x589}), "0x51");

    // Through the session: a set has the effects, a clear does not undo them.
    auto s = make_session();
    s.set_story_flag(0x558, true);
    require(s.story_flag(0x558) && s.story_flag(0x5D8), "set 0x558 also sets 0x5D8");
    s.set_story_flag(0x558, false);
    require(!s.story_flag(0x558) && s.story_flag(0x5D8), "clearing 0x558 leaves 0x5D8 (the workshop clears both explicitly)");
    s.set_story_flag(0x5D8, false);
    require(!s.story_flag(0x5D8), "0x5D8 can be cleared on its own");
    s.set_story_flag(0x5BA, true);
    s.set_story_flag(0x53A, true);
    require(s.story_flag(0x53A) && !s.story_flag(0x5BA) && s.story_flag(0x5BB), "0x53A: clears 0x5BA, sets 0x5BB");
    s.set_story_flag(0x52A, true);
    require(s.story_flag(0x52A) && !s.story_flag(0x5AA), "the Citizen's Card (0x52A) has no mirror");
    if (failures) return EXIT_FAILURE;
    std::puts("story_flag_effects: ok");
    return 0;
}
