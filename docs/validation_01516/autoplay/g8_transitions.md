# G8: the untraced transitions, played through on Azahar (DIAGNOSTIC boot once per route)

Each route boots once (STAGE + FLAGS of the first step route it starts from), then plays
straight through every stage load with no further boot or preset. Azahar, Old 3DS mode,
build pass-20261210-165329-m2-01516 (claude/gaps-8-1 at 56a024b code). Not physical hardware.

| Route | Covers | Boot |
|---|---|---|
| g8_r4_s5_to_s7 | S5 approach to the man's ledge, the talk, ST09 → ST03 → ST04, junk shop (G10), S6, S7 | stage 9 area 0 (17152,-769,4992), stage9_s5_talk.flags |
| g8_r1_s7_to_s8c | S7 → ST04 gate → ST05 area 0 (S8a) → ST05 door 4 → ST06 plaza → guard (S8b) → City Hall → ST0F → plaza (S8c) | stage 4 area 0 (-3600,-1,3600), stage4_s7.flags |
| g8_r2_s8c_to_s8d | ST06 → ST05 area 0 → Tron behind the pole → the dog (S8d) | stage 6 area 0 (518,-769,2319), stage6_s8c.flags |
| g8_r3_s8d_to_s9 | the dog → ST05 door 1 → ST04 → ST03 area 2 (S9) → ST04 → north gate → ST05 **area 1** (event 0x0E) | stage 5 area 0 (1888,-1,5215), stage5_s8d_dog.flags |

## Port bug found and fixed (56a024b)
The ST04 north gate (door 1) always led to ST05 area 0. ST04's area setup 0x80100268 rewrites
door 1's destination area to 1 while flag 6 is set and flag 44 is clear, and door 7's stage to
3 or 27 by 0x800C1B62. Ported as `st04_area_setup_doors_80100268` (source_st04.h), called on
each ST04 area load (0x800C1B62 passed as 0, CANDIDATE). Oracle RAM: 0x8010AABB (door 1's area
byte) is 1 in m3_28 and 0 in m3_06 / m3_15. Host test test_source_st04_doors.

## Results

### g8r3 (2026-12-11 17:10): PASS, VERIFIED against the oracle flags
- Dog (0x641, flag 1 at frame 482), event 5 → 0x47F (1550).
- ST05 door 1 → stage_load 4 area 0 (-3584,-1,3072), local_flags_before=6 → 0.
- ST04 door 7 → ST03 area 2 (6144,-1,24576), local 9 → 0. S9 scene 3 → 0x17 (8210); Roll's talk
  0x604 (10502); scene 4 → flags 6 and 0xB (12155) (= m3_25 → m3_27).
- ST03 door 1 → ST04 (-3584,-1,8704), local 2 → 0; Roll sets 0xF (16805) (= m3_28).
- North gate (-3584,2880) → **stage_load 5 area 1** (the 56a024b fix), event 0x0E scene 1;
  flags 9 and 0x38E at frame 22174 with the player at (1016,-1,7587) = oracle m3_29's position;
  temp 0x607/0x608/0x609/0x60B/0x60D set as m3_29. The S10 tanks then start shooting.

### g8r1b (16:42): S8a and ST05 → ST06 PASS; S8b talk missed (route)
- ST04 gate → ST05 area 0, local 12 → 0; event 0x0C: 0x607/0x608/0x609 pulses, 0x60E, 0x606,
  flag 5 and 0x38C at 3873 (= m3_15 → m3_16).
- ST05 door 4 (1024,9408) → ST06 area 0 (512,-9728), local 4 → 0.
- Plaza: up the east stairs (x ~3072, y -1 → -769), then to the guard; the A taps came at
  (763,2305) heading 712 (the S8b spot faces -z) and did not start the talk. Fixed in 2f56bfc.

### g8r2b (16:52): ST06 → ST05 PASS; dog talk missed (route)
- Event 0x62 → 0x3E2 (691); plaza → east stairs down → ST06 south door (512,-9920) →
  ST05 area 0 (1024,-1,9216), local 3 → 0.
- Tron behind the pole: 0x640 (3694). The steer onto (2028,5215) — the dog's own spot — walked
  through the dog and the A taps missed. Fixed in 2f56bfc (stand west of it, facing +x).

### g8r4 (18:11): the man's ledge not reached (route)
- The ST09 waypoints (from stage2_s5_full) go down the ramp at x 20736 to the y -385 level and
  stop at (22797,-385,7713) against the man's ledge (block top -577, 192 up; the man is at
  (22794,-577,7424)). No talk, so no flag 12, and ST03's door 1 to ST04 then answers LOCKED.
  Fixed in 2f56bfc (jump B+Up onto the ledge). stage2_s5_full / stage2_s5_fight have the same
  approach and the same gap.

### g8r4c (22:2x, boot with stage9_s5_r4.flags): ledge talk, ST09 -> ST03 -> ST04 PASS; junk-shop reward not reached
- The man's talk: flags 0xC and 0x397 at 3648/3649, player (22626,-577,7563) = oracle m3_11.
- ST09 door -> ST03 area 2 (7552,-1,20480), local 21 -> 0; ST03 door 1 (6144,24768) -> ST04 area 0
  (-3584,-1,8704), local 2 -> 0 (the door now opens: flag 14 picks door state 13). ST04 door (-4160,4216)
  -> the junk shop (-64,-1,416).
- The junk-shop lady's reward (0x22 etc., gap G10) never fired: the route waited 4500 frames for 0x22
  and moved on. Everything after that point (ST03 S6 body, S7 flag 0x20) is the G10 / S6 slice, not G8.
  The route wait for 0x22 is not a G8 transition.

### g8r1c (S8a, S8b, City Hall exit): PASS
- ST04 gate -> ST05 area 0 (local 12 -> 0): flag 5 and 0x38C at 3873. ST05 door 4 -> ST06 (local 4 -> 0).
- Guard talk (from the facing step at (726,2222)): 0x605, 0x607, 0x38D (9541), then City Hall area 1
  flag 0x2 (9544) and 0x38B (11643).
- City Hall exit -> **stage 15 area 2 at (-896,-1,240) heading 0** (local 4 -> 0): the ST0F request is
  honoured, so the "stage_data_absent" hold in G2 is stale on this branch's build. Then stage 6 area 0
  (512,-769,2496) with 0x3E2 at 13432 (= S8c m3_20).

### g8r2c (route had the dog approach at heading 2872): ST06 -> ST05 PASS; dog talk missed again
- 0x3E2 (691), ST06 south door -> ST05 area 0 (local 3 -> 0), Tron's 0x640 at 3709 (1828,-1,5141).
- The ffffb 1960 step stopped at (1934,-1,5211) with heading 2872 (the dog talk needs 3072, see
  FINAL_1_0_COMPARISON S8d note). Route now approaches via (1888,5110) -> (1888,5215) -> ffffe 1960 5215
  so the walk is straight +x. Rerun queued as g8r2d.

### g8r2d / g8r2e (dog talk, two more tries): ST06 -> ST05 and Tron's 0x640 pass; the dog talk is still not reached
- g8r2d (approach (1888,5215), then ffffe 1960 5215): stopped at (1981,-1,5226) heading 2928; no 0x641.
- g8r2e (ffffe toward (2300,5215)): the player walked on to (2321,5219) heading 3228 without the dog blocking,
  so the dog is not standing at (2028,5215) when Tron's talk ends (it moves). No 0x641.
- The dog talk itself (0x641, flag 1, 0x47F) is verified by g8r3 from a boot at the dog; what is open is only
  the route's approach to a moving dog (G11 "S8d heading"). A fix needs the dog's position from the trace
  (the trace has no NPC positions): next step is a shorter probe that logs it. Route left at the g8r2e version.

## Not compared
Positions other than m3_29's; the hallway's story-variant EBD; temp flags 0x7E*/0x7C* beyond
what the stage inits set.
