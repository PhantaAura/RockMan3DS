#ifndef DECOMP_PRE_H
#define DECOMP_PRE_H

#include <stdint.h>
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

/* Native 400x240 widescreen + Fast Text QoL toggles */
extern int g_3ds_widescreen;
extern int g_3ds_fast_text;
static __inline__ int psx_in_wide_x(uint16_t ux) {
    if (g_3ds_widescreen) {
        int sx = (int16_t)ux;
        return (sx >= -48 && sx < 368);
    }
    return ux < 0x140u;
}

#endif /* DECOMP_PRE_H */
