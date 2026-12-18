# 3DSPORTS backup, 2026-12-14

This folder is a copy of `~/Desktop/3DSPORTS` from before the Mac was erased,
without the parts that live elsewhere.

## Code: on GitHub, private repos (account PhantaAura)

Clone these back. Every local branch was pushed, with uncommitted work committed first.

| Folder here | Private repo | Notes |
|---|---|---|
| `RockMan3DS` (and `RockMan3DS-bottomui`, `RockMan3DS-wt-model`, `tutorial-boss-work/wt_good`, `wt_main`, `RockMan3DS/.claude/worktrees/*`, which are its worktrees) | `PhantaAura/RockMan3DS-private` | 31 branches. `backup/wt-good-2026-12-14` and `backup/wt-main-2026-12-14` hold the two detached worktrees' uncommitted `main.cpp` edits. |
| `SA3DS` | `PhantaAura/SA3DS-private` | `reports/` and `research_notes/` are now committed. `dist/` (builds and converted game assets) is only here, not in git. |
| `sonic-adventure-3ds` | `PhantaAura/sonic-adventure-3ds-private` | Branches `main` (Old 3DS performance work), `vmu-bottom-screen` (VMU, Chao Garden menu, Chao Adventure), `gpt/vmu-save-retry`, and `backup/stash-old3ds-experiments` (the old stash: restore it with `git stash apply backup/stash-old3ds-experiments`). The public fork `PhantaAura/sonic-adventure-3ds` also has `old-3ds-performance` and `vmu-bottom-screen`. |
| `TWW-Web/aurora` | `PhantaAura/aurora-private` | `local-work` holds the local changes; `main` is upstream's. |
| `psxrecomp-lab/MMLUSRecomp` | `PhantaAura/MMLUSRecomp-private` | Its `psxrecomp` submodule now points at `PhantaAura/psxrecomp-private` (branch `local-work`, the local runtime changes). Clone with `--recurse-submodules`. `generated/` is only here. |
| `TWW-Web/dusklight`, `TWW-Web/tww`, `MegaManLegendsDecomp` | upstream: `TwilitRealm/dusklight`, `zeldaret/tww`, `rickdgray/MegaManLegendsDecomp` | No local commits or changes: re-clone from upstream. |

The working trees here are copies without their `.git` folders: clone from GitHub,
then copy back any ignored files you need (build outputs, game data).

## Not in git: only here

- `sonic-adventure-3ds/orig/`: the Sonic Adventure (Japan) disc and its extracted files.
  This is the one copy of the disc. Each Azahar profile's SD card needs it too:
  copy `orig/` to `sa1-azahar (was .sa1-azahar)/azahar_old/xdg-data/azahar-emu/sdmc/sa3ds/disc/`
  and to `.../azahar_sa1/.../sa3ds/disc/` (they were byte-for-byte identical copies).
- `sa1-azahar (was .sa1-azahar)/`: the Azahar profiles, SD cards (settings, `card.bin`
  memory card, logs, screenshots), benchmark scripts (`bench.sh`, `run_any.sh` and the rest),
  sweep and benchmark results, and `tried/` (code tried and dropped). Rename it back to
  `.sa1-azahar` in `~/Desktop/3DSPORTS` to restore it.
- `SA3DS/dist/`, `psxrecomp-lab/MMLUSRecomp/generated/`, `s6-scratch/`, `tutorial-boss-work/`
  (besides its two worktrees), `ghidra-projects/`, `renderer-shots/`, `psxrecomp-lab/`,
  `TWW-Web/build-aurora-web/` and the rest of the working trees' ignored files.

## Left out on purpose

- `.git` folders: everything in them is on GitHub as above.
- `sonic-adventure-3ds/build/` (2.3 GB): rebuild with `gmake 3ds` from `orig/`.
- The two duplicate disc copies in the Azahar profiles (see above).
- `.DS_Store` files. (RockMan3DS's two `core.*.dmp` crash dumps weren't committed; they're here as files.)
