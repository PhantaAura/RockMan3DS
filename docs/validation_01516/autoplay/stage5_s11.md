# S11 check: event 6 -> Tron's mech (DIAGNOSTIC)
STAGE="stage 5 area 1 1024 -1 6000 2048", FLAGS=stage5_s11.flags: oracle m3_31's story
flags below 0x600 (without 0x1FF) plus temp flag 0x620 (set by event 0x0E scene 2 in the
original; m3_32 shows 0x620 / 0x621 survive event 6's reload), so area 1 state 2 starts event 6.
Route: answer event 6 while waiting for 0x386 (902), then fight (ffffa targets the mech).
Expected (oracle m3_31 -> m3_32): 0x386, 0x621, 0x611 (0x52D not ported); area 1 reloads with
EBD 01c ("# area_variant,stage=5,area=1,variant=c"); the mech appears at (1024,-1,8448) with
life 4096, flags 0x19E, zone 1 / target 1 ("# st05_mech" lines), then behaviour 1 picks
zones / attacks. m3_32's mech: state 1, behaviour 1, +0x444 28, +0x448 0x20, +0x520 2043.
