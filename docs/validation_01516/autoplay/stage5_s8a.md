# S8a slice check: stage 5 arrival and event 0x0C (DIAGNOSTIC)
- STAGE="stage 5 area 0 5632 -1 -1536 0": the roadmap's arrival spawn from stage 4.
- FLAGS=stage5_s8a.flags: S7's flags (stage4_s7.flags) plus 0x20, without stage 4's
  temp flags 0x609..0x60E (the oracle shows the stage-5 load clearing them).
- Route: wait for flag 5, advancing messages.
Expected: area 0's update starts event 0x0C (0x80106CCC); set 0 (Tron + three
Servbots); messages 15..18; temp flags 0x606..0x609 / 0x60E; flag 5 and
0x38C at the end, then set 1.
