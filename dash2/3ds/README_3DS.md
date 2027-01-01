# Elysium-3DS — Native Nintendo 3DS Port of PS1 *Mega Man Legends 2*

A native Nintendo 3DS (**Old 3DS, Old 2DS, New 3DS & New 2DS XL**) port of *Mega Man Legends 2* / *Rockman DASH 2* (PS1, Capcom 2000), built directly on **[BlackhawkGT/Elysium](https://github.com/BlackhawkGT/Elysium)** (GPL-3.0) with a `citro3d` PICA200 PS1 ordering-table renderer and `RockMan3DS`-style bottom-screen touch UI.

> **BYOG (Bring Your Own Game):** No copyrighted Capcom ROMs, models, textures, music, voice clips, or HOME Menu banners/icons are included in this repository. Every asset is decoded directly at runtime from your own legally owned PS1 disc.

---

## Local test build · Mods

Copy one or more trusted lowercase `.d2m` files to `sdmc:/3ds/RockManDash2/mods/`. Choose one in **Options → Mods** and restart. Select **Off** and restart to revert. Hold **L** at boot for a one-session bypass. The selection is stored in `mods/active.txt`. Back up saves before testing.

For [Kion’s Miku Legends 2 patch](https://github.com/kion-dgl/Miku-Legends-2), convert the offset/bytes JSON with Python 3.9+ and the original US disc.

```
python3 3ds/pack_mod.py "Track 1.bin" patch.json "Miku Legends 2.d2m"
```

Tested against commit `b786a94f2f7db52082c48e88b315d23ea075a40c`. The loader validates up to 4096 changed data sectors against the disc before activation. It supports COMMON and DAT data replacements and the specific native player mesh mapping used by this patch. Four compressed image overlaps in ST03T, ST0AT and ST47T are repaired in memory. Arbitrary program changes, XA replacements and stacked patches are unsupported. These consistency checks cannot establish whether arbitrary mod data is safe.

## RockManDash2 Preview 1 · December 30, 2026

This preview targets 30 FPS during gameplay on the Old and New 3DS families. It includes widescreen and stereoscopic rendering, PS1 sound and XA streaming, and Status, Map, Equip, Finds and Options tabs. Hardware performance, all stages and Japanese disc compatibility have not been fully verified. Back up your saves before installing.

The port uses BlackhawkGT/Elysium commit ef3fb615511a678719dfa523b14a055b446895b5. PhantaAura's 3DS changes include the platform layer, renderer, audio, controls, disc access and touch UI. This is a native port. Whole-game binary matching has not been established.

For older Elysium builds back up the existing SD folder first. Rename it to `3ds/RockManDash2/` if dedicated to Elysium. If shared with OpenDash, copy the disc files and Elysium saves separately without overwriting saves.

## Installation (Real 3DS & Azahar)

### 1. Dump DSP Firmware (Required for Audio on Real 3DS)
If you haven't already dumped `sdmc:/3ds/dspfirm.cdc`:
1. Open the **Rosalina Menu** (`L + Down + Select`).
2. Go to **Miscellaneous options → Dump DSP firmware**.
3. If `dspfirm.cdc` is missing, Elysium-3DS displays a non-fatal boot notice and runs silently.

### 2. Copy Your Legal PS1 Disc
Place your legally dumped PS1 disc files in:
```text
sdmc:/3ds/RockManDash2/
```
Supported formats:
- **`.cue` + `.bin` (Recommended — includes XA cutscene voices):** e.g. `Mega Man Legends 2 (USA).cue` + `Track 1.bin` (+ `Track 2.bin`), or Japanese `SLPS-02711`.
- **`.iso` (2048-byte sectors):** Playable, but 2048-byte ISOs strip PS1 Mode 2 XA subheaders (so voiced cutscenes will be silent).
- **Have a `.chd` file?** Convert it to `.cue` + `.bin` on PC with MAME's `chdman`:
  ```bash
  chdman extractcd -i "Mega Man Legends 2 (USA).chd" -o "Mega Man Legends 2 (USA).cue"
  ```

### 3. Install & Launch
- **CIA (HOME Menu):** Install `RockManDash2.cia` with **FBI**.
- **3DSX (Homebrew Launcher):** Copy `RockManDash2.3dsx` to `sdmc:/3ds/RockManDash2/` and launch from the Homebrew Launcher.

### SD Card Layout
- `sdmc:/3ds/RockManDash2/saves/save1.dat`..`save15.dat` (with automatic `.bak` recovery)
- `sdmc:/3ds/RockManDash2/settings.cfg` (with automatic `.bak` recovery)
- `sdmc:/3ds/RockManDash2/boot.log` (automatically rotated to `boot_prev.log`..`boot_prev4.log`)

---

## Controls
| Action | Old 3DS | New 3DS / New 2DS XL |
|---|---|---|
| Move | Circle Pad / D-Pad | Circle Pad / D-Pad |
| Camera Orbit / Turn | `L` or Touch Drag | C-Stick, `L` / `R`, or Touch Drag |
| Lock-On (`R2`) | Hold `R` (or Touch Hold / Toggle) | `ZR` (or Touch Hold / Toggle) |
| First-Person Look (`L2`) | Double-tap Status screen | `ZL` or Double-tap Status screen |
| Quick Exit to Homebrew | `L + R + Start + Select` | `L + R + Start + Select` |

Button presets (`Standard`, `Swap A/B`, `Shooter`), Shoulder mode (`Orbit/Turn` vs `Strafe`), Invert Camera X, Gyro Aim, and Lock-On Hold/Toggle are all configurable in **Options → Controls**.

---

## Software Updates and reports

Open **Options → Software Updates** for the installed and latest MML2 preview and release notes. Update alerts are off by default. Enabling alerts checks on launch and marks Options when a newer preview is available. Choose Download, tap the format to switch between CIA and 3DSX, and confirm Save file. The game verifies size and SHA-256 before saving under `sdmc:/3ds/RockManDash2/updates/`. Installation remains manual. No disc or save files are replaced.

**Options → Report Bug → Wi-Fi report** accepts a model, category and short description. Logs are optional. Select the current session or one of the previous four. A missing clean-exit marker suggests an interruption, including on builds that predate the marker. Only a short filtered diagnostic excerpt is attached. Review every page before choosing Save locally or Send Wi-Fi. Avoid personal details. The private Cloudflare intake keeps reports for 30 days and returns a receipt. A network interruption can mean delivery is uncertain. The game never retries a submission automatically. Full session exports remain local.

This private build uses the Preview 1 baseline. The MML2 upload route and update feed require separate publication. Until then the public endpoints can return unavailable. For each release set DASH_REVISION in `3ds/src/online/preview.h`, publish the two packages as RockManDash2.cia and RockManDash2.3dsx on the matching dash2-preview-N tag, then generate the MML2 feed from those exact files. Forks should change the reporting host and update URLs before distribution.

## Building from Source
Requires [devkitPro](https://devkitpro.org/) (`devkitARM`, `libctru`, `citro3d`, `picasso`, `3dsxtool`, `smdhtool`), plus Mbed TLS 2.28 for ARM (set `ROCKMAN_MBEDTLS` to a prefix containing include/ and lib/ if outside portlibs/3ds), `bannertool` and `makerom` for `.cia` builds:

```bash
python3 3ds/build_3ds.py --jobs 8 --cia
```
Without local `3ds/assets/banner.cgfx` / `3ds/assets/icon.png`, `build_3ds.py` automatically generates a clean original geometric banner and uses `libctru`'s default icon (zero copyrighted assets required).

---

## License, Credits & AI Disclosure
- **License:** **GPL-3.0** (matching upstream [BlackhawkGT/Elysium](https://github.com/BlackhawkGT/Elysium)).
- **Credits:** Upstream PS1 decompilation & cross-platform engine by **BlackhawkGT** and Elysium contributors; Nintendo 3DS PICA200 renderer architecture and touch UI design based on **RockMan3DS** (**PhantaAura**).
- **AI Disclosure:** Portions of upstream Elysium's decompilation and portions of the Nintendo 3DS port shims, audio/GPU optimizations, and verification harnesses were developed with AI assistance with limited emulator testing.
