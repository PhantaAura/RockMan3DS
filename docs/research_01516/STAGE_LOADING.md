# Stage loading beyond ST00 (stage loading v1)

Branch `claude/stage-loading-9d47ea` (based on `claude/tutorial-boss-4a9127`,
which carries ST00 events 3 and 2). First non-ST00 stage: **ST02**, the stage
ST00 event 2 requests after the tutorial boss.

## The request (SOURCE_BACKED_PARTIAL)

ST00 event 2 (`0x8010194C`) ends at fade-busy 0 with the transition lanes
`0x800C356C = 2`, `356E = 2` (stage), `356F = 0` (area), `3560..3565 = 0`,
`356A = 0`, `356D = 0`, `3570/3571 = 0xFF` (AREA3_BOSS_SOURCE_SLICE.md).
The stage loader then reloads the overlay, map and area set; `0x800C1B60` /
`0x800C1B61` become 2 / 0, and the player is spawned through `0x80015EE8`
at the lanes: **(0,0,0), heading 0**. The ST02 area setup (`0x801000B0`,
below) writes no player field, so that is the arrival until ST02 event 4
(poll `0x600`, the Flutter flight) takes over. Oracle comparison of the
arrival frame is still pending: the shared oracle was in use by another
session during this work (it was in stage 3). The in-game main phase
`0x800C1B10/11 = 03 02` is observed (M3_ROADMAP.md); the intermediate
load phases are UNKNOWN and not modelled.

What survives the load (globals the loader does not touch): story flags,
life `+0x6E/+0xB0`, the frame count and the statistics selector.

## ST02 area setup tables (VERIFIED from the overlay's instructions)

`R3_ST02.BIN` (load `0x80100000`) has the same area setup shape as ST00's
`0x8010038C`, at `0x801000B0`, indexed by the signed area byte `0x800C1B61`
(no bound check):

| Table | ST00 | ST02 |
|---|---|---|
| resource → `0x80022FD4` | `0x8011A6F0` | `0x801068E0` |
| object list → `0x8002EA50` | `0x8011AB3C` | `0x80106940` |
| aux list → `0x1F800050` | `0x8011AC40` | `0x80106968` |
| 40-byte setup blob | `0x8011AC54` | `0x80106978` |
| selector (*8 into seeds, `0x800371A0`) | `0x8011ADE4` | `0x80106C18` |
| seed table | `0x8011AD1C` | `0x80106A18` |
| `0x8005DC10` argument | per area (`0x8011A0FC`) | 0 |

Each ST02 table has **four** rows (word 5 ends it: `0xFF`, `0xFFFF`,
`0x40600`); selectors are 0/0x10/0x20/0x30. All four object lists are empty
(ST02 is a scene stage; its cast comes from event 4), and all areas share one
empty aux list and one resource block. Event 4 visits area byte 3, which has
no `ST02_03.BIN`; the pack cooks area 3 from `ST02.BIN` (CANDIDATE).

## What the port does

- `src/flow/st00_flow.cpp`: `parse_stage_flow_us(payload, StageFlowAddresses)`
  with `stage_flow_addresses_us(0|2)`; L3SF carries 1..5 areas.
- `tools/build_tutorial_pack.py`: `EXTRA_STAGES` (one entry per stage) cooks
  map, render, map init, flow, per-area EBD and the terrain/player/actor
  material caches into `legends3ds/tutorial/stages/stNN/`.
- `source_stage_load.h`, `RuntimeSession::source_stage_request()`,
  `make_stage_carry()`, `apply_stage_load()`.
- `platform/3ds/source/main.cpp`: on a stage request the loop exits, the
  stage's resources are released, and the boot block reruns for the new stage
  (`stage_path()`), with the ST00-only owners (event tables, opening, title,
  triggers, messages, music, spawn catalog, negative materials) left unbound.

## Missing in ST02

Event 4 and its `0x600` poll (the whole visible content of the stage: the
Flutter, sea and crash), the ST02 BG sky (`ST02BG*.TIM`), the stage's
negative-material table, music/SFX, and the request to stage 3 area 1.
Without event 4 the player stands at (0,0,0) with control; the original
never gives control in ST02.

## Azahar evidence (2026-11-15, run 11)

Diagnostic boot (Area 3 boss spawn; the tutorial is skipped), then the real
post-win chain: 0x606 at frame 629, event 3 -> Area 4 at 1617, event 2 ->
stage request at 4419 (stage 2, area 0, lanes (0,0,0), heading 0), ST00
unloaded, ST02 loaded, `apply_stage_load` applied (area 0, (0,0,0), HP 20).
Terrain faces are drawn (743 at frame 4680). Mega Man then free-falls: ST02
area 0 has no floor for a standing player (y wraps through int16). Found on
the way: the fade budget byte 0x1F800001 = 2 (stage initialization,
0x8001201C/0x80013440) was only rebound on an area change, so fade 10 held
at its endpoint after any direct boot; now bound at boot.

ST02 event 4 cooks with `tools/cook_cutscene.py --event 4 --stage 2`
(MAX_RECORDS raised to 256): handler 0x80101CC0, phase table 0x80100004
(7), timeline 0x8010738C (37 records), camera 0x80106C30 (446 words), spawns
0x80107328..0x80107378 (5), XA 0x20000004, and 12 area requests from its
callbacks (areas 0/1/2/3). The handler has event 2's shape: player-ready
wait, XA, CD wait, 20-tick countdown, fade 2, constructor 0x80101B2C,
timeline until fade 10.

## ST02 event 4 records and area cuts (SOURCE_BACKED_PARTIAL)

The 36 record callbacks (0x80100450..0x801019DC) are ported in
`source_st00_post_win.cpp` (`run_st02_event4_callback`; the ST02 overlay
loads at 0x80100000 like ST00's, so 0x801014BC exists in both event 2 and
event 4 and the callbacks dispatch by event). Ported: the slot commands
(+0 bit 1 drawn, +9/+0x0A state, +0x0C, +0x0D, +0x1C..+0x24 positions,
+0x56 heading, +0x15E), the 0x8002EE90(64, 128) sounds and the area cuts.
Not ported (no native owner): the 0x800BBA90.. / 0x800BBC88.. globals, the
0x8010A5D4 object (+0x0D, +0x1E), the 0x80105884 / 0x80105724 / 0x80104448
effects and the 0x8010A5E0.. overlay bytes.

0x801002C8(area) is an **area cut inside the running event**: 356C = 0xFF,
356E = 2, 356F = area, 3560..3565 = 0, 356A = 0, 356D = 0, 3570 = 3571 = 0xFF.
The main phase (0x800163DC) sends any nonzero 356C to the load subphase 6;
with 356C = 0xFF the loader 0x8001F408 skips 0x8001D440, 0x8001F5E4,
0x8001D888, the 0x3FE sound and 0x80031AA4 (player spawn, music and camera
set-up) but still calls the area's set-up routine, and 0x80022FD4 skips the
area resources while an event runs. The timeline cuts 1, 0, 1, 0, 1, 0, 1,
0, 2, 1, 3, 1 (records 3, 13, 14, 15, 16, 21, 25, 30, 31, 32, 34, 35).

The port keeps the cut as a post-win hand-off with `event_cut()`: the event
waits while it is pending (the load subphase does not tick events), the
loader commit (`commit_source_post_win_transition`) switches the area with
the player and the fade work untouched, and main.cpp skips the music change.
A cut to the current area is kept (the original reloads it; ST02's areas own
no objects; CANDIDATE).

## ST02 event 4 actors: dispatch (VERIFIED from the instructions)

The object update 0x8001E070 takes the family from object byte [1]
(0x8002FE74) and dispatches through the stage's scratch tables, which the
stage init writes (ST02 0x80100054..0x801000A4, ST00 0x80100330..0x80100380):
family 0x40 -> `1F80005C[byte 2][byte 4]`, family 0x20 ->
`1F800058[byte 2][byte 4]` (byte 2 == 0x10 goes to 0x80031824 instead),
0x60 -> `1F800060[byte 2]`, 0xE0 -> `1F80006C[byte 2]`. Byte 2 is the
subtype (spawn record [1]); byte 4 is the variant (spawn record [2]).

| Table | ST00 | ST02 |
|---|---|---|
| 1F800058 (family 0x20) | 0x8011A4D0 | 0x801067A4 |
| 1F80005C (family 0x40) | 0x8011A5B0 | 0x80106844 |
| 1F800060 / 64 / 68 / 6C | 0x8011A5D4 / 0x8011A604 / 0x8011A644 / 0x8011A6CC | 0x80106864 / 0x80106868 / 0x8010688C / 0x801068A8 |

Event 4's five spawns all use variant 4: 40/05 -> 0x80103360,
40/06 -> 0x80103D18, 40/07 -> 0x80104154, 20/0A -> 0x80102888,
20/27 -> 0x80102990, all ST02 overlay code. Correction for ST00
(AREA3_BOSS_SOURCE_SLICE.md "fitted on 40/02"): the class-40 row is chosen
by the subtype and indexed by the variant; ST00 row 5 is
[0, 0x8010D824, 0x8010E500, 0x8010EC54], so event 3's 40/05 with record
[2] = 3 runs 0x8010EC54, and the opening's variant 1 runs 0x8010D824.

## ST02 event 4 actors: 20/0A and 20/27 (SOURCE_BACKED_PARTIAL)

Spawn records 0x80107328: slot 0 = 40/05, 1 = 40/06, 2 = 40/07, 3 = 20/0A
(record [4] = 1), 4 = 20/27 (record [8] = 1, so work +0x0C = 1). 0x8001EAE8
copies record [4] -> work +3, [2] -> +4, [8..11] -> +0x0C..+0x0F.

20/0A (0x80102888, the Flutter seen from outside, slot 3): +8 == 0 runs
0x80101FD8 (0x8002F9C4 null variant, +0x158 = 0x02000200, +0x15C =
0x21080200, +0x78 = 0, pose 0). Then 0x80102830 dispatches +9 through
0x80107504 and steps the sequence (0x80032538) and draws (0x800334C4).

| +9 | Handler / substates (+0x0A) | Effect |
|---|---|---|
| 0 | 0x80102040 | position shorts; an extra sequence step (two per update) |
| 1 | 0x801021D8 / 0x80102080, 0x801020B0, 0x801021D0 | 180 frames of soft-float adds (`__floatsidf`/`__adddf3`/`__fixdfsi`) to +0x1C, +0x44, +0x48, +0x4C; rotation shorts from the accumulators' high halves. Truncation drift leaves rot z at -43 (high half 0xFFFF). |
| 2 | 0x80102278 / 0x80102244, 0x80102258 | +0x24 += 0xFFF36886 every update |
| 3 | 0x80102338 / 0x801022CC, 0x801022F0 | 75 frames heading += 5; 0x8002FEA4(work, 256, 0, 0) every update |
| 4 | 0x80102458 / 0x80102394, 0x801023C0, 0x801023F4 | 45-frame yaw/roll ease; 0x80105724 smoke pair when (1F800002 & 3) == 3 |
| 5 | 0x801026E8 / 0x80102514, 0x80102538, 0x8010262C | climb (+0x24 += 0xA00000, +0x20 += 0xA0000); exhaust triples from count 70 (odd counts), 0x80105C28 at 90, then 50 frames |
| 6 | 0x801027A8 | +0x20 = rsin((int8)+0x0C * 64) * 800 bob |

20/27 (0x80102990, slot 4): +8 through 0x80107520: 0 = 0x801028C8
(rotation 0, +0x15C = 0x42100200), 1 = 0x80102914 (when (int8)+0x0C !=
+0x0D: 0x8002F9C4 with variant +0x0C, pose 0; then +0x0D = +0x0C), 2 =
0x80102970 (0x80031824 release).

Port: `source_st02_event4_actors.{h,cpp}`, run by
`RuntimeSession::update_source_st02_event4_actors` after the event step
(CANDIDATE order); 1F800002 is the frame counter (CANDIDATE phase). Effects
and model/pose requests are reported per update, not drawn yet. 40/05..07
are the next slice.

## ST02 event 4 actors: 40/05, 40/06, 40/07 (SOURCE_BACKED_PARTIAL)

All three resolve their model with a null variant and key their state
changes on byte 0 of the current pose record (`*(+0x98)`); 0x800322A8
stores the request at +0xAC and points +0x98 at that sequence's first
record, and 0x80032488 steps it. A key test therefore sees the record the
previous frame's step landed on.

- 40/05 (slot 0, 0x80103360; runs only when work +3 == 0): init 0x80102D54
  (pose 16, heading 0x800). +9 via 0x80107720: 0 = rise (+0x20 += 0x23333)
  counting frames on key 27 until 4, pose 17, wait key 7, rise 0x30000 until
  key 17; 1..8 = poses 18..25 once; 9 = pose 26, wait key 16, +0x24 +=
  0x268000 until key 24. Then, unless (int8)+0x0D (event 0x80100970 freeze),
  shorts and a step. 0x80102C44 runs the face cues (streams 0x80107644 /
  0x80107688, scripts 0x801075F0 / 0x80107614; not ported).
- 40/06 (slot 1, 0x80103D18): init 0x80103704 (no pose; +0x143 = +0x147 =
  0xFF; face streams 0x80107868 / 0x801078D0). +9 via 0x801079BC: 0/1 =
  pose 1, 2 = pose 7, 3 = key 0 -> pose 2, key 34 -> pose 4, 4 = key 0 ->
  pose 3, key 0 -> pose 1, 5..8 = poses 5..8, 9 = pose 9, key 18, +0x24 +=
  0x2C0000 until key 23. Step unless (int8)+0x0C (event 0x80100D78 freeze).
  Then 0x801035F4 (face) and 0x80103D8C, which writes event slot 4
  (`*(0x800C4C7C)`, the 20/27 prop): +0x0C = 1 and, by +0xAC, +0x58 =
  -0x801079E4[key] (1..3), -0x80107A26[key] (4), 318 (5), -63 (6),
  -0x80107A6C[key] below key 31 else -284 per frame with +0x0C = 0 (7),
  -318 (8), -318 with +0x0C = 0 from key 18 (9). The 20/27 then re-resolves
  its model when +0x0C changed. The table at 0x80107984 has no reference.
- 40/07 (slot 2, 0x80104154; work +3 == 0): init 0x80103F08 (no pose).
  0 = pose 1, 30 frames, then state 1; 1 = pose 2 until key 71, then state 0
  (an idle loop); 2 = pose 3, stepping.

The roll tables are cooked as an event-4 extra (`--extra 801079E4:198`).
The runtime binds no class-40 sequence data yet, so these actors' key tests
report SequenceUnavailable and wait; the drawing slice supplies it.

### Class-40 sequence binding (SOURCE_BACKED_PARTIAL)

0x800322A8(work, request, b) stores the request at +0xAC, +0x94 = the
request's sequence (+0x90 table), +0x98 = +0x94 + 8b, +0xA4 = that
record's first word; 0x80032488 counts +0xA5 down and at zero follows
record byte 3 (>= 0 next, -1 replay, else record & 0x7F), reloading +0xA4.
The port's `actor_sequence_step` implements this; `St02ActorBankSequence`
runs it over `decode_ebd_scene_actor40_animation_bank` for the first
(0x40, subtype) row of the stage EBD (0x8002F9C4, null variant), with the
requests the handlers issue. In the cooked ST02_01.EBD (same for every area):
40/05 = row 1 (18 parts), 40/06 = row 2 (18), 40/07 = row 3 (13), 20/0A =
row 4, 20/27 = rows 5 and 6 (its two variants); all 23 requests decode
(about 297 KB with poses). The keys match the handlers: 40/05 request 16
loops on key 27, 40/06 request 3 counts 34 down to 0, 40/07 request 2
reaches 71.

### Drawing the event-4 actors (CANDIDATE presentation)

Each slot's model is the 0x8002F9C4 row (first match; 20/27's +0x0C picks
the first or second row, CANDIDATE order) decoded once with its pose bank:
class 40 as scene actors with the handlers' requests, class 20 with request
0 (0x800322A8(work, 0, 0), then 0x80032538 steps under 0x80032488's rules).
The draw list takes live slots whose +0 bit 1 is set, the pose record the
slot's cursor points at, and the float 0x80033598 hierarchy of
`build_source_scene_actor40_pose_matrices` with RotMatrix(+0x54) in place
of yaw alone and the +0x158/+0x15C Q12 scale (0x0200 = 1/8 for all five).
The 3DS renderer draws them through the area actor material cache.

On the cooked ST02_01.EBD: 40/05 18 parts, about 139 units tall; 40/06 18
parts, 157; 40/07 13 parts, 155; 20/0A 2 parts, 1920 (the ship); 20/27 2
parts, 79 per variant; 352 KB for all six models (768 KB budget). Shading,
GTE rounding, OT order and the face UV channels are not covered; nothing
has been seen on hardware yet.

## ST03 area 1 and event 8 (VERIFIED from the instructions unless marked)

**Start.** ST03 area 1's set-up 0x80100990 (state byte +4) tests story
flags with 0x8001DA58: flag 12 -> object set 5; 14 -> set 4; 13 -> set 3;
0 -> set 2; 4 -> set 1; 3 -> set 0; none of them (the first arrival) ->
set 0, then 0x8001DDE4(8) with event +4 = 0 (scene 0). Object sets
(0x80103AB0(n)): table 0x80116578 + 8n = {count, records}; each 20-byte
record goes through 0x8001EAE8 and its object pointer is kept at
0x8011CB30 + 4 * record[0], with a bitmask at 0x8011536C. 0x80103BA0
releases the current set (family 0x20: +8 = 2; family 0x60: own path).

**Event 8** (handler 0x80101D18) runs one of five scenes by event +4
(table 0x80115370: 0x80101D54, 0x80102224, 0x8010263C, 0x80103578,
0x80102DBC), each a state machine on +6. Each scene has its own
timelines and camera programs (cook_cutscene: six timelines, every record
calling 0x80103A88 = 0x8001EC0C camera step + 0x8001F070 timeline step).
Records with duration 0xFFFF hold; the scene moves past them with
0x8001F158 (unconditional next record: +0xA4 += 8, +8/+9 from the new
record with the same counter resets as 0x8001F070, +0x10 = 0).
0x8001F1DC zeroes +8, +9, +0x10, +0x18, +0x1C.

**Scene 0** (the crash site, 0x80101D54, states via 0x80100004):
- 0: next. 1: when 0x80042238(player) is ready: 0x8001F1DC,
  0x8001E6C0(0, 0, 0), camera program 0x80115FC4, timeline 0x80115FB4;
  falls into 2.
- 2: player +8 = 3, +9 = 1 (walk to target), target 16.16 at +0x428 =
  (-4584, -1, 1431), shorts via 0x80030150 into +0x438, +0x440..+0x444 =
  0, +0x448 = 48, +0xBD |= 0x10; scene object 0 (0x8011CB30): +4 = 2,
  +8 = 0, heading 3703; object 1 (0x8011CB34): +4 = 1, +8 = 0, heading
  3790.
- 3: waits for the main-loop subphase byte 0x800C1B11 == 2; +7 = 1;
  0x8001F1DC, 0x8001E6C0(0, 0, 0), camera 0x80116034, timeline 0x8011600C;
  falls into 4.
- 4: when the current record's byte 1 (event +9) is 1: target again,
  heading +0x442 = 1255, countdown +0x0C = 15.
- 5: countdown below 0: message block 1 (0x80053A08(0, 1)); object 1
  +9 = 3, +0x0A = 0.
- 6..8 (fall through while the slot-0 window flag 0x80098A58 &
  0x08000000 is clear; opening a message sets it at once, so one message
  per frame): message 2 with object 0 +9 = 1, object 1 +9 = 0; next record
  and message 3 with object 0 +9 = 0, object 1 +9 = 3; next record with
  object 1 +9 = 4.
- At the timeline's end record (byte 0 == 0xFF): message 4; then once the
  window closes, countdown 8; at zero: 0x80042314(player) release, event
  +0 = 0, 0x8009395C = 1, flag 3 (0x8001DA8C), release the set
  (0x80103BA0) and spawn set 0.
- Every frame from state 2 the current record's callback runs; in states
  3..10 Start (0x8001DE84) skips: 0x80053A30, 0x80063BA8, 0x8001D494(0,
  1, 0), 0x8001B314, 0x8001A008(264, 0, 0), flag 10, state 11 with
  countdown 1, and the player target is placed again.

The roadmap's oracle run (M3_ROADMAP.md S1) matches: control at
(-4584, -1, 1431), flags 0x0A then 0x03. Area 1's messages are
`..\mess\st03_00.msg` inside ST03_00.BIN, cooked as the stage's
`messages/area_01.l3msg`. Scenes 1..4 (police car, Inspector, ...) and the
ST03 scene objects' handlers are not read yet.

**No walk (VERIFIED_1TO1, oracle from `m3_00_stage2_event4`).** The player
is not walked to the target: two frames after event 8 starts, player state
is 3/2 with the pose already at (-4584, -1, 1431) (heading 0), because
state 3 (0x80041B8C) copies the targets +0x438/+0x428/+0x440 into the pose
every frame. Heading becomes 1255 when state 4 ends; after the event ends
the player returns to state 1/0. The port now writes the same targets and
state 3/1 and lets the ported state 3 move the pose (no direct pose write).

## Recomp comparison: ST02 event 4 → ST03 event 8 (PROCESS rule 4)

Oracle: `m3_00_stage2_event4` loaded into slot 10, `tools/compare_recomp_3ds.py`
(now also snapshotting flags 0x000..0x3FF at 0x800BE378), Circle taps to
advance messages, no Start skip. 3DS: run21 (f4e5687) and the run after
this change; the 3DS trace now logs story flags 0x000..0x9FF. A flag write
trace (`wtrace_arm 0x800BE378..0x800BE4B8`) named each writer:

| Oracle frame | Flag | Writer | Port before | Port now |
|---|---|---|---|---|
| event 4 end | clear 0x600 | ST02 event 4 (0x80101F8C) | yes | yes |
| event 4 end | set 0x384 | dispatcher 0x8001D9F0: event +0 went 0, so 0x380 + event id | missing | set (also 0x383/0x382 for ST00 events 3/2) |
| ST03 load | set 0x7E1, 0x7E2, 0x7E4, 0x7E8 | ST03 stage init 0x801007B4 → 0x8001E4C4 → 0x8001E460 (door list 0x801152E4, states 0x801152EC + 8 × byte 0x800C1B62, overrides by flags 2 / 14 / 0) | yes | yes (run36) |
| ST03 load + 1 | set 0x1FF | area-enter table 0x80115124[area] (area 1: 0x80101778; door locks there need flag 0x235) via 0x8010089C | yes | yes (run36) |
| event 8, message 4 | set 0x0A | message opcode 0x9A (0x800553A8; 0x9B clears, 0x800553F0) inside the scene's message | missing | set |
| event 8 end | set 0x03 | scene 0 state 11 (0x80102110) | yes | yes |
| event 8 end | set 0x388 | dispatcher 0x8001D9F0 (0x380 + 8) | missing | set |

Oracle frames (ring frames from the slot-10 load): 0x384 / 0x600 at 1870,
door locks 2167, 0x1FF 2168, 0x0A 4103, 0x03 + 0x388 4746. Message opcode
0x9A is the table entry 0x8008AB84 (base 0x8008AB1C, op − 0x80); the draw
table 0x8008ACC4 skips 0x9A/0x9B as 3 bytes (0x80054324), as the port's
message cursor already does.

**3DS result (run29, 7304def, Azahar):** `compare_recomp_3ds.py` reports
order matches; the port sets 0x384 with 0x600's clear (frame 4392), 0x0A
during message 4 (5325), 0x03 and 0x388 together at the end (5657). Only
the door locks 0x7E1/0x7E2/0x7E4/0x7E8 and 0x1FF are missing (doors
slice). The player reaches (-4584, -1, 1431) by frame 4396, within 2–3
frames of event 8 starting (4393), with no game over.

## ST03 trigger box and event 8 scene 1 (police car)

**Area 1 set-up state machine (0x80100990, byte +4, every frame).**
- 0: the first pass (object set by flags 12 / 14 / 13 / 0 / 4 / 3);
  +4 = 255 for 12, 14, 13, 0; 2 for 4; 1 for 3 or none (none also starts
  scene 0). 0x80101918(1) after 14 / 13, (0) after 0 / 4 / 3 / none; not
  ported (reported).
- 1 (0x80100ADC, the trigger box): needs flag 3; flag 4 moves on to 2;
  with 0x605 clear, the player cell (raw x / z >> 9) minus box origin
  (0x80114F2C: -5, 11), unsigned, below the size (2, 2) - x -2560..-1536,
  z 5632..6656 - sets 0x605 and starts event 8 scene 1.
- 2 (0x80100B90): flag 0 moves on to 3; otherwise flag 0x604 is cleared
  and event 8 scene 2 starts (the Inspector talk).
- The byte restarting at 0 on each area-1 entry is CANDIDATE.

**Scene 1 (0x80102224, states via 0x80100034).**
- 0/1: 0x80042238; byte 7 = 10, state 2; player +8 = 3, +9 = 1,
  +0xBD |= 0x10, targets = the current pose, +0x448 = 48.
- 2: byte 7 counts down; then waits until player +0x16 equals
  0x80048E6C(player); then 0x80031BEC(pose, (-2240, 7000) from 0x801164DC,
  heading, 32): a non-zero delta adds to +0x442 with +0x448 = 13; zero
  gives +0x448 = 48, message 31, state 3.
- 3: when the window closes: 0x8001A008(270), 0x8001F1DC, 0x8001E6C0,
  camera 0x80116164, timeline 0x8011614C, target (-2496, -1, 5065) with
  heading 2240, police object *(0x8011CB3C): +9 = 1, +0x0A = 0, +0x56 =
  1536; byte 7 = 10, state 4.
- 4: while the record's byte 1 is 1, byte 7 counts down, then +0x442 += 32
  per frame; at the end record message 32, state 5. The record callback
  runs only in state 4.
- 5: when the window closes: state 7, +0x442 = 0, 0x8009395C = 1, flag 4,
  0x80103BA0, 0x80103AB0(1). 6 (Start path): the same without 0x8009395C.
  7: event +0 = 0, 0x80042314. Start in states 2..5 goes to 6 (from 2..3)
  or 5 (from 4..5) and places the target (-2496, -1, 5065).

**Oracle (VERIFIED_1TO1, `m3_01_st03_crash_control`, an oracle-only position
write just outside the box, then walking in):** 0x605 and scene 1 start on
entering; byte 7 counts 10 → 0; the player turns +32 per frame with
animation 13 from 1255 to 2129, then message 31; state 4 places the player
at (-2496, -1, 5065) heading 2240 and the police car (+9 = 1) drives in;
heading +32 per frame after the countdown; state 5 → 7 with heading 0,
flag 4 and a new object set; the player returns to state 1/0. The port's
scene 1 follows the same steps (host test). The police car's own handler
(its drive) belongs to the ST03 scene objects, not ported yet; the port's
floor check for state 2 uses its floor query (CANDIDATE mapping).

## ST03 scene objects (research, 2026-11-17)

**Object sets.** 0x80103AB0(n) reads {count, records} at 0x80116578 + 8n,
clears the mask 0x8011536C, and for each 20-byte record calls 0x8001EAE8,
stores the slot's work pointer (0x800C4C6C[slot]) in 0x8011CB30[slot],
clears +6 bit 0x20 and sets mask bit 0x80000000 >> slot. 0x80103BA0
releases every masked slot (by family: 0x8002FE74 class lookup ...).
Record: [0] slot, [1] class, [2] sub (+4), [3] family (0x20 / 0x40 /
0x60 / 0xE0), [4] (+3), [8..11] (+0x0C..+0x0F), [12..17] position,
[18..19] heading.
- Set 0 (crash site, 0x801154B0): Roll 0x05 (-5040, -1, 1500), Barrell
  0x25 (-4896, -1, 1538, heading 0x0C00), Data 0x11 (-5196, -1, 1269),
  slot 3 class 0x0E family 0x60 (479, -1, 7990, heading 0x0600) - the
  police car scene 1 drives.
- Set 1 (police arrived, 0x80115500): Roll, Barrell (sub 1, +3 = 1),
  Data, Inspector 0x26, officer 0x24, police car 0x0E at (-2346, -1, 2510).
- Sets 2..4: Roll + Data / Roll alone (+0x0C 0x43 / 0x45); set 5 empty;
  sets 6 and 7 are other areas' casts.

**Class dispatch.** The stage init 0x801004BC sets hook 0x1F800058 =
0x80114350 (family 0x20) and 0x1F80005C = 0x801144E4 (family 0x40).
Family-0x20 class table entries point at per-class tables indexed by +3;
variant 0 of Roll, Barrell, Data, the Inspector and the officer is the
same 0x80107B84: ST03's generic NPC. Barrell variant 1 is 0x8010D0F4.

**Generic NPC 0x80107B84** dispatches on +8 (0x80116E28):
- 0 (0x80107BC0, init): drawn bit, model 0x8002F9C4, scale +0x158/+0x15C
  by class (0x26: 471; 0x24/0x30/0x42/0x53/0x5C/0x44: 538; 0x5E: 448/512,
  384; else 512), +0x15E = 0x4210; block +0x348: +0x348 = 2, +0x350 = 0,
  +0x352 = heading, +0x354 = position, +0x368 = 10000 if +0x0D & 0x10
  else 5000; +0x10 = 0x80116E1C; +8 = 1, +9 = +0x0D & 7; animation
  request 0; then state 1 at once.
- 1 (0x80107D80, tick): when 0x8010A4EC (the player within a square of
  half-size +0x368 around the NPC) passes: previous pose; talk handler
  0x8010A344 when +0x348 & 2; behaviour 0x80116E34[+9]; floor 0x80048E6C
  unless +0x0D & 0x20; animation request on change else 0x80032488;
  shadow 0x8002C8CC (params 0x801168CC + class * 12); 0x80051B68(work,
  +0x348 & 2 ? 1 : 3, -1, 0).
- 2 (0x80107F3C): 0x80031824 (release).
- Behaviours (+9): 0x80107F5C, 0x80108100, 0x801087EC, 0x80108E28,
  0x8010940C, 0x801097F4, 0x80109AB4, 0x80109CF8. Roll and Barrell start
  with 1 (+0x0D 0x21 / 0x01), Data with 0.
Not read yet: the behaviours, 0x8010A344 / 0x80051B68 (talk), family 0x60
(the police car).

**Port (slice A, run31 on Azahar, 3be2aad).** Object sets spawn from the
cooked tables; the generic NPC's init, tick, range check and behaviour 0
run; NPCs draw through the ST02 scene-actor path. With the DIAGNOSTIC route
`stage2_to_police.txt` (stage-2 boot, then steering into the trigger box):
set 0 at the crash site draws Roll, Barrell and Data (slots 0..2; the
police car slot 3 is family 0x60, not handled); the route enters the box
at (-2191, -1, 5662), frame 13795: 0x605, scene 1 runs in-game (target
(-2496, -1, 5065)), flag 4 at 14052 and set 1 spawns (slots 0..5 live;
Roll, Data, Inspector, officer drawn; Barrell variant 1 0x8010D0F4 and the
police car not handled). No game over. Still unported: behaviours 1..7
(Roll and Barrell use 1, a wander loop: random choice table 0x80116ED4 by
+0x0D & 0x30, move 0x8002FEA4 at speed 0x8010A49C, stop near the player),
talk, shadows, family 0x60.

### Shared NPC talk (Azahar run32, pass-20261117-085444)

The generic NPC's talk path is ported as a shared system, not a scene special
case. The action check 0x800411DC gets every checkable ST03 object as a
candidate (box 0x80116E1C). When it picks one, the talk hook 0x8010A344
switches the NPC to behaviour 4 (0x8010940C: turn to the player, talk, turn
back), and the talk starter 0x80063BC8 opens the NPC's message (+0x0C).
SOURCE_BACKED_PARTIAL: the player talk pose 16 and the talk behaviours of
Data (7) and classes 52/73 are still reported, not run.

Run32 used route `stage2_police_talk.txt` (DIAGNOSTIC). Results:
- A talk with a set-0 NPC (block 4) at frame 5426–5769.
- Flag 4 (scene 1) at frame 14110.
- The Inspector's talk (block 42 = his +0x0C 0x2A) opened at frame 16644 and closed at 16817.
- Set 1 had 6 live objects and 4 drawn. There was no game over.

## ST03 event 8 scene 2 (the Inspector talk) and its objects

**Oracle (m3_04, Barrell checked by an oracle-only position write, frames 1081..4859).**
- Checking Barrell (set 1, variant 1, behaviour 5) sets 0x604, and the set-up state 2 starts scene 2.
- State 2 respawns set 1 and writes +4 = 1, +8 = 0 to the Inspector, the officer and Barrell. Byte 4 is the variant, so the Inspector and the officer re-init as their variant-1 objects (0x8010D968, 0x8010C66C).
- The Inspector walks to (-2972, -1, 1366), ends facing 551 and sets 0x606. Messages 47, 49 and 51 follow.
- Barrell and the officer walk to the car. The car drives off on path B to (449, -1, 8040).
- Flag 0 is set at the end.

**Port.**
- Generic behaviour 1 (walk) is ported.
- The shared variant-1 scene NPC covers Barrell, the Inspector and the officer.
- The police car's logic is ported (0x801104C0: idle restart, path A/B waypoint drive). Its mesh is not drawn because there is no family-0x60 decoder yet. Its dust is not ported.
- Scene 2 states 0..12 and the Start skip are ported.
- CANDIDATE:
  - an object's id (+1) is family | slot;
  - 0x80051B68 kind 3 with a box counts as a check candidate;
  - the focus camera 0x80039FFC is reported and never busy;
  - the player hide (+0 bit 1) is not read by the port's draw;
  - the sounds 266 / 268 / 269 are not played.

**3DS result (run34, a7cd490, pass-20261117-131001, route stage2_barrell_scene2.txt, DIAGNOSTIC):**
- Scene 1: the car drives path A, (479, 7990) to (-2194, 3527) in 137 frames; flag 4 at frame 15152.
- Barrell checked at frame 18467: 0x604 is set, then cleared, and scene 2 starts.
- State 2: variant 1 for slots 1, 3 and 4.
- The Inspector's walk ends at (-2972, -1, 1366) facing 551 (equal to the oracle), with 0x606 at 18962.
- States 5..10 run through messages 47 / 49 / 51, the countdown and the car drive. The player is placed at (-2601, -1, 1108).
- Flag 0 at frame 19879, then the event ends. No game over.

## Visual gaps (one batch before the 1.0 compare; taken by the tutorial-boss session, 2026-11-17)

Logic runs and matches the oracle; only the look is missing:
- The police car's mesh (no family-0x60 mesh decoder) and its dust (0x80031618 x4 every 4th frame, particle class 131, offsets 0x801172CC).
- The focus camera 0x80039FFC / 0x8003A13C / 0x80039E50 (scene 2 states 0..2): reported, never busy.
- Player hide (+0 bit 1, +0xBD bit 0x40) during scene 2 states 0..3: written, not read by the port's player draw.
- NPC sounds: 266 (officer), 268 (Inspector), 269 (Barrell) on +0xA6 == 1 while walking.

## Door locks (run36, a8d442e, pass-20261117-144348)

Ported the shared 0x8001E4C4 / 0x8001E460 lock helper, ST03's stage init 0x801007B4 (row 0x800C1B62 of 0x801152EC, flag 2 / 14 / 0 overrides) and the area-enter gate 0x8010089C (0x1FF, cleared by the area loader 0x8001F554; it runs from the frame after the load).
`compare_recomp_3ds.py` against the ST02 -> ST03 oracle log: all 9 oracle flags set, order matches, 0x1FF one frame after the locks as on the oracle.
Scene 2 still ends with flag 0 (frame 20351), no game over.
CANDIDATE: 0x800C1B62 and block 0x800989F8 +4 read 0.

## ST03 areas 0/2 and walk-through exits (run39, f600b7d, pass-20261117-154233)

- **Containers:** areas 0, 1 and 2 share ST03_00.BIN (ST03_00A.EBD, st03_00.msg) and ST03.BIN's map quartet. Oracle 0x8016C000 matches in m3_01 / m3_02 / m3_13 / m3_26.
- **Field exits** are door event type 1 (0x80050CB8 -> 0x80051360):
  - the sample must equal the record's hw4..6;
  - it writes 356C = 0xFF and the spawn = hw8/hw10 plus the player's offset from the sample;
  - there is no event 0.
- **Area 2 set-up 0x80100BF8:** the first pass is ported.
- **Run39** (route stage2_to_area2.txt along the police car's path A):
  - the area 1 -> 2 exit fires at frame 19418;
  - 0x1FF is cleared, then set at 19419 with 0x60A;
  - set 6 spawns (8 objects; the two generic officers drawn);
  - the route ends with no game over.
- **Not ported yet:**
  - set 6's other classes (0x00, 0x13, the family-0x60 cars 0x0C / 0x15, 0xE0 0x38);
  - exits to another stage (the stage-change request);
  - area 2's states 2..5.

## Doors to another stage; S2 reaches stage 0x0C (run46, 5d77ac0, pass-20261118-075327)

**Door event types (0x80050C2C):**
- **1, walk-through field exits:** see above.
- **8 (0x80050F68):** gate 0x80051970, sample == hw4..6, lock 0x800519E4. Then 356C = 2, 3560..3567 = hw8..hw11, 356A = hw11, 356E/356F = record bytes 6/7, 3570 = 2, 3571 = 21, plus 0x8001F6C4.
- **2/4/5/6 (0x80050D38):** type 8 plus a facing window ((heading - hw7 + 0x200) & 0xFFF <= 0x400). After the lock, 0x80051A78 (hw1 1/2/3 may start event 27/24/39 instead; reported).
- ST03 area 0's door 3 is type 2. The host probe and the oracle agree: hit from z -21420 to -21520 at y -1.
- A request naming another stage goes through `source_stage_request()`, and main reloads into that stage at the request's spawn and heading.

**Stage 0x0C:**
- flow tables from 0x80100C1C (one area);
- ST0C.BIN carries the overlay, the quartet, ST0C_00A.EBD and ST0C_00.MSG.

**Player carry:**
- The original keeps the player work across a stage load.
- ST02 event 4's hand-off sets +0 |= 1 before the release, and the oracle shows +0 = 1 at ST03 control.
- The port re-created the player and lost bit 0, so ST03 event 8's release never returned it to state 1. Normal control's floor step-down never ran, and the player stayed at y -129 on area 0's ledge.
- `SourceStageCarry` keeps +0 / +6.

**Run46** (route stage2_to_stage0c.txt: crash site -> area 1 exit -> area 0 around the z -12255 wall -> door 3; every leg walked, waypoints checked on the oracle by heading-steered walking):
- the player is in state 1/0 after event 8;
- the area 1 -> 0 exit fires at frame 15489;
- door 3: LOAD_REQUESTED at frame 16320;
- stage 0x0C loads at (-6912, -1, 8576), equal to the oracle's spawn;
- no game over.

## Visual gaps batch: done (tutorial-boss session, run48, pass-20261120-160319, route stage2_barrell_scene2.txt, DIAGNOSTIC)
- Family-0x60 mesh: `decode_ebd_class60_mesh` (same descriptor lanes as class 0x20, one part), drawn
  with a rest pose; materials join the actor cook. Scene 2 draws all 6 live slots (0x3F, the car in slot 5).
- Car dust: four 1/0x83/1 effects at the wheels every 4th frame (0x80110ACC, offsets 0x801172CC);
  `# st03_car_dust,effects=4` during the drive.
- Focus camera: 0x80039FFC / 0x80039E50 blends in 0x80038894 (16 mixing updates and a settle);
  scene 2 state 1 waited 18 frames for it (18181 -> 18199).
- Player hide: +0 bit 1 with +0xBD bit 0x40 gates the player draw.
- NPC walk sounds 266 / 268 / 269 on +0xA6 == 1 (queued, not traced).
- Scene 2 ran states 1..11 to the end (frame 20049), no game over. Not checked by eye.

## S2 and S4 in Azahar (run48, run52; pass-20261118-142420, code f9888f6)

- **S2 (stage 0x0C, run48):** stage-init door locks (0x7E1 cleared, 0x7E2 locked); 0x1FF; the ruin guard (class 0x24, generic NPC) spawns at (3072,-1,5016) and is drawn.
- **The guard's talk** is not yet checked. The route stalls on a slope at (-7220,-974). The cause is an alternate contact list plus slope code 0x54; the tutorial-boss session is fixing it.
- **S4 (run52, route stage2_s4_gate.txt):**
  - scene 1 (flag 4), the Barrell check, then scene 2 (flag 0);
  - entering ST03 area 2 clears 0x7E1 (the door locks reapply on every area load);
  - the north gate (door type 4) gives LOAD_REQUESTED;
  - stage 4 loads at (-3584,-1,8704), equal to the oracle;
  - ST04 door locks (0x7E1 locked again: the stage-5 gate), then 0xD;
  - object set 0 spawns all nine townspeople, all drawn. Three of them use generic behaviours 2/3 (not ported, reported).
  - No game over.
- **Routes:**
  - the Barrell approach now stops near z 1186, since state-1 walking overshoots more than the earlier state-3 fallback did;
  - the gate approach ends at z 24671, where the oracle's Circle works.

## S5: the first ruin (ST09) — enemies, the trapped man, event 0x17 (2026-11-21)

Static disassembly (`R3_ST09.BIN`, base 0x80100000) unless marked.

### Enemy framework (reusable for S10 and later ruins)
Enemies are not per-stage code. Each stage overlay links its own copy of
the shared class-20 enemy callbacks and of the E0/00 conditional spawner;
the copies are instruction-for-instruction identical to ST00's, with code
and tables relocated by a constant per overlay. Checked by normalised word
compare (opcode/register fields equal, jal/branch targets and lo16 data
offsets shifted uniformly):

| piece | ST00 | ST09 | shift |
|---|---|---|---|
| class 20/03 callback .. 0x80104474 | 0x8010226C | 0x80103450 | code +0x11E4, data +0x1FA0 |
| class 20/19 Reaverbot .. 0x80106030 | 0x80104864 | 0x8010870C | code +0x3EA8, data +0x205C |
| E0/00 spawner state 0 | 0x80111718 | 0x801178B4 | code +0x619C |

So the port runs them with the existing `Class20_03*` / `Class20_19`
code; the original addresses in those files are identity tokens (ST00's).
Stats come from the EXE's global tables (stage independent).

To add a stage: (1) confirm its callbacks match with the same normalised
compare (the class table is `1F800058`'s row per class: ST09 rows at
0x8011CCBC + 4 × class; 0x19 -> 0x8011CCA4 -> 0x8010870C); (2) find its
E0/00 slot array (state 0 loads `slots[0x800C1B60]`, then `[0x800C1B61]`;
ST00 0x8011C898, ST09 0x8011E430); (3) add `'spawn':(slots, areas)` to the
stage in `tools/build_tutorial_pack.py`, which runs
`l3cook_st00_spawn R3_STxx.BIN stages/stNN/spawn.l3spawn slots stage areas`;
main binds it for the stage's areas. A different callback (a new enemy
type) needs its own port before it can spawn.

ST09's catalog: 9 areas, 33 regions, 257 records (regions repeat their
shared lists). Area 0 region 0 (tiles x 32..35, z 7..9, the arrival point)
spawns six class 20/03 and nine 20/19, flags 0x611..0x621 (set when one is
defeated, so it never returns). Region 3 (qualifier 1) holds 11 more.

### The trapped man (class 0x13 variant 1, 0x80107CDC)
Set 0's only record (0x8011DD68). Action 0 (0x801080B8): the class-20
pool scan for enemies inside box 0x8011DF64 (tiles x 43..46, z 14..18),
call-outs in message window 4, and the talk that sets 0x60C once the box
is clear. Actions 1/2 belong to event 0x17. Details in `source_st09.h`.

### Event 0x17 (0x8010074C -> 0x80100788)
Started by area 0's update on 0x60C. The player walks up, the man thanks
him (message +6) and runs to (22789, 9890); flag 12 ends it (0x397).
Cooked as `stages/st09/event23.l3cs`.

### Open gaps (CANDIDATE)
- Window 4 (non-blocking speech) is shown through the slot-0 dialogue.
- The man's action 2 has no 0x8004B414 floor pass: no hops or landing
  sound 279; the dust effect is reported only. Shots at him (his hit
  proxy, message +5) are not delivered.
- Talk kind 3 joins kind 1's candidate list.

### S5 in Azahar: state on 2026-11-27 (runs 57-62)

Verified (Azahar traces): junk shop -> ST04 -> ST03 area 2 -> ruin door ->
stage 9; flag 0x16; E0/00 catalog bound, 15 enemies spawned; set 0's trapped
man spawns (from the frame after the load) and calls out every 450 frames;
his box starts clear (+0x348 bit 3, run61/62).

With tutorial-boss e9e7cae merged (actor floor/wall: run62, local test branch
s5-wallfix-test = this branch + e9e7cae, build pass-20261127-151519 with the
RNG profile) the Class20_19s wander, detect, chase and lunge; they hit the
player (443 hit packets) and the player dies on the upper level at
(22049, -385, 9761) before reaching the man.

Open (in order):
1. Buster shots never lower a Reaverbot's HP (all stay 32): the ST09 shot ->
   class20_19 hit path (0x80105DEC equivalent, proxy registered) delivers no
   damage. Class 20/03 in ST09 has no combat record (actor_state1 hp_known=0,
   status 4). Both block clearing the box and defeat flags 0x611..0x621.
2. Talk -> 0x60C -> event 0x17 -> flag 12 is unverified in Azahar (host tests
   only). Route stage2_s5_full/fight reaches the man's level via the ramp at
   x 20736 and the detour at z ~10700; it needs the fight to survive.
3. Window 4 lines use the slot-0 dialogue (CANDIDATE); the man's action-2
   hops have no floor pass.
Tooling: tools/azahar_run.sh (shared lock), owner-data/source_rng.l3rg (the
RNG profile; builds without it freeze every enemy at its first draw), host
tests only count in the default CMake config (Release strips asserts).

### ST09 function citations (FUNCTION_COVERAGE.md checklist, 2026-11-27)

The audit's "executed but not cited" ST09 functions are, except two, ST09's
relocated copies of ST00 code the port already runs (checked by normalised
compare of the first 16-24 words: opcodes and registers equal, jal/branch
targets and lo16 data offsets shifted by one constant):

| ST09 | ST00 (ported) | shift | what |
|---|---|---|---|
| 0x80103450 | 0x8010226C | +0x11E4 | class 20/03 callback |
| 0x80103A68 | 0x80102884 | +0x11E4 | 20/03 state |
| 0x80103B98 | 0x801029B4 | +0x11E4 | 20/03 state |
| 0x80103CC4 | 0x80102AE0 | +0x11E4 | 20/03 state |
| 0x801037E4 | 0x80102600 | +0x11E4 | 20/03 state 1 |
| 0x80105394 | 0x801041B0 | +0x11E4 | 20/03 helper |
| 0x8010870C | 0x80104864 | +0x3EA8 | class 20/19 callback |
| 0x80108A8C | 0x80104BE4 | +0x3EA8 | 20/19 state 1 |
| 0x80108D0C | 0x80104E64 | +0x3EA8 | 20/19 action 1 wander |
| 0x80108F90 | 0x801050E8 | +0x3EA8 | 20/19 action 2 chase |
| 0x80109260 | 0x801053B8 | +0x3EA8 | 20/19 action 3 |
| 0x801095E8 | 0x80105740 | +0x3EA8 | 20/19 action 4 hop |
| 0x8010981C | 0x80105974 | +0x3EA8 | 20/19 action 5 lunge |
| 0x80109BB8 | 0x80105D10 | +0x3EA8 | 20/19 selector |
| 0x80109C94 | 0x80105DEC | +0x3EA8 | 20/19 hit |
| 0x80109ED4 | 0x801068A8 | +0x362C | class 20/35 callback |
| 0x8010A13C | 0x80106B10 | +0x362C | 20/35 state table entry |
| 0x80117878 | 0x801116DC | +0x619C | E0/00 spawner |
| 0x801179AC | 0x80111810 | +0x619C | E0/00 state (region scan) |

Cited elsewhere: 0x80107E54 / 0x801080B8 (the trapped man, source_st09.h),
0x8010061C (ST09's per-frame dispatcher, source_st09.h).
Genuinely missing (ST09-specific, no ST00 copy): 0x80119074 (GTE math,
story-flag test, pointer-called; ~67k calls in the m3_09..11 saves) and
0x80119390 (story-flag set/test, pointer-called). Next: identify their
owner (likely the area-0 E0 objects E0/21 or E0/2F) and port them.

### S5 slice ready (2026-11-28)
- Fight (run64, full route, build with tutorial-boss e9e7cae and the RNG
  profile): 8 of 9 Reaverbots and a class 20/03 defeated, flags 0x61A..0x621
  and 0x613 set; the 20/03 HP fix (814f152) made them damageable.
- Story chain (run71, stage9_s5_talk.md: diagnostic ST09 boot at the oracle
  m3_10 talk spot (22624, -577, 7424), defeat flags 0x611..0x621 preset as a
  CANDIDATE state): talk at frame 129 -> 0x60C; event 0x17 state 1 at 130;
  the player walks to (22626, -577, 7563) (= oracle m3_11); the man's talk
  (block 7) -> action 2 -> 0x60D (544); release at his exit -> flag 12
  (2085) -> 0x397, event ended.
- Open: the man is not drawn (slot live, drawn=0); window 4 uses the slot-0
  dialogue; action 2's hops (no floor pass); the full route's approach to
  the raised level; ST09 functions 0x80119074 / 0x80119390 (unported).

## S6 starting point (handoff, 2026-11-28)

Roadmap: docs/validation_01516/M3_ROADMAP.md "S6 — Reward, Roll's
workshop, Citizen's Card". Oracle saves: start `m3_11_st09_husband_saved`,
`m3_12_st04_mine_parts_kit` (after the reward), `m3_13_st03_citizen_card`
(after events 0x60/0x61). Load them with `savestate op=load slot=10` after
the oracle has booted (copy the .pst to slot 10 first; back up and restore
slot 10; see the commands in this file's S5 notes / PSXRECOMP_ORACLE.md).

State after S5 (what S6 starts from): flags 0xE (junk shop Yes), 0x16
(ruin visited), 0xC, 0x397 (event 0x17), 0x60D, area-0 defeat flags
0x611..0x621 as fought. Player leaves stage 9 by the entrance door back to
ST03 area 2.

S6 pieces and where they start:
1. Junk shop reward (stage 4 area 1, ST04_01): `st04_area1_setup_step`
   (source_st04.h) already picks object set 6 when flag 12 is set (the man
   back home) — set 6's records and the man's talk are not ported. The
   reward gives the Mine Parts Kit (item 0x2F3) and sets 0x22, 0x24: the
   item/key-item inventory is not ported (shop/menu owners: shared-systems
   session's Data/shop work).
2. ST03 area 2: Roll and Data at the support car ((5870,19954) /
   (6078,19844)); the crash-site objects are gone. Talking to Roll starts
   **event 0x60** (EXE event table 0x80089024 -> ST03 handler 0x80104B80):
   sets 0x1A, 0x45, then Roll's workshop (main phase 0505..07, the
   development menu, Yes/No "explain again"). Cook it with
   `cook_cutscene.py --event 96 --stage 3` like event 8 / 0x17.
3. **Event 0x61** (ST03 handler 0x80104FF4): the officer brings the
   Citizen's Card (0x23, 0x46).
Tools that already exist: the ST03 event-8 step framework (source_st03_event8,
reused for ST09 event 0x17 via St03Event8::event), object sets via
stage.l3sd, tools/azahar_run.sh with STAGE= / FLAGS= for slice checks
(stage9_s5_talk.md is the template), the function coverage list
(FUNCTION_COVERAGE.md, ST03 and ST04 sections).

## S6 research (2026-11-29, static disassembly of R3_ST03 / R3_ST04 / r3_sup; oracle check pending)

Message dumps come from the area banks (ST03 areas 0..2: `st03_00.msg`; ST04
area 1: `STFF_FF.MSG`; workshop: `STFF_FD.MSG` in SUPPORT.BIN). Message
opcode 0x9A sets a flag and 0x9B clears one. The runtime already runs both,
and item ownership is flag 0x500 | item (the same as the shop code).
The handoff's "item 0x2F3" is wrong: 0x2F3 is the "told the man your name"
flag, and the Mine Parts Kit is item 0x58 (flag 0x558).

### Junk shop reward (ST04 area 1, set 6) — SOURCE_BACKED_PARTIAL
Set 6 (0x8010B784) holds two records. The first is the wife (class 9 v0,
msg 0xBA = 186, (-150,-1,327)). The second is the husband (class 0x13 v0,
+3 = 1, msg 0xC1 = 193, (76,-1,327)). Both are ST04 generic NPCs (0x8010215C),
so the reward is driven entirely by messages:
- 186: if 0x2F3 -> block 194; else set 0x22, set 0x24, "thank you", then
  0x99 -> 187.
- 187 (man) -> 188 "You got Mine Parts Kit" (sound 0x86, sets 0x558) -> 189
  (support car) -> 190 (name choice): MegaMan -> 191 (sets 0x2F3);
  Hippopotamus -> 192 (sets 0x2F3, 0x2F1).
- 193 (man): if 0x2F3 -> 195; else "Oh, you came back!".
Oracle m3_12 (after the reward) has flags 0x22, 0x24, 0x2F3 and 0x558 set.

### ST03 area 2 (update 0x80100BF8; block at 0x800989F8, state byte 0x800989FC)
- State 0 with flag 12: set 9. With 0x22 and not 0x45: release slot 0
  (0x80103CC4(0)), then spawn record 0x80116754 (Roll class 5 v6 at
  (5870,-1,19954), heading 0x4CC; +6 &= ~0x20). Then state 255.
- State 3: flag 0x1A -> msg 103, release the set, set 10, state 255.
- State 4: event 0x60 (0x8001DDE4(96), keeping 0x800C4C6C), then state 5.
- State 5: flag 0x45 -> release *(0x800C4C6C) if live (0x80031824), event
  0x61, flag 0x46, state 255.
- ST03's area-enter (0x80100864) and 0x8010E29C zero 0x800989FC.

### Roll at the car (class 5 v6, 0x8010AEEC; states +8 via 0x8010029C)
- 0: init 0x8010B2CC (drawn, +0x64 = 128, scale 512, floor y, request 0).
- 1: player +0x184 == self -> clear it, 0x800989FC = 4 (area 2 -> event
  0x60), +0x0A = 5.
- 2: count +0x0A down, then turn to the player (0x80031BEC step +0x64);
  delta 0 -> next.
- 3: msg 13, request 8 / 4: window closed -> 0x8001F158 / 5: msg 14 /
  6: window -> next / 7: msg 15, request 8 / 8: window / 9: msg 16 /
  10: window -> 0x8001F158 / 11: msg 17, request 8 / 12: window ->
  0x8001F158.
- 13: turn to (5687,-1,20026) (0x80100294), request 1, +9 = 0.
- 14: unless 0x1A, walk 0x8002FEA4(80); sound 273 on +0xA6.
- Every frame: flag 0x1A -> release (0x80031824); 0x80051B68(1).

### Event 0x60 (0x80104B80; timeline 0x80116768, camera 0x801166C0)
- 0: 0x80042238 -> 0x80104AD4 (camera, timeline, player 3/0) -> 1.
- 1: timeline 0xFF -> 2; Start -> 10. Record callback 0x801048D8 (empty);
  player script 0x80104A74; 0x8001EC0C; 0x8001F070. If still state 2 ->
  11.
- 10 (skip): 0x80053AA4(0), 0x8001D494(0,1,0), 0x8003697C, 0x800A395C = 1,
  0x80039820, *(0x800C4C6C) +6 &= ~1 -> 11.
- 11: 0x80042314, 0x800C1B91 = 1 (main phase 5 = Roll's workshop),
  event off, flag 0x45.
- Timeline records 0..2 hold (0xFFFF). Record 3 runs 50 ticks with byte1 = 3.
- Player script 0x801048E0 (+0x0D):
  - 0: target (5963,-1,19872), heading 1316.
  - 1: +0x448 = 48, +0x184 = 0.
  - 2: event +9 == 3.
  - 3: turn toward (5687,-1,20026) step 64; delta 0 -> +0x448 = 12,
    +0x0E = 10.
  - 4: count down.
  - 5: 0x8002FF34(player, 80, 0, 0).

### Roll's workshop (main phase 5, 0x80016160; program r3_sup.bin at 0x801D8000)
Phase 5 loads file 206 (SUPPORT.BIN; 207 = SUPPORT2 for stage/area 0x0603,
0x0B13, 0x061B). It runs 0x801D8130 (init) and 0x801D816C (tick, state
0x801DC208 via 0x801DC174). The tick returns 0x801DC210, and a nonzero
value exits through phase-5 subs 4..6 back to phase 3 / sub 1.
- State 0 (0x801D81B0): set-up, then state 1.
- State 1 (0x801D82DC): flag 0x24 -> clear 0x24, state 5 (first visit).
  Otherwise message 0 opens, and the choice goes through 0x801DC190.
- State 5 (0x801DBD78):
  - sub 0: block 30. It sets 0x1A and 0x4CB, clears 0x558 and 0x5D8,
    says "It's ready!", then jumps to 31 (the land-mine explanation,
    "explain again?" Yes -> 31). It calls 32 (the menu: Talk 33 / About
    special weapons 34 / About item development 36 / About the car 37 /
    Leave), and every answer jumps back to 32.
  - sub 1: wait for the window.
  - sub 3: 0x801DBC5C(8); player +0x170..+0x173 = 11, 1, 11, 1;
    +0x44E/+0x44F = 1; 0x8001F5E4; 0x80037594; state 2.
- State 2 (0x801D8390): block 28. Its 0xA6 (stage/area branch: 1B/01, else
  block 3) closes at once here. Window closed -> 0x801DC210 = 1.
- Message 0xA6 (0x80055A78), args st ar a b: if stage == st and area ==
  ar -> a, else b; 0xFF continues past the 5 bytes.

### Event 0x61 (0x80104FF4; timeline 0x80116810, camera 0x80116794)
- 0: 0x80042238 -> 0x80104F1C. That spawns 0x801167E8 (Roll class 5 v7,
  slot 0, at (5870,-1,19954)) and 0x801167FC (officer class 0x24 v5,
  slot 1, at (6603,-1,20049)), sets player 3/0, then 0x8001EC0C -> 1.
- 1/2/11 work as in event 0x60. 11: 0x80042314, 0x800A395C = 1,
  0x8003A264, event off. The skip (10) releases the officer, sets flag
  0x52A and Roll +8 = 8.
- Timeline: records 0..7 hold; record 8 runs 1 tick with byte1 = 8.
- Player script 0x80104D04:
  - 0: target (5879,-1,20122), heading 3100.
  - 1: turn to slot 1 (the officer).
  - 2: +9 == 1 -> msg 179.
  - 3: window -> 0x8001F158.
  - 4: +9 == 5 -> turn to slot 0 (Roll).
  - 5: +9 == 6 -> msg 184.
  - 6: window -> 0x8001F158.
- Officer v5 (0x8010CC94, states 0x80100338):
  - 0: init (scale 538) and request 1, +0x0A = 70.
  - 1: walk 80, sound 268 on keys 7/23; at 0 -> msg 177 (0x23, 0x52A
    "citizen's card").
  - 2: msg 178.
  - 3: window -> next record.
  - 4: +9 == 2 -> msg 180.
  - 5: next.
  - 6: +9 == 4 -> msg 182.
  - 7: request 1, +0x0A = 60.
  - 8: turn to 2100 (0x80031D5C) while walking.
  - 9: walk; at 0 -> next record, state 10.
  - 10: release.
- Roll v7 (0x8010B370, states 0x801002D8):
  - 0: init.
  - 1: +9 == 3 -> msg 181.
  - 2: next.
  - 3: +9 == 5 -> turn to the player.
  - 4: msg 183.
  - 5: next.
  - 6: +9 == 7 -> msg 185.
  - 7: next.
  - 8: event off -> becomes the generic NPC (+4 = 0) with msg 92.

### Oracle check (2026-12-03, from m3_12; VERIFIED_1TO1 for flags and order)
Route: leave the junk shop, go through the north gate (door 0x0203) into
ST03 area 2, set the player in front of Roll (shortcut position write) and
press Circle. In the workshop, Triangle cancels each menu to its last row
(choice type 0x80).
- Talk -> event 0x60 at once; area state 5 from frame 8. At its end
  (frame 2659): 0x45, then 0x3E0 (0x8001D9F0: 0x380 + event).
- Phase 0501..0505 (workshop): block 30 sets 0x1A and 0x4CB, clears 0x24
  (0x801D8320), 0x558 and 0x5D8. The menu, then phases 0506 / 0507.
- Back in phase 03, area 2 is **not** reloaded (state 5 kept). The update
  sets 0x46 (0x80100EAC), then event 0x61 (0x8001DDE4 from 0x80100EA0).
  The player stands at (6736,-1,17664) after the workshop, then at the
  script target.
- Messages, in order: 0xB1..0xB9 (177 officer, 178, 179 player, 180, 181
  Roll, 182, 183, 184, 185). 0x23 and 0x52A come from block 177's 0x9A.
  0x3E1 at the end.
- Afterwards slot 0 is class 5 variant 0 (the generic NPC), +0x0C = 0x5C (92).
Flag events (in this order): +0x45 +0x3E0 +0x1A -0x24 +0x4CB -0x558
-0x5D8 +0x46 +0x23 +0x52A +0x3E1.
Not ported: the workshop's car-interior scene and its exit position
(6736,-1,17664) (CANDIDATE: the port keeps the field behind the window).

## S7 starting point (2026-12-03, static R3_ST04; not ported yet)
ST04 area 0 update 0x80100594, flag 0x46 path (S6 sets 0x46):
- State 0: set 2. Without flag 32, 0x8001EB98 spawns the four records at
  0x8010C9DC. They are the three kids, class 0x0F / 0x0D / 0x16 v2 at
  (-3584,-1,3068), (-3712,-1,3280), (-3456,-1,3280), and class 9 v2 +3 = 1
  at (-4380,-1,5422). Records 2 and 3 copy record 1's +0x14..+0x1B into
  their +0xC4. Then state 10.
- State 10: player z < 3584 -> state 11, block +5 = (player +9 != 1),
  so 0 means slow walk (sneaking).
- State 11: 0x80042238 -> player +8 = 3, +9 = 0, +0x448 = 48, +0x0C = 0.
  Flag 0x60F when sneaking (+5 == 0), else 0x610. Then state 12.
- State 12: neither 0x60F nor 0x610 -> state 10, +5 = 0. With flag 32:
  0x8010207C(2), (3), set 28, state 255.
- Kid callbacks (class rows at 0x8010A570):
  - 0x0D v2 = 0x80105B18 (-> 0x80105C08)
  - 0x0F v2 = 0x801060E8 (-> 0x801061D8)
  - 0x16 v2 = 0x801078A0 (dispatch on +3 via 0x8010CAA8; the scene
    controller 0x80107990 has 27 states)
- Oracle saves: m3_14 / m3_15 (M3_ROADMAP S7).

### S6 slice ready (2026-12-04)
Azahar run2: build pass-20261129-222425 (b0ff723, RNG profile included),
route stage3_s6.txt (diagnostic ST03 area 2 boot in front of Roll, m3_12
flags preset).
- Talk (frame 247) -> event 0x60, messages 13..17 -> 0x45 and 0x3E0 (1598).
- Workshop: -0x24 +0x1A +0x4CB -0x558 -0x5D8, blocks 30 / 31 / 32 /
  28 -> 3.
- 0x46 (2573) -> event 0x61. The officer's 177 sets 0x23 and 0x52A; then
  178..185. 0x3E1 at 4603. The player ends at the script target
  (5879,-1,20122).
- `tools/compare_recomp_3ds.py compare` against the oracle log (m3_12 run,
  frames >= 200 of the 3DS trace): 11 / 11 flag events, none missing or
  extra, order matches.
Open (CANDIDATE / presentation):
- The workshop shows the field behind the window: no car interior, no Roll
  model, no fades, and no exit position (6736,-1,17664).
- Only the first visit is ported; later visits open message 0 and then
  leave.
- Special weapon 11 is written to the player work but not usable (special
  weapons are not ported).
- Officer and Roll sounds play without position (0x8001A050).
- The trace repeats st03_event8 lines while the workshop runs: the step is
  not cleared then (log noise only).

### S7 oracle trace and port (2026-12-04)
Oracle from m3_14: area 0 state 10, the player at (-3600,-1,3600) heading 0.
Hold Circle + Up (the slow walk, player +9 = 1).
- Frame 19: z 3575 -> state 11, +5 = 0.
- Frame 33: 0x60F, state 12.
- The talks go through 0x80063BC8(kid, 2, 0, n), talk kind 2:
  - 72 (Jim, slot 5) -> 0x611
  - 73 (Osh, slot 7) -> 0x612
  - 74 (Bensley, slot 6) -> 0x613
  - 75 (Osh) -> 0x614
  - 76 (Bensley) -> 0x615
  - 77 (Jim) -> 0x20 (0x80106420)
- Then state 12 spawns set 28 (pool entries 9..13), the kids walk off and
  release, and the area goes to state 255.
- The kids live in pool entries 5..8 (0x8001EB98 takes free entries; a record's
  slot byte indexes 0x800C4C6C only). The port widens its object pool to 16 and
  puts these spawns in free entries from the top.
- Lines 72..77 are in ST04_00.MSG (area 0's bank).
Port: source_st04_s7.{h,cpp} (7d4d3f0). The camera of Jim's state 20, the
caught path's 0x80039FAC / 0x80039E18 and 0x80039820 are reported
(CANDIDATE: the follow camera stays). The class 9 v2 record (0x80104F7C, +3 = 1)
spawns but has no behaviour (it stays idle in the oracle too).
0x8010207C(2), (3) at the end is reported.

### S7 slice ready (2026-12-04)
Azahar run7b: build pass-20261204-232056 (6772d91 = 42d0cd9 + main fcab329,
RNG profile included), route stage4_s7.txt (diagnostic ST04 area 0 boot at
m3_14's spot with its flags; Up+A slow walk from standing).
- 0x60F at frame 251. Talks 72..77 set 0x611 (434), 0x612, 0x613, 0x614,
  0x615 (802) and 0x20 (878).
- Set 28 then spawns (pool entries 6..10). The three kids walk off and release;
  the class 9 v2 record stays idle, as in the oracle.
- `tools/compare_recomp_3ds.py compare` against the m3_14 oracle log: 7 / 7
  flag events, none missing or extra, order matches.
Run7a (before 42d0cd9) showed the "caught" path working (0x610, message 78,
reset) but looping: player state 3 did not run outside events (fixed).
Open (CANDIDATE):
- The scene camera (Jim's state 20 block writes, 0x80039FAC / 0x80039E18 /
  0x80039820) is not applied; the follow camera stays.
- 0x8010207C(2), (3) is reported, not run.
- Kid sounds play without position.

## S8 starting point (2026-12-05, static; not ported yet)
Plan, in story order:
- S8a: stage 5 arrival and event 0x0C (0x5, 0x38C).
- S8b: stage 6 plaza, the guard's talk (0x605) and event 0x0D in City Hall
  (0x2, 0x38B, 0x38D; clears 0x7E1).
- S8c: leaving City Hall (ST0F area 2) -> event 0x62, Paprika the dog
  (0x47, 0x3E2), then the gate locks.
- S8d: the Tron/dog trigger in stage 5 (0x80106CCC, 0x801016F0; 0x640 /
  0x641 / 0x642) -> event 5 (0x1, 0x47F).
Area-setup tables (same pattern as ST03's 0x80100524; for st00_flow.cpp):
| stage | objects | aux (door list) | blob (40 B/area) | selector | seed | resource | areas |
|---|---|---|---|---|---|---|---|
| 05 | 0x8012DFB8 | 0x8012E1F4 | 0x8012E208 | 0x8012E438 | 0x8012E2D0 | 0x8012DCFC | 5 |
| 06 | 0x801220A0 | 0x80122208 | 0x80122220 | 0x801224F0 | 0x80122310 | 0x80121EE4 | 6 |
| 0F | 0x80104B24 | 0x80104C54 | 0x80104C64 | 0x80104D14 | 0x80104D04 | UNKNOWN (no 0x80022FD4 call) | 4 |
Area counts come from the table spans (aux words; blob 40 bytes each, ending
at the seed table).
Containers:
- ST05: area 0 = ST05_00..00J (ten story variants: EBD 00A, B, C, D, E (E/F),
  G, H, I, J; msg st05_00 / fe / ff / fd); area 1 = ST05_01 (+01C); area 2 =
  ST05_02; area 4 = ST05_04; area 3 has no container.
- ST06: 00..00D, 01 (+01B), 02 (+02C, 02D), 03, 04.
- ST0F: 00, 02 (+B..D), 03.
Event 0x0C: handler 0x80105220, timelines 0x80130184 / 0x80130224, cameras
0x80130194 / 0x801302AC (cook_cutscene --event 12 --stage 5).
Open: which area-0 variant loads at m3_16. Read 0x8016C100 (the EBD at
0x8016C000) in the oracle and match the 16 bytes:
- 00A e0180100943a1880
- 00B e0190200344c1880
- 00C e0190100982d1780
- 00D 2010000074331880
- 00E e0180200f07c1880
- 00G 6004060064511880
- 00H / 00I 6004020084801880
- 00J e0180500a0c91880
The first oracle try (2026-12-05) died on the starvation watchdog: load
average 33-49.

### S8a in Azahar (2026-12-05)
Run8a: build pass-20261205-144939 (dc1e75e, RNG profile included), route
stage5_s8a.txt (diagnostic ST05 area 0 boot at the arrival spawn
(5632,-1,-1536), S7's flags plus 0x20).
- Stage 5 loads: four message banks (area 3 has none), field profile and
  event 12 bound.
- Area 0's update starts event 0x0C. The player stands at (5654,-1,-1408).
  Messages 15..18 play. The temp flags 0x607 / 0x608 / 0x609 / 0x606 are set
  and consumed by the controllers. Flag 0x5 and 0x38C are set at frame 1390
  (= M3_ROADMAP S8's 0x5, 0x38C), then set 1 spawns.
Not compared with an oracle trace yet: the temp-flag timing needs one (the
oracle could not run under load on 2026-12-05).
Still open:
- Tron (class 0x28 v1) and the Servbots' (class 0 v5) behaviours and their
  drawing; their 0x619..0x61C signals are never set, so controllers 1 and 3
  never release their objects.
- The area-0 container variant (ST05_00 is CANDIDATE).
- Area enter sets only 0x1FF (CANDIDATE).

### Event 0x0C oracle trace and actors (2026-12-05; the last oracle run before the user's stop order)
Oracle from m3_15 through the Uptown gate (stage 4 door, dest 0x0005):
- The area-0 EBD in memory is ST05_00A (0x8016C100 = e0180100943a1880):
  the port's choice is VERIFIED.
- The stage load clears stage 4's temp flags (0x609..0x60F).
- Event 0x0C starts from 0x80106DB0 (area 0's update).
- Messages 15, 16, 17, 18. Block 16's own 0x9A sets 0x607 / 0x608 / 0x609;
  block 18's sets 0x606. The controllers consume them.
- 0x60E (state 8).
- A Servbot reaches its point: 0x61C (0x8010C194), then controller 3 sets
  0x61E (0x80105BD8).
- 0x5 and 0x38C at the end (0x80105674).
Azahar run8b (pass-20261205-205137, before the actors drew): 0x607 / 0x608 /
0x609 pulses, 0x60E, 0x606, 0x5, 0x38C. That matches, except 0x61E: the
Azahar event ends at frame 1390 against the oracle's 2422 (messages advance
faster), so no Servbot reaches its point in time. CANDIDATE: timing-dependent
in the original too.
Actors (c11dc14):
- Tron 0x80117344, actions 0x8013183C: idle; gesture loop with request 17
  and a random 16..47-frame pause; turn to (5500,-1,-100); walk to
  (1659,-1,-315) with sound 273.
- Servbots 0x8010BBC0, actions 0x80130B08: blinking idle (+0x110 9/10);
  request 19; walk to 0x80130B24[+3] at speed 128 and set 0x61A + n;
  request 33 with sound 218.
- main.cpp now draws and traces stage 5's field objects (they were not drawn
  before), plus an st05_actors trace.
Open: an Azahar run with the actors drawn. It waits on a stale lock
(render-r3).

### S8a with the actors drawn (Azahar run8d, 2026-12-06)
Build pass-20261205-210136 (c11dc14 + the stage-5 draw/trace commit), route stage5_s8a.
- Set 0's four objects are live and drawn (drawn=4).
- Tron (slot 0): action 1, the gesture loop (request 17 / 0 with random
  pauses), then action 0 when controller 0 takes 0x606.
- The Servbots blink (action 0, phases 1/2). Their controllers switch them to
  action 1 (request 19) on 0x607 / 0x608 / 0x609. Servbot 1 then takes
  action 2 and walks off ((5210,-984) -> (4510,-1240) by frame 1140,
  heading for (-6083,-781)).
- Flags: 0x607 / 0x608 / 0x609 pulses, 0x60E, 0x606, then 0x5 and 0x38C
  (frame 1491). Set 1 replaces set 0.
As in run8b, the event ends before a Servbot reaches its point, so 0x61A..0x61C
/ 0x61D / 0x61E are not set (CANDIDATE: timing-dependent; the oracle set
0x61C / 0x61E with slower message advances).
Still open: the Servbot face byte +0x110 is not drawn; sounds play without
position; Tron's actions 2 and 3 are not reached in this event.

### S8b map (2026-12-06, static R3_ST06; stage 6 groundwork in cde5da5)
Stage 6 data:
- Flow 0x80100600: six areas (area 5 has no container).
- Door locks: list 0x801226A4, rows from 0x801226AC; flag 1 -> row 13,
  flag 2 -> row 12.
- Class table 0x80121BD8; generic NPC 0x80109348.
- Set table 0x80123194: 8 sets, records 0x801228AC..0x80123130.
- Generic-NPC tables (ST03's bytes): 0x80124E7C / 0x80124F38 / 0x80124FA4.
- Area-enter table 0x80122650; area updates through block 0x800989F8.
- Area containers:
  - 0: ST06_00 (A; B..D are variants, CANDIDATE 00)
  - 1: ST06_01 (EBD 02d)
  - 2: ST06_02 (02a)
  - 3: ST06_03
  - 4: ST06_04 (02d)
Area 0 update 0x80100804 (byte +4):
- 0: flag 0x47 -> set 1, state 255. Else flag 2 -> event 0x62 and flag
  0x47, state 255. Else set 0 (a0 = 2 >> 3 after 0x8001DA58), state 1.
- 1: slot 3 (0x8012BE94) +3 = 1, +4 = 3, +8 = +0x0C = 0; slot 4
  (0x8012BE98) +4 = 3, +3 = 0. These are the two door guards (class 0x24
  at (726,-769,2222) / (274,-769,2222)) switched to variant 3. Then state 2.
- 2: flag 0x605 -> event 0x0D (scene 0, 0x800C4C4C = 0), state 3.
Guard v3 (0x80111EA8; states 0x80125368 = init 0x80111EE4 / tick
0x8011201C / release):
- Init: +0x348 = 2 (talk on), scale 538, request 0.
- Tick: rand into +0x34A. While +0x348 & 2, 0x80112488: player +0x184 ==
  self -> flag 0x605, +0x184 = 0. Then action +9 (0x80125374); 0x80032304 /
  0x80032538 / 0x8003346C; candidate 0x80051B68(work, 3, -1); shadow.
- Actions:
  - 0: request 0.
  - 1: once the window flag 0x00200000 is up -> request 8; anim end ->
    request 0 (back to phase 1).
  - 2: request 0, +0x64 = 32, turn the head (+0x352) toward 0x801253AC;
    done -> flag 0x609.
  - 3: request 1, speed 44, turn step 0x801253A2[+0x0D * 8]; walk to
    0x8012539C[+0x0D * 8] (sound 215); within 0x801253B4[+0x0D] (squared)
    -> request 0, speed 0, flag 0x608.
Event 0x0D (0x80101A60; scene 0x80101AF4, eight controller slots 0x8012B990):
- 0: ready -> camera 0x80123140, timeline 0x80123130; message 10; clear
  0x607 / 0x608 / 0x609 / 0x604; controllers 0x801023F4, then 0x80102388
  kinds 0..2.
- 1: window closed -> 0x608.
- 2: 0x604 -> clear it, fade 0x80017C30(10).
- 3: fade done (0x80098A72 == 0) -> stop the controllers, release
  (0x80102238), then the stage loader request: stage 6 area 1 (0x800C356E
  = 6, 0x356F = 1, 0x356C = 2, 0x3571 = 255, 0x3570 = 2). 0x800A395C = 1,
  0x80042314, event off (0x38D).
Event 0x0B (0x801012CC; spawns 0x8012271C / 0x80122730, the Mayor and
Barrell; timelines 0x80122744 / 0x80122754) runs in City Hall and sets 0x2
and 0x38B; 0x7E1 is cleared (M3_ROADMAP S8). Not read yet. The controllers
0x80102388 kinds 0..2 are not read yet either.

### S8b in Azahar (run9a, 2026-12-06)
Build pass-20261206-145617 (fe066df), route stage6_s8b (diagnostic ST06 area 0
boot in front of door guard 3, S8a's flags plus 0x5 / 0x38C).
- A tap at frame 248: the guard's talk sets 0x605. Area 0 starts event 0x0D:
  line 10, and the player walks to (600,-769,2100).
- 0x607 pulse. The guard walks twice (two 0x608 pulses). Line 11 clears
  0x7E1 (its own 0x9B). 0x604, then 0x38D (frame 760).
- The area cut to stage 6 area 1 (City Hall). The area load reapplies the
  door locks (0x7E1 set again), 0x1FF, then area 1 sets flag 2 and starts
  event 0x0B: lines 12..18 (the trace shows 13, 14, 17, 18 at its sample
  points). 0x38B at frame 2863.
Checked against the oracle save m3_18_st06_cityhall_barrell (RAM read from the
.pst, no oracle run): flags 0x2, 0x5, 0x38B, 0x38D, 0x605 set, 0x47 clear,
and 0x7E1 set (re-locked by the City Hall load as in the port). Stage 6 area 1.
Open (CANDIDATE):
- Event 0x0B's camera programs (pointer table 0x80122894) are not cooked;
  event 0x0D's camera runs.
- Fades are not waited on.
- The Mayor's and Barrell's own callbacks (class 0x25 / 0x14 v0x0B) are not
  ported; the talker gets request 8.

### S8c (event 0x62) and the S8d map (2026-12-06)
S8c (d1656c7):
- Area 0's flag-2 path starts event 0x62 (0x801081B0) and sets 0x47.
- The event spawns 0x801248E4 x4: Tron 0x28 v2 at (-1622,-769,527), the dog
  0x2A v1 at (-1722,-769,527), and the two door guards.
- Timeline 0x80124934: two holds, then 220 ticks with byte 1 = 2.
- Player script 0x80107F24: target (518,-769,2319); e9 == 1 -> line 19;
  0x8001D648(0x70003); 10 frames -> next record.
- Tron 0x80113EA0 / the dog 0x801142A8: line 18 + sound 367 (Tron only);
  run 512 for 160 frames; next record (Tron); on e9 == 2, line 20 (Tron) and
  the second spot (490,-1,-4977 / -4877), run 320 for 222 frames, then
  release.
- State 11 releases the guards and sets 0x800989FC = 0, so the next area-0
  pass spawns set 1 (0x47).
Oracle saves read from the .pst (no oracle run):
- m3_20_st06_tron_dog (plaza): 0x2, 0x47, 0x3E2 set; 0x605 cleared; locks:
  only 0x7E5 (row 12 for flag 2).
- m3_21_st05_gates_locked (stage 5): 0x7E1 / 2 / 3 / 5 / 8 locked = ST05 row
  12 for flag 2, which the port's door-lock override already applies.
S8d (stage 5, flag 2 set, flag 1 clear; not ported):
- Area 0's update (0x80106CCC state 0) calls 0x801016F0, then waits in
  state 1 for 0x641 or 0x642 -> event 5 (0x80101420; timelines 0x8012E740 /
  0x8012E790, cameras 0x8012E4DC / 0x8012E60C), flag 1, door locks
  (0x8001E4C4), release objects 1 / 2.
- 0x801016F0 allocates two objects directly:
  - Tron: 0x80031498, a second pool at 0x800C3580 (three entries), class 9
    +4 = 5, at (1836,-1,5215). Her callback comes from that pool's own
    class dispatch (not the family-0x20 row: class 9's v5 entry is 0). Read
    next.
  - The dog: 0x80031418 (the 0x8009F108 pool), class 0x2A v0 = 0x801178EC,
    at (2028,-1,5215).
- Talk to Tron first (0x640), then the dog. Its sequence (table 0x801318D8,
  ten steps 0x80117FC4..0x8011A7C8; step 5 0x80118640) sets 0x641.

### S8c in Azahar (run10a, 2026-12-07)
Build pass-20261206-220234 (d1656c7), route stage6_s8c (diagnostic plaza boot
at (518,-769,2319) with S8b's end flags).
- Area 0's flag-2 path: 0x47 (frame 3), event 0x62.
- Tron's line 18 and run, then the player's line 19 (frame 368, record 1).
- The timeline ends (record 3), state 11, 0x3E2 (frame 690).
These match oracle save m3_20 (0x2, 0x47, 0x3E2). Event 0x62's camera is the
cooked 0x80124824.
S8d note: Tron behind the pole lives in the family-0x40 pool (0x800C3580,
1444-byte entries; loop 0x80017094 through hook 0x1F80005C = ST05 0x8012DB04).
Class 9 v5 = 0x8011DDF8 (about 700 instructions). The dog 0x2A v0 = 0x801178EC
with its sequence table 0x801318D8.

### S8d ported (ad4d50e, 2026-12-07)
source_st05_s8d.h / .cpp, runtime_session.cpp (spawn_st05_tron_dog,
update_st05_pole_tron / _dog / _event5).
- Area 0: state 0's flag-2 path spawns Tron (family 0x40 class 9 +4 = 5) at
  (1836,-1,5215) and the dog (0x2A) at (2028,-1,5215), heading 1024 (oracle
  m3_24); state 1 (0x80106DC4) runs only while no event is up, and on 0x641 /
  0x642 starts event 5, sets flag 1, applies door row 13, releases objects 1 / 2.
- Tron 0x8011DDF8: state 1 talk (0x8011E750): line 1 (its text sets 0x640),
  camera to the dog, line 11. Event states 2 (animation chain from +0x0D = 9),
  3 (run at 358, 60 straight + 60 turning -16), 4 (animation 2).
- The dog 0x801178EC: idle table 0x80131890 (rand twice at index 0); talk
  without 0x640 -> state 3 (line 11); with 0x640 -> state 4 (0x801318D8):
  player locked, music 16, sound 11, the push (0x80118D74 distance < 128,
  push = -(rsin|rcos * 168) >> 10), line 4, 170 frames, the growl chain,
  0x641 when the window closes. Event states 5 (to (0x790, 0x105F), facing
  2048), 9 (animation 17), 6 (turn to 0, run along -z at -1817).
- Both actors' talks write 0x800C4C48 = 1 / 0x800C4C49 = 255 (an event with
  no handler); the port keeps it as st05_event_busy_.
- Event 5 (0x80101420): state 0 picks timeline 0x8012E740 / camera 0x8012E4DC
  (0x641) else 0x8012E790 / 0x8012E60C; state 2 runs the record callbacks
  (0x80100B5C .. 0x801011A0, 0x80101228), Start skips while +0x0A bit 0 is
  set (0x80100E08 reuses +0x0A as Tron's face index, table 0x8012E468);
  states 3 / 4: music 16, sound 7; state 5 puts the player at (1848,-1,4835)
  heading 100 and releases what +0x0A says is still there.
- Oracle run from m3_24 (2026-12-07, own oracle, slot 10 restored): talking to
  the dog from (1888,-1,5215) facing 1024 -> dog +8/+9 4/4 .. 4/5, then 0x1,
  0x641, 0x7E1 / 0x7E8 cleared and event 5 (frame 960); dog 5 / 9 / 6 /
  released (1372); Tron 4 / 2 / 3 / released (2868); event states 3, 4, then
  the end with event bytes 00 FF -> 0x47F (not 0x385). The 0xFF writer is
  not traced; the port sets 0x47F at the end (kSt05Event5EndFlag).
- Stage 5 area 0's EBD at m3_21 / m3_24 / m3_25 is 00B (0x8016C100 signature
  e0190200), at m3_16 00A: the port loads ebd/area_00b.l3ebd once flag 2 is
  set (CANDIDATE rule; the original's selector is not traced).
- Not applied (CANDIDATE): camera 0x80039FAC / 0x80039E18 / 0x80039C54 (the
  waits pass at once), Tron's face textures, dust 0x80031618, the dog's hop
  velocities, Tron's idle variants, footstep sound 274, music 16. The 0x642
  path (dog state 7: flag 0x42, 0x642; state 8) is not ported (who sets
  +8 = 7 is not traced). The player's targets are set to the pose when the
  dog / event 5 lock the player (CANDIDATE).

### S8d in Azahar (2026-12-07, build pass-20261207-214413 at 89329c3)
- run11a (stage5_s8d_tron, STAGE "stage 5 area 0 1836 -1 5045 2048", m3_24's
  flags without 0x640): area 0 loads variant b, Tron in slot 15 and the dog in
  14; the talk plays line 1 (0x640 at frame 365) and line 11. Matches m3_24.
- run11b (stage5_s8d_dog, STAGE "... 1888 -1 5215 3072", + 0x640): the dog's
  state 4 sequence, line 4, 0x641 (frame 420), flag 1 and 0x7E1 / 0x7E8
  cleared (422), event 5 (dog 4 -> 5, teleported to (1936,4191), released;
  Tron 4 / 2 / 3), lines 7, 9, 5 and 0x47F (1490). Flag diff = oracle
  m3_24 -> m3_25 exactly (+0x1 +0x47F +0x641, -0x7E1 -0x7E8).
- Line 8 is missing: record 2's callback 0x8010127C opens it at counter 0
  (unconditionally, as in the original) while line 7 was still open (closed 3
  frames later; the route answers every 12 frames), and the port's 0x8005382C
  refuses while a window runs. CANDIDATE: whether the original replaces or
  refuses there is untraced.
- Heading: at (1888,5215) the port's action check (0x800411DC, probe p - rsin*d)
  needs heading 3072 to face the dog; 1024 faces Tron. RESOLVED 2026-12-10
  (oracle m3_24): 3072 talks to the dog, 1024 talks to Tron; the earlier note
  that the original talked to the dog facing 1024 was wrong. See GAPS_10_11_12.md.
- Line 8: FIXED 2026-12-10. The original 0x8005382C replaces an open window
  (oracle: line 8 opens 90 frames after line 7 with line 7 still up), so event 5
  now stops an open dialogue before opening a line.
- Fixed on the way (89329c3): the dog and event 5 called 0x80042238 every
  tick; its +0xBD 0x40 zeroed the pad, so no talk ever started.

## S9: the attack begins (2026-12-07; static R3_ST03 / R3_ST04 / R3_ST05)
Oracle saves (flag diffs, MSB-first bit order):
- m3_25 -> m3_26 (ST03 area 2): +0x17, +0x7E4, +0x7E8; -0x640, -0x641, -0x7C2,
  -0x7E2, -0x7E3, -0x7E5.
- m3_26 -> m3_27 (Roll's talk): +0x6, +0xB.
- m3_27 -> m3_28 (ST04 area 0): +0xF, +0x609..0x60D, +0x7E3, +0x7E5, +0x7E6; -0x7E8.
- m3_28 -> m3_29 (ST05 area 1): +0x9, +0x38E, +0x607, +0x608, +0x7E1, +0x7E2,
  +0x7E8; -0x60A, -0x60C.
Flag 22 is clear on this route (scene 3 takes its non-22 paths).

### ST03 area 2 (ported, 5692d69)
- Update 0x80100BF8 state 0: flags 1 and 2 -> event 8 scene 3 (0x800C4C4C = 3),
  state 2; flag 0x17 -> set 12, state 2; flag 6 -> set 16, state 255.
- State 2 (0x80100DD0): flag 6 -> 255; 0x604 -> clear it, event 8 scene 4.
- Event 8 scene table 0x80115370: scene 3 = 0x80103578 (states 0x801000D4),
  scene 4 = 0x80102DBC (states 0x8010008C).
- Scene 3: message 94 (Servbot "Aye-aye, Miss Tron! Up and away!"), set 11,
  timeline 0x801162EC, camera 0x8011630C (0x8011639C with flag 22), player walk
  to (5899,-1,24223) heading 465 (flag 22: (7388,-1,20544) 1436); at countdown
  5 the next record and set 11's slot 0 +9 = 3; at the timeline end message 71
  (Roll "Oh, MegaMan!!"), set 12, Roll / slot 1 headings 1895 / 1831 (3000 /
  2048); the player turns toward Roll (0x80031BEC from +0x438, step 32); flag
  0x17. Skip: targets (5648,-1,23933) 4047 (flag 22: (7130,-1,20733) 789).
- Set 12 slot 0 is Roll, class 5 v2 with +3 = 4 (behaviour 5, 0x8010ACFC): the
  talk sets 0x604 (one tick after the target is taken) and turns her toward the
  player at |delta| / 8.
- Scene 4 (18 states): focus camera on Roll (320, yaw Roll->player, pitch -48),
  message 95 ("Where's Gramps!?"), camera 0x8011644C / timeline 0x8011642C,
  walk to (6333,-1,20521) 3560, set 13, sound 336, ships (+9 = 2 on slots 1..3;
  family 0x60 class 0x0C, not ported), 0x609 -> Roll, message 53 ("There goes
  one!"), set 14, 360-tick countdown with the 0x801164E4 {count, sound} table
  (36 positional sounds 208 / 161 / 164), message 54 at 150 ("They're
  attacking the city!"), 0x607 from Roll (set 14, behaviour 3 turn to
  (5784,19396)), message 55, set 15, Roll runs to (6145,24474) (behaviour 4)
  -> 0x607, message 57 ("Roll!"), then flags 6, 0xB, set 16.
- Roll class 5 variant table 0x801142F0: v2 = 0x8010A594; +3 -> behaviour
  (table 0x8010024C): 0 -> 0, 1 -> 2, 2 -> 3, 3 -> 4, 4 -> 5.

### ST04 area 0 (ported, b89f744)
- Flag 6 -> set 3 (0x80101E68, table 0x8010C010). Slot 1 is Roll, class 5 v1:
  the shared v1 column 0x80104B6C (states 0x8010C974). Init 0x80104BA8 sets
  flag 0xF (the source of m3_28's +0xF), animation 2; behaviour 0
  (0x80104E28) runs at 448 toward (-3580, 2960) and releases her within
  sqrt(2048).
- 0x609..0x60D come from area 0's first pass with flag 12; the door bits from
  row 13 (flag 2; door list 7,1,2,5,4,3,6).
- Open: the north gate's way to stage 5 area 1. Area memory
  0x80160000..0x801AFFFF is identical in m3_15 and m3_28 (no variant swap).

### ST05 area 1 (ported: scene 1 e6bbd28, scene 2 e712506)
- Update 0x80106E38 state 0: 0x8003AC9C(0x80048C60(0x80130A3C), 0x000B0E00);
  flag 89 -> state 5; flag 9 -> 3; else event 0x0E with 0x800C4C4C = 1, door row
  0x80130A2C (list 0x801309B4), 0x80107CEC, state 1. State 1: 0x611 -> event
  0x0E scene 2, state 2. States 2..5 are S10 (0x620 -> 0x621 + event 6;
  0x660 -> flag 89 + event 7; 0x80105C18(6) + row 0x80130A34).
- Event 0x0E handler 0x80103A58: scenes 0x8012F458 = {0x801052D8, 0x80103B10,
  0x801038C4}, then up to eight tasks at 0x80137E18 (12 bytes: +0 active, +4
  function; 0x8010602C(slot, n) installs task n from 0x80130638, 0x80106074
  stops one, 0x80106098 clears all).
- Scene 1 (0x80103B10, states 0x801000CC): 0: camera 0x801302AC, timeline
  0x80130224, 0x80105C18(3), tasks 4..7 on slots 0..3; 1: subphase 2 -> flag
  0x60C; 2: 0x60F -> sound 3, stop slots 0..3, task 8 on slot 0, clear 0x60F,
  0x80105D08, 0x80105C18(4), next record; 3: record byte 1 == 9 -> flag 0x607;
  4: 0x60F -> clear, countdown 30; 5: player targets (1016,-1,7587) heading
  2048, +0x448 = 0, 0x80105F2C(3/4/5), 0x80105D08, 0x80106098; 6:
  0x80105C18(5); 7: message 4, event off, player release, flag 9. Skip in
  states 2..4 -> state 5.
- Tasks: 4 = 0x80104774, 5 = 0x80104BD0, 6 = 0x80104E08, 7 = 0x80104FFC,
  8 = 0x80103E68 (scene 2's: 9..11 = 0x80104000 / 0x80104250 / 0x801044F4).
  The cooked event14.l3cs has timelines 0x80130184 / 0x80130224 and cameras
  0x80130194 / 0x801302AC.
- Ported (e6bbd28): tasks 4..11 hand off through temp flags 0x607..0x60F,
  0x619, 0x61D, 0x61F (0x61F from Roll class 5 v3 behaviour 2, 0x80110154).
  Class rows are per-class pointers (0x8012D9C4): class 5 -> 0x8012D8E4 (v3 =
  0x8010FE10, behaviours 0x8013132C), class 0x24 -> 0x8012D964 (v2 = 0x801169F0).
  Host run: lines 7, 6, 9, 8, 10, 11, 12, 13, 22, 23, 24, 25, 14, 15, 0..3, 4;
  temp flags left = m3_29's (0x607, 0x608, 0x609, 0x60B, 0x60D; the stage load
  clears 0x600.., m3_27 has none). Area 1's messages: ..\mess\st05_01.msg.
- Scene 2 (0x801038C4, e712506): hold the player, +0x448 = 53, clear 0x60A,
  message 40 (a non-text card), then 0x620 and 0x52D.

## S10: the Servbot tanks (2026-12-08; static R3_ST05; partly ported)
- 0x611 (scene 2's trigger) is set at 0x80123094 (sub 0: 0x800318D8, flag
  0x611), behaviour 6 of the table at 0x80132188 (0x80122BA4 .. 0x80123124).
- Tanks: set 4 slots 3..5 (class 0x1C, +3 = 0x80..0x82) with Servbots class 0
  (+3 = 0x30) in slots 0..2; set 5 (S10) slots 0..2 class 0x1C +3 = 0x20..0x22.
  Class 0x1C v0 = 0x801137AC (states 0x801313DC: 0x801139EC, 0x80113E6C,
  0x801145D0, -, 0x801144D4, 0x801143D8), about 3200 instructions / 30
  functions up to 0x801169F0. Not ported yet.
- Area 1 states 2..5 and event 6 ported (5afb7b4): 0x620 -> 0x621 + event 6
  (0x801017C4: record 0x8012E7FC, timeline 0x8012EE28 / camera 0x8012E874; fade;
  records 0x8012E7E8 / E810 / E824 / E838 / E84C / E860 (family 0x40 class 0
  v0 / v1 and class 9 v6, 0xE0 class 0x0F, three 0x20 class 0x0C v6), timeline
  0x8012EE38 / camera 0x8012E8E8 (23 records, own callbacks); end: area request
  0x801028D0(1) = stage 5 area 1 at (1024,-1,7136) heading 2048, camera
  0x8012EDE0, large actor 0x80031498 at (1024,-1,8448) (S11's mech), sound 6;
  0x386). State 4 waits 0x660 -> flag 89 + event 7 (after the first Tron fight,
  outside 1.0: not ported).
