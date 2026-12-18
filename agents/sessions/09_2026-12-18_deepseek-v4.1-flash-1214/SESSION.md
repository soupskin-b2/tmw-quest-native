# Session 09 — [deepseek 1214], DeepSeek V4.1 Flash 1214 — started 2026-12-18

User message (12-18): parity feedback (numeric per item, shader checks, isolated VFX/vignette/LOD views, full-frame SSIM
only as a gate) + decisions: (1) lossless default stays, (2) foveation 2 ok, review cards yes, (3) tick-behind "has to
be", (4) order: VR-mode path first, then UE tick/G2, then flat-mode finishing, (5) start the parity framework. Asked for
a full plan to the final goal and to consult the advisor.

## Done so far
- `reference/PARITY_FRAMEWORK.md` rewritten to v0.2: layers L0-L4 (per-section numeric tables incl. T1 tape-to-tape and
  T2 statediff; L2 shader numeric probes; L3 isolated renders R-geo / R-lit / R-lod / R-vfx / R-post; L4 frame gate),
  report format, review cards (foveation 2 approved), build order.
- `reference/PLAN_BRANCH_B.md`: "Order of work from now" replaced by the roadmap to the final goal with phases
  B (VR-mode path: B1 MainMenu -> gameplay, B2 UE VR without real RHI, B3 XR feedback live, B4 input drives gameplay,
  B5 frame contract) -> C (UE GameThread / Gate G2 on Quest, Branch C fallback) -> A (rendering gaps 1-9) -> P (parity
  framework, parallel) -> gates (G1 failed, G2 unassessed) + discrepancy -> closure table.
- `DECISIONS.md`: D-011 update (v0.2 direction), D-014 (user decisions 12-18), D-015 (parity layers L0-L4).
- Advisor: prompt in `.oak/tmp/temp9/prompt9.txt` sent to chat 6ff762dd86cb6196 (users 10 -> 11); reply polled by
  `.oak/tmp/temp9/poll9.py` -> `.oak/tmp/temp9/gemini_resp9.txt` (copy to `advisor_resp9.txt` when in).
- Framework build:
  - `scripts/pc/parity_truth.py` (L1 checkers, 13 sections; `--selftest`; identity PASS + different-scene FAIL smoke);
  - `scripts/pc/tmwsnap_dump.py` extended: skeleton poses, MID/MPC tables, decals, widgets, ISM, captures, custom prim;
  - `agents/reference/review_cards/`: README + RC-01 occlusion culling off (pending), RC-02 foveation 2 (approved 12-18),
    RC-03 vignette blur half, RC-04 occ rays 1024, RC-05 occ cap 1M (pending).
- Commits: 4604376 (decisions, parity spec v0.2, roadmap, parity_truth.py), 13e3ac4 (review cards), 22bd6b5 (L1 decode +
  checkers for the remaining sections).
- Advisor: first send (session 09 prompt) failed after ~15 min with "Can't reach Gemini (1185)"; Retry clicked; the
  second attempt completed (16,580 chars) -> `advisor_resp9.txt` (copy of `.oak/tmp/temp9/gemini_resp9.txt`). Takeaways:
  insert sp100 + foveation 2 GPU gate right after B2; measure C in VR mode; B2 probe = real -dx11 -vr + tmwxr
  (TMWXR_RES=64x64) + bIsGameRenderingEnabled=0 (UE 5.3 XR fails on -nullrhi); B6 lifecycle (BIND_IMPORTANT, sleep ->
  TMW_FLAG_PAUSED, TCP reconnect both orders); G2 fail > 12.5 ms GT alone at cpuLevel 6; Branch C order exporter ->
  spins -> AngelScript VM; parity: RenderDoc GBuffer extraction + EngineShowFlags (viewmode Exec compiled out in
  shipping), SPIR-V pair probes, tolerances, VFX/LOD/post metrics; unlisted discrepancies (hand lag at 24 Hz, blink
  gameplay, stereo specifics, morphs/WPO/mirrored transforms, sequencer cameras, audio listener/latency). Folded into
  PLAN_BRANCH_B.md (gates, B1-B6, C, A10, table), PARITY_FRAMEWORK.md, DECISIONS D-016, STATUS.

## Phase B work (same session, continued)

### B1 - why VR boots MainMenu: different Wine prefix; fixed (dev route)
- Amphora keeps per-launch-target settings: files/amphora/settings/games/<id>.json (wine.args + wine.env) and the prefix
  is files/amphora/prefixes/<ditto id>. VR launch (`TheMidnightWalk -dx11 -vr -windowed -ResX=1280 -ResY=720 -nosplash`)
  = id 10b7b3cacdbb; flat launch (tmw_launch --inject ... -nullrhi -nohmd) = id b83c5d644992. The flat prefix had
  Engine.ini `[/Script/EngineSettings.GameMapsSettings] GameDefaultMap=/Game/Levels/TMW_TheSpark_Persistent.TMW_TheSpark_Persistent`
  (line 77) + SaveGames/Slot01.sav (9035 B, BP_SaveGame with TMW_TheSpark_Persistent checkpoint actor); the VR prefix
  10b7b3cacdbb had neither (Engine.ini 4278 B, no SaveGames dir).
- Fix: backed up VR Engine.ini (`.oak/tmp/temp9/vr10b7_Engine.ini.orig`), appended the GameMapsSettings section, copied
  Slot01.sav into 10b7.../Saved/SaveGames/ (via /data/local/tmp + run-as app.amphora cp; backup/restore is app data, the
  game install was not touched). Result: the VR process boots the Spark gameplay world: export.log
  `patched mode: world ... (TMW_TheSpark_Persistent) found`, snapshot alive=4163 levels=9 widgets=227 skinned=50
  niagara=118 (MainMenu was alive=631 levels=0 widgets=184). (The authentic menu-driving route via tmwxr stays the plan
  for B3/B4 validation.)

### B2 - zero-render VR: TMW_VR_NORENDER=1 (exporter) -> real RHI + XR session, no scene draw
- hybrid/tmw_export.c: in unpatched (VR) mode with TMW_VR_NORENDER=1 pretick() calls patched_pretick(): keeps
  FViewport::bIsGameRenderingEnabled (0x7e69630) = 0 every tick (log shows the engine set it back twice: 'was 1, clearing
  (hit 0/1)'), UpdateLevelStreaming every tick, ViewLocationsRenderedLastFrame fill; tickflush cvars stay patched-only.
- s9_vr1 / s9_vr2 / s9_vr3 (UE VR alone, TMWXR_RES=320x336, cfg TMW_SNAP_MS=100): tick rate ~66-70/s (was 5.9-6.6/s
  with the render), 0 xrEndFrame calls (no frames presented), snapshot (stream) every ~100 ms, guard fires once
  (snapshot 11/13 read fault -> next snapshot keyframe, ok). UE memory during norender alone: wine PSS ~200 MB,
  app.amphora ~95 MB; MemFree 409-548 MB, MemAvailable 1.21-1.36 GB.
- UE 5.3.2 source (mirror Mccrae15/Unreal-engine-5.3.2; .oak/tmp/temp9/OpenXRHMD.cpp, ue_priv/LevelTick.cpp):
  UWorld::Tick calls XRSystem->OnStartGameFrame (LevelTick.cpp:1323) / OnEndGameFrame (1781). FOpenXRHMD::OnStartGameFrame
  (OpenXRHMD.cpp:3022) calls UpdateDeviceLocations(true) (xrLocateSpace per device, :3194) every tick and
  OnBeginSimulation_GameThread (:3191) -> xrWaitFrame + EnumerateViews (xrLocateViews) -> but that returns early unless
  bShouldWait (set only by OnBeginRendering_GameThread from the render path) and RenderBridge. Input:
  OpenXRInput FOpenXRInput::SendControllerEvents -> xrSyncActions. FOpenXRHMD::GetCurrentPose reads cached DeviceLocations.
- tmwxr instrumentation (xr/tmwxr.c): FRAMELOOP log every 72 ticks (++g_n_ticks in xrWaitFrame and xrSyncActions) with
  wait/locviews/locspace/sync/poll/end counts and rate; once-only 'first xrSyncActions call' / 'first xrLocateViews call'.
  In s9_vr1/vr2: FRAMELOOP 0 lines -> xrWaitFrame never called (bShouldWait stays false without rendering).

### B3 first light - app (hybrid) foreground + UE VR norender, app-first: WORKS (s9_co_vr2)
- h1_coexist.sh with `PKG=com.local.tmwhybrid APP_ARGS="--hybrid --spot=0 --hide-companions --no-msaa
  --ue-screen-percentage=25 --state-log --state-tcp=47100 --state-feedback --gd-prof" VR=1 TMWXR_RES=320x336 LINGER_S=70
  SNAP_MS=100 UE_EXTRA="TMW_VR_NORENDER=1"`.
- Results: app hooked 20:26:52, `tcp connected 127.0.0.1:47100` 20:27:25, UE VR world found 20:28:0x; TMW_STATE frames
  1..255 over 20:28:08-20:28:39 (~8 Hz), nodes 1337, feedback 255, unresolved 0; app 72 fps, proc_ms 11.45-11.53,
  rcpu 4.0-4.8, dc 1360 tris 747864; tmwxr: 'xr bridge: attached Local\TMWXRBridge (seq=5 tracking=7)' 20:28:09.303,
  'first xrLocateViews call cap=0', 'first xrSyncActions call' 20:28:07.893, 'xrLocateSpace(hand 0 grip)' after attach.
  VrApi FPS=72/72 App ~ (from s8: 11.1 ms). No xrEndFrame (UE presents nothing; Godot owns the real session).
- Memory: a first attempt with the old full port app (com.local.themidnightwalk, default PKG of h1_coexist) failed: the
  RunActivity app.amphora process died ~0.7 s after start (3 retries, 20:10:25-28) and a manual VR start was LMK-killed
  15 s in (free 280 MB, swap 2.6 GB used; killinfo 22551 app.amphora:wine; 'LMKKillNotifier ... Amphora'). With the
  hybrid app (--hybrid, 1.7 GB PSS) the VR norender session starts and survives alongside. Still tight: MemFree ~0.3-0.5 GB.
- Commits: 209992b (TMW_VR_NORENDER, tmwxr counters, h1_coexist UE_EXTRA); tmwxr counter extension (locspace/poll/ticks).

### s9_co_vr3 (same recipe, tmwxr with full counters) - XR calls per tick in norender VR
- FRAMELOOP lines (tmwxr.log): ticks=217..577, wait=1 (constant), locviews=2 (constant), locspace 1512 -> 4032
  (+504 per 72 ticks = 7 per tick), sync 431 -> 1151 (+144 per 72 = 2 per tick), poll 221 -> 581 (+72 per 72 = 1 per
  tick), end=0. Tick rate during the app stream 30-55/s (app at 72 fps proc 11.9 ms).
- Reading (UE 5.3.2 source): OnStartGameFrame every tick -> UpdateDeviceLocations -> xrLocateSpace x7 (head + hands
  aim/grip; live bridge poses from the app via the exporter feedback -> shm) and xrPollEvent x1; input plugin
  SendControllerEvents -> xrSyncActions x2 per tick (buttons/axes from the bridge); xrWaitFrame/xrLocateViews only the
  initial pair (bShouldWait default true in the ctor -> one WaitFrame + EnumerateViews; then false because
  OnBeginRendering_GameThread never runs without a render). xrEndFrame 0 (nothing presented; Godot owns the display).
- So gameplay sees live head/hand poses (GetCurrentPose <- DeviceLocations) and live action states every tick with zero
  UE render; no tmwxr frame pacing (UE tick limiter governs: 30-55/s with the app, 66-68/s alone).
- Still to verify for B3/B4: that UE's game camera / hand rigs actually move with the bridge poses (snapshot views vs
  app XR pose), input actually drives gameplay (needs a controller press or a synthetic feedback injection), haptics.
