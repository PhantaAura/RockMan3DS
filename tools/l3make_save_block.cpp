// Writes a memory-card slot block (0x80065064 layout, check words 0x80065384) for testing
// CONTINUE: the same writer the 3DS uses, on the cooked frontend/option.l3ex excerpt.
//   l3make_save_block option.l3ex out.blk stage area x y z heading life [flags.txt]
// flags.txt: hex story-flag numbers separated by whitespace (stored in the original layout).
#include "legends3ds/source_save_block.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

using namespace l3;

int main(int argc, char** argv) {
    if (argc < 10) { std::fprintf(stderr, "usage: l3make_save_block option.l3ex out.blk stage area x y z heading life [flags.txt]\n"); return 2; }
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const ExeExcerpt exe = load_exe_excerpt(bytes);
    SourceSaveBlockInputs s;
    s.globals_800c1b10[0x50] = uint8_t(std::strtol(argv[3], nullptr, 0));
    s.globals_800c1b10[0x51] = uint8_t(std::strtol(argv[4], nullptr, 0));
    auto w16 = [&](size_t o, int v) { s.player.bytes[o] = uint8_t(v); s.player.bytes[o + 1] = uint8_t(unsigned(v) >> 8); };
    w16(0x14, std::atoi(argv[5])); w16(0x16, std::atoi(argv[6])); w16(0x18, std::atoi(argv[7]));
    w16(0x56, std::atoi(argv[8]));
    const int life = std::atoi(argv[9]); w16(0x6E, life); w16(0xB0, life);
    if (argc > 10) {
        std::ifstream f(argv[10]); std::string tok;
        while (f >> tok) { const unsigned n = unsigned(std::strtoul(tok.c_str(), nullptr, 16));
            if (n < 0x800) s.flags_800be378[n >> 3] = uint8_t(s.flags_800be378[n >> 3] | (0x80u >> (n & 7))); }
    }
    s.seeds = {0x1234, 0x5678, 0x9ABC, 0xDEF0, 0x1357, 0x2468};
    std::array<uint8_t,kSourceSaveBlockBytes> out{};
    if (!build_source_save_block_80065064(exe, s, out)) { std::fprintf(stderr, "excerpt lacks a range\n"); return 1; }
    if (!restore_source_save_block(out.data(), out.size())) { std::fprintf(stderr, "block fails its own checks\n"); return 1; }
    std::FILE* o = std::fopen(argv[2], "wb");
    if (!o || std::fwrite(out.data(), 1, kSourceSaveTransferBytes, o) != kSourceSaveTransferBytes) return 1;
    std::fclose(o);
    std::printf("wrote %s: stage %d area %d life %d\n", argv[2], out[0x194], out[0x195], life);
    return 0;
}
