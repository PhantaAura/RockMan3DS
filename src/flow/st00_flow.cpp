#include "legends3ds/st00_flow.h"
#include "legends3ds/endian_io.h"
#include "legends3ds/l3map.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace l3 {
namespace {
constexpr uint32_t kExpectedLoadBase = 0x80100000u;
constexpr uint32_t kObjectPtrTableAddr = 0x8011AB3Cu;
constexpr uint32_t kAuxPtrTableAddr = 0x8011AC40u;
constexpr uint32_t kAreaSetupBlobAddr = 0x8011AC54u;
constexpr uint32_t kSetupSelectorTableAddr = 0x8011ADE4u;
constexpr uint32_t kSetupSeedTableAddr = 0x8011AD1Cu;
constexpr uint32_t kResourcePtrTableAddr = 0x8011A6F0u;
constexpr size_t kL3FlowHeaderBytes = 40;
constexpr size_t kL3FlowAreaBytes = 48;

size_t addr_to_offset(uint32_t addr, uint32_t base, size_t bytes, size_t need = 1) {
    if (addr < base) throw std::runtime_error("ST00 flow pointer is below overlay load base");
    const uint64_t off = uint64_t(addr) - uint64_t(base);
    if (off + need > bytes) throw std::runtime_error("ST00 flow pointer is outside overlay payload");
    return static_cast<size_t>(off);
}

uint32_t pointer_to_offset(uint32_t ptr, uint32_t base, size_t bytes, size_t need = 1) {
    const size_t off = addr_to_offset(ptr, base, bytes, need);
    if (off > std::numeric_limits<uint32_t>::max()) throw std::runtime_error("ST00 flow relative pointer overflows u32");
    return static_cast<uint32_t>(off);
}

uint32_t read_table_u32(const std::vector<uint8_t>& d, uint32_t table_addr,
                        size_t index, uint32_t base) {
    const size_t off = addr_to_offset(table_addr, base, d.size(), (index + 1u) * 4u);
    return rd_u32(d.data() + off + index * 4u);
}
}

St00AuxList parse_st00_aux_list(const uint8_t* data, size_t bytes) {
    if (!data || bytes < kSt00AuxRecordBytes) throw std::runtime_error("empty/truncated ST00 aux list");
    St00AuxList out;
    size_t p = 0;
    while (bytes - p >= kSt00AuxRecordBytes) {
        const int16_t first = static_cast<int16_t>(rd_u16(data + p));
        if (first == -1) {
            out.bytes_consumed = p + kSt00AuxRecordBytes;
            return out;
        }
        St00AuxRecord r;
        std::copy_n(data + p, kSt00AuxRecordBytes, r.raw.begin());
        for (size_t i = 0; i < r.halfwords.size(); ++i) {
            r.halfwords[i] = static_cast<int16_t>(rd_u16(data + p + i * 2u));
        }
        out.records.push_back(r);
        p += kSt00AuxRecordBytes;
    }
    throw std::runtime_error("ST00 aux list has no full 24-byte -1 sentinel slot");
}

St00AuxList parse_st00_aux_list(const std::vector<uint8_t>& data, size_t offset) {
    if (offset >= data.size()) throw std::runtime_error("ST00 aux list offset out of range");
    return parse_st00_aux_list(data.data() + offset, data.size() - offset);
}

namespace {
// ST00 0x8010038C: lw a0,-22800 / -21700 / -21440 / blob -21420 / selector -21020 / seed -21220 (0x8012 base).
constexpr StageFlowAddresses kSt00Flow{0, 5, kObjectPtrTableAddr, kAuxPtrTableAddr, kAreaSetupBlobAddr,
    kSetupSelectorTableAddr, kSetupSeedTableAddr, kResourcePtrTableAddr};
// ST02 0x801000B0 (no bound check): resource 0x801068E0, objects 0x80106940,
// aux 0x80106968, blob 0x80106978, selector 0x80106C18, seed 0x80106A18.
// Each table holds four rows (the fifth word ends the table: 0xFF / 0xFFFF /
// 0x40600), and event 4 visits area byte 3 (M3_ROADMAP.md), so four areas.
constexpr StageFlowAddresses kSt02Flow{2, 4, 0x80106940u, 0x80106968u, 0x80106978u,
    0x80106C18u, 0x80106A18u, 0x801068E0u};
// ST03 0x80100524 (base 0x80110000): resource 0x801146C4, objects
// 0x80114918, aux 0x80114B7C, blob 0x80114BA0, selector 0x80114F08, seed
// 0x80114D08; nine rows (word 10 ends each table). ST03.BIN and ST03B.BIN
// carry the same overlay.
constexpr StageFlowAddresses kSt03Flow{3, 9, 0x80114918u, 0x80114B7Cu, 0x80114BA0u,
    0x80114F08u, 0x80114D08u, 0x801146C4u};
// Stage 4 (Apple Market) 0x80100270 (base 0x80110000): resource 0x8010A8C8,
// objects 0x8010AA84, aux 0x8010AC4C (six pointers), blob 0x8010AC64, seed
// 0x8010AD54, selector 0x8010AD9C. Six areas: the town and five shops.
constexpr StageFlowAddresses kSt04Flow{4, 6, 0x8010AA84u, 0x8010AC4Cu, 0x8010AC64u,
    0x8010AD9Cu, 0x8010AD54u, 0x8010A8C8u};
// Stage 9 (the ruins) 0x80100398 (base 0x80120000): objects 0x8011D488, aux
// 0x8011DAAC (nine pointers), blob 0x8011DAD0, seed 0x8011DC38, selector
// 0x8011DC90. The area setup does not call 0x80022FD4; the table it passes
// to 0x8005DC10 (0x8011BBB4) stands as the resource table (CANDIDATE).
constexpr StageFlowAddresses kSt09Flow{9, 9, 0x8011D488u, 0x8011DAACu, 0x8011DAD0u,
    0x8011DC90u, 0x8011DC38u, 0x8011BBB4u};
// Stage 0x0C (the forest path) 0x80100C1C (base 0x80110000): resource
// 0x8010C3A4, objects 0x8010C468, aux 0x8010C4D8, blob 0x8010C4E8, selector
// 0x8010C788, seed 0x8010C588. One area (ST0C.BIN carries its own EBD and
// message file; CANDIDATE row count).
// Stage 5 (Uptown) 0x801008F4 / 0x80100ABC (base 0x80130000): resource
// 0x8012DCFC, objects 0x8012DFB8, aux 0x8012E1F4 (five pointers), blob
// 0x8012E208, selector 0x8012E438, seed 0x8012E2D0. Five areas (area 3 has no
// container).
constexpr StageFlowAddresses kSt05Flow{5, 5, 0x8012DFB8u, 0x8012E1F4u, 0x8012E208u,
    0x8012E438u, 0x8012E2D0u, 0x8012DCFCu};
// Stage 6 (City Hall plaza) 0x80100600 (base 0x80120000): resource 0x80121EE4,
// objects 0x801220A0, aux 0x80122208 (six pointers), blob 0x80122220, selector
// 0x801224F0, seed 0x80122310. Six areas (area 5 has no container).
constexpr StageFlowAddresses kSt06Flow{6, 6, 0x801220A0u, 0x80122208u, 0x80122220u,
    0x801224F0u, 0x80122310u, 0x80121EE4u};
constexpr StageFlowAddresses kSt0CFlow{0x0C, 1, 0x8010C468u, 0x8010C4D8u, 0x8010C4E8u,
    0x8010C788u, 0x8010C588u, 0x8010C3A4u};
// Stage 0x0F (City Hall interiors) 0x801000CC (base 0x80100000): objects
// 0x80104B24, aux 0x80104C54 (four pointers), blob 0x80104C64 (area * 40),
// selector 0x80104D14, seed 0x80104D04; four areas (area 1 has no container).
// The overlay never calls 0x80022FD4, so it has no resource table (0).
constexpr StageFlowAddresses kSt0FFlow{0x0F, 4, 0x80104B24u, 0x80104C54u, 0x80104C64u,
    0x80104D14u, 0x80104D04u, 0u};
}

const StageFlowAddresses* stage_flow_addresses_us(uint8_t stage) noexcept {
    switch (stage) {
    case 0: return &kSt00Flow;
    case 2: return &kSt02Flow;
    case 3: return &kSt03Flow;
    case 4: return &kSt04Flow;
    case 5: return &kSt05Flow;
    case 6: return &kSt06Flow;
    case 9: return &kSt09Flow;
    case 0x0C: return &kSt0CFlow;
    case 0x0F: return &kSt0FFlow;
    default: return nullptr;
    }
}

St00FlowSource parse_st00_flow_us(const std::vector<uint8_t>& d, uint32_t load_base) {
    return parse_stage_flow_us(d, kSt00Flow, load_base);
}

St00FlowSource parse_stage_flow_us(const std::vector<uint8_t>& d, const StageFlowAddresses& t, uint32_t load_base) {
    if (load_base != kExpectedLoadBase) {
        throw std::runtime_error("USA stage flow parser currently requires overlay load base 0x80100000");
    }
    if (t.area_count == 0 || t.area_count > kStageFlowMaxAreas) throw std::runtime_error("stage flow area count out of range");
    const size_t n = t.area_count;
    // Touch/validate the complete fixed tables before following any pointer from them.
    (void)addr_to_offset(t.object_ptr_table, load_base, d.size(), n * 4u);
    (void)addr_to_offset(t.aux_ptr_table, load_base, d.size(), n * 4u);
    // resource_ptr_table 0: the overlay has no 0x80022FD4 table (stage 0x0F).
    if (t.resource_ptr_table) (void)addr_to_offset(t.resource_ptr_table, load_base, d.size(), n * 4u);
    const size_t blob_base = addr_to_offset(t.setup_blob_table, load_base, d.size(), n * kSt00AreaSetupBlobBytes);
    (void)addr_to_offset(t.selector_table, load_base, d.size(), n * 4u);

    St00FlowSource out;
    out.overlay_load_base = load_base;
    out.area_count = t.area_count;
    for (size_t area = 0; area < n; ++area) {
        auto& a = out.areas[area];
        a.source_object_offset = pointer_to_offset(read_table_u32(d, t.object_ptr_table, area, load_base), load_base, d.size());
        a.source_aux_offset = pointer_to_offset(read_table_u32(d, t.aux_ptr_table, area, load_base), load_base, d.size());
        a.source_resource_offset = t.resource_ptr_table
            ? pointer_to_offset(read_table_u32(d, t.resource_ptr_table, area, load_base), load_base, d.size()) : 0u;
        a.objects = parse_stage_object_list(d, a.source_object_offset);
        a.aux = parse_st00_aux_list(d, a.source_aux_offset);
        std::copy_n(d.data() + blob_base + area * kSt00AreaSetupBlobBytes, kSt00AreaSetupBlobBytes, a.setup_blob.begin());
        a.setup_selector = read_table_u32(d, t.selector_table, area, load_base);
        if (a.setup_selector > (std::numeric_limits<uint32_t>::max() / kSt00AreaSetupSeedBytes)) {
            throw std::runtime_error("stage setup selector overflows");
        }
        const uint64_t seed_addr64 = uint64_t(t.seed_table) + uint64_t(a.setup_selector) * kSt00AreaSetupSeedBytes;
        if (seed_addr64 > std::numeric_limits<uint32_t>::max()) throw std::runtime_error("stage setup seed address overflows");
        const size_t seed_off = addr_to_offset(static_cast<uint32_t>(seed_addr64), load_base, d.size(), kSt00AreaSetupSeedBytes);
        std::copy_n(d.data() + seed_off, kSt00AreaSetupSeedBytes, a.setup_seed.begin());
    }
    return out;
}

std::vector<uint8_t> cook_l3st00_flow(const St00FlowSource& flow) {
    uint64_t total_objects = 0;
    uint64_t total_aux = 0;
    if (flow.area_count == 0 || flow.area_count > kStageFlowMaxAreas) throw std::runtime_error("L3SF area count out of range");
    const auto rows = [&] { return std::vector<St00FlowArea>(flow.areas.begin(), flow.areas.begin() + flow.area_count); }();
    for (const auto& a : rows) {
        total_objects += a.objects.records.size();
        total_aux += a.aux.records.size();
    }
    if (total_objects > std::numeric_limits<uint32_t>::max()) throw std::runtime_error("too many ST00 flow objects");
    if (total_aux > std::numeric_limits<uint32_t>::max()) throw std::runtime_error("too many ST00 flow aux records");

    std::vector<uint8_t> o;
    o.reserve(kL3FlowHeaderBytes + rows.size() * kL3FlowAreaBytes +
              size_t(total_objects) * kStageObjectRecordBytes +
              size_t(total_aux) * kSt00AuxRecordBytes +
              rows.size() * kSt00AreaSetupBlobBytes);
    o.insert(o.end(), {'L','3','S','F'});
    wr_u16(o, kL3St00FlowVersion);
    wr_u16(o, static_cast<uint16_t>(kL3FlowHeaderBytes));
    // bit0: five-area selector proven; bit1: 20-byte object-list dispatch proven;
    // bit2: common setup copies 40 bytes per area; bit3: source pointers were converted to offsets;
    // bit4: 24-byte per-area aux stream with signed-halfword -1 sentinel is preserved.
    wr_u32(o, 0x1Fu);
    wr_u32(o, static_cast<uint32_t>(rows.size()));
    wr_u32(o, static_cast<uint32_t>(total_objects));
    const size_t p_areas = o.size(); wr_u32(o, 0);
    const size_t p_objects = o.size(); wr_u32(o, 0);
    const size_t p_blobs = o.size(); wr_u32(o, 0);
    const size_t p_file = o.size(); wr_u32(o, 0);
    const size_t p_crc = o.size(); wr_u32(o, 0);
    if (o.size() != kL3FlowHeaderBytes) throw std::runtime_error("L3SF header size bug");

    const uint32_t off_areas = static_cast<uint32_t>(o.size());
    uint32_t object_first = 0;
    uint32_t aux_first = 0;
    for (size_t area = 0; area < rows.size(); ++area) {
        const auto& a = rows[area];
        wr_u32(o, static_cast<uint32_t>(area));
        wr_u32(o, object_first);
        wr_u32(o, static_cast<uint32_t>(a.objects.records.size()));
        wr_u32(o, a.source_object_offset);
        wr_u32(o, a.source_aux_offset);
        wr_u32(o, a.source_resource_offset);
        wr_u32(o, a.setup_selector);
        o.insert(o.end(), a.setup_seed.begin(), a.setup_seed.end());
        wr_u32(o, aux_first);
        wr_u32(o, static_cast<uint32_t>(a.aux.records.size()));
        wr_u32(o, 0u);
        if (o.size() != size_t(off_areas) + (area + 1u) * kL3FlowAreaBytes) {
            throw std::runtime_error("L3SF area record size bug");
        }
        object_first += static_cast<uint32_t>(a.objects.records.size());
        aux_first += static_cast<uint32_t>(a.aux.records.size());
    }

    const uint32_t off_objects = static_cast<uint32_t>(o.size());
    for (const auto& a : rows) {
        for (const auto& r : a.objects.records) o.insert(o.end(), r.raw.begin(), r.raw.end());
    }
    for (const auto& a : rows) {
        for (const auto& r : a.aux.records) o.insert(o.end(), r.raw.begin(), r.raw.end());
    }
    const uint32_t off_blobs = static_cast<uint32_t>(o.size());
    for (const auto& a : rows) o.insert(o.end(), a.setup_blob.begin(), a.setup_blob.end());

    patch_u32(o, p_areas, off_areas);
    patch_u32(o, p_objects, off_objects);
    patch_u32(o, p_blobs, off_blobs);
    patch_u32(o, p_file, static_cast<uint32_t>(o.size()));
    patch_u32(o, p_crc, crc32(o.data() + kL3FlowHeaderBytes, o.size() - kL3FlowHeaderBytes));
    return o;
}

L3St00FlowHeader inspect_l3st00_flow(const std::vector<uint8_t>& b, bool verify_crc) {
    if (b.size() < kL3FlowHeaderBytes || b[0] != 'L' || b[1] != '3' || b[2] != 'S' || b[3] != 'F') {
        throw std::runtime_error("not L3SF");
    }
    L3St00FlowHeader h;
    h.version = rd_u16(&b[4]); h.header_bytes = rd_u16(&b[6]); h.flags = rd_u32(&b[8]);
    h.area_count = rd_u32(&b[12]); h.object_count = rd_u32(&b[16]);
    h.off_areas = rd_u32(&b[20]); h.off_objects = rd_u32(&b[24]); h.off_setup_blobs = rd_u32(&b[28]);
    h.file_bytes = rd_u32(&b[32]); h.payload_crc32 = rd_u32(&b[36]);
    if (h.version != kL3St00FlowVersion || h.header_bytes != kL3FlowHeaderBytes) throw std::runtime_error("unsupported L3SF");
    if (h.area_count == 0 || h.area_count > kStageFlowMaxAreas) throw std::runtime_error("L3SF area count mismatch");
    if (h.file_bytes != b.size()) throw std::runtime_error("L3SF file size mismatch");
    if (h.off_areas < kL3FlowHeaderBytes ||
        uint64_t(h.off_areas) + uint64_t(h.area_count) * kL3FlowAreaBytes > b.size()) {
        throw std::runtime_error("L3SF area table range invalid");
    }
    if (h.off_objects < h.off_areas ||
        uint64_t(h.off_objects) + uint64_t(h.object_count) * kStageObjectRecordBytes > b.size()) {
        throw std::runtime_error("L3SF object table range invalid");
    }
    uint64_t aux_total = 0;
    uint64_t expected_aux_first = 0;
    for (uint32_t area = 0; area < h.area_count; ++area) {
        const size_t aoff = size_t(h.off_areas) + size_t(area) * kL3FlowAreaBytes;
        const uint32_t aux_first = rd_u32(&b[aoff + 36]);
        const uint32_t aux_count = rd_u32(&b[aoff + 40]);
        if (aux_first != expected_aux_first) throw std::runtime_error("L3SF aux area ranges are not contiguous");
        expected_aux_first += aux_count;
        aux_total += aux_count;
        if (aux_total > std::numeric_limits<uint32_t>::max()) throw std::runtime_error("L3SF aux count overflows u32");
    }
    h.aux_count = static_cast<uint32_t>(aux_total);
    const uint64_t aux_begin = uint64_t(h.off_objects) + uint64_t(h.object_count) * kStageObjectRecordBytes;
    const uint64_t aux_end = aux_begin + aux_total * kSt00AuxRecordBytes;
    if (aux_end != h.off_setup_blobs) throw std::runtime_error("L3SF aux table range invalid");
    if (uint64_t(h.off_setup_blobs) + uint64_t(h.area_count) * kSt00AreaSetupBlobBytes > b.size()) {
        throw std::runtime_error("L3SF setup blob range invalid");
    }
    if (verify_crc && crc32(b.data() + kL3FlowHeaderBytes, b.size() - kL3FlowHeaderBytes) != h.payload_crc32) {
        throw std::runtime_error("L3SF CRC mismatch");
    }
    return h;
}


St00FlowSource load_l3st00_flow(const std::vector<uint8_t>& b, bool verify_crc) {
    const auto h = inspect_l3st00_flow(b, verify_crc);
    St00FlowSource out;
    // L3SF v1 is the pointer-free representation of the fixed USA ST00 overlay.
    // Source addresses in each area row are offsets relative to this proven load base.
    out.overlay_load_base = kExpectedLoadBase;
    out.area_count = h.area_count;

    const uint64_t aux_begin64 = uint64_t(h.off_objects) +
                                 uint64_t(h.object_count) * kStageObjectRecordBytes;
    if (aux_begin64 > b.size()) throw std::runtime_error("L3SF aux table begins outside file");
    const size_t aux_begin = static_cast<size_t>(aux_begin64);

    uint32_t expected_object_first = 0;
    uint32_t expected_aux_first = 0;
    for (uint32_t area = 0; area < h.area_count; ++area) {
        const size_t aoff = size_t(h.off_areas) + size_t(area) * kL3FlowAreaBytes;
        if (rd_u32(&b[aoff + 0]) != area) throw std::runtime_error("L3SF area id/order mismatch");
        const uint32_t object_first = rd_u32(&b[aoff + 4]);
        const uint32_t object_count = rd_u32(&b[aoff + 8]);
        const uint32_t source_object_offset = rd_u32(&b[aoff + 12]);
        const uint32_t source_aux_offset = rd_u32(&b[aoff + 16]);
        const uint32_t source_resource_offset = rd_u32(&b[aoff + 20]);
        const uint32_t setup_selector = rd_u32(&b[aoff + 24]);
        const uint32_t aux_first = rd_u32(&b[aoff + 36]);
        const uint32_t aux_count = rd_u32(&b[aoff + 40]);
        if (rd_u32(&b[aoff + 44]) != 0u) throw std::runtime_error("L3SF area reserved field is nonzero");
        if (object_first != expected_object_first) throw std::runtime_error("L3SF object area ranges are not contiguous");
        if (aux_first != expected_aux_first) throw std::runtime_error("L3SF aux area ranges are not contiguous");
        if (uint64_t(object_first) + object_count > h.object_count) throw std::runtime_error("L3SF area object range invalid");
        if (uint64_t(aux_first) + aux_count > h.aux_count) throw std::runtime_error("L3SF area aux range invalid");

        auto& a = out.areas[area];
        a.source_object_offset = source_object_offset;
        a.source_aux_offset = source_aux_offset;
        a.source_resource_offset = source_resource_offset;
        a.setup_selector = setup_selector;
        std::copy_n(&b[aoff + 28], kSt00AreaSetupSeedBytes, a.setup_seed.begin());

        a.objects.records.reserve(object_count);
        for (uint32_t i = 0; i < object_count; ++i) {
            const size_t p = size_t(h.off_objects) + size_t(object_first + i) * kStageObjectRecordBytes;
            StageObjectRecord r;
            std::copy_n(&b[p], kStageObjectRecordBytes, r.raw.begin());
            r.id = b[p + 0];
            r.object_class = b[p + 1];
            for (size_t w = 0; w < r.words_02_to_0a.size(); ++w) {
                r.words_02_to_0a[w] = rd_u16(&b[p + 2 + w * 2]);
            }
            r.x = static_cast<int16_t>(rd_u16(&b[p + 0x0C]));
            r.y = static_cast<int16_t>(rd_u16(&b[p + 0x0E]));
            r.z = static_cast<int16_t>(rd_u16(&b[p + 0x10]));
            r.tail_12 = rd_u16(&b[p + 0x12]);
            a.objects.records.push_back(r);
        }
        // Cooked L3SF omits the source 0xFF terminator; report exactly the retained rows.
        a.objects.bytes_consumed = size_t(object_count) * kStageObjectRecordBytes;

        a.aux.records.reserve(aux_count);
        for (uint32_t i = 0; i < aux_count; ++i) {
            const size_t p = aux_begin + size_t(aux_first + i) * kSt00AuxRecordBytes;
            St00AuxRecord r;
            std::copy_n(&b[p], kSt00AuxRecordBytes, r.raw.begin());
            for (size_t w = 0; w < r.halfwords.size(); ++w) {
                r.halfwords[w] = static_cast<int16_t>(rd_u16(&b[p + w * 2]));
            }
            a.aux.records.push_back(r);
        }
        // Cooked L3SF likewise omits the source sentinel slot.
        a.aux.bytes_consumed = size_t(aux_count) * kSt00AuxRecordBytes;

        const size_t boff = size_t(h.off_setup_blobs) + size_t(area) * kSt00AreaSetupBlobBytes;
        std::copy_n(&b[boff], kSt00AreaSetupBlobBytes, a.setup_blob.begin());

        expected_object_first += object_count;
        expected_aux_first += aux_count;
    }
    if (expected_object_first != h.object_count || expected_aux_first != h.aux_count) {
        throw std::runtime_error("L3SF area coverage does not match header totals");
    }
    return out;
}

} // namespace l3
