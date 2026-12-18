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

## Next (user-approved order 2026-12-18; full roadmap in `reference/PLAN_BRANCH_B.md`)
0. **G-GPU (inserted, advisor 9, right after B2 / parallel with C)**: Godot standalone at sp100 + foveation 2 on
   Potboy Valley with pass breakdown (sp25 is already 10.8-11.1 ms GPU of 13.9).
1. **Phase B - VR-mode path first**: B1 why the VR process boots to `MainMenu` and how to reach the checkpoint world;
   B2 UE's VR path with no real RHI (or zero render cost); B3 XR feedback loop live on Quest; B4 input drives gameplay;
   B5 frame-loop contract (`XR_FB_space_warp` off, layer pose == rendered pose, 72 fps numbers).
2. **Phase C - UE GameThread cost / Gate G2** (fexprof.sh + simpleperf, cgroup/cpufreq with the Godot app foreground;
   game tick vs exporter split; Branch C levers if the game tick alone is > ~11 ms).
3. **Phase A - rendering gaps**: keyframe apply hitch (~340 ms / ~160 ms), SEC_LEVELS-driven sublevel build, drive the
   remaining state sections (skeletons, MID/MPC, env, FX+age, decals, ISM, widgets, captures), dynamic-actor registry,
   audio listener, UMG, native heap bisect (mem_static 727-821 MB of 1.37-1.44 GB libc heap), sp100 re-test, state rate.
4. **Phase P - parity framework v0.2** (`reference/PARITY_FRAMEWORK.md`): L1 per-section checkers, L2 shader probes,
   L3 isolated renders (R-geo/R-lit/R-lod/R-vfx/R-post), L4 frame gate, review cards. Build started session 09.
Decided 12-18 (D-014): cold tier stays opt-in (lossless default); foveation level 2 approved; one-tick-behind accepted.
Open user actions: review cards (occlusion culling off default in `--hybrid`, half-res vignette blur, occ rays, occ cap).

## Hard rules
Never modify the game install; never `adb reboot`; never touch `com.mantasylum.keepalive`; do not push; commit tag
`[agent]` + body `Work by: ...`; after headset runs `bash scripts/q.sh end; bash scripts/q.sh cleanup`.
