#pragma once
#include "legends3ds/actor_resource.h"
#include "legends3ds/material_cache.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace l3 {
constexpr size_t kActorMaterialEntryLimit = 64;
constexpr uint64_t kActorMaterialDecodedLimit = 1024u * 1024u;
// Optional rows (other class-0x20 actors, class-0x60 objects) are admitted only
// while the cache stays inside the decoded budget the runtime preflight
// enforces: 256x256 indices + an 8bpp palette per entry -> 15 entries.
constexpr size_t kActorMaterialOptionalEntryLimit =
    size_t(kActorMaterialDecodedLimit / (256u * 256u + 512u + 64u));
static_assert(kActorMaterialOptionalEntryLimit == 15, "actor material optional cap");
// Original CLUT/TPAGE bindings; no texture-name or palette substitution.
uint32_t actor_material_word(const PbdTri& face);
uint32_t actor_material_word(const PbdQuad& face);
std::vector<uint32_t> collect_actor_material_words(const ActorMeshResource& resource);
// Host-only load-time collection of the resource profiles already admitted by
// ActorAreaRuntime. Unsupported actors are not assigned guessed material data.
// also_resident: other words sharing the same cache (E0 objects, effects); the
// optional rows are admitted only while the union stays within
// kActorMaterialOptionalEntryLimit.
// optional_cap: a lower cap for the area (its GPU texture pages left after
// terrain, player and background pages, see l3cook_actor_material_cache).
std::vector<uint32_t> collect_admitted_actor_material_words(const EbdDirectory& ebd,
    const std::vector<uint32_t>& also_resident = {},
    size_t optional_cap = kActorMaterialOptionalEntryLimit);
// ST00 E0/05 boxes and E0/08 targets/doors drawn by the native runtime: the
// raw single-part material word of every (E0,5)/(E0,8) row, all three tiers.
std::vector<uint32_t> collect_admitted_e0_object_material_words(const EbdDirectory& ebd);
// Class-0x80 effect words: every class 0x80 / subtype 0x80 mesh (all
// variants and tiers, the 0x8002F9C4 rows of the subtype-0x80 burst) and the
// subtype-0x83 puff's fixed TPAGE/CLUT word (0x80044C94 stores 0x3D48002E).
constexpr uint32_t kSourceEffect83MaterialWord = 0x3D48002Eu;
// The Mega Buster shot sprite (class 0x10 subtype 0x81, 0x800437F8 +88):
// 0x80097DAC[+4FC]; level 0 is the tutorial loadout (+4FC measured 0).
constexpr uint32_t kSourceBusterShot81MaterialWordLevel0 = 0x3EB4002Eu;
std::vector<uint32_t> collect_admitted_effect_material_words(const EbdDirectory& ebd);
MaterialCache load_actor_material_cache(const std::vector<uint8_t>& bytes,
                                       uint64_t decoded_limit = kActorMaterialDecodedLimit);
// Same byte UV/pixel-center and bottom-origin conversion as the player renderer.
// Does not clamp V128 into a 128-row upload or invent unwritten VRAM pixels.
std::array<float,2> actor_render_uv(uint8_t u, uint8_t v);
} // namespace l3
