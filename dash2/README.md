# RockManDash2 development source

This directory contains PhantaAura's Nintendo 3DS changes for [BlackhawkGT/Elysium](https://github.com/BlackhawkGT/Elysium/tree/ef3fb615511a678719dfa523b14a055b446895b5). It builds a separate application from RockMan3DS. For the published preview, use the matching source archive on the [Preview 1 release](https://github.com/PhantaAura/RockMan3DS/releases/tag/dash2-preview-1).

## Prepare a fresh source tree

Run these commands from this directory. They create a new sibling checkout and copy the changed files over the pinned upstream revision. Choose an unused destination to preserve any local changes.

```sh
git clone https://github.com/BlackhawkGT/Elysium.git ../../RockManDash2-build &&
git -C ../../RockManDash2-build checkout --detach ef3fb615511a678719dfa523b14a055b446895b5 &&
cp -R 3ds src ../../RockManDash2-build/
```

Follow the [3DS build and setup guide](3ds/README_3DS.md) in that checkout. Use your own game disc. The port and upstream source are licensed under [GPL-3.0](LICENSE.md). Disc data, HOME Menu artwork and third-party mod assets are excluded.

## Changes under test

- Optional data mods in **Options → Mods**, including compatibility with [Kion's original Miku Legends 2 patch](https://github.com/kion-dgl/Miku-Legends-2). The guide explains how to convert a local copy.
- Disc text loading, a dialogue replay limit and an RGB clear-color correction.
- Software Updates and opt-in Wi-Fi reports with a separate [report endpoint](../report-worker/worker.mjs). The feed tracks the published preview. Deploying the worker is a separate operation.

## Emulator coverage

On the US disc, an instrumented build with the original Miku mod replayed 116 player and weapon sequences and 237 stage player sequences on both Old and New 3DS profiles in Azahar. All 15 special weapons activated. Some replays overlapped scene transitions. These checks do not establish pixel accuracy, full story progression, weapon damage or hardware compatibility.
