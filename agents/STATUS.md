# STATUS (one page; update when something changes - last: 2026-12-17 06:45, session 07)

## Goal
The Midnight Walk (UE 5.3 exe, Wine/FEX on Quest 3) on Quest 3: native 1680x1760/eye, 72 Hz, no AppSW/reprojection;
visuals as close to PCVR as possible (lossless first, small labelled lossy changes only with the user's approval);
input/headset behave like PCVR. No interpolation, no skimping.

## Design in one paragraph (Branch B, "Godot hybrid")
The unmodified exe runs the game logic on the Quest in memory-patched `nullrhi_render`. An injected exporter
(`hybrid/tmw_export.c` + `tmw_snap.h`) writes a per-frame state snapshot (contract: `reference/STATE_CONTRACT.md`);
a Godot app (`godot_hybrid/`, package `com.local.tmwhybrid`) renders from it and sends back what it drew + XR input.
Godot owns no game state. (The older standalone port is the "Godot remake" = repo `the_midnight_walk`.)

## Where each piece stands

| piece | state | number that matters |
|---|---|---|
| Exporter, PC | works, lossless-optimised | delta snapshot 80 -> 10 ms (7 ms with opt-in cold tier) |
| Exporter, Quest | works, still too slow | delta 208-246 -> 42-62 ms (32-41 ms cold tier); needs ~14 ms for 72 Hz state |
| Godot app, remake as-is | not viable | 40-42 fps, PSS 5.3 GB, physics 11-33 ms |
| Godot app, `--hybrid` strip step 1 | better, not there | 50 fps (App 18.0 ms), PSS 4.25 GB; target 13.9 ms |
| UE process memory | not the blocker | ~0.93 GB PSS (+0.1 GB wine); device RAM 7.9 GB |
| Visual parity on PC | Stage 3 done | masked SSIM 0.96-0.978 vs real exe (ceiling ~0.99) |
| XR bridge (`xr/tmwxr.c`) | PC-verified, Quest partly | live XR feedback loop on Quest not verified |
| VR-mode boot | open | UE boots to MainMenu, not the gameplay world; UE VR needs a real RHI |
| Per-component parity + review cards | NOT built | user requirement (see DECISIONS D-011) |
| Dynamic actors in hybrid app | broken by strip | `bridge_bound=0`: need a snapshot-fed registry |

## Next (priority order; details in `sessions/07_*/HANDOFF.md`)
1. Cut the remaining ~13 ms of snapshot cost outside the component loop (log flushes, asset-decl scan, MPC scan, crc32).
2. Validate the cold tier in a moving scene, then decide the default.
3. App to 72 fps: stream only UE-loaded sublevels, find the 1.45 GB native heap, dynamic-actor registry.
4. Remaining Branch B items (XR loop live, VR boot, RHI-less XR session, dynamic-state driver features).
5. Per-component parity framework + human review cards (swe-main swarm is available for bulk work).

## Hard rules
Never modify the game install; never `adb reboot`; never touch `com.mantasylum.keepalive`; do not push; commit tag
`[agent]` + body `Work by: ...`; after headset runs `bash scripts/q.sh end; bash scripts/q.sh cleanup`.
