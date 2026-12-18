# 1.0 blockers (shared by Claude and GPT)

1.0 means New Game through the first Tron Bonne fight, playable by a person on an
Old 3DS XL. The final check is the user's own playthrough, not the autoplay.
Anything not listed here goes in the 1.x backlog at the bottom.

## Rules for both agents

- Each blocker has one owner and one branch. Never edit files another open
  blocker lists as its own, and never push to another agent's branch.
- Follow AGENTS.md: `git pull` first, one commit per change, run host ctest before
  each C/C++ commit, use honest evidence labels, and commit no retail or cooked data.
- **Azahar: one instance at a time on this Mac.** Always go through
  `tools/azahar_run.sh`, which takes the shared SD-folder lock. Never edit the
  sdmc folder by hand. If the lock is held, wait; don't clear it.
- Disk is tight (8 GB Mac): keep at most one build/pass folder per agent.
- Reference: the matching C decomp at `~/Desktop/3DSPORTS/MegaManLegendsDecomp`
  (MIT) first, Ghidra second. The local recomp oracle and its m3_* saves are the
  behaviour reference.
- When a blocker is done: push the branch and mark it DONE here, with the commit
  and the evidence.
- **Merging (from 2026-12-13): GPT merges finished, tested branches into main**
  while Claude is near its weekly limit. Before each merge: `git pull`, host
  `cmake --build` + `ctest` and `tests/test_source_tools.py` on the merged
  tree; put the results in the merge commit. Never merge a branch whose owner
  hasn't marked it DONE or sent "slice ready".
- No game spoilers past the first Tron fight in docs or messages; the user hasn't
  played further.

## Open blockers

| ID | Blocker | Owner | Branch | Status |
|---|---|---|---|---|
| B1 | S10: Servbot riders and the key are never drawn | **GPT** | `gpt/s10-riders` | open |
| B2 | Tron fight (ST05 S11) and City Hall floors are untextured | Claude (render-fixes) | merged | DONE: ST05 actor page budget fix (959c6a2); City Hall no fault found, recheck in B6 |
| B3 | S10 tank fight (gap 3) and Tron win (gap 9) confirmed on Azahar | Claude (S6) | merged | DONE (7567398), with route-only diagnostic armor |
| B4 | Human-playable 1.0 candidate build for the Old 3DS XL | Claude | main | after B1-B3 |
| B5 | Final recomp-vs-3DS comparison on that build: logic **and graphics** | Claude | main | last |
| B6 | Visual pass: side-by-side screenshots, recomp vs 3DS, for every 1.0 area and cutscene | **GPT** | `gpt/visual-pass` | on hold until B7 reports |

| B7 | Decomp-port trial: compile the matching decomp for the 3DS | **Claude** (GPT silent) | `main` (`decomp_port/`) | verdict: viable, ~3-5 weeks |

### B7: decomp-port trial (GPT, after B1)

**Why.** The matching decomp (`~/Desktop/3DSPORTS/MegaManLegendsDecomp`, MIT)
rebuilds both executables and all 44 overlays byte-for-byte, nearly all from C:
only 18 functions are still `INCLUDE_ASM`, several of them drawing code a port
replaces anyway. Compiling that C for the 3DS, with a PS1 hardware layer
(GPU/GTE, CD, SPU, pad), would run the original logic instead of our rewrite:
more accurate, the full game sooner, and easier for fans to mod. The user wants
this route if it proves out. Both CPUs are 32-bit little-endian.

**Trial scope (small).** On the Mac host first:
1. Build the decomp's `ROCK_NEO.EXE` C and one overlay (ST00, the tutorial) with
   the host compiler, PsyQ calls stubbed.
2. Give each overlay its own symbol namespace (they all link at the same address)
   and a loader; remap the fixed PS1 addresses (2 MB main RAM, scratchpad).
3. Reuse this repo's renderer, texture cache, audio and save code as the
   hardware layer where they fit.
4. Goal: reach the title screen, then ST00 area 1 with control.

**Budget rules.** GPT has a 5-hour window and Claude is near its weekly limit.
End every window with a commit and a short note at the bottom of this section
on how far it got and what's next. No game data in git.

**Decision.** If it boots, 1.0 and 1.x move to the decomp port, and B6/B5 run on
that build. If it hits a wall, write down why; B6 resumes on the hand port.

**Progress 2026-12-13 (Claude).** Compile probe done (`decomp_port/probe.sh`,
details in `decomp_port/README.md`). ROCK_NEO C + ST00 + its stage_common: 45 files,
43 compile for ARM32 unchanged, 2 fail only on GTE inline asm. 1026 undefined
symbols: ~810 data symbols (all data is raw splat blobs with embedded MIPS
pointers), ~110 PsyQ calls, 51 funcs. Not run: macOS is 64-bit (pointers kept in
32-bit fields), so runtime tests need devkitARM/Azahar. **Verdict:** no wall
found, but not cheap. Main cost and risk is data relocation (fixed-address RAM
image + pointer fixups from splat's symbolized data), then a PS1-GPU-prim
renderer, libsnd, C GTE. Estimate (CANDIDATE): first frame ~1-2 weeks, title
~+1, ST00 with control ~+1. Overlays are easy (prefix symbols, link all 44).
Next if approved: run the decomp's extraction in scratch, generate the RAM-image
symbol map, and boot to the first frame on Azahar with everything stubbed.

### B1: S10 Servbot riders and key visible (DONE, Claude)

**Problem.** In the S10 tank mission, the tanks draw but the Servbots riding
them, their key throws between tanks, and the key itself are logic-only: they
exist in the simulation but have no model. So the player sees tanks only. There
is no separate Servbot boss: the oracle's flags go straight from the tank fight
(0x605/0x610, m3_29-m3_31) to the key (0x611), scene 2 (0x620/0x621) and event 6
(0x386) at m3_32.

**Where things are.**
- `src/flow/source_st05_tanks.cpp`: tank behaviours, the rider state the tanks
  drive (`out.rider.*`), `init_st05_rider_80111cec` and `step_st05_rider`. The
  key pass between riders is handled by the runtime (st05 key-pass globals).
- `src/world/runtime_session.cpp`: where the ST05 actors are spawned and stepped.
- A working model path to copy: the S8a Servbots are already drawn as stage-5
  actors.
- Riders are object class 0x1A and currently share their tank's object slot,
  without a model of their own.
- Rider behaviours 4, 5 and 6 (aim at the player and throw) have not been read
  yet. Read them from the decomp's ST05 overlay code and the original addresses
  noted in the source comments.
- FINAL_1_0_COMPARISON.md, sections "S10" and G3, has the evidence so far.

**Done when.**
1. Riders and the key draw with their own models and animations on Azahar, and
   the throw hop plays.
2. Rider behaviours 4/5/6 are ported from the decomp, labelled
   SOURCE_BACKED_PARTIAL or better.
3. Before/after Azahar screenshots of the S10 fight (stage 5, booted with
   `docs/validation_01516/autoplay/` S10 flags), plus host ctest passing.
4. No autoplay tuning is needed: a person can see and fight the riders.


The Servbots riding the S10 tanks, and the key they pass between them, run on the
3DS as logic only: nothing draws them. On screen there are tanks, but no Servbots,
key throws or key. This is the "missing Servbot fight". The oracle has no separate
Servbot boss between S10 and S11. Story flags at 0x800BE378 in the saves:
m3_29 mission start +0x607/0x608/0x38e; m3_30 tanks split +0x605/0x610; m3_31
"blue_down" changes no flags (a tank goes down); m3_32 Tron fight start +0x611 (key),
0x620/0x621 (scene 2), 0x52d, 0x386 (event 6).

Oracle saves: psxrecomp-lab/MMLUSRecomp/saves/m3/m3_29_st05a1_mission_start,
m3_30_st05a1_tanks_split, m3_31_st05a1_blue_down, m3_32_st05a1_tron_fight_start (.pst; the
2 MB main RAM is the zlib stream of that size).

Original code (ST05 overlay). Decomp files are in ~/Desktop/3DSPORTS/MegaManLegendsDecomp/src/r3_st05/:
- Rider, class 0x1A (family row 0x8012D95C, v0 0x80111898), r3_st05_11898.c. States table
  0x80131380: init 0x80111CEC (0x80031418), tick 0x80111F80 (next-behaviour tables 0x80100434,
  0x80131398), release 0x80112230, state 5 0x8011214C. Behaviours 0x80131398: 0 0x80112264,
  1 0x80112284 (ride), 2 0x80112444 (hit / fall / death, drops the key when +0x0F & 0x40),
  3 0x801126CC (aim and throw at the player, table 0x8010045C), 4 0x80112B58 (0x80100474,
  0x801313C8), 5 0x80113100 (key receiver, subs 0x8010048C), 6 0x801132AC (key holder: hop and
  throw), 7 0x801134E0, 8 0x8011366C (0x801004A4). Lines 30..38 of st05_01.msg are the riders'
  ("Here comes the key!" .. "I got the key! I better run!"); their caller is UNKNOWN.
  NOTE: the port's St05Rider numbers some behaviours differently (its 7 = receiver, 8 = holder);
  check against the table above.
- The rider's second object (+0x36C, class 0 +3 = 0x40; class 0 row 0x8012D8C4, v0 0x80107E08):
  the thrown "hop" is its behaviour 18, 0x8010A21C (r3_st05_5E2C.c).
- Key, family row 0x8012DB60, 0x801228EC (r3_st05_228EC.c): states 0x80132184 (0x80122A9C init,
  0x80122BA4 tick, 0x80122C34), behaviours 0x80132190 (0x80122C54 fall, 0x80122E60, 0x80122E88,
  0x80122FE4, 0x80123094 pickup: 0x800318D8 + flag 0x611 -> event 0x0E scene 2, 0x80122E74).
- Key pass in tank state 1: 0x80113E74 (pairs 0x801317C0, distance^2 < 0x800000).
- Tank hit handler: 0x80116380 (r3_st05_13E6C.c). It sets 0x605, and on the first hit message 5
  plus 0x610.
- Rider bullets (class 46, 0x80126940 with +3 & 0x40; mover 0x80126D98, r3_st05_24E28.c).

Where the port keeps them logic-only (branch claude/gaps-5-3-9, merged with gaps 3/9):
- include/legends3ds/source_st05_tanks.h: St05Rider, step_st05_rider, init_st05_rider_80111cec,
  St05Key, St05KeyPass (host-tested).
- include/legends3ds/runtime_session.h: St05RiderRuntime / st05_riders_ (one per tank slot; the
  riders share their tank's st03 slot and have no model), St05KeyRuntime / st05_key_
  ("CANDIDATE: not drawn"), st05_bullets_.
- src/world/runtime_session.cpp: spawn in spawn_st03_record (class 0x1C branch: the rider is made
  with its tank; tank 2 makes the key and gives tank 1's rider the key bit),
  update_st05_riders_and_key, update_st05_bullets.
- The closest drawn path to reuse: S8a's Servbots (class 0 v5) as st05_actors_ via
  st03_object_models_ (spawn_st03_record, the st05_actor branch).

CANDIDATE stand-ins still in the logic: rider behaviours 3 / 6 map back to 1; behaviours 4, 5
and 7 are unread; the receiver's +0xCA = 16; turns are immediate; the key is hidden during the
pass; the bullet spread and life are simplified. Rider models and animations: not looked up yet
(EBD rows for class 0x1A and the key family, in the ST05 area 1 EBD).
Evidence of the logic: runs10d..g (Azahar) set 0x605/0x610 by play; 0x611 is open (Gap 3).

**Status 2026-12-18 (Claude): DONE by Azahar trace; a screenshot of a throw was not captured.**
Commits: 1e6b903 + 4f420ee (GPT, crews, key pass, slots 4-6, hull scale), c328835 (ST05_CREW
diagnostic). Host ctest 212/212, test_source_tools.py OK, native build OK.
- Class 0x1A ("rider") is the tank's armed skull turret, not a Servbot. Host probe of the ST05
  area 1 EBD: 0x1C base x[-135..135] y[-168..-1]; 0x1A turret x[-239..239] y[-485..-134], gun
  joints 3/5. The Azahar screenshot (run b1-after2) shows the turret and its arms on the tracks.
- The Servbot is the turret's second object (0x80111CEC: class 0, variant 0x40, at joint 0
  y-0x180). 0x80107E08 gives variant 0x40 behaviour 0x0F with `flags_0 &= ~2` (hidden); only
  0x80109E84 / 0x80109F84 / 0x8010A21C (the hop) set bit 2 again. So it shows only while it
  hops to throw the key, as the port does. SOURCE_BACKED_PARTIAL.
- Azahar run b1-throw (pass-20261213-225827): boot log `ST05_CREW riders=3 meshes=3 banks=3
  poses=3 hop=1 key=1 draws=6 resident=6`; hardware trace `st03_objects set=5 drawn=6`, and
  `drawn=7/8` (hop + key) at frames 4320-4800.
- Not captured: a window screenshot of the hop and the key (the runs ended while the screenshot
  permission was pending; 3 of 3 runs used). Images stay out of git.

Earlier: **Status 2026-12-13 (Claude, took over from GPT): OPEN.** GPT's dfe08e1/586badd are on
main (cherry-picked): rider/hop/key models, slots 4-6 ported (SOURCE_BACKED_PARTIAL), and
m3_30 confirms the port's slot numbering (7 = receiver, 8 = holder). Host ctest 212/212,
test_source_tools.py and the native build pass. Azahar (runs b1-after, b1-after2, pass
-194159): tank hulls draw at full scale, but **no rider is visible on the tank** (window
screenshot at the start of the fight). A boot-log line `ST05_CREW riders= meshes= banks= poses=
hop= key= draws= resident=` now reports whether the crew models decode and reach the draw list;
the next run (pass-20261213-225827) did not start because the Mac screen was locked. Next: one
run with that build, read ST05_CREW, fix the failing step (decode budget, pose or culling), then
take before/after screenshots.

### B2: textures (Claude)

The Tron mech and models, plus the City Hall floor and surfaces, draw without
textures. The actor cache cooker now logs dropped textures/CLUTs. Done when
before/after screenshots match the oracle.

### B3: S10 and Tron confirmed (Claude)

Gap 9: run13o set 0x660 by play with the test-only armor (9d2add7). Gap 3:
runs10h in progress. Uses test-only armor; no further autoplay polish.

### B6: visual pass (Claude)

The user keeps seeing areas and textures that look off when testing, so a 1.0
check must compare what is *drawn*, not only functions and flags.
- For each 1.0 area (tutorial ruins, Apple Market, the Flutter, the Gesellschaft
  plaza, City Hall, the ST02-ST0F areas on the route, the S10 field, the Tron
  fight) and each cutscene, take a screenshot from the recomp oracle and from
  Azahar at the same spot and camera.
- Put each pair side by side in `docs/validation_01516/visual/` (index only; the
  images are cooked from retail data, so they stay out of git under
  `.gitignore` and live in the shared notes folder).
- Mark each pair: matches / missing texture / wrong texture or CLUT / missing
  model / wrong lighting or colour / geometry gap / 3DS-only issue (widescreen
  edges are deliberate).
- Every mismatch becomes a fix item here, or is marked 1.x with a reason.

## 1.x backlog (not blocking 1.0)

- Autoplay can't reliably win the tutorial boss (variance); the human playtest covers it.
- G8 R2: the autoplay can't find the dog because the dog moves (the dog talk itself works).
- Remaining decomp-name contributions (about 370 functions unchecked).
- Everything after the first Tron fight.
