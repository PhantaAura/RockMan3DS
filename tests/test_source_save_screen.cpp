// The save/slot screen 0x800665FC in load mode (a0 = 0, the title's CONTINUE) on an
// authored excerpt (tables at their original addresses, empty message bytes). The window
// result word 0x80098A58 is set before each update, as the windows would leave it.
#include "legends3ds/source_save_screen.h"
#include <cassert>
#include <iostream>

using namespace l3;

namespace {
ExeExcerpt authored() {
    ExeExcerpt e;
    auto range = [&](uint32_t a, size_t n, uint8_t fill) { ExeExcerpt::Range r; r.addr = a; r.bytes.assign(n, fill); e.ranges.push_back(r); };
    range(kMsgGlyphWidths8008ae7c, 132, 8);
    range(kMsgClutTable80097f30, 0x60, 0x40);
    {   // Every message id points at one small window script (0x95 ends it).
        ExeExcerpt::Range t; t.addr = kMsgTable8008cacc; t.bytes.assign(4 * 0xE4, 0);
        for (size_t i = 0; i < 0xE4; ++i) for (int k = 0; k < 4; ++k) t.bytes[4 * i + size_t(k)] = uint8_t(0x8008B060u >> (8 * k));
        e.ranges.push_back(t);
    }
    {   // List name / time pointers (0x8008D168, 0x8008D184): 6 rows each, into spare bytes.
        ExeExcerpt::Range t; t.addr = 0x8008D168; t.bytes.assign(0x38, 0);
        for (size_t i = 0; i < 14; ++i) { const uint32_t a = 0x8008B400u + 0x20u * uint32_t(i);
            for (int k = 0; k < 4; ++k) t.bytes[4 * i + size_t(k)] = uint8_t(a >> (8 * k)); }
        e.ranges.push_back(t);
    }
    range(kMsgOptionTable8008d0d4, 4 * 8, 0);
    {   ExeExcerpt::Range m; m.addr = 0x8008B05C; m.bytes.assign(0x620, 0);
        const uint8_t help[] = {0xA1, 0x8A, 0x00, 0x00, 0x8C, 0x16, 0x00, 0xBC, 0x00, 0x17, 0x02, 0x15, 0x8A, 0x01, 0x00, 0x95};
        for (size_t i = 0; i < sizeof help; ++i) m.bytes[4 + i] = help[i];
        e.ranges.push_back(m);
    }
    range(0x8008CE94, 13 * 32, 0x41);   // stage names
    range(0x80097FAC, 0x60, 0x20);      // "No data!" / broken / empty time
    range(0x8008D028, 10, 0x50);
    range(kMsgFrameColors80097f6c, 0x40, 0);
    range(kOptionMessage8008b69c, 0x40, 0);
    ExeExcerpt::Range decor; decor.addr = kMsgDecorParam8008af18; decor.bytes = {0, 0xFF, 1, 0, 1, 0xFF, 0xFF, 0xFF, 1}; e.ranges.push_back(decor);
    return e;
}
SourceSaveScreen::Tick run(SourceSaveScreen& s, uint32_t flags) { s.windows().flags_80098a58 = flags; return s.tick(0, 0); }
}

int main() {
    std::array<SaveSlotRecord,5> slots{};
    slots[0].status = 0; slots[0].stage = 3;   // valid
    slots[1].status = 2;                       // empty
    {   // CONTINUE: card 1 -> list -> slot 1 -> Yes -> "Loading..." -> read -> complete -> close.
        SourceSaveScreen s(authored());
        s.begin(slots, true);
        assert(s.load_mode() && s.windows().save_mode_80098912 == 0);
        run(s, 0);                                     // sub 0 opens the load windows
        assert(s.sub() == 0 && s.step() == 1);
        run(s, 0x40000000u | 0);                       // Memory card 1
        assert(s.sub() == 1);
        for (int i = 0; i < 20 && s.sub() == 1; ++i) run(s, 0);
        assert(s.sub() == 5);
        run(s, 0); assert(s.step() == 1);
        auto t = run(s, 0x40000000u | 1);              // slot 2 is empty: refused in load mode
        assert(s.step() == 1 && !t.frame.sounds.empty() && t.frame.sounds.front()[0] == 0x83);
        t = run(s, 0x40000000u | 0);                   // slot 1
        assert(s.step() == 2 && t.frame.sounds.front()[0] == 0x82);
        run(s, 0x40000000u | 0);                       // Yes -> step 10
        assert(s.step() == 10);
        std::optional<uint8_t> asked;
        for (int i = 0; i < 20 && !asked; ++i) { auto u = run(s, 0); asked = u.read_slot; }
        assert(asked && *asked == 0);
        s.read_result(0);
        run(s, 0); assert(s.step() == 11);
        t = run(s, 0); assert(!t.done);
        t = run(s, 0x80000000u);                       // the "complete" window closed
        assert(t.done && t.loaded);
    }
    {   // A block 0x80065E08 rejects reads as failed and goes back to the card choice.
        SourceSaveScreen s(authored());
        s.begin(slots, true);
        run(s, 0); run(s, 0x40000000u);
        for (int i = 0; i < 20 && s.sub() == 1; ++i) run(s, 0);
        run(s, 0); run(s, 0x40000000u); run(s, 0x40000000u);
        std::optional<uint8_t> asked;
        for (int i = 0; i < 20 && !asked; ++i) asked = run(s, 0).read_slot;
        s.read_result(3);
        run(s, 0); assert(s.step() == 4);
        run(s, 0x80000u); assert(s.sub() == 0 && s.step() == 0);
    }
    {   // Save mode still takes an empty slot (status 2 < 3).
        SourceSaveScreen s(authored());
        s.begin(slots, false);
        run(s, 0); run(s, 0x40000000u);
        for (int i = 0; i < 20 && s.sub() == 1; ++i) run(s, 0);
        run(s, 0);
        run(s, 0x40000000u | 1); assert(s.step() == 2);
    }
    std::cout << "PASS: save screen 0x800665FC load mode (CONTINUE) and save mode slot rule\n";
}
