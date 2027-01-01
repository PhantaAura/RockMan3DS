// The game's disc requests, answered in order at the next ProcessPendingDatLoads by reading the files.
// Bit 1 of g_discRequestFlags is set while one waits, and bit 2 (the drive still moving) never is.
#include "game_platform/files/game_data.h"
#include "game_platform/game_prefix.h"
#include "game_platform/sound/game_sound.h"
#include "ps1_library/sound_library.h"
#include "platform/data_folder.h"
#include "platform/disc_container.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <future>
#include <span>
#include <string>
#include <vector>

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4201)  // the game's unnamed structs inside unions
#endif
extern "C" {
#include "audio_data.h"
#include "audio_functions.h"
#include "audio_voice_parameters.h"
#include "game_functions.h"
#include "game_globals.h"
#include "gameplay_state.h"
#include "main_audio_stream.h"
#include "main_disc.h"
#include "main_disc_queue_dispatch.h"
#include "main_disc_segment.h"
#include "main_state_words.h"
#include "scene_dat_tables.h"
}
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace {

enum class Kind : uint8_t { File, Sound, Clip, Pause, Song };

struct Request {
    Kind kind;
    uint32_t number = 0;          // the file, the sound or the clip's voice file
    uint32_t first = 0;           // a file's first sector to read, or the clip's
    uint32_t size = UINT32_MAX;   // how many bytes of the file to read
    uint32_t last_sector = 0;     // the clip's
    uint8_t channel = 0, volume = 0;
};

// As many as the PS1's queue holds (g_discRequestQueue)
constexpr int kQueueLength = 16;
Request g_queue[kQueueLength];
int g_waiting = 0;
bool g_songStarted = false;

// The clip that plays, as the PS1's disc layer keeps it (g_discReadState +0x4A, +0x50 and +0x51)
uint8_t g_clipVolume = 0;  // the request's volume times the game's voice volume
int8_t g_fadeLevel = 0;
int8_t g_fadeStep = 0;     // taken off the level each pass while the clip fades out

// The song's request as QueueAudioStream writes it, which InitAudioStream reads through g_currentDiscRequest
MainDiscRequest g_songRequest;
bool g_headFinished = false;  // ShiftDiscRequestQueue was called
std::future<std::vector<uint8_t>> g_songReading;
std::vector<uint8_t> g_song;
bool g_songBroken = false;  // a run of it can't be placed, which was noted once

// The stage whose scene plays the staff roll's song (Stage57Event_StartPicturesAndMusic). The song is read along with
// its files.
constexpr int kStaffRollStage = 0x57;

void start_reading_song(unsigned file)
{
    if (g_songReading.valid() || !g_song.empty()) {
        return;
    }
    const DataFolder& disc = game_data::voice_disc();
    if (file >= disc.files().size()) {
        SDL_Log("The game asked for its file %u as the staff roll's song, which doesn't exist", file);
        g_songBroken = true;
        return;
    }
    const std::string path = disc.files()[file].path;
    g_songReading = std::async(std::launch::async, [&disc, path] {
        std::vector<uint8_t> bytes;
        if (!disc.read_file(path, bytes)) {
            SDL_Log("The staff roll's song %s can't be read", path.c_str());
            bytes.clear();
        }
        return bytes;
    });
}

void end_song()
{
    g_songStarted = false;
    g_songBroken = false;
    g_song = std::vector<uint8_t>();
}

template <typename Type>
Type read_as(const uint8_t* bytes)
{
    Type value;
    std::memcpy(&value, bytes, sizeof(value));
    return value;
}

// A part as BeginDiscStreamSector and CopyDiscStreamSector leave it, with _00 naming its channel's buffer
void place_song_part(AudioStreamState& state, const disc_container::Chunk& part)
{
    const MainDiscStreamHeader header =
        read_as<MainDiscStreamHeader>(part.header.data() + offsetof(MainDiscStreamSector, header));
    if (header.kind.bytes.kind != 0) {
        for (int number = 1; number >= 0; --number) {
            AudioStreamChannel& channel = state.channels[number];
            if (channel.enabled) {
                channel.bufferReady[channel._00] = 1;
                channel._00 ^= 1;
            }
        }
        return;
    }
    const int channel_number = header.kind.bytes.slot;
    if (channel_number < 0 || channel_number >= MAIN_DISC_STREAM_BUFFER_COUNT ||
        part.data.size() > (1u << MAIN_DISC_STREAM_BUFFER_SHIFT)) {
        SDL_Log("A part of the staff roll's song is for channel %d with %zu bytes, which no buffer takes",
                channel_number, part.data.size());
        return;
    }
    AudioStreamChannel& channel = state.channels[channel_number];
    sound_library::keep_song_part(MAIN_DISC_STREAM_BUFFER_ADDRESS + ((channel._00 * MAIN_DISC_STREAM_BUFFER_COUNT +
                                                                      channel_number) << MAIN_DISC_STREAM_BUFFER_SHIFT),
                                  part.data.data(), part.data.size());
    channel.endOfData[channel._00] = header.kind.bytes.bufferStatus;
    channel.enabled = 1;
    channel.loadedPart = header.part;
}

// The run of the song at state.nextSector that the stream asks for, up to the sector whose first word is 0. The game's disc
// requests are finished at once, so a read of the song still going on is waited for.
void read_song_run(AudioStreamState& state)
{
    if (g_songReading.valid()) {
        g_song = g_songReading.get();
    }
    constexpr uint32_t kSector = disc_container::kSectorSize;
    const size_t start = size_t(state.nextSector - g_currentDiscRequest->sector) * kSector;
    const uint32_t sectors = (state.nextSizeBytes >> 11) + (state.nextSizeBytes % kSector != 0) + 1;
    size_t end = start;
    uint32_t walked = 0;
    while (walked < sectors && end + kSector <= g_song.size() &&
           read_as<AudioStreamSector>(g_song.data() + end).kind.word != 0) {
        const uint32_t length =
            std::max<uint32_t>(read_as<uint32_t>(g_song.data() + end + offsetof(MainDiscStreamSector, sectorCount)), 1u);
        end += size_t(length) * kSector;
        walked += length;
    }
    std::vector<disc_container::Chunk> parts;
    std::string error = "the run has no end within its sectors";
    if (walked >= sectors || end + kSector > g_song.size() ||
        !disc_container::read_chunks(std::span(g_song).subspan(start, end - start), parts, error)) {
        SDL_Log("The staff roll's song can't be read at its sector %zu: %s", start / kSector, error.c_str());
        g_songBroken = true;
        return;
    }
    state.channels[0].enabled = 0;
    state.channels[1].enabled = 0;
    for (const disc_container::Chunk& part : parts) {
        if (part.type == disc_container::kStaffRollStream) {
            place_song_part(state, part);
        } else if (part.type == disc_container::kImage || part.type == disc_container::kCompressedImage) {
            game_data::upload_image(part);
        } else {
            SDL_Log("The staff roll's song has a part of type %u, which isn't placed", part.type);
        }
    }
    const AudioStreamSector next = read_as<AudioStreamSector>(g_song.data() + end);
    state.nextSector = g_currentDiscRequest->sector + next.nextSectorOffset;
    state.nextSizeBytes = next.nextSizeBytes;
    state.endOfStream = next.flags;
    state.transferPending = 0;
}

// From the game's voice tables (GetDiscSegment)
bool find_clip(int clip, Request& request)
{
    const MainDiscSegment* segment = GetDiscSegment(uint32_t(clip));
    if (!segment) {
        return false;
    }
    request.number = segment->fileBankIndex;
    request.first = uint32_t(segment->sectorOffsetHigh) << 16 | segment->sectorOffsetLow;
    request.last_sector = uint32_t(segment->stream.bytes.sectorEndOffsetHigh) << 16 | segment->stream.bytes.sectorEndOffsetLow;
    request.channel = segment->stream.bytes.flags & 0x1F;
    return true;
}

void queue(const Request& request)
{
    if (g_waiting == kQueueLength) {
        SDL_Log("The game asked for more than %d disc requests at once", kQueueLength);
        return;
    }
    g_queue[g_waiting++] = request;
    g_discRequestFlags |= 1;
}

// The CD drive's mix for one level, as FadeDiscVolumeToZero and FadeDiscVolumeFromZero set it
void mix(int level)
{
    game_sound::set_clip_mix(level, g_gameplayState.monoSound != 0);
}

// What PauseDisc does to the voice
void stop_clip()
{
    game_sound::stop_clip();
    if (g_discVoicePlaybackFlags != 0) {
        mix(0);
        g_discVoicePlaybackFlags = 0;
    }
}

// False while the request holds the queue, as the staff roll's song does until it ends
bool answer(const Request& request)
{
    switch (request.kind) {
    case Kind::File:
        // ReadDiscFileSectors starts with PauseDisc, as the drive can't read and play a clip at once
        stop_clip();
        if (request.size == UINT32_MAX) {
            game_data::load_file(request.number);
        } else {
            game_data::load_file_part(request.number, request.first, request.size);
        }
        if (request.number == unsigned(g_stageFiles[kStaffRollStage])) {
            start_reading_song(g_audioStreamFiles[0].fileIndex);
        }
        return true;
    case Kind::Sound:
        PlaySoundAlways(int(request.number));
        return true;
    case Kind::Clip:
        // As RunDiscVoiceRequest and DiscVoiceReadCallback start it
        g_clipVolume = uint8_t(request.volume * g_audioState.streamVolume / AUDIO_MAX_VOLUME);
        g_fadeStep = 0;
        mix(g_clipVolume);
        game_sound::start_clip(int(request.number), request.first, request.last_sector, request.channel);
        g_discVoicePlaybackFlags = 1;
        return true;
    case Kind::Pause:
        stop_clip();
        return true;
    case Kind::Song:
        if (!g_songStarted) {
            g_songStarted = true;
            start_reading_song(g_songRequest.fileIndex);
        }
        g_currentDiscRequest = &g_songRequest;
        g_headFinished = false;
        UpdateAudioStream(&g_discReadState);
        if (!g_headFinished) {
            return false;
        }
        end_song();
        return true;
    }
    return true;
}

}  // namespace

extern "C" {

void QueueDiscFile(uint32_t fileIndex)
{
    queue({Kind::File, fileIndex});
}

void QueueDiscFileRange(uint32_t fileIndex, uint32_t sectorOffset, uint32_t sizeBytes)
{
    queue({Kind::File, fileIndex, sectorOffset, sizeBytes});
}

void QueueDiscSeek(uint32_t) {}
void QueueDiscSeekFromSector(uint32_t, uint32_t) {}
void QueueMissingDiscFileRequest(void) {}
void SetPendingDiscFileSeek(int) {}

void QueueDiscSound(uint32_t value)
{
    queue({Kind::Sound, value});
}

// The game moves the drive to a clip before playing it, so its start is read ahead
void QueueVoiceClipSeek(uint32_t clip)
{
    Request request{Kind::Clip};
    if (find_clip(int(clip), request)) {
        game_sound::prepare_clip(int(request.number), request.first, request.last_sector, request.channel);
    }
}

// Where the drive goes back to after reading files, -1 for nowhere
void SetPendingVoiceClipSeek(int clip)
{
    Request request{Kind::Clip};
    if (clip >= 0 && find_clip(clip, request)) {
        game_sound::prepare_clip(int(request.number), request.first, request.last_sector, request.channel);
    }
}

// The clip's place on the US disc from the game's voice tables, and its volume in the upper half of `value`
void QueueDiscVoiceClip(int value)
{
    Request request{Kind::Clip};
    if (!find_clip(value & 0xFFFF, request)) {
        return;
    }
    game_sound::note_clip(value);
    request.volume = uint8_t((value >> 16) + 100);
    queue(request);
}

void PlayVoiceClip(uint32_t clip)
{
    QueueDiscVoiceClip(int(clip));
}

void PauseCurrentStream(void)
{
    queue({Kind::Pause});
}

void QueueAudioStream(int index)
{
    const AudioStreamFile& stream = g_audioStreamFiles[index];
    g_songRequest.fileIndex = stream.fileIndex;
    g_songRequest.sector = GetDiscFileRecord(g_discFileTableIndex, stream.fileIndex)->sector;
    g_songRequest.args.stream.pitchAndAdsr1 = stream.pitch | uint32_t(stream.adsr1) << 16;
    g_songRequest.args.stream.adsr2 = stream.adsr2;
    ZeroWordRange(&g_audioStreamState, &g_audioStreamState.transferChannels);
    queue({Kind::Song});
}

void ReadAudioStreamSectors(DiscReadState*, AudioStreamState* state)
{
    if (state->transferPending && !g_songBroken) {
        read_song_run(*state);
    }
    // While audio channel 4 fades, the voices that aren't muted follow its level
    if (g_audioChannelFades[4].active) {
        for (int number = 1; number >= 0; --number) {
            const AudioStreamChannel& channel = state->channels[number];
            if (!channel.muted) {
                const int level = g_audioState.channelLevels[4];
                const int left = (channel.volumeLeft * level >> 14) * g_musicVolume / AUDIO_MAX_VOLUME;
                const int right = (channel.volumeRight * level >> 14) * g_musicVolume / AUDIO_MAX_VOLUME;
                SpuSetVoiceVolume(number, short(left), short(right));
            }
        }
    }
}

void SetSongLevelToFull(void)
{
    g_audioState.channelLevels[4] = AUDIO_FULL_VOLUME;
}

// StopAudioStream ends the song's request with it
void ShiftDiscRequestQueue(void)
{
    g_headFinished = true;
}

void BeginCurrentStreamFade(uint32_t value)
{
    const uint32_t flags = g_discVoicePlaybackFlags;
    if (flags != 0) {
        g_fadeStep = int8_t(0u - value);
        g_fadeLevel = 0x7F;
        g_discVoicePlaybackFlags = flags & ~2u;
    }
}

int PauseDisc(void)
{
    stop_clip();
    return 0;
}

// Bit 1 stays as it is until a request finishes, as on the PS1
void ClearDiscRequestQueue(void)
{
    g_waiting = 0;
    end_song();
}

void InitializeDiscSystem(void)
{
    ClearDiscRequestQueue();
    g_discRequestFlags = 0;
}

void ProcessPendingDatLoads(void)
{
    sound_library::update_stream();
    int done = 0;
    while (done < g_waiting && answer(g_queue[done])) {
        ++done;
    }
    for (int i = done; i < g_waiting; ++i) {
        g_queue[i - done] = g_queue[i];
    }
    g_waiting -= done;
    // ShiftDiscRequestQueue clears it when a finished request leaves the queue empty
    if (done > 0 && g_waiting == 0) {
        g_discRequestFlags &= ~1;
    }
    // The fade and the clip's end, as the PS1 checks them after its requests
    if (g_discVoicePlaybackFlags != 0) {
        if (g_fadeStep != 0) {
            if (-g_fadeStep >= g_fadeLevel) {
                g_fadeStep = 0;
                g_fadeLevel = 0;
                g_clipVolume = 0;
                stop_clip();
            }
            g_fadeLevel = int8_t(g_fadeLevel + g_fadeStep);
            mix(g_clipVolume * g_fadeLevel * g_audioState.streamVolume / (AUDIO_MAX_VOLUME * AUDIO_MAX_VOLUME));
        }
        if (!game_sound::clip_playing()) {
            stop_clip();
            g_fadeStep = 0;
            g_fadeLevel = 0;
            g_clipVolume = 0;
        }
    }
}

}  // extern "C"
