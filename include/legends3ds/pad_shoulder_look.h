#pragma once
// 3DS input choice (not source behaviour): holding L and R together sends R2,
// the look mask +0x140 of control profile 0 (action 14, 0x80040AEC), so an old
// 3DS without ZL/ZR can look too. While both are held, L1/R1 are not sent.
// Safe because the original gives L1+R1 together no move of its own: the
// turn helpers 0x80042044 / 0x80042094 treat both held like none held
// (+0xB4 = 0), and the oracle shows action 4 with the stand pose (0) when
// standing and no change while running.
#include <cstdint>

namespace l3 {

constexpr uint16_t kPsxL1 = 0x0400u, kPsxR1 = 0x0800u, kPsxR2 = 0x0200u;

// Held mask: L1+R1 together become R2.
constexpr uint16_t fold_shoulder_look_held(uint16_t held) noexcept {
    return (held & (kPsxL1 | kPsxR1)) == (kPsxL1 | kPsxR1)
        ? uint16_t((held & ~(kPsxL1 | kPsxR1)) | kPsxR2) : held;
}
// Pressed mask for the same frame: while the fold is active, L1/R1 edges are
// dropped (the session derives the R2 edge from the held mask).
constexpr uint16_t fold_shoulder_look_pressed(uint16_t pressed, uint16_t raw_held) noexcept {
    return (raw_held & (kPsxL1 | kPsxR1)) == (kPsxL1 | kPsxR1)
        ? uint16_t(pressed & ~(kPsxL1 | kPsxR1)) : pressed;
}

} // namespace l3
