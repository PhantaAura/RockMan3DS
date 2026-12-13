# 1.0 blockers

## B1 S10 riders

The Servbots riding the S10 tanks, and the key they pass between them, run on the
3DS as logic only: nothing draws them. On screen there are tanks, but no Servbots,
key throws or key. This is the "missing Servbot fight". The oracle has no separate
Servbot boss between S10 and S11. Story flags at 0x800BE378 in the saves:
m3_29 mission start +0x607/0x608/0x38e; m3_30 tanks split +0x605/0x610; m3_31
"blue_down" changes no flags (a tank goes down); m3_32 Tron fight start +0x611 (key),
0x620/0x621 (scene 2), 0x52d, 0x386 (event 6).

Oracle saves: psxrecomp-lab/MMLUSRecomp/saves/m3/m3_29_st05a1_mission_start,
m3_30_st05a1_tanks_split, m3_31_st05a1_blue_down, m3_32_st05a1_tron_fight_start (.pst; the
2 MB main RAM is the zlib stream of that size).

Original code (ST05 overlay). Decomp files are in ~/Desktop/3DSPORTS/MegaManLegendsDecomp/src/r3_st05/:
- Rider, class 0x1A (family row 0x8012D95C, v0 0x80111898), r3_st05_11898.c. States table
  0x80131380: init 0x80111CEC (0x80031418), tick 0x80111F80 (next-behaviour tables 0x80100434,
  0x80131398), release 0x80112230, state 5 0x8011214C. Behaviours 0x80131398: 0 0x80112264,
  1 0x80112284 (ride), 2 0x80112444 (hit / fall / death, drops the key when +0x0F & 0x40),
  3 0x801126CC (aim and throw at the player, table 0x8010045C), 4 0x80112B58 (0x80100474,
  0x801313C8), 5 0x80113100 (key receiver, subs 0x8010048C), 6 0x801132AC (key holder: hop and
  throw), 7 0x801134E0, 8 0x8011366C (0x801004A4). Lines 30..38 of st05_01.msg are the riders'
  ("Here comes the key!" .. "I got the key! I better run!"); their caller is UNKNOWN.
  NOTE: the port's St05Rider numbers some behaviours differently (its 7 = receiver, 8 = holder);
  check against the table above.
- The rider's second object (+0x36C, class 0 +3 = 0x40; class 0 row 0x8012D8C4, v0 0x80107E08):
  the thrown "hop" is its behaviour 18, 0x8010A21C (r3_st05_5E2C.c).
- Key, family row 0x8012DB60, 0x801228EC (r3_st05_228EC.c): states 0x80132184 (0x80122A9C init,
  0x80122BA4 tick, 0x80122C34), behaviours 0x80132190 (0x80122C54 fall, 0x80122E60, 0x80122E88,
  0x80122FE4, 0x80123094 pickup: 0x800318D8 + flag 0x611 -> event 0x0E scene 2, 0x80122E74).
- Key pass in tank state 1: 0x80113E74 (pairs 0x801317C0, distance^2 < 0x800000).
- Tank hit handler: 0x80116380 (r3_st05_13E6C.c). It sets 0x605, and on the first hit message 5
  plus 0x610.
- Rider bullets (class 46, 0x80126940 with +3 & 0x40; mover 0x80126D98, r3_st05_24E28.c).

Where the port keeps them logic-only (branch claude/gaps-5-3-9, merged with gaps 3/9):
- include/legends3ds/source_st05_tanks.h: St05Rider, step_st05_rider, init_st05_rider_80111cec,
  St05Key, St05KeyPass (host-tested).
- include/legends3ds/runtime_session.h: St05RiderRuntime / st05_riders_ (one per tank slot; the
  riders share their tank's st03 slot and have no model), St05KeyRuntime / st05_key_
  ("CANDIDATE: not drawn"), st05_bullets_.
- src/world/runtime_session.cpp: spawn in spawn_st03_record (class 0x1C branch: the rider is made
  with its tank; tank 2 makes the key and gives tank 1's rider the key bit),
  update_st05_riders_and_key, update_st05_bullets.
- The closest drawn path to reuse: S8a's Servbots (class 0 v5) as st05_actors_ via
  st03_object_models_ (spawn_st03_record, the st05_actor branch).

CANDIDATE stand-ins still in the logic: rider behaviours 3 / 6 map back to 1; behaviours 4, 5
and 7 are unread; the receiver's +0xCA = 16; turns are immediate; the key is hidden during the
pass; the bullet spread and life are simplified. Rider models and animations: not looked up yet
(EBD rows for class 0x1A and the key family, in the ST05 area 1 EBD).
Evidence of the logic: runs10d..g (Azahar) set 0x605/0x610 by play; 0x611 is open (Gap 3).
