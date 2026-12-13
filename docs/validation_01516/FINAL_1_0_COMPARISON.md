# Final 1.0 comparison: oracle (psxrecomp, US disc) vs the 3DS build

Date: 2026-12-09. Main at e71da22. Scope: New Game through the start of the first
Tron Bonne fight. That covers the opening, the tutorial (M1/M2) and story steps
S0–S11 of `M3_ROADMAP.md`. Nothing past the fight's start is described.

Labels: **VERIFIED_1TO1** means a 3DS trace shows the oracle's flag event, in the
oracle's order, and the end state equals the next oracle save. **SOURCE_BACKED_PARTIAL**
means the logic is ported from the instructions and partly checked (host tests, a
partial trace, or code only). **CANDIDATE** means a guess or a difference whose cause is
unconfirmed. **UNKNOWN** means no evidence. A flag-level VERIFIED_1TO1 says nothing
about movement, camera, combat feel or drawing.

## How this was checked (no Azahar or oracle run in this pass)

1. **Oracle flag sets.** I read the flag words (0x800BE378, flags 0x000..0x7FF) and the
   stage/area bytes out of every archived save `m3_00..m3_32` and diffed consecutive
   saves. A local script read the .pst files and printed flag numbers only; nothing
   was copied into the repo. For the opening's flags at first control I used the
   oracle list in `docs/research_01516/OPENING_EVENT1.md`. Tutorial flags come from
   the static trigger table in `TUTORIAL_ROUTE.md`. For the tutorial the oracle only
   confirmed that 0x61E and 0x622 are set together.
2. **3DS traces.** I extracted the `# story_flag` lines from the Azahar runs that still
   exist locally:
   - `s6-scratch/run2, run7b, run8d, run9a, run10a, run11a, run11b, run12a-c, run13b, run13e, run13i`;
   - `tutorial-boss-work/reg_s4gate, reg_s2guard, go_check, roll_run, padlog_run, keep/det_run`.

   For older runs that are no longer on disk (run29, run34, run36, run46, run48,
   run52, run54, run57-64, run71, the 2026-11-13 post-win run) the frames below are
   taken from `STAGE_LOADING.md`, `RESULTS.md` and RESUME.
3. **`tools/compare_recomp_3ds.py compare`** rerun today:
   - `oracle_s6.csv` vs `run2_s6.csv`: 8 sets and 3 clears; none missing, none extra; order matches.
   - `oracle_s7.csv` vs `run7b_s7.csv`: 7/7; none missing, none extra; order matches.
4. **End-state check** for each diagnostic slice. The preset flag file plus the
   trace's sets and clears gives the port's end state. I compared it with the
   oracle's next save, for flags below 0x700 and excluding 0x1FF. Results:

   | Run | Oracle save | Only in the oracle | Only on the 3DS | Notes |
   |---|---|---|---|---|
   | run2 | m3_13 | – | 0x609..0x60D | ST04 temp flags in the preset; a diagnostic artefact |
   | run7b | m3_15 | – | – | |
   | run8d | m3_16 | 0x61E | – | |
   | run9a | m3_18 | – | – | |
   | run10a | m3_20 | – | 0x605 | preset; the skipped ST0F hallway would clear it |
   | run11a | m3_24 | – | – | |
   | run11b | m3_25 | – | – | |
   | run12a | m3_27 | – | – | |
   | run12b | m3_28 | – | – | |
   | run12c | m3_29 | – | – | |
   | run13b | m3_32 | 0x605, 0x610 | – | the S10 tank flags; S10 was skipped by a preset |
5. **Full flag state at the fight.** The game over in run13i clears every flag, so it
   lists the complete 3DS state at that moment. Compared with oracle `m3_32`:
   - only in the oracle: 0x605 and 0x610 (S10), plus door bits 0x7E1, 0x7E4, 0x7E6, 0x7E8;
   - only on the 3DS: 0x7C2.

   Every story flag below 0x600 is equal.

## Summary per step

| Step | Flags vs oracle | How the 3DS reached it | Status |
|---|---|---|---|
| Opening (title, event 71, event 10, event 1) | New Game baseline flags never set on the 3DS | normal boot (M2 runs) | SOURCE_BACKED_PARTIAL (flags UNKNOWN) |
| Tutorial ST00 areas 1-2 | all trigger flags seen; oracle confirms only 0x61E+0x622 | normal start (go_check, det_run, roll_run) | SOURCE_BACKED_PARTIAL |
| Tutorial boss + post-win (events 3, 2) | 0x606 set/clear seen; 0x383/0x382 never traced | normal start to the win only on 2026-11-13; later normal starts die | SOURCE_BACKED_PARTIAL |
| S0 ST02 event 4 | VERIFIED (run29, reg_s4gate) | DIAGNOSTIC stage-2 boot, or boss diag spawn (run11) | VERIFIED_1TO1 (flags) |
| S1 crash site, event 8 | 9/9 (run29 + run36) | continuous from the ST02 boot | VERIFIED_1TO1 (flags) |
| S2 stage 0x0C | no story flags; spawn equal (run46) | continuous from the ST02 boot | VERIFIED_1TO1 (load/spawn); door bits CANDIDATE |
| S3 police, Inspector | 0x605, 0x4, 0x604, 0x606, 0x0 | continuous from the ST02 boot (reg_s4gate) | VERIFIED_1TO1 (flags) |
| S4 Apple Market, junk shop | 0xD (reg_s4gate), 0xE (run54) | continuous to ST04; junk shop via route | VERIFIED_1TO1 (flags) |
| S5 first ruin, rescue | 0x16, defeat flags, 0x60C/0x60D/0xC/0x397 | fight run64 (route); talk run71 DIAGNOSTIC | VERIFIED_1TO1 (flags), route partial |
| S6 reward, workshop, card | events 0x60/0x61: 11/11; reward flags never traced | DIAGNOSTIC (m3_12 preset) | events VERIFIED_1TO1; reward SOURCE_BACKED_PARTIAL |
| S7 kids' meeting | 7/7 | DIAGNOSTIC (m3_14 preset) | VERIFIED_1TO1 (flags) |
| S8 Uptown, City Hall, dog | all except 0x61E; ST0F hallway has no port | four DIAGNOSTIC boots | VERIFIED_1TO1 (S8b-d flags); S8a partial; hallway missing |
| S9 attack begins | all, three boots | DIAGNOSTIC | VERIFIED_1TO1 (flags) |
| S10 Servbot tanks | 0x605, 0x610 never seen; 0x611 always preset | never run on the 3DS | UNKNOWN on 3DS (code SOURCE_BACKED_PARTIAL) |
| S11 Tron fight start | 0x52D, 0x620, 0x621, 0x386; mech state = m3_32 | DIAGNOSTIC (0x611 preset) | VERIFIED_1TO1 (start); outcome CANDIDATE |

## Per-step tables

Frames are 3DS trace frames. "Pulse" means set and cleared within 1-2 frames.

### Opening (M2): title → New Game → ST00 event 1 → Area 1 control

| Oracle flag | 3DS | Label |
|---|---|---|
| clear 0x604 (1540) at hand-off | ported (`source_event_phase6.cpp`); not seen in a kept trace | SOURCE_BACKED_PARTIAL |
| set at control: 0x1FE, 0x381, 0x38A, 0x3C7, 0x4C0, 0x527, 0x58A-0x58F, 0x5A3, 0x5A4, 0x5C0 | never in a 3DS trace; no port code sets them (only game over clears 0x1FE). The diagnostic flag files preset them. | UNKNOWN (gap G5) |

What plays: ST01 event 71 narration, the title (Servbots, PRESS START, NEW GAME /
CONTINUE / OPTION), the ST07 event 10 attract scene, and ST00 event 1 with its XA
stream 245. README marks M2 "Done". Title CONTINUE is not ported: it returns to the
title (`frontend_unported`, `platform/3ds/source/main.cpp`).

### Tutorial (M1): ST00 areas 1-2

Oracle: only "trigger 15 sets 0x61E and 0x622 together" (NEXT_1_0_STEP.md). The
other rows are static (TUTORIAL_ROUTE.md). 3DS: normal-start autoplay runs (no spawn,
no presets), second attempt after a game over.

| Flag | Source | 3DS (run @ frame) | Label |
|---|---|---|---|
| 0x610, 0x612, 0x613, 0x614 (triggers 1-4) | static | go_check @ 9149 / 9567 / 9862 / 10194 | SOURCE_BACKED_PARTIAL |
| 0x607 (switch), 0x615 | static | go_check first attempt @ 1777 | SOURCE_BACKED_PARTIAL |
| 0x61F → 0x60A (room cleared, gate reopens) | static | padlog_run @ 3458 / 3459 | SOURCE_BACKED_PARTIAL |
| 0x616, 0x617 | static | go_check @ 10735 / 10982 | SOURCE_BACKED_PARTIAL |
| 0x380 (event 0 end) | oracle m3_00 has it | go_check @ 14926 | SOURCE_BACKED_PARTIAL |
| 0x60B + 0x618, 0x619, 0x60F, 0x61A | static | go_check @ 16275 / 16517 / 18515 / 18519 | SOURCE_BACKED_PARTIAL |
| 0x609, 0x608 (targets) | static | go_check @ 20578 / 21447 | SOURCE_BACKED_PARTIAL |
| 0x61D (0x60E action check) | static | older Azahar run (TUTORIAL_ROUTE.md); not in the kept traces | SOURCE_BACKED_PARTIAL |
| 0x61E + 0x622 together | **oracle** | go_check @ 23002 (both) | VERIFIED_1TO1 |
| 0x620 / 0x621 (optional box) | static | area2_box route (older run) | SOURCE_BACKED_PARTIAL |
| E0/00 defeat flags 0x639-0x63F, 0x642-0x644 | static | det_run / roll_run | SOURCE_BACKED_PARTIAL |

What plays: Roll's radio lines 0-11 by trigger, the trap room, the target room, and
the box. The kept normal-start runs die twice: in the trap room (game over at about
frame 3100, back to the title, as in the original) and then at the boss.

### Tutorial boss and post-win (S0 start)

| Oracle | 3DS | Label |
|---|---|---|
| boss defeat sets 0x606 | 2026-11-13 normal-boot run @ 12464; run30 diag spawn | SOURCE_BACKED_PARTIAL |
| event 3: clear 0x606, set 0x383, Area 4 | clear 0x606 @ 13453, Area 4 loads; 0x383 is in code only (the trace then logged 0x6xx only) | SOURCE_BACKED_PARTIAL |
| event 2: clear 0x605, clear 0xC17, set 0x382, stage-2 request | 0x605 cleared and stage 2 requested @ 16255; 0x382 in code only; 0xC17 not in the port and outside the trace range | SOURCE_BACKED_PARTIAL / 0xC17 CANDIDATE |
| shockwave damage 10/20/30 | runs 26-31 | VERIFIED_1TO1 |
| death → game over → title | det_run game over 3107 → title 3212; run13i 10305 → 10307 | SOURCE_BACKED_PARTIAL |

### S0: ST02 sky, event 4

| Oracle (m3_00 → m3_01) | 3DS | Label |
|---|---|---|
| clear 0x600 and set 0x384 (oracle frame 1870) | run29 @ 4392; reg_s4gate @ 4392 | VERIFIED_1TO1 |

What plays: event 4, 37 timeline records with area cuts 0/1/3. The scene actors
20/0A, 20/27, 40/05-07 are SOURCE_BACKED_PARTIAL; their drawing is CANDIDATE.

### S1: crash site, ST03 area 1, event 8 scene 0

| Oracle (m3_01) | 3DS (reg_s4gate; run29/36) | Label |
|---|---|---|
| 0x7E1, 0x7E2, 0x7E4, 0x7E8 (stage init) | @ 4393 | VERIFIED_1TO1 |
| 0x1FF (area enter, one frame later) | @ 4394 | VERIFIED_1TO1 |
| 0x0A (message 4, op 0x9A) | @ 5449 | VERIFIED_1TO1 |
| 0x03 + 0x388 (event end) | @ 5809 | VERIFIED_1TO1 |
| 0x608 (first talk with Data) | run41 | VERIFIED_1TO1 |

What plays: event 8 scene 0, control at (-4584,-1,1431) (equal), Data's menu (Recharge /
Save / Tell me / Cancel), and the memory-card save screen (run46). The 3DS reached
this continuously from the DIAGNOSTIC stage-2 boot.

### S2: stage 0x0C forest path

| Oracle (m3_03) | 3DS | Label |
|---|---|---|
| no story flag | – | – |
| door 3 → stage 0x0C at (-6912,-1,8576) | run46: LOAD_REQUESTED @ 16320, spawn equal | VERIFIED_1TO1 |
| door bits: 0x7E1, 0x7E4, 0x7E8 cleared (0x7E2 stays) | reg_s2guard: only 0x7E1 cleared @ 15178; 0x7E4 and 0x7E8 stay set | CANDIDATE (gap G12) |

What plays: the ruin guard NPC (class 0x24) and his talk (checkpoint: "S2 guard route
passes on the collision branch").

### S3: police car, Inspector, Barrell leaves

| Oracle (m3_04, m3_05) | 3DS (reg_s4gate; run34) | Label |
|---|---|---|
| 0x605 (trigger box) | @ 14223 | VERIFIED_1TO1 |
| 0x4 (scene 1 end) | @ 14478 | VERIFIED_1TO1 |
| 0x604 (Barrell checked; pulse) | @ 17786 | VERIFIED_1TO1 |
| 0x606 (Inspector's walk end, at (-2972,-1,1366), facing 551 as in the oracle) | @ 18329 pulse, then @ 19310 | VERIFIED_1TO1 |
| 0x0 (scene 2 end) | @ 19653 | VERIFIED_1TO1 |

What plays: scenes 1 and 2, messages 31/32/47/49/51, the police car (path A/B),
the focus camera and car dust (run48). Roll's "find parts" talk (m3_07) has no
specific trace.

### S4: Apple Market (stage 4)

| Oracle | 3DS | Label |
|---|---|---|
| ST03 area 2 entry clears 0x7E1 | reg_s4gate @ 20612 | VERIFIED_1TO1 |
| 0xD on ST04 entry (m3_06) | reg_s4gate @ 22615, spawn (-3584,-1,8704) equal (run52) | VERIFIED_1TO1 |
| ST04 load clears 0x605 / 0x606 (m3_05 → m3_06) | **not cleared** in reg_s4gate (0x605, 0x606, 0x60A still set) | CANDIDATE (gap G4) |
| 0xE (junk shop "Yes", m3_08) | run54 (RESUME / checkpoint) | VERIFIED_1TO1 |

What plays: nine townspeople, all drawn (run52). Three of them used generic
behaviours 2/3, which were unported at run52. The shop doors and the junk-shop lady's
talk work. Buying from the shops is SOURCE_BACKED_PARTIAL (host probe only, not
checked in Azahar).

### S5: first ruin (stage 9)

| Oracle (m3_09 → m3_11) | 3DS | Label |
|---|---|---|
| 0x16 on entry | runs 57-62 | VERIFIED_1TO1 |
| 0x609, 0x60A (the man's call-outs) | not in a kept trace | UNKNOWN |
| defeat flags 0x619-0x620 (eight class 0x19) | run64: 0x61A-0x621 + 0x613. These are per-record flags and depend on which enemies die; the oracle killed a different eight. | CANDIDATE (consistent, not identical) |
| 0x60C (talk), 0x60D | run71 @ 129 / 544 | VERIFIED_1TO1 |
| 0xC + 0x397 (event 0x17 end) | run71 @ 2085 | VERIFIED_1TO1 |

The talk was run from a DIAGNOSTIC boot with defeat flags preset. Open items:
- the man is not drawn;
- the route from the ruin entrance up to his raised level is not routed;
- window 4 is shown through the slot-0 dialogue (CANDIDATE);
- ST09 functions 0x80119074 and 0x80119390 are not ported.

### S6: reward, Roll's workshop, Citizen's Card

| Oracle (m3_12, m3_13) | 3DS | Label |
|---|---|---|
| reward: 0x22, 0x24, 0x2F3, 0x558, 0x5D8 | never traced. Preset in stage3_s6.flags; set 6 and its message ops are ported but never run. | SOURCE_BACKED_PARTIAL (gap G10) |
| 0x45 + 0x3E0 (event 0x60) | run2 @ 1598 | VERIFIED_1TO1 |
| clear 0x24, set 0x1A, set 0x4CB, clear 0x558, clear 0x5D8 (workshop) | run2 @ 1601-1605 | VERIFIED_1TO1 |
| 0x46, 0x23, 0x52A, 0x3E1 (event 0x61) | run2 @ 2573 / 2643 / 2904 / 4603 | VERIFIED_1TO1 |

The comparison was rerun today: 11/11 events, order matches. DIAGNOSTIC boot. Missing
presentation: the car interior, Roll's model and the fades in the workshop, the exit
spot (6736,-1,17664), and later workshop visits. Special weapon 11 is equipped but
cannot be fired (the right-arm animation family is not cooked).

### S7: kids' secret meeting

| Oracle (m3_15) | 3DS (run7b) | Label |
|---|---|---|
| 0x60F (sneak) | @ 251 | VERIFIED_1TO1 |
| 0x611-0x615 (talks 72-76) | @ 434 / 581 / 691 / 747 / 802 | VERIFIED_1TO1 |
| 0x20 | @ 878 | VERIFIED_1TO1 |

Rerun today: 7/7. DIAGNOSTIC. Not applied: the scene camera and 0x8010207C(2/3).

### S8: Uptown, City Hall, the dog

| Oracle | 3DS | Label |
|---|---|---|
| S8a (m3_16): pulses 0x607/0x608/0x609, 0x60E, 0x606 | run8d @ 776 / 873 / 945, 1234, 1311 | VERIFIED_1TO1 |
| S8a: 0x5 + 0x38C | run8d @ 1491 | VERIFIED_1TO1 |
| S8a: 0x61E (a Servbot reaches its point) | never: the event ends before any Servbot arrives | CANDIDATE (gap G11) |
| S8b (m3_18): 0x605 (guard talk) | run9a @ 248 | VERIFIED_1TO1 |
| S8b: clear 0x7E1, then 0x604, 0x38D | run9a @ 695 / 758 / 760 | VERIFIED_1TO1 |
| S8b: 0x2, 0x38B (event 0x0B in City Hall) | run9a @ 764 / 2863 | VERIFIED_1TO1 |
| m3_19: City Hall → stage 0x0F area 2 hallway → plaza | **no port**: ST0F is not cooked (`build_tutorial_pack.py` has no stage 0x0F), so the request is held with `stage_data_absent` | gap G2 |
| S8c (m3_20): 0x47, 0x3E2 (event 0x62) | run10a @ 3 / 690 | VERIFIED_1TO1 |
| S8d (m3_24): 0x640 | run11a @ 365 | VERIFIED_1TO1 |
| S8d (m3_25): 0x641, then 0x1 with clears of 0x7E1/0x7E8, then 0x47F | run11b @ 420 / 422 / 1490 | VERIFIED_1TO1 |

All four boots were DIAGNOSTIC. Open items:
- event 5 line 8 is dropped (CANDIDATE);
- the dog's talk needs heading 3072 on the 3DS, while the oracle used 1024 (UNKNOWN);
- event 0x0B's camera is not cooked;
- fades are not waited on;
- the Mayor's and Barrell's own callbacks are not ported;
- the 0x642 path is not ported;
- the area-0 EBD 00B rule is CANDIDATE.

### S9: the attack begins

| Oracle | 3DS | Label |
|---|---|---|
| m3_26: 0x17 (event 8 scene 3) | run12a @ 235 | VERIFIED_1TO1 |
| m3_27: 0x604 pulse, pulses of 0x607, 0x6 + 0xB (scene 4) | run12a @ 1927, 3286 / 3608, 3609 | VERIFIED_1TO1 |
| m3_28: 0xF, 0x609-0x60D (ST04, Roll v1) | run12b @ 2 | VERIFIED_1TO1 |
| m3_29: 0x60B / 0x60D, then 0x607 / 0x608 / 0x609 | run12c @ 2009, 3440 | VERIFIED_1TO1 |
| m3_29: 0x9 + 0x38E (event 0x0E scene 1) | run12c @ 3489 | VERIFIED_1TO1 |

All 19 lines of scene 1 play in order. All three boots were DIAGNOSTIC. Open items:
- the ships in scene 4 (family 0x60 class 0x0C) are not ported;
- the ST04 north gate's way to stage 5 area 1 is open (STAGE_LOADING.md S9; gap G8).

### S10: Servbot tank mission

| Oracle | 3DS | Label |
|---|---|---|
| m3_30: 0x605 + 0x610 (first hit, "split up") | **never seen** | UNKNOWN (gap G3) |
| m3_31: blue tank down, no new flag | never run | UNKNOWN |
| m3_32: 0x611 (key picked up) | always preset (stage5_s11.flags) | UNKNOWN |

Ported on the host and wired into the runtime (356269b..77bc91a): tank class 0x1C, the
riders (class 0x1A), the key pass, the riders' gunfire (class-46 bullets), and the key
object (0x801228EC). None of it has run in Azahar. CANDIDATE stand-ins:
- the riders and the key are not drawn;
- rider behaviours 4, 5 and 6 are unread (6 maps to 1);
- the receiver's +0xCA = 16 is a guess;
- bullet spread and life are simplified.

Retry on death returns to the mission start in the oracle (main phase 09xx). On the
3DS it returns to the title (gap G6).

### S11: first Tron Bonne fight (start)

| Oracle (m3_31 → m3_32) | 3DS (run13b, run13e, run13i) | Label |
|---|---|---|
| 0x52D + 0x620 (scene 2) | run13b @ 3878 (both) | VERIFIED_1TO1 |
| 0x621 | run13b @ 3879 | VERIFIED_1TO1 |
| 0x386 (event 6 end) | run13b @ 7866 | VERIFIED_1TO1 |
| mech: EBD 01c, (1024,-1,8448), life 4096, flags 0x19E, zones 1/1 | run13b, equal to m3_32 | VERIFIED_1TO1 |
| fight outcome | the oracle never won (UNKNOWN). 3DS run13e: the mech is defeated at 11608 → 0x660, then flag 0x59 (89) at 11609 | CANDIDATE |
| player damage | run13i: 4 per bullet hit, 80 → 0 in 20 hits, game over @ 10305 | SOURCE_BACKED_PARTIAL |

What is not ported or only stood in:
- the ground wave does no player damage;
- shots and effects are drawn as markers;
- Tron's cockpit (class 9) is not spawned;
- the boss gauge is not shown (the mech's life uses the target gauge, CANDIDATE);
- the floor test is replaced by y >= -1;
- event 7 after 0x660/0x59 is post-1.0 and not ported, so a win has no defined 1.0 ending.

The note "0x52D not set" in s10_tank_map.md is out of date: run13b sets it with 0x620.

## Gaps, ranked by how much they block calling 1.0 complete

| # | Gap | Evidence | Label |
|---|---|---|---|
| G1 | **No uninterrupted New Game → Tron run.** S5-S11 were checked only from DIAGNOSTIC stage boots with oracle flag presets, or from route segments. The longest continuous 3DS segment is ST02 boot → ST04 entry (reg_s4gate). The kept normal-start runs (go_check, det_run, roll_run) never get past the tutorial boss. The only normal-boot boss win is the 2026-11-13 run. | traces listed above | open (M1 and M3 acceptance) |
| G2 | **Stage 0x0F (City Hall hallway, police station, bank) has no port.** Leaving City Hall goes stage 6 area 1 → ST0F area 2 → plaza (oracle m3_19, stage 15 area 2). The 3DS holds that request (`stage_data_absent`), so S8b → S8c cannot be played through. | build_tutorial_pack.py stage list; main.cpp stage request | missing |
| G3 | **The S10 tank fight has never run on the 3DS.** Tanks, riders, key pass and bullets exist in code only. Oracle flags 0x605/0x610 never appear in a trace, and 0x611 is always preset. | run13a-i all preset 0x611 | UNKNOWN |
| G4 | **Temp flags 0x600-0x6FF are carried across stage loads.** `apply_stage_load` copies every flag. The oracle clears the stage-local flags: m3_05→06 clears 0x605/0x606, m3_11→12 clears 0x619-0x620, m3_15→16 clears 0x609-0x615, m3_25→26 clears 0x640/0x641. reg_s4gate keeps 0x605/0x606/0x60A after the ST04 load. Risk: ST06's area 0 starts event 0x0D on 0x605, so a 0x605 left over from ST03 could skip the guard talk. Diagnostic boots hide this because every boot starts from a clean preset. | code + reg_s4gate | CANDIDATE (likely bug) |
| G5 | **The New Game baseline flags are never set.** The oracle has these at Area 1 control: 0x1FE, 0x381, 0x38A, 0x3C7, 0x4C0, 0x527, 0x58A-0x58F, 0x5A3, 0x5A4, 0x5C0. No port code sets them. Every diagnostic flag file presets them, so their readers have never been exercised without them. | OPENING_EVENT1.md, m3_00 | UNKNOWN impact |
| G6 | **Save/continue progression.** The title's CONTINUE is unported (it returns to the title); `load_l3save` is never called in the 3DS build; the save screen's load mode (sub 6) is not ported. Game over always returns to the title (correct for the tutorial). The oracle's in-mission death returns to the mission start instead. | main.cpp `frontend_unported`; run13i | missing |
| G7 | **M1 release items.** Death → game over → title works (det_run 3107-3212). The normal-start route reaches the boss, but the diagnostic autoplay does not win the fight (the outcome varies between runs). Three Azahar runs on 2026-12-12 (route `opening_tutorial_boss.txt`): c7ba071, all 80 HP lost in the trap room, boss at 688; 1e75a3b, 0 HP lost in the trap room, then the boss slam line took all 80 HP with the boss at 688; 71be8be, all 80 HP lost in the trap room again, boss at 736. Autoplay fixes: 87844de (turn direction learned from the heading), 1e75a3b (trap-room sidestep), 71be8be (slam slide judged over 18 frames). The real check is the user's hardware play of the tutorial (pass-20261212-hw3ds). For continuous runs from ST02, `autoplay/stage2_post_tutorial.flags` is the oracle's flag set in save m3_00 (ST02 event 4, life 80/80); make a CONTINUE save with `l3make_save_block option.l3ex save_01516_slot1.blk 2 0 0 0 0 0 80 stage2_post_tutorial.flags`. That save has not been loaded in Azahar yet (the run hit a full disk). The ST05 game-over jingle/120-frame wait is left to S6. | traces | open: autoplay boss win not reached (variance); CANDIDATE |
| G8 | **Untraced transitions** (each step was booted directly instead): ST04 north gate → ST05 area 1 during the attack (listed as open); ST04 → ST05 area 0 with the Citizen's Card (S8a); ST05 → ST06 plaza (S8b); ST05 → ST04 → ST03 area 2 (S9); the S5 approach to the man's ledge. | STAGE_LOADING.md | UNKNOWN **Azahar 2026-12 (pass-20261210-165329, branch claude/gaps-8-1):** R3 ST05 -> ST04 -> ST03 area 2 -> north gate -> ST05 area 1 PASS (m3_29); R1 ST04 -> ST05 area 0 -> ST06 plaza, guard talk, City Hall -> ST0F area 2 (-896,-1,240) heading 0 -> plaza 0x3E2 PASS; R4 the man's ledge (needs a jump; boot flags stage9_s5_r4.flags), ST09 -> ST03 -> ST04 PASS; R2 ST06 -> ST05 and Tron 0x640 PASS, dog talk by route NOT reached (dog moves; see autoplay/g8_transitions.md). Fixed: 56a024b (ST04 door area setup). | traces | VERIFIED_1TO1 transitions except the R2 dog approach |
| G9 | **S11 outcome.** The oracle has no win, so 0x660 and the defeat path are source-backed only. There is no route that dodges and wins with damage on. The ground wave does no damage, Tron's cockpit and the boss gauge are missing, and nothing defines the end of 1.0 after flag 0x59. | run13e/i | CANDIDATE |
| G10 | **Junk shop reward chain** (set 6, messages 186-194: 0x22, 0x24, 0x558, 0x2F3, 0x5D8). 2026-12-10: 0x5D8 is the flag setter's mirror of 0x558 (`set_story_flag` now does it); slice `stage4_s6_junk` runs the chain without presets. See GAPS_10_11_12.md. | stage3_s6.flags | see GAPS_10_11_12.md |
| G11 | **Known small flag/line gaps** (2026-12-10: event 5 line 8 fixed, dog heading and 0x61E and 0x609/0x60A resolved, 0x383/0x382 host-tested, 0xC17 not ported by design; GAPS_10_11_12.md): S8a 0x61E (timing-dependent); S8d event 5 line 8 dropped; S8d heading for the dog talk; tutorial 0xC17 clear and 0x383/0x382 never traced; S5 call-out flags 0x609/0x60A not traced. | above | CANDIDATE |
| G12 | **Door-bit differences** (2026-12-10: ST05 cooked 14 of 16 lock rows, fixed; ST0C/ST04 carry-over was G4; GAPS_10_11_12.md): ST0C and ST04 keep 0x7E4/0x7E8, which the oracle clears (m3_03, m3_06). At the fight the 3DS lacks 0x7E1/0x7E8 (and 0x7E4/0x7E6, partly a boot artefact) and has 0x7C2. No story door is known to be affected. | reg_s2guard, reg_s4gate, run13i vs m3_32 | CANDIDATE |
| G13 | **Missing presentation:** Roll's workshop interior; the S9 ships; the kids' scene camera; event 0x0B camera; fades not waited on; the riders, key and mech shots drawn as markers or not at all; C0/04 variants 1-3 hold after one update (mirror palette words unknown); README's render items (actor shading, tutorial framing). | notes | CANDIDATE |
| G14 | **Not needed for the story but in the 1.0 path:** shop buy/sell (host only); special-weapon firing (Splash Mine; right-arm animations not cooked); flavour rooms in ST0F; the library (ST05 area 2) is unchecked. The function coverage audit (2026-12-03) predates the ST05/ST06 ports and needs a rerun. | SHOP_MENU.md, FUNCTION_COVERAGE.md | SOURCE_BACKED_PARTIAL / missing |

## Recommended order to close 1.0

1. G4 (clear temp flags on stage load, as the oracle does) and G5 (New Game baseline
   flags). Both are cheap and both affect any continuous run.
2. G2: cook and load stage 0x0F (at least area 2, the hallway).
3. G3: an Azahar route through the S10 tank fight, compared with m3_29 → m3_32.
4. G8, then G1: one uninterrupted Old-3DS-mode run from New Game to the fight, compared
   with the m3_* chain. Then a real Old 3DS run (PROCESS rule 7).
5. G6/G7: CONTINUE from a save, mission retry, and the M1 normal-start win.
