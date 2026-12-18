# Moving 3DSPORTS to the Dell OptiPlex 7070 Ultra

Written 2026-12-14, before the Mac was erased. Read `RESTORE.md` beside this file
for where every piece of the backup is.

## 1. Pick the system

The Dell has an Intel x86-64 CPU and 16 GB of RAM: enough for all of this.

- **Best: Ubuntu 24.04 LTS** on the Dell. `sonic-adventure-3ds` is built and tested
  on x86-64 Linux first (its matching build, PC game and 3DS build all run there).
- **Also fine: Windows 11 + WSL2 with Ubuntu 24.04.** Build inside WSL2, keep the
  checkouts in the WSL2 home folder (not under `/mnt/c`, which is slow), and run
  Azahar as the Windows app.

## 2. Run the setup script

In Ubuntu (or the WSL2 Ubuntu terminal):

```sh
bash setup-dell.sh
```

`setup-dell.sh` (beside this file) installs the build tools, devkitPro's 3DS
toolchain (devkitARM, libctru, citro3d), the GitHub CLI, then signs you in to
GitHub and clones every private repo into `~/3DSPORTS` with all their branches.
It asks for your password (sudo) and for the GitHub sign-in in a browser.

## 3. Bring back the files that aren't in git

iCloud Drive has no Linux client: download the `3DSPORTS` and
`Mac backup 2026-12-14` folders from iCloud.com in a browser (or the iCloud for
Windows app on Windows), then copy into place as `RESTORE.md` says:

- `sonic-adventure-3ds/orig/`, the Sonic Adventure (Japan) disc, into
  `~/3DSPORTS/sonic-adventure-3ds/orig/` (and to the Azahar SD card's `sa3ds/disc/`).
- `sa1-azahar (was .sa1-azahar)` into `~/3DSPORTS/.sa1-azahar` (benchmarks and
  scripts; its Azahar profiles' paths are the Mac's and need editing).
- `SA3DS/dist/`, `MMLUSRecomp/generated/`, `s6-scratch/`, `tutorial-boss-work/`.
- Emulator saves: `Mac backup 2026-12-14/1 Emulator saves and settings`. Azahar's
  `sdmc` and `nand` go into Azahar's user folder (Linux: `~/.local/share/azahar-emu/`,
  Windows: `%APPDATA%\Azahar\`); Dolphin's into `~/.local/share/dolphin-emu/` or
  `Documents\Dolphin Emulator\`.

## 4. The projects: how to build, where they stand, what's next

### Sonic Adventure 3DS (falconnor's port) — `sonic-adventure-3ds`

- Repo: `PhantaAura/sonic-adventure-3ds-private` (upstream `falconnor4/sonic-adventure-3ds`).
- Build: `make pc` (needs the disc in `orig/`), then `make 3ds` or `make 3ds-cia`.
  `make devkitarm` fetches devkitARM through Nix; with devkitPro installed by the
  script instead, see `3DS.md`'s "The toolchain" for pointing `tools/devkitpro` at
  `/opt/devkitpro`. Run one `make` at a time per checkout.
- Branches:
  - `main`: the Old 3DS performance work, also pushed to the public fork as
    `old-3ds-performance` for falconnor's PR #2.
  - `vmu-bottom-screen`: your own features, not for the PR: the HUD back on the
    top screen (settings `hudscale N`, `hud bottom`), SA1's own VMU screen on
    the bottom screen, the Chao Garden menu (VMU / CHAO / VMU GAME tabs, setting
    `gardentab N`), and a VMU emulator running Chao Adventure from the memory card.
  - `gpt/vmu-save-retry`: another assistant's branch; `backup/stash-old3ds-experiments`:
    an old stash (`git stash apply backup/stash-old3ds-experiments`).
- Where it stands (Azahar, Old 3DS mode, best of 3 runs): most stages 29–30 fps;
  Twinkle Park 27.6, Sky Deck 27.4, Ice Cap 27.3, Tails' Casinopolis 26.5. Those four
  are drawing-core bound (GPU submission of ~1,000 translucent draws a vsync). Nothing
  measured on a real Old 3DS yet. Benchmark: `.sa1-azahar/bench.sh` (compares the same
  stretch of play across builds; Azahar timing varies by launch, so use its best and
  median of 3).
- Next: write up PR #2 for falconnor (ask Old 3DS owners for `sa3ds/game.log` timings);
  test Chao Adventure past its title and its saving back to the card on a 3DS; then
  the Black Market-style shop (from SA1's own items).

### Sonic Adventure 3DS (your own reimplementation) — `SA3DS`

- Repo: `PhantaAura/SA3DS-private`.
- Build: `DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM sh tools/build_3ds.sh`
  (the code-only SD-mode app; output in `dist/`). Host tests: `bash tests/run_sa3ds_current_host.sh`.
- Needs the 2004 PC SADX data, which is inside `Applications/Sonic Adventure.app`
  in `Mac backup 2026-12-14` (a Wineskin wrapper), and `sonic.exe.c` in `Home/`.
  Keep converted assets out of the repo (its `AGENTS.md`).
- Where it stands: Pass11B (audited PC2004 Sonic pose runtime) and the WCA passes up
  to WCA186; a new Old 3DS hardware run is still required. Start with
  `MODDING_PLAN.md`, `docs/PASS11B_SOURCE_POSE_ORACLE.md` and `docs/HANDOFF.md`.

### Mega Man Legends 3DS — `RockMan3DS`

- Repo: `PhantaAura/RockMan3DS-private`, 31 branches (its worktrees' branches too).
  `backup/wt-good-2026-12-14` and `backup/wt-main-2026-12-14` hold two worktrees'
  unfinished `main.cpp` edits.
- Build: `cmake -S . -B build/host && cmake --build build/host && ctest --test-dir build/host`,
  `python3 tests/test_source_tools.py`; the 3DS build is `build_mml3ds.sh`
  (`tools/m1_mac_build.sh` was the Mac's). Needs your own Mega Man Legends disc data.
- Where it stands: README's milestone table: M3 story steps S1–S8 merged and verified
  in Azahar, S9–S10 being ported, S11 not started; about 24–30 fps in Azahar.
  `RESUME_01516.md` is the hand-off.

### Mega Man Legends recompilation — `psxrecomp-lab/MMLUSRecomp`

- Repo: `PhantaAura/MMLUSRecomp-private`, with its `psxrecomp` submodule at
  `PhantaAura/psxrecomp-private` (branch `local-work`). Clone with `--recurse-submodules`.
- Build: CMake (see its `README.md`); needs your Mega Man Legends disc image in `isos/`
  (not backed up, as you keep the disc yourself). `generated/` is in the iCloud copy.

### Other repos

- `TWW-Web/aurora`: `PhantaAura/aurora-private`, branch `local-work`.
- `TWW-Web/dusklight`, `TWW-Web/tww`, `MegaManLegendsDecomp`: unchanged upstream
  clones; the setup script re-clones them.
- Not in git, copied whole with their `.git` folders: `Documents/Codex/*` (Parallels X
  projects), `Config/codex/.chatgpt-projects` (Codex's Legends3DS and RockMan3DS work),
  `Home/moonshine`.
