# STATUS (one page; update when something changes - last: 2026-12-19 00:15, session 10 (Gate 1 PASSED))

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
| XR bridge (`xr/tmwxr.c`) | Quest live verified (vr6-vr38) | poses->UE POV exact, hand rigs follow, stick strafe 350 cm/s + 30 deg snap turn, haptics+matchbox interaction end to end |
| VR-mode boot | B1-B3 done (dev route), B5/B6 open | VR mode boots into Spark world (dev route), TMW_VR_NORENDER ticks 30-68/s, 0 xrEndFrame; `-vr XRSystem` = VR player BP; 0 UE GPU cost |
| Per-component parity + review cards | NOT built | user requirement (see DECISIONS D-011) |
| Dynamic actors in hybrid app | broken by strip | `bridge_bound=0`: need a snapshot-fed registry |
| G-GPU probe (app alone, Potboy Valley, fov2) | DONE: above gate | sp100 21.36 ms (43 fps, GPU% 1.0), sp50 13.49 (66-67), sp25 10.83 (73); fixed ~10.9 + pixel ~10.5 at sp100; pp-bypass -2.2, no-vrs-tonemap -1.0 |
| GPU workstream (D-017, session 09; `reference/GPU_BREAKDOWN.md`) | in progress, sp100+fov2 app alone now **16.5 ms (54-55 fps)** | heap -173 MB (static 571.7 -> 737.4 with occluders); tonemap 3.03 -> 2.40 (hfog-mp + 1-tap); decals 1.75 -> ~0.83 (per-decal SH ambient + dynamic loop); EasyFog 1.0 -> 0.48 (per-vertex SH ambient); occlusion culling back ON for Quest (exact occluders, 512 rays): 19.67 -> 16.5 ms, dc 1360 -> 472, tris 748k -> 368k, rcpu 3.5 -> 4.2; PSS at sp100 4.26 GB (occluders +166 MB static) -> coexist with UE at sp100 OOMs, needs RAM cuts |
| B4 input+interaction | verified | matchbox: matches spawned, 3 OpenXR haptics -> bridge -> exporter (hand=1 amp .98/.34/0); stick-zero still walks (game-side, open) |
| G2 pre-measurement (UE VR norender alone, no snapshots) | GT 11.4-12.2 ms/tick | cpuLevel 4: 71 ticks/s, GT 86.8% of a core = 12.2 ms/tick (s9_g2: 11.4); cpuLevel 6: 47 ticks/s, 54.2% = 11.5; at 72 Hz GT uses ~87% of the tick -> no headroom for exporter inside the tick |
| Hybrid app memory (`sp100+fov2`, app alone, dumpsys meminfo) | **Gate 1 PASSED (session 10)** | **1.73 GB PSS (`1,693 MiB`, was `3.74 GB` -> `-2.01 GB` / `-53.6%`)**: Native Heap `568 MiB` (`-853 MiB`), Graphics `922 MiB` / GL mtrack `768 MiB` (`-1,147 MiB` via VMA 32 MB + `00000_tmw_memopt.pck` + terrain buf cleanup), `vram 803.9 MB`, `Free RAM 2.86 GB` alone, warm boot `38-40s`, `App 16.73 ms`, parity `meanabs 0.805` / `0` blackspot |
| 10-min soak (`sp100+fov2` app + UE VR norender) | **PASSED (`s10_co_w5_soak`, session 10)** | **5,034 live UE5 VR frames** streamed over TCP 47100 (`unresolved=0`, `haptics=0`, `alive=4,089` flat, `0` LMK kills, `0` Horizon OS restarts, `0` errors; `Godot PSS 1,652-1,744 MiB`, `UE Pss 1,341-1,683 MiB`, `Free RAM 618-1,170 MB`). Next blocker = Gate 2 CPU contention (`FPS 46 -> 17` while UE saturates CPU, snaps back to `72 fps` on UE exit) |

## Next (user-approved order 2026-12-18; full roadmap in `reference/PLAN_BRANCH_B.md`)
0. **G-GPU probe DONE (2026-12-18)**: sp100+fov2 = 21.4 ms GPU, 43 fps (sp50 13.5, sp25 10.8; fixed ~10.9 ms of which
   post 2.2 incl VRS tonemap 1.0; fog/sky 0). STOP condition of the gate met (>16-18 ms): user decision needed before
   Phase A polish (accept lower screen percentage, e.g. sp50 13.5, or fund a GPU breakdown project for the fixed ~11 ms).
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
