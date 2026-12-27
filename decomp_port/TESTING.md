# RockMan3DS local build 27eab98-audit.1

Based on PhantaAura/RockMan3DS 27eab98 (revision 10) with MegaManLegendsDecomp 31244c7c96828981a216cefe40156d75b8e20b3c.

## Reversible install

Use the 3DSX first. Keep your previous executable and back up the whole saves directory, including .bak files. Copy just the new 3DSX to a separate homebrew directory. The game continues to read sdmc:/3ds/RockMan3DS. Keep your existing USA disc extraction and settings. Remove any test-only autopress flags from your play setup before launch, especially autopress_data_test.flag, which can write a save. The optional CIA was compiled but has not been installed or tested. To roll back, launch the previous executable. No save conversion is required.

The executable loader checks the USA load address, file extent and code-region CRC. Data-only changes remain possible. Mods that change PS1 code can fail the revision check because this native build runs translated functions. Restore the original USA executable if an override fails.

## Automated checks

Run these from decomp_port with Python 3, Clang and AddressSanitizer/UndefinedBehaviorSanitizer.

    python3 tests/regression.py
    python3 build_3ds.py --decomp /path/to/MegaManLegendsDecomp --out-dir /tmp/rock-build --cia --release-artwork /path/to/original-assets
    python3 tests/check_artwork.py /path/to/known-good-release /tmp/rock-build
    python3 tests/regression.py --build /tmp/rock-build --sd /path/to/RockMan3DS --save /path/to/BASLUS-00603-DASH00

For release builds, supply the original packaged SMDH named `icon` and the original binary named `banner` in a private directory. The release option checks both files against the original hashes before building. Omitting this option preserves the local development workflow, which may generate placeholder artwork. Compare the finished packages with a verified reference directory containing both RockMan3DS.cia and RockMan3DS.3dsx before distribution.

The optional inputs are read only. Save writes and failure injection take place in a temporary directory. The workflow runs the synthetic tests without proprietary input. The overlay checks inspect compiled dispatch tables. They cannot certify stage behavior.

## Offline save transfer

The standalone tools/save_transfer.py accepts an intact USA card in raw or DexDrive GME format, an MCS file, an 8192-byte single block or a 7936-byte game payload. Export produces a single MCS for a PS1 card manager. Pick the suffix of the in-game save name, from 0 for DASH00 through 4 for DASH04.

    python3 tools/save_transfer.py import "card.gme" ./incoming --slot 0
    python3 tools/save_transfer.py export ./incoming/BASLUS-00603-DASH00 ./outgoing --slot 0

Use a staging directory and keep original cards and saves. The tool verifies all six checksums and the master checksum, refuses to overwrite files, and never edits a source card. For an import, copy only a verified file to an unused matching slot with the game closed.

## Hardware comparison still needed

On a New 3DS, keep the same save, region, language, display settings, audio edition and camera route. Capture the Tutorial Ruins HUD, options, cutscene skip and first hallway message with adaptive 60 FPS on. Repeat once with 60 FPS off, then restore the original setting. Record the build ID and keep boot.log from both runs. Compare the same scene on Old 3DS at 30 FPS. Measure loading separately from gameplay. Check HOME and sleep during a line, backlight restoration, original PS1 timing, long sessions and subsequent stage transitions. Use disposable saves for interruption tests.

## Preparing v1.5.0 and later updates

Build with both `--cia` and `--release-artwork`. A successful pair produces a local `release.json` receipt after the packaged title ID, banner, logo and both icons pass validation. Keep the receipt with the exact two files. Test both formats before publication. Back up the whole saves directory first.

Each published update needs a new tag and an increasing revision. Keep old tags and binaries. Publish versioned copies such as `RockMan3DS-v1.5.0-r12.cia` and `RockMan3DS-v1.5.0-r12.3dsx` alongside the normal filenames required by UniStore. Verify the public file sizes and SHA-256 values against the receipt. Only then add a record at the top of docs/releases.js, refresh the stable version in docs/index.html, and update the UniStore feed and docs/update.txt together. The four manifest lines give the project, tag and revision, CIA byte count and digest, 3DSX byte count and digest, then a short release note. Keep the note brief enough for the bottom screen.

In Options → Software Updates, exercise Check now, unavailable network, newer version, Cancel, Back and Confirm. Confirm should only stage the matching package under `sdmc:/3ds/RockMan3DS/updates/`. Check the hash independently. Test interrupted downloads, insufficient space, repeated downloads, HOME, sleep, resume and exit on hardware. Leaving the Updates screen must never confirm a pending offer. No package should be installed automatically.
