#include "psx_mem.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* 2 MB PS1 main RAM (0x80000000 .. 0x801FFFFF) */
__attribute__((aligned(64))) uint8_t g_psx_ram[2 * 1024 * 1024];
/* 1 KB PS1 scratchpad (0x1F800000 .. 0x1F8003FF) */
__attribute__((aligned(64))) uint8_t g_psx_scratchpad[1024];
/* PS1 kernel ToT / TCB table mirror (0x00000000 .. 0x000003FF) */
__attribute__((aligned(16))) uint8_t g_psx_kernel_tot[0x400];

static void *bsearch_reloc(const PsxRelocEntry *tbl, size_t count, uint32_t addr) {
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + ((hi - lo) >> 1);
        uint32_t a = tbl[mid].psx_addr;
        if (a == addr) return tbl[mid].arm_ptr;
        if (a < addr) lo = mid + 1;
        else hi = mid;
    }
    return NULL;
}

void *psx_lookup_func(uint32_t psx_addr) {
    return bsearch_reloc(g_rock_neo_func_map, g_rock_neo_func_map_count, psx_addr);
}

void *psx_lookup_cvar(uint32_t psx_addr) {
    return bsearch_reloc(g_rock_neo_cvar_map, g_rock_neo_cvar_map_count, psx_addr);
}

void *psx_translate_ptr(uint32_t psx_addr) {
    if (psx_addr >= 0x80000000u && psx_addr < 0x80200000u) {
        void *p = psx_lookup_func(psx_addr);
        if (p) return p;
        p = psx_lookup_cvar(psx_addr);
        if (p) return p;
        return g_psx_ram + (psx_addr & 0x001FFFFFu);
    }
    if (psx_addr >= 0x1F800000u && psx_addr < 0x1F800400u) {
        return g_psx_scratchpad + (psx_addr & 0x000003FFu);
    }
    return (void *)(uintptr_t)psx_addr;
}

static void unported_overlay_stub(void) {
    static int logged = 0;
    if (logged < 8) {
        logged++;
        psx_logf("STUB: unported overlay func pointer called");
    }
}

static bool is_overlay_func_table_vram(uint32_t v) {
    /* D_80088FA8[31] (stage updates), Scene_func_tbl[100] (0x80089024..0x800891B4),
     * D_80089714[31] (stage slot-table installers), D_80089790[31] (stage room setup) */
    if (v >= 0x80088FA8u && v < 0x800891B4u) return true;
    if (v >= 0x80089714u && v < 0x8008980Cu) return true;
    return false;
}

static void relocate_range(uint32_t vram_start, uint32_t vram_end, PsxRelocStats *st) {
    for (uint32_t v = vram_start; v + 4 <= vram_end; v += 4) {
        uint8_t *slot = g_psx_ram + (v & 0x001FFFFFu);
        uint32_t w;
        memcpy(&w, slot, 4);
        if (w < 0x80010000u || w >= 0x80200000u) continue;

        /* 1. Exact compiled ROCK_NEO function pointer? */
        void *fp = psx_lookup_func(w);
        if (fp) {
            uint32_t nw = (uint32_t)(uintptr_t)fp;
            memcpy(slot, &nw, 4);
            if (st) st->func_relocs++;
            continue;
        }

        /* 2. Exact C-defined .sdata/.sbss variable? */
        void *cp = psx_lookup_cvar(w);
        if (cp) {
            uint32_t nw = (uint32_t)(uintptr_t)cp;
            memcpy(slot, &nw, 4);
            if (st) st->cvar_relocs++;
            continue;
        }

        /* 3. Overlay function pointer inside stage/scene dispatch tables?
         * Never point these at MIPS RAM bytes — route to stub until overlay activates. */
        if (is_overlay_func_table_vram(v) && w >= 0x80100000u && w < 0x80140000u) {
            uint32_t nw = (uint32_t)(uintptr_t)&unported_overlay_stub;
            memcpy(slot, &nw, 4);
            if (st) st->skipped_text++;
            continue;
        }

        /* 4. Valid PS1 data/rodata/RAM address (excluding .text 0x800114B8..0x800806C4)? */
        if ((w >= 0x80010000u && w < 0x800114B8u) ||
            (w >= 0x800806C4u && w < 0x80200000u)) {
            uint32_t nw = (uint32_t)(uintptr_t)(g_psx_ram + (w & 0x001FFFFFu));
            memcpy(slot, &nw, 4);
            if (st) st->ram_relocs++;
        } else {
            /* Jump-table entry or PsyQ internal .text ptr: leave untouched */
            if (st) st->skipped_text++;
        }
    }
}

bool psx_mem_load_rock_neo(const char *exe_path, PsxRelocStats *stats_out) {
    PsxRelocStats st;
    memset(&st, 0, sizeof(st));
    memset(g_psx_ram, 0, sizeof(g_psx_ram));
    memset(g_psx_scratchpad, 0, sizeof(g_psx_scratchpad));
    memset(g_psx_kernel_tot, 0, sizeof(g_psx_kernel_tot));

    FILE *f = fopen(exe_path, "rb");
    if (!f) {
        psx_logf("ERR: cannot open %s", exe_path);
        return false;
    }

    uint8_t hdr[0x800];
    if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr) || memcmp(hdr, "PS-X EXE", 8) != 0) {
        psx_logf("ERR: bad PS-X EXE header in %s", exe_path);
        fclose(f);
        return false;
    }

    uint32_t t_addr = 0, t_size = 0;
    memcpy(&t_addr, hdr + 0x18, 4);
    memcpy(&t_size, hdr + 0x1C, 4);
    if (t_addr < 0x80010000u || (t_addr - 0x80000000u) + t_size > sizeof(g_psx_ram)) {
        psx_logf("ERR: invalid EXE load range 0x%08X size 0x%X", t_addr, t_size);
        fclose(f);
        return false;
    }

    size_t got = fread(g_psx_ram + (t_addr & 0x001FFFFFu), 1, t_size, f);
    fclose(f);
    st.bytes_loaded = (uint32_t)got;
    if (got != t_size) {
        psx_logf("WARN: short read %u / %u", (unsigned)got, (unsigned)t_size);
    }

    /* Relocate Capcom .rodata (0x80010000..0x800114B8), Capcom .data (0x800806C4..0x80091EE0),
     * and non-C .sdata (0x80097864..0x80098158). */
    relocate_range(0x80010000u, 0x800114B8u, &st);
    relocate_range(0x800806C4u, 0x80091EE0u, &st);
    relocate_range(0x80097864u, 0x80098158u, &st);

    psx_logf("Loaded ROCK_NEO.EXE (%u B): reloc func=%u cvar=%u ram=%u skip_text=%u",
             (unsigned)st.bytes_loaded, (unsigned)st.func_relocs,
             (unsigned)st.cvar_relocs, (unsigned)st.ram_relocs, (unsigned)st.skipped_text);

    if (stats_out) *stats_out = st;
    return true;
}

void psx_debug_break(void) {
    psx_logf("DEBUG_BREAK() hit!");
}
