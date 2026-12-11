# G10 slice check: the junk shop reward chain (DIAGNOSTIC boot, reward flags NOT preset)

- STAGE="stage 4 area 1 -150 -1 420 0": the junk shop (ST04 area 1), 93 units south
  of the wife (set 6, record 0, (-150,-1,327), message 186), facing -z.
- FLAGS=stage4_s6_junk.flags: the oracle's flags in m3_11_st09_husband_saved (after the
  rescue: 0xC, 0x397, 0xE, 0x16), below 0x600. It does NOT contain 0x22, 0x24, 0x2F3,
  0x558 or 0x5D8.
- Route stage4_s6_junk.txt: three A taps (the talk), `ffffd 1` (advance the dialogue and
  keep the FIRST choice: "MegaMan"), then wait for 0x22 (34), 0x24 (36), 0x558 (1368),
  0x2F3 (755) and 0x5D8 (1496).
Expected (oracle m3_11 -> m3_12): 0x22, 0x24, 0x558 + 0x5D8 (the setter's mirror, VERIFIED
from 0x8001DA8C), 0x2F3, 0x1FF, 0x7E1; the other 0x16 clear is ST04's first pass.
Messages 186 -> 187 -> 188 ("You got: Mine Parts Kit!") -> 189 -> 190 (name) -> 191.
