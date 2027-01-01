# RockMan3DS — Native Nintendo 3DS Decompilation Port of Mega Man Legends

For Mega Man Legends 2, see the separate [RockManDash2 development source and setup guide](dash2/README.md).

A native ARM32 Nintendo 3DS / Old 3DS XL port of *Mega Man Legends* (PlayStation 1, USA `SLUS-00603`), compiled directly from matching C decompilation source and running on the 3DS PICA200 GPU (`citro3d`) and 24-channel DSP (`ndsp`) at a locked **30 fps**.

> **BYOG (Bring Your Own Game):** The website shows gameplay screenshots. Game data is not included. You must supply your own legal copy of *Mega Man Legends (USA)* (`SLUS-00603`) to build and extract game data.
>
> **Easy In-Browser Installer & FBI QR Code:** **[https://phantaaura.github.io/RockMan3DS/](https://phantaaura.github.io/RockMan3DS/)** — drop your own legal `.chd` (`cdlz`/`cdzl`/`cdzs` Zstd), `.bin` (Mode2/2352), or `.iso` dump in your browser (100% client-side, nothing uploaded) to extract your `3ds/RockMan3DS/` SD folder and scan the FBI QR code to install!

---

## Credits & AI Disclosure

- **Project Lead, Direction & QA:** [PhantaAura](https://github.com/PhantaAura) — port design, visual/accuracy QA, bug catches, and testing.
- **Matching PS1 Decompilation:** Built on top of **[MegaManLegendsDecomp](https://github.com/rickdgray/MegaManLegendsDecomp)** by **rickdgray** and contributors (MIT License). All 7,048 functions across `ROCK_NEO.EXE`, all 31 stage overlays (`r3_st00`–`r3_st1e`), `r3_sup`, and all 12 special weapon overlays (`r3_shl02`–`r3_shl0d`) come directly from their extraordinary decompilation work.
- **3DS Homebrew Toolchain:** [devkitPro](https://devkitpro.org/) (`devkitARM`, `libctru`, `citro3d`, `picasso`, `3dsxtool`, `smdhtool`), `bannertool`, `makerom` and FBI.
- **AI Transparency Disclosure:** AI coding assistants (Google Antigravity / Gemini, with earlier archived hand-port experiments assisted by Claude) were used heavily to author and debug the 3DS hardware shim layer (`citro3d` PICA200 GPU backend, GTE math, 24-channel `ndsp` audio/XA/SEQ engine, hardware bottom-screen UI, build scripts, and client-side web extractor), under active human direction, review, and real-hardware 3DS verification. The website uses real gameplay screenshots captured in Azahar.
- **RockMan3DS UniStore:** Scan the UniStore QR code at **[https://phantaaura.github.io/RockMan3DS/](https://phantaaura.github.io/RockMan3DS/)** or add `https://phantaaura.github.io/RockMan3DS/unistore/rockman3ds.unistore`.
- *Mega Man Legends* / *Rockman DASH* is © Capcom. This project is an independent fan preservation/porting effort with no affiliation with Capcom.

---

## Features

- **100% Native Game Code:** All 44 overlays (31 stages + Support Car/Shop + 12 Special Weapons) + `ROCK_NEO.EXE` compiled natively to 3DS ARM32 (`-O2`/`-O3`, New 3DS 804 MHz + L2 cache enabled, Old 3DS & Old 3DS XL compatible!).
- **Hardware PICA200 GPU (`citro3d`):** Batched rendering, Morton-tiled up to 128-slot hashed VRAM/CLUT texture cache with per-16-color CLUT & partial-row dirty tracking, exact PS1 STP transparency & ABR blending, and VFPv2/LUT-accelerated GTE math.
- **Native 400×240 Widescreen** (live toggleable to original 4:3 anytime, with unstretched corner-anchored 2D HUD & widened 2D/3D backdrops).
- **Hardware Stereoscopic 3D:** Real 3DS 3D depth slider support using perspective-calibrated per-Ordering-Table-depth hardware vertex-shader parallax (with 2D HUD locked cleanly at screen depth).
- **3D Interactive HOME Menu Banner:** Custom 3D Flutter airship banner with Stereo 3D anchored logo (reacts when you blow into the 3DS microphone!) and startup chime.
- **Real 24-Channel 3DS `ndsp` Audio:** PS1 4-bit SPU ADPCM VAB/VAG SFX, 14-channel `.SEQ`/`.SEP` MIDI BGM synth, and a dedicated async background thread with 64 KB sequential reads & 8-slot ring buffer for crisp CD-XA voice acting & stereo music.
- **Touchscreen** — Status, Map, Equip, Finds and Options run at 320×240. The player’s local disc files supply the portrait, item icons, weapon previews and maps.
  - Swipe across the status panel or Current Objective on Status to look around. Double tap for first person or hold still to lock on. Lock mode is in Options → Controls.
  - **Finds** counts persistent items and Zenny caches in supported stage spawn tables. A shared reward counts once. Icons show area counts for Buster parts, materials, gear and keys, other items and Zenny caches. Tap a category with a chevron to jump to the first room containing a missing reward of that type. Tap **Rooms** to browse by location. Only collected rewards show a name or amount. **Next find** jumps to an uncollected entry in room-number order. **My room** returns to the current room. Browsing does not move the player. Room numbers use the game's area IDs, beginning at 00. Scripted rewards, repeatable drops and quest completion are outside this count.
  - **Finds → Overall** opens two spoiler-free pages of progress from your current save. **More** shows the second page. Each check counts once, including 33 scripted finds beyond the room list. Buster parts count while owned. A mode-specific bonus part only enters the total on runs that received it. Materials count after development too. Quest progress includes completed trades and donations. Weapon upgrades count once per fully upgraded weapon.
  - The US checklist uses 251 checks, or 252 with the bonus. This is a port-defined measure. Repeatable drops, consumables, best times and mutually exclusive choices do not add to the total. The percentage rounds down to tenths. Modified game data may use different flags.
  - Under **Options → Display and text → Bottom screen**, choose the theme and toggle **LIFE and ENERGY** or **Animate background** independently. Both switches default to On. Turning the lower gauges off expands the completion bar and leaves the top HUD unchanged. Current Objective suggests an area goal while exploring. Adjust an option by tapping anywhere on its row. Arrows open submenus.
  - **Options → Report Bug** saves a text file locally. Scan the QR code to open GitHub Issues and review what to share. **Options → Software Updates** shows installed and public versions plus release notes. **Check now** works without startup alerts. A gold dot on Options marks an available update. **Download** asks for confirmation before saving a verified CIA or 3DSX in `sdmc:/3ds/RockMan3DS/updates/`. Installation remains manual. Existing saves, game data and the running executable stay in place.
- **3DS Quality-of-Life Features**
  - **8-Way / 360° Camera-Relative Analog Controls:** Smooth Circle Pad steering relative to free-orbit camera yaw (toggleable back to 1998 PS1 Tank Controls anytime), customizable face button presets & L/R strafe, New 3DS C-Stick / Circle Pad Pro camera, and optional 3DS Gyroscope Aiming (`L2 Look`).
  - **Data Anywhere:** Tap `Call Data` when available to open the original save menu for SD Memory Card Slot 1 (no remote heal — healing still requires visiting Data).
  - Tap the weapon preview to swap an available special weapon. Use Equip for the game’s original menus.
  - **Fast Text, Lock-On Toggle, Smooth Texture Filter, and First-Playthrough Cutscene Skip (`START`).**
  - **Persistent Settings & Sleep-Mode Resilience:** All QoL toggles save automatically to `sdmc:/3ds/RockMan3DS/settings.cfg`, and closing the 3DS lid or tapping HOME cleanly pauses/resumes `ndsp` audio.
- **[Optional language packs](LANGUAGE_PACKS.md)** · Convert a compatible US xdelta patch or compare a patched image locally. Use the [touchscreen template](docs/languages/template.tsv) for a community translation. Packs install separately and leave saves and the original extraction in place.
- **Built-In Drop-In Mod Support:** Drop modded game files into `sdmc:/3ds/RockMan3DS/mods/` mirroring the disc structure (e.g., `mods/CDDATA/DAT/HEAD01.BIN`, `mods/CDDATA/XA/XA1806E.XA`, or `mods/ROCK_NEO.EXE`). Any file present in `mods/` automatically overrides the base disc file without modifying your original rip!

---

## Setup & Installation (3DS / Old 3DS XL / Azahar)

1. **Extract your own legal USA disc image** (`Mega Man Legends (USA) (Track 1).bin`):
   ```bash
   python3 decomp_port/tools/extract_disc.py "/path/to/Mega Man Legends (USA) (Track 1).bin" /path/to/sd/3ds/RockMan3DS
   ```
   *(Pass `--no-xa` if you want a smaller ~100 MB footprint without voice/streamed XA music.)*
2. **Build `RockMan3DS.3dsx`** (and optionally `RockMan3DS.cia`). Install the devkitPro `3ds-mbedtls` package for Software Updates. For a custom Mbed TLS 2.28 build, set `ROCKMAN_MBEDTLS` to the 3DS prefix containing `include/mbedtls` and `lib`.
   ```bash
   python3 decomp_port/build_3ds.py --decomp /path/to/MegaManLegendsDecomp --out-dir /tmp/rockman3ds-build
   # Optional CIA build (drop a custom 48x48 icon at decomp_port/assets/icon.png first!):
   python3 decomp_port/build_3ds.py --decomp /path/to/MegaManLegendsDecomp --out-dir /tmp/rockman3ds-build --cia
   ```
3. **Copy to your 3DS SD card:**
   - Place `RockMan3DS.3dsx` inside `sdmc:/3ds/RockMan3DS/` alongside the extracted `ROCK_NEO.EXE`, `disc_lba.txt`, and `CDDATA/`.
   - Make sure `/3ds/dspfirm.cdc` is dumped on your 3DS (via DSP1 / Rosalina) for full `ndsp` audio.
   - Launch **RockMan3DS** from Homebrew Launcher (or install `RockMan3DS.cia` with FBI)!

---

> **Legacy Archive:** Our earlier clean-room hand-port prototype is preserved in the [`legacy-hand-port`](https://github.com/PhantaAura/RockMan3DS/tree/legacy-hand-port) branch.

The download verifier uses Brad Conte’s [SHA-256 implementation](https://github.com/B-Con/crypto-algorithms) with an unsigned byte shift for portability.
