# Gap G2 + G4 slice check (DIAGNOSTIC)
- STAGE="stage 6 area 1 0 -1 -380 0" (City Hall, north of its door (0,-16,-544) -> stage 15 area 2 (-896,-1,240)).
- FLAGS=stage6_cityhall_exit.flags: S8b done (0x2, 0x38B, 0x38D, 0x604) plus stage-local 0x605/0x606/0x60A (CANDIDATE state).
- Route: through the City Hall door, across the ST0F hallway room (x -1024..896, z 0..896) and south down
  its corridor through door 3 (0,0,-288) -> stage 6 area 0 (512,-769,2496). Both doors face -z,
  so each steer is followed by A taps (ffffb presses no A; the gate 0x80051970 needs it).
Expected: stage_load stage=15 area=2 (not stage_request_held); at that load # stage_arrival
local_flags_before>0 (0x605/0x606/0x60A), local_flags_after=0 (the boot arrival has no carry: 0/0); then stage_load stage=6 area=0 without event 0x0D (0x605 cleared).
Oracle m3_19 (stage 15 area 2) not yet read (the oracle was busy with a native build).
