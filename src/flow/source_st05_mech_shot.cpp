#include "legends3ds/source_st05_mech_shot.h"
#include "legends3ds/reference_tables.h"

namespace l3 {

namespace {
uint32_t isqrt(uint32_t v) noexcept {   // CANDIDATE: 0x8007A578 as an exact integer sqrt
    uint32_t r = 0, b = 1u << 30;
    while (b > v) b >>= 2;
    while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
    return r;
}
int32_t div0(int32_t a, int32_t b) noexcept { return b ? a / b : 0; }   // the MIPS break never fires here
} // namespace

void source_launch_80030ee8(St05ItemShot& s, const std::array<int16_t,3>& t, int16_t speed) noexcept {
    const int32_t dx = t[0] - s.pos_14[0], dy = t[1] - s.pos_14[1], dz = t[2] - s.pos_14[2];
    const int32_t d = int32_t(isqrt(uint32_t(dx * dx) + uint32_t(dy * dy) + uint32_t(dz * dz)));
    s.vel_44 = {}; s.ticks_4a = 0;
    if (d) {
        s.vel_44 = {{int16_t(div0((speed * dx) << 8, d)), int16_t(div0((speed * dy) << 8, d)), int16_t(div0((speed * dz) << 8, d))}};
        s.ticks_4a = int16_t(div0(d, speed));
    }
    s.acc_4c = {};
}

void source_launch_80030934(St05ItemShot& s, const std::array<int16_t,3>& t, int16_t speed, int16_t range) noexcept {
    constexpr int32_t g = 256;   // 0x80030934's stack argument
    const int32_t dx = t[0] - s.pos_14[0], dy = t[1] - s.pos_14[1], dz = t[2] - s.pos_14[2];
    const int32_t d3 = int32_t(isqrt(uint32_t(dx * dx) + uint32_t(dy * dy) + uint32_t(dz * dz)));
    int32_t h = int32_t(isqrt(uint32_t(dx * dx) + uint32_t(dz * dz)));
    if (range != 0 && h >= range) h = range;
    s.vel_44 = {}; s.ticks_4a = 0;
    if (d3 && speed) {
        const int32_t vx = div0((speed * dx) << 8, d3);
        const int32_t vy = h ? div0(speed * (dy << 8), h) - div0(g * (h >> 1), speed) : speed * (dy << 8);
        const int32_t vz = div0((speed * dz) << 8, d3);
        s.vel_44 = {{int16_t(vx), int16_t(vy), int16_t(vz)}};
        s.ticks_4a = int16_t(div0(d3, speed));
    }
    s.acc_4c = {{0, int16_t(g), 0}};   // 0x80030968: +0x4C = 0, +0x4E = 256, +0x50 = 0
}

St05ItemShot make_st05_mech_shot(const St05MechShot& req) noexcept {
    St05ItemShot s;
    s.live = true; s.state_08 = 0; s.type_0f = req.type_0f;
    s.pos_14 = req.start;
    for (size_t a = 0; a < 3; ++a) s.fixed_1c[a] = int32_t(uint32_t(uint16_t(req.start[a])) << 16);
    if (req.launch_934) source_launch_80030934(s, req.aim, req.a2, int16_t(req.a3));
    else source_launch_80030ee8(s, req.aim, req.a2);
    return s;
}

St05ItemShotTick step_st05_item_shot(St05ItemShot& s, uint32_t hit_bc, bool wall) noexcept {
    St05ItemShotTick out;
    if (!s.live) return out;
    switch (s.state_08) {
    case 0:   // 0x80120560
        s.spin_9a = 0;
        if (s.type_0f & 2u) { s.radius_98 = 16; s.damage_0e = 8; }
        else { s.radius_98 = 32; s.damage_0e = (s.type_0f & 16u) ? 32 : 4; }
        s.life_0b = (s.type_0f & 32u) ? 75 : 240;
        out.proxy = true; out.wall_test = true;
        s.state_08 = wall ? 2 : 1;
        break;
    case 1: {   // 0x80120724
        s.life_0b = uint8_t(s.life_0b - 1);
        if (s.type_0f & 1u) out.trail = true; else s.spin_9a = uint16_t((s.spin_9a + 8) & 63);
        if (s.life_0b == 0 || s.pos_14[1] >= 0) { s.live = false; out.released = true; return out; }
        for (size_t a = 0; a < 3; ++a) {
            s.vel_44[a] = int16_t(s.vel_44[a] + s.acc_4c[a]);
            s.fixed_1c[a] = int32_t(uint32_t(s.fixed_1c[a]) + (uint32_t(int32_t(s.vel_44[a])) << 8));
            s.pos_14[a] = reference_fixed_to_short_80030150(s.fixed_1c[a]);
        }
        if (hit_bc & 0x02000000u) { ++s.state_08; break; }
        out.proxy = true; out.wall_test = true;
        if (wall) ++s.state_08;
        break;
    }
    default:   // 0x8012098C: the burst effect (0x801209F8 missile / 0x80120A38 bullet), then release
        s.live = false; out.released = true;
        break;
    }
    return out;
}

} // namespace l3
