// ST04 area setup 0x80100268: door 1's destination area (0x8010AABB) and door
// 7's destination stage (0x8010AAA2). Oracle RAM: m3_28 (the attack, flag 6)
// has area 1 at 0x8010AABB; m3_06 and m3_15 have 0.
#include "legends3ds/source_st04.h"
#include <cstdio>
#include <set>

using namespace l3;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static St00AuxRecord rec(int16_t id, uint8_t stage, uint8_t area) {
    St00AuxRecord r; r.halfwords[0] = id; r.raw[0] = uint8_t(id); r.raw[1] = uint8_t(uint16_t(id) >> 8);
    r.raw[6] = stage; r.raw[7] = area; r.halfwords[3] = int16_t(stage | (area << 8)); return r;
}

int main() {
    // Area 0's list as cooked: 7 (ST03 area 2), 1 (ST05 area 0), 2 (shop 1), sentinel.
    const auto make = [] { St00AuxList a; a.records = {rec(7, 3, 2), rec(1, 5, 0), rec(2, 4, 1), rec(-1, 0, 0)}; return a; };
    std::set<uint16_t> flags;
    const auto flag = [&](uint16_t f) { return flags.count(f) != 0; };
    {   // Before the attack: unchanged.
        auto a = make(); st04_area_setup_doors_80100268(a, 0, 0, flag);
        CHECK(a.records[1].raw[6] == 5 && a.records[1].raw[7] == 0);
        CHECK(a.records[0].raw[6] == 3 && a.records[0].raw[7] == 2);
    }
    {   // Flag 6 (scene 4 end): the gate leads to ST05 area 1.
        flags = {6}; auto a = make(); st04_area_setup_doors_80100268(a, 0, 0, flag);
        CHECK(a.records[1].raw[7] == 1 && a.records[1].halfwords[3] == int16_t(5 | (1 << 8)));
        CHECK(a.records[2].raw[7] == 1);   // other doors untouched
        // Flag 44 as well: back to area 0 (the store is written both ways).
        flags = {6, 44}; st04_area_setup_doors_80100268(a, 0, 0, flag);
        CHECK(a.records[1].raw[7] == 0);
    }
    {   // 0x800C1B62 >= 7: door 7 leads to stage 27.
        flags.clear(); auto a = make(); st04_area_setup_doors_80100268(a, 0, 7, flag);
        CHECK(a.records[0].raw[6] == 27 && a.records[0].halfwords[3] == int16_t(27 | (2 << 8)));
        st04_area_setup_doors_80100268(a, 0, 6, flag); CHECK(a.records[0].raw[6] == 3);
    }
    {   // Other areas: nothing.
        flags = {6}; auto a = make(); st04_area_setup_doors_80100268(a, 1, 7, flag);
        CHECK(a.records[1].raw[7] == 0 && a.records[0].raw[6] == 3);
    }
    if (failures == 0) std::puts("test_source_st04_doors OK");
    return failures == 0 ? 0 : 1;
}
