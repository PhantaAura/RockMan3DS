# S8c slice check: back in the plaza, event 0x62 (the dog chases Tron) (DIAGNOSTIC)
- STAGE="stage 6 area 0 518 -769 2319 0": the player's spot in event 0x62 (0x80107F24
  state 0), in front of City Hall.
- FLAGS=stage6_s8c.flags: S8b's flags plus 0x2, 0x38B, 0x38D, 0x605.
- Route: wait for 0x3E2 (994), advancing lines.
Expected: area 0's update (flag 2) starts event 0x62 and sets 0x47; Tron's line 18,
the run, the player's 19, Tron's 20 at her second spot; 0x3E2 at the end; area
state 0 -> set 1 (flag 0x47).
