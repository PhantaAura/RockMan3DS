# Gap 5 — New Game baseline flags from the original's code path

Status: SOURCE_BACKED_PARTIAL (code path ported and host-tested; Azahar run rung5b confirms it).

## Source path (SLUS EXE)
- Main phase table 0x80082114 (driver 0x800155A4), state 0x800C1B10.
- Phase 0 (0x80015634) -> 0x8001D8C0(continue 0x800C1B92):
  - a0 = 0: clear the 64-word bank 0x800BE378, then 0x80067E18 (0x3F00 / 24 / 128 / 0 at
    0x800BE428..34 -> 0x58A-0x58F, 0x5A3, 0x5A4, 0x5C0) and 0x80067E4C (flag 1216 = 0x4C0).
  - 0x80015704..18: set 510 (0x1FE), 906 (0x38A), 967 (0x3C7) whatever the continue bit.
- Phase 1 (0x80015734) sub 0 (0x8001576C): set 1319 (0x527); if !continue and the stats
  selector 0x800C1B6B == 0, also 1296 / 1314 / 1094 / 1096. The title's New Game stores
  selector 1 (0x80013338), so those four stay clear (oracle m3_00..m3_32 agree).
- 0x381: the event dispatcher 0x8001D9F0 sets 0x380 + event (0x8001DA8C) when the handler
  (table 0x80089024) leaves event +0 at 0 — event 1's end (the opening) gives 0x381.

## Port
- `initialize_source_game_start_flags_80015634(selector)` (src/flow/source_event_pipeline.cpp),
  `RuntimeSession::initialize_source_game_start_flags_80015634()`; main.cpp calls it at New Game.
- Dispatcher end hook in RuntimeSession: event +0 active -> 0 during a step sets 0x380 + event
  (event 1 also clears 1540 = 0x604 when the event did).
- Diagnostic stage boots without the opening (`!g_source_event_boot`) use
  `apply_skipped_opening_event1_end()` (DIAGNOSTIC, not a source path).
- Host test (test_runtime_source_events): selector 1 gives exactly {0x1FE, 0x38A, 0x3C7, 0x4C0,
  0x527, 0x58A..0x58F, 0x5A3, 0x5A4, 0x5C0}; selector 0 adds 0x446, 0x448, 0x510, 0x522.

## Azahar (rung5b, opening_newgame.txt, native at d39ac76)
- `# game_start_flags,source=80015634,opening=1,f1fe=1,f527=1,f5c0=1` at boot.
- frame 3106 (end of the opening event 1): `flag=0x381 value=1`, `flag=0x604 value=0`.
- Together that is the oracle's first-control set (0x1FE, 0x381, 0x38A, 0x3C7, 0x4C0, 0x527,
  0x58A-0x58F, 0x5A3, 0x5A4, 0x5C0).
