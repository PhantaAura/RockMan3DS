# S8b slice check: the door guard, event 0x0D, City Hall and event 0x0B (DIAGNOSTIC)
- STAGE="stage 6 area 0 500 -769 2400 2048": the plaza in front of City Hall's door
  guards (726/274, -769, 2222), facing -z... (heading 2048 faces +z; the guards
  stand at z 2222, below the spawn: CANDIDATE spot, tune from the trace).
- FLAGS=stage6_s8b.flags: S8a's flags plus 0x5 and 0x38C.
- Route: two A taps (talk to a guard -> 0x605), then wait for flag 2 (City
  Hall's event 0x0B), then 0x38B (907, its end).
Expected (static, M3_ROADMAP S8): 0x605 -> event 0x0D (line 10, guard walks,
line 11 clears 0x7E1, 0x604) -> cut to stage 6 area 1 -> flag 2, event 0x0B
(lines 12..18) -> 0x38D and 0x38B.
