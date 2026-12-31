# RockMan3DS private report intake

The Cloudflare intake is live for MML1 private testing. The game only sends a report after a player reviews it and taps **Send Wi-Fi**. Without a configured host it offers **Prepare report** and **Save locally**. Existing GitHub QR, recent log, and full local export remain available. No GitHub issue is created automatically.

## What players share

Open **Options → Report Bug**. Confirm or cycle the detected model, choose a category, describe the issue with the system keyboard, and optionally select a log. Log choices are off by default. The selector cycles through available files, from the current session to four earlier ones. A missing clean-exit marker flags a possible interruption. A hard power-off, an earlier build or a launch failure can also cause this. These are last-flushed application diagnostics. They do not contain Luma dumps.

Review shows the actual text. The transport includes version, selected model, category, log index (-1 means none, 0 current, 1–4 previous), player text, and optional diagnostics derived from the last 16 KiB. It keeps only recent numeric stage, frame, update and audio indicators and broad error categories. No raw file paths, save data or memory dump are attached. Players can still type personal information, so the keyboard prompt warns against that. A report has a 6 KiB maximum. Sending and update checks share one network slot. An interrupted submission can have reached storage, so the client never retries it automatically.

## Local tests

From the repository root with Node, Python and Clang installed, run the following.

```sh
python3 decomp_port/tests/regression.py
root="$PWD"
tmp=$(mktemp -d)
cc -fsanitize=address,undefined -Idecomp_port/src decomp_port/tests/report_flow.c -o "$tmp/report-flow"
(cd "$tmp" && ./report-flow && node "$root/report-worker/test.mjs" report-12345.txt)
```

Use Wrangler 4 from this directory with `wrangler dev --local --ip 127.0.0.1 --port 8789` for a local KV test. Post only synthetic data to `http://127.0.0.1:8789/v1/reports` as text/plain.

## Cloudflare deployment

The active Worker is `rockman3ds-reports.phantaaura.workers.dev`. The build uses this hostname by default. Pass `--report-host ""` for local export only. Forks should use their own endpoint or disable uploads. Keep the receiving account private and use Wrangler login for maintenance. Never include credentials in game files. For a separate deployment create a new KV namespace and replace the binding ID before deploying.

Reports expire after 30 days in Workers KV under `rockman3ds-private-reports`. In the Cloudflare dashboard open Workers KV, select this namespace and look for `mml1/YYYY-MM-DD/<uuid>.txt` ending in the player's 12-character receipt ID. Dates are UTC. Allow time for KV propagation. The public endpoint accepts POST only. Do not publish player reports. Cloudflare handles IP addresses for rate limits. No IP is added to the stored text. Rate limits are approximate per location. Monitor spam and free quota exhaustion. Local export works even if the service is unavailable.

[Workers KV limits](https://developers.cloudflare.com/kv/platform/limits/), [Workers plan limits](https://developers.cloudflare.com/workers/platform/limits/), [rate-limit binding](https://developers.cloudflare.com/workers/runtime-apis/bindings/rate-limit/).

## Updater diagnostics

Opening Software Updates retries a missing or failed check. The client allows a brief Wi-Fi association delay, tries IPv4 resolution with a second 3DS resolver when needed, and falls back to the same repository's raw manifest if Pages fails. Downloads still require confirmation and an exact size and SHA-256 match. The boot log records the result, network status, detail code and revision. Network values are 0 success, 1 service, 2 DNS, 3 connect, 4 TLS, 5 HTTP response, 6 cancellation and 7 rate limit. A detail of 200 indicates an HTTP response. Parsing still has to succeed before the UI shows a verified version.
