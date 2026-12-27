# Completion audit for the original US data

The port computes a checklist from the loaded game state. It writes neither save flags nor a second progress file. There is no official percentage field in the save layout. A check represents one defined milestone. Opening a container, acquiring an item and completing the associated quest can each count separately. All three describe distinct goals.

## Reading the result

The base total is 251. One mode can award a bonus starting part, which raises the total to 252 for that run. The displayed percentage rounds down to tenths. Only a full checklist yields 100%. The current room list covers the original 55 indexed rewards. Overall includes another 33 one-time scripted rewards. Undiscovered entries use room-local numbers, with names and amounts revealed on collection.

## Evidence and scope

Flag numbers below are hexadecimal, with the high bit first within each byte. The original save stores 256 bytes of scene flags starting at offset 380. See SAVE_IMAGE, Sce_flag_init and the game save writer in code_8006430C.c. No item names or narrative outcomes are needed.

| Group | Checks | Basis |
| --- | ---: | --- |
| Hidden finds | 88 | 55 distinct 400-relative spawn flags verified against 12 stage tables, plus message guards and writes at 320–33F and 34A |
| Buster parts | 31 or 32 | Current ownership at 500–51F. The starting routine can grant 510. Its corresponding 590 stock bit keeps it required if sold. General shop availability is insufficient evidence of acquisition. |
| Special weapons | 12 | The equipment menu checks 4C2–4CD. The default arm is excluded. |
| Materials | 37 | 558–57C. SUPPORT and func_801DB43C link ingredients to pending recipes or their results. A dedicated first recipe uses a separate result. Crafted parts that were sold retain their recipe-specific stock markers. |
| Gear and keys | 29 | 520–526 and 528–53D. Excludes the boot grant and unused slots. |
| Side quests | 14 | Eight outcomes, three gift handovers, and three trades. See below. |
| Donations | 8 | Stage 1C transfers held objects to flags 38–3F. Possession alone is insufficient. |
| Mini-games | 5 | Three final course awards at 201–203 and two final prize flags at 314–315. Repeat wins are ignored. |
| Max upgrades | 14 | Twelve owned weapons with every purchasable level complete, plus maximum life and canteen capacity. Levels come from the five bytes per weapon in the saved player records. Targets match 60 price rows at 8008D8EC and the shop limits in moji.c. |
| Story | 13 | Encounter and gate milestones 50–5C. The ending transition in code_800680BC.c sets 55. The final credit can be visible in live play even when the last saved state predates that transition. |

## Quest logic

The outcome checks use 205 with 207, 211, 213 with 214, 21B, 234, 37, 2F and the town condition after 52C. See stages 05, 0F, 10, 08, 1C and 06. Timeout flag 206 alone gives no credit. The two robbery resolutions share one check. The town condition follows the four packed building states checked by func_8010EB68 and both outstanding damage counters. Intact buildings also qualify. Opening a repair or travel menu earns nothing.

Gifts use 1E0–1E2. Trades use the three pending flags at 21D–21F or the subsequent reward, donation or recipe result. The original shop clears an owned part on sale, so part ownership can decrease. Items must be reacquired for a complete inventory. Repeatable consumables, balances, scores, individual dialogue variants and alternative outcomes are outside this definition.

## Verification limits

The regression suite checks the US asset tables, script guard patterns, single-bit inputs, synthetic incomplete and complete states, and progress rollback. A synthetic state tests the calculation but cannot prove that every flag is reachable together. The region, original data, side quest outcomes, sold items, and mode differences need real playthrough saves before a universal 100% claim. Mods that remap flags or change recipes may disagree.
