# S9 slice checks: the attack begins (DIAGNOSTIC)
Flags: oracle saves' story flags below 0x600 without 0x1FF (door bits and temp
flags come from the stage inits).
1. stage3_s9: STAGE="stage 3 area 2 5899 -1 24400 0", FLAGS=stage3_s9.flags (m3_25).
   Answers scene 3's lines, waits for 0x17 (23), steers to (5921,20440) in front
   of set 12's Roll (5921,20278), three A taps, answers scene 4's lines, waits for 6.
   Expected: event 8 scene 3 (94, 71) -> 0x17; Roll's talk -> 0x604 -> scene 4
   (95, 53, 54, 55, 57) -> 6, 0xB (m3_25 -> m3_26 -> m3_27).
2. stage4_s9: STAGE="stage 4 area 0 -3584 -1 8704 0" (m3_28's spot), FLAGS=stage4_s9.flags
   (m3_27). Expected: set 3, Roll class 5 v1 sets 0xF and runs to (-3580, 2960).
3. stage5_s9: STAGE="stage 5 area 1 5634 -1 -1800 2048", FLAGS=stage5_s9.flags (m3_28).
   Expected: event 0x0E scene 1: 7, 6, 9, 8, 10, 11, 12, 13, 22, 23, 24, 25, 14, 15,
   0..3, 4; flag 9 and 0x38E; temp flags 0x607 / 0x608 / 0x609 / 0x60B / 0x60D (m3_29).

## Azahar results (2026-12-08, pass-20261207-234026, VERIFIED against the oracle flags)
- stage3_s9 (run12a, 15:21): lines 94, 71 -> 0x17 (frame 235); Roll's talk -> 0x604 (frame 1927);
  scene 4: 95, 53, 54, 55, 57 -> flags 6 and 0xB (frame 3609). Oracle m3_25 -> m3_26 (+0x17) and
  m3_26 -> m3_27 (+6, +0xB); the temp flags 0x7E4 / 0x7E8 are not traced.
- stage4_s9 (run12b): set 3, 0xF and 0x609..0x60D; Roll v1 runs to the north gate and is released at
  frame 181 (m3_27 -> m3_28).
- stage5_s9 (run12c): event 0x0E scene 1 lines 7, 6, 9, 8, 10, 11, 12, 13, 22, 23, 24, 25, 14, 15,
  0..3, 4 in order; flags 9 and 0x38E at frame 3489; temp flags 0x607 / 0x608 / 0x609 / 0x60B / 0x60D
  set, 0x60A / 0x60C clear, as m3_29.
