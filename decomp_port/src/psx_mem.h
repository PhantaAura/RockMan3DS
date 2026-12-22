#ifndef PSX_MEM_H
#define PSX_MEM_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

extern uint8_t g_psx_ram[2 * 1024 * 1024];
extern uint8_t g_psx_scratchpad[1024];
extern uint8_t g_psx_kernel_tot[0x400];

typedef struct {
    uint32_t psx_addr;
    void *arm_ptr;
} PsxRelocEntry;

extern const PsxRelocEntry g_rock_neo_func_map[];
extern const size_t g_rock_neo_func_map_count;
extern const PsxRelocEntry g_rock_neo_cvar_map[];
extern const size_t g_rock_neo_cvar_map_count;

typedef struct {
    uint32_t func_relocs;
    uint32_t cvar_relocs;
    uint32_t ram_relocs;
    uint32_t skipped_text;
    uint32_t bytes_loaded;
} PsxRelocStats;

/* Load ROCK_NEO.EXE from disk into g_psx_ram + 0x10000 and relocate embedded MIPS pointers. */
bool psx_mem_load_rock_neo(const char *exe_path, PsxRelocStats *stats_out);

/* Lookup helpers */
void *psx_lookup_func(uint32_t psx_addr);
void *psx_lookup_cvar(uint32_t psx_addr);
void *psx_translate_ptr(uint32_t psx_addr);

/* Logging helper (writes to boot.log + bottom screen) */
void psx_logf(const char *fmt, ...);

#endif /* PSX_MEM_H */
