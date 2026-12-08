# S11 check: event 6 -> Tron's mech (DIAGNOSTIC)
STAGE="stage 5 area 1 5634 -1 -1800 2048" (stage5_s9's spot), FLAGS=stage5_s11.flags: m3_28's
flags (stage5_s9.flags) plus temp flag 0x611 (the key picked up after the tanks, S10). Area 1's
state 0 plays event 0x0E scene 1 (flag 9 must still be clear: with 9 set, state 0 goes to state 3
and event 6 is never reached), state 1 sees 0x611 -> scene 2 -> 0x620 -> state 2 -> event 6.
Route: answer dialogue while waiting for 0x620 (1568), then for 0x386 (902), then fight (ffffa
targets the mech). First try (m3_31 flags + 0x620) never started event 6 for that reason.
Expected (oracle m3_31 -> m3_32): 0x386, 0x621, 0x611 (0x52D not ported); area 1 reloads with
EBD 01c ("# area_variant,stage=5,area=1,variant=c"); the mech appears at (1024,-1,8448) with
life 4096, flags 0x19E, zone 1 / target 1 ("# st05_mech" lines), then behaviour 1 picks
zones / attacks. m3_32's mech: state 1, behaviour 1, +0x444 28, +0x448 0x20, +0x520 2043.
