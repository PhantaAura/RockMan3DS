# S6 slice check: Roll at the car -> event 0x60 -> workshop -> event 0x61 (DIAGNOSTIC)

Diagnostic boot (PROCESS.md slice check):
- STAGE="stage 3 area 2 5870 -1 20100 0": ST03 area 2, the player 146 units
  in front of Roll at the support car ((5870,-1,19954), record 0x80116754),
  facing her (heading 0 faces -z).
- FLAGS=stage3_s6.flags: the oracle's flags in save m3_12_st04_mine_parts_kit
  (after the junk shop reward): 0x22, 0x24, 0x2F3, 0x558 and the earlier
  story flags.
- Route stage3_s6.txt: three A taps (talk to Roll), then wait for
  0x45 (event 0x60 end), 0x46 (event 0x61 start), 0x52A (the card, block 177),
  and 0x3E1 (event 0x61 end; CANDIDATE: 0x380 + event, as for events 8 / 0x17).
  The wait steps advance dialogue and answer choices with the last option
  ("explain again?" -> No; the workshop menu -> Leave).
Expected: area 2 spawns Roll v6 into slot 0, then area state 4 and event
0x60 (messages 13..17), then 0x45. The workshop runs blocks 30 (0x1A, 0x4CB,
clears 0x558 / 0x5D8 and 0x24), 31, the 32 menu, then 28. Event 0x61 follows
with 0x46 and messages 177..185 (0x23, 0x52A); Roll then becomes the generic
NPC (message 92).
