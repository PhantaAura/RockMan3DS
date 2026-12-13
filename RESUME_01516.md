# Resume — 0.0.15.16 (current handoff, 2026-12-07)

One page. The full log of this checkpoint is in
[docs/archive/resume/RESUME_01516_log.md](docs/archive/resume/RESUME_01516_log.md).

## G8 slice (claude/gaps-8-1, 2026-12-13) — slice ready
- Traced on Azahar with no diagnostic boot between transitions: ST04 gate -> ST05 area 1 (m3_29), S8a, ST05 -> ST06, ST06 -> ST05, ST05 -> ST04 -> ST03 area 2 (S9), the man's ledge, ST03 -> ST04, City Hall -> ST0F area 2 -> plaza. Port fix: 56a024b (ST04 door area setup). Details: docs/validation_01516/autoplay/g8_transitions.md.
- Known route gap: the dog talk in the R2 route (the dog moves; talk itself verified in R3). Not worth autoplay polish.
- G1: g1_post_tutorial_to_tron.txt is ready, not run; waits for S6's gaps 3/9 (dodge/armor step) and the tutorial fixes on claude/gaps-6-7. Title lines are unchecked.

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
  (STAGE_LOADING.md "S6 slice ready"). S7 slice ready (2026-12-04): the kids' secret meeting; Azahar flags match the oracle 7/7
  (STAGE_LOADING.md "S7 slice ready"). Next: S8 (Uptown, event 0x0C).

## 2026-12-07 status
- main 99eca69: S5–S7, collision, player moves (R2 look, L+R, side roll),
  render batch (attacks, arm set, sky layers, ST03 path, grey NPCs, boss
  arms, tutorial C0 palettes).
- S8 (claude/adoring-lamarr-ffdeb2): Tron talk fix 89329c3; Azahar runs
  run11a/run11b pending. S9 (ST03/ST04/ST05 event 0x0E) and S10 start pushed
  on the same branch, not merged.
- Render (claude/c0-any-start): C0 palettes on Continue/autoplay starts;
  then darker atmosphere (port actor shading), ST03 sky.
- Shared systems (claude/tutorial-boss-4a9127): Reaverbot detection, M1
  death/continue, uninterrupted run; resumes after the Dec 11 limit reset.

## Open, in order
1. M1 release: death/continue bug (player keeps playing at 0 HP, invisible);
   uninterrupted normal-start tutorial → boss → post-win → ST02 run.
2. S5–S11 to the first Tron fight.
3. Render/feel (user reports): invisible enemies and attacks, grey characters,
   white ST03 path / black sky, tutorial camera framing, arm swap after the
   tutorial, tutorial boss arms.
4. Junk shop Azahar check; seed profile 0x0325C4C7 for the shared rand.
5. Real Old 3DS run per milestone (`boot_01516.log`, `hardware_01516_*.csv`).
6. Final 1.0 recomp-vs-3DS comparison: done as an audit (2026-12-09,
   [FINAL_1_0_COMPARISON.md](docs/validation_01516/FINAL_1_0_COMPARISON.md)).
   Every diagnostic slice matches the oracle saves; open blockers G1-G6 there
   (no continuous run, stage 0x0F missing, S10 never run, temp flags carried
   across stage loads, New Game baseline flags, CONTINUE unported).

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
