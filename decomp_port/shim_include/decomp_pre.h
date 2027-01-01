#ifndef DECOMP_PRE_H
#define DECOMP_PRE_H

#include <stdint.h>
#include "map_visibility.h"
#include <stddef.h>

/* Disable MIPS-only splat assembly inclusion macros */
#ifndef M2CTX
#define M2CTX 1
#endif
#define INCLUDE_ASM(FOLDER, NAME)
#define INCLUDE_RODATA(FOLDER, NAME)

/* PS1 2 MB main RAM, 1 KB scratchpad, and kernel ToT table */
extern uint8_t g_psx_ram[2 * 1024 * 1024];
extern uint8_t g_psx_scratchpad[1024];
extern uint8_t g_psx_kernel_tot[0x400];

void psx_debug_break(void);
void *psx_translate_ptr(uint32_t psx_addr);
void psx_comb_data_begin(uint32_t psx_dest, uint32_t size);
void psx_comb_data_finish(void);
extern uint8_t psx_bank_header[0x1A20];
void psx_bank_begin(uint32_t slot, uint32_t length, uint32_t size, int count, uint32_t addr);
short psx_bank_open(short slot, uint32_t addr);
short psx_bank_transfer(uint8_t *src, uint32_t length, short id);

/* HD2 entries may be empty. Check relocated model and LOD spans before
 * accessing either the immediate or queued tile path. */
static __inline__ int psx_stage_span(const void *ptr, uintptr_t size) {
    uintptr_t offset = (uintptr_t)ptr - (uintptr_t)g_psx_ram;
    return !(offset & 3u) && offset >= 0x194000u &&
           offset < sizeof(g_psx_ram) && size <= sizeof(g_psx_ram) - offset;
}

/* Untag a 24-bit PS1 pointer (high byte holds flags in map/HED/IDX/STG structs).
 * Works cleanly whether the word was already relocated into g_psx_ram or still holds
 * an un-relocated 24-bit PS1 RAM offset (0x00010000..0x001FFFFF). */
static __inline__ uintptr_t psx_untag24(uint32_t w) {
    uint32_t a = w & 0x00FFFFFFu;
    uintptr_t base = (uintptr_t)g_psx_ram;
    if (a >= base && a < base + 0x200000u) return a;
    if (a >= 0x00010000u && a < 0x00200000u) return base + a;
    return a;
}

/* Exact PS1 8x8 symmetric Hit_check_all() kind collision matrix (D_80097D00..D_80097D07).
 * On MIPS these 4 uint8 + 1 sint32 lived contiguously in .sdata; on ARM32 GCC reorders/pads them! */
static __inline__ uint8_t psx_hit_kind_mask(unsigned idx) {
    static const uint8_t kHitKindTbl[8] = {
        0x5Fu, 0xAFu, 0x49u, 0x89u, 0xFBu, 0xC1u, 0xC9u, 0xFFu
    };
    return kHitKindTbl[idx & 7u];
}

/* Native 400x240 widescreen + Fast Text QoL + KH-style free-orbit/touch camera */
extern int g_3ds_widescreen;
extern int g_3ds_fast_text;
int32_t psx_camera_orbit_yaw(int32_t cur_ang, int32_t target_ang, int32_t step);
static __inline__ int psx_in_wide_x(uint16_t ux) {
    if (g_3ds_widescreen) {
        int sx = (int16_t)ux;
        return (sx >= -48 && sx < 368);
    }
    return ux < 0x140u;
}

#endif /* DECOMP_PRE_H */
