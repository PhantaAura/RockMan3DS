# S5 slice check: talk -> 0x60C -> event 0x17 -> flag 12 (DIAGNOSTIC)

Diagnostic boot (PROCESS.md slice check), not a story state:
- STAGE="stage 9 area 0 22624 -577 7424 3072": ST09 area 0 at the spot
  where the original player stands to talk (oracle save m3_10: player
  (22624, -577, 7424), man (22794, -577, 7424) state 1 action 0). The man
  stands on a raised level (y -577) 192 above the surrounding floor; the
  approach (and the step up) belongs to the full route. Heading 3072 faces
  +x (the action probe runs along -sin/-cos of the heading).
- FLAGS=stage9_s5_talk.flags: area 0's region-0 defeat flags 0x611..0x621
  (class 20/03 and 20/19), so E0/00 spawns none of them (CANDIDATE state:
  the fight itself is verified separately, run64: 0x613, 0x61A..0x621).
- Route stage9_s5_talk.txt: three A taps (the talk; ffffd only advances an
  open dialogue), then ffffd 1 (advance) and wait for flag 12.
- Oracle m3_11 (after the event): player (22626, -577, 7563) facing 2401
  (event 0x17's end target), man at his exit (22789, -385, 9883).
Expected: st09_trapped_man flag=1548 (0x60C), st03_event8 event=23 states
0..3, story_flag 0x60D, 0x00C, then 0x397.
