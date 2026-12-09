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

## Azahar results (2026-12-08)
- run13a: m3_31 flags + 0x620 -> no event 6 (flag 9 sends area 1 state 0 to state 3). Route changed.
- run13b (pass 124151): scene 1 (9, 0x38E), scene 2 (0x52D, 0x620, 0x621), event 6 (0x386 at 7866),
  EBD 01c, the mech at (1024,-1,8448) life 4096 flags 0x19E zones 1 / 1 / player 8 = m3_32; first
  attack the ground wave (m3_32: anim 10, +0x444 28 just after it). No model (spawned before the swap).
- run13c / run13d: model fixes (spawn after the swap; class-40 decoders). run13d: the fight cycles for
  22000 frames, animations drive the subs, shots fly, but no damage (pose scale 0, proxy identities).
- run13e (pass 181544): buster hits take 24 each; phase bits 0x400 / 0x200 at 2048 / 1536; life < 0
  in zone 1 at frame 11608 -> behaviour 11, flag 0x660; parts burst, the body sinks, the blast, the
  mech is released at 11672 (state 2). The whole fight lasts 3740 frames.
- run13f / run13g: player life stays 80 the whole fight. Shots pass 0..30 units from the player
  point but the player hit proxy is never admitted.
- run13h (pass 203459): the gate trace shows +8 = 3 at every shot end (+0x110 0, lock 0): the
  diagnostic boot left player +0 = 0, so the event release 0x80042314 never returned the player to
  state 1. Oracle m3_26..m3_32: +0 = 3, +6 = 3, +8 = 1. Fixed in 20a0e9a (diagnostic boot carry).
  Also: missile bursts (0x801209F8, effect 7 / 0x80 / 0x42) and bullet sparks (0x80120A38) at each
  release, landing dust 0x8011CF8C (four 0x83 dusts).
- run13i (pass 225011): bullets take 4 per hit (item class 1 +0x0E, 0x801204C4), +0x110 counts the
  invulnerability after each (gate 01ff00), life 80 -> 0 in 20 hits by frame 10107, then player
  state 2 -> game over at 10305. The autoplay route does not dodge, so it dies before the mech
  (life 4096 -> 3784); the defeat path itself was shown in run13e (0x660 at 11608).
  Oracle: m3_32 starts the fight at life 29 / 80 (the tanks' damage), so a player who doesn't
  dodge loses here as well.
Open (CANDIDATE / not ported): the ground wave's player damage, effect drawing (shots are
markers), floor stand-in y >= -1, swept shot test, part points from the pose; a route that
dodges and wins with damage on.
