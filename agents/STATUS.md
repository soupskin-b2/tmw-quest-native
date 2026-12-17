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
| Exporter, PC | works, lossless-optimised | delta 4.2 ms lossless / 3.4 ms cold tier 16 (checks 0 bad, 0 would-miss); keyframe first snapshot ~90 ms |
| Exporter, Quest | fits the tick budget | delta 8-10.5 ms cold tier 16, 12-13.5 ms lossless (was 42-62); 8-12 ms with a TCP client connected |
| Godot app, remake as-is | not viable | 40-42 fps, PSS 5.3 GB, physics 11-33 ms |
| Godot app, `--hybrid` | app alone sp25: 72 fps; with UE: 71-72 fps (occluders off) | alone sp25 proc_ms 10.7 (occ on) / 9.8 (off), state driver 0.65 ms/frame, mem_static 821 MB, PSS 3.4-4.0 GB |
| UE process memory | not the blocker | ~0.93 GB PSS (+0.1 GB wine); device RAM 7.9 GB |
| Visual parity on PC | Stage 3 done | masked SSIM 0.96-0.978 vs real exe (ceiling ~0.99) |
| XR bridge (`xr/tmwxr.c`) | PC-verified, Quest partly | live XR feedback loop on Quest not verified |
| VR-mode boot | open | UE boots to MainMenu, not the gameplay world; UE VR needs a real RHI |
| Per-component parity + review cards | NOT built | user requirement (see DECISIONS D-011) |
| Dynamic actors in hybrid app | broken by strip | `bridge_bound=0`: need a snapshot-fed registry |

## Next (priority order; details in `sessions/08_*/SESSION.md`)
1. App to 72 fps next to UE: confirm the hybrid default (occlusion culling off, s8_co2c: 71-72 fps, stream 23.5 Hz) in a
   default-args coexistence run; keyframe apply hitch (~65-95 ms for a 1 MB keyframe at world transitions); native heap
   bisect (mem_static 821 MB of the 1.37 GB libc heap); build sublevels from SEC_LEVELS instead of boot-spot groups.
2. Cold tier default decision (currently opt-in; 0 would-miss on 3 PC scenes incl. moving ones).
3. Remaining Branch B items (XR loop live, VR boot, RHI-less XR session, dynamic-state driver features).
4. Per-component parity framework + human review cards (swe-main swarm is available for bulk work).

## Hard rules
Never modify the game install; never `adb reboot`; never touch `com.mantasylum.keepalive`; do not push; commit tag
`[agent]` + body `Work by: ...`; after headset runs `bash scripts/q.sh end; bash scripts/q.sh cleanup`.
