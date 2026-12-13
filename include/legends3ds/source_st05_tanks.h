#pragma once
// S10: the Servbot tanks in ST05 area 1 (docs/research_01516/STAGE_LOADING.md,
// "S10"). Class 0x1C v0 = 0x801137AC (states 0x801313DC, behaviours
// 0x801313F8). Set 4 slots 3..5 hold the intro tanks (+3 = 0x80..0x82,
// state 5), set 5 slots 0..2 the mission tanks (+3 = 0x20..0x22, state 6).
// The work block +0x308.. is St05Tank::blk. Each tank rides a Servbot (class
// 0x1A, created by the init) and tank 2 creates the key (0x80031518). This
// header is the tank's own logic; the riders, the key object, the hit
// registration (0x800341BC) and drawing are the runtime's (reported).
// Original addresses are identity tokens.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace l3 {

// 0x80131448 / 0x80131560 / 0x80131678 (0x80131790[index]): 14 nodes of 20 bytes.
struct St05TankNode { int16_t id = -1, pad = 0, x = 0, z = 0, w = 0, h = 0; std::array<int8_t,4> links{{-1, -1, -1, -1}}; uint8_t b16 = 0, b17 = 0, b18 = 0, b19 = 0; };
struct St05TankData {
    bool loaded = false;
    std::array<std::array<St05TankNode,14>,3> paths{};
    std::array<int16_t,3> max_speed{{608, 512, 416}};   // 0x8013179C
    std::array<int16_t,3> accel{{32, 32, 32}};          // 0x801317A4
    std::array<int16_t,3> turn{{24, 24, 24}};           // 0x801317AC
    std::array<uint8_t,3> start_cur{{6, 0, 5}};         // 0x801317B4: +0x38 = path[start_cur]
    std::array<uint8_t,3> start_dir{{3, 1, 0}};         // 0x801317B7: +0x4A
    std::array<uint8_t,3> start_prev{{3, 3, 3}};        // 0x801317BA: +0x3C = path[start_prev]
    std::array<uint8_t,6> pairs{{0, 1, 0, 2, 1, 2}};    // 0x801317C0: rider pairs for the key pass
    std::array<uint8_t,3> first_behaviour{{6, 0, 9}};   // 0x801317C8 (+9 = 1 done -> this)
};
// Cooked bytes 0x80131448..0x801317E0 (920).
std::optional<St05TankData> load_st05_tank_data(const std::vector<uint8_t>& bytes) noexcept;

constexpr uint16_t kTankBlkDone = 0x0001, kTankBlkHit = 0x0002, kTankBlkDying = 0x0004, kTankBlkFloor = 0x0010,
                   kTankBlkFire = 0x0020, kTankBlkTurnBack = 0x0040, kTankBlkReverse = 0x0100, kTankBlkNoPath = 0x0200;

struct St05TankBlock {          // work + 0x308
    uint16_t flags = 0;         // +0
    uint16_t rand_02 = 0;       // +2 (0x8007FE50 each tick)
    int16_t count_04 = 0;       // +4
    int16_t count_08 = 0;       // +8
    int16_t count_0a = 0;       // +0x0A (decremented every tick)
    uint8_t cur_node = 0, prev_node = 0;   // +0x38 / +0x3C as node indices
    int16_t target_x = 0, target_z = 0;    // +0x40 / +0x44
    uint8_t b48 = 0;            // +0x48
    int8_t prev_id_49 = 3;      // +0x49
    int8_t dir_4a = 0, dir_4b = 0;   // +0x4A / +0x4B
    uint16_t blocked_50 = 0;    // +0x50
    int16_t count_52 = 0;       // +0x52 (decremented every tick)
    int32_t hp_54 = 320;        // +0x54 (= +0x35C): hold-fire hp of the mission tanks
};
struct St05Tank {
    uint8_t state_08 = 0, behaviour_09 = 0, sub_0a = 0, sub_0b = 0, index_03 = 0, byte_0c = 0;
    int16_t speed_44 = 0, accel_4c = 0, turn_66 = 0;
    uint16_t heading_56 = 0;
    int16_t life_6e = 0;
    uint8_t anim_ac = 0;
    St05TankBlock blk;
};
// Rider writes (the tank reaches into its Servbot, work +0x33C).
struct St05TankRiderWrite {
    uint8_t byte_0e_or = 0, byte_0e_and = 0xFF, byte_0f_or = 0;
    std::optional<uint8_t> byte_0e_set, state_08, behaviour_09, partner_0d;
};
struct St05TankInputs {
    int16_t x = 0, z = 0;                  // +0x14 / +0x18
    int16_t player_x = 0, player_z = 0;
    uint16_t rand = 0;                     // 0x8007FE50
    uint32_t damage_31c = 0;               // the hit word
    bool anim_ended = false;               // +0xA7 < 0
    bool floor = true;                     // 0x8003648C(+0x32C) (block bit 0x10)
    bool flag_605 = false, flag_610 = false;
    uint32_t player_dist2_80 = 0;          // +0x80
    uint8_t rider_0e = 0, rider_0f = 0;    // the rider's +0x0E / +0x0F
    uint32_t rider_0c = 0;                 // the rider's +0x0C word
    int16_t turn_to_target = 0;            // 0x80031BEC(+0x14, target, +0x56 (+2048 reversing), step)
    int16_t turn_to_target_2048 = 0;       // same, step 2048
    uint16_t heading_to_target = 0;        // 0x80031198(+0x14, target)
    uint16_t heading_to_player = 0;        // 0x80031198(+0x14, player)
};
struct St05TankStep {
    std::optional<int16_t> walk;           // 0x8002FEA4(work, n, 0, 0)
    std::optional<uint8_t> anim_request;   // +0xAC changes -> 0x80032304
    std::optional<uint16_t> sound_at;      // 0x8001A050(n, +0x14)
    std::vector<uint16_t> flags_set;       // 0x605, then 0x610 (0x80116380)
    std::optional<uint8_t> message;        // 0x80053A08(4, 5)
    bool gauge = false;                    // 0x8005D620(work, 0, 0x801317CC[i], 96, 0x801317D0[i])
    bool flash = false;                    // +0x15E = 32767
    bool explode = false;                  // b8: 0x80031618 (effect 5 / 0x80 / 0x42) + 0x80047148
    bool release_self = false;             // 0x80031824
    bool release_key = false;              // state 2: 0x800318D8(key) when the rider held it
    bool reset_key_pass = false;           // 0x80138078 = 0, 0x80138080 = 8 (0x80116380, split)
    St05TankRiderWrite rider;
};
// Life +0x6E = 0x80098844[class] +10 + index, * 32: class 0x1C's entry 0x8008F3BC holds 24 / 28 / 58
// (EXE data, read from oracle RAM m3_30).
constexpr std::array<int16_t,3> kSt05TankLife{{768, 896, 1856}};
St05TankStep init_st05_tank_801139ec(St05Tank& t, uint8_t byte_03, uint8_t byte_0c, const St05TankData& d) noexcept;
St05TankStep step_st05_tank(St05Tank& t, const St05TankData& d, const St05TankInputs& in) noexcept;

} // namespace l3

namespace l3 {
// ---- The key (item pool 0x8009CF88; family row 0x8012DB60 -> 0x801228EC) ----
// Init 0x80122A9C: drawn, +8 = 1, +9 = 1 (hidden). Behaviours 0x80132190:
// 0 on the ground: rise 60 ticks at 2, then bob (sin 0x800BBCF8, amplitude 16)
//   and spin +32; the player within 32 (xz) and 128 (y) -> sound 5, behaviour 4.
// 1 hide (+0 &= ~2), 5 show (+0 |= 2).
// 2 thrown: velocity += acceleration, position += velocity << 8; on the ground
//   (0x8004B414 bit 0x1000) bounce (velocity / 2, spin +0x66, +0x66 -= 32) until
//   +0x66 is 0 -> done.
// 3 dropped: vy = -50, gravity 4; on the ground -> done.
// 4 0x80123094: release (0x800318D8) and flag 0x611 (event 0x0E scene 2).
// Done (+0xBC bit 1) -> behaviour 0.
struct St05Key {
    uint8_t state_08 = 0, behaviour_09 = 1, sub_0a = 0;
    bool drawn = false, done_bc1 = false, proxy_bc2 = false;
    int16_t count_c0 = 0, bob_c4 = 0, base_y = 0, spin_66 = 0;
    int16_t y = 0; int32_t fixed_y = 0;
    std::array<int16_t,3> vel{}, acc{};
    uint16_t heading = 0, pitch = 0x400, roll = 0;
};
struct St05KeyInputs {
    std::array<int16_t,3> pos{};           // +0x14
    std::array<int16_t,3> player{};
    bool ground = false;                   // 0x8004B414 & 0x1000
    int16_t sin_800bbcf8 = 0;              // the table entry at +0xC4 (the runtime's rsin of cnt * 64)
};
struct St05KeyStep {
    std::optional<int16_t> y_set;          // +0x16 (and +0x20 = y << 16)
    std::optional<std::array<int32_t,3>> move;   // +0x1C.. += vel << 8 (b2)
    std::optional<uint16_t> sound_8001a008;
    std::optional<uint16_t> flag_set;
    bool release = false;
};
St05KeyStep step_st05_key(St05Key& k, const St05KeyInputs& in) noexcept;
} // namespace l3

namespace l3 {
// ---- The riders: class 0x1A v0 0x80111898 (states 0x80131380) -------------
// Init 0x80111CEC: +8 = 5 / +9 = 4 when the tank's +0x0F has bit 4, else +8 = 1
// with +9 = 3 for index 2, 1 otherwise. Tick 0x80111F80: behaviour[+9]
// (0x80131398) then, when done, the next one by 0x80100434. Ported here:
// 0 (0x80112264, runs 1), 1 (0x80112284: sit facing the tank's heading; done on
// a hit / alert), 2 (0x80112444: the tank wrecked: animation 10, at tick 43 the
// second object is thrown out (sound 228), at 0 the key drops at the rider when
// +0x0F has bit 0x40, explosion, gone). SOURCE_BACKED_PARTIAL: dispatch
// 0x80131398[4..8] = 134E0,1366C,12B58,13100,132AC (m3_30 RAM).
// 4/5 take cues from tank +0x0F; 6 tracks and shoots independently.
struct St05Rider {
    uint8_t state_08 = 0, behaviour_09 = 1, sub_0a = 0, index_03 = 0;
    uint8_t byte_0e = 0, byte_0f = 0;      // +0x0F bit 0x40: holds the key; bit 1: hit
    int16_t count_04 = 0;
    uint16_t heading = 0;
    uint16_t aim_heading = 0, aim_pitch = 0, partner_heading = 0;
    std::array<uint16_t,2> arm_pitch{};
    uint8_t arm = 0, tank_flags = 0, throw_phase = 0;
    int16_t throw_wait = 0, throw_timer = 0;
    bool no_throw = false;
    bool block_100 = false;                // +0x328 bit 0x100 (0x800364B0's result)
    uint8_t partner = 0;                   // +0x0D
    int16_t catch_ca = 0, hop = -1;        // +0xCA (receiver), the hop's tick (holder; -1 none)
    bool partner_done = false;             // the hop's +0x0D = 1
    bool partner_ready = false, partner_threw = false;   // set by the runtime from the partner each tick
    int16_t cool_360 = 0;                  // +0x360 (shot cooldown, decremented every tick)
    uint32_t player_dist2 = 0;             // +0x80 (set by the runtime)
    bool done = false, gone = false;
};
struct St05RiderStep {
    std::optional<uint8_t> anim_request;
    std::optional<uint16_t> sound_at;      // 0x8001A050(n, +0x14)
    std::optional<uint16_t> second_sound;
    bool caught = false;
    bool eject_second = false;             // tick 43: the second object flies out (0x8002FEA4 -768 / -1024)
    bool drop_key = false;                 // the key: +9 = 3 at the rider's position
    bool explode = false, release = false;
    bool throw_key = false;                // after 15 rising ticks: key +9 = 2 toward the partner, holder loses the key bit
    bool pass_done = false;                // 0x80112030: 0x80138078 = 0, 0x80138080 = 240
    bool alert_all = false;                // behaviour 3 start: every rider's +0x0F |= 1
    bool fire = false;                     // a class-46 bullet (0x80031518, +2 = 46, +3 = 64 / 65), sound 227
    bool next_shooter = false;             // 0x80138024 = (0x80138024 + 1) % 3
};
St05RiderStep init_st05_rider_80111cec(St05Rider& r, uint8_t index, bool tank_0f_bit4) noexcept;
// shooter = 0x80138024 (rider index allowed to fire; rider 2's init sets it to 2).
St05RiderStep step_st05_rider(St05Rider& r, uint16_t tank_heading, uint8_t shooter = 0xFF) noexcept;
constexpr std::array<uint8_t,3> kSt05RiderBurst{{10, 30, 10}};   // 0x801313D4
} // namespace l3

namespace l3 {
// ---- The key pass (tank state 1 0x80113E74, riders 7 / 8, the hop 0x8010A21C) ----
// Globals 0x80138078 (a pass runs), 0x80138080 (cooldown), 0x80138020 (frame).
// Once per frame with no pass and no cooldown, the first rider pair from
// 0x801317C0 whose distance^2 is below 0x800000, one of them holding the key
// (+0x0F & 0x40) and neither busy (+0x0E & 0x4C), become partners (+0x0D):
// +0x0E |= 2 (| 0x80 for the holder), holder +9 = 8, receiver +9 = 7, both
// tanks +9 = 10. The holder's Servbot hops (0x8010A21C: 15 ticks up, then the
// key is thrown (0x80030934) and the holder loses the key bit, 8 + 8 ticks to
// land, +0x0D = 1); the receiver takes the key bit when its +0xCA countdown
// ends. 0x80030934 writes +0xCA and initializes 8.8 velocities.
int16_t launch_st05_key(St05Key& key, const std::array<int16_t,3>& from,
                        const std::array<int16_t,3>& to) noexcept;
struct St05KeyPass { bool active = false; int32_t cooldown = 0; uint32_t last_frame = 0xFFFFFFFFu; };
struct St05KeyPassPair { size_t a = 0, b = 0; };   // rider indices
// Returns the pair that starts passing this frame (0x80113ED0 .. 0x801141E8).
template <class RiderAt>
std::optional<St05KeyPassPair> st05_key_pass_80113e74(St05KeyPass& p, const St05TankData& d, uint32_t frame, RiderAt rider_at) {
    if (p.active || frame == p.last_frame) return std::nullopt;
    p.last_frame = frame;
    if (p.cooldown) { --p.cooldown; return std::nullopt; }
    for (size_t k = 0; k < 3; ++k) {
        const size_t a = d.pairs[2 * k], b = d.pairs[2 * k + 1];
        St05Rider* ra = nullptr; St05Rider* rb = nullptr; std::array<int16_t,3> pa{}, pb{};
        if (!rider_at(a, ra, pa) || !rider_at(b, rb, pb) || !ra || !rb) continue;
        const int32_t dx = pa[0] - pb[0], dz = pa[2] - pb[2];
        if (uint32_t(dx * dx + dz * dz) > 0x7FFFFFu) continue;
        if (!((ra->byte_0f | rb->byte_0f) & 0x40) || (ra->byte_0e & 0x4C) || (rb->byte_0e & 0x4C)) continue;
        for (St05Rider* r : {ra, rb}) {
            r->byte_0e |= 2;
            const bool holder = (r->byte_0f & 0x40) != 0;
            if (holder) r->byte_0e |= 0x80;
            r->behaviour_09 = holder ? 8 : 7; r->sub_0a = 0; r->hop = -1; r->throw_phase = 0; r->partner_done = false; r->partner_threw = false; r->partner_ready = false; r->catch_ca = 0;
        }
        ra->partner = uint8_t(b); rb->partner = uint8_t(a);
        p.active = true;
        return St05KeyPassPair{a, b};
    }
    return std::nullopt;
}
} // namespace l3
