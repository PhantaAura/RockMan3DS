# S8b slice check: the door guard, event 0x0D, City Hall and event 0x0B (DIAGNOSTIC)
- STAGE="stage 6 area 0 726 -769 2380 0": 158 units in front of door guard 3
  (slot 3 of set 0, (726,-769,2222)), facing it (heading 0 faces -z).
- FLAGS=stage6_s8b.flags: S8a's flags plus 0x5 and 0x38C.
- Route: two A taps (talk to a guard -> 0x605), then wait for flag 2 (City
  Hall's event 0x0B), then 0x38B (907, its end).
Expected (static, M3_ROADMAP S8): 0x605 -> event 0x0D (line 10, guard walks,
line 11 clears 0x7E1, 0x604) -> cut to stage 6 area 1 -> flag 2, event 0x0B
(lines 12..18) -> 0x38D and 0x38B.
