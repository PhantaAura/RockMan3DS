#pragma once
// The reverb the game sets once for all its sounds, the PS1 library's medium studio (mode 3), in whole numbers by the
// formula at https://psx-spx.consoledev.net/soundprocessingunitspu/
#include <array>
#include <cstdint>

namespace audio {

class Reverb {
public:
    // The game's reverb depth on each side, in 32768ths
    void set_depth(int left, int right);
    void clear();
    // One 44100 Hz sample in and out
    void run(int in_left, int in_right, int& out_left, int& out_right);
    // One step at its own rate of 22050 Hz, before the depth
    void step(int in_left, int in_right, int& out_left, int& out_right);

    // The filter that halves the rate going in and doubles it coming out
    static constexpr int kFilterLength = 39;
    // From the last 39 samples, the newest last
    static int halve(const std::array<int, kFilterLength>& last);
    // The sample between the middle two of the last 20 at the halved rate, the newest last
    static int between(const std::array<int, 20>& last);

    // Its delay line, as long as the library's work area for this mode
    static constexpr int kLength = 9248;

private:
    int32_t& at(int place);

    // Not held to 16 bits as psx-spx has the PS1's memory, since that makes loud echoes crackle where the game's don't
    std::array<int32_t, kLength> line_{};
    int now_ = 0;  // where in the line the current sample is
    int depth_[2] = {};
    bool odd_sample_ = false;
    static constexpr int kInRing = 64;
    static constexpr int kOutRing = 32;
    std::array<int, kInRing> input_[2]{};   // ring buffer of recent 44100 Hz input samples (zero memmove)
    std::array<int, kOutRing> output_[2]{}; // ring buffer of recent 22050 Hz output samples (zero memmove)
    int in_pos_ = 0;
    int out_pos_ = 0;
    int between_[2] = {};  // the output sample between its last two, for the next 44100 Hz sample
};

}  // namespace audio
