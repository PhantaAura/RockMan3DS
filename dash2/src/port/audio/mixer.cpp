#include "audio/mixer.h"

#include "platform/portable_math.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace audio {
namespace {

uint64_t bit(int voice)
{
    return uint64_t(1) << voice;
}

// The chip's 15-bit volume as a level in 32768ths, negative when it plays inverted
int volume_level(uint16_t setting)
{
    return int16_t(uint16_t(setting << 1));
}

constexpr float kOne = 32768.0f;

// The sound chip's weights for the 4 samples around the playing position, in 32768ths, from
// https://psx-spx.consoledev.net/soundprocessingunitspu/#4-point-gaussian-interpolation
constexpr int16_t kGaussian[512] = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 3, 3,
    3, 4, 4, 5, 5, 6, 7, 7, 8, 9, 9, 10, 11, 12, 13, 14,
    15, 16, 17, 18, 19, 21, 22, 24, 25, 27, 28, 30, 32, 33, 35, 37,
    39, 41, 44, 46, 48, 51, 53, 56, 58, 61, 64, 67, 70, 73, 77, 80,
    84, 87, 91, 95, 99, 103, 107, 111, 116, 120, 125, 130, 135, 140, 145, 150,
    156, 161, 167, 173, 179, 186, 192, 199, 205, 212, 219, 227, 234, 242, 250, 257,
    266, 274, 283, 291, 300, 309, 319, 328, 338, 348, 358, 369, 379, 390, 401, 412,
    424, 436, 448, 460, 473, 485, 498, 512, 525, 539, 553, 567, 582, 597, 612, 627,
    643, 659, 675, 692, 708, 726, 743, 761, 779, 797, 816, 835, 854, 874, 894, 914,
    935, 956, 977, 999, 1020, 1043, 1066, 1089, 1112, 1136, 1160, 1184, 1209, 1234, 1260, 1286,
    1312, 1339, 1366, 1394, 1422, 1450, 1479, 1508, 1537, 1567, 1598, 1628, 1660, 1691, 1723, 1756,
    1789, 1822, 1856, 1890, 1924, 1959, 1995, 2031, 2067, 2104, 2141, 2179, 2217, 2256, 2295, 2334,
    2374, 2415, 2456, 2497, 2539, 2582, 2624, 2668, 2712, 2756, 2801, 2846, 2892, 2938, 2985, 3032,
    3079, 3128, 3176, 3225, 3275, 3325, 3376, 3427, 3479, 3531, 3584, 3637, 3691, 3745, 3799, 3855,
    3910, 3967, 4023, 4081, 4138, 4197, 4255, 4315, 4374, 4435, 4495, 4557, 4619, 4681, 4744, 4807,
    4871, 4935, 5000, 5065, 5131, 5197, 5264, 5332, 5399, 5468, 5536, 5606, 5676, 5746, 5817, 5888,
    5959, 6032, 6104, 6177, 6251, 6325, 6400, 6475, 6550, 6626, 6702, 6779, 6856, 6934, 7012, 7091,
    7170, 7249, 7329, 7409, 7490, 7571, 7653, 7735, 7817, 7900, 7983, 8066, 8150, 8234, 8319, 8404,
    8489, 8575, 8661, 8748, 8834, 8922, 9009, 9097, 9185, 9273, 9362, 9451, 9541, 9630, 9720, 9811,
    9901, 9992, 10083, 10174, 10266, 10358, 10450, 10542, 10635, 10727, 10820, 10913, 11007, 11100, 11194, 11288,
    11382, 11476, 11571, 11665, 11760, 11855, 11950, 12045, 12140, 12236, 12331, 12427, 12522, 12618, 12714, 12809,
    12905, 13001, 13097, 13193, 13289, 13385, 13481, 13577, 13673, 13769, 13865, 13961, 14056, 14152, 14248, 14343,
    14439, 14534, 14630, 14725, 14820, 14915, 15010, 15104, 15199, 15293, 15387, 15481, 15575, 15669, 15762, 15855,
    15948, 16041, 16133, 16226, 16317, 16409, 16500, 16592, 16682, 16773, 16863, 16953, 17042, 17131, 17220, 17308,
    17396, 17484, 17571, 17658, 17744, 17830, 17916, 18001, 18086, 18170, 18254, 18337, 18420, 18502, 18584, 18665,
    18746, 18826, 18905, 18985, 19063, 19141, 19219, 19295, 19372, 19447, 19522, 19597, 19671, 19744, 19816, 19888,
    19959, 20030, 20100, 20169, 20238, 20306, 20373, 20439, 20505, 20570, 20634, 20698, 20760, 20822, 20884, 20944,
    21004, 21063, 21121, 21178, 21235, 21290, 21345, 21399, 21452, 21505, 21556, 21607, 21657, 21706, 21754, 21801,
    21848, 21893, 21938, 21982, 22025, 22066, 22107, 22148, 22187, 22225, 22262, 22299, 22334, 22369, 22402, 22435,
    22467, 22498, 22527, 22556, 22584, 22611, 22637, 22662, 22686, 22709, 22731, 22752, 22772, 22791, 22809, 22826,
    22842, 22857, 22872, 22885, 22897, 22908, 22918, 22927, 22935, 22942, 22948, 22953, 22957, 22960, 22962, 22963,
};

// The chip's 4-sample blend, each sample times its weight divided by 32768, rounding down, before they're added, as
// psx-spx gives it
float gaussian_blend(const Sample& s, uint64_t position)
{
    const int16_t* four = s.samples.data() + (position >> 12);
    const int place = int((position >> 4) & 0xFF);
    return float(((kGaussian[0xFF - place] * four[0]) >> 15) + ((kGaussian[0x1FF - place] * four[1]) >> 15) +
                 ((kGaussian[0x100 + place] * four[2]) >> 15) + ((kGaussian[place] * four[3]) >> 15));
}

#ifndef __3DS__
// The Bessel function the Kaiser window is made of, summed until a term no longer changes the total
double bessel_i0(double x)
{
    double sum = 1, term = 1;
    for (int m = 1;; ++m) {
        term *= (x / (2 * m)) * (x / (2 * m));
        if (sum + term == sum) {
            return sum;
        }
        sum += term;
    }
}

// The music's blend on Detailed, sinc(pi u) under a Kaiser window (beta 9) out to 16 zero crossings on each side,
// with 256 values to each step of u, in 2^30ths
constexpr int kSincReach = 16;
struct SincCurve {
    int32_t value[2 * kSincReach * 256 + 2];
    SincCurve()
    {
        for (int m = 0; m < int(std::size(value)); ++m) {
            const double u = m / 256.0 - kSincReach, r = u / kSincReach;
            const double sinc = u == 0 ? 1 : portable_math::sin(portable_math::kPi * u) / (portable_math::kPi * u);
            const double window = std::abs(r) > 1 ? 0 : bessel_i0(9 * std::sqrt(1 - r * r)) / bessel_i0(9);
            value[m] = int32_t(std::lround(sinc * window * (1 << 30)));
        }
    }
};
const SincCurve kSincCurve;
// The curve's step from one sample to the next, in 2^32nds, for a cutoff at 20/21 of half the sample's rate
constexpr int64_t kSincStep = int64_t(20.0 / 21 * 256 * 4294967296.0 + 0.5);
// The most samples the curve reaches, at the highest pitch
constexpr int kSincMost = 136;
#endif

// Full scale, the loudest one effect reaches alone, so only several at once are turned down
constexpr float kLimit = 32767.0f;
// Seconds the limiter takes to come back up
constexpr float kLimitRelease = 0.150f;
const float kLimitReleaseStep = 1 - std::exp(-1 / (kLimitRelease * kSampleRate));

// The gain's way down to a peak and back up, half a cosine from 0 to 1 over kLookahead pairs
struct RampShape {
    float value[kLookahead + 1];
    RampShape()
    {
        for (int k = 0; k <= kLookahead; ++k) {
            value[k] = float((1 - portable_math::cos(portable_math::kPi * k / kLookahead)) / 2);
        }
        value[0] = 0;
        value[kLookahead] = 1;
    }
};
const RampShape kRamp;

// A mix, and the part of it that goes to the reverb
struct Mix {
    float dry_left = 0, dry_right = 0, wet_left = 0, wet_right = 0;
    void add(float left, float right, bool reverb)
    {
        dry_left += left;
        dry_right += right;
        if (reverb) {
            wet_left += left;
            wet_right += right;
        }
    }
};

// What a voice keyed on without a sample plays
const Sample kNoSample{std::vector<int16_t>(3, 0)};

int16_t limit(float sample)
{
    return int16_t(std::lround(std::clamp(sample, -32768.0f, 32767.0f)));
}

}  // namespace

void ThreadWake::wake()
{
    if (!woken_.exchange(true)) {
        woken_.notify_one();
    }
}

void ThreadWake::wait()
{
    woken_.wait(false);
    woken_.store(false);
}

ClipSamples::ClipSamples(ThreadWake* player) : samples_(kRoom * 2), player_(player) {}

void ClipSamples::add(const float* left_right, int pairs)
{
    const uint64_t added = added_.load(std::memory_order_relaxed);
    const uint64_t room = kRoom - (added - taken_.load(std::memory_order_acquire));
    const uint64_t count = std::min<uint64_t>(uint64_t(pairs), room);
    for (uint64_t i = 0; i < count; ++i) {
        const size_t at = size_t((added + i) % kRoom) * 2;
        samples_[at] = left_right[i * 2];
        samples_[at + 1] = left_right[i * 2 + 1];
    }
    added_.store(added + count, std::memory_order_release);
}

void ClipSamples::finish()
{
    finished_.store(true, std::memory_order_release);
}

size_t ClipSamples::queued() const
{
    const uint64_t taken = taken_.load(std::memory_order_acquire);
    return size_t(added_.load(std::memory_order_acquire) - taken);
}

bool ClipSamples::wants_more() const
{
    return !finished_.load(std::memory_order_acquire) && queued() < kAhead;
}

double ClipSamples::played() const
{
    return double(taken_.load(std::memory_order_acquire)) / kSampleRate;
}

void Mixer::set_volume(int voice, uint16_t left, uint16_t right)
{
    Voice& v = voices_[size_t(voice)];
    v.volume_left.set(float(volume_level(left)), v.playback.envelope.phase == Phase::Off);
    v.volume_right.set(float(volume_level(right)), v.playback.envelope.phase == Phase::Off);
}

void Mixer::set_pitch(int voice, uint16_t pitch)
{
    voices_[size_t(voice)].playback.pitch = pitch;
}

void Mixer::set_sample(int voice, const Sample* sample, bool music)
{
    voices_[size_t(voice)].next = sample;
    voices_[size_t(voice)].next_music = music;
    next_[size_t(voice)].store(sample, std::memory_order_relaxed);
}

void Mixer::set_envelope(int voice, const Envelope::Settings& settings)
{
    voices_[size_t(voice)].playback.envelope.settings = settings;
}

void Mixer::key_on(uint64_t voices)
{
    for (int i = 0; i < kVoiceCount; ++i) {
        if (!(voices & (bit(i)))) {
            continue;
        }
        fade_out(i);
        Voice& v = voices_[size_t(i)];
        v.volume_left.set(v.volume_left.target, true);
        v.volume_right.set(v.volume_right.target, true);
        const Song& song = songs_[size_t(i)];
        if (song.open) {
            v.sample = nullptr;
            v.music = true;
            go_to_run(v, song, song.first);
        } else {
            v.sample = v.next ? v.next : &kNoSample;
            v.music = v.next_music;
        }
        v.playback.key_on(v.sample);
        playing_[size_t(i)].store(v.sample, std::memory_order_relaxed);
        v.muffled = 0;
    }
}

void Mixer::key_off(uint64_t voices)
{
    for (int i = 0; i < kVoiceCount; ++i) {
        Voice& v = voices_[size_t(i)];
        if (!(voices & bit(i)) || v.playback.envelope.phase == Phase::Off) {
            continue;
        }
        songs_[size_t(i)].open = false;
        // A release shorter than the fade is faded like a cut voice, so it doesn't click
        Envelope released = v.playback.envelope;
        released.key_off();
        released.advance(kFadeFrames);
        if (released.phase == Phase::Off) {
            fade_out(i);
            v.playback.envelope.stop();
        } else {
            v.playback.envelope.key_off();
        }
    }
}

void Mixer::silence(uint64_t voices)
{
    for (int i = 0; i < kVoiceCount; ++i) {
        if (voices & (bit(i))) {
            fade_out(i);
            songs_[size_t(i)].open = false;
            voices_[size_t(i)].playback.envelope.stop();
        }
    }
}

void Mixer::set_muffling(int voice, float highest_pitch)
{
    voices_[size_t(voice)].muffle_share =
        highest_pitch > 0 ? 1 - float(std::exp(-2 * portable_math::kPi * highest_pitch / kSampleRate)) : 1;
}

void Mixer::set_reverb_voices(uint64_t voices)
{
    reverb_voices_ = voices;
}

void Mixer::set_music_reverb_voices(uint64_t voices)
{
    music_reverb_voices_ = voices;
}

void Mixer::set_limited_voices(uint64_t voices)
{
    limited_voices_ = voices;
}

void Mixer::set_detailed(bool detailed)
{
    detailed_ = detailed;
}

int Mixer::envelope_level(int voice) const
{
    return voices_[size_t(voice)].playback.envelope.level;
}

bool Mixer::plays(const Sample* sample) const
{
    for (int i = 0; i < kVoiceCount; ++i) {
        if (playing_[size_t(i)].load(std::memory_order_relaxed) == sample ||
            next_[size_t(i)].load(std::memory_order_relaxed) == sample) {
            return true;
        }
    }
    return false;
}

SongRun::SongRun(std::vector<uint8_t> bytes) : blocks(std::move(bytes))
{
    decoded.length = samples_in(blocks.size());
    decoded.samples.resize(3 + size_t(decoded.length));
}

void Mixer::add_song_run(int voice, SongRun* run)
{
    Song& song = songs_[size_t(voice)];
    if (!song.open) {
        // A voice still on the last song goes on at the same place in the new one
        drop_song_runs(voice, song.end);
        song.game_run = song.end;
        Voice& v = voices_[size_t(voice)];
        if (!v.sample) {
            go_to_run(v, song, song.end);
        }
        song.history = {};
        std::fill(std::begin(song.last), std::end(song.last), int16_t(0));
        song.open = true;
    }
    if (song.end - song.first == kSongRuns) {
        return;  // the game's thread sends no more than there is room for
    }
    Sample& decoded = run->decoded;
    std::copy(std::begin(song.last), std::end(song.last), decoded.samples.begin());
    for (uint32_t block = 0; block < decoded.length / kSamplesPerBlock; ++block) {
        decode_block(run->blocks.data() + size_t(block) * kBlockSize, song.history,
                     decoded.samples.data() + 3 + size_t(block) * kSamplesPerBlock);
    }
    std::copy(decoded.samples.end() - 3, decoded.samples.end(), std::begin(song.last));
    song.runs[song.end % kSongRuns] = &decoded;
    ++song.end;
}

uint64_t Mixer::song_runs_done(int voice) const
{
    return runs_done_[size_t(voice)].load(std::memory_order_acquire);
}

void Mixer::set_song_run(int voice, uint64_t run)
{
    songs_[size_t(voice)].game_run = run;
}

void Mixer::hold_songs(bool held)
{
    if (held == songs_held_) {
        return;
    }
    for (int i = 0; i < kVoiceCount; ++i) {
        const Voice& v = voices_[size_t(i)];
        if (!v.sample && v.playback.envelope.phase != Phase::Off) {
            if (held) {
                fade_out(i);
            } else {
                fade_in(i);
            }
        }
    }
    songs_held_ = held;
}

void Mixer::put_song(int voice, uint64_t run, uint32_t position)
{
    Voice& v = voices_[size_t(voice)];
    Song& song = songs_[size_t(voice)];
    if (v.sample || v.playback.envelope.phase == Phase::Off || run < song.first || run >= song.end) {
        return;
    }
    song.game_run = run;
    if (v.run == run && v.playback.position == position) {
        return;
    }
    if (!songs_held_) {
        fade_out(voice);
        fade_in(voice);
    }
    if (v.run != run) {
        go_to_run(v, song, run);
    }
    v.playback.position = position;
}

void Mixer::go_to_run(Voice& v, const Song& song, uint64_t run)
{
    v.run = run;
    std::fill(std::begin(v.run_before), std::end(v.run_before), int16_t(0));
    if (run > song.first) {
        keep_run_end(v, *song.at(run - 1));
    }
}

void Mixer::keep_run_end(Voice& v, const Sample& run)
{
    const size_t kept = std::min(size_t(run.length), size_t(kSincBefore));
    std::copy(std::begin(v.run_before) + kept, std::end(v.run_before), std::begin(v.run_before));
    std::copy_n(run.samples.end() - kept, kept, std::end(v.run_before) - kept);
}

void Mixer::drop_song_runs(int index, uint64_t number)
{
    Song& song = songs_[size_t(index)];
    if (number > song.first) {
        song.first = number;
        runs_done_[size_t(index)].store(number, std::memory_order_release);
    }
}

void Mixer::set_main_volume(uint16_t left, uint16_t right)
{
    main_left_ = volume_level(left);
    main_right_ = volume_level(right);
}

void Mixer::set_reverb_volume(int16_t left, int16_t right)
{
    reverb_.set_depth(left, right);
}

void Mixer::set_reverb_enabled(bool enabled)
{
    reverb_enabled_ = enabled;
}

void Mixer::clear_reverb()
{
    reverb_.clear();
}

size_t Mixer::clip_waiting() const
{
    return clip_ ? size_t(clip_->added_.load(std::memory_order_acquire) - clip_->taken_.load(std::memory_order_relaxed))
                 : 0;
}

void Mixer::set_clip_volume(int16_t left, int16_t right)
{
    clip_volume_left_.set(left, clip_waiting() == 0);
    clip_volume_right_.set(right, clip_waiting() == 0);
}

void Mixer::set_clip_mix(uint8_t volume, bool mono)
{
    const int own = mono ? volume >> 1 : volume, other = mono ? volume >> 1 : 0;
    clip_own_.set(float(own) / 128.0f, clip_waiting() == 0);
    clip_other_.set(float(other) / 128.0f, clip_waiting() == 0);
}

void Mixer::play_clip(ClipSamples* clip)
{
    clip_ = clip;
    clip_started_ = false;
    clip_missed_ = 0;
}

void Mixer::keep_game_time(bool on)
{
    game_time_ = on;
}

template <typename NextPair>
void Mixer::add_tail(bool reverb, bool limited, NextPair next_pair)
{
    const auto tail = std::find_if(tails_.begin(), tails_.end(), [](const Tail& t) { return t.left_to_play == 0; });
    if (tail == tails_.end()) {
        return;
    }
    for (int k = 0; k < kFadeFrames; ++k) {
        float left = 0, right = 0;
        next_pair(left, right);
        const float fade = float(kFadeFrames - 1 - k) / float(kFadeFrames);
        tail->left[k] = left * fade;
        tail->right[k] = right * fade;
    }
    tail->left_to_play = kFadeFrames;
    tail->next = 0;
    tail->reverb = reverb;
    tail->limited = limited;
}

void Mixer::stop_clip()
{
    if (clip_waiting() != 0) {
        add_tail(false, false, [this](float& left, float& right) {
            next_clip_pair(left, right);
            left = left * clip_volume_left_.next() / kOne;
            right = right * clip_volume_right_.next() / kOne;
        });
    }
    clip_ = nullptr;
}

Envelope::Settings Envelope::from_chip(uint16_t first, uint16_t second)
{
    Settings s;
    s.attack_exponential = (first & 0x8000) != 0;
    s.attack_shift = uint8_t((first >> 10) & 0x1F);
    s.attack_step = uint8_t((first >> 8) & 3);
    s.decay_shift = uint8_t((first >> 4) & 0x0F);
    s.sustain_level = uint8_t(first & 0x0F);
    s.sustain_exponential = (second & 0x8000) != 0;
    s.sustain_decreasing = (second & 0x4000) != 0;
    s.sustain_shift = uint8_t((second >> 8) & 0x1F);
    s.sustain_step = uint8_t((second >> 6) & 3);
    s.release_exponential = (second & 0x0020) != 0;
    s.release_shift = uint8_t(second & 0x1F);
    return s;
}

void Playback::key_on(const Sample* sample)
{
    envelope.key_on();
    position = 0;
    length = sample && sample->first_end != 0 && !sample->repeats ? uint64_t(sample->length) << 12 : 0;
}

void Playback::pass(uint64_t samples)
{
    if (envelope.phase == Envelope::Phase::Off) {
        return;
    }
    const uint64_t step = step_size();
    if (length != 0 && step != 0 && (length - position + step - 1) / step <= samples) {
        envelope.stop();
        return;
    }
    position += step * samples;
    envelope.advance(int64_t(samples));
}

void Envelope::key_on()
{
    level = 0;
    wait = 0;
    phase = Phase::Attack;
}

void Envelope::key_off()
{
    if (phase != Phase::Off) {
        phase = Phase::Release;
        wait = 0;
    }
}

void Envelope::stop()
{
    phase = Phase::Off;
    level = 0;
}

void Envelope::step()
{
    if (phase == Phase::Off) {
        return;
    }
    if (wait > 0) {
        --wait;
        return;
    }
    bool exponential = false, decreasing = false;
    int shift = 0, change = 0;
    const Settings& s = settings;
    switch (phase) {
    case Phase::Attack:
        exponential = s.attack_exponential;
        shift = s.attack_shift;
        change = 7 - s.attack_step;
        break;
    case Phase::Decay:
        exponential = decreasing = true;
        shift = s.decay_shift;
        change = -8;
        break;
    case Phase::Sustain:
        exponential = s.sustain_exponential;
        decreasing = s.sustain_decreasing;
        shift = s.sustain_shift;
        change = decreasing ? -8 + s.sustain_step : 7 - s.sustain_step;
        break;
    case Phase::Release:
        exponential = s.release_exponential;
        decreasing = true;
        shift = s.release_shift;
        change = -8;
        break;
    case Phase::Off:
        return;
    }
    // Slow settings (shift above 11) wait between steps; fast ones take bigger steps
    wait = 1 << std::max(0, shift - 11);
    change *= 1 << std::max(0, 11 - shift);
    if (exponential && !decreasing && level > 0x6000) {
        wait *= 4;
    }
    if (exponential && decreasing) {
        change = change * level >> 15;  // in proportion to the level
    }
    level = std::clamp(level + change, 0, 0x7FFF);
    --wait;

    const int sustain_level = std::min((s.sustain_level + 1) * 0x800, 0x7FFF);
    if (phase == Phase::Attack && level >= 0x7FFF) {
        phase = Phase::Decay;
        wait = 0;
    } else if (phase == Phase::Decay && level <= sustain_level) {
        phase = Phase::Sustain;
        wait = 0;
    } else if (phase == Phase::Release && level == 0) {
        phase = Phase::Off;
    }
}

void Envelope::advance(int64_t samples)
{
    while (samples > 0 && phase != Phase::Off) {
        if (wait > 0) {
            const int passed = int(std::min<int64_t>(wait, samples));
            wait -= passed;
            samples -= passed;
        } else {
            step();
            --samples;
        }
    }
}

float Mixer::play_voice(Voice& v, const Song& song, bool& stopped) const
{
    stopped = false;
    Playback& p = v.playback;
    const Sample* played = v.sample;
    if (!played) {
        // The song goes on to its next run, or waits for it in silence
        played = song.at(v.run);
        while (played && (p.position >> 12) >= played->length && song.at(v.run + 1)) {
            p.position -= uint64_t(played->length) << 12;
            keep_run_end(v, *played);
            played = song.at(++v.run);
        }
        if (!played || (p.position >> 12) >= played->length) {
            return 0;
        }
    }
    const Sample& s = *played;
    float sample = 0;
    if ((p.position >> 12) < s.length) {
        sample = detailed_ && v.music ? sinc_blend(v, song, s) : gaussian_blend(s, p.position);
        sample *= float(p.envelope.level) / kOne;
    }

    p.position += p.step_size();
    if ((p.position >> 12) >= s.length && s.repeats) {
        p.position -= uint64_t(s.length - s.repeat_from) << 12;
    } else if (p.ended()) {
        stopped = true;
        p.envelope.stop();
    }
    p.envelope.step();
    v.muffled = v.muffle_share < 1 ? v.muffled + (sample - v.muffled) * v.muffle_share : sample;
    return v.muffled;
}

float Mixer::sinc_blend(const Voice& v, const Song& song, const Sample& s) const
{
#ifdef __3DS__
    (void)song;
    return gaussian_blend(s, v.playback.position);
#else
    const Playback& p = v.playback;
    // Above the sample's own rate the cutoff comes down to 20/21 of half the output's rate
    const int64_t step = p.step_size() > 4096 ? kSincStep * 4096 / p.step_size() : kSincStep;
    // Where the sample 2 behind the position lies on the curve, in 2^32nds of its steps, so the curve's middle is
    // where the chip's blend has it
    const int64_t behind = (int64_t(kSincReach * 256) << 32) - ((step * int64_t(p.position & 0xFFF)) >> 12);
    const int64_t first = int64_t(p.position >> 12) - 2 - behind / step;
    const int count = int(((int64_t(2 * kSincReach * 256) << 32) - 1 - behind) / step + behind / step + 1);
    int16_t gathered[kSincMost];
    const int16_t* x = gathered;
    if (first >= 0 && first + count <= int64_t(s.length)) {
        x = s.samples.data() + 3 + first;
    } else {
        for (int k = 0; k < count; ++k) {
            gathered[k] = sample_at(v, song, s, first + k);
        }
    }
    int64_t at = behind % step;
    int64_t sum = 0, total = 0;
    for (int k = 0; k < count; ++k, at += step) {
        const int32_t* curve = kSincCurve.value + (at >> 32);
        const int32_t weight = curve[0] + int32_t((int64_t(curve[1] - curve[0]) * ((at >> 8) & 0xFFFFFF)) >> 24);
        sum += int64_t(weight) * x[k];
        total += weight;
    }
    return float(double(sum) / double(total));
#endif
}

int16_t Mixer::sample_at(const Voice& v, const Song& song, const Sample& s, int64_t k) const
{
    if (k < 0) {
        return v.sample ? 0 : v.run_before[kSincBefore + k];
    }
    if (k >= int64_t(s.length) && !v.sample) {
        const Sample* next = song.at(v.run + 1);
        k -= s.length;
        return next && k < int64_t(next->length) ? next->samples[size_t(3 + k)] : 0;
    }
    if (k >= int64_t(s.length)) {
        if (!s.repeats || s.length <= s.repeat_from) {
            return 0;
        }
        k = s.repeat_from + (k - s.repeat_from) % (s.length - s.repeat_from);
    }
    return s.samples[size_t(3 + k)];
}

void Mixer::play_late(float left, float right, int16_t* out)
{
    const int at = late_next_;
    const float down = late_down_[size_t(at)];
    out[0] = limit(late_[size_t(at) * 2] * (1 - down));
    out[1] = limit(late_[size_t(at) * 2 + 1] * (1 - down));
    // The new pair comes back up from the last peak, or is a new peak turned down to full scale, which the pairs
    // waiting before it ramp down to
    since_peak_ = std::min(since_peak_ + 1, kLookahead);
    float newest = peak_down_ * (1 - kRamp.value[since_peak_]);
    const float loudest = std::max(std::abs(left), std::abs(right));
    if (loudest > kLimit && 1 - kLimit / loudest > newest) {
        newest = 1 - kLimit / loudest;
        peak_down_ = newest;
        since_peak_ = 0;
        for (int k = 1; k < kLookahead; ++k) {
            float& waiting = late_down_[size_t((at + k) % kLookahead)];
            waiting = std::max(waiting, down + (newest - down) * kRamp.value[k]);
        }
    }
    late_[size_t(at) * 2] = left;
    late_[size_t(at) * 2 + 1] = right;
    late_down_[size_t(at)] = newest;
    late_next_ = (at + 1) % kLookahead;
}

void Mixer::fade_out(int index)
{
    const Voice& live = voices_[size_t(index)];
    if (live.playback.envelope.phase == Phase::Off || live.playback.envelope.level == 0) {
        return;
    }
    Voice v = live;
    float sample = 0;
    bool playing = true;
    add_tail(((reverb_voices_ | music_reverb_voices_) & bit(index)) != 0, (limited_voices_ & bit(index)) != 0,
             [&](float& left, float& right) {
                 if (playing) {
                     bool stopped = false;
                     sample = play_voice(v, songs_[size_t(index)], stopped);
                     playing = !stopped;
                 }
                 left = sample * v.volume_left.next() / kOne;
                 right = sample * v.volume_right.next() / kOne;
             });
}

void Mixer::fade_in(int index)
{
    Voice& v = voices_[size_t(index)];
    for (Ramp* volume : {&v.volume_left, &v.volume_right}) {
        const float to = volume->target;
        volume->set(0, true);
        volume->set(to, false);
    }
}

void Mixer::next_clip_pair(float& left, float& right)
{
    left = right = 0;
    if (!clip_) {
        return;
    }
    uint64_t taken = clip_->taken_.load(std::memory_order_relaxed);
    uint64_t waiting = clip_->added_.load(std::memory_order_acquire) - taken;
    // What came after the mixer went past it is skipped, so the clip keeps its time
    const uint64_t skipped = std::min(waiting, clip_missed_);
    taken += skipped;
    waiting -= skipped;
    clip_missed_ -= skipped;
    if (waiting == 0) {
        if ((clip_started_ || game_time_) && !clip_->finished_.load(std::memory_order_acquire)) {
            ++clip_missed_;
        }
        clip_->taken_.store(taken, std::memory_order_release);
        return;
    }
    const size_t at = size_t(taken % ClipSamples::kRoom) * 2;
    const float l = clip_->samples_[at], r = clip_->samples_[at + 1];
    clip_->taken_.store(taken + 1, std::memory_order_release);
    clip_started_ = true;
    const float own = clip_own_.next(), other = clip_other_.next();
    left = std::clamp(l * own + r * other, -32768.0f, 32767.0f);
    right = std::clamp(r * own + l * other, -32768.0f, 32767.0f);
}

void Mixer::render(int16_t* out, int frames)
{
    for (int frame = 0; frame < frames; ++frame) {
        Mix plain, limited;
        // Tails come before the voices, so a voice that stops in this frame leaves a tail that starts in the next
        for (Tail& tail : tails_) {
            if (tail.left_to_play == 0) {
                continue;
            }
            (tail.limited ? limited : plain).add(tail.left[tail.next], tail.right[tail.next], tail.reverb);
            ++tail.next;
            --tail.left_to_play;
        }
        for (int i = 0; i < kVoiceCount; ++i) {
            Voice& v = voices_[size_t(i)];
            if (v.playback.envelope.phase == Phase::Off || (!v.sample && songs_held_)) {
                continue;
            }
            bool stopped = false;
            const float sample = play_voice(v, songs_[size_t(i)], stopped);
            if (!v.sample) {
                drop_song_runs(i, std::min(v.run, songs_[size_t(i)].game_run));
            }
            const float left = sample * v.volume_left.next() / kOne, right = sample * v.volume_right.next() / kOne;
            const bool reverb = ((reverb_voices_ | music_reverb_voices_) & (bit(i))) != 0;
            const bool held = (limited_voices_ & bit(i)) != 0;
            (held ? limited : plain).add(left, right, reverb);
            // A sample that doesn't loop fades out from its last level when it ends
            if (stopped) {
                add_tail(reverb, held, [&](float& tail_left, float& tail_right) {
                    tail_left = left;
                    tail_right = right;
                });
            }
        }
        const float loudest = std::max(std::abs(limited.dry_left), std::abs(limited.dry_right));
        if (loudest * limited_gain_ > kLimit) {
            limited_gain_ = kLimit / loudest;
        } else {
            limited_gain_ += (1 - limited_gain_) * kLimitReleaseStep;
        }
        float dry_left = plain.dry_left + limited.dry_left * limited_gain_;
        float dry_right = plain.dry_right + limited.dry_right * limited_gain_;
        float wet_left = plain.wet_left + limited.wet_left * limited_gain_;
        float wet_right = plain.wet_right + limited.wet_right * limited_gain_;

        float clip_left = 0, clip_right = 0;
        next_clip_pair(clip_left, clip_right);
        clip_left *= clip_volume_left_.next() / kOne;
        clip_right *= clip_volume_right_.next() / kOne;
        // The reverb takes its part of the mix in whole numbers
        int reverb_left = 0, reverb_right = 0;
        if (reverb_enabled_) {
            reverb_.run(int(std::lround(wet_left)), int(std::lround(wet_right)), reverb_left, reverb_right);
        }
        play_late((dry_left + clip_left + float(reverb_left)) * float(main_left_) / kOne,
                  (dry_right + clip_right + float(reverb_right)) * float(main_right_) / kOne, out + frame * 2);
    }
    if (clip_ && clip_->player_ && clip_->wants_more()) {
        clip_->player_->wake();
    }
    // Voices that have gone silent no longer hold the samples they played
    for (int i = 0; i < kVoiceCount; ++i) {
        if (voices_[size_t(i)].playback.envelope.phase == Phase::Off &&
            playing_[size_t(i)].load(std::memory_order_relaxed) != nullptr) {
            playing_[size_t(i)].store(nullptr, std::memory_order_relaxed);
        }
    }
}

}  // namespace audio
