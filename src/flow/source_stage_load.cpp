#include "legends3ds/source_stage_load.h"
#include "legends3ds/source_save_block.h"
#include <cstdio>

namespace l3 {

SourceStageRequest source_stage_request_from_lanes(const std::array<uint8_t,18>& raw,
                                                   uint32_t source_function, uint64_t generation) noexcept {
    const auto s16 = [&](size_t at) { return int16_t(uint16_t(raw[at] | (uint16_t(raw[at + 1]) << 8))); };
    SourceStageRequest r;
    r.stage = raw[14]; r.area = raw[15];
    r.spawn = {s16(0), s16(2), s16(4)};
    r.heading = uint16_t(s16(10));
    r.source_function = source_function; r.generation = generation;
    return r;
}

SourceStageArrival source_stage_arrival(const SourceStageRequest& request) noexcept {
    SourceStageArrival a;
    a.stage = request.stage; a.area = request.area;
    a.position = request.spawn;
    a.heading = request.heading;
    return a;
}

std::string stage_asset_path(uint8_t stage, const std::string& rel) {
    if (stage == 0) return rel;
    static constexpr const char* hex = "0123456789abcdef";
    std::string dir = "stages/st";
    dir += hex[stage >> 4]; dir += hex[stage & 15]; dir += '/';
    static const std::pair<const char*, const char*> renamed[] = {
        {"st00.l3map", "map.l3map"}, {"st00.l3render", "render.l3render"},
        {"st00.l3init", "init.l3init"}, {"st00.l3flow", "flow.l3flow"},
        {"st00.l3nm", "negative.l3nm"},
    };
    for (const auto& [from, to] : renamed) if (rel == from) return dir + to;
    return dir + rel;
}

std::optional<SourceStageArrival> parse_diagnostic_stage_boot(const std::string& text) noexcept {
    unsigned stage = 0, area = 0, heading = 0; long x = 0, y = 0, z = 0; char extra = 0;
    const int n = std::sscanf(text.c_str(), " stage %u area %u %ld %ld %ld %u %c", &stage, &area, &x, &y, &z, &heading, &extra);
    if (n != 2 && n != 6) return std::nullopt;
    if (stage == 0 || stage > 99 || area > 15 || heading > 4095) return std::nullopt;
    for (const long v : {x, y, z}) if (v < -32768 || v > 32767) return std::nullopt;
    SourceStageArrival a;
    a.stage = uint8_t(stage); a.area = uint8_t(area);
    a.position = {{int16_t(x), int16_t(y), int16_t(z)}}; a.heading = uint16_t(heading);
    return a;
}

SourceStageCarry diagnostic_stage_boot_carry() noexcept {
    SourceStageCarry c;
    c.hp = 80; c.hp_max = 80;
    c.player_00 = 3; c.player_06 = 3;
    return c;
}

SourceContinue source_continue_from_save(const SourceSaveRestore& r) noexcept {
    SourceContinue out;
    for (size_t i = 0; i < out.carry.story_flags.size() && i < r.flags_800be378.size(); ++i)
        out.carry.story_flags[i] = source_flag_byte_layout_swap(r.flags_800be378[i]);
    out.carry.hp = r.life_max_b0; out.carry.hp_max = r.life_max_b0;
    const uint8_t* c = r.globals_800c1b10.data();
    out.carry.frames = uint32_t(c[0x0C]) | uint32_t(c[0x0D]) << 8 | uint32_t(c[0x0E]) << 16 | uint32_t(c[0x0F]) << 24;
    out.carry.money_800c1b2c = int32_t(uint32_t(c[0x1C]) | uint32_t(c[0x1D]) << 8 | uint32_t(c[0x1E]) << 16 | uint32_t(c[0x1F]) << 24);
    out.carry.byte_800c1b92 = 1;
    out.carry.player_00 = 0; out.carry.player_06 = 0;   // fresh player work (0x8003BE6C)
    out.arrival.stage = r.stage_800c356e; out.arrival.area = r.area_800c356f;
    out.arrival.position = r.position_800c3560; out.arrival.heading = r.heading_800c356a;
    return out;
}

}
