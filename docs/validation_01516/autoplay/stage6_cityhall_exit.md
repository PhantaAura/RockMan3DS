# Gap G2 + G4 slice check (DIAGNOSTIC)
- STAGE="stage 6 area 1 0 -1 -380 0" (City Hall, north of its door (0,-16,-544) -> stage 15 area 2 (-896,-1,240)).
- FLAGS=stage6_cityhall_exit.flags: S8b done (0x2, 0x38B, 0x38D, 0x604) plus stage-local 0x605/0x606/0x60A (CANDIDATE state).
- Route: through the City Hall door, across the ST0F hallway room (x -1024..896, z 0..896) and south down
  its corridor through door 3 (0,0,-288) -> stage 6 area 0 (512,-769,2496). Both doors face -z,
  so each steer is followed by A taps (ffffb presses no A; the gate 0x80051970 needs it).
Expected: stage_load stage=15 area=2 (not stage_request_held); at that load # stage_arrival
local_flags_before>0 (0x605/0x606/0x60A), local_flags_after=0 (the boot arrival has no carry: 0/0); then stage_load stage=6 area=0 without event 0x0D (0x605 cleared).
Oracle m3_19 (stage 15 area 2) not yet read (the oracle was busy with a native build).

## Result (g24run2, build pass-20261209-163507 = 2abe022 code, route 95e2211): PASS
- City Hall door: LOAD_REQUESTED at frame 132 -> stage_load stage=15 area=2 at (-896,-1,240)
  (no stage_request_held). # stage_arrival local_flags_before=6, local_flags_after=0; 0x604/0x605/
  0x606/0x60A gone, ST0F's door bits 0x7C2/0x7E2 applied by its own lock rows.
- Hallway door 3 at frame 870 -> stage 6 area 0 (512,-769,2496), local_flags_before=2 -> 0.
- Plaza: event 0x0D does not start (0x605 cleared); event 0x62 (98, the dog chase) starts and
  sets 0x47 at frame 873, as in oracle S8c (m3_20).
- Not compared: the oracle's m3_19 positions (oracle was busy); the hallway's story-variant EBD.
