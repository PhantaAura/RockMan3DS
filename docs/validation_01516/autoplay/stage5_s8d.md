# S8d slice checks: Tron behind the pole, the dog, event 5 (DIAGNOSTIC)
Flags: oracle save m3_24_st05_tron_pole below 0x600 / door bits left out (0x2 set,
0x1 clear); stage5_s8d_dog.flags adds 0x640 (Tron already talked to).
1. stage5_s8d_tron: STAGE="stage 5 area 0 1836 -1 5045 2048" (m3_24's spot, facing
   Tron at (1836,-1,5215)); three A taps (as S8b), ten 0xFFFFD dialogue steps, then wait for 0x640 (1600).
   Expected: area 0 loads variant B, spawns Tron (family 0x40 class 9) and the dog;
   line 1 sets 0x640, then line 11 (the dog's growl, camera on the dog).
2. stage5_s8d_dog: STAGE="stage 5 area 0 1888 -1 5215 3072" (oracle run from m3_24:
   140 west of the dog, facing it); three A taps, 150 0xFFFFD dialogue steps
   (event 5's lines come with long gaps), then wait for 0x47F (1151).
   Expected (oracle 2026-12-07): sound 11, the push, line 4, 170 frames, 0x641;
   flag 1, 0x7E1 / 0x7E8 unlocked, event 5: lines 7, 8, 9, 5; dog +8 = 5, 9, 6,
   released; Tron 4, 2, 3, released; player at (1848,-1,4835) heading 100; 0x47F.

Azahar 2026-12-07 (pass-20261207-214413, 89329c3): run11a 0x640 + lines 1 / 11;
run11b 0x641, 0x1, -0x7E1, -0x7E8, event 5, 0x47F = m3_24 -> m3_25. Line 8 is
dropped (refused while line 7 was still open). See STAGE_LOADING.md, "S8d in Azahar".

Update 2026-12-10 (GAPS_10_11_12.md): line 8 replaces an open line 7, as the original does
(oracle: +447 line 7, +537 line 8 with no input); at (1888,5215) heading 3072 talks to the
dog and 1024 to Tron (oracle), so the route's 3072 is right.
