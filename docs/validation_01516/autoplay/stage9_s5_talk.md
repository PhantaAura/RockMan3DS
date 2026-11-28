# S5 slice check: talk -> 0x60C -> event 0x17 -> flag 12 (DIAGNOSTIC)

Diagnostic boot (PROCESS.md slice check), not a story state:
- STAGE="stage 9 area 0 22794 -385 7700 2048": ST09 area 0, north of the
  trapped man (22794, -577, 7424), facing him.
- FLAGS=stage9_s5_talk.flags: area 0's region-0 defeat flags 0x611..0x621
  (class 20/03 and 20/19), so E0/00 spawns none of them (CANDIDATE state:
  the fight itself is verified separately, run64: 0x613, 0x61A..0x621).
- Route stage9_s5_talk.txt: walk to (22794, 7520), talk (ffffd 1), wait
  for flag 12.
Expected: st09_trapped_man flag=1548 (0x60C), st03_event8 event=23 states
0..3, story_flag 0x60D, 0x00C, then 0x397.
