# decomp_port: B7 trial (compile the matching decomp instead of hand-porting)

Standalone; not part of the main CMake build. Reads `~/Desktop/3DSPORTS/MegaManLegendsDecomp`
(MIT) read-only. `probe.sh` reproduces every number below in about a minute.

## Result (2026-12-13, Claude): compiles; does not run yet. Verdict: viable, not cheap

**What works.** All 28 ROCK_NEO C files, the 10 ST00 files and ST00's 7 `stage_common` files
(45 total) go through clang for `armv6k-none-eabi`. 43/45 compile to objects as-is; the other
two fail only on GTE inline asm in a form the probe's crude filter misses. The C itself
is portable: apart from GTE asm, the only errors are ~30 missing prototypes.

**Shim surface** (symbols nothing in those 45 files defines): 1026.
- ~810 **data symbols**: 691 `D_800xxxxx`/`D_801xxxxx` plus ~120 named ones (`Game_work`,
  `Player_work`, `Scene_func_tbl`, `Sound_*_tbl`, `stcomNN_D_*`...).
- ~110 **PsyQ calls**: GPU/OT (~20), GTE lib (~25), CD (~12), libsnd/SPU `Ss*`/`Spu*` (~40),
  pad/card/file/thread/event (~25).
- 51 `func_*`: the 18 `INCLUDE_ASM` functions plus code in other overlays/files.

## What blocks it (ranked by cost)

1. **Data is not C.** Every `.data`/`.rodata` table is a raw splat blob at a fixed address
   (ROCK_NEO ~94 KB data + ~185 KB BSS; ST00 ~35 KB), reached by address-named symbols and
   full of embedded MIPS pointers (slot routine tables, model/anim/text tables). Plan:
   one 2 MB "PS1 RAM" array linked at a fixed address in the 3dsx, every `D_8xxxxxxx` defined
   as `RAM + (addr - 0x80000000)` via `--defsym` (generated from `symbol_addrs.txt` + the
   splat outputs), blobs loaded at runtime from the user's own EXE/BIN, then **pointer
   relocation**: function addresses -> ARM function pointers (address->function table),
   data addresses -> +delta. Telling pointers from integers needs splat's symbolized data
   output (run the decomp's extraction on the user's disc, in scratch, never committed).
   Est. 1-2 weeks of sessions; this is the real risk (missed pointers crash late).
2. **Drawing.** The game builds PS1 GPU primitive packets (POLY_FT4/GT3..., OT lists,
   `DrawOTag`, VRAM `LoadImage`/CLUT/TPage). Needs a PS1-GPU-command renderer on citro3d
   with a VRAM texture cache. This repo's renderer is model-level, so reuse is limited to
   texture decode and citro3d plumbing. Est. 1-2 weeks. (Most of the 18 asm functions are
   draw code — `mesh_draw`, `parts_model_draw*`, gauges — replaced by this.)
3. **Sound.** libsnd sequencer (`SsSeq*`, `SsVab*`) + SPU: needs a SEQ/VAB player, or
   route to this repo's audio code. Est. ~1 week; can be stubbed silent to boot.
4. **GTE.** 546 inline-asm macro uses -> a C GTE (port from the psxrecomp oracle). 2-3 days.
5. **Small:** scratchpad (176 fixed `0x1F80xxxx` casts in headers) -> array; 60 fixed
   `(T*)0x80xxxxxx` casts -> RAM base; CD file reads -> user's extraction; pad/card.

**Not a blocker:** overlays. Rename each overlay's symbols (`objcopy --prefix-symbols` or
`-D`), link all 44 into one binary (~3-4 MB ARM code total), and on stage load copy only the
overlay's data blob into RAM at 0x80100000 and point its entry table at that overlay's
functions.

**Host trial caveat.** macOS arm64 has 64-bit pointers; the C stores pointers in 32-bit
fields throughout, so a Mac run is not meaningful. Runtime testing must be 32-bit:
devkitARM on Azahar.

## Estimate to milestones (agent sessions, CANDIDATE)
- First frame (boots, logic runs, nothing drawn): data/reloc + stubs, ~1-2 weeks.
- Title screen drawn: + GPU prim renderer, ~1 more week.
- ST00 area 1 with control: + GTE, pad, CD stage loading, ~1 more week.
Total ~3-5 weeks before it matches the hand port's current reach; after that, every stage
comes nearly free (only data relocation per overlay).
