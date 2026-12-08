#pragma once
// S11: the mech's shots, item class 1 (0x801204C4; states 0x80131CDC: 0x80120560 init, 0x80120724
// flight, 0x8012098C end) and the EXE launches 0x80030934 (arc: 0x80030968 -> 0x800309E0, gravity 256)
// and 0x80030EE8 (straight). Requests come from source_st05_mech.h (St05MechShot). Original
// addresses are identity tokens.
#include "legends3ds/source_st05_mech.h"
#include <array>
#include <cstdint>

namespace l3 {

struct St05ItemShot {
    bool live = false;
    uint8_t state_08 = 0;            // 0 init, 1 flight, 2 end
    uint8_t type_0f = 0;             // +0x0F (bit 0: missile sprite / trail)
    uint8_t life_0b = 0;             // +0x0B
    int8_t damage_0e = 0;            // +0x0E (proxy word 0x08000000 | damage)
    int16_t radius_98 = 0;           // +0x98
    uint16_t spin_9a = 0;            // +0x9A
    std::array<int16_t,3> pos_14{};
    std::array<int32_t,3> fixed_1c{};
    std::array<int16_t,3> vel_44{}, acc_4c{};   // +0x44..+0x48 / +0x4C..+0x50 (1/256 raw a tick)
    int16_t ticks_4a = 0;            // +0x4A (0x80030EE8) / target +0xCA (0x800309E0): distance / speed
};
// 0x80030EE8(item, target, speed): straight at target; acc 0.
void source_launch_80030ee8(St05ItemShot& s, const std::array<int16_t,3>& target, int16_t speed) noexcept;
// 0x80030934(item, target, speed, range): 0x800309E0 with gravity 256 (horizontal distance clamped to
// range when range != 0), then acc = (0, 256, 0).
void source_launch_80030934(St05ItemShot& s, const std::array<int16_t,3>& target, int16_t speed, int16_t range) noexcept;
// The mech's request -> a launched item (shot +0x14 / +0x1C from start, the launch at aim).
St05ItemShot make_st05_mech_shot(const St05MechShot& req) noexcept;

struct St05ItemShotTick {
    bool released = false;           // 0x800318D8
    bool proxy = false;              // 0x800341BC this tick (radius_98, a3 0xA000, 0x08000000 | damage)
    bool trail = false;              // missile: 0x8002CA10(+0x14, 48, 512, 0)
    bool wall_test = false;          // 0x80049C24 (a hit -> state 2)
};
// One tick. hit_bc: last tick's proxy target word (+0xBC); bit 0x02000000 = it hit.
// wall: the 0x80049C24 result for this tick's position (nonzero = touching).
St05ItemShotTick step_st05_item_shot(St05ItemShot& s, uint32_t hit_bc, bool wall) noexcept;

} // namespace l3
