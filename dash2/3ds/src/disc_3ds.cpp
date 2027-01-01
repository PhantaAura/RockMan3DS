#include "game_platform/text/disc_text.h"
/* Direct PS1 .cue/.bin/.iso disc reader, chunk loader, and atomic SD save manager
 * for Elysium-3DS (Nintendo 3DS). Reads on-demand from sdmc:/3ds/RockManDash2/ with
 * zero full-disc RAM caching and zero extraction required! */
#include "game_platform/files/game_data.h"
#include "game_platform/game_prefix.h"
#include "game_platform/sound/sound_loading.h"
#include "platform/data_folder.h"
#include "platform/disc_container.h"
#include "platform/disc_image.h"

#include <3ds.h>
#include "mods.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <filesystem>
#include <mutex>
#include <set>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

extern "C" {
#include "game_globals.h"
extern uint8_t *g_playerMeshes[21];
#include "game_macros.h"
#include "main_disc_buffers.h"
#include "main_disc_image_header.h"
void elysium_logf(const char *fmt, ...);
void gpu_3ds_upload_vram(int x, int y, int w, int h, const uint16_t *pixels);
}

/* ---- Global mounted PS1 disc state (shared with DataFolder + XA audio thread) ---- */
namespace {

disc::Image g_disc_image;
std::mutex  g_disc_mutex;
bool        g_disc_open = false;
DataFolder  g_data_folder;
std::string g_saves_dir = "sdmc:/3ds/RockManDash2/saves";
std::set<int> g_used_slots;
game_data::WriteResult g_last_write = game_data::WriteResult::kWritten;

uint8_t *const kModelBuffers[2] = {
    reinterpret_cast<uint8_t *>(MAIN_DISC_MODEL_BUFFER_1),
    reinterpret_cast<uint8_t *>(MAIN_DISC_MODEL_BUFFER_0)
};
uint8_t *const kMapBuffers[2] = {g_mapFileBuffer1, g_mapFileBuffer0};

inline uint8_t *double_buffer(uint8_t *const (&buffers)[2], uint8_t index, uint8_t select)
{
    return buffers[(select != 0) != (index != 0) ? 1 : 0];
}

void copy_to(uint8_t *place, const disc_container::Chunk &chunk)
{
    const size_t offset = size_t(place - g_fileMemory);
    if (place < g_fileMemory || offset + chunk.data.size() > FILE_MEMORY_SIZE) {
        elysium_logf("WARN: chunk type %u (%zu B) out of g_fileMemory", chunk.type, chunk.data.size());
        return;
    }
    std::memcpy(place, chunk.data.data(), chunk.data.size());
}

void copy_to_address(uint32_t address, const disc_container::Chunk &chunk)
{
    if (address < FILE_MEMORY_START) {
        elysium_logf("WARN: chunk type %u below FILE_MEMORY_START (0x%08X)", chunk.type, address);
        return;
    }
    const size_t rel = size_t(address - FILE_MEMORY_START);
    if (rel + chunk.data.size() > FILE_MEMORY_SIZE) {
        elysium_logf("WARN: chunk type %u doesn't fit at 0x%08X", chunk.type, address);
        return;
    }
    /* Volatile base prevents GCC from folding (g_fileMemory - 0x8010C000) into an
     * out-of-range 3DSX relocation with sub=8 (which Citra/Azahar/hbl reject!). */
    uint8_t *volatile base = g_fileMemory;
    copy_to(base + rel, chunk);
}

bool is_code(const disc_container::Chunk &chunk)
{
    constexpr uint32_t kModels = 0x80110000, kSubScreen = 0x801D6800;
    return chunk.type == disc_container::kProgramCode &&
           (chunk.destination < kModels || chunk.destination == kSubScreen);
}

void place_chunk(const disc_container::Chunk &chunk)
{
    const uint8_t *header = chunk.header.data();
    const uint32_t destination = chunk.destination;
    switch (chunk.type) {
    case disc_container::kProgramCode:
        if (!is_code(chunk)) copy_to_address(destination, chunk);
        break;
    case disc_container::kImage:
    case disc_container::kCompressedImage:
        game_data::upload_image(chunk);
        break;
    case disc_container::kCompressed4:
        copy_to_address(destination, chunk);
        break;
    case disc_container::kStoredData10:
        copy_to(double_buffer(kModelBuffers, g_modelBufferIndex, header[disc_container::kStoredBufferAt]) + destination, chunk);
        break;
    case disc_container::kStoredData11:
        copy_to(double_buffer(kMapBuffers, g_mapBufferIndex, header[disc_container::kStoredBufferAt]) + destination, chunk);
        break;
    case disc_container::kCompressed12:
        copy_to(double_buffer(kModelBuffers, g_modelBufferIndex, header[disc_container::kCompressedBufferAt]) + destination, chunk);
        break;
    case disc_container::kCompressed13:
        copy_to(double_buffer(kMapBuffers, g_mapBufferIndex, header[disc_container::kCompressedBufferAt]) + destination, chunk);
        break;
    case disc_container::kMessageText:
    case disc_container::kCompressed20:
        copy_to(g_loadedMessages, chunk);
        break;
    case disc_container::kCompressed19:
        break;
    case disc_container::kSoundBank5:
    case disc_container::kSoundBank14:
    case disc_container::kStoredMusic8:
    case disc_container::kCompressedMusic9:
    case disc_container::kStoredMusic15:
    case disc_container::kCompressedMusic:
        LoadSoundPart(chunk.type, chunk.header.data(), chunk.data.data(), uint32_t(chunk.data.size()));
        break;
    default:
        break;
    }
}

bool ends_with_ci(const std::string &s, const char *suf)
{
    size_t sl = std::strlen(suf);
    if (s.size() < sl) return false;
    for (size_t i = 0; i < sl; i++) {
        if (std::tolower((unsigned char)s[s.size() - sl + i]) != std::tolower((unsigned char)suf[i])) return false;
    }
    return true;
}

std::string find_disc_in_dir(const char *dir_path)
{
    DIR *d = opendir(dir_path);
    if (!d) return {};
    std::string cue, bin, iso;
    while (struct dirent *ent = readdir(d)) {
        std::string name = ent->d_name;
        if (name == "." || name == "..") continue;
        std::string full = std::string(dir_path) + "/" + name;
        if (ends_with_ci(name, ".cue") && cue.empty()) cue = full;
        else if ((ends_with_ci(name, ".bin") || ends_with_ci(name, ".img")) && bin.empty()) {
            /* Prefer Track 1 if multiple bins */
            if (name.find("Track 2") == std::string::npos) bin = full;
        } else if (ends_with_ci(name, ".iso") && iso.empty()) iso = full;
    }
    closedir(d);
    if (!cue.empty()) return cue;
    if (!bin.empty()) return bin;
    return iso;
}

std::string save_path_for(int slot)
{
    char buf[160];
    std::snprintf(buf, sizeof(buf), "%s/save%d.dat", g_saves_dir.c_str(), slot + 1);
    return buf;
}

void scan_save_slots()
{
    g_used_slots.clear();
    for (int slot = 0; slot < 15; slot++) {
        struct stat st{};
        std::string p = save_path_for(slot);
        if ((stat(p.c_str(), &st) == 0 && st.st_size > 0) ||
            (stat((p + ".bak").c_str(), &st) == 0 && st.st_size > 0)) {
            g_used_slots.insert(slot);
        }
    }
}

}  // namespace

#include "mod_loader.inc"

/* ---- DataFolder implementation backed directly by disc::Image (zero extraction!) ---- */
const char *region_folder_name(Region r)
{
    return r == Region::Japan ? "jp" : r == Region::Europe ? "eu" : "us";
}

const char *region_display_name(Region r)
{
    return r == Region::Japan ? "Japanese (SLPS-02711)" : r == Region::Europe ? "European" : "USA (SLUS-01140)";
}

std::filesystem::path default_data_root() { return "sdmc:/3ds/RockManDash2"; }

const char *DataFolder::program_file(Region r)
{
    return r == Region::Japan ? "SLPS_027.11" : "SLUS_011.40";
}

std::string DataFolder::normalize_path(std::string_view path)
{
    std::string out;
    for (char c : path) {
        if (c == '\\') c = '/';
        if (c == ';') break;
        if (c == '/' && out.empty()) continue;
        out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

const DataFolder::File *DataFolder::find(std::string_view path) const
{
    const std::string wanted = normalize_path(path);
    for (const File &e : files_) {
        if (e.path == wanted) return &e;
    }
    return nullptr;
}

bool DataFolder::open(const std::filesystem::path &root, Region region, std::vector<File> files, std::string &)
{
    region_ = region;
    folder_ = root;
    files_ = std::move(files);
    return !files_.empty();
}

bool DataFolder::read_file(std::string_view path, std::vector<uint8_t> &out) const
{
    const File *e = find(path);
    if (!e || !g_disc_open) return false;
    std::lock_guard<std::mutex> lock(g_disc_mutex);
    out.resize(e->bytes);
    uint8_t sector_buf[disc::kUserDataSize];
    uint32_t copied = 0;
    for (uint32_t s = 0; s < e->sectors && copied < e->bytes; s++) {
        if (!dashmods::read(e->disc_sector + s, sector_buf)) {
            out.clear();
            return false;
        }
        uint32_t chunk = std::min<uint32_t>(disc::kUserDataSize, e->bytes - copied);
        std::memcpy(out.data() + copied, sector_buf, chunk);
        copied += chunk;
    }
    return true;
}

bool DataFolder::read_xa_sectors(std::string_view path, uint32_t first, uint32_t count, std::vector<uint8_t> &out) const
{
    const File *e = find(path);
    if (!e || !g_disc_open || !g_disc_image.has_subheaders()) return false;
    if (first + count > e->sectors || first + count < first) return false;
    std::lock_guard<std::mutex> lock(g_disc_mutex);
    out.resize(size_t(count) * kXaSectorSize);
    for (uint32_t i = 0; i < count; i++) {
        if (!g_disc_image.read_mode2(e->disc_sector + first + i, out.data() + size_t(i) * kXaSectorSize)) {
            return false;
        }
    }
    return true;
}

// Four images in Kion's public patch expand one sector into the following
// palette. Preserve both by inserting the original palette in the temporary
// file buffer. Keep PS1 offsets for partial file requests.
static bool parse_disc_file(const DataFolder::File &file, std::vector<uint8_t> &raw,
                            std::vector<disc_container::Chunk> &chunks, std::string &error)
{
    struct Spill { uint32_t sector, stride, checksum; };
    constexpr Spill spills[] = {{11105,4,0x4f7d7cbe}, {12894,6,0x2da519f5}, {46516,5,0x5ccfe743}, {46490,5,0x96be402d}};
    constexpr size_t sector = disc_container::kSectorSize;
    // Process the two ST47T overlaps in descending order to keep indices stable.
    size_t inserted[sizeof(spills) / sizeof(spills[0])], count = 0;
    if (dashmods::pack) for (const auto &s : spills) {
        const uint32_t index = s.sector - file.disc_sector;
        if (index < s.stride || index >= raw.size() / sector) continue;
        size_t pos = index * sector;
        if (dashmods::checksum(raw.data() + pos) != s.checksum) continue;
        uint8_t palette[sector];
        {
            std::lock_guard<std::mutex> lock(g_disc_mutex);
            if (!g_disc_image.read_user_data(s.sector, palette)) return false;
        }
        auto *image = raw.data() + pos - s.stride * sector;
        if (palette[0] != disc_container::kImage || palette[8] != 1 ||
            image[0] != disc_container::kCompressedImage || image[8] != s.stride) return false;
        ++image[8];
        raw.insert(raw.begin() + pos + sector, palette, palette + sector);
        inserted[count++] = pos;
    }
    if (!disc_container::read_chunks(raw, chunks, error)) return false;
    for (auto &chunk : chunks) {
        for (size_t i = count; i > 0; --i) {
            if (chunk.offset > inserted[i - 1]) chunk.offset -= sector;
        }
    }
    return true;
}

// The console does not run the desktop text manager. Load one file at a time
// so that the stage overlays don't all occupy Old 3DS memory at startup.
static bool load_disc_text(bool english, std::string &path)
{
    std::vector<disc_container::Chunk> chunks;
    int loaded = 0;
    for (int i = 0; i < g_discTextCount; ++i) {
        const DiscText &table = g_discTexts[i];
        const auto &place = english ? table.us : table.japanese;
        if (!place.size) continue;
        const char *name = place.file ? place.file : g_data_folder.boot_file();
        if (path != name) {
            path = name;
            chunks.clear();
            std::vector<uint8_t> raw;
            if (!g_data_folder.read_file(path, raw)) return false;
            if (!place.file) {
                if (raw.size() < 0x800 || memcmp(raw.data(), "PS-X EXE", 8)) return false;
                auto &program = chunks.emplace_back();
                program.type = disc_container::kProgramCode;
                memcpy(&program.destination, raw.data() + 0x18, 4);
                program.data.assign(raw.begin() + 0x800, raw.end());
            } else {
                std::string error;
                const auto *file = g_data_folder.find(path);
                if (!file || !parse_disc_file(*file, raw, chunks, error)) return false;
            }
        }
        bool found = false;
        for (const auto &chunk : chunks) {
            if (chunk.type != disc_container::kProgramCode && chunk.type != disc_container::kCompressed4) continue;
            if (place.address < chunk.destination || place.size > table.room) continue;
            size_t offset = place.address - chunk.destination;
            if (offset > chunk.data.size() || place.size > chunk.data.size() - offset) continue;
            memcpy(table.table, chunk.data.data() + offset, place.size);
            found = true;
            ++loaded;
            break;
        }
        if (!found) return false;
    }
    elysium_logf("Loaded %d disc text tables", loaded);
    return true;
}

/* ---- 3DS disc mount entry point ---- */
extern "C" bool disc_3ds_mount(char *err_buf, size_t err_sz)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/RockManDash2", 0777);
    mkdir(g_saves_dir.c_str(), 0777);
    scan_save_slots();

    std::string disc_path = find_disc_in_dir("sdmc:/3ds/RockManDash2");
    if (disc_path.empty()) {
        std::snprintf(err_buf, err_sz, "No MML2 PS1 .cue/.bin/.iso found in sdmc:/3ds/RockManDash2/");
        return false;
    }
    std::string error;
    if (!g_disc_image.open(disc_path, error)) {
        std::snprintf(err_buf, err_sz, "Failed to open %s: %s", disc_path.c_str(), error.c_str());
        return false;
    }
    std::vector<disc::DiscFile> iso_files;
    if (!disc::list_files(g_disc_image, iso_files, error)) {
        std::snprintf(err_buf, err_sz, "Failed to list ISO9660 files in %s: %s", disc_path.c_str(), error.c_str());
        return false;
    }

    bool recognized = false;
    Region detected = Region::Us;
    std::vector<DataFolder::File> files;
    files.reserve(iso_files.size());
    for (const disc::DiscFile &f : iso_files) {
        if (f.path == "SLPS_027.11" || f.path == "SLUS_011.40") recognized = true;
        if (f.path == "SLPS_027.11") detected = Region::Japan;
        else if (f.path == "SLUS_011.40") detected = Region::Us;
        bool is_xa = (f.xa_attributes & disc::kXaForm2) != 0 || f.path.rfind("XA/", 0) == 0;
        DataFolder::File df;
        df.path = f.path;
        df.kind = is_xa ? DataFolder::Kind::XaAudio : DataFolder::Kind::Ordinary;
        df.disc_sector = f.first_sector;
        df.sectors = f.sectors();
        df.bytes = is_xa ? df.sectors * DataFolder::kXaSectorSize : f.size;
        files.push_back(std::move(df));
    }

    if (!recognized) {
        std::snprintf(err_buf, err_sz, "Expected Mega Man Legends 2 US or Japan in /3ds/RockManDash2/");
        return false;
    }
    g_englishVersion = (detected == Region::Japan) ? 0 : 1;
    g_englishVoices  = g_englishVersion;
    dashmods::mount(detected,files);
    g_data_folder.open("sdmc:/3ds/RockManDash2", detected, std::move(files), error);
    g_disc_open = true;
    std::string text_path;
    if (!load_disc_text(g_englishVersion != 0, text_path)) {
        g_disc_open = false;
        std::snprintf(err_buf, err_sz, "Cannot read dialogue from %s. Check the disc image.", text_path.c_str());
        return false;
    }

    elysium_logf("Mounted PS1 disc: %s (%s, %zu files, sector=%d B, XA=%d)",
                 disc_path.c_str(), region_display_name(detected),
                 g_data_folder.files().size(), g_disc_image.sector_size(),
                 g_disc_image.has_subheaders() ? 1 : 0);
    return true;
}

/* ---- game_data namespace implementation (called by disc_requests.cpp & memory_card.cpp) ---- */
namespace game_data {

const DataFolder &text_disc()  { return g_data_folder; }
const DataFolder &voice_disc() { return g_data_folder; }

void upload_image(const disc_container::Chunk &chunk, const std::vector<PixelRect> &)
{
    const disc_container::ImageHeader h = disc_container::read_image_header(chunk.header);
    const size_t pal_bytes = size_t(h.palette.width) * h.palette.height * 2;
    const size_t img_bytes = size_t(h.image.width) * h.image.height * 2;
    if (pal_bytes + img_bytes > chunk.data.size()) {
        elysium_logf("WARN: image chunk shorter than header (%zu < %zu)", chunk.data.size(), pal_bytes + img_bytes);
        return;
    }
    const auto *pixels = reinterpret_cast<const uint16_t *>(chunk.data.data());
    if (pal_bytes > 0) {
        const int staging = h.palette_goes;
        const int row = (staging == 1) ? (h.palette.y - 240) : (h.palette.y - 496 + 8);
        const bool staged = (staging == 1 || staging == 2) && (h.palette.x + h.palette.width <= 256) &&
                            row >= 0 && row + h.palette.height <= 16;
        if (!staged) {
            gpu_3ds_upload_vram(h.palette.x, h.palette.y, h.palette.width, h.palette.height, pixels);
        } else {
            for (int y = 0; y < h.palette.height; ++y) {
                std::memcpy(g_vramStagingRows + (row + y) * 512 + h.palette.x * 2,
                            pixels + size_t(y) * h.palette.width, size_t(h.palette.width) * 2);
            }
            g_vramStagingDirtyRows |= ((1u << h.palette.height) - 1u) << row;
        }
    }
    if (img_bytes > 0) {
        gpu_3ds_upload_vram(h.image.x, h.image.y, h.image.width, h.image.height, pixels + pal_bytes / 2);
    }
}

static void load_impl(unsigned number, uint32_t first_sector, uint32_t size_bytes)
{
    const auto &files = g_data_folder.files();
    if (number >= files.size()) {
        elysium_logf("WARN: requested out-of-range file %u (count=%zu)", number, files.size());
        return;
    }
    const DataFolder::File &file = files[number];
    elysium_logf("LOAD[%u]: %s (sec=%u sz=%u)", number, file.path.c_str(), (unsigned)first_sector, (unsigned)size_bytes);
    BeginSoundFileRead();

    std::vector<uint8_t> raw;
    if (!g_data_folder.read_file(file.path, raw)) {
        elysium_logf("ERR: failed reading %s from disc", file.path.c_str());
        return;
    }

    std::vector<disc_container::Chunk> chunks;
    std::string error;
    if (!parse_disc_file(file, raw, chunks, error)) {
        elysium_logf("ERR: read_chunks(%s) failed: %s", file.path.c_str(), error.c_str());
        return;
    }

    const uint32_t part_start = first_sector * disc_container::kSectorSize;
    const uint32_t part_end   = (size_bytes == UINT32_MAX) ? UINT32_MAX : (part_start + size_bytes);

    for (const disc_container::Chunk &chunk : chunks) {
        if (size_bytes != UINT32_MAX) {
            if (chunk.offset < part_start || chunk.offset >= part_end) continue;
        }
        if (is_code(chunk)) {
            PutBackFileTables(file.path.c_str());
        }
        place_chunk(chunk);
    }
}

void load_file(unsigned number) { load_impl(number, 0, UINT32_MAX); }
void load_file_part(unsigned number, uint32_t sector, uint32_t size) { load_impl(number, sector, size); }

void write_save(int slot, const char *data, uint32_t size)
{
    std::string dst = save_path_for(slot);
    std::string tmp = dst + ".tmp";
    std::string bak = dst + ".bak";
    FILE *f = std::fopen(tmp.c_str(), "wb");
    if (!f) { g_last_write = WriteResult::kFailed; return; }
    bool ok = (std::fwrite(data, 1, size, f) == size) && (std::fflush(f) == 0);
    if (ok && fsync(fileno(f)) != 0 && errno != ENOSYS && errno != ENOTSUP) ok = false;
    if (std::fclose(f) != 0) ok = false;
    struct stat tmp_st{};
    if (!ok || stat(tmp.c_str(), &tmp_st) != 0 || (uint32_t)tmp_st.st_size != size) {
        std::remove(tmp.c_str());
        g_last_write = WriteResult::kFailed;
        elysium_logf("ERR: save slot %d write/verify failed", slot + 1);
        return;
    }
    /* Keep backup of previous valid non-empty save before atomic swap */
    struct stat st{};
    bool had_prev = (stat(dst.c_str(), &st) == 0);
    bool moved_bak = false;
    if (had_prev) {
        if (st.st_size > 0) {
            std::remove(bak.c_str());
            if (std::rename(dst.c_str(), bak.c_str()) != 0) {
                std::remove(tmp.c_str());
                g_last_write = WriteResult::kFailed;
                elysium_logf("ERR: save slot %d backup rotate failed", slot + 1);
                return;
            }
            moved_bak = true;
        } else {
            std::remove(dst.c_str());
        }
    }
    if (std::rename(tmp.c_str(), dst.c_str()) != 0) {
        if (moved_bak) std::rename(bak.c_str(), dst.c_str());
        std::remove(tmp.c_str());
        g_last_write = WriteResult::kFailed;
        elysium_logf("ERR: save slot %d atomic rename failed (rolled back=%d)", slot + 1, moved_bak ? 1 : 0);
        return;
    }
    g_used_slots.insert(slot);
    g_last_write = WriteResult::kWritten;
    elysium_logf("Saved slot %d (%u B) atomically to %s", slot + 1, (unsigned)size, dst.c_str());
}

WriteResult last_write_result() { return g_last_write; }

}  // namespace game_data

extern "C" {

void RefreshSaveSlots(void) { scan_save_slots(); }
int SaveSlotUsed(int slot) { return g_used_slots.count(slot) ? 1 : 0; }
int HighestSaveSlot(void) { return g_used_slots.empty() ? -1 : *g_used_slots.rbegin(); }

int ReadSaveSlot(int slot, void *buffer, uint32_t size)
{
    auto try_read = [&](const std::string &path) -> bool {
        FILE *f = std::fopen(path.c_str(), "rb");
        if (!f) return false;
        size_t got = std::fread(buffer, 1, size, f);
        int err = std::ferror(f);
        std::fclose(f);
        return !err && got > 0;
    };
    std::string primary = save_path_for(slot);
    if (try_read(primary)) return 1;
    std::string backup = primary + ".bak";
    if (try_read(backup)) {
        elysium_logf("WARN: recovered save slot %d from %s", slot + 1, backup.c_str());
        return 1;
    }
    return 0;
}

}  // extern "C"
