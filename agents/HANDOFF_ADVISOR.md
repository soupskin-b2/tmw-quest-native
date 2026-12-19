# Handoff for the advisor - 2026-12-19 (from [deepseek 1214], session 09)

You are picking up the GPU/performance workstream on "The Midnight Walk" on Quest 3 (Branch B, the Godot hybrid
renderer). This file is the entry point: mission, state, what was tried, what is open, how to run things. Detailed
evidence lives in the reference pages listed in section 9.

## 0. TL;DR

- Target (user, non-negotiable): the game behaves like PC-with-a-Quest-3 = 72 Hz, native res 1680x1760 per eye
  (screen percentage 100), native game tick, NO reprojection/AppSW, in all sections of the game. Lossless first,
  conservative lossy allowed (each listed in `reference/LOSSY_CHANGES.md` for the user's review).
- App alone at sp100 + foveation 2 (Potboy Valley, `--no-msaa`) is now **16.5 ms App ms = 54-55 fps** (was 21.4 ms /
  43 fps at the start of 2026-12-18). Draw calls 1360 -> 472, tris 748k -> 368k thanks to occlusion culling.
- Frame math: observed frame time = App ms + ~1.8-2.3 ms (VrApi overhead). 72 Hz needs App <= ~12.0 ms.
  So the app-alone gap is **~4.5 ms of App ms** (not 3): 16.5 -> ~12.0.
- Coexist (Godot app + UE game process on the headset) at sp100 is **blocked on RAM/CPU**: app PSS 3.78 GB, free
  RAM ~0.7 GB while the UE loads, swap PSS ~1.5 GB; the UE VR-mode startup either never ticks or dies and the VR
  system restarts. Coexist only ever worked at sp25 (session 07/08: app 72 fps, 8 Hz state).
- Where a real advisor with tools can help most: (1) finding ~4 ms in the sp100 GPU frame (numbers in section 5),
  (2) the sp100 memory budget / coexist, (3) the CPU budget (UE GameThread alone is 11.4-12.2 ms/tick vs 13.9).

## 1. Architecture in 12 lines

- The unmodified UE 5.3 exe runs under Wine/Amphora on the Quest in a patched `-nullrhi` mode ("nullrhi_render").
  It owns all game logic. An injected exporter (`hybrid/tmw_export.c` + `tmw_snap.h`, wire contract
  `hybrid/contract/tmw_contract.h`, doc `reference/STATE_CONTRACT.md`) writes a per-frame state snapshot to the
  Godot app over TCP 47100 (or a file) and receives feedback (what was drawn, XR input).
- The Godot app (`godot_hybrid/`, fork `C:/Users/sussy/Documents/mod dev/godot_472_tmw`, package
  `com.local.tmwhybrid`, `--hybrid`) builds the level from baked UE data (`assets/levels/*.json`, `.glb` meshes,
  generated UE-dumped `.gdshader`s under `project/shaders/ue/gen/`) and renders from the state stream. It owns
  nothing game-wise.
- VR path (B1-B4 done, session 09): launch the game with `-dx11 -vr XRSystem` under the headless OpenXR runtime
  `tmwxr` (`xr/tmwxr.c`, bridge `Local\TMWXRBridge`): UE uses VR player classes; `TMW_VR_NORENDER=1` cfg keeps
  `bIsGameRenderingEnabled` 0 and calls `UpdateLevelStreaming` per tick -> the UE VR process costs 0 GPU.
  Input: `scripts/pc/xr_inject.py` drives the session through the exporter (stick, head, hands, haptics).
- The app is launched with the flags `--hybrid --spot=0 --hide-companions --no-msaa --ue-screen-percentage=100
  --xr-foveation=2` (foveation level 2 was approved by the user, RC-02). "spot=0" selects the checkpoint
  (Potboy Valley = default spot 03_Potboy_Valley; the level streams sublevels Persistent_Background_Objects,
  TMW_TheSpark_Persistent, 03_Potboy_Valley, 02_Monster_Encounter).

## 2. Headset / GPU facts

- Quest 3: Snapdragon XR2 Gen 2, Adreno 740 (VrApi steady state: CPU4/GPU=4/4 at 1920/545 MHz, Temp 41-43 C),
  Android 14 based Horizon OS, 7.9 GB RAM. adb `192.168.0.232:5555` (Wi-Fi).
- The GPU is at DVFS level 4/4 locked; no thermal issue seen (41-43 C).
- App memory at sp100: TMW_MEM static 685.2 MB, vram 1704.2 MB (tex 1310.1, buf 244.7); PSS 3.78 GB (Graphics
  2.12 GB = GL mtrack 1.94 GB, Native Heap 1.25 GB = libc_malloc). Pre-occlusion PSS was 3.61 GB.

## 3. What the 16.5 ms consists of (all measured at sp100+fov2, Potboy Valley, app alone)

Sources: `reference/GPU_BREAKDOWN.md` (whole page is the measurement log), session 09 `SESSION.md`.

GPU profiler timestamps (`--gpu-profile`, printed as `GPU PROFILE (total 18.5-19.7)` with scopes, profile-ms units):
| scope | ms |
|---|---:|
| Render Opaque + Transparent | 15.15-15.20 |
| TMW_post_begin (bloom chain + setup) | 0.66-0.75 |
| TMW_after_views | 0.05 |
| TMW_after_half | 0.05 |
| TMW_after_vb (fused VRS tonemap: hfog, LUT, vignette blur, dither, sharpen-stripped) | 2.37-2.42 |

Hide-node attribution with occlusion ON (`--debug-hide-node=`; default App 16.55):
| hidden | App | delta | note |
|---|---:|---:|---|
| StaticMeshActor | 14.56 | -1.99 | all static mesh actors (gen materials) |
| DecalActor | 15.72 | -0.83 | 204 decals, 9 dc |
| HISM_BaseClass | 15.98 | -0.57 | 1080 foliage/rocks, mostly masked |
| BP_EasyFog | 16.07 | -0.48 | half-res (quarter-res) fog pass, 43 dc |
| Batch_StaticMeshActor | 16.07 | -0.48 | 46 dc |
| Niagara | 16.30 | -0.25 | ~109 nodes, 19k tris |
| BP_FakeVolumetricSphere | 16.46 | -0.09 | |
| BP_Groundfog | 16.48 | -0.07 | |
| FlameHalo | 16.49 | -0.06 | |
| Rock_ (name match) | 16.41 | -0.15 | Ground_/Cliff_ did not match any PV tile names |

Pre-occlusion composition measurements (still valid scale): gen-shader "material section" = 4.2 ms (texture
fetches 0.7, math ~3.5), dominated by the `lwlwlwswlclclc` / `lwlwlwlwswlclclc` families (-3.11 when overridden
flat), `m_double_normal_core` -0.56, "gen2" (1202 surfaces) -0.70. Strip probes: strip-mat 16.82 (i.e. material
section ~4.2 of 20.87), strip-mat-tex 20.31, strip-vs ~0, strip-fog +0.2, strip-ue-light +2.1 SLOWER,
strip-indirect +3.0 SLOWER.

Post decomposition (tonemap, measured when it was 3.03; now 2.40): hfog slow branch was 1.04 -> now 1-tap + mediump
path (L-09a/L-09b), LUT 0.23, vignette blur 0.24, pow 0.12, dither 0.15, rest ~1.2-1.3 (DRAM bandwidth floor).
`--debug-no-bloom`: App 16.0 (-0.5, vram -37 MB) -> the whole bloom chain is only 0.65-0.75 ms.

## 4. What session 09 (12-18) shipped, and the numbers

(commits: main repo 81d7c78..e17c599 + earlier 4604376.., nested godot_hybrid repo ad63d93..a5396cb)
1. Tonemap: hfog bilateral slow branch in mediump, depth x4096 (`TMW_HFOG_MP`, -0.43); hfog edge branch single
   nearest-depth quarter-res texel (`TMW_HFOG_1TAP`, -0.19). Default on Android, opt-outs `--no-tm-hfog-mp/1tap`.
2. Decals: per-decal SkyLight SH9 ambient precomputed at the decal projection normal (`TMW_DEC_FAST_AMB`, -0.47);
   dynamic-trip light loop (`TMW_DEC_DYN_LOOP`, -0.42, lossless). Default on, opt-out `--no-decal-fast-amb`,
   `--no-decal-dynloop`.
3. EasyFog: SkyLight SH9 ambient evaluated per vertex (`TMW_EF_AMB_VS`, -0.27). Default on, `--no-easyfog-ambvs`.
4. **Occlusion culling back ON by default for Quest** (`ue_globals.gd occ_culling_off()` returns false for --hybrid
   on Android; opt-out `--no-occlusion-culling`; `--occ-exact` forces it): exact occluders + HZ culler (fork
   `servers/rendering/renderer_scene_occlusion_cull.cpp`), ray default 1024 -> 512 (`boot_controller.gd`).
   19.67 -> 16.5 ms, dc 1360 -> 472, tris 748k -> 368k, rcpu 3.49 -> 4.21 ms. Parity: snapshot diff vs
   pre-occlusion build meanabs 0.770 / px>15 36,890 / px>30 2,679 vs run-to-run control 0.387 / 18,297 / 1,346
   (differences sit in the same fog/silhouette noise cells).
5. Occluder memory: exact occluders cost 540 MB [anon] (Embree `modules/raycast/raycast_occlusion_cull.cpp` BVH
   over 8.6M tris) + 166 MB static. `--occ-simp-tris=N` (in `level/level_occluders.gd _make_exact_occ`): build the
   occluders from the mesh's own LOD index buffers (finest <= N tris, compacted referenced vertices). Android
   default 400 (opt-out `--occ-simp-tris=0`, non-Android default 0). 400: App 16.52, dc 472, tris 367,620,
   [anon] 62 MB, PSS 3.81 GB (150: dc 484; 1000: dc 474, PSS 3.90). Shipped default: App 16.50, dc 468, static
   685.2, PSS 3.78 GB. Parity vs exact: meanabs 0.829 / >15 61,092 / >30 4,825 (2-3x control noise; worst cells
   = same fog cells + a red-structure edge speckle).
6. Audit of default-on lossy flags (occ base 16.55): --no-light-fp16 16.95 (+0.40 -> still useful);
   --no-fp16-varyings 16.69 (+0.13 weak); --no-gdf-vertex 16.55 (0); --no-post-fp16 16.58 (0);
   --no-fast-sphere-spec 16.60 (0); --no-fast-easyfog 16.52 (0). L-05/L-07/L-09/L-15 are drop candidates.
7. Also earlier in session 09: parity framework v0.2 (`reference/PARITY_FRAMEWORK.md`), VR path B1-B4, heap cut
   744.7 -> 571.7 MB static (compact `_ue_gen_registry()`), G2 pre-measurement, Godot GPU profiler timestamps.
8. Tooling: `scripts/quest_gpu/{runseq.sh,qco.sh,qpull.sh,ggpu_sum.py,snapdiff.py,visdiff.py,co_timeline.py}`
   (copied from the scratchpad); `h1_coexist.sh` hardened (HOME keyevent before start; timeout 60 on `am start -W`;
   on 90 s no-output it dismisses a blocking OS permission dialog via BACK + force-stop
   com.android.permissioncontroller and retries).

Lossy list for the user: `reference/LOSSY_CHANGES.md` (L-01..L-23), cards `reference/review_cards/RC-01..05`
(RC-01 rewritten for the occlusion reversal).

## 5. Open problem 1 - another ~4.5 ms of GPU at sp100 (the main gap)

Budget: App ms must go 16.5 -> ~12.0. Everything below was measured app-alone at sp100+fov2, PV.

Already tried and did NOT help (do not repeat blindly):
- Gen-shader code removal is non-monotonic on this Adreno: strip-ue-light +2.1 ms SLOWER, strip-indirect +3.0
  SLOWER; strip-fog +0.2; light-simple / light-nospec / light-prefetch 0; `--mat-fp16` (declare the whole gen
  material section mediump) 0; `--debug-strip-vs` 0.
- LOD: `--godot-lod-px=4` 20.52 (worse; tris went UP to 851k), `--no-godot-lod` 32.95. (default godot index-only
  meshopt LODs at 2 px are on and are huge: 3.78M -> 748k tris).
- TMW_LRZ_SORT (sort by lrz + near-depth buckets) -0.12 (noise).
- `--tm-hfog-nodepth` 16.48 (0), `--debug-no-bloom` -0.5 (feature), `--occ-max-tris=1000000` 17.11 (bad trade).
- No shadows/decals-off etc. earlier: shadows/decals off 0 at the G-GPU probe.
- Godot's own engine-side: post is fused in our compositor (`rendering/ue5_postprocess_compositor.gd`), engine's
  Tonemap bypassed at sp100.

Still open / hypotheses worth an advisor's eyes:
- Post: after_vb 2.4 (bandwidth floor per earlier advisor) + post_begin 0.7; after_views/half 0.1. Could the
  bloom prefilter be fused into the tonemap's scene read (bloom is 1 frame late then) or restructured? VRS only on
  the tonemap so far (VRS tonemap active, size 1680x1760 multiview).
- Transparent set ~3.6 ms total: decals 0.83 (after fast-amb/dynloop; diag flags `--decal-diag=`, `--decal-max-lights=N`),
  EasyFog 0.48 (halfres fog pass at quarter res, 43 dc; `--easyfog-diag=`), Batch_SMA 0.48, HISM (masked foliage) 0.57,
  Niagara 0.25.
- StaticMeshActor 2.0 ms (opaque gen materials) + the rest of opaque (~9.6 ms incl. landscape tiles, sky, other
  meshes): the gen-shader material section is the bulk (4.2 ms measured pre-occlusion, family
  `lwlwlwswlclclc`/`lwlwlwlwswlclclc` 3.1). Generated GLSL is a DXBC translation ("register variables" rf0/r0..,
  swizzled writes) in `project/shaders/ue/gen/*.gdshader` from a converter (see `agents/reference/` and the
  `level/level_ue_materials.gd` build-time transforms: dead-code strips, `--debug-strip-*`, `--debug-strip-mat-only=`).
  Untested hypothesis: register pressure / occupancy / instruction cache. Swarm audit results (T01-T04:
  `reference/swarm_gpu_audit/`, `RESULT.md`, `out/T01..T04`: 18 texture calls in gen shaders, 474 unused uniforms,
  336 duplicate fetch signatures, 1775 const-if, 9271 const-ternary, 5724 of 22936 ue_cb3 vec4 slots never
  referenced, ETC2 set 1763.9 MB, 17 dup-candidate texture groups 2043 files, ShellHill LOD1 200 tris vs LOD0)
  are sitting there under-used.
- Foveation level 2 is the user-approved max (RC-02) and screen percentage 100 is fixed. No reprojection.
- `--debug-geo-census`, `--debug-id-render`, `--debug-hide-surfaces`, `--override-shader=a,b` (flat unshaded in
  place: MeshInstance3D + MultiMesh + StandardMaterial3D), `--debug-hide-transp-except=__none__`,
  `--debug-list-shaders` are available (see `boot_controller.gd` / `GPU_BREAKDOWN.md`).

## 6. Open problem 2 - coexist at sp100 (RAM and CPU)

- Device RAM 7.9 GB. App alone at sp100: PSS 3.78 GB (after the occluder cut), Free ~0.68-0.70 GB seen via VrApi
  `Free=`. With the UE loading: Swap PSS 1.46 GB.
- 4 coexist attempts at sp100:
  - s9_co_occ512 (exact occ, app PSS 4.26 GB): app hooked + tcp connected; UE stuck at "waiting for GameEngine:
    objs=29659" (export.log) before the 64 s window; a second try with 300 s window -> **VR system restart at
    13:18:30** (ocms/horizon/systemui/keepalive/app.amphora and the Godot app all "has died" within ~1 s after
    Free=683-708 MB).
  - s9_co_simp300 (simp occluders, 300 s): app up 55 s, hooked; the UE reached "hook installed at tick 0" +
    "patched mode: world ... found" + "vr norender mode", 0 state frames in 323 s; app 48 fps while the UE loaded
    (proc_ms 37.9 vs 21.5 before UE), Free 695 MB, Swap PSS 1.46 GB. No crash.
  - s9_co_simp600 (600 s): the UE died at 15:23:34 (`app.amphora:wine has died: fg +1 TOP`, `app.amphora has died`)
    followed ~25 s later by another round of system-service deaths (deviceauthserver, backuptransportservice,
    horizonmediaplayer, guidebook) = VR system restart; 0 state frames; app 46-47 fps during load (proc max 143
    ms), 51 after.
- What worked before (session 07/08, sp25, occluders off): app alone 72 fps 10.5 ms proc; with UE: 70-72 fps, state
  ~8 Hz, PSS ~3.4-4.0 GB, MemAvailable 1.5 GB alone -> ~0.4 GB free with UE (so it was tight then too, but it ran).
- Ideas not tried: cutting app RAM (texture dedupe T03 2043 dup-candidate files; render targets ~150 MB; static
  685 MB minus occ 113 MB); running the coexist / UE startup with a slower app (e.g. sp50) to see if it is pure
  memory; UE side `ue_mem.sh`, `probe_amph.sh`, `smaps_app.sh` exist; amphora settings in `scripts/q.sh`.
- Tools: `scripts/quest_hybrid.sh <tag> tick:0 <wait_s> [k=v ...]` (VR-mode launch under tmwxr, pushes tmwxr.dll,
  tmw_export.dll, cfg, waits, pulls export.log/xr/tmwxr.log); `scripts/h1_coexist.sh <tag> <sp> <ue 0|1> <secs>`
  with env `PKG`, `APP_ARGS`, `VR=1 TMWXR_RES=320x336 LINGER_S=640 SNAP_MS=100 UE_EXTRA="TMW_VR_NORENDER=1"`.

## 7. Open problem 3 - CPU / tick budget (Branch C territory, but it caps 72 Hz)

- G2 pre-measurement (session 09, UE VR norender alone, no snapshots): GameThread 11.4-12.2 ms/tick; cpuLevel 4:
  71 ticks/s, GT 86.8 % of a core = 12.2 ms/tick; cpuLevel 6: 47 ticks/s, 54.2 % = 11.5 ms/tick. Gate G2 (advisor 9):
  fail if UE GT alone (exporter off, cpuLevel 6, unthrottled) > 12.5 ms. 72 Hz frame = 13.89 ms.
- App render CPU (`rcpu_ms` in TMW_QUEST_PERF): 4.2-5.0 ms with occlusion (was 3.49); app GDScript state driver
  0.65 ms/frame; exporter delta on Quest 8-10.5 ms cold tier 16 / 12-13.5 lossless (session 08 numbers).
- Branch C order (advisor 9): exporter -> spins (0xb5c250, SwitchToThread) -> AngelScript VM 0x39c3a70.
  `reference/PLAN_BRANCH_B.md` phases B1-B6/B-gate, C, A.

## 8. How to run things (read this before touching the headset)

Rules (from the user): never modify the game install; never `adb reboot`; never touch `com.mantasylum.keepalive`;
no push; commit tag `[deepseek 1214]`/`[<your tag>]` with body `Work by: <agent> (<model>)`; update STATUS /
DECISIONS / reference in place; sessions folders are history; advisor is advisory only; never `rm -r` through
`godot_hybrid/project/assets` (junction to the remake); scratchpad `.oak/tmp/tempN`; `godot_hybrid/` is a nested
git repo.

Shared headset queue (device is shared with agent wren / TWD mod): `~/questqueue` (`C:/Users/sussy/questqueue`),
the daemon owns adb; do not call adb directly from your own shell. Submit jobs:
```
cd ~/questqueue && python quest.py run --owner <you> --timeout 1500 [--no-wait] \
  --cwd "C:/Users/sussy/Documents/mod dev/tmw_quest_native" -- \
  "C:/Program Files/Git/bin/bash.exe" scripts/quest_gpu/runseq.sh .oak/tmp/gpu/seq_x.txt
```
`quest.py status|ls|wait <id>|cancel <id>`; board: `quest.py board post --owner <you> "..."`. Quick adb:
`quest.py adb -- shell "..."` (but /sdcard args are MSYS-converted: wrap in a script or avoid).

Standard loop:
1. Write a list file `.oak/tmp/gpu/seq_x.txt`, lines `tag|extra APP_ARGS` (e.g. `s9_x_flag|--no-foo`).
2. Submit `runseq.sh .oak/tmp/gpu/seq_x.txt` (app-alone sp100+fov2: `--hybrid --spot=0 --hide-companions --no-msaa
   --ue-screen-percentage=100 --xr-foveation=2` + the extra flags). ~3-5 min per run (app load ~53 s, sometimes
   200 s when an OS dialog had to be dismissed).
3. Results: `captures/quest/<tag>/{logcat.txt,samples.txt,start_app.txt}`; summary `python scripts/quest_gpu/ggpu_sum.py
   <tag>...` prints `App med/min | FPS med | perf=(fps, dc, tris, vram, proc_ms, rcpu_ms)`.
   `VrApi` lines: `App=NN.NNms`, `FPS=n/72`, `Stale=`, `CPU4/GPU=4/4,1920/545MHz`, `Free=MB`, `Temp=`.
   `TMW_QUEST_PERF: profile=... fps= dc= tris= vram_mb= proc_ms= phys_ms= rcpu_ms= setup_ms mem_static_mb=...`.
4. Snapshots: add `--quest-snap=/sdcard/Download/amphora-test/tmw/<name>.png` to the extra flags; pull via a queue
   job `scripts/quest_gpu/qpull.sh <name.png>` (bare names only -> `.oak/tmp/gpu/<name.png>`); diff:
   `python scripts/quest_gpu/snapdiff.py A B` (meanabs, >4/8/15, blackspot), `python scripts/quest_gpu/visdiff.py A B
   outprefix` (writes `<out>_x8.png` + `_worstcrop.png`, prints row bands + worst tile). Run-to-run noise control
   is roughly meanabs 0.3-0.4 / >15 14-18k / >30 1.3k.
5. Rebuild APK (host-side, ~90-110 s, no adb): `(cd godot_hybrid && bash tools/export_hybrid_apk.sh > <abs log>
   2>&1)` -> `godot_hybrid/project/builds/TMWHybrid_FastDev.apk`. Install through the queue:
   `cd ~/questqueue && python quest.py adb -- install -r -g "C:/Users/sussy/Documents/mod dev/tmw_quest_native/godot_hybrid/project/builds/TMWHybrid_FastDev.apk"`.
6. GPU profile: add `--gpu-profile` -> `GPU PROFILE (total Xms)` blocks with scope names in logcat.
7. `--gpu-profile` and diag flags live in `godot_hybrid/project/{rendering,level,ui}/*.gd` (grep the flag name).

Traps learned the hard way:
- **Do not edit `scripts/*.sh` while a queue job may be executing it** (bash reads incrementally; an edit mid-run
  corrupted a run: the script jumped into its abort path). Create new scripts or edit when the queue is idle.
- A leftover OS dialog (e.g. a permission dialog launched by another app) blocks ALL VR launches (`vrshell`
  SystemUXController: "Launch is blocked because: a Reprojected OS dialog is currently showing"); symptom =
  perf=None, app never logs. `h1_coexist.sh` now handles it (HOME before start, dialog dismiss on 90 s timeout).
  Check `captures/quest/<tag>/samples.txt` and `start_app.txt` if perf=None.
- `stay_on_while_plugged_in` was 7, got reset to 0 at some point; h1_coexist wakes the device
  (KEYCODE_WAKEUP + proximity broadcast); if launches fail, check windows via `dumpsys window windows | grep
  Window` (GrantPermissionsActivity = the dialog).
- Bash `sleep N` with N>~20 in EXECUTE gets blocked; use `until ...; do sleep 3; done` or TASK.
- Windows MSYS: `/sdcard/...` argv given to bash.exe by the queue is converted to `C:/Program Files/Git/sdcard/...`;
  inside scripts `export MSYS_NO_PATHCONV=1` works for adb calls; qpull.sh takes bare names.
- Device goes to sleep/idle sometimes; never `adb reboot`. Another agent (wren) shares the device: keep jobs
  <= ~15-20 min, don't hog.
- The app takes ~53 s to load; `samples.txt` has "app up after N s".

## 9. File map (read these next)

- `agents/STATUS.md` - one-page state (updated 2026-12-18 14:30)
- `agents/DECISIONS.md` - D-001..D-017 (D-017 = GPU workstream rules; D-014 = user decisions incl. foveation 2
  approved, one-UE-tick-behind accepted, order B -> C -> A)
- `agents/reference/GPU_BREAKDOWN.md` - all GPU probes/numbers (499 lines, the measurement log)
- `agents/reference/LOSSY_CHANGES.md` + `review_cards/RC-01..05` - review list for the user
- `agents/reference/PLAN_BRANCH_B.md` - roadmap and gates (B1-B6/B-gate, G-GPU, G2, C, A)
- `agents/reference/PARITY_FRAMEWORK.md` - parity spec (layers L0-L4; numeric per item + shader checks + isolated
  views, frame SSIM gate only)
- `agents/reference/STATE_CONTRACT.md`, `reference/TOOLS.md`, `reference/DEVICE.md`, `reference/INDEX.md`-style map
- `agents/reference/swarm_gpu_audit/` (RESULT.md, reports/T01-04.md, out/T01..T04: audit.csv, candidates.md 127 KB,
  vram.md, lod_dc.md) - free-swarm audit results, under-used
- `agents/sessions/09_2026-12-18_deepseek-v4.1-flash-1214/SESSION.md` - session 09 log (582 lines; GPU stretches
  1-5 at the bottom), advisor_resp9/10/11.txt, advisor_prompt11.md
- `agents/sessions/08_.../HANDOFF.md`, `07_.../HANDOFF.md` - earlier handoffs
- Code: `godot_hybrid/project/rendering/{ue_globals.gd (flags, occ_culling_off), ue5_postprocess_compositor.gd
  (fused tonemap/bloom/vblur/VRS), ue_scalability.gd}`, `level/{level_occluders.gd, level_ue_materials.gd (gen
  shader build), level_fx.gd (decals), level_build.gd}`, `shaders/compute/ue5_tonemap_hdr.glslfrag`,
  `shaders/ue/ue_mobile_decal_box.gdshader`, `shaders/ue/M_BP_EasyFog_OneSided.gdshader` +
  `m_bp_easyfog_common.gdshaderinc`, `shaders/ue/gen/*.gdshader`, `ui/boot_controller.gd` (occ rays, perf, flags,
  live debug at tick 6)
- Fork (C++): `C:/Users/sussy/Documents/mod dev/godot_472_tmw/servers/rendering/renderer_scene_occlusion_cull.{h,cpp}`
  (fork's HZ occlusion culler, `tmw_*` members, `tmw_occ_max_samples` 512), `modules/raycast/raycast_occlusion_cull.cpp`
  (Embree BVH), mobile renderer patches for the subpass (TMW_ALPHA_DEPTH_INPUT)
- Device scripts: `scripts/{h1_coexist.sh, quest_hybrid.sh, q.sh, bench_vr.sh, ue_mem.sh, smaps_app.sh,
  probe_amph.sh}`, `scripts/pc/{xr_inject.py (synthetic head/hand/stick/haptics over TCP 47101), parity_truth.py,
  tmwsnap_dump.py}`, `scripts/quest_gpu/*` (new helpers)
- UE side: `hybrid/{tmw_export.c, tmw_launch.c, tmw_snap.h, contract/tmw_contract.h}`, `xr/tmwxr.c`

## 10. Suggested next steps (my opinion; override freely)

1. Get the advisor's view on the 4.5 ms GPU gap: specifically (a) whether post (3.2 ms) has any structural cut left,
   (b) how to attack the gen-shader material section (3.5 ms math on Adreno 740; code removal backfires), (c) whether
   the transparent set can be reorganized (decals 0.83 + EasyFog 0.48 + Batch 0.48 + HISM 0.57 + Niagara 0.25).
2. RAM for coexist: what to cut next (texture dedupe? static 685 MB? render targets?), and whether to run a
   coexist test at a lower sp to isolate memory vs CPU. (The user's goal is sp100, but a diagnostic at sp50/sp75
   would separate the two failure modes.)
3. CPU: is the UE GameThread 11.4-12.2 ms compatible with 72 Hz next to the app's ~4.5 ms render CPU on 4-6 cores?
   Branch C options (exporter delta, spins, AngelScript VM).
4. Don't forget the non-GPU pending items from session 09: VR stick-zero (pawn keeps its last velocity after the
   stick is released; the 0 reaches Enhanced Input, braking looks game-side), dynamic actors in the hybrid app
   (`bridge_bound=0`, needs a snapshot-fed registry), 10-min soak (blocked on memory), B5 pacing, B6 lifecycle,
   G2 gate.
