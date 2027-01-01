#include "botui_3ds.hpp"
#include "ui_atlas_3ds.hpp"

#include "game_platform/files/game_data.h"
#include "platform/data_folder.h"
#include "platform/disc_container.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <span>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include "online/preview.h"
#include "mods.hpp"
extern "C" {
#include "online/update_http.h"
#include "online/report_http.h"
}

extern "C" {
void elysium_logf(const char* fmt, ...);
extern uint32_t g_itemIconTextures[14];
}
#define rm2_logf elysium_logf

#include "online/services.hpp"
namespace od::rm2 {

namespace {

inline uint32_t rd32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
inline int16_t sext16Shift(uint32_t v16, int s) { return int16_t(int16_t(uint16_t(v16 & 0xFFFFu)) >> s); }

/* Lightweight self-contained PS1 1024x512 VRAM + MML2 Submesh/Bank decoder for BotUI portraits & icons */
struct PsxVramBuf {
    std::vector<uint16_t> px;
    PsxVramBuf() : px(1024u * 512u, 0) {}

    void loadDiscFile(const char* path) {
        std::vector<uint8_t> raw;
        if (!game_data::text_disc().read_file(path, raw)) return;
        std::vector<disc_container::Chunk> chunks;
        std::string err;
        if (!disc_container::read_chunks(raw, chunks, err)) return;
        for (const auto& c : chunks) {
            if (c.type != disc_container::kImage && c.type != disc_container::kCompressedImage) continue;
            const auto h = disc_container::read_image_header(c.header);
            size_t palBytes = size_t(h.palette.width) * h.palette.height * 2u;
            size_t imgBytes = size_t(h.image.width) * h.image.height * 2u;
            if (palBytes + imgBytes > c.data.size()) continue;
            const auto* src = reinterpret_cast<const uint16_t*>(c.data.data());
            auto blit = [&](const disc_container::ImageRect& r, const uint16_t* s) {
                for (int y = 0; y < r.height; ++y) {
                    int vy = (r.y + y) & 511;
                    for (int x = 0; x < r.width; ++x)
                        px[size_t(vy) * 1024u + size_t((r.x + x) & 1023)] = s[size_t(y) * r.width + size_t(x)];
                }
            };
            if (palBytes > 0) blit(h.palette, src);
            if (imgBytes > 0) blit(h.image, src + palBytes / 2u);
        }
    }

    std::vector<uint8_t> decode(uint16_t tpage, uint16_t clut) const {
        std::vector<uint8_t> out(256u * 256u * 4u, 0);
        int tp = (tpage >> 7) & 3;
        int tx = (tpage & 0x0F) * 64;
        int ty = ((tpage >> 4) & 1) * 256;
        int cx = (clut & 0x3F) * 16;
        int cy = (clut >> 6) & 0x1FF;
        auto put = [&](int x, int y, uint16_t c) {
            if (c == 0) return;
            size_t o = size_t(y * 256 + x) * 4u;
            uint8_t r = uint8_t((c & 31) << 3); r |= r >> 5;
            uint8_t g = uint8_t(((c >> 5) & 31) << 3); g |= g >> 5;
            uint8_t b = uint8_t(((c >> 10) & 31) << 3); b |= b >> 5;
            out[o + 0] = r; out[o + 1] = g; out[o + 2] = b; out[o + 3] = 255;
        };
        for (int y = 0; y < 256; ++y) {
            int vy = (ty + y) & 511;
            const uint16_t* row = &px[size_t(vy) * 1024u];
            if (tp == 0) {
                for (int x = 0; x < 256; ++x) {
                    uint16_t w = row[(tx + (x >> 2)) & 1023];
                    int idx = (w >> ((x & 3) * 4)) & 15;
                    put(x, y, px[size_t(cy) * 1024u + size_t((cx + idx) & 1023)]);
                }
            } else if (tp == 1) {
                for (int x = 0; x < 256; ++x) {
                    uint16_t w = row[(tx + (x >> 1)) & 1023];
                    int idx = (w >> ((x & 1) * 8)) & 255;
                    put(x, y, px[size_t(cy) * 1024u + size_t((cx + idx) & 1023)]);
                }
            } else {
                for (int x = 0; x < 256; ++x) put(x, y, row[(tx + x) & 1023]);
            }
        }
        return out;
    }
};

struct PsxModelFace {
    int count = 0;
    uint8_t idx[4]{};
    uint8_t uvs[4][2]{};
    uint8_t material = 0;
    bool otNearer = false;
};
struct PsxModelPart {
    std::vector<std::array<int16_t, 3>> verts;
    std::vector<PsxModelFace> faces;
};
struct PsxModel {
    std::vector<PsxModelPart> parts;
    std::vector<uint32_t> textures;
};

bool decodePsxSubmesh(std::span<const uint8_t> b, size_t hdr, PsxModelPart& p) {
    if (hdr + 16 > b.size()) return false;
    const uint8_t* h = b.data() + hdr;
    uint32_t packed = rd32(h), triOfs = rd32(h + 4), quadOfs = rd32(h + 8), vertOfs = rd32(h + 12);
    int tris = int(packed & 0xFF), quads = int((packed >> 8) & 0xFF), nv = int((packed >> 16) & 0xFF);
    int s = 6 - int(packed >> 24);
    if (s < 0 || s > 15 || nv <= 0 || size_t(vertOfs) + size_t(nv) * 4 > b.size()) return false;
    p.verts.clear(); p.faces.clear();
    for (int i = 0; i < nv; ++i) {
        uint32_t u = rd32(b.data() + vertOfs + size_t(i) * 4);
        p.verts.push_back({sext16Shift(u << 6, s), sext16Shift(u >> 4, s), sext16Shift(u >> 14, s)});
    }
    auto addFaces = [&](size_t ofs, int n, int count) -> bool {
        if (size_t(ofs) + size_t(n) * 12 > b.size()) return false;
        for (int j = 0; j < n; ++j) {
            size_t f = ofs + size_t(j) * 12;
            uint32_t w = rd32(b.data() + f + 8);
            PsxModelFace face{};
            face.count = count;
            face.material = uint8_t((w >> 28) & 3);
            face.otNearer = (w & 0x40000000u) != 0;
            for (int k = 0; k < 4; ++k) {
                face.idx[k] = uint8_t((w >> (7 * k)) & 0x7F);
                face.uvs[k][0] = b[f + 2 * k];
                face.uvs[k][1] = b[f + 2 * k + 1];
            }
            for (int k = 0; k < count; ++k) if (face.idx[k] >= nv) return false;
            p.faces.push_back(face);
        }
        return true;
    };
    return addFaces(triOfs, tris, 3) && addFaces(quadOfs, quads, 4);
}

bool decodePl00Model(PsxModel& out, std::vector<int>& outBlock, std::vector<int>& outBone) {
    std::vector<uint8_t> raw;
    if (!game_data::text_disc().read_file("COMMON/PL00P000.BIN", raw)) return false;
    std::vector<disc_container::Chunk> chunks;
    std::string err;
    if (!disc_container::read_chunks(raw, chunks, err)) return false;
    std::span<const uint8_t> seg0;
    for (const auto& c : chunks) {
        if (c.type == disc_container::kProgramCode && c.destination == 0x80110800u) { seg0 = c.data; break; }
    }
    if (seg0.size() < 0x80) return false;
    out.textures.clear();
    for (int i = 0; i < 4; ++i) out.textures.push_back(rd32(seg0.data() + 0x60 + size_t(i) * 4));
    /* Costume 0 block offsets from 0x80110800 (matching g_playerMeshes[0..6]) */

    /* Block 1 = Head group (4 submeshes: helmet/head/eyes/mouth, all bone 1), Block 5 = Buster group (3 submeshes: arm/barrel/tip, bones 6,7,7) */
    struct Spec { int block; int count; int bones[4]; };
    static constexpr Spec kSpecs[2] = {
        {1, 4, {1, 1, 1, 1}},
        {5, 3, {6, 7, 7, 7}},
    };
    out.parts.clear(); outBlock.clear(); outBone.clear();
    for (const auto& sp : kSpecs) {
        for (int i = 0; i < sp.count; ++i) {
            PsxModelPart part;
            if (decodePsxSubmesh(seg0, dashmods::mesh_offset(sp.block) + size_t(i) * 0x18u, part)) {
                out.parts.push_back(std::move(part));
                outBlock.push_back(sp.block);
                outBone.push_back(sp.bones[i]);
            }
        }
    }
    return !out.parts.empty();
}

bool decodeDataModel(PsxModel& out) {
    std::vector<uint8_t> raw;
    if (!game_data::text_disc().read_file("DAT/ST1E.BIN", raw)) return false;
    std::vector<disc_container::Chunk> chunks;
    std::string err;
    if (!disc_container::read_chunks(raw, chunks, err)) return false;
    for (const auto& c : chunks) {
        if (c.type != disc_container::kCompressed12 && c.type != disc_container::kStoredData10) continue;
        std::span<const uint8_t> seg = c.data;
        size_t p = 0;
        while (p + 4 <= seg.size()) {
            uint32_t h = rd32(seg.data() + p);
            if (!(h & 0xC0000000u)) break;
            if (!(h & 0x3FFFFFFFu)) break;
            p += h & 0x3FFFFFFFu;
        }
        if (p + 4 > seg.size()) continue;
        std::span<const uint8_t> b = seg.subspan(p);
        uint32_t count = rd32(b.data());
        if (4 + size_t(count) * 16 > b.size()) continue;
        for (uint32_t i = 0; i < count; ++i) {
            size_t e = 4 + size_t(i) * 16;
            if (b[e] == 0x20 && b[e + 1] == 0x63) {
                uint32_t ofs = rd32(b.data() + e + 4);
                if (size_t(ofs) + 28 > b.size()) continue;
                uint32_t counts = rd32(b.data() + ofs);
                uint32_t partTable = rd32(b.data() + ofs + 4);
                int parts = int(counts & 0xFF);
                out.parts.clear(); out.textures.clear();
                for (int k = 0; k < parts; ++k) {
                    PsxModelPart mp;
                    if (decodePsxSubmesh(b, partTable + size_t(k) * 0x10u, mp)) out.parts.push_back(std::move(mp));
                }
                uint32_t tex = rd32(b.data() + ofs + 24);
                for (int t = 0; t < 4 && size_t(tex) + size_t(t) * 4 + 4 <= b.size(); ++t) {
                    uint32_t w = rd32(b.data() + tex + size_t(t) * 4);
                    if (w == 1) break;
                    out.textures.push_back(w);
                }
                return !out.parts.empty();
            }
        }
    }
    return false;
}

// Exact RockMan3DS v1.5.2 palette (ui_draw.h)
constexpr uint32_t kIndigo = 0x17244F;
constexpr uint32_t kNavy   = 0x111D3A;
constexpr uint32_t kSteel  = 0x365879;
constexpr uint32_t kSilver = 0xA7B7CB;
constexpr uint32_t kWhite  = 0xF0F2F5;
constexpr uint32_t kCobalt = 0x325EBD;
constexpr uint32_t kGold   = 0xE6B94C;
constexpr uint32_t kCyan   = 0x5DD5E6;
constexpr uint32_t kMint   = 0x70AF99;
constexpr uint32_t kCoral  = 0xE34D25;

constexpr const char* kSettingsPath = "sdmc:/3ds/RockManDash2/settings.cfg";
constexpr const char* kSettingsTmp  = "sdmc:/3ds/RockManDash2/settings.cfg.tmp";
constexpr const char* kSettingsBak  = "sdmc:/3ds/RockManDash2/settings.cfg.bak";
constexpr const char* kSettingsBad  = "sdmc:/3ds/RockManDash2/settings.cfg.bad";
constexpr const char* kReportPath   = "sdmc:/3ds/RockManDash2/report.txt";
constexpr const char* kVersionStr   = DASH_VERSION;

const uint8_t kFont5x7[64][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, {0x04,0x04,0x04,0x04,0x04,0x00,0x04},
    {0x0A,0x0A,0x0A,0x00,0x00,0x00,0x00}, {0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00},
    {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, {0x19,0x19,0x02,0x04,0x08,0x13,0x13},
    {0x08,0x14,0x14,0x08,0x15,0x12,0x0D}, {0x04,0x04,0x08,0x00,0x00,0x00,0x00},
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, {0x08,0x04,0x02,0x02,0x02,0x04,0x08},
    {0x04,0x15,0x0E,0x1F,0x0E,0x15,0x04}, {0x00,0x04,0x04,0x1F,0x04,0x04,0x00},
    {0x00,0x00,0x00,0x00,0x04,0x04,0x08}, {0x00,0x00,0x00,0x1F,0x00,0x00,0x00},
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, {0x01,0x01,0x02,0x04,0x08,0x10,0x10},
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
    {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
    {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, {0x00,0x04,0x04,0x00,0x04,0x04,0x08},
    {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00},
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, {0x0E,0x11,0x01,0x02,0x04,0x00,0x04},
    {0x0E,0x11,0x17,0x15,0x17,0x10,0x0E}, {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11},
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F},
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, {0x11,0x11,0x11,0x15,0x15,0x1B,0x11},
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, {0x11,0x11,0x0A,0x04,0x04,0x04,0x04},
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E},
    {0x10,0x10,0x08,0x04,0x02,0x01,0x01}, {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E},
    {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, {0x00,0x00,0x00,0x00,0x00,0x00,0x1F},
};

uint8_t morton8(int x, int y) {
    uint8_t m = 0;
    for (int b = 0; b < 3; b++) {
        m |= uint8_t(((x >> b) & 1) << (b * 2));
        m |= uint8_t(((y >> b) & 1) << (b * 2 + 1));
    }
    return m;
}

uint32_t packGpuRgba8(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return (uint32_t(r) << 24) | (uint32_t(g) << 16) | (uint32_t(b) << 8) | uint32_t(a);
}

/* Software-rasterize authentic PS1 3D model parts from a SINGLE bone (no overlapping multi-bone offsets!)
 * into a crisp 64x64 RGBA8 portrait, matching RockMan3DS v1.5.2's ui_art.h render_head(). */
struct Pt3 { float x, y, z, u, v; };

void rasterTri64(uint32_t* out, float* depth, const std::vector<uint8_t>& tex,
                 const Pt3& a, const Pt3& b, const Pt3& c) {
    float dx = b.x - a.x, dy = b.y - a.y;
    float ex = c.x - a.x, ey = c.y - a.y;
    float det = dx * ey - dy * ex;
    if (std::fabs(det) < 0.01f) return;
    int minX = std::max(0, int(std::floor(std::min({a.x, b.x, c.x}))));
    int maxX = std::min(63, int(std::ceil(std::max({a.x, b.x, c.x}))));
    int minY = std::max(0, int(std::floor(std::min({a.y, b.y, c.y}))));
    int maxY = std::min(63, int(std::ceil(std::max({a.y, b.y, c.y}))));
    float invDet = 1.0f / det;
    for (int y = minY; y <= maxY; ++y) {
        for (int x = minX; x <= maxX; ++x) {
            float px = float(x) + 0.5f - a.x;
            float py = float(y) + 0.5f - a.y;
            float i = (px * ey - py * ex) * invDet;
            float j = (py * dx - px * dy) * invDet;
            float k = 1.0f - i - j;
            if (i < -0.001f || j < -0.001f || k < -0.001f) continue;
            float z = a.z * k + b.z * i + c.z * j;
            int pos = y * 64 + x;
            if (z >= depth[pos]) continue;
            int u = int(a.u * k + b.u * i + c.u * j + 0.5f) & 255;
            int v = int(a.v * k + b.v * i + c.v * j + 0.5f) & 255;
            const uint8_t* p = &tex[size_t(v * 256 + u) * 4u];
            if (p[3] == 0) continue;
            depth[pos] = z;
            out[pos] = packGpuRgba8(p[0], p[1], p[2], 255);
        }
    }
}

bool renderPlayerBonePortrait(const PsxModel& pm, const std::vector<int>& partBlock, const std::vector<int>& partBone,
                              int targetBlock, int targetBone,
                              const PsxVramBuf& vram, float yawRad, float pitchRad,
                              uint32_t out64[64 * 64]) {
    std::memset(out64, 0, 64 * 64 * sizeof(uint32_t));
    float depth[64 * 64];
    for (float& d : depth) d = 1e9f;

    /* Auto-orient MegaMan's head so his face/eyes face toward camera (-Z) */
    if (targetBone == 1 && pm.parts.size() > 2 && !pm.parts[2].verts.empty()) {
        float eyeZ = 0.0f;
        for (const auto& pt : pm.parts[2].verts) eyeZ += float(pt[2]);
        eyeZ /= float(pm.parts[2].verts.size());
        if (eyeZ > 0.0f) yawRad += 3.14159265f;
    }

    const float cy = std::cos(yawRad), sy = std::sin(yawRad);
    const float cp = std::cos(pitchRad), sp = std::sin(pitchRad);

    auto xform = [&](const std::array<int16_t, 3>& pt, float& ox, float& oy, float& oz) {
        float rx = float(pt[0]) * cy - float(pt[2]) * sy;
        float rz = float(pt[0]) * sy + float(pt[2]) * cy;
        float ry = float(pt[1]) * cp - rz * sp;
        float rz2 = float(pt[1]) * sp + rz * cp;
        ox = rx; oy = ry; oz = rz2;
    };

    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
    bool anyVert = false;
    for (size_t k = 0; k < pm.parts.size(); ++k) {
        if (k >= partBlock.size() || k >= partBone.size()) continue;
        if (partBlock[k] != targetBlock || partBone[k] != targetBone) continue;
        for (const auto& pt : pm.parts[k].verts) {
            float rx, ry, rz;
            xform(pt, rx, ry, rz);
            minX = std::min(minX, rx); maxX = std::max(maxX, rx);
            minY = std::min(minY, ry); maxY = std::max(maxY, ry);
            anyVert = true;
        }
    }
    if (!anyVert || maxX <= minX || maxY <= minY) return false;

    float span = std::max(maxX - minX, maxY - minY);
    float scale = 54.0f / span;
    float midX = (minX + maxX) * 0.5f;
    float midY = (minY + maxY) * 0.5f;

    std::map<uint32_t, std::vector<uint8_t>> pageCache;
    auto getPage = [&](uint32_t t) -> const std::vector<uint8_t>& {
        auto it = pageCache.find(t);
        if (it != pageCache.end()) return it->second;
        return pageCache.emplace(t, vram.decode(uint16_t(t & 0xFFFFu), uint16_t(t >> 16))).first->second;
    };

    for (size_t k = 0; k < pm.parts.size(); ++k) {
        if (k >= partBlock.size() || k >= partBone.size()) continue;
        if (partBlock[k] != targetBlock || partBone[k] != targetBone) continue;
        const PsxModelPart& part = pm.parts[k];
        const float zBias = (k == 2 || k == 3) ? -4.0f : 0.0f;
        for (const PsxModelFace& f : part.faces) {
            const uint32_t texWord = f.material < pm.textures.size() ? pm.textures[f.material] : 0;
            const auto& page = getPage(texWord);
            Pt3 v[4]{};
            for (int c = 0; c < f.count; ++c) {
                if (f.idx[size_t(c)] >= part.verts.size()) continue;
                float rx, ry, rz;
                xform(part.verts[f.idx[size_t(c)]], rx, ry, rz);
                v[c].x = 32.0f + (rx - midX) * scale;
                v[c].y = 32.0f + (ry - midY) * scale;
                v[c].z = rz + zBias + (f.otNearer ? -2.0f : 0.0f);
                v[c].u = float(f.uvs[size_t(c)][0]);
                v[c].v = float(f.uvs[size_t(c)][1]);
            }
            if (f.count == 3) {
                rasterTri64(out64, depth, page, v[0], v[1], v[2]);
            } else if (f.count == 4) {
                rasterTri64(out64, depth, page, v[0], v[1], v[2]);
                rasterTri64(out64, depth, page, v[1], v[3], v[2]);
            }
        }
    }
    return true;
}

bool renderBankModelPartPortrait(const PsxModel& bm, size_t partIdx, const PsxVramBuf& vram,
                                 float yawRad, float pitchRad, uint32_t out64[64 * 64]) {
    if (partIdx >= bm.parts.size()) return false;
    const PsxModelPart& part = bm.parts[partIdx];
    if (part.verts.empty() || part.faces.empty()) return false;

    std::memset(out64, 0, 64 * 64 * sizeof(uint32_t));
    float depth[64 * 64];
    for (float& d : depth) d = 1e9f;

    const float cy = std::cos(yawRad), sy = std::sin(yawRad);
    const float cp = std::cos(pitchRad), sp = std::sin(pitchRad);
    auto xform = [&](const std::array<int16_t, 3>& pt, float& ox, float& oy, float& oz) {
        float rx = float(pt[0]) * cy - float(pt[2]) * sy;
        float rz = float(pt[0]) * sy + float(pt[2]) * cy;
        float ry = float(pt[1]) * cp - rz * sp;
        float rz2 = float(pt[1]) * sp + rz * cp;
        ox = rx; oy = ry; oz = rz2;
    };

    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
    for (const auto& pt : part.verts) {
        float rx, ry, rz;
        xform(pt, rx, ry, rz);
        minX = std::min(minX, rx); maxX = std::max(maxX, rx);
        minY = std::min(minY, ry); maxY = std::max(maxY, ry);
    }
    if (maxX <= minX || maxY <= minY) return false;
    float scale = 56.0f / std::max(maxX - minX, maxY - minY);
    float midX = (minX + maxX) * 0.5f, midY = (minY + maxY) * 0.5f;

    std::map<uint32_t, std::vector<uint8_t>> pageCache;
    auto getPage = [&](uint32_t t) -> const std::vector<uint8_t>& {
        auto it = pageCache.find(t);
        if (it != pageCache.end()) return it->second;
        return pageCache.emplace(t, vram.decode(uint16_t(t & 0xFFFFu), uint16_t(t >> 16))).first->second;
    };

    for (const PsxModelFace& f : part.faces) {
        const uint32_t texWord = f.material < bm.textures.size() ? bm.textures[f.material] : 0;
        const auto& page = getPage(texWord);
        Pt3 v[4]{};
        for (int c = 0; c < f.count; ++c) {
            if (f.idx[size_t(c)] >= part.verts.size()) continue;
            float rx, ry, rz;
            xform(part.verts[f.idx[size_t(c)]], rx, ry, rz);
            v[c].x = 32.0f + (rx - midX) * scale;
            v[c].y = 32.0f + (ry - midY) * scale;
            v[c].z = rz + (f.otNearer ? -2.0f : 0.0f);
            v[c].u = float(f.uvs[size_t(c)][0]);
            v[c].v = float(f.uvs[size_t(c)][1]);
        }
        if (f.count == 3) {
            rasterTri64(out64, depth, page, v[0], v[1], v[2]);
        } else if (f.count == 4) {
            rasterTri64(out64, depth, page, v[0], v[1], v[2]);
            rasterTri64(out64, depth, page, v[1], v[3], v[2]);
        }
    }
    return true;
}

const char* specialWeaponName(int id) {
    static const char* kNames[] = {
        "Mega Buster", "Normal Arm", "Mega Buster", "Crusher",
        "Machine Buster", "Vacuum Arm", "Drill Arm", "Buster Cannon",
        "Spread Buster", "Aqua Blaster", "Shield Arm", "Blade Arm",
        "Homing Missile", "Ground Crawler", "Hunter Seeker", "Extinguisher",
        "Hyper Shell", "Shining Laser",
    };
    if (id >= 0 && id < int(std::size(kNames))) return kNames[id];
    return "Special Weapon";
}

const char* stageDisplayName(int stage) {
    switch (stage) {
    case 0x01: return "World Map";
    case 0x02: case 0x03: return "Sulphur-Bottom";
    case 0x04: case 0x05: case 0x06: case 0x07: return "The Flutter";
    case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C: return "Yosyonke";
    case 0x0D: case 0x0E: return "Forbidden Island";
    case 0x0F: case 0x10: case 0x11: case 0x12: case 0x13: return "Snowy Ruins";
    case 0x14: case 0x15: case 0x16: case 0x17: case 0x18:
    case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D:
    case 0x1E: case 0x1F: return "Nino Island";
    case 0x20: case 0x21: case 0x22: case 0x23: case 0x24:
    case 0x25: return "Manda Island";
    case 0x26: case 0x27: case 0x28: case 0x29: return "Saul Kada";
    case 0x2A: case 0x2B: case 0x2C: case 0x2D: case 0x2E:
    case 0x2F: case 0x30: case 0x31: case 0x32: return "Calbania";
    case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: case 0x38: return "Island Ruins";
    case 0x39: case 0x3A: return "Opening Flight";
    case 0x3B: case 0x3C: case 0x3D: case 0x3E: case 0x3F: case 0x40: return "Sulphur-Bottom";
    case 0x46: case 0x47: case 0x48: case 0x49: return "Deep Ruins";
    case 0x4A: return "Training Ruins";
    case 0x4D: case 0x4E: case 0x4F: case 0x50: case 0x51: return "Subterranean Ruins";
    case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: return "Upper Sector";
    default: {
        static char buf[24];
        std::snprintf(buf, sizeof(buf), "Stage %02X", stage);
        return buf;
    }
    }
}

} // namespace

bool BotUI3DS::initSystemFont() {
    Result rc = fontEnsureMapped();
    if (R_FAILED(rc)) {
        rm2_logf("WARN: fontEnsureMapped failed (0x%08lX); using fallback font", (unsigned long)rc);
        return false;
    }
    TGLP_s* tglp = fontGetGlyphInfo(nullptr);
    if (!tglp || tglp->nSheets == 0 || !tglp->sheetData ||
        !tglp->nRows || !tglp->nLines || !tglp->sheetSize || !tglp->sheetWidth || !tglp->sheetHeight) {
        return false;
    }
    int n = tglp->nSheets;
    sysfontSheets_ = static_cast<C3D_Tex*>(std::calloc(size_t(n), sizeof(C3D_Tex)));
    if (!sysfontSheets_) return false;
    for (int i = 0; i < n; i++) {
        C3D_Tex* tex = &sysfontSheets_[i];
        tex->data   = fontGetGlyphSheetTex(nullptr, i);
        tex->fmt    = GPU_TEXCOLOR(tglp->sheetFmt);
        tex->size   = tglp->sheetSize;
        tex->width  = tglp->sheetWidth;
        tex->height = tglp->sheetHeight;
        tex->param  = GPU_TEXTURE_MAG_FILTER(GPU_LINEAR) | GPU_TEXTURE_MIN_FILTER(GPU_LINEAR) |
                      GPU_TEXTURE_WRAP_S(GPU_CLAMP_TO_EDGE) | GPU_TEXTURE_WRAP_T(GPU_CLAMP_TO_EDGE);
    }
    sysfontNumSheets_ = n;
    sysfontReady_ = true;
    rm2_logf("Native 3DS system font mapped (%d sheets, %ux%u fmt=%u)",
             n, unsigned(tglp->sheetWidth), unsigned(tglp->sheetHeight), unsigned(tglp->sheetFmt));
    return true;
}

bool BotUI3DS::initFallbackFont() {
    if (!C3D_TexInit(&fallbackFont_, 128, 64, GPU_RGBA8) || !fallbackFont_.data) return false;
    C3D_TexSetFilter(&fallbackFont_, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&fallbackFont_, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    auto* dst = static_cast<uint32_t*>(fallbackFont_.data);
    std::memset(dst, 0, 128u * 64u * 4u);
    for (int g = 0; g < 64; g++) {
        int cx = (g & 15) * 8;
        int cy = (g >> 4) * 8;
        for (int row = 0; row < 7; row++) {
            uint8_t bits = kFont5x7[g][row];
            for (int col = 0; col < 5; col++) {
                if (bits & (1u << (4 - col))) {
                    int px = cx + col + 1;
                    int py = cy + row;
                    uint32_t tile = uint32_t(py >> 3) * 16u + uint32_t(px >> 3);
                    dst[tile * 64u + morton8(px & 7, py & 7)] = 0xFFFFFFFFu;
                }
            }
        }
    }
    GSPGPU_FlushDataCache(fallbackFont_.data, 128u * 64u * 4u);
    fallbackReady_ = true;
    return true;
}

bool BotUI3DS::initAtlas() {
    constexpr int N = 256;
    if (linearSpaceFree() < 2u * 1024u * 1024u) return false;
    if (!C3D_TexInit(&atlasTex_, N, N, GPU_RGBA8) || !atlasTex_.data) return false;
    C3D_TexSetFilter(&atlasTex_, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&atlasTex_, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

    auto* dst = static_cast<uint32_t*>(atlasTex_.data);
    std::memset(dst, 0, size_t(N * N) * 4u);
    auto putPx = [&](int px, int py, uint32_t rgba) {
        if (rgba == 0) return;
        uint32_t tile = uint32_t(py >> 3) * uint32_t(N >> 3) + uint32_t(px >> 3);
        dst[tile * 64u + morton8(px & 7, py & 7)] = rgba;
    };

    for (int id = 0; id < 8; id++) {
        int ox = (id % 4) * 64;
        int oy = 64 + (id / 4) * 64;
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++)
                putPx(ox + x, oy + y, uiSymbolPixel(id, x - 32, y - 32));
    }
    C3D_TexFlush(&atlasTex_);
    atlasReady_ = true;
    return true;
}

void BotUI3DS::loadGameArt() {
    if (!atlasReady_ || !atlasTex_.data) return;
    constexpr int N = 256;
    auto* dst = static_cast<uint32_t*>(atlasTex_.data);
    auto putPx = [&](int px, int py, uint32_t rgba) {
        if (px < 0 || px >= N || py < 0 || py >= N) return;
        uint32_t tile = uint32_t(py >> 3) * uint32_t(N >> 3) + uint32_t(px >> 3);
        dst[tile * 64u + morton8(px & 7, py & 7)] = rgba;
    };

    {
        PsxVramBuf vram;
        vram.loadDiscFile("COMMON/INIT.BIN");
        vram.loadDiscFile("COMMON/GAME.BIN");
        vram.loadDiscFile("COMMON/PL00T.BIN");

        // 1. Real 3D MegaMan Head (block 1, bone 1) & Mega Buster Barrel (block 5, bone 7)
        {
            PsxModel pm;
            std::vector<int> pBlock, pBone;
            if (decodePl00Model(pm, pBlock, pBone)) {
                std::vector<uint32_t> tmp(64 * 64, 0);
                if (renderPlayerBonePortrait(pm, pBlock, pBone, 1, 1, vram, 0.35f, 0.08f, tmp.data())) {
                    for (int y = 0; y < 64; ++y)
                        for (int x = 0; x < 64; ++x)
                            putPx(x, y, tmp[size_t(y * 64 + x)]);
                    hasHeadArt_ = true;
                }
                if (renderPlayerBonePortrait(pm, pBlock, pBone, 5, 7, vram, -0.75f, 0.30f, tmp.data())) {
                    for (int y = 0; y < 64; ++y)
                        for (int x = 0; x < 64; ++x)
                            putPx(64 + x, y, tmp[size_t(y * 64 + x)]);
                    hasBusterArt_ = true;
                }
            }
        }

        // 2. Real MML2 PS1 Sub-Screen Scrolling Backdrop (tpage 0x0d, clut 0x7f92, rect (0x30, 0x20) 64x64)
        {
            const auto bg = vram.decode(0x0d, 0x7f92);
            bool anyBg = false;
            for (int y = 0; y < 64; ++y) {
                for (int x = 0; x < 64; ++x) {
                    const uint8_t* p = &bg[size_t((0x20 + y) * 256 + (0x30 + x)) * 4u];
                    if (p[3] > 0) anyBg = true;
                    putPx(128 + x, y, p[3] ? packGpuRgba8(p[0], p[1], p[2], 255) : packGpuRgba8(23, 36, 79, 255));
                }
            }
            hasBgArt_ = anyBg;
        }

        // 3. Crisp GPU_NEAREST 128x64 sheet for 16x16 PS1 Item Icons & 8x16 PS1 Zenny Digits
        if (!pixelTexReady_ && C3D_TexInit(&pixelTex_, 128, 64, GPU_RGBA8) && pixelTex_.data) {
            C3D_TexSetFilter(&pixelTex_, GPU_NEAREST, GPU_NEAREST);
            C3D_TexSetWrap(&pixelTex_, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
            std::memset(pixelTex_.data, 0, 128u * 64u * 4u);
            pixelTexReady_ = true;
        }
        auto putPix = [&](int px, int py, uint32_t rgba) {
            if (!pixelTexReady_ || px < 0 || px >= 128 || py < 0 || py >= 64) return;
            auto* pdst = static_cast<uint32_t*>(pixelTex_.data);
            uint32_t tile = uint32_t(py >> 3) * 16u + uint32_t(px >> 3);
            pdst[tile * 64u + morton8(px & 7, py & 7)] = rgba;
        };

        {
            std::map<uint16_t, std::vector<uint8_t>> clutPages;
            auto getClut = [&](uint16_t clut) -> const std::vector<uint8_t>& {
                auto it = clutPages.find(clut);
                if (it != clutPages.end()) return it->second;
                return clutPages.emplace(clut, vram.decode(0x0d, clut)).first->second;
            };
            bool anyIcon = false;
            bool iconHasPx[16]{};
            for (uint32_t k = 0; k < 14; ++k) {
                uint32_t uv = g_itemIconTextures[k];
                int u0 = int(uv & 0xFFu);
                int v0 = int((uv >> 8) & 0xFFu);
                uint16_t clut = uint16_t(uv >> 16);
                if (!clut) continue;
                const auto& page = getClut(clut);
                int dx0 = int(k % 4u) * 16;
                int dy0 = int(k / 4u) * 16;
                int opaqueCount = 0;
                for (int y = 0; y < 16; ++y) {
                    for (int x = 0; x < 16; ++x) {
                        const uint8_t* p = &page[size_t(((v0 + y) & 255) * 256 + ((u0 + x) & 255)) * 4u];
                        if (p[3] > 0) { ++opaqueCount; anyIcon = true; }
                        putPix(dx0 + x, dy0 + y, p[3] ? packGpuRgba8(p[0], p[1], p[2], 255) : 0);
                    }
                }
                iconHasPx[k] = (opaqueCount >= 16);
            }
            hasItemIcons_ = anyIcon && pixelTexReady_;
            canteenIconKind_ = 5;
            keyItemIconKind_ = iconHasPx[9] ? 9 : 8;
            zennyIconKind_ = 6;
            for (int cand : {6, 7, 8, 10, 11, 12, 13, 2, 3, 4}) {
                if (iconHasPx[cand] && cand != 0 && cand != 1 && cand != canteenIconKind_ && cand != keyItemIconKind_) {
                    zennyIconKind_ = cand;
                    break;
                }
            }
        }

        // 4. Crisp GPU_NEAREST MML2 PS1 Zenny Digits 0..9
        {
            const auto dig = vram.decode(0x0d, 0x7f11);
            bool anyDig = false;
            for (int d = 0; d < 10; ++d) {
                int dx0 = 64 + (d < 8 ? d * 8 : (d - 8) * 8);
                int dy0 = (d < 8) ? 0 : 16;
                for (int y = 0; y < 16; ++y) {
                    for (int x = 0; x < 8; ++x) {
                        const uint8_t* p = &dig[size_t((0x68 + y) * 256 + (0x80 + d * 8 + x)) * 4u];
                        if (p[3] > 0) anyDig = true;
                        putPix(dx0 + x, dy0 + y, p[3] ? packGpuRgba8(p[0], p[1], p[2], 255) : 0);
                    }
                }
            }
            hasPs1Digits_ = anyDig && pixelTexReady_;
        }
        if (pixelTexReady_) C3D_TexFlush(&pixelTex_);

        // 5. Real Data 3D Head Portrait from DAT/ST1E.BIN + DAT/ST1ET.BIN (cls 0x20 id 0x63, part 6) -> (96, 192) 64x64
        {
            PsxModel dm;
            if (decodeDataModel(dm)) {
                PsxVramBuf dataVram = vram;
                dataVram.loadDiscFile("DAT/ST1ET.BIN");
                std::vector<uint32_t> tmp(64 * 64, 0);
                size_t headIdx = (dm.parts.size() > 6) ? 6 : 0;
                if (renderBankModelPartPortrait(dm, headIdx, dataVram, 0.22f, 0.05f, tmp.data())) {
                    for (int y = 0; y < 64; ++y)
                        for (int x = 0; x < 64; ++x)
                            putPx(96 + x, 192 + y, tmp[size_t(y * 64 + x)]);
                    hasDataArt_ = true;
                }
            }
        }

        C3D_TexFlush(&atlasTex_);
        forceRedraw_ = 2;
        rm2_logf("BotUI game art decoded from PS1 disc: head=%d data=%d buster=%d bg=%d items=%d digits=%d",
                 int(hasHeadArt_), int(hasDataArt_), int(hasBusterArt_), int(hasBgArt_), int(hasItemIcons_), int(hasPs1Digits_));
    }
}

/* Lazy-load real MML2 2D World Map from DAT/ST01T.BIN ONLY when user flips to World Map page */
void BotUI3DS::ensureWorldMapLoaded() {
    if (worldMapState_ != 0) return;
    if (linearSpaceFree() < 4u * 1024u * 1024u) { worldMapState_ = -1; return; }
    PsxVramBuf vram;
    vram.loadDiscFile("DAT/ST01T.BIN");
    if (!C3D_TexInit(&worldMapTex_, 256, 256, GPU_RGBA8) || !worldMapTex_.data) {
        worldMapState_ = -1;
        return;
    }
    C3D_TexSetFilter(&worldMapTex_, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&worldMapTex_, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    auto* dst = static_cast<uint32_t*>(worldMapTex_.data);
    std::memset(dst, 0, 256u * 256u * 4u);
    for (int q = 0; q < 4; ++q) {
        uint16_t tpage = uint16_t(0x80u | (0x15u + 2u * uint32_t(q)));
        uint16_t clut  = uint16_t((0x1f0u + uint32_t(q)) * 0x40u);
        auto rgba = vram.decode(tpage, clut);
        int ox = (q & 1) * 128;
        int oy = (q >> 1) * 128;
        for (int y = 0; y < 128; ++y) {
            for (int x = 0; x < 128; ++x) {
                const uint8_t* p = &rgba[size_t((y * 2) * 256 + (x * 2)) * 4u];
                int px = ox + x, py = oy + y;
                uint32_t tile = uint32_t(py >> 3) * 32u + uint32_t(px >> 3);
                dst[tile * 64u + morton8(px & 7, py & 7)] = packGpuRgba8(p[0], p[1], p[2], 255);
            }
        }
    }
    C3D_TexFlush(&worldMapTex_);
    worldMapState_ = 1;
    rm2_logf("BotUI lazy-loaded real MML2 World Map from DAT/ST01T.BIN");
}

void BotUI3DS::setBacklightOff(bool off) {
    if (off == backlightOff_ || !lcdReady_) return;
    Result rc = off ? GSPLCD_PowerOffBacklight(GSPLCD_SCREEN_BOTTOM)
                    : GSPLCD_PowerOnBacklight(GSPLCD_SCREEN_BOTTOM);
    if (R_SUCCEEDED(rc)) {
        backlightOff_ = off;
    } else if (off) {
        gspLcdExit();
        lcdReady_ = false;
    }
}

void BotUI3DS::restoreBacklight() {
    setBacklightOff(false);
}

bool BotUI3DS::exportSessionReport(const HudSnapshot& snap, const Settings3DS& s, bool includeLog) {
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/RockManDash2", 0777);
    FILE* f = std::fopen(kReportPath, "w");
    if (!f) return false;
    std::fprintf(f, "RockManDash2 %s Diagnostics Report\n", kVersionStr);
    std::fprintf(f, "Console: %s\n", s.isNew3DS ? "New 3DS" : "Old 3DS");
    std::fprintf(f, "Stage: ST%02X / Room %02d (%s)\n", snap.stage, snap.sub, stageDisplayName(snap.stage));
    std::fprintf(f, "RAM: linearFree=%d KB, heapUsed=%d KB\n", snap.linearFreeKB, snap.heapUsedKB);
    std::fprintf(f, "DSP Audio: %s | FPS: %d\n", snap.audioReady ? "on" : "off", snap.fps);
    std::fprintf(f, "Settings: wide=%d 3d=%d modern=%d fps60=%d smooth=%d theme=%d preset=%d\n",
                 int(s.widescreen), int(s.stereo3d), int(s.modernControls), int(s.fps60),
                 int(s.smoothTex), s.uiTheme, s.btnPreset);
    if (includeLog) {
        std::fprintf(f, "\n--- Recent Session Log ---\n");
        for (int i = 0; i < kLogLines; ++i) {
            const char* line = logRing_[(logHead_ + i) % kLogLines];
            if (line[0]) std::fprintf(f, "%s\n", line);
        }
    }
    std::fflush(f);
    return std::fclose(f) == 0;
}

bool BotUI3DS::init(shaderProgram_s* prog2d, int uProj2d, int uEye2d) {
    prog2d_ = prog2d;
    uProj2d_ = uProj2d;
    uEye2d_ = uEye2d;
    Mtx_OrthoTilt(&proj_, 0.0f, 320.0f, 240.0f, 0.0f, -1.0f, 1.0f, true);
    vbo_ = static_cast<Vert*>(linearAlloc(kMaxVerts * sizeof(Vert)));
    spans_ = static_cast<Span*>(std::calloc(kMaxSpans, sizeof(Span)));
    if (!vbo_ || !spans_) {
        rm2_logf("ERR: BotUI3DS allocation failed");
        shutdown();
        return false;
    }
    initFallbackFont();
    initSystemFont();
    initAtlas();
    lcdReady_ = R_SUCCEEDED(gspLcdInit());
    forceRedraw_ = 2;
    ready_ = true;
    return true;
}

void BotUI3DS::shutdown() {
    restoreBacklight();
    if (lcdReady_) { gspLcdExit(); lcdReady_ = false; }
    if (worldMapState_ == 1) { C3D_TexDelete(&worldMapTex_); worldMapState_ = 0; }
    if (pixelTexReady_) { C3D_TexDelete(&pixelTex_); pixelTexReady_ = false; }
    if (atlasReady_) { C3D_TexDelete(&atlasTex_); atlasReady_ = false; }
    if (fallbackReady_) { C3D_TexDelete(&fallbackFont_); fallbackReady_ = false; }
    std::free(sysfontSheets_);
    sysfontSheets_ = nullptr;
    sysfontNumSheets_ = 0;
    sysfontReady_ = false;
    std::free(spans_);
    spans_ = nullptr;
    if (vbo_) { linearFree(vbo_); vbo_ = nullptr; }
    ready_ = false;
}

static bool readSettingsFile(const char* path, Settings3DS* out, bool requireComplete) {
    FILE* f = std::fopen(path, "r");
    if (!f) return false;
    Settings3DS tmp = out ? *out : Settings3DS{};
    uint32_t seen = 0;
    bool ok = true;
    char line[128];
    while (std::fgets(line, sizeof(line), f)) {
        if (line[0] == '\n' || line[0] == '\r' || line[0] == '#' || line[0] == '\0') continue;
        char key[40];
        int val = 0;
        if (std::sscanf(line, "%39[^=]=%d", key, &val) != 2) { ok = false; continue; }
        auto bit = [&](int idx, int lo, int hi, auto assign) {
            if (val < lo || val > hi) { ok = false; return; }
            assign(val);
            seen |= (1u << idx);
        };
        if      (std::strcmp(key, "widescreen") == 0)      bit(0,  0, 1, [&](int v){ tmp.widescreen = v != 0; });
        else if (std::strcmp(key, "stereo3d") == 0)        bit(1,  0, 1, [&](int v){ tmp.stereo3d = v != 0; });
        else if (std::strcmp(key, "modern_controls") == 0) bit(2,  0, 1, [&](int v){ tmp.modernControls = v != 0; });
        else if (std::strcmp(key, "fps60") == 0)           bit(3,  0, 1, [&](int v){ tmp.fps60 = (v != 0) && tmp.isNew3DS; });
        else if (std::strcmp(key, "smooth_tex") == 0)      bit(4,  0, 1, [&](int v){ tmp.smoothTex = v != 0; });
        else if (std::strcmp(key, "show_fps") == 0)        bit(5,  0, 1, [&](int v){ tmp.showFps = v != 0; });
        else if (std::strcmp(key, "audio_mute") == 0)      bit(6,  0, 1, [&](int v){ tmp.audioMute = v != 0; });
        else if (std::strcmp(key, "gyro_aim") == 0)        bit(7,  0, 1, [&](int v){ tmp.gyroAim = v != 0; });
        else if (std::strcmp(key, "invert_cam_x") == 0)    bit(8,  0, 1, [&](int v){ tmp.invertCamX = v != 0; });
        else if (std::strcmp(key, "btn_preset") == 0)      bit(9,  0, 2, [&](int v){ tmp.btnPreset = v; });
        else if (std::strcmp(key, "shoulder_mode") == 0)   bit(10, 0, 1, [&](int v){ tmp.shoulderMode = v; });
        else if (std::strcmp(key, "lockon_toggle") == 0)   bit(11, 0, 1, [&](int v){ tmp.lockonToggle = v != 0; });
        else if (std::strcmp(key, "ui_theme") == 0)        bit(12, 0, 3, [&](int v){ tmp.uiTheme = v; });
        else if (std::strcmp(key, "bottom_gauges") == 0)   bit(13, 0, 1, [&](int v){ tmp.bottomGauges = v != 0; });
        else if (std::strcmp(key, "update_alerts") == 0) bit(15, 0, 1, [&](int v){ tmp.updateAlerts = v != 0; });
        else if (std::strcmp(key, "bottom_motion") == 0)   bit(14, 0, 1, [&](int v){ tmp.bottomMotion = v != 0; });
    }
    if (std::ferror(f) || seen == 0u || (requireComplete && seen != ((1u << 16) - 1u))) ok = false;
    if (std::fclose(f) != 0) ok = false;
    if (ok && out) *out = tmp;
    return ok;
}

void BotUI3DS::loadSettings(Settings3DS& s) {
    bool isN3ds = false;
    APT_CheckNew3DS(&isN3ds);
    s.isNew3DS = isN3ds;
    s.fps60 = false;

    if (!readSettingsFile(kSettingsPath, &s, false)) {
        if (readSettingsFile(kSettingsBak, &s, false)) {
            rm2_logf("WARN: recovered settings.cfg from settings.cfg.bak");
        }
    }
    s.fps60 = false;
    if(s.updateAlerts)start_update(0);
}

void BotUI3DS::saveSettings(const Settings3DS& s) {
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/RockManDash2", 0777);
    FILE* f = std::fopen(kSettingsTmp, "w");
    if (!f) { rm2_logf("ERR: cannot open settings.cfg.tmp"); return; }
    std::fprintf(f, "widescreen=%d\n", s.widescreen ? 1 : 0);
    std::fprintf(f, "stereo3d=%d\n", s.stereo3d ? 1 : 0);
    std::fprintf(f, "modern_controls=%d\n", s.modernControls ? 1 : 0);
    std::fprintf(f, "fps60=%d\n", s.fps60 ? 1 : 0);
    std::fprintf(f, "smooth_tex=%d\n", s.smoothTex ? 1 : 0);
    std::fprintf(f, "show_fps=%d\n", s.showFps ? 1 : 0);
    std::fprintf(f, "audio_mute=%d\n", s.audioMute ? 1 : 0);
    std::fprintf(f, "update_alerts=%d\n", int(s.updateAlerts));
    std::fprintf(f, "gyro_aim=%d\n", s.gyroAim ? 1 : 0);
    std::fprintf(f, "invert_cam_x=%d\n", s.invertCamX ? 1 : 0);
    std::fprintf(f, "btn_preset=%d\n", s.btnPreset);
    std::fprintf(f, "shoulder_mode=%d\n", s.shoulderMode);
    std::fprintf(f, "lockon_toggle=%d\n", s.lockonToggle ? 1 : 0);
    std::fprintf(f, "ui_theme=%d\n", s.uiTheme);
    std::fprintf(f, "bottom_gauges=%d\n", s.bottomGauges ? 1 : 0);
    std::fprintf(f, "bottom_motion=%d\n", s.bottomMotion ? 1 : 0);
    bool failed = std::ferror(f) || (std::fflush(f) != 0);
    if (!failed && fsync(fileno(f)) != 0 && errno != ENOSYS && errno != ENOTSUP) failed = true;
    if (std::fclose(f) != 0) failed = true;
    if (!failed && !readSettingsFile(kSettingsTmp, nullptr, true)) failed = true;

    struct stat st{};
    bool rotate = (stat(kSettingsPath, &st) == 0);
    if (!rotate && errno != ENOENT) failed = true;
    const char* prevDst = kSettingsBak;
    if (!failed && rotate) {
        if (!readSettingsFile(kSettingsPath, nullptr, false)) prevDst = kSettingsBad;
        if (std::remove(prevDst) != 0 && errno != ENOENT) failed = true;
        if (!failed && std::rename(kSettingsPath, prevDst) != 0) failed = true;
    }
    if (!failed && std::rename(kSettingsTmp, kSettingsPath) != 0) {
        if (rotate && std::rename(prevDst, kSettingsPath) != 0) {
            rm2_logf("ERR: settings rollback failed (backup at %s)", prevDst);
        }
        failed = true;
    }
    if (failed) {
        std::remove(kSettingsTmp);
        rm2_logf("ERR: settings.cfg atomic commit failed");
    }
}

void BotUI3DS::pushLog(const char* line) {
    if (!line) return;
    std::snprintf(logRing_[logHead_], kLogLen, "%s", line);
    logHead_ = (logHead_ + 1) % kLogLines;
    ++logGen_;
    if (tab_ == TAB_OPTIONS && optPage_ == OPT_LOG) forceRedraw_ = 2;
}

void BotUI3DS::emitQuad(float x0, float y0, float x1, float y1,
                        float u0, float v0, float u1, float v1,
                        uint32_t cTop, uint32_t cBot, int texMode) {
    if (!vbo_ || vertCount_ + 6 > kMaxVerts) return;
    if (spanCount_ == 0 || spans_[spanCount_ - 1].texMode != texMode) {
        if (spanCount_ >= kMaxSpans) return;
        spans_[spanCount_] = {vertCount_, 0, texMode};
        spanCount_++;
    }
    uint8_t r0 = uint8_t((cTop >> 24) & 0xFF), g0 = uint8_t((cTop >> 16) & 0xFF),
            b0 = uint8_t((cTop >> 8) & 0xFF),  a0 = uint8_t(cTop & 0xFF);
    uint8_t r1 = uint8_t((cBot >> 24) & 0xFF), g1 = uint8_t((cBot >> 16) & 0xFF),
            b1 = uint8_t((cBot >> 8) & 0xFF),  a1 = uint8_t(cBot & 0xFF);
    Vert tl{x0, y0, u0, v0, r0, g0, b0, a0, 0.0f};
    Vert tr{x1, y0, u1, v0, r0, g0, b0, a0, 0.0f};
    Vert bl{x0, y1, u0, v1, r1, g1, b1, a1, 0.0f};
    Vert br{x1, y1, u1, v1, r1, g1, b1, a1, 0.0f};
    vbo_[vertCount_++] = tl; vbo_[vertCount_++] = tr; vbo_[vertCount_++] = bl;
    vbo_[vertCount_++] = tr; vbo_[vertCount_++] = br; vbo_[vertCount_++] = bl;
    spans_[spanCount_ - 1].count += 6;
}

void BotUI3DS::rect(float x, float y, float w, float h, uint32_t rgb, uint8_t a) {
    uint32_t c = (rgb << 8) | a;
    emitQuad(x, y, x + w, y + h, 0, 0, 0, 0, c, c, -1);
}

void BotUI3DS::atlasSprite(float x, float y, float w, float h, float u, float v, float tw, float th, bool edgeInset) {
    if (!atlasReady_) return;
    constexpr float N = 256.0f;
    float ins = edgeInset ? 0.5f : 0.0f;
    emitQuad(x, y, x + w, y + h,
             (u + ins) / N, 1.0f - (v + ins) / N,
             (u + tw - ins) / N, 1.0f - (v + th - ins) / N,
             0xFFFFFFFFu, 0xFFFFFFFFu, -3);
}

void BotUI3DS::pixelSprite(float x, float y, float w, float h, float u, float v, float tw, float th) {
    if (!pixelTexReady_) return;
    constexpr float W = 128.0f, H = 64.0f;
    emitQuad(x, y, x + w, y + h,
             u / W, 1.0f - v / H,
             (u + tw) / W, 1.0f - (v + th) / H,
             0xFFFFFFFFu, 0xFFFFFFFFu, -5);
}

void BotUI3DS::symbol(int symId, float x, float y, float size) {
    if (!atlasReady_ || symId < 0 || symId >= 8) return;
    atlasSprite(x, y, size, size, float((symId % 4) * 64), float(64 + (symId / 4) * 64), 64.0f, 64.0f, true);
}

void BotUI3DS::ps1ItemIcon(int kind, float x, float y, float size) {
    if (!pixelTexReady_ || !hasItemIcons_) return;
    int k = std::clamp(kind, 0, 15);
    pixelSprite(x, y, size, size, float((k % 4) * 16), float((k / 4) * 16), 16.0f, 16.0f);
}

void BotUI3DS::windowFrame(float x, float y, float w, float h, uint32_t fill, uint8_t a, bool selected) {
    uint32_t edge = selected ? kWhite : kSilver;
    rect(x + 1, y + 1, w - 2, h - 2, fill, a);
    rect(x + 2, y, w - 4, 1, edge, 255);
    rect(x + 2, y + h - 1, w - 4, 1, edge, 255);
    rect(x, y + 2, 1, h - 4, edge, 255);
    rect(x + w - 1, y + 2, 1, h - 4, edge, 255);
    rect(x + 1, y + 1, 1, 1, edge, 255);
    rect(x + w - 2, y + 1, 1, 1, edge, 255);
    rect(x + 1, y + h - 2, 1, 1, edge, 255);
    rect(x + w - 2, y + h - 2, 1, 1, edge, 255);
}

void BotUI3DS::panel(float x, float y, float w, float h, bool down) {
    windowFrame(x, y, w, h, down ? 0x203755 : kSteel, 255, false);
    rect(x + 2, y + 1, w - 4, 1, down ? kNavy : 0x6485A3, 255);
    rect(x + 1, y + 2, 1, h - 4, down ? kNavy : 0x6485A3, 255);
    rect(x + 2, y + h - 3, w - 4, 2, down ? kSteel : 0x1B314D, 255);
    rect(x + w - 3, y + 2, 2, h - 5, down ? kSteel : 0x1B314D, 255);
}

void BotUI3DS::button(float x, float y, float w, float h, const char* text, int id) {
    panel(x, y, w, h, pressedId_ == id);
    label(x + 4, y + (h - 18.0f) * 0.5f, w - 8, 0.51f, text, kWhite, true);
}

float BotUI3DS::layoutText(float x, float y, float scale, const char* s, bool draw, uint32_t rgb, uint8_t a) {
    const auto* p = reinterpret_cast<const uint8_t*>(s);
    float cx = x;
    uint32_t col = (rgb << 8) | a;
    while (p && *p) {
        uint32_t cp = 0;
        ssize_t n = decode_utf8(&cp, p);
        if (n <= 0) { cp = '?'; n = 1; }
        p += n;
        if (sysfontReady_) {
            int idx = fontGlyphIndexFromCodePoint(nullptr, cp);
            TGLP_s* info = fontGetGlyphInfo(nullptr);
            int sheet = (idx < 0) ? -1 : idx / info->nRows / info->nLines;
            bool ok = sheet >= 0 && sheet < sysfontNumSheets_ &&
                      idx != fontGetInfo(nullptr)->alterCharIndex && sysfontSheets_[sheet].data;
            fontGlyphPos_s gp{};
            if (ok) {
                fontCalcGlyphPos(&gp, nullptr, idx, GLYPH_POS_CALC_VTXCOORD, scale, scale * 1.17f);
                ok = gp.sheetIndex == sheet && gp.xAdvance > 0 &&
                     (cp == 32 || gp.vtxcoord.right > gp.vtxcoord.left);
            }
            if (ok) {
                if (draw && cp > 32) {
                    emitQuad(cx + gp.vtxcoord.left, y + gp.vtxcoord.top,
                             cx + gp.vtxcoord.right, y + gp.vtxcoord.bottom,
                             gp.texcoord.left, gp.texcoord.top, gp.texcoord.right, gp.texcoord.bottom,
                             col, col, sheet);
                }
                float ink = gp.vtxcoord.right - gp.vtxcoord.left;
                float advance = gp.xAdvance * (scale < 0.95f ? 0.86f : 1.0f);
                if (cp != 32 && advance > ink + 5.0f * scale) advance = ink + 5.0f * scale;
                cx += advance;
                continue;
            }
        }
        char ch = (cp >= 32 && cp < 127) ? char(cp) : '?';
        if (ch >= 'a' && ch <= 'z') ch = char(ch - 32);
        int g = (ch >= 32 && ch < 96) ? (ch - 32) : 0;
        float unit = scale * 2.0f;
        if (draw && g > 0 && fallbackReady_) {
            float u = float(g & 15) / 16.0f;
            float v = 1.0f - float(g >> 4) / 8.0f;
            emitQuad(cx, y, cx + 7.0f * unit, y + 8.0f * unit,
                     u, v, u + 7.0f / 128.0f, v - 0.125f, col, col, -2);
        }
        cx += 6.0f * unit;
    }
    return cx - x;
}

void BotUI3DS::label(float x, float y, float w, float scale, const char* s, uint32_t rgb, bool centered) {
    if (!s || !*s) return;
    float sc = scale * 1.15f;
    float width = layoutText(0, 0, sc, s, false, rgb, 255);
    if (width > w && width > 0.0f) {
        sc *= w / width;
        width = w;
    }
    float tx = x + (centered ? (w - width) * 0.5f : 0.0f);
    layoutText(tx, y - 1.0f, sc, s, true, rgb, 255);
    if (sysfontReady_ && sc > 0.50f) {
        float dx = (sc > 0.60f) ? 0.82f : 0.48f;
        uint8_t ba = (sc > 0.60f) ? 203 : 140;
        layoutText(tx + dx, y - 1.0f, sc, s, true, rgb, ba);
    }
}

void BotUI3DS::statusGauge(float y, const char* name, int val, int maxVal, bool energy, bool infinite) {
    char s[32];
    if (val < 0) val = 0;
    if (maxVal > 0 && val > maxVal) val = maxVal;
    label(77, y, 59, 0.43f, name, kSilver, false);
    rect(139, y + 4, 116, 10, 0x080F21, 255);
    int fill = 0;
    if (infinite) fill = 112;
    else if (maxVal > 0) fill = (112 * val) / maxVal;
    if (fill > 0) rect(141, y + 6, float(fill), 6, energy ? kCyan : kGold, 255);
    for (int i = 1; i < 8; i++) rect(140.0f + 14.0f * float(i), y + 5, 1, 8, kNavy, 255);
    if (maxVal <= 0 && !infinite) std::strcpy(s, "None");
    else if (infinite) std::strcpy(s, "Infinite");
    else if (energy) std::snprintf(s, sizeof(s), "%d%%", (100 * val) / maxVal);
    else std::snprintf(s, sizeof(s), "%d/%d", val, maxVal);
    label(258, y, 49, 0.43f, s, kWhite, true);
}

void BotUI3DS::completionBar(float x, float y, float w, int done, int limit) {
    rect(x, y, w, 10, 0x729BE2, 255);
    rect(x + 1, y + 1, w - 2, 8, 0x244887, 255);
    if (done > 0 && limit > 0) {
        int pw = std::max(1, (int(w - 2) * done) / limit);
        rect(x + 1, y + 1, float(pw), 8, 0x32EFC0, 255);
    }
}

void BotUI3DS::percentText(char* out, size_t sz, int done, int limit) const {
    int n = (limit > 0) ? ((done * 1000) / limit) : 0;
    if (n % 10) std::snprintf(out, sz, "%d.%d%%", n / 10, n % 10);
    else std::snprintf(out, sz, "%d%%", n / 10);
}

/* Exact RockMan3DS v1.5.2 5-tab rail (ui_draw.h:47-63) */
void BotUI3DS::drawRail() {
    static const char* kNames[5] = {"Status", "Map", "Equip", "Finds", "Options"};
    for (int i = 0; i < 5; i++) {
        float y = 4.0f + float(i) * 47.0f;
        int activeRail = (tab_ == TAB_REPORT) ? int(TAB_OPTIONS)
                       : (tab_ == TAB_CALLDATA ? int(TAB_STATUS) : int(tab_));
        bool sel = (i == activeRail);
        if (sel) windowFrame(4, y, 55, 44, kCobalt, 255, true);
        else windowFrame(4, y, 55, 44, pressedId_ == i + 1 ? kSteel : kNavy, 222, false);
        if (sel) {
            rect(10, y + 5, 1, 9, kWhite, 255);
            rect(7, y + 9, 7, 1, kWhite, 255);
            rect(9, y + 8, 3, 3, kWhite, 255);
        }
        label(7, y + 25, 49, 0.46f, kNames[i], sel ? kWhite : 0xD6E1F0, true);
        if (i == 0 && hasHeadArt_)        atlasSprite(18, y, 27, 27, 0, 0, 64, 64);
        if (i == 1)                       symbol(SYM_FOLD, 16, y, 31);
        if (i == 2 && hasBusterArt_)      atlasSprite(12, y, 39, 28, 64, 0, 64, 64);
        else if (i == 2 && hasItemIcons_) ps1ItemIcon(0, 20, y + 2, 22);
        if (i == 3 && hasItemIcons_)      ps1ItemIcon(keyItemIconKind_, 19, y + 1, 24);
        if (i == 4) {
            symbol(SYM_COG, 16, y, 30);
            if(update_available())rect(45,y+5,7,7,kCoral,255);
        }
    }
}

/* Exact RockMan3DS v1.5.2 Status screen (ui_draw.h:455-499) */
void BotUI3DS::drawStatus(const HudSnapshot& snap, const Settings3DS& s) {
    char buf[96];
    symbol(SYM_PIN, 66, 2, 23);
    label(91, 2, 122, 0.59f, stageDisplayName(snap.stage), kWhite, false);

    // Framed Zenny counter with authentic PS1 digits from GAME.DAT
    std::snprintf(buf, sizeof(buf), "%d", snap.zenny);
    int nDig = int(std::strlen(buf));
    rect(217, 6, 96, 16, kNavy, 220);
    rect(217, 6, 96, 1, kSilver, 255);
    rect(217, 21, 96, 1, kSilver, 255);
    if (hasPs1Digits_ && nDig > 0 && nDig <= 7) {
        float startX = 297.0f - float(nDig) * 8.0f;
        for (int i = 0; i < nDig; ++i) {
            int d = buf[i] - '0';
            if (d >= 0 && d <= 9) {
                float du = 64.0f + float(d < 8 ? d * 8 : (d - 8) * 8);
                float dv = (d < 8) ? 0.0f : 16.0f;
                pixelSprite(startX + float(i) * 8.0f, 6.0f, 8.0f, 16.0f, du, dv, 8.0f, 16.0f);
            }
        }
        label(298, 6, 13, 0.42f, "Z", kGold, true);
    } else {
        std::snprintf(buf, sizeof(buf), "%d Z", snap.zenny);
        label(217, 4, 96, 0.48f, buf, kGold, true);
    }

    windowFrame(68, 29, 245, s.bottomGauges ? 113.0f : 86.0f, kNavy, 199, false);
    if (hasBusterArt_) atlasSprite(73, 31, 41, 31, 64, 0, 64, 64);
    else if (hasItemIcons_) ps1ItemIcon(0, 78, 35, 24);

    const char* armText = (snap.specialAllowed && snap.specialWeapon >= 3)
        ? specialWeaponName(snap.specialWeapon)
        : "Mega Buster";
    label(117, 36, snap.canSwapArm ? 90 : 137, 0.55f, armText, kWhite, false);
    if (snap.canSwapArm) button(211, 32, 47, 30, "Swap", 60);

    if (hasItemIcons_) ps1ItemIcon(canteenIconKind_, 261, 34, 25);
    std::snprintf(buf, sizeof(buf), "%d", snap.canteenLevel);
    label(286, 37, 22, 0.49f, buf, kWhite, true);

    percentText(buf, sizeof(buf), snap.completionTotal, snap.completionLimit);
    if (s.bottomGauges) {
        statusGauge(65, "LIFE", snap.hp, snap.maxHp, false, false);
        statusGauge(84, "ENERGY", snap.energy, snap.energyMax, true, snap.energyInfinite);
        rect(77, 105, 226, 1, kSteel, 255);
        label(77, 113, 89, 0.47f, "Completion", kWhite, false);
        completionBar(168, 118, 89, snap.completionTotal, snap.completionLimit);
        label(259, 111, 48, 0.52f, buf, kMint, true);
    } else {
        rect(77, 66, 226, 1, kSteel, 255);
        label(77, 70, 165, 0.50f, "Completion", kWhite, false);
        label(245, 69, 60, 0.52f, buf, kMint, true);
        completionBar(77, 95, 226, snap.completionTotal, snap.completionLimit);
    }

    // Objective card (exact ui_draw.h:438-454)
    float oy = s.bottomGauges ? 147.0f : 121.0f;
    float otop = s.bottomGauges ? 148.0f : 132.0f;
    rect(68, oy, 245, 192.0f - oy, kNavy, 195);
    label(77, otop, 157, 0.47f, !snap.audioReady ? "Audio Notice" : "Current Objective",
          !snap.audioReady ? kGold : kMint, false);
    if (s.showFps) std::snprintf(buf, sizeof(buf), "%d FPS", snap.fps);
    else std::snprintf(buf, sizeof(buf), "Room %02d", snap.sub);
    label(238, otop + 2, 69, 0.41f, buf, kSilver, true);

    int left = finds_.roomLeft;
    if (!snap.audioReady) std::strcpy(buf, "Dump DSP firmware in Rosalina");
    else if (left > 0) std::snprintf(buf, sizeof(buf), "Search Room %02d for hidden items", snap.sub);
    else std::snprintf(buf, sizeof(buf), "Explore %s", stageDisplayName(snap.stage));
    label(77, otop + 19, 227, 0.49f, buf, kWhite, false);

    // Bottom tactile buttons: Call Data (with DATA'S REAL FACE!) & Center (exact ui_draw.h:492-498!)
    if (snap.canCallData) panel(69, 199, 121, 35, pressedId_ == 65);
    else rect(69, 199, 121, 35, kNavy, 176);
    if (hasDataArt_) atlasSprite(73, 201, 32, 31, 96, 192, 64, 64);
    else symbol(SYM_RADIO, 75, 203, 26);
    label(110, 206, 76, 0.50f, snap.canCallData ? "Call Data" : "Data busy", kWhite, false);

    panel(203, 199, 108, 35, pressedId_ == 66);
    symbol(SYM_TARGET, 211, 204, 24);
    label(240, 207, 65, 0.48f, "Center", kWhite, false);
}

/* Exact RockMan3DS v1.5.2 Map screen (ui_draw.h:205-267) — Borderless Area Map + Lazy World Map! */
void BotUI3DS::drawMap(const HudSnapshot& snap) {
    char buf[64];
    int count = 2; // 0 = Area Map, 1 = World Map (ST01T.DAT)
    if (mapPage_ >= count) mapPage_ = 0;
    std::snprintf(buf, sizeof(buf), "%s    %d / %d", mapPage_ == 0 ? "Area Map" : "World Map", mapPage_ + 1, count);
    label(67, 5, 245, 0.54f, buf, kWhite, false);

    if (mapPage_ == 0) {
        if (roomMap_.valid()) {
            int spanX = std::max(1, roomMap_.maxX - roomMap_.minX + 1);
            int spanZ = std::max(1, roomMap_.maxZ - roomMap_.minZ + 1);
            float scale = std::min(24.0f, std::min(230.0f / float(spanX), 150.0f / float(spanZ)));
            float ox = 190.0f - scale * float(roomMap_.minX + roomMap_.maxX + 1) * 0.5f;
            float oy = 111.0f + scale * float(roomMap_.minZ + roomMap_.maxZ + 1) * 0.5f;

            for (int iz = roomMap_.minZ; iz <= roomMap_.maxZ; iz++) {
                for (int ix = roomMap_.minX; ix <= roomMap_.maxX; ix++) {
                    uint8_t c = roomMap_.cells[size_t(iz * roomMap_.w + ix)];
                    if (c == 0) continue;
                    uint32_t col = (c == 3) ? 0x396094 : (c == 2 ? 0x58A0E8 : 0x2F66AD);
                    rect(ox + float(ix) * scale, oy - float(iz + 1) * scale,
                         std::max(1.0f, scale - (scale >= 6.0f ? 0.5f : 0.0f)),
                         std::max(1.0f, scale - (scale >= 6.0f ? 0.5f : 0.0f)), col, 235);
                }
            }
            for (const auto& ex : roomMap_.exits) {
                float exPx = ox + ex.x * scale;
                float eyPx = oy - ex.z * scale;
                if (exPx >= 69 && exPx <= 310 && eyPx >= 31 && eyPx <= 190) {
                    rect(exPx - 2, eyPx - 2, 5, 5, 0x32EFC0, 255);
                }
            }
            float px = ox + snap.playerCellX * scale;
            float py = oy - snap.playerCellZ * scale;
            if (px >= 69 && px <= 310 && py >= 31 && py <= 190) {
                float a = snap.playerYawRad;
                for (int i = -4; i <= 6; i++) {
                    int r = (7 - i) / 3;
                    rect(std::round(px + std::sin(a) * float(i)) - float(r),
                         std::round(py - std::cos(a) * float(i)) - float(r),
                         float(2 * r + 1), float(2 * r + 1), i < 0 ? kCoral : kGold, 255);
                }
            }
        } else {
            label(67, 100, 243, 0.47f, "No map for this area", kWhite, true);
        }
    } else {
        ensureWorldMapLoaded();
        if (worldMapState_ == 1) {
            emitQuad(102, 28, 102 + 176, 28 + 165, 0.0f, 1.0f, 1.0f, 0.0f, 0xFFFFFFFFu, 0xFFFFFFFFu, -4);
        } else {
            label(67, 100, 243, 0.47f, "World map unavailable", kWhite, true);
        }
    }

    button(65, 198, 80, 37, "Prev", 41);
    button(149, 198, 80, 37, "Locate", 42);
    button(233, 198, 82, 37, "Next", 43);
}

/* Exact RockMan3DS v1.5.2 Equip screen (ui_draw.h:519-536) — 4 direct MML2 submenu shortcuts! */
void BotUI3DS::drawEquip(const HudSnapshot& snap) {
    static const char* kNames[3] = {"Buster Parts", "Special Weapons", "Items"};
    for (int i = 0; i < 3; i++) {
        float y = 10.0f + 45.0f * float(i);
        if (i == 2) {
            panel(65, y, 123, 42, pressedId_ == 52);
            panel(192, y, 123, 42, pressedId_ == 53);
            if (hasItemIcons_) {
                ps1ItemIcon(canteenIconKind_, 70, y + 5, 32);
                ps1ItemIcon(keyItemIconKind_, 195, y + 5, 32);
            }
            label(106, y + 11, 76, 0.50f, "Items", kWhite, false);
            label(229, y + 11, 81, 0.45f, "Key Items", kWhite, false);
            continue;
        }
        panel(65, y, 250, 42, pressedId_ == 50 + i);
        if (hasBusterArt_) atlasSprite(69, y + 4, 45, 33, 64, 0, 64, 64);
        else if (hasItemIcons_) ps1ItemIcon(i ? 0 : 1, 74, y + 6, 30);
        label(119, y + 10, 171, 0.53f, kNames[i], kWhite, false);
        label(291, y + 10, 19, 0.50f, ">", kWhite, false);
    }
    rect(68, 155, 244, 1, 0x7084A2, 255);
    if (hasBusterArt_) atlasSprite(71, 162, 86, 63, 64, 0, 64, 64);
    else if (hasItemIcons_) ps1ItemIcon(0, 82, 168, 48);
    label(162, 169, 147, 0.43f, "Equipped", kMint, false);
    const char* armText = (snap.specialAllowed && snap.specialWeapon >= 3)
        ? specialWeaponName(snap.specialWeapon)
        : "Mega Buster";
    label(162, 191, 147, 0.54f, armText, kWhite, false);
}

/* Exact RockMan3DS v1.5.2 Finds Area Summary & Overall 100% Completion (ui_draw.h:280-346) */
void BotUI3DS::drawFinds(const HudSnapshot& snap) {
    char buf[96];
    button(229, 4, 84, 29, findsWorldView_ ? "Area" : "Overall", 76);

    if (findsWorldView_ > 0) {
        label(69, 5, 155, 0.60f, "Completion", kWhite, false);
        rect(68, 40, 245, 154, kNavy, 206);
        std::snprintf(buf, sizeof(buf), "%d / %d", snap.completionTotal, snap.completionLimit);
        label(78, 46, 128, 0.56f, buf, kWhite, false);
        percentText(buf, sizeof(buf), snap.completionTotal, snap.completionLimit);
        label(246, 46, 57, 0.56f, buf, kMint, true);
        completionBar(78, 71, 225, snap.completionTotal, snap.completionLimit);

        static const char* kGroups[HudSnapshot::kCheckGroups] = {
            "Special weapons", "Buster parts", "Body gear", "Key items", "Items",
            "Max upgrades", "Canteen & cure", "Archive entries", "Mini-games", "Story"
        };
        int first = (findsWorldView_ == 1) ? 0 : 5;
        for (int i = first; i < first + 5; i++) {
            float y = 84.0f + float(i - first) * 21.0f;
            int done = snap.checkDone[i], lim = snap.checkLimit[i];
            label(78, y, 154, 0.48f, kGroups[i], kWhite, false);
            std::snprintf(buf, sizeof(buf), "%d / %d", done, lim);
            label(235, y, 68, 0.48f, buf, (lim > 0 && done >= lim) ? kMint : kSilver, true);
        }
        label(69, 205, 103, 0.46f, findsWorldView_ == 1 ? "Page 1 / 2" : "Page 2 / 2", kSilver, true);
        button(182, 199, 131, 35, findsWorldView_ == 1 ? "More" : "Previous", 77);
        return;
    }

    label(69, 5, 155, 0.59f, stageDisplayName(snap.stage), kWhite, false);
    if (finds_.total <= 0) {
        rect(68, 41, 245, 139, kNavy, 195);
        label(78, 92, 225, 0.49f, "No tracked finds in this area", kSilver, true);
        return;
    }
    rect(68, 36, 245, 151, kNavy, 206);
    label(77, 39, 162, 0.50f, "Room finds in area", kWhite, false);
    std::snprintf(buf, sizeof(buf), "%d / %d", finds_.found, finds_.total);
    label(239, 38, 66, 0.54f, buf, kMint, true);
    rect(77, 62, 226, 4, kSteel, 255);
    if (finds_.found > 0) {
        rect(77, 62, float((226 * finds_.found) / finds_.total), 4, kMint, 255);
    }
    static const char* kFindLabels[StageFindIndex::kFindTypes] = {
        "Buster parts", "Special weapons", "Gear and keys", "Items", "Zenny caches"
    };
    const int kFindIcons[StageFindIndex::kFindTypes] = {1, 0, keyItemIconKind_, canteenIconKind_, zennyIconKind_};
    for (int i = 0; i < StageFindIndex::kFindTypes; i++) {
        float y = 70.0f + float(i) * 23.0f;
        int total = finds_.available[i], found = finds_.collected[i];
        if (total > found) {
            rect(71, y, 239, 21, 0x264E8C, pressedId_ == 80 + i ? 245 : 112);
            for (int j = 0; j < 4; j++) {
                rect(298.0f + float(j), y + 6.0f + float(j), 2, 2, kMint, 255);
                rect(298.0f + float(j), y + 13.0f - float(j), 2, 2, kMint, 255);
            }
        }
        if (hasItemIcons_) ps1ItemIcon(kFindIcons[i], 76, y, 20);
        label(103, y + 1, 140, 0.48f, kFindLabels[i], total ? kWhite : kSilver, false);
        std::snprintf(buf, sizeof(buf), "%d / %d", found, total);
        label(238, y + 1, 54, 0.48f, buf, !total ? kSilver : (found == total ? kMint : kWhite), true);
    }
    button(68, 193, 117, 41, "Rooms", 67);
    if (finds_.total > finds_.found) button(192, 193, 121, 41, "Next find", 75);
    else label(193, 202, 118, 0.49f, "All found", kMint, true);
}

/* Exact RockMan3DS v1.5.2 Multi-Room Finds Browser (ui_draw.h:358-415) */
void BotUI3DS::drawRoomFinds(const HudSnapshot& snap) {
    char buf[96];
    bool here = (findRoom_ == snap.sub);
    int rTotal = 0, rFound = 0;
    int catAvail[StageFindIndex::kFindTypes]{}, catColl[StageFindIndex::kFindTypes]{};
    for (const auto& e : finds_.entries) {
        if (e.room != findRoom_) continue;
        ++rTotal;
        ++catAvail[e.type];
        if (e.collected) { ++rFound; ++catColl[e.type]; }
    }

    label(68, 7, 167, 0.56f, stageDisplayName(snap.stage), kWhite, false);
    button(243, 4, 72, 33, "Back", 68);
    if (rTotal > 0) std::snprintf(buf, sizeof(buf), "Room %02d    %d / %d found", findRoom_, rFound, rTotal);
    else std::snprintf(buf, sizeof(buf), "Room %02d", findRoom_);
    label(69, 46, 156, 0.47f, buf, kWhite, false);
    if (here) label(227, 46, 85, 0.45f, "You are here", kMint, true);
    else button(228, 41, 87, 32, "My room", 72);

    static const char* kFindLabels[StageFindIndex::kFindTypes] = {
        "Buster parts", "Special weapons", "Gear and keys", "Items", "Zenny caches"
    };
    const int kFindIcons[StageFindIndex::kFindTypes] = {1, 0, keyItemIconKind_, canteenIconKind_, zennyIconKind_};

    int n = 0;
    for (const auto& e : finds_.entries) {
        if (e.room != findRoom_) continue;
        int row = n++ - findPage_ * 4;
        if (row < 0 || row >= 4) continue;
        float y = 78.0f + float(row) * 28.0f;
        rect(68, y, 245, 26, kNavy, 191);
        if (hasItemIcons_) ps1ItemIcon(kFindIcons[e.type], 72, y + 3, 20);
        if (e.collected && e.rewardName[0]) {
            std::snprintf(buf, sizeof(buf), "%s", e.rewardName);
        } else if (e.collected && e.type == 1) {
            std::snprintf(buf, sizeof(buf), "%s", specialWeaponName(int(e.content & 0xff)));
        } else {
            std::snprintf(buf, sizeof(buf), "%s", kFindLabels[e.type]);
        }
        label(96, y + 4, 110, 0.45f, buf, e.collected ? kMint : kWhite, false);
        label(210, y + 5, 50, 0.40f, "Chest", kSilver, true);
        if (e.collected) {
            label(261, y + 5, 49, 0.42f, "Found", kMint, true);
        } else {
            std::snprintf(buf, sizeof(buf), "%d / %d", catColl[e.type], catAvail[e.type]);
            label(261, y + 5, 49, 0.42f, buf, kSilver, true);
        }
    }

    if (rTotal == 0) {
        rect(68, 80, 245, 104, kNavy, 172);
        label(76, 90, 228, 0.49f, "No tracked finds here", kWhite, true);
        int nextR = -1, nextLeft = 0;
        if (finds_.roomCount > 0) {
            for (int step = 1; step <= finds_.roomCount; ++step) {
                int cand = (findRoom_ + step) % finds_.roomCount;
                int left = 0;
                for (const auto& e : finds_.entries) if (e.room == cand && !e.collected) ++left;
                if (left > 0) { nextR = cand; nextLeft = left; break; }
            }
        }
        if (nextR >= 0) {
            std::snprintf(buf, sizeof(buf), "Room %02d    %d left", nextR, nextLeft);
            label(76, 121, 228, 0.53f, buf, kMint, true);
            std::snprintf(buf, sizeof(buf), "%d left in this area", finds_.total - finds_.found);
        } else {
            std::strcpy(buf, "All tracked finds collected");
        }
        label(76, 151, 228, 0.45f, buf, kSilver, true);
    }

    button(66, 196, 70, 39, findPage_ ? "Earlier" : "Prev", 69);
    if (finds_.total > finds_.found) button(141, 196, 96, 39, "Next find", 70);
    else label(141, 205, 96, 0.49f, "All found", kMint, true);
    button(242, 196, 73, 39, (findPage_ + 1) * 4 < rTotal ? "More" : "Next", 71);
}

#include "online/update_screen.hpp"
void BotUI3DS::drawOptions(const Settings3DS& s) {
    if(optPage_==OPT_UPDATES){drawUpdates(s);return;}
    if(optPage_==OPT_MODS){
        label(68,7,163,.52f,"Mods",kWhite,false);
        button(240,4,76,29,"Back",10);
        label(69,40,240,.39f,"Active this session",kSilver,false);
        label(69,61,240,.52f,dashmods::active(),kMint,false);
        label(69,94,240,.39f,"Next launch  /  Tap to cycle",kSilver,false);
        button(66,114,248,38,dashmods::selected(),115);
        label(69,159,242,.39f,dashmods::status(),kGold,false);
        label(69,189,242,.38f,"Hold L at startup to skip mods.",kWhite,false);
        label(69,211,242,.36f,"/3ds/RockManDash2/mods/",kSilver,false);
        return;
    }
    static const char* kTitles[5] = {"Options", "Controls", "Display and text", "Bottom screen", "Recent log"};
    static const char* kRows[4][5] = {
        {"Screen", "Modern 3D controls", "Controls", "Display and text", "Bottom screen"},
        {"Buttons", "Movement", "Shoulders", "Invert camera X", "Gyro aim"},
        {"Audio", "Textures", "Frame rate", "FPS counter", "Bottom screen"},
        {"Theme", "LIFE and ENERGY", "Animate background", "", ""},
    };
    const char* kYes[2]     = {"Off", "On"};
    const char* kThemes[4]  = {"Blue", "Dark", "Dim", "Off"};
    const char* kPresets[3] = {"Standard", "Swap A/B", "Shooter"};
    const char* values[4][5] = {
        {s.widescreen ? "Wide 400x240" : "Original 320x240", kYes[s.modernControls ? 1 : 0], ">", ">", ">"},
        {kPresets[s.btnPreset], s.modernControls ? "Camera" : "Classic", s.shoulderMode ? "Strafe" : (s.isNew3DS ? "Orbit" : "Turn"), kYes[s.invertCamX ? 1 : 0], kYes[s.gyroAim ? 1 : 0]},
        {s.audioMute ? "Muted" : "On", s.smoothTex ? "Smooth" : "Sharp", "30 FPS (PS1)", kYes[s.showFps ? 1 : 0], ">"},
        {kThemes[s.uiTheme], kYes[s.bottomGauges ? 1 : 0], kYes[s.bottomMotion ? 1 : 0], "", ""},
    };

    label(68, 7, optPage_ ? 159.0f : 76.0f, 0.56f, kTitles[optPage_], kWhite, false);
    if (optPage_ == OPT_HOME) button(147, 4, 89, 29, "Report Bug", 73);
    button(240, 4, 76, 29, optPage_ ? "Back" : "Close", 10);

    if (optPage_ == OPT_LOG) {
        for (int i = 0; i < 9; i++) {
            const char* line = logRing_[(logHead_ + kLogLines - 9 + i) % kLogLines];
            label(67, 39.0f + float(i) * 16.0f, 245, 0.39f, line, kWhite, false);
        }
        button(66, 193, 248, 40, "Export full session log", 22);
        return;
    }

    float y = 36.0f;
    bool home = optPage_ == OPT_HOME;
    int count = (optPage_ == OPT_BOTTOM) ? 3 : 5;
    for (int i = 0; i < count; i++) {
        if (optPage_ == OPT_VIDEO && i == 2 && !s.isNew3DS) continue;
        if (optPage_ == OPT_CONTROLS && i == 4) {
            panel(65, y, 121, 37, pressedId_ == 15);
            panel(190, y, 125, 37, pressedId_ == 64);
            label(70, y + 9, 111, 0.45f, s.gyroAim ? "Gyro on" : "Gyro off", kWhite, true);
            label(195, y + 9, 115, 0.43f, s.lockonToggle ? "Lock: toggle" : "Lock: hold", kWhite, true);
            continue;
        }
        int id = home ? 11+i : 11 + int((y - 36.0f) / 40.0f);
        bool submenu = (optPage_ == OPT_HOME && i >= 2) || (optPage_ == OPT_VIDEO && i == 4);
        float w = (optPage_ == OPT_HOME) ? (i == 0 ? 129.0f : 53.0f) : (optPage_ == OPT_BOTTOM ? 65.0f : 94.0f);
        rect(68, y + 1, 244, home?31:36, kNavy, pressedId_ == id ? 247 : 169);
        label(75, y + 8, submenu ? 205.0f : (230.0f - w), 0.51f, kRows[optPage_][i], kWhite, false);
        if (submenu) {
            for (int j = 0; j < 8; j++) {
                rect(294.0f + float(j), y + 10.0f + float(j), 3, 2, pressedId_ == id ? kMint : kWhite, 255);
                rect(294.0f + float(j), y + 24.0f - float(j), 3, 2, pressedId_ == id ? kMint : kWhite, 255);
            }
        } else {
            panel(310.0f - w, y + 3, w, home?27:32, pressedId_ == id);
            label(314.0f - w, y + 9, w - 8.0f, 0.47f, values[optPage_][i], kWhite, true);
        }
        y += home ? 33.0f : 40.0f;
    }
    if(home){
        button(66,201,157,33,update_available()?"Software Updates *":"Software Updates",113);
        button(226,201,88,33,"Mods",114);
    }
}

void BotUI3DS::drawReport(const HudSnapshot& snap,const Settings3DS& settings){
    char s[112];
    label(68,6,162,.52f,report_sending?"Sending...":report_screen==REPORT_REVIEW?"Review report":"Report Bug",kWhite,0);
    if(!report_sending)button(240,4,76,29,"Back",74);
    if(report_screen==REPORT_HOME){
        char buf[96];
        std::snprintf(buf, sizeof(buf), "%s   %s", kVersionStr, settings.isNew3DS ? "New 3DS" : "Old 3DS");
        label(68, 34, 244, 0.45f, buf, kSilver, false);
        std::snprintf(buf, sizeof(buf), "Stage %02X / %02d  (%s)", snap.stage, snap.sub, stageDisplayName(snap.stage));
        label(68, 60, 244, 0.44f, buf, kWhite, false);
        std::snprintf(buf, sizeof(buf), "%d KB linear free  |  %d KB heap", snap.linearFreeKB, snap.heapUsedKB);
        label(68, 82, 244, 0.42f, buf, kWhite, false);
        std::snprintf(buf, sizeof(buf), "DSP %s   |   %d FPS", snap.audioReady ? "on" : "off", snap.fps);
        label(68, 104, 244, 0.42f, buf, snap.audioReady ? kMint : kCoral, false);
        button(66,135,248,33,"Wi-Fi report",100);
        label(68,177,244,.37f,exportResult_>0?"Saved in /3ds/RockManDash2/":exportResult_<0?"Save failed. Check SD card.":
            *report_message?report_message:report_unclean?"Last session may have ended early.":"No automatic uploads.",kGold,1);
        button(65,195,127,40,"Export report",20);button(196,195,119,40,"View log",21);
        return;
    }
    if(report_screen==REPORT_EDIT){
        snprintf(s,sizeof s,"Model   %s%s",report_console(),report_model<0?" (auto)":"");
        button(66,36,248,30,s,101);
        snprintf(s,sizeof s,"Issue   %s",report_types[report_type]);
        button(66,69,248,30,s,102);
        button(66,102,248,30,*report_desc?"Edit description":"Describe issue",103);
        const char *sessions[]={"No log","Current session","Previous session","2 sessions ago","3 sessions ago","4 sessions ago"};
        snprintf(s,sizeof s,"Log   %s",sessions[report_session+1]);
        button(66,135,248,30,s,104);
        label(68,171,244,.38f,*report_message?report_message:report_unclean?"Previous session may have crashed.":"Tap a row to change it.",kGold,1);
        button(66,195,248,39,"Review report",105);
        return;
    }
    const char *p=report_payload;
    for(int row=0;*p && row<6*(report_page+1);row++){
        int n=0;
        while(*p && *p!='\n'){
            int bytes=1;
            while((p[bytes]&0xc0)==0x80)bytes++;
            if(n+bytes>=(int)sizeof s)break;
            memcpy(s+n,p,bytes);s[n+bytes]=0;
            if(n && layoutText(0,0,.43f,s,false,kWhite,255)>237)break;
            n+=bytes;p+=bytes;
        }
        s[n]=0;
        if(*p=='\n')p++;
        if(row>=6*report_page)label(68,36+16*(row%6),242,.37f,s,kWhite,0);
    }
    report_last=!*p;
    if(report_page)button(66,135,117,30,"Previous",106);
    if(!report_last)button(191,135,122,30,"Next",107);
    label(68,171,244,.37f,*report_message?report_message:
        !REPORT_HOST[0]?"Wi-Fi uploads not configured.":report_last?"Send privately to RockManDash2?":"Review all pages before sending.",kGold,1);
    if(!report_sending){
        button(66,195,117,39,"Save locally",109);
        if(REPORT_HOST[0] && report_last)button(191,195,122,39,"Send Wi-Fi",108);
    }
}

void BotUI3DS::openCallData(const SaveSlotInfo slots[5]) {
    for (int i = 0; i < 5; ++i) callDataSlots_[i] = slots[i];
    callDataMsgSlot_ = -1;
    callDataStatus_ = 0;
    tab_ = TAB_CALLDATA;
    ++callDataGen_;
    forceRedraw_ = 2;
}

void BotUI3DS::updateCallDataSlots(const SaveSlotInfo slots[5], int savedSlot, bool ok) {
    for (int i = 0; i < 5; ++i) callDataSlots_[i] = slots[i];
    callDataMsgSlot_ = savedSlot;
    callDataStatus_ = ok ? 1 : -1;
    ++callDataGen_;
    forceRedraw_ = 2;
}

void BotUI3DS::closeCallData() {
    if (tab_ == TAB_CALLDATA) {
        tab_ = TAB_STATUS;
        callDataStatus_ = 0;
        callDataMsgSlot_ = -1;
        ++callDataGen_;
        forceRedraw_ = 2;
    }
}

void BotUI3DS::drawCallData() {
    char buf[96];
    if (hasDataArt_) atlasSprite(67, 2, 30, 30, 96, 192, 64, 64);
    else symbol(SYM_RADIO, 68, 4, 24);
    label(100, 6, 135, 0.56f, "Call Data", kWhite, false);
    button(240, 4, 76, 29, "Back", 90);

    if (callDataStatus_ > 0 && callDataMsgSlot_ >= 0) {
        std::snprintf(buf, sizeof(buf), "Saved to Slot %d! (B or Back to resume)", callDataMsgSlot_ + 1);
        label(68, 35, 246, 0.41f, buf, kMint, false);
    } else if (callDataStatus_ < 0) {
        label(68, 35, 246, 0.41f, "Save failed! Check SD card space.", kCoral, false);
    } else {
        label(68, 35, 246, 0.41f, "Tap a PS1 Memory Card slot to save:", kSilver, false);
    }

    for (int i = 0; i < 5; ++i) {
        float y = 55.0f + float(i) * 36.0f;
        int id = 91 + i;
        panel(66, y, 248, 33, pressedId_ == id);
        const SaveSlotInfo& sl = callDataSlots_[i];
        if (!sl.used) {
            std::snprintf(buf, sizeof(buf), "Slot %d   -   Empty", i + 1);
            label(74, y + 7, 232, 0.46f, buf, kSilver, false);
        } else if (sl.damaged) {
            std::snprintf(buf, sizeof(buf), "Slot %d   -   Damaged (Tap to overwrite)", i + 1);
            label(74, y + 7, 232, 0.44f, buf, kCoral, false);
        } else {
            uint32_t hrs = sl.playTime / 216000u;
            uint32_t mins = (sl.playTime % 216000u) / 3600u;
            uint32_t secs = (sl.playTime % 3600u) / 60u;
            std::snprintf(buf, sizeof(buf), "%d: %s", i + 1, stageDisplayName(sl.stage));
            label(74, y + 7, 166, 0.45f, buf, kWhite, false);
            std::snprintf(buf, sizeof(buf), "%02u:%02u:%02u", unsigned(hrs), unsigned(mins), unsigned(secs));
            label(242, y + 8, 66, 0.43f, buf, kMint, true);
        }
    }
}

/* Exact RockMan3DS v1.5.2 content dispatch (ui_draw.h:500-538) */
void BotUI3DS::drawContent(const HudSnapshot& snap, const Settings3DS& s) {
    if (tab_ == TAB_CALLDATA) { drawCallData(); return; }
    if (tab_ == TAB_OPTIONS)  { drawOptions(s); return; }
    if (tab_ == TAB_REPORT)   { drawReport(snap, s); return; }

    if (snap.mode == MODE_MENU) {
        static const char* kCats[8] = {
            "Menu", "Map", "Items", "Equipment", "Options", "Shop", "Development", "Call Data"
        };
        int mk = std::clamp(snap.menuKind, 0, 7);
        label(68, 15, 240, 0.64f, kCats[mk], kWhite, true);
        label(68, 48, 240, 0.43f, "Choose on the upper screen", kSilver, true);
        static const char* kKeys[9] = {"Left", "Up", "Right", "Back", "Down", "OK", "L", "Select", "R"};
        for (int i = 0; i < 9; i++) {
            float x = 68.0f + float(i % 3) * 83.0f;
            float y = 83.0f + float(i / 3) * 50.0f;
            button(x, y, 78, 44, kKeys[i], 30 + i);
        }
        return;
    }

    if (snap.mode != MODE_PLAY) {
        label(67, 66, 245, 0.68f,
              snap.mode == MODE_TITLE ? "RockManDash2"
              : (snap.mode == MODE_DIALOGUE ? "Dialogue" : "Cutscene"), kWhite, true);
        if (snap.mode == MODE_TITLE) label(68, 104, 242, 0.45f, kVersionStr, kSilver, true);
        button(92, 176, 196, 46,
               snap.mode == MODE_CUTSCENE ? "Skip" : (snap.mode == MODE_DIALOGUE ? "Next" : "Start"), 40);
        return;
    }

    if (tab_ == TAB_FINDS) { if (findOpen_) drawRoomFinds(snap); else drawFinds(snap); }
    else if (tab_ == TAB_MAP) drawMap(snap);
    else if (tab_ == TAB_EQUIP) drawEquip(snap);
    else drawStatus(snap, s);
}

/* Exact RockMan3DS v1.5.2 touch hit-testing & gestures (ui_touch.h:47-260) */
BotActions BotUI3DS::updateTouch(u32 kDown, u32 kHeld, u32 kUp, const touchPosition& touch,
                                 const HudSnapshot& snap, Settings3DS& s) {
    finish_report(false);
    finish_update(false);
    if(online_dirty){invalidate();online_dirty=false;}
    BotActions act;
    const int x = touch.px, y = touch.py;
    const UiMode mode = snap.mode;
    const bool modal = (tab_ == TAB_OPTIONS || tab_ == TAB_REPORT || tab_ == TAB_CALLDATA);

    if (tab_ == TAB_CALLDATA && (kDown & KEY_B)) {
        closeCallData();
        return act;
    }

    if (tapWait_ > 0) --tapWait_;
    if (mode != MODE_PLAY || tab_ != TAB_STATUS) tapWait_ = 0;
    if (mode != MODE_PLAY) findsWorldView_ = 0;
    if (mode != MODE_PLAY && (tab_ == TAB_MAP || tab_ == TAB_EQUIP || tab_ == TAB_FINDS)) tab_ = TAB_STATUS;

    auto hit = [&](int px, int py) -> int {
        if (s.uiTheme == 3 && !modal) return 99;
        if (px < 4 || py < 4 || px >= 316 || py >= 236) return -1;
        if (px < 60) return 1 + (py - 4) / 47;
        if (px < 64) return -1;
        if (tab_ == TAB_CALLDATA) {
            if (py < 36 && px >= 236) return 90;
            if (py >= 55 && py < 235) {
                int slot = (py - 55) / 36;
                return (slot >= 0 && slot < 5) ? (91 + slot) : -1;
            }
            return -1;
        }
        if (tab_ == TAB_OPTIONS) {
            if (py < 35) return (optPage_ == OPT_HOME && px >= 146 && px < 238) ? 73 : 10;
            if (optPage_ == OPT_LOG) return py >= 193 ? 22 : -1;
            if(optPage_==OPT_UPDATES){
                if(py>=161 && py<190)return 110;
                if(py<195 || checking || report_sending)return -1;
                return px<190?111:(update_available()?112:-1);
            }
            if(optPage_==OPT_MODS)return py>=114 && py<152 ? 115 : -1;
            if(optPage_==OPT_HOME)return py<36?-1:py>=201?(px>=225?114:113):11+(py-36)/33;
            int row = (py - 35) / 40;
            if (optPage_ == OPT_BOTTOM && row >= 3) return -1;
            if (optPage_ == OPT_CONTROLS && row == 4 && px >= 189) return 64;
            return row < 5 ? 11 + row : -1;
        }
        if (tab_ == TAB_REPORT) return report_hit(px,py);
        if (mode == MODE_MENU) {
            if (py < 81) return -1;
            if (py < 131) return px < 148 ? 30 : (px < 232 ? 31 : 32);
            if (py < 181) return px < 148 ? 33 : (px < 232 ? 34 : 35);
            return px < 148 ? 36 : (px < 232 ? 37 : 38);
        }
        if (mode != MODE_PLAY) return (py >= 174 && py <= 224 && px >= 90 && px < 290) ? 40 : -1;
        if (tab_ == TAB_MAP) return py >= 197 ? (px < 148 ? 41 : (px < 232 ? 42 : 43)) : -1;
        if (tab_ == TAB_EQUIP) {
            if (py < 10 || py >= 145) return -1;
            if (py >= 100 && px >= 191) return 53;
            return 50 + (py - 10) / 45;
        }
        if (tab_ == TAB_FINDS && !findOpen_) {
            if (py < 35 && px >= 225) return 76;
            if (findsWorldView_ > 0) return (py >= 195 && px >= 178) ? 77 : -1;
            if (py >= 70 && py < 70 + 23 * StageFindIndex::kFindTypes) {
                int type = (py - 70) / 23;
                return (finds_.available[type] > finds_.collected[type]) ? (80 + type) : -1;
            }
            if (finds_.total <= 0 || py < 192 || (px >= 190 && finds_.total == finds_.found)) return -1;
            return px < 190 ? 67 : 75;
        }
        if (tab_ == TAB_FINDS && findOpen_) {
            if (py < 40 && px >= 240) return 68;
            if (py >= 195) return px < 141 ? 69 : (px < 240 ? 70 : 71);
            if (findRoom_ != snap.sub && py >= 41 && py < 73 && px >= 228) return 72;
            return -1;
        }
        // Status tab hit zones (exact ui_touch.h:100-103)
        if (py < 30) return -1;
        if (py < 65 && px >= 69 && px < 260 && snap.canSwapArm) return 60;
        if (py < 196) return 61; // Drag=orbit cam, Hold=Lock-On, Double-tap=Look!
        return px < 194 ? 65 : (px >= 200 ? 66 : -1);
    };

    if (kDown & KEY_TOUCH) {
        originMode_ = mode;
        pressedId_ = hit(x, y);
        startX_ = lastX_ = x;
        startY_ = lastY_ = y;
        holdTicks_ = 0;
        drag_ = false;
        forceRedraw_ = 2;
    }

    if (originMode_ != mode && pressedId_ >= 0) {
        pressedId_ = -1;
        drag_ = false;
        forceRedraw_ = 2;
    }

    if ((kHeld & KEY_TOUCH) && pressedId_ >= 0) {
        ++holdTicks_;
        if (std::abs(x - startX_) + std::abs(y - startY_) >= 8 || hit(x, y) != pressedId_) drag_ = true;
        if (drag_ && (pressedId_ == 61 || pressedId_ == 60)) {
            int dx = x - lastX_, dy = y - lastY_;
            if (std::abs(dx) < 60 && std::abs(dy) < 60) {
                float sign = s.invertCamX ? -1.0f : 1.0f;
                act.touchCamDx = float(dx) * 0.015f * sign;
                act.touchCamDy = float(dy) * 0.010f;
            }
        }
        lastX_ = x;
        lastY_ = y;
        // Exact MML1 hold-to-lock-on (ui_touch.h:169)!
        if (!drag_ && pressedId_ == 61 && holdTicks_ >= 12 && !s.lockonToggle) {
            act.padPulse |= 0x0200; // PAD_R2 Lock-On
        }
        // Continuous keypad hold for smooth menu scrolling
        if (!drag_ && pressedId_ >= 30 && pressedId_ <= 38) {
            static const uint16_t kKeyMasks[9] = {
                0x0080, 0x0010, 0x0020, // Left, Up, Right
                0x4000, 0x0040, 0x2000, // Back (Cross), Down, OK (Circle)
                0x0400, 0x0001, 0x0800  // L1, Select, R1
            };
            act.padPulse |= kKeyMasks[pressedId_ - 30];
        }
    }

    if (kUp & KEY_TOUCH) {
        int b = pressedId_;
        bool wasDrag = drag_;
        pressedId_ = -1;
        drag_ = false;
        forceRedraw_ = 2;

        if (!wasDrag && b >= 0) {
            if (b == 61) {
                if (holdTicks_ >= 12) {
                    if (s.lockonToggle) act.toggleLockLatch = true;
                } else if (tapWait_ > 0) {
                    tapWait_ = 0;
                    touchLook_ = !touchLook_;
                } else {
                    tapWait_ = 10;
                }
            } else {
                tapWait_ = 0;
                if (b == 99) {
                    s.uiTheme = 0;
                    saveSettings(s);
                    act.settingsChanged = true;
                } else if (b >= 1 && b <= 5) {
                    confirm_download=0;
                    Tab target = Tab(b - 1);
                    if (!(mode != MODE_PLAY && (target == TAB_MAP || target == TAB_EQUIP || target == TAB_FINDS))) {
                        findsWorldView_ = 0;
                        findOpen_ = false;
                        tab_ = target;
                        optPage_ = OPT_HOME;
                        mapPage_ = 0;
                        exportResult_ = 0;
                    }
                } else if (b >= 10 && b <= 15) {
                    confirm_download=0;
                    int row = b - 11;
                    if (optPage_ == OPT_LOG) { tab_ = TAB_REPORT; optPage_ = OPT_HOME; }
                    else if (row < 0) {
                        if (optPage_ == OPT_BOTTOM) optPage_ = OPT_VIDEO;
                        else if (optPage_ != OPT_HOME) optPage_ = OPT_HOME;
                        else tab_ = TAB_STATUS;
                    } else {
                        if (optPage_ == OPT_VIDEO && !s.isNew3DS && row >= 2) {
                            if (row == 4) row = -1;
                            else ++row;
                        }
                        if (optPage_ == OPT_HOME) {
                            if (row == 0) { s.widescreen = !s.widescreen; act.settingsChanged = true; }
                            else if (row == 1) { s.modernControls = !s.modernControls; act.settingsChanged = true; }
                            else if (row == 2) optPage_ = OPT_CONTROLS;
                            else if (row == 3) optPage_ = OPT_VIDEO;
                            else if (row == 4) optPage_ = OPT_BOTTOM;
                        } else if (optPage_ == OPT_CONTROLS) {
                            if (row == 0) { s.btnPreset = (s.btnPreset + 1) % 3; act.settingsChanged = true; }
                            else if (row == 1) { s.modernControls = !s.modernControls; act.settingsChanged = true; }
                            else if (row == 2) { s.shoulderMode = 1 - s.shoulderMode; act.settingsChanged = true; }
                            else if (row == 3) { s.invertCamX = !s.invertCamX; act.settingsChanged = true; }
                            else if (row == 4) { s.gyroAim = !s.gyroAim; act.settingsChanged = true; }
                        } else if (optPage_ == OPT_VIDEO) {
                            if (row == 0) { s.audioMute = !s.audioMute; act.settingsChanged = true; }
                            else if (row == 1) { s.smoothTex = !s.smoothTex; act.settingsChanged = true; }
                            else if (row == 2) { /* Frame rate locked to authentic PS1 30 FPS */ }
                            else if (row == 3) { s.showFps = !s.showFps; act.settingsChanged = true; }
                            else if (row == 4) optPage_ = OPT_BOTTOM;
                        } else if (optPage_ == OPT_BOTTOM) {
                            if (row == 0) { s.uiTheme = (s.uiTheme + 1) % 4; act.settingsChanged = true; }
                            else if (row == 1) { s.bottomGauges = !s.bottomGauges; act.settingsChanged = true; }
                            else if (row == 2) { s.bottomMotion = !s.bottomMotion; act.settingsChanged = true; }
                        }
                        if (act.settingsChanged) saveSettings(s);
                    }
                } else if (b == 90) {
                    closeCallData();
                } else if (b >= 91 && b <= 95) {
                    act.saveSlotReq = b - 91;
                } else if (b == 64) {
                    s.lockonToggle = !s.lockonToggle;
                    saveSettings(s);
                    act.settingsChanged = true;
                } else if (b == 20) {
                    exportResult_ = exportSessionReport(snap, s, false) ? 1 : -1;
                } else if (b == 22) {
                    exportResult_ = exportSessionReport(snap, s, true) ? 1 : -1;
                    tab_ = TAB_REPORT;
                    optPage_ = OPT_HOME;
                } else if (b == 21) {
                    tab_ = TAB_OPTIONS;
                    optPage_ = OPT_LOG;
                } else if(b>=100 && b<=109){
                    if(b==100)exportResult_=0;
                    report_action(b);
                } else if(b==114){
                    optPage_=OPT_MODS;
                } else if(b==115 && optPage_==OPT_MODS){
                    dashmods::cycle();
                    invalidate();
                } else if(b==113){
                    optPage_=OPT_UPDATES;
                    confirm_download=0;
                    if(!latest.revision || update_result==UPDATE_UNAVAILABLE)start_update(0);
                } else if(b==110 && confirm_download){
                    download_dsx=!download_dsx;
                } else if(b==110){
                    s.updateAlerts=!s.updateAlerts;
                    saveSettings(s);
                } else if(b==111){
                    if(confirm_download)confirm_download=0;
                    else start_update(0);
                } else if(b==112 && update_available()){
                    if(confirm_download)start_update(1);
                    else confirm_download=1;
                } else if (b == 73) {
                    report_init();
                    tab_ = TAB_REPORT;
                    exportResult_ = 0;
                } else if (b == 74 && report_screen!=REPORT_HOME) {
                    report_screen=report_screen==REPORT_REVIEW?REPORT_EDIT:REPORT_HOME;
                    report_info("");
                } else if (b == 74) {
                    tab_ = TAB_OPTIONS;
                    optPage_ = OPT_HOME;
                } else if (b == 40) {
                    act.padPulse |= (mode == MODE_DIALOGUE) ? 0x2000 : 0x0008;
                } else if (b >= 41 && b <= 43) {
                    mapPage_ = (b == 42) ? 0 : ((mapPage_ + 2 + (b == 41 ? -1 : 1)) % 2);
                } else if (b >= 50 && b <= 53) {
                    static const EquipJump kJumps[4] = {JUMP_BUSTER, JUMP_WEAPONS, JUMP_ITEMS, JUMP_KEY_ITEMS};
                    act.equipJump = kJumps[b - 50];
                } else if (b == 60) {
                    act.swapArm = true;
                } else if (b == 65 && snap.canCallData) {
                    act.callData = true;
                } else if (b == 66) {
                    act.centerCam = true;
                } else if (b == 76) {
                    findsWorldView_ = findsWorldView_ ? 0 : 1;
                } else if (b == 77) {
                    findsWorldView_ = 3 - findsWorldView_;
                } else if (b >= 80 && b < 80 + StageFindIndex::kFindTypes) {
                    // Exact MML1 category_target(): jump straight to the room with a missing find of this category!
                    int type = b - 80;
                    int rc = std::max(1, finds_.roomCount);
                    for (int step = 0; step < rc; ++step) {
                        int cand = (snap.sub + step) % rc;
                        int row = 0;
                        for (const auto& e : finds_.entries) {
                            if (e.room != cand) continue;
                            if (e.type == type && !e.collected) {
                                findRoom_ = cand;
                                findPage_ = row / 4;
                                findOpen_ = true;
                                step = rc;
                                break;
                            }
                            ++row;
                        }
                    }
                } else if (b == 67 || b == 75) {
                    if (finds_.total > 0 && !(b == 75 && finds_.found >= finds_.total)) {
                        findOpen_ = true;
                        findRoom_ = snap.sub;
                        findPage_ = 0;
                        if (b == 75) {
                            int rc = std::max(1, finds_.roomCount);
                            for (int step = 0; step < rc; ++step) {
                                int cand = (snap.sub + step) % rc;
                                int row = 0;
                                for (const auto& e : finds_.entries) {
                                    if (e.room != cand) continue;
                                    if (!e.collected) {
                                        findRoom_ = cand;
                                        findPage_ = row / 4;
                                        step = rc;
                                        break;
                                    }
                                    ++row;
                                }
                            }
                        }
                    }
                } else if (b == 68) {
                    findOpen_ = false;
                } else if (b == 69 || b == 71) {
                    if (finds_.roomCount > 0) {
                        int dir = (b == 69) ? -1 : 1;
                        int rTot = 0;
                        for (const auto& e : finds_.entries) if (e.room == findRoom_) ++rTot;
                        if (dir > 0 && (findPage_ + 1) * 4 < rTot) ++findPage_;
                        else if (dir < 0 && findPage_ > 0) --findPage_;
                        else {
                            findRoom_ = (findRoom_ + dir + finds_.roomCount) % finds_.roomCount;
                            int nt = 0;
                            for (const auto& e : finds_.entries) if (e.room == findRoom_) ++nt;
                            findPage_ = (dir < 0 && nt > 0) ? ((nt - 1) / 4) : 0;
                        }
                    }
                } else if (b == 70) {
                    if (finds_.roomCount > 0) {
                        for (int step = 1; step <= finds_.roomCount; ++step) {
                            int cand = (findRoom_ + step) % finds_.roomCount;
                            int row = 0;
                            for (const auto& e : finds_.entries) {
                                if (e.room != cand) continue;
                                if (!e.collected) {
                                    findRoom_ = cand;
                                    findPage_ = row / 4;
                                    step = finds_.roomCount;
                                    break;
                                }
                                ++row;
                            }
                        }
                    }
                } else if (b == 72) {
                    findRoom_ = snap.sub;
                    findPage_ = 0;
                }
            }
        }
    }

    if (tab_ != TAB_STATUS || mode != MODE_PLAY || act.centerCam || act.callData || act.swapArm || (act.padPulse & 0x0200)) {
        touchLook_ = false;
    }
    if (touchLook_) act.padPulse |= 0x0100; // PAD_L2 Look Mode (exact MML1 ui_touch.h:259!)
    return act;
}

void BotUI3DS::render(C3D_RenderTarget* target, float, const HudSnapshot& snap, const Settings3DS& s) {
    if (!ready_ || !target) return;

    const bool modal = (tab_ == TAB_OPTIONS || tab_ == TAB_REPORT || tab_ == TAB_CALLDATA);
    const bool off = (s.uiTheme == 3) && !modal;
    setBacklightOff(off);

    bool dirty = (off != lastOff_) || (tab_ != lastTab_) || (optPage_ != lastOptPage_) ||
                 (callDataGen_ != lastCallDataGen_) ||
                 (mapPage_ != lastMapPage_) || (findsWorldView_ != lastFindsWorld_) ||
                 (findOpen_ != lastFindOpen_) || (findRoom_ != lastFindRoom_) ||
                 (findPage_ != lastFindsPage_) || (finds_.found != lastFindsFound_) ||
                 (finds_.total != lastFindsTotal_) || (exportResult_ != lastExport_) ||
                 (pressedId_ != lastPressed_) || (touchLook_ != lastTouchLook_) ||
                 (s.uiTheme != lastTheme_) || (s.bottomGauges != lastGauges_) || (s.bottomMotion != lastMotion_) ||
                 (snap.mode != lastSnap_.mode) || (snap.menuKind != lastSnap_.menuKind) ||
                 (snap.stage != lastSnap_.stage) || (snap.sub != lastSnap_.sub) ||
                 (snap.hp != lastSnap_.hp) || (snap.maxHp != lastSnap_.maxHp) ||
                 (snap.zenny != lastSnap_.zenny) || (snap.specialWeapon != lastSnap_.specialWeapon) ||
                 (snap.specialAllowed != lastSnap_.specialAllowed) || (snap.canSwapArm != lastSnap_.canSwapArm) ||
                 (snap.canCallData != lastSnap_.canCallData) ||
                 (snap.completionTotal != lastSnap_.completionTotal) ||
                 (snap.energy != lastSnap_.energy) || (snap.energyMax != lastSnap_.energyMax) ||
                 (snap.canteenLevel != lastSnap_.canteenLevel) || (snap.audioReady != lastSnap_.audioReady) ||
                 ((s.showFps || tab_ == TAB_REPORT) && snap.fps != lastSnap_.fps) ||
                 (tab_ == TAB_MAP && mapPage_ == 0 && (std::fabs(snap.playerCellX - lastSnap_.playerCellX) > 0.12f ||
                                                       std::fabs(snap.playerCellZ - lastSnap_.playerCellZ) > 0.12f ||
                                                       std::fabs(snap.playerYawRad - lastSnap_.playerYawRad) > 0.08f)) ||
                 (tab_ == TAB_OPTIONS && optPage_ == OPT_LOG && logGen_ != lastLogGen_);

    if (dirty) {
        lastSnap_ = snap;
        lastTab_ = tab_;
        lastOptPage_ = optPage_;
        lastMapPage_ = mapPage_;
        lastFindsWorld_ = findsWorldView_;
        lastFindOpen_ = findOpen_;
        lastFindRoom_ = findRoom_;
        lastFindsPage_ = findPage_;
        lastFindsFound_ = finds_.found;
        lastFindsTotal_ = finds_.total;
        lastExport_ = exportResult_;
        lastPressed_ = pressedId_;
        lastTouchLook_ = touchLook_;
        lastOff_ = off;
        lastTheme_ = s.uiTheme;
        lastGauges_ = s.bottomGauges;
        lastMotion_ = s.bottomMotion;
        lastLogGen_ = logGen_;
        lastCallDataGen_ = callDataGen_;
        forceRedraw_ = 2;
    }

    int phase = (s.bottomMotion && !off) ? int((snap.frameTick >> (s.isNew3DS ? 1 : 2)) & 63u) : 0;

    if (forceRedraw_ > 0) {
        --forceRedraw_;
        vertCount_ = 0;
        spanCount_ = 0;
        bgTileFirst_ = 0;
        bgTileEnd_ = 0;

        if (!off) {
            rect(0, 0, 320, 240, kIndigo, 255);
            if (atlasReady_ && hasBgArt_) {
                bgTileFirst_ = vertCount_;
                for (int y = phase - 64; y < 256 + phase; y += 64) {
                    for (int x = phase - 64; x < 320 + phase; x += 64) {
                        atlasSprite(float(x), float(y), 64.0f, 64.0f, 128.0f, 0.0f, 64.0f, 64.0f, false);
                    }
                }
                bgTileEnd_ = vertCount_;
            }
            if (s.uiTheme == 1) rect(0, 0, 320, 240, 0x060D20, 207);
            else rect(0, 0, 320, 240, 0x17244F, 139);

            drawRail();
            drawContent(snap, s);

            if (s.uiTheme == 2 && !modal) rect(0, 0, 320, 240, 0x000000, 135);
        }
        if (vertCount_ > 0) GSPGPU_FlushDataCache(vbo_, vertCount_ * sizeof(Vert));
    } else if (phase != prevBgPhase_ && bgTileFirst_ < bgTileEnd_) {
        float delta = float(phase - prevBgPhase_);
        for (uint32_t i = bgTileFirst_; i < bgTileEnd_; i++) {
            vbo_[i].x += delta;
            vbo_[i].y += delta;
        }
        GSPGPU_FlushDataCache(vbo_ + bgTileFirst_, (bgTileEnd_ - bgTileFirst_) * sizeof(Vert));
    }
    prevBgPhase_ = phase;

    C3D_RenderTargetClear(target, C3D_CLEAR_COLOR, 0x060D20u, 0);
    C3D_FrameDrawOn(target);
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    C3D_CullFace(GPU_CULL_NONE);
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ZERO);

    C3D_BindProgram(prog2d_);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj2d_, &proj_);
    if (uEye2d_ >= 0) C3D_FVUnifSet(GPU_VERTEX_SHADER, uEye2d_, 0.0f, 0.0f, 0.0f, 0.0f);

    C3D_AttrInfo* ai = C3D_GetAttrInfo();
    AttrInfo_Init(ai);
    AttrInfo_AddLoader(ai, 0, GPU_FLOAT, 2);
    AttrInfo_AddLoader(ai, 1, GPU_FLOAT, 2);
    AttrInfo_AddLoader(ai, 2, GPU_UNSIGNED_BYTE, 4);
    AttrInfo_AddLoader(ai, 3, GPU_FLOAT, 1);

    C3D_BufInfo* bi = C3D_GetBufInfo();
    BufInfo_Init(bi);
    BufInfo_Add(bi, vbo_, sizeof(Vert), 4, 0x3210);

    int lastMode = -999;
    for (uint32_t i = 0; i < spanCount_; i++) {
        int tm = spans_[i].texMode;
        if (tm != lastMode) {
            C3D_TexEnv* env = C3D_GetTexEnv(0);
            C3D_TexEnvInit(env);
            if (tm >= 0 && tm < sysfontNumSheets_) {
                C3D_TexBind(0, &sysfontSheets_[tm]);
                C3D_TexEnvSrc(env, C3D_RGB, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                C3D_TexEnvFunc(env, C3D_RGB, GPU_REPLACE);
                C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                C3D_TexEnvFunc(env, C3D_Alpha, GPU_MODULATE);
                C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                C3D_AlphaTest(true, GPU_GREATER, 4);
            } else if (tm == -3 && atlasReady_) {
                C3D_TexBind(0, &atlasTex_);
                C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
                C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                C3D_AlphaTest(true, GPU_GREATER, 0);
            } else if (tm == -5 && pixelTexReady_) {
                C3D_TexBind(0, &pixelTex_);
                C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
                C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                C3D_AlphaTest(true, GPU_GREATER, 0);
            } else if (tm == -4 && worldMapState_ == 1) {
                C3D_TexBind(0, &worldMapTex_);
                C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
                C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                C3D_AlphaTest(false, GPU_ALWAYS, 0);
            } else if (tm == -2 && fallbackReady_) {
                C3D_TexBind(0, &fallbackFont_);
                C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
                C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                C3D_AlphaTest(true, GPU_GREATER, 0);
            } else {
                C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
                C3D_TexEnvScale(env, C3D_Both, GPU_TEVSCALE_1);
                C3D_AlphaTest(false, GPU_ALWAYS, 0);
            }
            lastMode = tm;
        }
        C3D_DrawArrays(GPU_TRIANGLES, int(spans_[i].first), int(spans_[i].count));
    }
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
}

} // namespace od::rm2
