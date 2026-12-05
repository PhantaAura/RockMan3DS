# Quality-of-life options (plan, 2026-11-14)

Status: PLAN. Every item is an option, off by default unless noted, so the
original 1:1 behaviour stays the baseline. User-approved list.

## For 1.0
1. **Data anywhere (save).** Talking to Data (the monkey) stays the way to
   save, with his original dialogue and save menu. The QoL change: Data can
   be called from anywhere (a bottom-screen button / touch), not only where
   he stands in the original. Saving from the field records the current
   stage, area, position, heading and camera as well as what the original
   save keeps, and loading resumes at that spot.
   - Needs the original save system ported first (Data's save menu, the
     memory-card save data, CONTINUE on the title, front-end state 5).
   - Field saves go to a 3DS save file; their format carries a version and
     the original save block so an original-style save stays possible.
   - Balance (user decision): only Data where he actually stands keeps his
     original life refill (and any other restore he gives). A remote call
     from anywhere saves only: no life or energy refill, so healing still
     means walking to Data.
   - Option: "Call Data anywhere" (on/off). Off = only where Data stands.
2. **Modern controls.** Circle pad moves Mega Man relative to the camera;
   L/R or ZL/ZR turn the camera; C-stick camera on New 3DS. The original
   tank controls stay selectable (and the OPTION menu's own Turn setting
   keeps working).
   - **Second-stick camera:** the New 3DS C-stick, and the Circle Pad Pro
     on Old 3DS (libctru `irrst`), turn and tilt the camera freely.
3. **PSP-version improvements.** The Japanese PSP port (Rockman DASH,
   2005) changed parts of the game for handheld play. The QoL session
   first lists what it actually changed (from sources, not guessed), then
   offers the ones that suit the 3DS as options.
4. **Bottom-screen touch shortcuts.** Switch special weapon, use an item,
   open the map, without pausing.

## After 1.0 (or when cheap)
- Lock-on as a toggle; button remapping.
- Map markers (doors, objective, explored areas) on the bottom-screen map.
- Dialogue history on the bottom screen (`dialogue_history.cpp` exists).
- Faster text; skip cutscenes already seen.
- Shorter loads where the original only waited for the CD.
- Sleep mode / suspend that resumes cleanly.
- Stereoscopic 3D with the depth slider.
- Presentation toggle: original PS1 look vs cleaned-up look.

## Order
Port the save system with the M3 work that first needs Data (see
`M3_ROADMAP.md`), then add "Data anywhere" on top. Modern controls and
touch shortcuts can go in any time after the M1/M3 merges settle.

## Free (8-direction / analog) movement — source: Mega Man Legends 2 (user decision 2026-12-05)
- Do not invent the movement model: port Legends 2's player movement 1:1 (its analog/8-way
  walk, run and turn rules, camera-relative input) from the user's own Legends 2 disc, traced
  in Ghidra and checked against a Legends 2 psxrecomp oracle, the same way Legends 1 code is ported.
- Off by default; an OPTION toggle switches between the original Legends 1 tank controls and
  the Legends 2 model. Nothing from either disc is committed (AGENTS.md).
- Prerequisites: the user's Legends 2 disc image, a Legends 2 Ghidra project and oracle.
  Mark the Legends 1 integration points (camera, collision, action table) CANDIDATE until checked.
