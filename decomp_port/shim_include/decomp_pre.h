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

#endif /* DECOMP_PRE_H */
