/* Nintendo 3DS ndsp audio backend + direct-from-disc XA cutscene voice streamer
 * driving Elysium's authentic PS1 SPU Mixer + MML2 Music Sequencer!
 * Runs on 3DS Core 1 (when APT grants 30% sys-core time) so Core 0 pays ~0 ms for audio. */
#include "audio/clip_reader.h"
#include "audio/mixer.h"
#include "audio/music.h"
#include "audio/samples.h"
#include "audio/sound_requests.h"
#include "audio/voice_clips.h"
#include "audio/xa_decoder.h"
#include "game_platform/files/game_data.h"
#include "game_platform/sound/game_music.h"
#include "game_platform/sound/game_sound.h"
#include "platform/data_folder.h"
#include "ps1_library/sound_library.h"

#include <3ds.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <vector>

extern "C" {
int32_t CalculateSoundNotePitch(int32_t note);
void elysium_logf(const char *fmt, ...);
}

namespace {

constexpr int kNdsChn       = 0;
constexpr int kBufCount     = 3;
constexpr int kBufFrames    = 1024;  /* ~23.2 ms per buffer @ 44100 Hz */
constexpr int kMixBlock         = 256;
constexpr int kSilenceAfterClip = 30;  /* matches xa::ClipReader filter flush */

audio::SoundRequests g_requests;
audio::SampleStore   g_store;
audio::Mixer         g_mixer;
music::Music         g_music(g_mixer, CalculateSoundNotePitch);

bool                 g_ndsp_ready = false;
std::atomic<bool>    g_audio_muted{false};
std::atomic<bool>    g_audio_paused{false};
std::atomic<bool>    g_audio_quit{false};
std::atomic<uint32_t> g_xa_sectors_read{0};
std::atomic<uint32_t> g_audio_blocks_mixed{0};
std::atomic<uint32_t> g_audio_underruns{0};
Thread               g_mix_thread = nullptr;
LightEvent           g_ndsp_event;
ndspWaveBuf          g_wavebufs[kBufCount]{};
int16_t             *g_pcm_mem = nullptr;

/* ---- XA Cutscene Voice Reader (streams straight from mounted disc::Image!) ---- */
struct XaReading {
    voice_clips::Clip asked{};
    voice_clips::Clip clip{};
    std::string disc_path;
    uint32_t next_sector = 0;
    xa::DecoderState dec_state{};
    std::optional<xa::RateConversion> rate_conv;
    int sample_rate = 37800;
    uint64_t pairs = 0;
    bool heard = false;
    bool broken = false;
    std::shared_ptr<audio::ClipSamples> samples;

    void add_pair(int16_t l, int16_t r, std::vector<float> &out)
    {
        if (!rate_conv) rate_conv.emplace(sample_rate);
        rate_conv->add(l, r, out);
        ++pairs;
    }

    void add_silence(uint64_t count, std::vector<float> &out)
    {
        for (uint64_t i = 0; i < count; ++i) add_pair(0, 0, out);
    }
};

LightLock                    g_xa_lock;
LightEvent                   g_xa_wake;
Thread                       g_xa_thread = nullptr;
std::shared_ptr<XaReading>   g_xa_playing;
std::shared_ptr<XaReading>   g_xa_ready;
uint64_t                     g_xa_ends = 0;

bool same_xa_clip(const XaReading &r, int file, uint32_t first_sector, uint32_t last_sector, int channel)
{
    return r.asked.file == file && r.asked.channel == channel &&
           r.asked.first_sector == first_sector && r.asked.last_sector == last_sector;
}

std::shared_ptr<XaReading> make_xa_reading(int file, uint32_t first_sector, uint32_t last_sector, int channel)
{
    const char *path = voice_clips::xa_file(file);
    if (!path) return nullptr;
    auto r = std::make_shared<XaReading>();
    r->disc_path = path;
    r->asked = {uint8_t(file), uint8_t(channel), first_sector, last_sector};
    r->clip = r->asked;
    const DataFolder &disc = game_data::voice_disc();
    if (disc.region() != Region::Us) {
        int idx = voice_clips::index_of(Region::Us, file, channel, first_sector, last_sector);
        const voice_clips::Clip *found = idx >= 0 ? voice_clips::find(disc.region(), file, idx) : nullptr;
        if (!found) return nullptr;
        r->clip = *found;
    }
    r->next_sector = r->clip.first_sector;
    r->samples = std::make_shared<audio::ClipSamples>(nullptr);
    return r;
}

bool xa_wants_reading(const std::shared_ptr<XaReading> &r)
{
    return r && r->samples && r->samples->wants_more() && r->next_sector <= r->clip.last_sector && !r->broken;
}

void ndsp_callback(void *)
{
    LightEvent_Signal(&g_ndsp_event);
}

void mix_thread_main(void *)
{
    while (!g_audio_quit.load(std::memory_order_relaxed)) {
        if (g_audio_paused.load(std::memory_order_relaxed)) {
            LightEvent_WaitTimeout(&g_ndsp_event, 20 * 1000 * 1000LL);
            continue;
        }
        int done_count = 0;
        for (int i = 0; i < kBufCount; ++i) {
            if (g_wavebufs[i].status == NDSP_WBUF_DONE) ++done_count;
        }
        if (done_count == kBufCount && g_audio_blocks_mixed.load(std::memory_order_relaxed) >= (uint32_t)kBufCount) {
            g_audio_underruns.fetch_add(1, std::memory_order_relaxed);
        }
        bool filled_any = false;
        for (int i = 0; i < kBufCount; ++i) {
            if (g_wavebufs[i].status == NDSP_WBUF_DONE) {
                int16_t *out = g_pcm_mem + i * kBufFrames * 2;
                int left = kBufFrames;
                g_requests.take(g_mixer, g_music);
                while (left > 0) {
                    int step = g_music.advance(std::min(left, kMixBlock));
                    g_mixer.set_music_reverb_voices(g_music.reverb_voices());
                    g_mixer.render(out, step);
                    out += step * 2;
                    left -= step;
                }
                if (g_audio_muted.load(std::memory_order_relaxed)) {
                    std::memset(g_pcm_mem + i * kBufFrames * 2, 0, kBufFrames * 2 * sizeof(int16_t));
                }
                DSP_FlushDataCache(g_pcm_mem + i * kBufFrames * 2, kBufFrames * 2 * sizeof(int16_t));
                ndspChnWaveBufAdd(kNdsChn, &g_wavebufs[i]);
                g_audio_blocks_mixed.fetch_add(1, std::memory_order_relaxed);
                filled_any = true;
            }
        }
        if (!filled_any) {
            LightEvent_WaitTimeout(&g_ndsp_event, 15 * 1000 * 1000LL);
        }
    }
}

void xa_thread_main(void *)
{
    std::vector<uint8_t> sectors;
    std::vector<float> pairs;
    int16_t decoded[xa::kSamplesPerSector];

    while (!g_audio_quit.load(std::memory_order_relaxed)) {
        if (g_audio_paused.load(std::memory_order_relaxed)) {
            LightEvent_WaitTimeout(&g_xa_wake, 25 * 1000 * 1000LL);
            continue;
        }
        std::shared_ptr<XaReading> cur;
        LightLock_Lock(&g_xa_lock);
        if (xa_wants_reading(g_xa_playing)) {
            cur = g_xa_playing;
        } else if (xa_wants_reading(g_xa_ready)) {
            cur = g_xa_ready;
        }
        LightLock_Unlock(&g_xa_lock);

        if (!cur) {
            LightEvent_WaitTimeout(&g_xa_wake, 20 * 1000 * 1000LL);
            continue;
        }

        const uint32_t count = std::min<uint32_t>(16u, cur->clip.last_sector + 1u - cur->next_sector);
        const DataFolder &disc = game_data::voice_disc();
        sectors.clear();
        if (!disc.read_xa_sectors(cur->disc_path, cur->next_sector, count, sectors)) {
            cur->broken = true;
            cur->next_sector = cur->clip.last_sector + 1u;
            cur->samples->finish();
            continue;
        }
        pairs.clear();
        for (uint32_t s = 0; s < count; ++s) {
            const uint8_t *sec = sectors.data() + size_t(s) * xa::kSectorSize;
            xa::SectorInfo info = xa::read_subheader(sec);
            if (!info.audio || info.channel != cur->clip.channel) continue;
            int frames = xa::decode_sector(sec, cur->dec_state, decoded);
            cur->sample_rate = info.sample_rate;
            if (!cur->heard) {
                cur->heard = true;
                uint64_t lead = uint64_t(cur->next_sector + s - cur->clip.first_sector) *
                                uint64_t(cur->sample_rate) / uint64_t(xa::kSectorsPerSecond);
                cur->add_silence(lead, pairs);
            }
            for (int f = 0; f < frames; ++f) {
                if (info.stereo) cur->add_pair(decoded[2 * f], decoded[2 * f + 1], pairs);
                else cur->add_pair(decoded[f], decoded[f], pairs);
            }
        }
        cur->next_sector += count;
        g_xa_sectors_read.fetch_add(count, std::memory_order_relaxed);
        bool done = (cur->next_sector > cur->clip.last_sector);
        if (done) {
            uint64_t length = uint64_t(cur->clip.last_sector + 1u - cur->clip.first_sector) *
                              uint64_t(cur->sample_rate) / uint64_t(xa::kSectorsPerSecond);
            if (cur->pairs + kSilenceAfterClip < length) {
                cur->add_silence(length - cur->pairs - kSilenceAfterClip, pairs);
            }
            if (cur->pairs > 0) {
                cur->add_silence(kSilenceAfterClip, pairs);
            }
        }
        LightLock_Lock(&g_xa_lock);
        if (cur == g_xa_playing || cur == g_xa_ready) {
            if (!pairs.empty()) {
                cur->samples->add(pairs.data(), int(pairs.size() / 2));
            }
            if (done) {
                cur->samples->finish();
            }
        }
        LightLock_Unlock(&g_xa_lock);
    }
}

}  // namespace

/* ---- Public 3DS audio lifecycle ---- */
extern "C" {

bool snd_3ds_is_ready(void) { return g_ndsp_ready; }
void snd_3ds_set_muted(bool muted) { g_audio_muted.store(muted, std::memory_order_relaxed); }
void snd_3ds_set_paused(bool paused)
{
    g_audio_paused.store(paused, std::memory_order_relaxed);
    if (g_ndsp_ready) {
        ndspChnSetPaused(kNdsChn, paused);
    }
    if (!paused) {
        LightEvent_Signal(&g_ndsp_event);
        LightEvent_Signal(&g_xa_wake);
    }
}
void snd_3ds_get_stats(uint32_t *blocks, uint32_t *xa_secs, uint32_t *underruns)
{
    if (blocks)    *blocks    = g_audio_blocks_mixed.load(std::memory_order_relaxed);
    if (xa_secs)   *xa_secs   = g_xa_sectors_read.load(std::memory_order_relaxed);
    if (underruns) *underruns = g_audio_underruns.load(std::memory_order_relaxed);
}

bool snd_3ds_init(void)
{
    LightLock_Init(&g_xa_lock);
    LightEvent_Init(&g_ndsp_event, RESET_ONESHOT);
    LightEvent_Init(&g_xa_wake, RESET_ONESHOT);

    /* Lock 3DS mixer to authentic PS1 4-pt Gaussian (never heavy 136-tap Kaiser Sinc on ARM11 Core 1) */
    g_mixer.set_detailed(false);
    g_audio_underruns.store(0, std::memory_order_relaxed);
    sound_library::connect(&g_requests, &g_store, &g_mixer);
    game_music::connect(&g_requests, &g_store);

    if (R_FAILED(ndspInit())) {
        elysium_logf("WARN: ndspInit failed (no dspfirm.cdc?) - running silent");
        return false;
    }
    g_ndsp_ready = true;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(kNdsChn);
    ndspChnSetInterp(kNdsChn, NDSP_INTERP_LINEAR);
    ndspChnSetRate(kNdsChn, float(audio::kSampleRate));
    ndspChnSetFormat(kNdsChn, NDSP_FORMAT_STEREO_PCM16);
    float mix[12] = {1.0f, 1.0f};
    ndspChnSetMix(kNdsChn, mix);
    ndspSetCallback(ndsp_callback, nullptr);

    g_pcm_mem = (int16_t *)linearAlloc(kBufCount * kBufFrames * 2 * sizeof(int16_t));
    if (!g_pcm_mem) {
        elysium_logf("ERR: linearAlloc audio PCM failed");
        ndspExit();
        g_ndsp_ready = false;
        return false;
    }
    std::memset(g_pcm_mem, 0, kBufCount * kBufFrames * 2 * sizeof(int16_t));
    for (int i = 0; i < kBufCount; ++i) {
        std::memset(&g_wavebufs[i], 0, sizeof(ndspWaveBuf));
        g_wavebufs[i].data_vaddr = g_pcm_mem + i * kBufFrames * 2;
        g_wavebufs[i].nsamples   = kBufFrames;
        g_wavebufs[i].status     = NDSP_WBUF_DONE;
    }

    /* Request Core 1 CPU share (works on BOTH Old 3DS & New 3DS!) */
    int core_id = 0;
    if (R_SUCCEEDED(APT_SetAppCpuTimeLimit(30))) {
        core_id = 1;
    }
    s32 main_prio = 0x30;
    svcGetThreadPriority(&main_prio, CUR_THREAD_HANDLE);

    g_audio_quit.store(false);
    g_mix_thread = threadCreate(mix_thread_main, nullptr, 32 * 1024, std::max<s32>(0x18, main_prio - 2), core_id, false);
    g_xa_thread  = threadCreate(xa_thread_main,  nullptr, 32 * 1024, std::min<s32>(0x3E, main_prio + 2), core_id, false);

    elysium_logf("ndsp 44.1kHz stereo audio initialized (core=%d, 3x%d wavebufs)", core_id, kBufFrames);
    return true;
}

void snd_3ds_shutdown(void)
{
    g_audio_quit.store(true);
    LightEvent_Signal(&g_ndsp_event);
    LightEvent_Signal(&g_xa_wake);
    if (g_mix_thread) { threadJoin(g_mix_thread, U64_MAX); threadFree(g_mix_thread); g_mix_thread = nullptr; }
    if (g_xa_thread)  { threadJoin(g_xa_thread,  U64_MAX); threadFree(g_xa_thread);  g_xa_thread  = nullptr; }
    if (g_ndsp_ready) {
        ndspSetCallback(nullptr, nullptr);
        ndspChnWaveBufClear(kNdsChn);
        ndspExit();
        g_ndsp_ready = false;
    }
    if (g_pcm_mem) { linearFree(g_pcm_mem); g_pcm_mem = nullptr; }
}

}  // extern "C"

/* ---- game_sound namespace (called by disc_requests.cpp & sound_library.cpp) ---- */
namespace game_sound {

void connect(audio::SoundRequests &) {}
void wait_for_voice_reader() {}
void disconnect() {}
void prepare_clip(int file, uint32_t first_sector, uint32_t last_sector, int channel)
{
    LightLock_Lock(&g_xa_lock);
    if (g_xa_ready && same_xa_clip(*g_xa_ready, file, first_sector, last_sector, channel)) {
        LightLock_Unlock(&g_xa_lock);
        return;
    }
    g_xa_ready = make_xa_reading(file, first_sector, last_sector, channel);
    LightLock_Unlock(&g_xa_lock);
    LightEvent_Signal(&g_xa_wake);
}

void start_clip(int file, uint32_t first_sector, uint32_t last_sector, int channel)
{
    stop_clip();

    LightLock_Lock(&g_xa_lock);
    std::shared_ptr<XaReading> r;
    if (g_xa_ready && same_xa_clip(*g_xa_ready, file, first_sector, last_sector, channel)) {
        r = std::move(g_xa_ready);
    } else {
        r = make_xa_reading(file, first_sector, last_sector, channel);
    }
    if (!r) {
        LightLock_Unlock(&g_xa_lock);
        return;
    }
    g_xa_playing = r;
    uint64_t sector_count = (r->clip.last_sector >= r->clip.first_sector)
                                ? uint64_t(r->clip.last_sector + 1u - r->clip.first_sector)
                                : 0ULL;
    g_xa_ends = sound_library::samples() +
                sector_count * uint64_t(audio::kSampleRate) / uint64_t(xa::kSectorsPerSecond);
    g_requests.play_clip(r->samples.get());
    LightLock_Unlock(&g_xa_lock);
    LightEvent_Signal(&g_xa_wake);
}

void stop_clip()
{
    LightLock_Lock(&g_xa_lock);
    g_requests.stop_clip();
    if (g_xa_playing && g_xa_playing->samples) {
        g_requests.keep(std::move(g_xa_playing->samples));
    }
    g_xa_playing.reset();
    LightLock_Unlock(&g_xa_lock);
}

bool clip_playing()
{
    LightLock_Lock(&g_xa_lock);
    bool playing = g_xa_playing && sound_library::samples() < g_xa_ends;
    LightLock_Unlock(&g_xa_lock);
    return playing;
}

void set_clip_mix(int volume, bool mono)
{
    g_requests.set_clip_mix(uint8_t(volume), mono);
}

void note_clip(int) {}
void note_voice(char, int, uint32_t) {}
void note_text(const char *) {}

}  // namespace game_sound
