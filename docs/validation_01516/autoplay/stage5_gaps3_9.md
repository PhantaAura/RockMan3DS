# Stage 5 gaps 3 / 9: autoplay runs (2026-12-10 .. 12)

Branch claude/gaps-5-3-9. Routes: stage5_s10.txt / stage5_s11.txt / stage5_s11_win.txt.

## Verified (Azahar, native)
- Game over, end to end (run13m, 14e9749): fade 11 (status 6, committed) -> sub 1 waits 120 ->
  sub 2 GAMEOVER.BIN, ST00 music bank opened at load (ready=1), sound 0x41, fade 2 -> sub 4 jingle
  plays and ends on its own (SsIsEos, no Start) -> fade 10 -> sub 5 -> sub 6 -> front end.
  Fixes: a9ada4c (event 6's reload kept the fade globals; jingle bank opened on any stage).
- S11 ground wave hurts the player (behaviour 7, 0x8011BF0C / 0x8011CC64): run13j, run13l.
- S10 first tank hit sets 0x605 and 0x610 by play (hit handler 0x80116380, message 5):
  runs10d 4359, runs10e 4310, runs10f 4739.

## Not reached
- S11 win (0x660) with damage on. Best: run13l, mech 4096 -> 1672 before the player (80 hp) died.
  run13n (wave-dodge hold): 4096 -> 3088; no damage after 8359.
- S10 key (0x611 -> scene 2 -> 0x620 -> event 6). Rider bullets (packet 0x08000005, 5 each) and the
  tanks take the player from 80 to 0 in ~1000 frames; no tank's life (+0x6E) dropped in runs10e/f.
  The key moves between riders often (holder 4 -> 1 -> 0 -> 2 -> 0 in runs10e).
- Player damage path checked: invulnerability +0x110 only after a knockdown; armor +0x16C cuts
  damage by armor/4. The presets give no armor (CANDIDATE: a real player at this point may have some).

## Autoplay changes on the way
757f8c5 (0xFFFF7 no raw keys), 14e9749 (S10 targets the key holder's tank), 18c34bb + 3d7b87d
(hold the slide through the wave; S10 stand-off 700).

## Update 2026-12-13: post-fight chains verified with DIAGNOSTIC / CANDIDATE armor
Route step "1 ffff6 4 0" (9d2add7) sets player armor +0x16C = 4 (each hit 1; damage logic
0x8004174C unchanged; autoplay routes only). Real difficulty is for a human on hardware.
- Gap 9, run13o (9d2add7): S11 win route, mech behaviour 11 (defeat), 0x660 by play at 10121.
- Gap 3, runs10i (0a806e2 + 265225d: key holder targeted within 4000, 20 fight cycles):
  0x605 / 0x610 at 4677, 0x611 (key picked up) at 41952, 0x52d / 0x620 / 0x621 (scene 2) at
  41962..41963, 0x386 (event 6) at 45950. Tanks 0 and 2 destroyed; player at 34 hp.
- Not covered here: the S10 riders and the key are not drawn (docs/1_0_BLOCKERS.md B1).
