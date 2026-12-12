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

## Not compared
Positions other than m3_29's; the hallway's story-variant EBD; temp flags 0x7E*/0x7C* beyond
what the stage inits set.
