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
  and the evidence. Claude (the coordinator) merges into main.
- No game spoilers past the first Tron fight in docs or messages; the user hasn't
  played further.

## Open blockers

| ID | Blocker | Owner | Branch | Status |
|---|---|---|---|---|
| B1 | S10: Servbot riders and the key are never drawn | **GPT** | `gpt/s10-riders` | open |
| B2 | Tron fight (ST05 S11) and City Hall floors are untextured | Claude (render-fixes) | `claude/great-goldstine-633666` | in progress |
| B3 | S10 tank fight (gap 3) and Tron win (gap 9) confirmed on Azahar | Claude (S6) | `claude/gaps-5-3-9` | gap 9 done, gap 3 in progress |
| B4 | Human-playable 1.0 candidate build for the Old 3DS XL | Claude | main | after B1-B3 |
| B5 | Final recomp-vs-3DS comparison on that build | Claude | main | last |

### B1: S10 Servbot riders and key visible (GPT)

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

### B2: textures (Claude)

The Tron mech and models, plus the City Hall floor and surfaces, draw without
textures. The actor cache cooker now logs dropped textures/CLUTs. Done when
before/after screenshots match the oracle.

### B3: S10 and Tron confirmed (Claude)

Gap 9: run13o set 0x660 by play with the test-only armor (9d2add7). Gap 3:
runs10h in progress. Uses test-only armor; no further autoplay polish.

## 1.x backlog (not blocking 1.0)

- Autoplay can't reliably win the tutorial boss (variance); the human playtest covers it.
- G8 R2: the autoplay can't find the dog because the dog moves (the dog talk itself works).
- Remaining decomp-name contributions (about 370 functions unchecked).
- Everything after the first Tron fight.
