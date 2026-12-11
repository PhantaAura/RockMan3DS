#pragma once
// The memory-card save block of USA ROCK_NEO.EXE (docs/research_01516/DATA_MENU.md):
// 0x80065064 fills the 8 KiB block at 0x800B5DB0 (header 0x80064CB8, play-time text
// 0x800679B8 / 0x80067D10, field and region copies), 0x80065384 the check words
// (src/p2/mml_retail_save_v2.c, verified against an oracle-written card).
// Original addresses are identity tokens.
#include "legends3ds/mml_message_window.h"
#include "legends3ds/player_runtime.h"
#include <array>
#include <cstdint>
#include <optional>

namespace l3 {

constexpr size_t kSourceSaveBlockBytes = 0x2000;
constexpr size_t kSourceSaveTransferBytes = 0x1F00;   // the part 0x80065384 checks and the card write covers
// EXE ranges the block needs (cooked into frontend/option.l3ex).
constexpr uint32_t kSaveIcon8008f9bc = 0x8008F9BC;    // 128 bytes -> +0x80
constexpr uint32_t kSaveClut8008fa3c = 0x8008FA3C;    // 32 bytes  -> +0x60
constexpr uint32_t kSaveTitle8008fa64 = 0x8008FA64;   // 64 bytes  -> +0x04 (Shift-JIS, digits patched)
constexpr uint32_t kSaveTimeGlyphs8008d028 = 0x8008D028;   // digit -> message glyph
constexpr uint32_t kSaveSjisDigits80098124 = 0x80098124;   // digit -> Shift-JIS u16

struct SourceSaveBlockInputs {
    uint8_t slot = 0;                                   // gp+0x11A0 (0..4)
    std::array<uint8_t,0x180> globals_800c1b10{};       // 0x800C1B10.. (+0x0C play time, +0x50 stage)
    L3PlayerCompatWork player{};                        // 0x800B51B0 (+0x6E life, +0xB0 max life)
    std::array<uint8_t,0x100> flags_800be378{};
    std::array<uint8_t,0xE00> map_800bd3b8{};           // per-stage table (0x8003B140 updates it first)
    std::array<uint8_t,0xA00> table_800bc9b8{};
    std::array<uint32_t,6> seeds{};                     // 0x80065384: (rand << 16) | rand each
};

// false when the excerpt lacks a needed range.
bool build_source_save_block_80065064(const ExeExcerpt& exe, const SourceSaveBlockInputs& in,
                                      std::array<uint8_t,kSourceSaveBlockBytes>& out);

// The 0x80065384 check words over the first 0x1F00 bytes hold (a block 0x8006689C accepts).
bool source_save_block_valid(const uint8_t* block, size_t size);

// What a loaded block puts back (CONTINUE: title state 5 -> 0x800665FC(0) load mode ->
// 0x80065E08 accepts the block -> 0x800C1B92 |= 1 -> main 0x80015634 with "from save"):
//   0x80065AA8  the 0x800C1B10 fields and the stage request 0x800C3558 (position, heading,
//               stage/area, mode 0x800C3570 = 2, 0x800C356D = 0);
//   0x8003BE6C  (via 0x8003BE40) the player work: life AND max life = block +0x1CE, parts,
//               weapons, +0x44C.., +0x450.., regions +0x454/+0x474/+0x4F4;
//   0x8001D8C0  flags 0x800BE378 (block +0x380), 0x8003B278 the per-stage table 0x800BD3B8
//               (+0x480), 0x8005DBB4 0x800BC9B8 (+0x1280), 0x80067E6C 0x800C1B94 (+0x1D40).
// Every copy is the inverse of the matching 0x80065064 copy.
struct SourceSaveRestore {
    std::array<uint8_t,0x180> globals_800c1b10{};       // fields 0x80065AA8 / 0x80067E6C write; others 0
    std::array<uint8_t,0x100> flags_800be378{};
    std::array<uint8_t,0xE00> map_800bd3b8{};
    std::array<uint8_t,0xA00> table_800bc9b8{};
    // Stage request 0x800C3558 (0x80065AA8): stage +0x16 / area +0x17, position +0x08..+0x0F
    // (block +0x1C0, 8 bytes: x, y, z, pad), heading +0x12, mode +0x18 = 2, +0x15 = 0.
    uint8_t stage_800c356e = 0, area_800c356f = 0, mode_800c3570 = 2;
    std::array<int16_t,3> position_800c3560{};
    uint16_t heading_800c356a = 0;
    uint16_t life_max_b0 = 0;                            // block +0x1CE (0x8003BE6C: life = max life)
};
// nullopt when 0x80065E08 would reject the block (check words) or it is short.
std::optional<SourceSaveRestore> restore_source_save_block(const uint8_t* block, size_t size);
// 0x8003BE6C's from-save stores onto the player work (life = max life = block +0x1CE).
void restore_source_save_player_8003be6c(const uint8_t* block, L3PlayerCompatWork& player);
// Story flags between the block's layout (0x8001DA58: flag n is bit 0x80 >> (n & 7) of
// byte n >> 3) and the runtime's (bit 1 << (n & 7)). The same per-byte bit reversal both ways.
uint8_t source_flag_byte_layout_swap(uint8_t byte) noexcept;

} // namespace l3
