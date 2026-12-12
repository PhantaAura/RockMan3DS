#include "legends3ds/render/negative_materials.h"
#include "legends3ds/endian_io.h"
#include "legends3ds/l3map.h"
#include "legends3ds/st00_source.h"
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
// Each stage's area setup runs the same sequence before 0x800371A0:
//   lw a0, SELECTOR(area); addiu v0, TABLE; sll a0, 3; jal 0x800371A0; addu a0, v0
// (ST00 0x8010054C..0x80100560, ST03 0x80100778..0x8010078C, identical words
// apart from the two addresses). Rows are 8 bytes: material word (CLUT in the
// high half, atlas tile in the low byte) and the four near-LOD tiles.
struct OverlayProfile {
    const char* name;
    size_t bytes;
    uint32_t crc;
    uint32_t table;     // row table address
    uint32_t selector;  // per-area first row, one word per area
    size_t areas;
};
// Fixed address reconstruction requires the supplied USA overlay; the outer
// owner profile verifies SHA-256, this guard rejects a changed size/CRC.
//   R3_ST00 SHA-256 9490c200edc3a8045af4629e983bed83cab56a9a53b178ac067ea76af3ce413c
//   R3_ST03 SHA-256 9a38cdafb8d22e621f9e5386291348756aa85a7cae62a6d15e502b4e1051abb0
// The other stages' addresses come from the same call sequence (one
// jal 0x800371A0 per overlay; the lui/addiu pair gives TABLE, lui at/lw a0
// gives SELECTOR); areas = the stage's map areas.
constexpr OverlayProfile kProfiles[] = {
    {"ST00", 141056u, 0x46628af1u, 0x8011AD1Cu, 0x8011ADE4u, 5},
    {"ST02",  42616u, 0xa94ce65eu, 0x80106A18u, 0x80106C18u, 4},   // call 0x801001E0
    {"ST03", 117616u, 0x3de25854u, 0x80114D08u, 0x80114F08u, 9},
    {"ST04",  73176u, 0xa254ef62u, 0x8010AD54u, 0x8010AD9Cu, 6},   // call 0x8010041C
    {"ST05", 229572u, 0x418d191bu, 0x8012E2D0u, 0x8012E438u, 5},   // call 0x80100B30
    {"ST06", 179920u, 0x2b6a88bau, 0x80122310u, 0x801224F0u, 6},   // call 0x8010068C
    {"ST09", 125600u, 0x7bbb7718u, 0x8011DC38u, 0x8011DC90u, 9},   // call 0x801005AC
    {"ST0C",  76224u, 0x35e8a9e9u, 0x8010C588u, 0x8010C788u, 4},   // call 0x80100DBC
    {"ST0F",  25024u, 0xbec471dbu, 0x80104D04u, 0x80104D14u, 4},   // call 0x801001E4
};
constexpr uint32_t kBase = 0x80100000u;
}

int main(int argc, char** argv) {
    try {
        if (argc != 3) {
            std::cerr << "usage: l3cook_negative_materials R3_STxx.BIN OUT.l3nm\n";
            return 2;
        }
        const auto overlay = l3::read_file(argv[1]);
        const OverlayProfile* profile = nullptr;
        for (const auto& p : kProfiles)
            if (overlay.size() == p.bytes && l3::crc32(overlay.data(), overlay.size()) == p.crc) profile = &p;
        if (!profile) throw std::runtime_error("unsupported USA stage overlay identity");
        // The rows end where the selector table starts (ST00: 25 rows, ST03: 64).
        const size_t authored_rows = (profile->selector - profile->table) / 8u;
        const auto word_at = [&](uint32_t address) {
            if (address < kBase || address - kBase + 4u > overlay.size())
                throw std::runtime_error("negative material table outside the overlay");
            return l3::rd_u32(overlay.data() + (address - kBase));
        };
        l3::NegativeMaterialTables tables(profile->areas);
        uint32_t known_rows = 0;
        for (size_t area = 0; area < profile->areas; ++area) {
            const uint32_t selector = word_at(profile->selector + uint32_t(area) * 4u);
            // Original 0x800371A0 copies 256 bytes, which also crosses into later
            // tables. Admit only this area's authored rows: up to the next larger
            // selector (areas may share rows: ST03 areas 3..8 all select 48), else
            // the end of the row table.
            uint32_t end = uint32_t(authored_rows);
            for (size_t next = area + 1; next < profile->areas; ++next) {
                const uint32_t s = word_at(profile->selector + uint32_t(next) * 4u);
                if (s > selector) { end = s; break; }
            }
            // 0x800371A0 copies 32 rows: a longer authored run (the last area's,
            // which runs to the end of the table) is seen only through its first 32.
            if (end > selector + 32u) end = selector + 32u;
            if (selector > end || end > authored_rows)
                throw std::runtime_error("negative material selector range invalid");
            for (uint32_t slot = 0; slot < end - selector; ++slot) {
                const uint32_t row = profile->table + (selector + slot) * 8u;
                const uint32_t word = word_at(row);
                auto& binding = tables[area][slot];
                binding.material_word = (word & 0xffff0000u) | 0x1du;
                binding.atlas_tile = static_cast<uint8_t>(word & 0xffu);
                // 0x800BADB4: near-LOD tiles of the first faces (copied to 0x1F800180).
                const uint32_t near = word_at(row + 4u);
                for (size_t i = 0; i < 4; ++i) binding.near_tiles[i] = static_cast<uint8_t>(near >> (8 * i));
                binding.near_known = true;
                binding.known = true;
                ++known_rows;
            }
        }
        const auto cooked = l3::cook_l3negative_materials(tables);
        std::ofstream out(argv[2], std::ios::binary);
        out.write(reinterpret_cast<const char*>(cooked.data()), static_cast<std::streamsize>(cooked.size()));
        if (!out) throw std::runtime_error("failed writing negative material bindings");
        std::cout << "L3NM overlay=" << profile->name << " areas=" << tables.size() << " known_rows=" << known_rows
                  << " unknown_rows=" << tables.size() * 32u - known_rows
                  << " bytes=" << cooked.size() << " status=SOURCE_BACKED_PARTIAL\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "l3cook_negative_materials: " << error.what() << '\n';
        return 1;
    }
}
