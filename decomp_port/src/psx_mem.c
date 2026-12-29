#include <3ds.h>
#include "psx_mem.h"
#include "game.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* 2 MB PS1 main RAM (0x80000000 .. 0x801FFFFF) */
__attribute__((aligned(64))) uint8_t g_psx_ram[2 * 1024 * 1024];
/* 1 KB PS1 scratchpad (0x1F800000 .. 0x1F8003FF) */
__attribute__((aligned(64))) uint8_t g_psx_scratchpad[1024];
/* PS1 kernel ToT / TCB table mirror (0x00000000 .. 0x000003FF) */
__attribute__((aligned(16))) uint8_t g_psx_kernel_tot[0x400];

static uint8_t subtitle_ring[247];
void psx_language_ring(int file){
    if((unsigned)file<247 && subtitle_ring[file]){
        uint32_t flag=1;
        memcpy(g_psx_ram+0x987B0,&flag,sizeof(flag));
    }
}

/* Saved original PS1 overlay function pointers from ROCK_NEO.EXE .data */
static uint32_t g_orig_88fa8[31];     /* 0x80088FA8: per-stage room update */
static uint32_t g_orig_scene_tbl[100];/* 0x80089024: Scene_func_tbl[100] */
static uint32_t g_orig_89714[31];     /* 0x80089714: per-stage slot-table installer */
static uint32_t g_orig_89790[31];     /* 0x80089790: per-stage room setup */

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

extern void psx_runtime_error(const char *) __attribute__((noreturn));

static void overlay_error(void) {
    psx_logf("ERR: overlay dispatch stage=%u area=%u r0=%u r1=%u caller=%p",
             Game_work.stage_no, Game_work.area_no, Game_work.routine_0,
             Game_work.routine_1, __builtin_return_address(0));
    psx_runtime_error("Missing stage function. Please retain boot.log and check stage files and mods.");
}

static const PsxOverlayDesc *find_overlay_for_stage(int stage_no) {
    for (size_t i = 0; i < g_psx_overlay_count; i++) {
        if (g_psx_overlays[i].stage_no == stage_no) {
            return &g_psx_overlays[i];
        }
    }
    return NULL;
}

typedef void (*PsxShlEntryFn)(void *wp);
static PsxShlEntryFn g_active_shl_entry = NULL;

static void psx_shl_overlay_trampoline(void *wp) {
    if (g_active_shl_entry) {
        g_active_shl_entry(wp);
    } else overlay_error();
}

static void relocate_overlay_data(const PsxOverlayDesc *ovl, uint32_t text_start, uint32_t text_end,
                                  uint32_t *out_fn, uint32_t *out_cvar, uint32_t *out_ram) {
    uint32_t fn_relocs = 0, ram_relocs = 0, cvar_relocs = 0;
    for (uint32_t v = ovl->data_vram_start; v + 4 <= ovl->data_vram_end; v += 4) {
        /* The 110 packed stcom02 steps precede the real pointer table.
         * A loop like 30 17 08 80 looks like RAM address 0x80081730.
         * Relocating it destroys the loop and reads unrelated palettes. */
        if (ovl->palette_table && v >= ovl->palette_table - 0x1B8u &&
            v < ovl->palette_table) continue;
        uint8_t *slot = g_psx_ram + (v & 0x001FFFFFu);
        uint32_t w;
        memcpy(&w, slot, 4);
        if (w < 0x80010000u || w >= 0x80200000u) continue;

        /* ST04/ST04B room list 56, first SCENE_OBJ_ENT.field_08 is
         * packed actor parameters (DA 01 0A 80), not a RAM pointer. */
        if (ovl->stage_no == 4 && v == 0x8010B6C4u && w == 0x800A01DAu) continue;

        /* Overlay's own function pointer? */
        void *fp = bsearch_reloc(ovl->func_map, ovl->func_map_count, w);
        if (fp) {
            uint32_t nw = (uint32_t)(uintptr_t)fp;
            memcpy(slot, &nw, 4);
            fn_relocs++;
            continue;
        }
        /* ROCK_NEO function pointer? */
        fp = psx_lookup_func(w);
        if (fp) {
            uint32_t nw = (uint32_t)(uintptr_t)fp;
            memcpy(slot, &nw, 4);
            fn_relocs++;
            continue;
        }
        /* ROCK_NEO C-defined variable? */
        void *cp = psx_lookup_cvar(w);
        if (cp) {
            uint32_t nw = (uint32_t)(uintptr_t)cp;
            memcpy(slot, &nw, 4);
            cvar_relocs++;
            continue;
        }
        /* Valid PS1 RAM data pointer (excluding ROCK_NEO .text and this overlay's .text)? */
        if ((w >= 0x80010000u && w < 0x800114B8u) ||
            (w >= 0x800806C4u && w < 0x80200000u && !(w >= text_start && w < text_end))) {
            uint32_t nw = (uint32_t)(uintptr_t)(g_psx_ram + (w & 0x001FFFFFu));
            memcpy(slot, &nw, 4);
            ram_relocs++;
        }
    }
    if (out_fn) *out_fn = fn_relocs;
    if (out_cvar) *out_cvar = cvar_relocs;
    if (out_ram) *out_ram = ram_relocs;
}

static void psx_activate_r3_sup(void) {
    const PsxOverlayDesc *ovl = find_overlay_for_stage(100);
    if (!ovl) overlay_error();
    uint32_t fn = 0, cvar = 0, ram = 0;
    relocate_overlay_data(ovl, 0x801D8000u, ovl->data_vram_start, &fn, &cvar, &ram);
    psx_logf("OVL activate %s (0x801D8000): fn=%u cvar=%u ram=%u",
             ovl->name, (unsigned)fn, (unsigned)cvar, (unsigned)ram);
}

static void psx_activate_r3_shl(uint32_t id_word) {
    if (id_word < 5 || id_word > 16) overlay_error();
    int key = 100 + (int)id_word;
    const PsxOverlayDesc *ovl = find_overlay_for_stage(key);
    if (!ovl) {
        psx_logf("OVL WARN: unknown special weapon header id=0x%X", (unsigned)id_word);
        overlay_error();
    }
    uint32_t fn = 0, cvar = 0, ram = 0;
    relocate_overlay_data(ovl, 0x800D8800u, ovl->data_vram_start, &fn, &cvar, &ram);
    g_active_shl_entry = (PsxShlEntryFn)bsearch_reloc(ovl->func_map, ovl->func_map_count, 0x800D8804u);
    if (!g_active_shl_entry) overlay_error();
    psx_logf("OVL activate %s (id=0x%X): fn=%u cvar=%u ram=%u entry=%p",
             ovl->name, (unsigned)id_word, (unsigned)fn, (unsigned)cvar, (unsigned)ram,
             (void *)(uintptr_t)g_active_shl_entry);
}

/* Direct C entrypoints called by ROCK_NEO.EXE game.c into r3_sup (SUPPORT.BIN / SUPPORT2.BIN) */
void func_801D8130(void) {
    const PsxOverlayDesc *ovl = find_overlay_for_stage(100);
    if (!ovl) overlay_error();
    typedef void (*SupInitFn)(void);
    SupInitFn fn = (SupInitFn)bsearch_reloc(ovl->func_map, ovl->func_map_count, 0x801D8130u);
    if (!fn) overlay_error();
    fn();
}

int func_801D816C(void) {
    const PsxOverlayDesc *ovl = find_overlay_for_stage(100);
    if (!ovl) overlay_error();
    typedef int16_t (*SupUpdFn)(void);
    SupUpdFn fn = (SupUpdFn)bsearch_reloc(ovl->func_map, ovl->func_map_count, 0x801D816Cu);
    if (!fn) overlay_error();
    return fn();
}

/* Direct C entrypoint called by ROCK_NEO.EXE code_800680BC.c into r3_st18 (Stage 0x18) */
void func_80101D94(void) {
    const PsxOverlayDesc *ovl = find_overlay_for_stage(0x18);
    if (!ovl) overlay_error();
    typedef void (*St18Fn)(void);
    St18Fn fn = (St18Fn)bsearch_reloc(ovl->func_map, ovl->func_map_count, 0x80101D94u);
    if (!fn) overlay_error();
    fn();
}

/* Trampoline installed in D_80089714[0..30].
 * Called by scene.c:func_8001F23C right after STxx.BIN finishes loading into 0x80100000! */
static void psx_overlay_bootstrap_trampoline(void) {
    int stage_no = (int)Game_work.stage_no;
    const PsxOverlayDesc *ovl = find_overlay_for_stage(stage_no);
    if (!ovl) {
        overlay_error();
    }

    uint32_t fn_relocs = 0, ram_relocs = 0, cvar_relocs = 0;
    /* 1. Relocate the overlay's own .data section in g_psx_ram */
    relocate_overlay_data(ovl, 0x80100000u, ovl->data_vram_start, &fn_relocs, &cvar_relocs, &ram_relocs);

    /* 2. Patch ROCK_NEO's dispatch tables for this stage */
    if (stage_no >= 0 && stage_no < 31) {
        void *f_upd = bsearch_reloc(ovl->func_map, ovl->func_map_count, g_orig_88fa8[stage_no]);
        if (!f_upd) psx_logf("WARN: missing stage %d update func 0x%08X", stage_no, (unsigned)g_orig_88fa8[stage_no]);
        uint32_t w_upd = (uint32_t)(uintptr_t)(f_upd ? f_upd : (void *)&overlay_error);
        memcpy(g_psx_ram + (0x088FA8u + (uint32_t)stage_no * 4u), &w_upd, 4);

        void *f_init = bsearch_reloc(ovl->func_map, ovl->func_map_count, g_orig_89790[stage_no]);
        if (!f_init) psx_logf("WARN: missing stage %d init func 0x%08X", stage_no, (unsigned)g_orig_89790[stage_no]);
        if (!f_upd || !f_init) overlay_error();
        uint32_t w_init = (uint32_t)(uintptr_t)(f_init ? f_init : (void *)&overlay_error);
        memcpy(g_psx_ram + (0x089790u + (uint32_t)stage_no * 4u), &w_init, 4);
    }

    uint32_t scene_patched = 0;
    for (uint32_t i = 0; i < 100; i++) {
        uint32_t orig = g_orig_scene_tbl[i];
        if (orig >= 0x80100000u && orig < 0x80140000u) {
            void *fs = bsearch_reloc(ovl->func_map, ovl->func_map_count, orig);
            uint32_t nw = (uint32_t)(uintptr_t)(fs ? fs : (void *)&overlay_error);
            memcpy(g_psx_ram + (0x089024u + i * 4u), &nw, 4);
            if (fs) scene_patched++;
        }
    }

    psx_logf("OVL activate %s (stage=%d area=%u): fn=%u cvar=%u ram=%u scenes=%u linearFree=%u KB",
             ovl->name, stage_no, (unsigned)Game_work.area_no, (unsigned)fn_relocs, (unsigned)cvar_relocs,
             (unsigned)ram_relocs, (unsigned)scene_patched, (unsigned)(linearSpaceFree() / 1024u));

    /* 3. Call the overlay's real slot-table installer (D_80089714[stage_no]) */
    if (stage_no >= 0 && stage_no < 31) {
        typedef void (*OvlFn)(void);
        OvlFn real_inst = (OvlFn)bsearch_reloc(ovl->func_map, ovl->func_map_count, g_orig_89714[stage_no]);
        if (!real_inst) overlay_error();
        if (real_inst) {
            real_inst();
        }
    }
    psx_logf("OVL activate %s DONE", ovl->name);
}

/* --- CD_COMB_DATA runtime relocation for model/map/key chunks --- */
static uint32_t g_comb_dest = 0;
static uint32_t g_comb_size = 0;

void psx_comb_data_begin(uint32_t psx_dest, uint32_t size) {
    if (psx_dest < 0x80010000u || psx_dest >= 0x80200000u || size > 0x80200000u - psx_dest) {
        psx_logf("ERR: CD data destination=%08lX size=%lu", (unsigned long)psx_dest, (unsigned long)size);
        psx_runtime_error("Stage data exceeds PS1 memory. Check the disc extraction and any mods.");
    }
    g_comb_dest = psx_dest;
    g_comb_size = size;
}

void psx_comb_data_finish(void) {
    uint32_t dest = g_comb_dest;
    uint32_t sz = g_comb_size;
    g_comb_dest = 0;
    g_comb_size = 0;

    if (dest < 0x80010000u || dest >= 0x80200000u || sz < 4) return;
    /* Activate support / special-weapon overlays when CD_COMB_DATA finishes loading them */
    if (dest == 0x801D8000u) {
        psx_activate_r3_sup();
        return;
    }
    if (dest == 0x800D8800u) {
        uint32_t id_word = 0;
        memcpy(&id_word, g_psx_ram + 0x0D8800u, 4);
        psx_activate_r3_shl(id_word);
        return;
    }
    if(dest==0x80100000u){
        extern void psx_ui_index_finds(int,const uint8_t *,uint32_t);
        psx_ui_index_finds(Game_work.stage_no,g_psx_ram+0x100000u,sz);
        return;
    }
    /* Skip message text files (.MSG) */
    if (dest == 0x80153000u || dest == 0x801E4000u) {
        return;
    }

    uint32_t end = dest + (sz & ~3u);
    if (end > 0x80200000u) end = 0x80200000u;
    uint32_t relocs = 0;

    if (dest == 0x80164000u) {
        /* .MDT (Stage_map_tbl): uint32 count, then count x STAGE_MAP (8 B each, sint16* cells at +4).
         * Everything after 4 + count*8 is raw 16-bit map tile IDs -- never relocate tile data! */
        uint32_t count = 0;
        memcpy(&count, g_psx_ram + 0x164000u, 4);
        if (count <= 64u && (4u + count * 8u) <= sz) {
            for (uint32_t i = 0; i < count; i++) {
                uint8_t *slot = g_psx_ram + (0x164000u + 8u + i * 8u);
                uint32_t w;
                memcpy(&w, slot, 4);
                if (w >= dest && w < dest + sz) {
                    uint32_t nw = (uint32_t)(uintptr_t)(g_psx_ram + (w & 0x001FFFFFu));
                    memcpy(slot, &nw, 4);
                    relocs++;
                }
            }
        }
    } else if (dest == 0x8015C000u) {
        /* .IDX (Stage_idx_tbl): 12-byte IDX_ENT entries with 4-byte aligned STG_MODEL* at +8 */
        for (uint32_t off = 8u; off + 4u <= (end - dest); off += 12u) {
            uint8_t *slot = g_psx_ram + (0x15C000u + off);
            uint32_t w;
            memcpy(&w, slot, 4);
            if ((w & 3u) == 0u && w >= 0x80194000u && w < 0x80200000u) {
                uint32_t nw = (uint32_t)(uintptr_t)(g_psx_ram + (w & 0x001FFFFFu));
                memcpy(slot, &nw, 4);
                relocs++;
            }
        }
    } else if (dest == 0x8013A000u || dest == 0x80139F00u) {
        /* .HED / .HD2: 8-byte entries (id at +0, STG_MODEL* at +4). Never touch +0 IDs. */
        for (uint32_t off = 4u; off + 4u <= (end - dest); off += 8u) {
            uint8_t *slot = g_psx_ram + ((dest & 0x001FFFFFu) + off);
            uint32_t w;
            memcpy(&w, slot, 4);
            if ((w & 3u) == 0u && w >= 0x80194000u && w < 0x80200000u) {
                uint32_t nw = (uint32_t)(uintptr_t)(g_psx_ram + (w & 0x001FFFFFu));
                memcpy(slot, &nw, 4);
                relocs++;
            }
        }
    } else if (dest == 0x80194000u || dest == 0x801F6000u) {
        /* Exact structural .STG parser (STG_MODEL[N] -> STG_AREA lists + lod[0..5], verified 39721/39721):
         * Relocates ONLY STG_MODEL.{areas, areas_0, lod[0..5]} and STG_AREA.hits; never touches geometry/normals. */
        uint32_t min_tgt = end;
        uint32_t base_off = dest & 0x001FFFFFu;
        static uint8_t area_seen[32768];
        uint32_t area_words = (sz + 3u) >> 2;
        if (area_words > sizeof(area_seen) * 8u) area_words = sizeof(area_seen) * 8u;
        memset(area_seen, 0, (area_words + 7u) >> 3);

        static const uint32_t kStgFields[8] = { 0x04u, 0x08u, 0x18u, 0x1Cu, 0x20u, 0x24u, 0x28u, 0x2Cu };
        for (uint32_t off = 0; off + 0x30u <= sz && (dest + off) < min_tgt; off += 0x30u) {
            for (int f = 0; f < 8; f++) {
                uint32_t foff = off + kStgFields[f];
                uint8_t *slot = g_psx_ram + base_off + foff;
                uint32_t w;
                memcpy(&w, slot, 4);
                if ((w & 3u) == 0u && w >= dest && w < dest + sz) {
                    if (w < min_tgt) min_tgt = w;
                    uint32_t nw = (uint32_t)(uintptr_t)(g_psx_ram + (w & 0x001FFFFFu));
                    memcpy(slot, &nw, 4);
                    relocs++;
                    /* Walk STG_AREA list for areas (+0x04) and areas_0 (+0x08) */
                    if (f < 2) {
                        uint32_t aoff = w - dest;
                        while (aoff + 16u <= sz) {
                            uint32_t wi = aoff >> 2;
                            if (wi < area_words) {
                                if (area_seen[wi >> 3] & (1u << (wi & 7u))) break;
                                area_seen[wi >> 3] |= (uint8_t)(1u << (wi & 7u));
                            }
                            uint8_t *hslot = g_psx_ram + base_off + aoff + 8u;
                            uint32_t hw;
                            memcpy(&hw, hslot, 4);
                            if (hw == 0u) break;
                            if ((hw & 3u) == 0u && hw >= dest && hw < dest + sz) {
                                uint32_t nhw = (uint32_t)(uintptr_t)(g_psx_ram + (hw & 0x001FFFFFu));
                                memcpy(hslot, &nhw, 4);
                                relocs++;
                            }
                            aoff += 16u;
                        }
                    }
                }
            }
        }
    } else if (dest == 0x8016C000u || dest == 0x80190000u || dest == 0x801F2000u) {
        /* Geometry-masked .EBD relocator: first mark all raw MESH.{tri, quad, vtx} byte ranges so
         * packed UV/face/vertex words (like 0x8017A004 in ST06/ST08/ST0F) are NEVER falsely relocated! */
        uint32_t base_off = dest & 0x001FFFFFu;
        static uint8_t skip_geom[(0x80200000u-0x8016C000u)/32]; /* one bit per possible word */
        uint32_t total_words = (sz + 3u) >> 2;
        if (total_words > sizeof(skip_geom) * 8u) total_words = sizeof(skip_geom) * 8u;
        memset(skip_geom, 0, (total_words + 7u) >> 3);

        uint32_t cnt = 0;
        memcpy(&cnt, g_psx_ram + base_off, 4);
        if (cnt > 0u && cnt <= 256u && (4u + cnt * 16u) <= sz) {
            for (uint32_t i = 0; i < cnt; i++) {
                uint32_t p4 = 0;
                memcpy(&p4, g_psx_ram + base_off + 4u + i * 16u + 4u, 4);
                if ((p4 & 3u) != 0u || p4 < dest || p4 >= dest + sz) continue;
                uint32_t p4o = p4 - dest;
                for (uint32_t lo = 0x70u; lo <= 0x78u; lo += 4u) {
                    if (p4o + lo + 4u > sz) continue;
                    uint32_t mptr = 0;
                    memcpy(&mptr, g_psx_ram + base_off + p4o + lo, 4);
                    if ((mptr & 3u) != 0u || mptr < dest || mptr >= dest + sz) continue;
                    uint32_t cur = (mptr - dest) + 20u;
                    while (cur + 20u <= sz) {
                        const uint8_t *mp = g_psx_ram + base_off + cur;
                        uint8_t nt = mp[0], nq = mp[1], nv = mp[2];
                        uint32_t tri = 0, quad = 0, vtx = 0;
                        memcpy(&tri,  mp + 4, 4);
                        memcpy(&quad, mp + 8, 4);
                        memcpy(&vtx,  mp + 16, 4);
                        int tri_ok  = (tri == 0u)  || ((tri & 3u) == 0u  && tri >= dest  && tri < dest + sz);
                        int quad_ok = (quad == 0u) || ((quad & 3u) == 0u && quad >= dest && quad < dest + sz);
                        int vtx_ok  = (vtx == 0u)  || ((vtx & 3u) == 0u  && vtx >= dest  && vtx < dest + sz);
                        if (!tri_ok || !quad_ok || !vtx_ok || (tri == 0u && quad == 0u && vtx == 0u)) break;
                        const uint32_t ptrs[3] = { tri, quad, vtx };
                        const uint32_t lens[3] = { (uint32_t)nt * 12u, (uint32_t)nq * 12u, (uint32_t)nv * 8u };
                        for (int k = 0; k < 3; k++) {
                            if (ptrs[k] == 0u || lens[k] == 0u) continue;
                            uint32_t bo = ptrs[k] - dest;
                            uint32_t bend = bo + lens[k];
                            if (bend > sz) bend = sz;
                            for (uint32_t b = bo; b + 4u <= bend; b += 4u) {
                                uint32_t wi = b >> 2;
                                if (wi < total_words) skip_geom[wi >> 3] |= (uint8_t)(1u << (wi & 7u));
                            }
                        }
                        cur += 20u;
                    }
                }
            }
        }
        for (uint32_t off = 0; off + 4u <= (end - dest); off += 4u) {
            uint32_t wi = off >> 2;
            if (wi < total_words && (skip_geom[wi >> 3] & (1u << (wi & 7u)))) continue;
            uint8_t *slot = g_psx_ram + base_off + off;
            uint32_t w;
            memcpy(&w, slot, 4);
            if ((w & 3u) == 0u && w >= dest && w < dest + sz) {
                uint32_t nw = (uint32_t)(uintptr_t)(g_psx_ram + (w & 0x001FFFFFu));
                memcpy(slot, &nw, 4);
                relocs++;
            }
        }
    } else {
        /* Self-contained .PBD chunks: all real pointers are 4-byte aligned and
         * point strictly within [dest, dest + sz), preventing false vertex/UV/keyframe hits. */
        for (uint32_t v = dest; v + 4 <= end; v += 4) {
            uint8_t *slot = g_psx_ram + (v & 0x001FFFFFu);
            uint32_t w;
            memcpy(&w, slot, 4);
            if ((w & 3u) == 0u && w >= dest && w < dest + sz) {
                uint32_t nw = (uint32_t)(uintptr_t)(g_psx_ram + (w & 0x001FFFFFu));
                memcpy(slot, &nw, 4);
                relocs++;
            }
        }
    }
    if (relocs > 0) {
        psx_logf("DATA reloc 0x%08X (%u B): %u ptrs", (unsigned)dest, (unsigned)sz, (unsigned)relocs);
    }
}

static bool is_overlay_func_table_vram(uint32_t v) {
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

        /* 3. Special-weapon overlay entrypoint (0x800D8804 in D_80089820[0x82..0x8D]) */
        if (w == 0x800D8804u) {
            uint32_t nw = (uint32_t)(uintptr_t)&psx_shl_overlay_trampoline;
            memcpy(slot, &nw, 4);
            if (st) st->func_relocs++;
            continue;
        }

        /* 4. Overlay function pointer inside stage/scene dispatch tables? */
        if (is_overlay_func_table_vram(v) && w >= 0x80100000u && w < 0x80140000u) {
            uint32_t nw;
            if (v >= 0x80089714u && v < 0x80089790u) {
                nw = (uint32_t)(uintptr_t)&psx_overlay_bootstrap_trampoline;
            } else {
                nw = (uint32_t)(uintptr_t)&overlay_error;
            }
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
            if (st) st->skipped_text++;
        }
    }
}

bool psx_mem_load_rock_neo(const char *exe_path, PsxRelocStats *stats_out) {
    PsxRelocStats st;
    memset(&st, 0, sizeof(st));
    memset(g_psx_ram, 0, sizeof(g_psx_ram));
    memset(g_psx_scratchpad, 0, sizeof(g_psx_scratchpad));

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
    uint32_t t_off = t_addr & 0x001FFFFFu;
    if (t_addr != 0x80010000u || t_size != 0xC9000u ||
        t_size == 0 || t_size > sizeof(g_psx_ram) || t_off > sizeof(g_psx_ram) - t_size) {
        psx_logf("ERR: invalid EXE load range 0x%08X size 0x%X", (unsigned)t_addr, (unsigned)t_size);
        fclose(f);
        return false;
    }

    size_t got = fread(g_psx_ram + t_off, 1, t_size, f);
    bool exact = fgetc(f) == EOF && !ferror(f);
    fclose(f);
    if (!exact) {
        psx_logf("ERR: unexpected executable length or read failure");
        return false;
    }
    if (got != (size_t)t_size) {
        psx_logf("ERR: truncated ROCK_NEO.EXE (read %u of %u B)", (unsigned)got, (unsigned)t_size);
        return false;
    }
    st.bytes_loaded = (uint32_t)got;

    /* Check executable code independently of editable data and dispatch tables. */
    uint32_t crc = ~0u;
    for (size_t i=0x114B8; i<0x806C4; ++i) {
        crc ^= g_psx_ram[i];
        for (int bit=0; bit<8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0);
    }
    if (~crc != 0x9472DB0Eu) {
        psx_logf("ERR: unsupported ROCK_NEO code revision %08lX", (unsigned long)~crc);
        return false;
    }
    extern int psx_language_pack(void);
    memset(subtitle_ring,0,sizeof(subtitle_ring));
    if(psx_language_pack()>0){
        for(unsigned i=0;i<247;i++){
            uint8_t *msb=g_psx_ram+0x82CD0+12*i+3;
            subtitle_ring[i]=*msb>>7;
            *msb&=0x7f;
        }
    }
    /* Snapshot the original PS1 overlay dispatch tables before relocating */
    memcpy(g_orig_88fa8,     g_psx_ram + 0x088FA8u, sizeof(g_orig_88fa8));
    memcpy(g_orig_scene_tbl, g_psx_ram + 0x089024u, sizeof(g_orig_scene_tbl));
    memcpy(g_orig_89714,     g_psx_ram + 0x089714u, sizeof(g_orig_89714));
    memcpy(g_orig_89790,     g_psx_ram + 0x089790u, sizeof(g_orig_89790));

    /* Relocate Capcom .rodata, .data, and non-C .sdata */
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
