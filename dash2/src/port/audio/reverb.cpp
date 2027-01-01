#include "audio/reverb.h"

#include <cstdint>
#include <cstring>

namespace audio {
namespace {

// The medium studio's numbers, from the library's table of the 10 modes (US 0x80071928, mode 3). Places in the delay
// line count in samples ahead of the current one; the table counts them in 8-byte steps of 4 samples. The names in the
// comments are psx-spx's.
struct Side {
    int reflection;        // mLSAME, mRSAME
    int wall;              // dLSAME, dRSAME, where the reflection on this side is read back
    int other_reflection;  // mLDIFF, mRDIFF
    int other_wall;        // dRDIFF, dLDIFF, where the other side's reflection from this side is read back
    int early[4];          // mLCOMB1 to 4, mRCOMB1 to 4
    int all_pass[2];       // mLAPF1, mLAPF2, mRAPF1, mRAPF2
};
constexpr Side kSides[2] = {
    {9232, 7600, 6064, 2452, {8336, 7816, 5180, 4488}, {2448, 1024}},
    {7596, 6068, 4280, 4284, {6524, 6232, 3092, 2780}, {1736, 512}},
};
constexpr int kAllPassDelay[2] = {708, 508};  // dAPF1, dAPF2

// Gains in 32768ths
constexpr int kInputGain = -32768;                              // vLIN, vRIN
constexpr int kReflectionGain = 28912;                          // vIIR
constexpr int kWallGain = -19264;                               // vWALL
constexpr int kEarlyGain[4] = {20392, -17184, 17680, -16656};  // vCOMB1 to 4
constexpr int kAllPassGain[2] = {21120, 20160};                 // vAPF1, vAPF2

// The chip's filter for halving the rate and doubling it again, in 32768ths (psx-spx). Half of the middle sample
// counts, and these weights for the samples 1, 3, 5 ... 19 away on each side; the others count nothing.
constexpr int kMiddleWeight = 16384;
constexpr int kWeights[10] = {10246, -2960, 1332, -616, 266, -103, 35, -10, 2, -1};

// Divides by 32768, rounding down, as psx-spx does for the reverb's multiplied values
int64_t gain(int64_t value, int gain)
{
    return value * gain >> 15;
}

}  // namespace

int Reverb::halve(const std::array<int, kFilterLength>& last)
{
    int64_t sum = int64_t(kMiddleWeight) * last[19];
    for (int j = 0; j < 10; ++j) {
        sum += int64_t(kWeights[j]) * (last[size_t(20 + 2 * j)] + last[size_t(18 - 2 * j)]);
    }
    return int(sum >> 15);
}

int Reverb::between(const std::array<int, 20>& last)
{
    int64_t sum = 0;
    for (int j = 0; j < 10; ++j) {
        sum += int64_t(kWeights[j]) * (last[size_t(9 - j)] + last[size_t(10 + j)]);
    }
    return int(sum >> 14);
}

void Reverb::set_depth(int left, int right)
{
    depth_[0] = left;
    depth_[1] = right;
}

void Reverb::clear()
{
    line_.fill(0);
    for (int c = 0; c < 2; ++c) {
        input_[c].fill(0);
        output_[c].fill(0);
        between_[c] = 0;
    }
    in_pos_ = 0;
    out_pos_ = 0;
}

int32_t& Reverb::at(int place)
{
    const int index = now_ + place;
    return line_[size_t(index >= kLength ? index - kLength : index)];
}

// psx-spx's formula line by line, the left side before the right at each stage
void Reverb::step(int in_left, int in_right, int& out_left, int& out_right)
{
    const int64_t input[2] = {gain(in_left, kInputGain), gain(in_right, kInputGain)};
    // Reflections off the walls on the same side, then from the other side, each through the same smoothing
    const auto reflect = [&](int place, int from, int64_t sound) {
        const int64_t before = at(place - 1);
        at(place) = int32_t(gain(sound + gain(at(from), kWallGain) - before, kReflectionGain) + before);
    };
    reflect(kSides[0].reflection, kSides[0].wall, input[0]);
    reflect(kSides[1].reflection, kSides[1].wall, input[1]);
    reflect(kSides[0].other_reflection, kSides[0].other_wall, input[0]);
    reflect(kSides[1].other_reflection, kSides[1].other_wall, input[1]);
    // Early echoes, the reflections read back at 4 delays
    int64_t out[2];
    for (int c = 0; c < 2; ++c) {
        out[c] = 0;
        for (int k = 0; k < 4; ++k) {
            out[c] += gain(at(kSides[c].early[k]), kEarlyGain[k]);
        }
    }
    // Two all-pass filters smear them into a tail
    for (int k = 0; k < 2; ++k) {
        for (int c = 0; c < 2; ++c) {
            const int64_t delayed = at(kSides[c].all_pass[k] - kAllPassDelay[k]);
            out[c] -= gain(delayed, kAllPassGain[k]);
            at(kSides[c].all_pass[k]) = int32_t(out[c]);
            out[c] = gain(out[c], kAllPassGain[k]) + delayed;
        }
    }
    now_ = now_ + 1 == kLength ? 0 : now_ + 1;
    out_left = int(out[0]);
    out_right = int(out[1]);
}

void Reverb::run(int in_left, int in_right, int& out_left, int& out_right)
{
    in_pos_ = (in_pos_ + 1) & (kInRing - 1);
    input_[0][size_t(in_pos_)] = in_left;
    input_[1][size_t(in_pos_)] = in_right;
    // It runs at half the output rate, so every other output sample lies between two of its samples
    if (!odd_sample_) {
        odd_sample_ = true;
        out_left = between_[0];
        out_right = between_[1];
        return;
    }
    odd_sample_ = false;
    // Its input comes through the filter, 19 samples back (the filter's middle)
    auto halve_ring = [&](const std::array<int, kInRing>& ring) -> int {
        int64_t sum = int64_t(kMiddleWeight) * ring[size_t((in_pos_ - 19) & (kInRing - 1))];
        for (int j = 0; j < 10; ++j) {
            const int hi = ring[size_t((in_pos_ - 18 + 2 * j) & (kInRing - 1))];
            const int lo = ring[size_t((in_pos_ - 20 - 2 * j) & (kInRing - 1))];
            sum += int64_t(kWeights[j]) * (hi + lo);
        }
        return int(sum >> 15);
    };
    int wet[2];
    step(halve_ring(input_[0]), halve_ring(input_[1]), wet[0], wet[1]);
    // Back to the output rate through the same filter, 10 of its samples back. This output sample is one of them, and
    // the next one lies between two.
    out_pos_ = (out_pos_ + 1) & (kOutRing - 1);
    int now[2];
    for (int c = 0; c < 2; ++c) {
        output_[c][size_t(out_pos_)] = int(gain(wet[c], depth_[c]));
        now[c] = output_[c][size_t((out_pos_ - 10) & (kOutRing - 1))];
        int64_t sum = 0;
        for (int j = 0; j < 10; ++j) {
            const int lo = output_[c][size_t((out_pos_ - 10 - j) & (kOutRing - 1))];
            const int hi = output_[c][size_t((out_pos_ - 9 + j) & (kOutRing - 1))];
            sum += int64_t(kWeights[j]) * (lo + hi);
        }
        between_[c] = int(sum >> 14);
    }
    out_left = now[0];
    out_right = now[1];
}

}  // namespace audio
