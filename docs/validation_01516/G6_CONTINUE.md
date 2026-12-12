# G6: CONTINUE and death after a save (2026-12-11, branch claude/gaps-6-7)

## CONTINUE (ported)
Title state 5 (`0x80013CA0`, subs `0x800100A0`): sub 2/3 run `0x800665FC(0)` (load mode)
until it returns; sub 4 starts the game from the block when `0x800C1B92 & 1`, else the title.

Load mode of `0x800665FC` (`a0 = 0` -> work +4 = 2):
- subs 0/1/5 open the load windows: title `0x8008CB40`, card prompt `0x8008CB44`, rows `0x8008CB48`,
  confirm `0x8008CB4C`; only a valid slot (+0x109 == 0) is accepted (`0x8006728C`);
- Yes -> "Loading..." `0x8008CB50`, step 10 (`0x8006765C`): `0x80064EA4` reads 0x1F00 bytes into
  `0x800B5DB0`, `0x80065E08` checks them; result table `0x80011488` (complete `0x8008CB54`,
  failed `0x8008CB58`, no card -> sub 2, unformatted -> sub 4);
- step 11 (`0x8006774C`): the window closes -> state 3, `0x800C1B92 |= 1`.

Game start `0x80015634` with "from save" (`0x800C1B92 & 1`):
- `0x80065AA8`: 0x800C1B10 fields, stage request 0x800C3558 (saved position/heading, stage/area,
  mode 2);
- `0x8003BE6C` (via `0x8003BE40`): player work; life AND max life = saved max life (+0x1CE);
- `0x8001D8C0` flags, `0x8003B278` per-stage table, `0x8005DBB4` 0x800BC9B8, `0x80067E6C` 0x800C1B94.
Every copy is the inverse of the matching `0x80065064` copy.

Fixes found on the way: valid slot status is 0 (`0x80066AF4`), not 1; the save block's flags
are in the original layout (`0x8001DA58`: bit `0x80 >> (n & 7)`), so the runtime's bytes are
bit-swapped on write and read; money 0x800C1B2C is carried across stage loads.

Port: `restore_source_save_block`, `source_continue_from_save`, `SourceSaveScreen` load mode,
main.cpp title CONTINUE (bottom screen, CANDIDATE placement). Host tests: `source_save_block`,
`source_save_screen`. Test files: `tools/l3make_save_block`. Labels: SOURCE_BACKED_PARTIAL
(not yet compared with an oracle-written card loaded on the oracle).

## Death in a mission (not ported: UNKNOWN / unconfirmed)
FINAL_1_0_COMPARISON.md says the oracle's in-mission death "returns to the mission start
(main phase 09xx)". The EXE does not show that:
- main phase 9 (`0x80016798`, subs `0x800101A8`) ends in sub 6 `0x80016974`: clear flag 0x1FE,
  `0x800A8AA8 = 1`, front end `0x80013420`;
- main phase 10 (`0x800169AC`, subs `0x800101C8`) ends the same way (`0x80016B88`);
- `0x800A8AA8` is the front end's own work (+0 = state); state 1 (`0x800135DC`) is the
  title load.
So both game-over routines go to the title, which is what the port does. The mission-start
claim is UNKNOWN until its oracle trace is re-read; nothing is ported for it.

## Azahar check (2026-12-12, c7ba071, pass-20261212-173226)
Route `tutorial-boss-work/route_continue.txt` (title Start, Down, A; then A on card 1, slot 1,
Yes), with `save_01516_slot1.blk` made by `l3make_save_block` (stage 3 area 1,
(-5010,-1,1299) heading 1255, life 80, flags `autoplay/stage3_s6.flags`). Trace:
`continue,read_slot=1,result=0` → `continue,open=0,loaded=1` →
`stage_arrival,stage=3,area=1,x=-5010,y=-1,z=1299,heading=1255,applied=1,hp=80`.
Fixed during the check: the load screen rasterized the bottom screen on every 30 Hz update, which
cost more than an update on device, so it ran ~27 updates per frame; it now rasterizes once
per loop pass (c7ba071). Still not compared with an oracle-written card (SOURCE_BACKED_PARTIAL).
