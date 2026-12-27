# Optional language packs · r11-ui.7 preview

## Install

1. Open Builder.html in a current desktop browser. Pick your own clean US SLUS-00603 Track 1 BIN. Use the standard SD package button for the original files if you have not already installed them.
2. Expand **Optional translation pack**. Select the extracted xdelta file from the translator's archive. The converter also accepts a locally patched Track 1 BIN or IMG, CHD or ISO alongside the clean disc. Direct xdelta needs a raw Mode 2/2352 BIN. For an unsupported xdelta codec, apply the patch with the author's tool first. Never ignore a source checksum failure.
3. Choose the matching touchscreen language or a community TSV. Choose Full for XA voices and Compact to skip replacement audio. Use a Full base installation for Full and a Compact base for Compact. The builder compares both images locally and creates a separate ZIP. It may need over 1 GB of working memory.
4. Close the game. Keep your saves and original files in place. Rename any existing **3ds/RockMan3DS/language** folder before extracting the new ZIP to the SD root. Use the language-enabled 3DSX or CIA. The CIA shares the existing title ID. A language pack takes precedence over the mods directory. Avoid merging packs.
5. To return to the base game, close it and rename **language**. This also restores normal mod loading. To translate just the touchscreen, put a single dictionary at **3ds/RockMan3DS/language/ui.tsv** without a pack index.

Keep generated packs private. They contain files derived from your disc. Neither the builder nor the preview includes a disc, translation patch, translated game data or saves.

## Compatibility and evidence

| Translation project | Checks in this preview |
|---|---|
| [Blue Bomber and Nova Strike](https://bluebombertranslations.blogspot.com/2023/01/megaman-legends-100-traducido.html) · Latin American Spanish | Data portion only, 124 changed DAT files. Remaining patch windows and voices unverified. |
| [Blade133bo v1.0C](https://tradusquare.es/proyectos/megaman-legends/) · European Spanish | Standard patch converted in Full and Compact. Old 3DS Azahar Compact reached frame 1,200. Partial fandub data portion only, 142 changed DAT files. |
| [Rafael Saboia](https://joao13traducoes.com/2022/11/ps1-mega-man-legends-rafael-saboia/) · Brazilian Portuguese | Full and Compact converted. New 3DS Azahar Full reached frame 1,200 with XA activity. |
| [Raviolo 1.0](https://romhacking.it/project/view/id/725) · Italian | UI dictionary available. First patch window failed checksum with the available source. Game translation unverified. |

Only the opening sequence was exercised in Azahar with disposable save copies. That does not verify complete story playback, voice timing, every glyph, subtitle triggers, or later progression. Both UI translations and game compatibility need player review. No physical consoles or CIA installations were tested. The Latin American and fandub checks used only the first 117,440,512 decoded bytes, covering DAT files. These tests did not certify a complete archive. Do not give the shipping importer a partial file.

## Community translations

Use [DashEditor](https://github.com/OmbraRD/DashEditor) as a reference for MSG commands, TIM palettes, font widths and executable text limits. Work on a copy of your US disc. Reinsert assets into their original game containers and generate a patch from a clean Track 1. The converter preserves changed containers, including embedded dialogue, subtitle scripts, graphics and glyphs. It does not machine-translate text or extract an editable script project. The native renderer still needs the original message encoding and layout. US structures are required. Japanese DASH, PAL and other executables need a separate port.

Copy **docs/languages/template.tsv**. Preserve column one and the tab. Translate column two, including the exact number, type, order and width of formatting tokens. Use UTF-8, one entry per line, 256 entries at most, 192 bytes per value, and 24 KiB per file. Missing labels fall back to English. Existing game names and text supplied by the disc or remote release feed can still use their original language. Regional font coverage depends on the 3DS system font. New scripts requiring shaping or right-to-left layout need further renderer work. Share your own labels and patch, never generated game files.

## Implementation and checks

The importer validates the US executable and file layout, applies standard VCDIFF windows with embedded Adler checks when present, compares assets by original path, and generates an independent sector index. It updates XA locations when rebuilding moved the tracks. XA comparisons use channel information and ADPCM bytes used by the native decoder. The converter recognizes the tested ring-read and reset routine, retains its sector markers, and restores original instruction bytes before loading. Native code handles the ring flag and the original reset clears it. Unknown changes in the main checked instruction interval stop conversion. Modified PS1 stage overlay code is not automatically translated. File compatibility checks cannot establish behavioral equivalence.

Run the following from the repository root with a current Node.js release and Python 3.

```sh
node decomp_port/tests/language.mjs
node decomp_port/tests/language.mjs "Track 1.bin" translation.xdelta --compact
python3 decomp_port/tests/regression.py
python3 decomp_port/tools/offline_builder.py Builder.html
```
