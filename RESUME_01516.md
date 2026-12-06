# Resume — 0.0.15.16 (current handoff, 2026-11-21)

One page. The full log of this checkpoint is in
[docs/archive/resume/RESUME_01516_log.md](docs/archive/resume/RESUME_01516_log.md).

## Where it stands
- **main** has M2 (title/opening), the M1 tutorial and boss port, and M3 story
  steps S1–S4 verified in Azahar: ST02 event 4 → ST03 crash site, event 8
  scenes 0–2 (Inspector talk, police car), ST03 areas 0–2, the stage 0x0C ruin
  guard, the north gate into stage 4 (Apple Market) with its townspeople, and
  the junk-shop lady whose "Yes" sets flag 0xE (unlocks the first ruin).
- Shared systems on main: door events/locks (every stage, every area load),
  cross-stage loading, generic NPC behaviours 1/4/6/8, Data's menu with the
  original memory-card save screen and 8 KiB card block, the shared BIOS rand
  seed, shop message commands (host only), map-only bottom screen.

## In flight (two sessions)
- **stage-loading** (`claude/stage-loading-9d47ea`): **S5 slice ready
  (2026-11-28)**. Stage 9 ruin entry; E0/00 spawns per stage (ST09 catalog);
  class 20/03 and 20/19 run ST00's ports (relocated overlay copies, see
  STAGE_LOADING.md); 20/03 HP takes the +0x0F multiplier; trapped man
  (actions 0-2); event 0x17. Azahar: run64 fight (8 Reaverbots + a 20/03
  defeated, flags 0x61A..0x621, 0x613), run71 slice (diagnostic ST09 boot at
  the oracle's talk spot, defeat flags preset): talk -> 0x60C -> event 0x17
  -> 0x60D -> flag 12 -> 0x397. The fight needs tutorial-boss e9e7cae (actor
  floor/wall). Next: S6 (starting point, saves m3_11..m3_13, flags, events 0x60/0x61:
  STAGE_LOADING.md "S6 starting point"), and the full S5 route at the milestone run (the man
  stands on a raised level, y -577; the approach is not routed yet).
- **shared systems** (`claude/tutorial-boss-4a9127`): collision — the original
  contact-list rule (0x8003A3B4), the ST0C gate swap and sloped diagonals
  0x24/0x34/0x44/0x54; regression runs finishing. Then M1 as a playable
  release: death → game over → continue (1:1), first-divergence comparison of
  the tutorial corridor deaths against the oracle, one uninterrupted
  normal-start run. Then render fixes.

## Function coverage audit (claude/function-coverage)
- `tools/function_coverage.py` (ghidra → collect → report) writes
  `docs/validation_01516/FUNCTION_COVERAGE.md`: original functions the M3
  savestates run in the oracle but the port never cites, per stage, with
  CANDIDATE guesses and PsyQ/BIOS functions marked. The oracle needs
  `tools/psxrecomp_fn_hist.patch` (debug-only `fn_hist_reset` / `fn_hist_dump`).
- Not covered by the oracle runs: M1 tutorial route except the extra slot
  states, title/new game, and anything after the Tron fight start.

## S6 (claude/adoring-lamarr-ffdeb2, 2026-12-04)
- S6 slice ready. Roll at the car -> event 0x60 -> Roll's workshop (first visit) ->
  event 0x61 (Citizen's Card): the Azahar flags match the oracle 11/11, in order
  (STAGE_LOADING.md "S6 slice ready"). Next: S7, whose starting point is mapped
  (STAGE_LOADING.md "S7 starting point").

## Render fidelity (claude/render-fidelity-01516-r2, 2026-12-06)
- On main: class-0x60 attack pool draw (04bf547; Azahar r4 trace: drawn in
  36/253 samples, 0 unported), attract Servbots + green quad (68d0762; Azahar
  screenshots of areas 1-4 clean).
- Slice ready: ST03 white path (4facce8): ST03's own negative-material table
  (0x80114D08 / selector 0x80114F08, same 0x800371A0 call as ST00) cooked to
  stages/st03/negative.l3nm; Azahar trace untextured batches 1 -> 0. Arm set
  per area (c47b51d; ST03 trace set=2 drawn), sky layers (348c0e6; 126
  packets drawn, 0 unresolved), diagnostics f3b0ddc/387f4a1, docs ebe8190.
  Visual Azahar check of ST03 still wanted (screen access card timed out).
- Camera: follow and R2-look cameras match the oracle (REAVERBOT_CAMERA_FIX.md,
  00c6a35); vertical FOV 34.708 deg = H 384; no in-fight oracle sample yet.
- Left: grey NPCs, corridor player not drawn, boss arms, effect token 8,
  sfx 0x41 at game over.
- Rule: never touch sdmc/3ds by hand (2026-12-06 a hand recovery raced s8 and
  deleted Legends3DS); only tools/azahar_run.sh recovers.

## Open, in order
1. M1 release: death/continue bug (player keeps playing at 0 HP, invisible);
   uninterrupted normal-start tutorial → boss → post-win → ST02 run.
2. S5–S11 to the first Tron fight.
3. Render/feel (user reports): invisible enemies and attacks, grey characters,
   white ST03 path / black sky, tutorial camera framing, arm swap after the
   tutorial, tutorial boss arms.
4. Junk shop Azahar check; seed profile 0x0325C4C7 for the shared rand.
5. Real Old 3DS run per milestone (`boot_01516.log`, `hardware_01516_*.csv`).
6. Final 1.0 recomp-vs-3DS comparison (`tools/compare_recomp_3ds.py` now
   checks clears and fails on extra flags; flags only, not movement/camera).

## Rules that bit us
- One Azahar run at a time: use `tools/azahar_run.sh` (shared lock, marker
  file, restores the SD folder; `FLAGS=` presets diagnostic story flags).
- The private RNG profile lives at `owner-data/source_rng.l3rg`; a build
  without it freezes every enemy at its first random draw.
- Host tests count only in the default CMake config (Release strips asserts).
- The autoplay talk step (ffffd) only advances an open dialogue; tap A first.
- A locked Mac screen stops Azahar and the oracle; keep it unlocked.
- Killing `m1_mac_build.sh` leaves a stale lock at
  `$PROJECT/work/mml3ds-cache-01500/.installer.lock` (holds the PID).
- Merge each "slice ready" with host ctest, `tests/test_source_tools.py` and
  `tools/m1_mac_build.sh` before pushing main.
