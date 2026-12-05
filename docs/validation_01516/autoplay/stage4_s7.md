# S7 slice check: the kids' secret meeting (DIAGNOSTIC)

- STAGE="stage 4 area 0 -3600 -1 3600 0": ST04 area 0 where the oracle save
  m3_14_st04_kids_meeting has the player, just south of the sneak line
  (z 3584), facing -z.
- FLAGS=stage4_s7.flags: the oracle's flags in m3_14 (below 0x800).
- Route stage4_s7.txt: Up+A from standing (A = Circle; the slow walk
  starts only from idle or a straight run: player action 1) across z 3584, then
  wait for flag 32 (0x20), advancing the
  kids' talk windows.
Expected (oracle from m3_14): area 0 spawns set 2 and the four 0x8001EB98 kids,
state 10. Crossing while slow-walking: state 11 -> 0x60F (state 12). Talks
72 (Jim) -> 0x611, 73 (Osh) -> 0x612, 74 (Bensley) -> 0x613, 75 -> 0x614,
76 -> 0x615, 77 (Jim) -> 0x20. Then set 28, and the kids walk off.
