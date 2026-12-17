# Session 06: [deepseek 1214], DeepSeek V4.1 Flash 1214, 2026-12-16 ~11:45 to 2026-12-17 ~02:25 (handoff / paused)

Working with the user through Oak. Commits tagged `[deepseek 1214]`, body "Work by: [deepseek 1214] (DeepSeek V4.1 Flash 1214)".

## Task
Branch B (hybrid) handoff from session 05 (`../05_2026-12-16_quick-smart/HANDOFF.md`): B.1 on the PC (statediff
probe), then STATE_CONTRACT + exporter, B1 end to end, then Quest.

## Advisor: Gemini web (user's Google account), mode "Deeper analysis 4 Neon", thinking High
- User asked for Gemini (browser, not Antigravity) as design advisor for the session, verified in the UI:
  mode picker aria-label "Open mode picker, currently Neon High"; thinking submenu "High Extra thorough" checked.
- Setup: Brave closed by the user. Copying the Brave profile to scratchpad did NOT work (all Google cookies are
  `v20` app-bound; Brave deleted all 3158 copied cookies at startup -> only 6 fresh ones, not logged in).
  Working setup: launch the REAL user-data-dir in our own Brave window on Oak's hidden desktop via WINDOW
  (`--remote-debugging-port=9333 --remote-allow-origins=*`), logged in as sandiegosaurus@gmail.com.
  WINDOW launch args: program `C:\Program Files\BraveSoftware\Brave-Browser\Application\brave.exe`,
  args `--user-data-dir=C:\Users\sussy\AppData\Local\BraveSoftware\Brave-Browser\User Data --remote-debugging-port=9333 --remote-allow-origins=* --no-first-run --no-default-browser-check --window-size=1480,980 https://gemini.google.com/app`.
  (A detached subprocess from EXECUTE died when the shell exited; WINDOW keeps it alive. Do NOT relaunch the
  user's own Brave while this one is open: same user-data-dir lock.)
- Driver: scratchpad `.oak/tmp/temp5/gem.py` (Playwright `connect_over_cdp("http://127.0.0.1:9333")`):
  `tabs | goto URL | text [n] | eval JS | shot PNG [full] | wait ms | title`. For uploads/clicks use ad-hoc
  Playwright scripts on the same CDP port. Gemini UI: `[contenteditable="true"]` is the composer,
  `keyboard.insert_text(prompt)` then click button `Send message`. Response text is in `model-response`
  (only fills in when generation completes; while thinking the container shows only the thinking title).
- Prompt 1: attached HANDOFF.md, B1_FINDINGS.md, RESULTS.md, PLAN.md, DIRECTION.md, TOOLS.md; asked for design
  review, fail-fast gates, B.1 items, unlisted null-RHI divergences, parity/state-contract infrastructure,
  call-outs. Full answer saved in scratchpad `.oak/tmp/temp5/gemini_resp1.txt` (do not commit scratchpad).
- User: keep the chat for back-and-forth; start new chats if needed (can keep old tabs / conversation tab).

### Gemini's advice (short; full text in scratchpad gemini_resp1.txt)
1. Branch B is right, but four structural issues in the handoff order:
   a. `nullrhi_render` (CanEverRender=true + null RHI) very likely still runs UE's RenderThread/FSceneRenderer
      into FNullDynamicRHI -> explains 3.15-core CPU + the GPU-Niagara crashes; would re-add the RenderThread
      bottleneck on Quest. Test (A) short-circuit `GetRendererModule().BeginRenderingViewFamily` or (B) plain
      `-nullrhi` + surgical patches of the ~5-8 game-state CanEverRender sites (Niagara/Cascade activation,
      SkeletalMeshComponent BeginPlay, UMG).
   b. Quest feasibility deferred too late: test early (a) gameplay GameThread cost + RSS on Quest in
      `-nullrhi`, (b) Godot foreground OpenXR + Amphora background coexistence: LMK/OOM, cross-APK shared
      memory/IPC (Android has no /dev/shm; SELinux), combined RAM, IPC latency, (c) Godot's 21 ms -> <12 ms
      optimization path. Gate 0A..0D before the exporter.
   c. OpenXR/input/pacing underspecified: Godot owns OpenXR; tmwxr must proxy HMD pose, controller grip/aim
      poses, all action states, FOV/IPD, haptics back; do not run two independent 72 Hz clocks (beat judder):
      FrameRateLimit=0 in UE, each xrWaitFrame of UE blocked on a FrameTick token from Godot (also kills the
      ~10% limiter spin). 1-frame pipelining (sim N while GPU renders N-1) is not interpolation but must be
      agreed with the user; late-latch pose question.
   d. Parity comparison must be zero-drift: run the SAME exporter DLL inside the normal exe too, capture the
      normal exe's rendered frame + its binary snapshot for the same frame K, replay the snapshot in Godot
      (record/replay ".tmwsnap" tape); separately diff normal vs nullrhi_render snapshots for sim parity.
      Do not compare two live runs (temporal drift).
2. Architecture recommendations: no GUObjectArray walk / strings per frame in process; in-process interned
   handle table (entity/asset ids), flat packed binary structs (~300 KB-1.5 MB/frame), triple-buffered lock-free
   shared memory, C++ GDExtension in Godot (not GDScript), 1-bit RequestFullKeyFrame, snapshot header with
   schema_version/frame ids/world time/flags/crc, all RVAs+offsets in one header checked at load.
3. B.1 specifics: pose check: use exact `ComponentSpaceTransformsArray[2]` + `CurrentReadComponentTransforms`
   offsets, no heuristic; test with irrational gap (`--gap 1.37`) on an animated gameplay checkpoint; also hash
   morph target weights (stop-motion look may use morph/VAT). LastRenderTime: exporter setting it is sound
   (write on GameThread using UWorld->GetTimeSeconds()), also check PredictedLODLevel/URO, Niagara visibility
   culling, FlushRenderingCommands/GFrameNumberRenderThread draining, audio listener pose. Extra CPU: normalise
   by FPS first (FrameRateLimit!), sample per-thread. Blueprints: grep for ReadRenderTargetPixel etc (any
   gameplay readback = must supply reverse channel); purely visual captures -> godot SubViewport on
   capture_epoch; GetViewportSize in VR may be desktop mirror size - match normal VR's value; spectator = mirror.
4. Unlisted divergences: MPCs (world ParameterCollectionInstances), CustomPrimitiveData, morph targets, ISM/HISM
   transforms, spline meshes, geometry caches/Chaos cloth, world clocks/pause state for Time-driven materials,
   camera fades/modifiers, bOwnerNoSee/bOnlyOwnerSee, media textures/videos. UI: semantic export for subtitles
   (read subtitle manager) + generic UWidgetTree/CachedGeometry export for menus -> Godot SubViewport quad,
   verify Slate still ticks in our mode. GPU Niagara: CPU emitters -> read FNiagaraDataSet CurrentData ->
   MultiMesh; GPU emitters -> export asset_id/transform/params + replicate natively in Godot (statistical
   parity, labelled).
5. Gemini call-outs: "nullrhi_render safe once GPU Niagara cvars off" = wrong; "only test Quest at step 4" =
   wrong order; "Godot feeds poses, UE on FrameRateLimit=72" underspecified; "no interpolation" vs 1-frame
   pipelining needs user sign-off.
- Offered follow-up: draft Gate 0 test plan + STATE_CONTRACT v0.1 binary schema (not requested yet).

### Gemini follow-up 2 (prompt2.txt, answer gemini_resp2.txt in scratchpad)
Sent our verification results + questions A-E. Key answers:
- STATE_CONTRACT v0.1 draft (C header `tmw_contract_v1.h`): little-endian packed 8-byte-aligned records, header
  (magic "TMWS", version, flags KEYFRAME/PAUSED/WORLD_RESET, section table), interned asset ids (path emitted
  once on first sighting, also FName params), entity_id = (gen<<20)|slot, sections: VIEWS, ASSET_DECL,
  ENTITY_SPAWN/DESPAWN, TRANSFORMS (64B), SKELETONS (40B bone TRS: pos3f+quat4f+scale3f from UE's 96B doubles
  + morph weights), MIDS, MPCS, CUSTOM_PRIM_DATA, LIGHTS, ENV_STATE, NIAGARA_CPU, NIAGARA_GPU, DECALS,
  SCENE_CAPTURES, WIDGETS; Godot-side basis conversion; reverse channel TmwFeedbackPacket (ack_frame_id as
  lockstep token, HMD eye views, hand poses, inputs, REQ_KEYFRAME, vis_ids main view, shadow_vis_ids shadow-only).
- Visibility feedback: use option (i) + bootstrap: main-view vis_ids get LastSubmitTime+LastRenderTime+
  OnScreen = World->TimeSeconds; shadow-only vis_ids get +4 and +8 only (not OnScreen); never all-visible
  (49 meshes tick_opt 3 in potboy_valley, only 1 rendered normally -> would over-tick). 1-frame lag matches UE;
  seed LastRenderTime on newly spawned/Niagara in generous frustum for first 2 frames; TimeSeconds resets on map
  load (UE inits -1000); pause semantics automatic. Stock Godot exposes no culled list: either patch Godot's
  RendererSceneCull::_cull_scene (per-entity bitset, ~0.02 ms) or do a cheap bounding-sphere frustum test in the
  GDExtension/exporter over the LRT-sensitive components (<0.05 ms, conservative over-tick).
- Hook: startup patches cannot come from tmwxr DllMain because RHIInit runs before OpenXR loads the runtime;
  build `tmw_launch.exe` (CreateProcessW suspended, verify PE TimeDateStamp/opcodes, patch, ResumeThread) or
  Wine proxy DLL (version.dll + WINEDLLOVERRIDES). Per-frame: vtable swap on GEngine->UGameEngine::Tick (shadow
  copy of vtable, replace Tick slot): PreTick applies feedback + writes LastSubmitTime/RenderTime with
  World->TimeSeconds; then Orig Tick (UWorld::Tick etc.); then PostTick snapshot (tear-free, GC idle). Avoids
  5-byte E9 inline trampolines (rel32 distance under FEX, SMC invalidation). Lockstep: FrameRateLimit=0 in UE,
  PreTick blocks on Godot ack_frame_id (also removes limiter spin).
- Gate 0 (Quest): 0A gameplay checkpoint GT real work + RSS (`fexprof.sh` headless at CPULEVEL 4/6 + RSS/thermal):
  green GT <= 9.0 ms @l4 / 9.5 @l6, total UE CPU <= 1.3 cores, RSS <= 2.2 GB; yellow 9.5-11.5 ms -> Branch C,
  RSS 2.2-2.8 GB -> trim UE streaming pools; red GT > 12.5 ms @l6 or RSS > 3.2 GB.
  0B Godot foreground + Amphora background 10-min soak: test localhost TCP first (Wine winsock <-> Godot, 768 KB
  @72Hz + 4 KB ack), measure oom_score_adj/cgroup/meminfo/dumpsys meminfo/RT latency; green: no LMK, MemAvail
  >= 800 MB, combined PSS <= 5.2 GB, GT degrade < 15%, IPC p99 <= 1.5 ms. If throttled: BIND_IMPORTANT Service
  in Amphora + ASharedMemory via ParcelFileDescriptor (no sharedUserId on Android 13+).
  0C audit Godot 21 ms title scene (pass breakdown, road to <= 11.5-12 ms; else surface trade-off to user).
- Staging: go straight to a minimal in-process v0.1 exporter writing .tmwsnap from the normal exe (not
  ue_runtime_scene dumps: tearing). Stage 1 frozen-frame parity (exporter in normal exe, trigger frame 300,
  stereo PNG + frame_300.tmwsnap from same UGameEngine::Tick, Godot GDExtension reads .tmwsnap, SSIM/FLIP on menu
  + potboy_valley; cross-check snapshot vs ue_runtime_scene on paused exe). Stage 2 live IPC with normal exe
  (shm ring/loopback TCP; spawn/despawn, REQ_KEYFRAME, exporter CPU < 0.8 ms PC). Stage 3 flip to nullrhi_render
  + feedback + lockstep + input proxy (add Niagara/UI/SceneCapture incrementally). Stage 4 Quest B2.
- Check against our facts: potboy_valley normal matched Gemini's expectation (49/50 skinned with pose arrays,
  tick_opt {0:8, 1:2, 3:40}, recently rendered 1, pose arrays changing 3). tmwxr.log first line is ~13 s after
  session start, so patches indeed cannot come from its DllMain on Quest.

### Probe findings: checkpoint entry and nullrhi_render streaming (session 06, after matrix restart)
- Synthetic menu input (PostMessage/SendMessage WM_KEYDOWN/UP Enter, ShowWindow+SetForegroundWindow, mouse
  clicks, space, repeated) does nothing in `-nullrhi` / `nullrhi_render` (menu level stays MainMenu); works in
  normal. Cause: GUsingNullRHI -> FSlateNullRenderer; Slate/UMG layout+focus never completes. Not pursued (tmwxr
  will supply input in Branch B).
- Direct checkpoint boot: append `[/Script/EngineSettings.GameMapsSettings] GameDefaultMap=/Game/Levels/TMW_TheSpark_Persistent.TMW_TheSpark_Persistent`
  to Saved Engine.ini and launch with Slot01.sav's PlayerStartMap patched (capture_pc_truth.patch_save_tag). All 4
  checkpoints are sublevels of that persistent map; the game restores the checkpoint itself (same camera POV as
  menu->Story: normal direct [-8288.06, 28287.55, -1802.3] vs menu-Enter [-8288.06, 28287.55, -1802.3]). Normal
  direct (4164 comps, 11 levels, 146 FX keys/107 active, 405 MIDs, 385 widgets) matches menu-Enter normal except
  76 leftover menu widgets (461 vs 385) and 2 fog-card timing diffs. `statediff.py --direct` implements this
  (sleeps warm+30 instead of pressing keys).
- In `nullrhi_render` direct boot the world loaded but streamed sublevels never did: 5 levels / 479 comps after
  95 s; BP_SubLevelStreamer actors had CurrentStreamLevel="03_Potboy_Valley", CurrentStreamTime=83.3 (waiting);
  ULevelStreamingDynamic_1/_5/_8 had bShouldBeLoaded=true, bShouldBeVisible=true, LoadedLevel=0 (normal/plain
  nullrhi: LoadedLevel!=0). Evidence that UGameViewportClient::Draw never ran: UWorld ViewLocationsRenderedLastFrame
  / CachedViewInfoRenderedLastFrame empty and UWorld+0x130 LastRenderTime == 0 (normal: 1 view entry, LRT 29.08).
  Plain `-nullrhi` (CanEverRender false) DOES stream (FViewport::Draw takes the `!bIsGameRenderingEnabled` /
  bRenderingSuspended branch calling World->UpdateLevelStreaming()).
- Located in exe (capstone + .pdata + string xrefs): `FViewport::Draw` root **0x3614ec0** (1.5 KB, references
  "r.BufferVisualizationDumpFrames" rva 0x64c6320 and "r.VSync" rva 0x613d0b8); static
  `FViewport::bIsGameRenderingEnabled` byte at **0x7e69630** (main game has no SetGameRenderingEnabled function
  shape -> byte is simply set/read); `UWorld::UpdateLevelStreaming` at **0x36a3170** (called at 0x3614fa7 when
  World && World->IsGameWorld() && !bIsGameRenderingEnabled; jumps to 0x3615309 camera-cut reset loop, skipping
  the view-build/draw path). FViewport::Draw has `static bool bReentrant` at 0x827afb4.
- Probe fix `--stream-fix`: 2 s after start write 0 to image_base+0x7e69630. Verified: LevelStreamingDynamic_1/_5/_8
  LoadedLevel!=0; checkpoint world 3923 comps, 10 levels (missing Persistent_Background_Objects 40 comps), 400 MIDs,
  385 widgets, 50 skinned, 114 Niagara comps. RVA for later in-process exporter hook (must call UpdateLevelStreaming
  itself, or enforce bIsGameRenderingEnabled=0 every frame because movie-player transitions can reset it).
- `--lrt-approx 50` (scripts/pc/worldtime.py): locates UWorld::TimeSeconds empirically (4 near-equal doubles +
  2 float deltas inside UWorld; verified advances at wall rate) and writes TimeSeconds as float into
  LastRenderTime/OnScreen (+8/+12 from BoundsScale) of visible SkinnedMeshComponents every 50 ms. In nullrhi_render
  potboy_valley: 43/50 recently rendered and 9 pose arrays changing (normal: 1 / 3). Over-ticks because it marks
  ALL visible skinned meshes, not just the drawn ones (the exporter needs Godot's drawn list feedback).
- Open difference nrr vs normal at potboy_valley (with stream-fix): 74 Niagara components active in normal are
  inactive in nrr (NA_Dust/NA_Dust1/NS_StarsSpawn/NS_TunnelDustBright/NS_ShadowGate/...; mostly Dust emitters in
  Potboy_Valley/Monster_Encounter + BP_DarknessCloudRoom); Cascade FX active in both (29/32); missing
  Persistent_Background_Objects level. Cause not yet known (maybe activation depends on rendered state / flow).
- Component name `_2147481xxx` suffixes are per-run object numbers (cmp norm now strips `_\d{6,}`).
- User note: `mod_dev/arizonasunshine2` and `metro_awakening` hook code is Android arm64 (ShadowHook, IL2CPP /
  UE5.2 Android APK proxy) — not directly reusable for Windows x64 exe under FEX; concepts (loopback control
  server, UE reflection walker) already covered. User wants clean, open systems (not ad-hoc mucking); take system
  design decisions to Neon.

### Plan from here (advisor-informed)
1. Finish the 24-run checkpoint matrix (running as background task; logs `.oak/tmp/temp5/matrix.log`, tags
   `s06_cp_<scene>_<mode>_r1|r2`), analyse with statediff_cmp (FX, poses, components, MIDs, CPU, crashes),
   triage/fix crashes.
2. Probe-side LastRenderTime approximation: locate UWorld::TimeSeconds empirically (4 consecutive near-equal
   doubles followed by 2 float deltas in UWorld), write LastRenderTime/OnScreen for visible skinned comps every
   ~50 ms in nullrhi_render; check poses resume and compare to normal. Keep as probe approximation only.
3. Commit findings (B1_RESULTS.md / update B1_FINDINGS or new SESSION file), update TOOLS/README.
4. Then STATE_CONTRACT.md (based on Gemini v0.1 draft, adapted to what the dumper/GDExtension needs) and the
   in-process exporter + tmw_launch wrapper, Stage 1 frozen-frame parity. Ask Gemini to review the contract
   and the hook/RVA details when drafted.
5. Quest Gate 0 (with user when they're back): gameplay GT/RSS in nullrhi_render, Godot+Amphora coexistence.

### Verification of Gemini's claims against the repo (what actually holds)
- Grep of `tools/cache/gameplay_bps` + game `Script/*.as`: NO ReadRenderTarget*, DrawMaterialToRenderTarget,
  ClearRenderTarget2D, ExportRenderTarget anywhere. Only visual SceneCapture components (BP_PlayerFS,
  BP_PlayerVR, BPC_BlinkComponent, BP_PlayerSequencePawn, BP_VRSpectator, BP_DarknesCloudsSceneCapt,
  BP_DarknessCloudRoom, WBP_ItemCollection_Item, BP_ItemInvestigate), GetViewportSize in BP_PlayerVR /
  BP_ScreenInteractionWidgetActor, ProjectWorldToScreen in BP_ScreenInteractionWidgetActor. AngelScript only
  uses SetScalarParameterValue (MIDs). So no gameplay readback found.
- `LastRenderTime` is a private non-UPROPERTY float right after UPROPERTY `BoundsScale` in
  UPrimitiveComponent (header layout: BoundsScale, LastSubmitTime, LastRenderTime, LastRenderTimeOnScreen).
  Probe now reads it at `offset(BoundsScale)+4` / `+8`. Works: normal mode 49.773 / 49.815 at world time ~50
  (bRecentlyRendered True for BP_MenuPotboy CharacterMesh0 and PlayerFS' plain SkeletalMeshComponent).
- Menu pose arrays: offsets 0x608 and 0x618 are the two double-buffered `ComponentSpaceTransformsArray[2]`
  (16-byte TArrays back to back); 0x930 = third 33-bone array with identical hash across meshes (ref pose).
  Both buffers hash equal and unchanged in normal mode too -> the menu characters are simply static over the
  gap (or not ticked), not a wrong-array bug. Must verify on a gameplay checkpoint with an animated mesh,
  irrational gap. Probe now scans 0x3000 bytes, accepts num 1..1024, records LastRenderTime/OnScreen.
- Normal vs nullrhi CPU was NOT apples-to-apples: PC GameUserSettings.ini had FrameRateLimit=0 and
  bUseVSync=True: normal menu was GPU-bound (94% GPU, 2.35 cores); nullrhi modes are uncapped (no present).
  Probe now writes FrameRateLimit=<--maxfps, default 72> into GameUserSettings.ini (backed up once to
  captures/pc/GameUserSettings.ini.orig, restored in finally) for all modes.
  - `s06_cpu72_normal` (menu, cap 72): CPU 1.03 cores, GPU 48.3%, RSS 1020 MB, threads 36.5/28.0/12.2/4.9/4.8...
  - `s06_cpu72_nullrhi` and `s06_cpu72_nullrhi_render` runs: see below.

## What was done (running log)
- Read handoff, findings, D1 results, plan, direction, tools, statediff.py, statediff_cmp.py, ue_runtime_scene.py,
  UE source SkinnedMeshComponent.cpp/SkeletalMeshComponent.cpp (TickComponent, ShouldTickPose/UpdateTransform).
- Gemini setup + prompt 1 + answer saved.
- statediff.py edits: --maxfps (GameUserSettings.ini patch + restore), top_threads with tid+pct (OS thread
  descriptions empty: UE does not set them on this exe), pose scan, LastRenderTime/LastRenderTimeOnScreen.

### B.1c extra CPU: CLOSED (not a spin; frame-rate normalisation)
PC GameUserSettings.ini had FrameRateLimit=0 + VSync: the normal run was GPU-throttled, the null-RHI modes ran
uncapped. Menu, all at FrameRateLimit=72:
- `s06_cpu72_normal`: 1.03 cores, GPU 48.3%, RSS 1020 MB, threads 36.5/28.0/12.2/4.9/4.8/2.8
- `s06_cpu72_nullrhi`: 0.30 cores, RSS 729 MB, threads 24.6/2.5/0.9/...
- `s06_cpu72_nullrhi_render` (GPU Niagara cvars off): 0.21 cores, RSS 661 MB, threads 20.1/0.3/0.3/...
So no FSceneRenderer/RenderThread work or spin in `nullrhi_render` (Gemini's hypothesis (1) is disproved on PC);
at the 72 fps cap it uses less CPU than normal. `gpu_util_pct` from nvidia-smi now includes our Brave/Gemini
window (~14% on the hidden desktop); ignore it for capture runs. statediff default is now --maxfps 72.

### B.1a pose check: fixed; B.1b LastRenderTime: read works; tick options in gameplay
- `LastRenderTime`/`LastRenderTimeOnScreen` are private non-UPROPERTY floats in UPrimitiveComponent right after
  UPROPERTY `BoundsScale`: at `offset(BoundsScale)+4` = LastSubmitTime, `+8` = LastRenderTime, `+12` =
  LastRenderTimeOnScreen (floats). Probe reads them via `ue.props(cls)["BoundsScale"]["offset"]`.
  Normal menu: LastRenderTime ~ world time, bRecentlyRendered true on the 2 rendered meshes; nullrhi and
  nullrhi_render: LastRenderTime 0/-1000, bRecentlyRendered false everywhere, skinned pose arrays all identity.
- ComponentSpaceTransformsArray[2] is at component offsets 0x608/0x618 (two 16-byte TArrays back to back);
  0x930 is a third valid FTransform array (bone-space). FTransform is 96 bytes (vectorized doubles: quat 4,
  translation 3 + 1 pad, scale 3 + 1 pad). Two probe bugs fixed: (1) scanning past the object's PropertiesSize
  (class+0x58) read neighbouring heap objects -> fake arrays; (2) validation rejected arrays when a padding
  lane was non-finite or a bone scale was exactly 100 (59-bone meshes) -> hash/check only meaningful lanes,
  scale < 1e4.
- potboy_valley normal (`s06_cp_potboy_normal6`, gap 1.37): 4164 components, 50 skinned (49 with pose arrays),
  tick_opt histogram includes many 3 (OnlyTickPoseWhenRendered) + 0/1; 1 recently rendered mesh
  (BP_PlayerFS' 59-bone hands SkeletalMeshComponent, LastRenderTime advancing). BP_PotboyCommandIndicator's
  5-bone pose changes between dumps (3 arrays change) -> pose check confirmed working in a normal run. The menu
  meshes are simply static.
- Note: the dumper walk takes seconds, so world time advances ~11.6 s between A and B dump contents even with
  --gap 1.37.
- Checkpoint runs: normal potboy_valley at 72 cap: CPU 1.51 cores, GPU 40.9%, RSS 1400 MB.

## Commits
- (session start) ce50e2f was HEAD; next commit: statediff/pose/CPU/LastRenderTime probe fixes.

## Left open

### B.1d checkpoint matrix (done 13:56) + diagnostics (14:00) -> B1_RESULTS.md
- 24 runs (4 scenes x normal/nullrhi/nullrhi_render x r1/r2, `--direct`, `--gap 1.37`, `--maxfps 72`, nrr adds
  `--stream-fix` + Niagara GPU cvars) all rc=0, r1/r2 identical. Full tables in `B1_RESULTS.md`; summary in
  `.oak/tmp/temp5/matrix_summary.txt` (matrix_analyse.py).
- nrr vs normal: components/transform/MIDs/widgets/levels match except Persistent_Background_Objects (40 comps: 10
  ExponentialHeightFog, SkyLight_0, SpotLight_0, 8 StaticMeshActors, BP_FogControl*, BP_HeightFogPlacement,
  BP_LevelUtil) never loads (LevelStreamingDynamic_2 keeps bShouldBeLoaded/bShouldBeVisible/bShouldBlockOnLoad=true,
  LoadedLevel=0; siblings _1/_5/_8 load; loads in plain -nullrhi). 5 fewer MIDs in every scene
  (DefaultTextMaterialOpaque, MI_Eyelids, PP_VignetteBlur5_Spiral_Inst x2, MI_SkySphereBlue). Widgets identical
  (385/697/644/479). Cascade active identical; Niagara active only 1/75, 6/76, 13/151, 13/123 (CPU-looking
  NS_DrippingWaterMasked, NS_Marker, NS_BirdFlyingAcross1; dust/cloud/smoke/fire all off -> GPU-sim auto-complete
  hypothesis). tick_opt=3 meshes stop posing without LRT (fireplace 7 frozen, puzzle 2, midnightwalk 2, potboy 0).
- Diagnostics: `--viewloc` (ViewLocationsRenderedLastFrame = POV, 1353 writes) and `fx.Niagara.Scalability.Enabled=0`
  do NOT load PBO nor reactivate Niagara. ViewLocWriter/`find_world` live in scripts/pc/worldtime.py.
- CPU cores normal 1.52-2.12, nullrhi 0.43-0.80, nrr 0.36-0.61; RSS 1336-1474 / 1294-1537 / 939-1060 MB.
- `hybrid/`: contract/tmw_contract.h (size-checked), tmw_launch.c (built out/hybrid/tmw_launch.exe; untested yet),
  build.sh, README.md. `agents/reference/STATE_CONTRACT.md` v0.1 reviewed by Neon (resp4) -> doc + header committed.
- Prompt5 sent to Neon (matrix + diag results; questions: GPU-sim gate/hook, PBO stall, minimal Tick-hook sketch).
  Resp saved as gemini_resp5.txt when it arrives.
- Next: tmw_export.dll Stage 1 (in-process reflection walker in C, Tick hook, .tmwsnap writer), test tmw_launch
  on PC hidden desktop; solve PBO + GPU Niagara activation state.

### Stage 1 exporter bring-up (14:10-15:00)
- Exe analysis (capstone): `UGameEngine::Tick` root rva **0x2fbdc90** (found via its UE_LOG literals
  "UGameEngine::Tick.ViewportClosed" / "causeevent=" / "Negative delta time"). Live UGameEngine object
  (menu: name `GameEngine_2147482607`, flags 0x40, class `GameEngine`) vptr rva 0x6986138; **Tick is vtable slot
  95** (verified live with .oak/tmp/temp5/find_vtable.py). PE: imagebase 0x140000000, TimeDateStamp 0xb37cbc81.
- `hybrid/tmw_launch.c` fixed: PROCESS_BASIC_INFORMATION must be 48 bytes on x64; DLL injection must happen AFTER
  ResumeThread (+600 ms) - injecting into a process suspended at its first instruction fast-fails 0xc0000409.
  Verified: `--no-patch` normal run and patched (-nullrhi, nullrhi_render) run: exe byte check, patches
  (flag/guard 00..80), inject ok, game runs.
- `hybrid/tmw_export.c` Stage 1a verified on PC hidden desktop (normal + patched nullrhi_render): FNamePool
  block0 must be found by scanning process memory (it lives on the heap, not in the image; pattern
  <hdr>None<hdr>ByteProperty<hdr>IntProperty with 2-byte headers); blocks[0] pointer in module data;
  GUObjectArray pattern in module data (builds over time: retry until valid); obj_at must not gate on the stale
  initial num (GameEngine object is index ~33k, created after our init snapshot) - use max_elements + live num.
  Hook install log: "engine ... vtable ... slot 95 -> rva 2fbdc90 / hook installed / first tick ok"; pretick/posttick
  fire (TMW_SNAP_FRAME=150 logged). Tick rate uncapped at FrameRateLimit=0.
- Test script: .oak/tmp/temp5/test_launch.py [normal|patch] (ensures hidden desktop, runs tmw_launch, reads log,
  kills game).
- Next (Stage 1b): snapshot writer per tmw_contract.h: props/transform/section extraction ported from
  ue_runtime_scene.py + statediff extras; PreTick writeback: zero 0x7e69630 when patched (env flag from launcher),
  ViewLocationsRenderedLastFrame, UpdateLevelStreaming; PostTick: write `.tmwsnap` at TMW_SNAP_FRAME.

### Stage 1b snapshot writer (15:00-14:40... actually 14:20-14:45)
- `hybrid/tmw_snap.h` (included by tmw_export.c): reflection property layer in C (TClassCache per UClass: FProperty
  chain, FFieldClass name is the FName at FFieldClass+0x00 - NOT +0x18 like UObject; BoolProperty ByteOffset/
  ByteMask/FieldMask at +0x70..0x73; Offset_Internal +0x44; ElementSize +0x34; ArrayDim +0x30; ChildProperties
  UStruct+0x50; SuperStruct +0x40; PropertiesSize +0x58; StructProperty/ArrayProperty/ObjectProperty inner ptr at
  FField+0x70 / Array inner at +0x78).
- Gotchas fixed: never read unreflected memory past UStruct::PropertiesSize in-process (faults; bound ctw 0x240+88
  and the pose arrays 0x608/0x618 by PropertiesSize); FRotator memory order is (Pitch, Yaw, Roll) (rotator_matrix
  must match tools/level_scene.rot_matrix columns=axes; rotator_to_quat uses pitch/yaw/roll); FName temp buffers
  rotate, copy class names immediately; WidgetComponent/VRStereoWidgetComponent are SceneComponents -> ENT_WIDGET3D
  (SEC_WIDGETS = UserWidget objects only); camera POV is nested: CameraCachePrivate.POV.{Location,Rotation,FOV,
  DesiredFOV,AspectRatio}.
- Trigger: TMW_SNAP_DELAY_S (seconds after hook install) or TMW_SNAP_FRAME; path TMW_SNAP_PATH; log TMW_EXPORT_LOG.
- Validated vs Python dumps: menu (630 comps, views POV equals python [30.779,-3395.076,-1048028.047], fov
  tangents 0.767/0.432, 29 lights, 140 MIDs, 180 widgets... wait menu widgets 180 = UserWidget+? [front-ends]) and
  potboy_valley normal checkpoint via tmw_launch --no-patch + direct boot (.oak/tmp/temp5/test_cp_snap.py):
  **4164 components = Python s06_cp_potboy_valley_normal_r1 4164, zero key-count mismatches**, 50 skinned
  (49 skeleton records), 118 Niagara, 28 Cascade, 208 lights, 219 decals, 405 MIDs, 227 UserWidgets, 158 widget3d,
  29 ISM, 6 captures, 9 LevelStreaming (Dynamic_0/_6/_7 unloaded + 6 loaded names), 41 env records, 1.07 MB.
  Transform diff vs the Python dump: only BP_EasyFog/BP_LampFog runtime-placed fog cards and a few animated actors
  (snapshot taken ~6 s earlier); rest identical.
- New tool: `scripts/pc/tmwsnap_dump.py <file>` (parser/summary of .tmwsnap).
- Still open for exporter Stage 2: per-frame delta snapshots + persistent entity ids, feedback packet (input, views,
  vis ids, haptics), LastRenderTime writeback from drawn-list, viewloc fill, UpdateLevelStreaming call in
  nullrhi_render (zero bIsGameRenderingEnabled via env from launcher), shared-memory slot + frame signalling, gc-safe
  object iteration on the game thread, skeleton pose-change filtering, ISM instance diffs, native HUD widget text,
  PBO level + GPU Niagara active state (see B1_RESULTS / prompt5 to Neon).

### Neon reply to prompt5 (gemini_resp5.txt, 13.5K chars)
- GPU Niagara: UE 5.3 FNiagaraEmitterInstance::Init sets ExecutionState=Disabled when
  FNiagaraUtilities::AllowGPUParticles() false -> FNiagaraSystemInstance Complete -> OnSystemComplete ->
  DeactivateImmediate. Recommendation Option A: keep fx.NiagaraAllowGPUParticles=1/ComputeShaders=1 (+ maxgroups
  65535 patch) and stub the GPU tick submission early (FNiagaraSystemInstance::InitGPUTick /
  GenerateAndSubmitGPUTick / FNiagaraGpuComputeDispatch::AddTick; find callers of 0x4528d50 / 0x453a040 with
  scripts/exe_callers.py) so GameThread Update/Age/LoopDuration still run but nothing is dispatched. Option B
  (fallback): vtable-hook UNiagaraComponent::Activate/Deactivate/ResetSystem.
- PBO / LevelStreamingDynamic_2: 4-check isolation: read its internal CurrentState/TargetState/
  bHasLoadRequestPending via probe; search GUObjectArray for the UPackage/ULevel (loaded but not attached?);
  check the owner of the 5 MIDs; control run plain -nullrhi + bIsGameRenderingEnabled=0; try r.PSOPrecaching=0 in
  nullrhi_render (CanEverRender true + NullRHI assets: SkyLight cubemap capture / PSO precache / render resources).
  If culprit is bIsGameRenderingEnabled=0, leave it 1 and call UWorld::UpdateLevelStreaming() directly from the
  Tick hook.
- Exporter: agreed with our approach (vtable swap, shadow vtable incl. [-1] RTTI slot, inject after ResumeThread -
  done). Hot path: never scan GUObjectArray per frame; walk World->Levels -> Level->Actors -> Actor->OwnedComponents
  (TSet sparse array), discover MIDs from visited components, epoch sweep for despawns, generation bits in entity
  ids, PostTick right after g_orig_tick (= same frame as rendered image, key by GFrameCounter).
- NEXT: (1) 4-check isolation for Dynamic_2 (probe: read LS internals CurrentState offset unknown -> could locate via
  ULevelStreaming layout or test r.PSOPrecaching=0 & -nullrhi+zero-byte control runs first, cheap); (2) locate
  Niagara GPU tick submission fn via exe_callers.py on 0x4528d50/0x453a040 and test early-return patch under
  nullrhi_render with Niagara cvars = 1; (3) exporter Stage 2: World->Levels walk, persistent entities, deltas,
  feedback + LastRenderTime + viewloc + UpdateLevelStreaming, shared slot, frame signalling; (4) Godot GDExtension
  reading .tmwsnap; Stage 1 parity (SSIM/FLIP vs normal render).

### Stage 2 bring-up: nullrhi_render fixes (PBO solved, bool bug, crash capture)
- **Persistent_Background_Objects SOLVED**: in nrr the streaming level `LevelStreamingDynamic_2` sits at
  CurrentState=Unloaded(1), TargetState=LoadedNotVisible(2) forever (state bytes at LS+233/+234); the engine stops
  calling UWorld::UpdateLevelStreaming late (FViewport::Draw no longer runs / consideration never processed), while
  plain -nullrhi + zeroed viewport byte still loads it (control run pbo_probe.py plain-zero: PBO loaded, so
  bIsGameRenderingEnabled=0 alone is NOT the cause). r.PSOPrecaching=0 does not help. Fix: the exporter DLL in
  patched mode (env TMW_EXPORT_PATCHED=1 set by tmw_launch when it patches) calls
  UWorld::UpdateLevelStreaming (rva 0x36a3170) on the persistent world (found via any PlayerCameraManager ->
  ULevel -> UWorld) in PreTick, and keeps FViewport::bIsGameRenderingEnabled (0x7e69630) = 0.
  Verified on potboy_valley nrr: PBO loaded (level "Persistent_Background_Objects", 10 fog comps + sky light),
  snapshot 4163 comps vs 4164 normal (only diff: one runtime AudioComponent on BP_Crawler); MID diff vs normal
  shrinks to 4: DefaultTextMaterialOpaque 1, MI_Eyelids 1, PP_VignetteBlur5_Spiral_Inst 2 (UI/blink/post MIDs).
- **BoolProperty bug fixed** in tmw_snap.h: FBoolProperty layout is FieldSize@0x70, ByteOffset@0x71, ByteMask@0x72,
  FieldMask@0x73; value = (byte[o+off+ByteOffset] & ByteMask) != 0. (Before, all bool props were wrong: FX active
  flags all 0 etc.) After fix: normal potboy snapshot fx active = 107/146 == Python dump 107/146 ✓.
- **Robustness**: readable-range guard layer (rd_ok/valid_addr/rd_mem over a cached VirtualQuery range table) in
  tmw_export.c + guards in cls_cache/fname/ue_name/obj accessors/arrays/MIDs/ISM; in-process walking with the
  game running hit a stale class pointer (mid-walk AV in cls_cache) before this. VEH + unhandled filter now log
  crash code/rva/module/stage/snap_i/stack.
- **GPU Niagara**: nrr with Niagara cvars left at default (patch-gpu: fx.NiagaraAllowGPUParticles=1) on
  potboy_valley: FX active 108/146 (normal 107/146) -> GPU systems stay active when allowed! But the_fireplace
  patch-gpu crashes at rva 0x21fc481 (scene renderer code, "Scene"/"Nanite::VisBuffer"/DBuffer strings, called on
  a non-game thread) after ~20 s; the_fireplace with cvars=0 + UpdateLevelStreaming works (4765 comps, 160 skinned).
  So GPU Niagara needs the GPU-tick submission stub (Neon Option A). Not yet located: 0x4528d50 / 0x453a040 are
  render-side (NiagaraGpuComputeDispatch.cpp); the GT-side GenerateAndSubmitGPUTick has no strings. Plan: sample
  the game thread stack in-process (SuspendThread + GetThreadContext walk in a helper thread) during patch-gpu
  gameplay to find the submission function, install early-return stub in patched mode, verify active/age + no crash.
- Files: hybrid/tmw_export.c (patched_pretick, find_game_world, crash_filter, veh_handler, rd_ok layer),
  hybrid/tmw_snap.h, hybrid/tmw_launch.c (TMW_EXPORT_PATCHED env). Scratch: .oak/tmp/temp5/pbo_probe.py,
  test_cp_snap.py modes normal|patch|patch-gpu.
- Note: FX age_s is 0 in snapshots (UNiagaraComponent has no reflected "Age" prop found by name).

### Stage 2: GPU Niagara experiments (nullrhi_render + fx.NiagaraAllowGPUParticles=1)
- Without stubs: the game thread is fine and FX stay active (potboy 108/146 vs normal 107/146) but the_fireplace
  crashes ~20 s in at rva **0x21fc481** (scene-renderer code, function 0x21fc420, thread != game thread; VEH says
  tid != game tid). The render-side Niagara GPU paths are 0x4528d50 (FNiagaraGpuComputeDispatch dispatch, 3891 B,
  caller 0x452d130 "ExecuteTicksPre/Post") and 0x453a040 ("UpdateDrawIndirectBuffers - PreOpaque/PostOpaque").
- `stub_niagara_gpu()` in tmw_export.c (patched mode, env TMW_NIAGARA_STUB=a|b|ab, default OFF): writes 0xC3 at
  0x4528d50 and/or 0x453a040.
  * ab (both): the_fireplace + potboy run without crash; fireplace FX active 55/90 (cvars=0: 11/90; Python normal
    47/82), potboy 108/146 (normal 107/146). BUT RSS grows ~8 MB/s in potboy (1160->1632 MB / 60 s) and ~5.6 MB/s
    in fireplace; control with Niagara cvars=0 is flat (988->998 MB / 60 s). => GPU tick release stalls when the
    render-side consumers are stubbed (per-tick data freed only when processed).
  * a only (0x4528d50): fireplace flat RSS (1065->1072 / 40 s) & no crash; potboy still crashes at 0x21fc481
    (0x453a040's scene path). b only (0x453a040): no crash in fireplace but leaks.
  * => root fix = stub the GameThread-side GPU tick submission (so no ticks are queued / no release needed), not
    the render side. Not located statically yet (no strings); a game-thread stack sampler is in tmw_export.c
    (env TMW_STACK_SAMPLE=1, raw WriteFile output "SS2 rip=.. n=.. chain=8x" every 6 s; note the sampler must not
    call malloc/logf_ while the game thread may be suspended in the heap). Sampled GT Niagara-range functions:
    0x45323b0 (3827 B, FNiagaraSystemInstance tick-ish), 0x453a8b0, 0x453ca20, 0x453c8c0, 0x45182a0 (10703 B,
    Engine.* params), 0x452f600, 0x4576a50, 0x4510680 — candidate submission sites to probe with the stub test.
  * Unresolved also: FX age_s = 0 (no reflected "Age" property found on NiagaraComponent by name).

### Stage 2: GPU Niagara, leak-free stub found (a = 0x4528d50 only), intermittent render crash remains
- Default in patched mode is now stub **a**: `0xC3` at 0x4528d50 (per-tick GPU dispatch setup) only; 0x453a040 stays
  real. Env TMW_NIAGARA_STUB overrides (a|b|ab|0).
- Measurements with stub a:
  * potboy_valley: FX active 108/146 (normal snapshot 107/146); RSS flat 942->954->917 MB over 90 s; no crash in a
    115 s run. One earlier run crashed at 0x21fc481 at ~22 s (intermittent).
  * the_fireplace: FX active 55/90 (bool-fixed cvars=0 run 11/90, Python normal count 47/82 on a different scale);
    RSS flat 1065->1072 MB over 40 s; snapshot at tick 4200 ok (4765 comps) once, crashed at 0x21fc481 before
    tick 4200 in another run.
  * Leak ~8 MB/s happens whenever 0x453a040 (UpdateDrawIndirectBuffers) is stubbed (b or ab) -> its bookkeeping is
    what releases the queued GPU tick data; keep it real.
- **Intermittent crash 0x21fc481** (rva in function 0x21fc420; seen without stubs (fireplace), with stub a
  (potboy 22 s, fireplace <tick 4200), not yet seen with stub ab): crash stack walk gives 0x245dc34 (fn 0x245dc10)
  <- 0x1f1a58e (fn 0x1f1a580) <- 0x205a135 (fn 0x2058fd0, SSS strings "r.SSS.SubSurfaceColorAsTansmittanceAtDistance")
  <- ... 0x1a78fe0 ("CustomDepth"/"Nanite CustomDepth") <- 0x1ad7120 (23 KB renderer fn "Scene"/"View%u"/"DBufferA")
  = the deferred scene renderer is running on a non-game thread in nullrhi_render (likely scene-capture components:
  6-10 SEC_SCENE_CAPTURES in these checkpoints). Next: find what triggers FDeferredShadingSceneRenderer::Render
  there and whether stubbing/neutralising that path is safe (gameplay does not read capture results per D1).
- Parity-testing note: fireplace snapshots at equal tick/wall time differ hugely between modes because normal mode
  had not finished streaming at 85 s delay (3884 comps; 01_The_Crater 3266, no Navmesh_Collision/PBO) while
  patch-gpu had everything (4765). Compare only when both modes are fully loaded (or at equal world state), not by
  tick number.

### Advisor resp6: 0x21fc481 crash is the Niagara tick flush, fixed with engine cvars (no code stub)
- Real backtrace via RtlVirtualUnwind in the VEH: render thread (FRunnableThreadWin::GuardedRun <- 0x243f350 <-
  0xb54eb0) -> 0x452cf20 (TEnqueueUniqueRenderCommand DoTask wrapper, FNiagaraGpuComputeDispatch::Tick's lambda)
  -> 0x453a040 (FNiagaraGpuComputeDispatch::ProcessPendingTicksFlush) -> 0x2045390 -> 0x2058fd0 (view uniform
  buffer setup) -> 0x21fc420 -> AV. So nothing renders the main viewport/captures: with no scene renderer draining
  queued GPU ticks, the Niagara batcher hits a "dummy view" flush (cvar fx.Niagara.Batcher.TickFlush.Mode=1
  default) that runs the flush with a half-initialised view/scene state -> intermittent AV.
- Fix (Neon): set fx.Niagara.Batcher.TickFlush.Mode=2 (kill pending ticks), MaxQueuedFrames=1, MaxPendingTicks=1.
  Verified via Engine.ini on potboy_valley + the_fireplace (110 s each): no crash, RSS flat (941->949 / 1070->1074),
  FX active 108/146 and 55/90 (same as normal-mode snapshot). No code stub needed (0x4528d50 real again -> the
  tick lifecycle stays intact, no leak).
- Production path (no Engine.ini edit): exporter writes the 3 cvar values in-process. The engine registers them
  through lazy static-init thunks (0xac5490 MaxPendingTicks, 0xac5590 MaxQueuedFrames, 0xac5690 Mode) that store
  the IConsoleVariable* into .data globals 0x82f1ad0 / 0x82f1ac0 / 0x82f1ae0; value int32 at object +0x50
  (defaults read: 10 / 3 / 1). set_tickflush_cvars() in tmw_export.c writes 1 / 1 / 2 once the globals are valid.
  Verified potboy: "tickflush cvar[0] global=82f1ad0: 10 -> 1, [1] 3 -> 1, [2] 1 -> 2", no crash, RSS 946->951
  over ~110 s, FX active 108/146.
- Not needed after all: scene-capture flag disabling (removed from the exporter) - no view was being rendered.
- Also: world clock now available in both modes (UWorld::TimeSeconds at UWorld+0x6a8, layout signature: Time==Unpaused,
  RealTime==AudioTime may run ahead); FX age_s/reset_epoch tracked from it via observed activation transitions
  (first snapshot after activation reads 0; ages advance on later snapshots).

### Stage 2 begin: persistent entity ids, delta snapshots (tmw_snap.h), multi-frame test hook
- Fixed the in-process cvar write: for these cvars (FAutoConsoleVariableRef) the value the engine reads is the bound
  variable at `*(uint64_t*)(cvar_obj + 0x48)` (the +0x50 field alone did nothing -> 6/8 runs still crashed at
  0x21fc481). set_tickflush_cvars() now writes both. Single potboy run OK (no crash, RSS 942->950, 110 s).
- tmw_snap.h Stage 2 changes:
  * persistent asset table (key + path + emitted_frame; SEC_ASSET_DECL built per frame: keyframe = all, delta = not
    yet declared), persistent MID table (emitted_frame; new MIDs emitted after the walk; the walk's MID branch now
    only interns), persistent entity registry: hash map obj -> EntEnt {id=(gen<<20)|slot, seen_frame, spawned_frame,
    per-section content hashes h_spawn/h_xform/h_skel/h_light/h_env/h_decal/h_fx/h_ism/h_cpd/h_cap}; slot reuse bumps
    generation; ent_sweep() emits SEC_ENTITY_DESPAWN for entities not seen this frame and frees the slot; world
    pointer change -> ent_world_reset() + TMW_FLAG_WORLD_RESET + keyframe.
  * every emission site is delta-gated by an FNV-1a hash of the record (transforms: dyn_flags bit3 newly_spawned,
    bit4 moved_since_last_frame; FX: age quantised to 1/20 s for the gate; whole-section hash gate for SEC_WIDGETS
    and SEC_LEVELS). Header: flags (KEYFRAME/WORLD_RESET), frame_id = exporter frame counter, world_time_s/delta_time_s.
  * tmw_export.c: TMW_SNAP_FRAMES=<t1,t2,...> (multiple snapshots in one run; seq>1 writes <name>_<seq>.tmwsnap),
    TMW_SNAP_ALWAYS_KEYFRAME=1. test_cp_snap.py: SNAP_EXPECT=<n>.
- Verified potboy patch-gpu with TMW_SNAP_FRAMES=900,901,1200: frame 1 KEYFRAME 1,011,016 B (comps=4163 xform=4163
  skel=49 mids=401 assets=4678 == Stage 1b keyframe); frame 2 delta 6,832 B (keys 1, 5, 6, 8, 12: 52 transforms,
  1 skeleton, 3 MPCs, 107 FX ages); frame 3 delta 6,640 B (49 transforms). All delta transform ids exist in the
  keyframe spawn set. No crash.
- Still open in Stage 2: World->Levels->Actors->OwnedComponents hot path (still GUObjectArray per frame),
  SEC_MAT_SLOTS, parent/leader entity ids pass, shared-memory slot + frame signalling, feedback packet +
  LastRenderTime writeback + ViewLocationsRenderedLastFrame fill + input.
- Verification of the TickFlush fix after the bound-variable write: 4/4 runs clean (potboy_valley + the_fireplace
  x2, SNAP_DELAY=25, HOLD_S=45: crash=0, snapshot ok, RSS 949-985 MB potboy / 1069-1117 MB fireplace). Together
  with the earlier single run and the Engine.ini-cvar runs (2 scenes), the 0x21fc481 crash is gone.

### Stage 2 finished: feedback + LastRenderTime, shared-memory slot, World->Levels hot path, perf
- Feedback channel: TMW_FEEDBACK_FILE (file) or TMW_FEEDBACK_SHM (shm: u32 seq, u32 size, TmwFeedbackPacket+ids).
  PreTick (patched): feedback_poll -> feedback_wait_ack (lockstep, bounded 40 ms when ack_frame_id != 0) ->
  feedback_apply. vis ids write LastSubmitTime/LastRenderTime/LastRenderTimeOnScreen = World->TimeSeconds into the
  component at BoundsScale offset +4/+8/+12 (prop found, offset 0x35c on StaticMeshComponent); shadow ids +4/+8 only;
  entities spawned in the last 2 frames get all three (bootstrap); REQ_KEYFRAME -> next snapshot keyframe.
  Verified with .oak/tmp/temp6/fake_godot.py (waits for the keyframe, writes fb with the transform ids as vis ids):
  "feedback: vis=4163 hit=2972 miss=0 shadow=20 shit=13", delta skel counts 1 -> 4 with feedback.
- Shared-memory slot: TMW_SHM_NAME (default Local\TMWState), 64-byte header [magic "TMWS", ver, state (1 writing,
  2 ready), frame_id, seq, blob_bytes, total_bytes] + blob = .tmwsnap bytes; published from snap_write(). Verified
  with .oak/tmp/temp6/read_shm.py during a run: frame=4 seq=4 blob=6720 total=6784, blob header valid.
- Continuous mode: TMW_SNAP_EVERY=<ticks> (shm-only when no TMW_SNAP_PATH), TMW_KEYFRAME_EVERY=<n>.
  Verified TMW_SNAP_EVERY=45: keyframe at tick 45, deltas at 90/135/180 (7 KB, 18 KB, 6.7 KB), shm frame ids follow.
- viewloc: UWorld+0x110 ViewLocationsRenderedLastFrame is empty (data=0 num=0 max=0) under nullrhi_render -> cannot
  fill (no engine allocator); left alone, logged once.
- Hot path: walk_build(): UWorld::Levels (reflected TArray) -> ULevel::Actors (offset 0x98 by signature; entries
  outer==level) -> actor components from reflected InstanceComponents/BlueprintCreatedComponents (0x10C/0x116) + a
  SceneComponent cache (GUObjectArray scan: first frame, every 120 frames, on actor-set change, on keyframes), +
  slow list (UserWidget/LevelStreaming/MPC/MID). Components validated (SceneComponent, flags, valid outer); fallback
  to GUObjectArray walk if Levels/Actors unavailable. TMW_WALK_DIFF=1 -> 0 omitted SceneComponents on potboy.
- Perf work: obj_name/class_chain_has -> class-name cache (cls_name_c); is_a hot checks -> cls_info bitmask cache;
  find_prop -> (cls,name) hash cache; asset_id -> string hash map; mat_ref -> obj pointer cache; skeleton gate hashes
  the raw 96-byte FTransform3d array (conversion only when emitting) + spot-check quats. Delta frame time on potboy:
  880 ms -> 115 ms (walk 3 ms, loop 98-104 ms); keyframe 2.2 s -> 0.29 s. Stage timings logged each snapshot.
- Counts match the Stage 1b baselines exactly: potboy patch keyframe comps=4163 skel=49 niagara=118 cascade=28
  lights=208 decals=219 widgets=227 mids=401 levels=9 env=41 ism=29 caps=6 assets=4678; the_fireplace patch-gpu
  comps=4765 (== Python statediff), RSS flat 1068->1072, no crash; potboy normal comps=4164 mids=405 (UI MIDs).
- Not done on PC (device side): input/poses -> tmwxr action states and haptics (feedback parse stores axes/buttons).

### Stage 3 started (Godot GDExtension, repo C:\Users\sussy\Documents\mod dev\the_midnight_walk)
- native/src/ue_runtime/tmw_state_bridge.{h,cpp} + tmw_contract.h copy (godot repo commit 6a6774e): class TMWStateBridge
  (RefCounted): open_slot("Local\TMWState")/poll() (seqlock on state, frame_id dedupe, zero-copy data_address()),
  load_file()/.tmwsnap replay, section directory, build_feedback/write_feedback_file/write_feedback_slot
  ("Local\TMWFeedback": u32 seq, u32 size, packet @+8). Registered in register_types.cpp (only that line committed in
  index; the file has other sessions' WIP in the working tree). Build: bash .oak/tmp/shared/build_win.sh (WinLibs GCC
  16.2 via the shared dll_queue, ~25 s incremental). Godot exe: ../godot_472_tmw/bin/godot.windows.editor.x86_64.exe
  (console exe fails 193); run scripts from project/: --headless --xr-mode off --path . -s <abs script> -- args.
- project/rendering/tmw_state_model.gd + tmw_state_scene.gd (commit 2 after 6a6774e): GDScript decode + scene driver
  (spawn mesh nodes from res://assets/meshes/<leaf>.glb / debug boxes, transforms, despawn, Camera3D from SEC_VIEWS,
  bind hooks, feedback vis ids). Headless replay test: keyframe 4239 nodes (151 meshes), delta 3 -> 4214 nodes.
- Scratch tests: .oak/tmp/shared/test_state_bridge.gd, test_state_model.gd, test_state_scene.gd; logs temp9/gd*.log.
- NOT yet done: binding to the port's existing scene nodes (node_by_path/register_binding ready but unused), materials/
  lights/skeletons/FX/materials sections not applied, parity run vs normal renderer (SSIM/FLIP) not started.

### Stage 3 PC parity green (truth-bench masked SSIM) — Godot repo commits 036e413..2276ac5
- Parity bar = tools/bench_truth.py (UE truth frames truth/pc_truth_<slug>_f0.png + measured dynamic mask f0..f3, ceiling
  ~0.97-0.99; the old bench_parity.py 0.60-0.75 seeds are obsolete). Normal run baseline potboy_valley: 0.9681 with
  overlay / 0.9686 without overlay (`--driver d3d12 --no-msaa --ue-screen-percentage=75`, 111 s / 33 s, 0 errs).
- tools/state_parity.py: renders the state-driven scene (standalone or `--port` = port scene + boot hook args matching
  the bench) and scores with bench_truth's dynamic mask (`--truth`), same Godot binary (bench_parity.find_godot_bin).
- Port-scene state driver: boot_controller hook `--state-file=`/`--state-slot=` (partial-index commits only: the file
  has other sessions' WIP), binds TMWWorldBridge.list_visual_bindings + the slice scene tree (`<actor>__<comp>` nodes
  incl. split/chunk variants, rescanned every 60 frames), picks the candidate node whose placement matches the snapshot
  transform (<= 5 cm; actor names repeat across sublevels, skinned/attached comps are in bone space -> port node left
  alone), drives the port's own camera with the SEC_VIEWS eye (vertical fov from up/down tangents), applies visibility
  from dyn_flags, --state-feedback writes vis ids to Local\TMWFeedback (or file), --state-log prints applied frames.
- Results (masked SSIM, ceiling, normal-bench in brackets):
  potboy_valley file 0.9701 (0.9895) [0.9681 / 0.9686]; live slot 0.9777 raw 0.9728 PSNR 38.35 MAE 1.58, UE log
  "feedback: vis=1326 hit=1326 miss=0", 46 slot frames published; the_fireplace 0.9677 (0.9898) [0.9716/0.9704];
  midnightwalk 0.9603 raw 0.9443 (0.9682) [0.9646]; puzzle_area: port cannot snap without the overlay even with no
  state hook (normal --no-overlay also fails) -> open.
- Standalone TMWStateScene (own meshes, default glb materials, no env) = 0.40 -> the parity path is the port scene
  driven by the snapshot stream; the standalone scene remains for replay/debug of decoded state.
- UE command for snapshots at checkpoints: SNAP_EXPECT=1 TMW_SNAP_FRAMES=950 SNAP_DELAY=999 python .oak/tmp/temp5/
  test_cp_snap.py <slug> patch-gpu (potboy_valley, the_fireplace, puzzle_area, midnightwalk).

### B2 Quest started: exporter loads on device, patched-mode crash at first ticks (needs isolation)
- scripts/quest_hybrid.sh <tag> tick:N|every:N|snap:N [wait_s] [KEY=VAL...]: pushes out/hybrid/{tmw_launch.exe,
  tmw_export.dll} to /sdcard/Download/amphora-test/tmw, starts via q.sh with wine.sync=wineserver + wine.env=
  (plain NAME=value per line, NOT prefixed with wine.env=), polls export.log on /sdcard, pulls captures/quest/<tag>/.
- hybrid/build.sh: tmw_export.dll + tmw_launch.exe now -static (libwinpthread-1.dll was missing under Wine on Quest).
- Quest run q2: hook installed at tick 0, world L_StartupLoading found, UpdateLevelStreaming every tick, "first tick
  ok tid=336", then CRASH c0000005 rva=c80390 (Shipping.exe; second fault tid=500 rva=cd78c4); no snapshot. PC runs
  of the same DLL are fine (re-verify after the -static change). Next: isolate (--no-inject = patches only, --no-patch,
  device save/config: bench scripts overwrote Engine.ini/GameUserSettings.ini on the prefix; headless_quest.sh cfg).
- Quest Godot app com.local.themidnightwalk (com.godot.game.GodotAppLauncher); hotfix pck via
  tools/build_quest_hotfix_pck.gd --cutoff= -> /sdcard/Android/data/com.local.themidnightwalk/files/builds/
  (0000_tmw_hotfix2.pck wins); extra args in files/tmw_extra_args.txt; APK export: bash .oak/tmp/temp7/export_apk.sh
  (project/builds/TheMidnightWalk_Quest3_FastDev.apk) after `bash .oak/tmp/shared/build_android.sh` (.so arm64).
- tmw_world_bridge list_visual_bindings + state bridge POSIX io committed (godot repo 112cfa0).

### B2 Quest: exporter snapshots on device; GDExtension reads the .tmwsnap in the Quest Godot app
- Crash isolation: launcher patches only (--no-inject) -> game stays up 100 s (no crash). With injection the first fault
  was UpdateLevelStreaming (rva 0x36a3231) on the cached world L_StartupLoading: on the slow FEX/Wine startup the hook
  latches onto the loading map, which the map transition destroys. Fix in tmw_export.c: world_usable() (reject
  flags&0x30, dead outer, names containing "Loading"), re-resolve each tick; PC re-verified (world TMW_TheSpark_Persistent,
  comps 4163, tick 950).
- Quest q4 (tick:3000): world MainMenu found, TimeSeconds ok, snapshot 151416 B KEYFRAME comps=631 skel=3 niagara=2
  lights=29 decals=20 widgets=1, "snapshot written at tick 3000". Ticks are fast on device (3000 ticks in ~25 s with
  -nullrhi).
- Android GDExtension rebuilt with TMWStateBridge (build_android.sh, TMW_MEMBAR portable barrier) -> FastDev APK
  exported (export_fastdev_apk.py directly; the repo export_apk.sh E2E gate fails on the other session's WIP tree:
  set_player_hidden_in_wardrobe missing in TMWOpenXRDriver) -> adb install -r -g OK.
- Quest Godot app (com.local.themidnightwalk) with tmw_extra_args.txt: --bundle=main_menu_ref.json --sublevel=MainMenu ...
  --state-file=/sdcard/Android/data/com.local.themidnightwalk/files/snap.tmwsnap --state-log -> logcat:
  "TMW_STATE: hooked file=... tree_bound=371 origin_ue=(-17600,25500,-3770)", "TMW_STATE frame=1 nodes=0 ... tree_bound
  =335". /sdcard/Download is not readable by the Godot app (rc=-1); use the app's own files dir. nodes=0 in the menu:
  the 335 bound menu nodes did not match the snapshot transforms (<=5 cm gate) - menu actor names/origin differ; need
  the in-game spot (potboy_valley) to validate the driving on device.
- Note: export kills the adb server -> restart `adb -a nodaemon server start` + connect.

### B2 Quest: gameplay snapshot + Godot app drives the port scene on device
- Quest save: prefix b83c5d644992 had no SaveGames; pushed a PC Slot01.sav.bak patched to PlayerStart "Potboy Valley"
  (run-as app.amphora cp into Saved/SaveGames/Slot01.sav) = D:\Games... user dir; Engine.ini of the prefix got
  [/Script/EngineSettings.GameMapsSettings] GameDefaultMap=/Game/Levels/TMW_TheSpark_Persistent.TMW_TheSpark_Persistent
  appended (same as test_cp_snap on PC) -> game boots straight into gameplay.
- q8 (tick:4000): world TMW_TheSpark_Persistent, snapshot 1011016 B = same as PC potboy keyframe: comps=4163 skel=49
  niagara=118 cascade=28 lights=208 decals=219 widgets=227.
- Godot app (FastDev APK, rebuilt android ext with TMWStateBridge): tmw_extra_args.txt "--spot=0 --hide-companions
  --no-msaa --state-file=<app files>/snap.tmwsnap --state-log" -> logcat "TMW_STATE: hooked ... tree_bound=1700
  origin_ue=(-17600,25500,-3770)", "TMW_STATE frame=1 nodes=1326 ... tree_bound=1209" = same as PC port mode.
- Quest IPC findings: the FastDev Godot app declares NO storage permissions -> cannot read /sdcard/Download (rc=-1);
  appops MANAGE_EXTERNAL_STORAGE allow is not enough without the manifest permission. Wine (app.amphora) cannot write
  into the Godot app's Android/data files dir (snapshot ok=0). Shared-writable-by-both on /sdcard: none found yet
  => planned transport: TCP loopback 127.0.0.1 (exporter server streaming the same header+blob as the shm slot; Godot
  StreamPeerTCP + TMWStateModel.apply_blob; feedback packets back on the same socket). Alternative: add
  MANAGE_EXTERNAL_STORAGE to the export preset & re-export APK.
- scripts/quest_hybrid.sh: MENU_ENTER=1 (adb keyevent 66 - did NOT continue from the main menu, not needed with the
  save+Engine.ini), SNAP_WINPATH override, running.txt sampler. Do not start a new quest_hybrid.sh while another is
  still waiting (its q.sh end/cleanup kills the new session).

### B2 Quest: TCP loopback transport (Wine exporter server <-> Godot Android client), PC-verified
- Advisor review (Gemini): keep the port scene+renderer; snapshot owns dynamic state (levels, transforms/visibility,
  skeleton poses+ morphs, spawns/despawns, MID/MPC params, dynamic lights, decals, SEC_ENV_STATE, FX state, ISM deltas,
  widgets, tracking_origin/camera fades); do NOT chase 0.97->0.99 static SSIM on PC before Quest B2 (72 Hz, OpenXR
  pacing, 21->12 ms GPU budget are the risks); IPC = loopback TCP with TCP_NODELAY (files on /sdcard = FUSE jitter;
  Binder+memfd only if needed, or an Amphora Service w/ BIND_IMPORTANT for Android 14 background throttling); don't
  use 5 cm matching for moving/spawned actors (stable object paths for static bindings, pooled asset instantiation for
  spawns); move parity to unmasked animated frames.
- tmw_snap.h/tmw_export.c: TMW_TCP_PORT=<port> -> listen 127.0.0.1:port; per snapshot send [64B slot header][blob];
  feedback frames [u32 size][TmwFeedbackPacket] read on the same socket (TCP_NODELAY; -lws2_32 in hybrid/build.sh).
  Continuous TMW_SNAP_EVERY snapshots now gated on g_world (not L_StartupLoading). PC test (potboy_valley, port scene,
  state_parity.py --tcp-port=47100 --truth): SSIM 0.9784 raw 0.9743 PSNR 38.94 MAE 1.55, nodes=1328, "tcp: client
  connected", UE log "feedback: vis=1326 hit=1326 miss=0" over TCP (47 frames).
- Godot side: tmw_state_scene.gd start_tcp(port)/_tcp_poll/_send_feedback over TCP; boot hook --state-tcp=<port>
  (godot repo 1d2afd8). FastDev APK re-exported with it. quest_hybrid.sh LINGER_S keeps the UE streaming N s.

### B2 Quest: TCP tried on device - INTERNET permission added; coexistence CPU starvation seen
- Godot FastDev APK had NO INTERNET permission -> StreamPeerTCP.connect_to_host failed ("_sock == -1" in _inet_open).
  Added to export_presets.cfg [preset.1.options]: permissions/internet=true + permissions/custom_permissions=
  PackedStringArray("android.permission.INTERNET"); re-exported + installed; dumpsys shows INTERNET granted=true.
- Godot app with --state-tcp=47100 hooks ("TMW_STATE: hooked file= slot= tcp=47100 tree_bound=1700") but no frames
  arrived: the UE side under FEX barely ticked while the Godot app was rendering (q11: 45 ticks in ~55 s and the
  script killed the game at the first snapshot because el>=LINGER_S; q12: world found, then NO further ticks for
  170 s). Alone the UE reaches tick 4000 in ~90 s (~44 ticks/s). Godot app at the spot logs proc_ms 35-84 ms,
  fps 1-2 -> the two together overload the Quest 3 CPU/GPU. NEXT: lighten the Quest Godot profile (resolution scale,
  no msaa, foveation, fewer lights) or test the app in a lighter/flat mode, and measure UE ticks/s alone vs with Godot
  running; then TCP frames + feedback on device.
- TMW_SNAP_MS=<ms> added (wall-clock snapshot cadence; Quest nullrhi ticks are not 72 Hz). quest_hybrid.sh LINGER_S,
  tick:0 = no single-shot. q8/q10/q11 device snapshots: 1011016 B / 1024664 B / 1011016 B early-stream comps 4163-4239.

### B2 Quest: full state loop working on device (UE exporter -> TCP loopback -> Godot Android state driver -> feedback)
- Root cause of the "stalls": the Godot app's scene build/load on Quest takes ~55-90 s of heavy CPU; if the UE run
  starts/ends inside that window the UE barely ticks (and the script killed it before the app hooked). Also the Godot
  app at the potboy spot default res ran at fps 1-2 / proc_ms 35-84 ms -> with --ue-screen-percentage=25 it runs at
  fps 70-72 / proc_ms ~15 ms. Correct order: launch the Godot app first, wait for logcat "TMW_STATE: hooked", then
  start the UE hybrid run (TCP listener); the app retries connect every 1 s (godot repo b4c7c9c).
- q16/q17 (LINGER_S=70, tick:0, TMW_TCP_PORT=47100, TMW_SNAP_MS=100): UE "tcp: client connected", "feedback: vis=1335
  hit=1335 miss=0"; Godot logcat "TMW_STATE frame=24..26 nodes=1337 ... moved=1669..1699 feedback=24..26 tree_bound=
  1209" -> live state-driven port scene + feedback loop working on the Quest 3. (export.log pulled via adb can lag /
  show fewer snapshots than were actually sent - trust "tcp: client connected" + Godot frame lines.)
- Still to do for B2: OpenXR/tmwxr frame loop (Godot sends tracking-space eye/hand poses + buttons in feedback; UE
  exports tracking_origin_world; live 6DoF poses), 72 fps budget at full quality profile (proc_ms 15 at 25% res;
  target <=12 ms), disable XR_FB_space_warp, then the dynamic-state driver features (skeleton poses + morphs,
  spawns/despawns via primary_asset_id, MID/MPC params, dynamic lights, SEC_LEVELS, SEC_ENV_STATE, FX state, ISM,
  widgets, tracking origin/fades) and unmasked animated parity on PC with .tmwsnap tapes.

### B2/VR: PC feasibility for the VR bridge + feedback XR payload
- xr_snap_test.py (scratch .oak/tmp/temp6/) = test_cp_snap variant with XR_RUNTIME_JSON=out/xr/tmwxr.json, TMWXR_LOG,
  game args -vr. Mode vr-null (patched -nullrhi): tmwxr loaded, xrCreateInstance ok, hook installed, world found,
  snapshot 1011016 B comps 4163, but NO XR session created (xrCreateSession never called under nullrhi). Mode
  vr-nopatch (--no-patch, real D3D11): full VR path: xrCreateSession ok, reference spaces, xrBeginSession viewConfig=2,
  72 fps STATS (cpu_ms 13.9 gpu_ms 13.9 on RTX 2060), exporter snapshot 1014248 B comps=4164 tick 1500.
  => the game needs a real RHI for its OpenXR session; the VR bridge work is independent of that choice.
- Feedback XR payload done (godot repo 584508b): TMWStateBridge.set_feedback_xr(xr dict) merges eyes[2] (pos,
  quat, fov, near), hand_aim/grip pos+quat, button_mask (TMW_FB_BTN_* bits added to contract), axes[8] (0/1 L stick,
  2/3 R stick, 4 LT, 5 RT, 6 LG, 7 RG) into build_feedback; TMWStateScene._collect_xr_state() reads the Godot XR rig
  (XRCamera3D.transform = HMD pose in tracking space relative to XROrigin3D; XRController3D = hand aim; trigger/grip/
  primary stick/buttons); boot hook sets sc.xr_rig (cached, rescans every 300 frames). NEXT: tmw_export hands the last
  feedback XR state to tmwxr.dll in-process; tmwxr xrLocateSpace/action state/haptics bridge.

### B2/VR: XR bridge in-process (tmw_export -> shm -> tmwxr) works on PC with fake feedback
- Contract: TmwXrBridgeState in shm "Local\TMWXRBridge" (magic TXRB): head/eye[2] poses, fov_lrud tangents, near,
  viewport, hand_aim/grip[2], button_mask, axes[8]; haptics out (haptic_seq, hand, amp, freq, dur). TMW_FB_BTN_LG/RG.
- tmw_export (tmw_snap.h): xrb_open/xrb_from_feedback(publish every feedback packet)/xrb_poll_haptics (logs). NOTE:
  feedback_poll/apply now run in pretick in BOTH modes (the VR path runs unpatched --no-patch; before feedback was only
  polled when patched).
- tmwxr.c: xrb() attach (OpenFileMapping, retry 0.5 s), xb_read; xrLocateViews serves the live head (+-ipd eyes, fov
  tangents); xrLocateSpace serves hand aim/grip poses (hand/grip from action name "left-controller-aim-pose" etc.);
  other spaces return the head pose relative to the base; xrGetCurrentInteractionProfile -> /interaction_profiles/
  oculus/touch_controller for /user/hand/*; action state by UE action name (<profile>_<left|right>_<input>[_axis|_click|_touch]):
  oculustouch_left_trigger_axis, _thumbstick_x/y, _x/y_click, _grip_click, _menu_click ...; xrApplyHapticFeedback ->
  shm haptic request (action left/right-controller-vibration). Logs all xrCreateAction/xrBind once (159 actions, 131
  bindings, profiles: valve index 42, oculus touch 35, microsoft motion 30, htc vive 24).
- PC test (xr_snap_test.py vr-nopatch + FB_XR=1 writes fb_xr.bin @10 Hz: head (0.30,1.70,-0.15) yaw 0.5, hands):
  tmw_export "xr bridge: shm ready"; tmwxr "xr bridge: attached (seq=1 tracking=7)", "xrLocateViews(bridge): head=
  (0.268,1.700,-0.150) quat=(0,0.247,0,0.969) ... -> v0=(-0.032,0,0) v1=(0.055,0,0.030)", "xrLocateSpace(hand 0 grip)
  pos=(-0.220,1.200,-0.350)", interaction profile -> oculus touch. Snapshot still OK (tick 1100).
- NEXT: emit haptics UE -> Godot (SEC_HAPTICS from the shm request; TMWStateScene -> XRController3D trigger_haptic_pulse);
  Godot _collect_xr_state button names vs the port's action map (verify names "ax_button"/"by_button"/"trigger"/"grip"/
  "primary"); test on Quest: game--no-patch VR path via tmwxr under Wine? (bench_vr does it) + Godot app is the XR
  source -- only one app can own Quest OpenXR session: Godot owns it and is the source of poses, game reads tmwxr.

### B2/VR: haptics round trip UE -> Godot
- tmw_snap.h: xrb_poll_haptics stores a pending TmwHaptics (hand/amplitude/frequency_hz/duration_s), snap_write emits
  SEC_HAPTICS (only when a new request arrived); tmw_state_model decodes SEC_HAPTICS into model.haptics (per frame);
  TMWStateScene._play_haptics() (end of _sync) calls XRController3D.trigger_haptic_pulse("haptic", freq, amp, dur)
  on the matching hand controller (hand 2 = both). PC port parity sanity: 0.9787.
- Remaining XR bridge items: verify the Godot XR action names in _collect_xr_state (ax_button/by_button/trigger/grip/
  primary) against the port's OpenXR action map (project.godot xr/openxr or tmw_openxr_driver); test the VR path on
  the Quest (game --no-patch -vr via tmwxr under Wine, Godot app = XR source); 72fps budget; XR_FB_space_warp off.

### B2/VR on Quest: VR path works directly (bench_vr style) with our tmwxr; via tmw_launch tmwxr does not load yet
- quest_hybrid.sh VR=1 mode added: pushes out/xr/{tmwxr.dll,tmwxr.json} to $DEV_DIR/xr, launches tmw_launch
  --no-patch --inject ... with game args "-dx11 -vr -windowed -ResX=1280 -ResY=720 -nosplash" (no -nullrhi/-nohmd),
  pulls tmwxr.log into captures/quest/<tag>/.
- q18 (VR=1, GameDefaultMap sav, Godot app hooked with --state-tcp=47100): the UE ran unpatched (no "patched mode"
  lines), exported 81 snapshots (keyframe + 6 KB deltas, alive=4202, xform=45, live skinned=50, niagara=118), TCP
  listening on 47100; no tmwxr.log -> tmwxr.dll was NEVER loaded; no "tcp: client connected" (the Godot app's
  retry-connect never got a listener... hmm: listener was up; the Godot app probably died under memory pressure
  (LMK / logcat buffer scrolled: no TMW_STATE lines)).
- Probe (direct exe via q.sh start, bench_vr style, XR_RUNTIME_JSON=.../tmw/xr/tmwxr.json): tmwxr loads at once:
  "tmwxr loaded ...", xrCreateInstance, "graphics requirements: adapter 'Turnip Adreno (TM) 740v3'",
  "xrCreateSession ok", session state -> 1 (took ~11 s instance->session). So tmwxr + json path + VR path work on
  the Quest with our build.
- Root cause found for the launcher path: XR_* variables set via wine.env do NOT reach the launcher's child game
  process (amphora env log lists them [wine.env], the injected game logs "env XR_RUNTIME_JSON not set"; TMW_* vars DO
  arrive; a test var XR_TESTPROBE also missing -> the XR_ prefix or something in that chain drops them; wine.env line
  order irrelevant). FIXED in tmw_launch.c: new options --xr-json <path> / --xr-log <path> call SetEnvironmentVariableW
  in the launcher's own env block before CreateProcessW -> the game process now logs env XR_RUNTIME_JSON=... ✓.
  (tmw_launch also now passes the game exe's dir as the child's lpCurrentDirectory.) tmw_export.c logs cmdline + env
  at init (diagnostic, keep: "cmdline:", "env XR_RUNTIME_JSON=...").
- STILL: even with XR_RUNTIME_JSON now set in the game process via tmw_launch --no-patch --inject, tmwxr.log is not
  created (tmwxr never loaded) while the same launcher+exporter on PC loads tmwxr and the direct exe start on Quest
  loads tmwxr. Suspects: the injected exporter under Wine breaking UE's OpenXR loader init (VEH installed at load?
  init_thread reflection scan / hooking during startup?) - next: try skipping the VEH (env), deferring init_thread
  work until after engine init, or injecting after XR init.

### B2/VR on Quest: env mystery + workaround tries (tmwxr auto-load of the exporter, cfg file)
- Probes: TMW_EXPORT_NO_VEH=1 (no VEH) still no tmwxr load via launcher -> VEH not the cause. tmwxr log path moved next
  to export.log (known writable) -> still absent, so tmwxr really is not loaded in the launcher child. The UE game logs
  nothing to Saved/Logs in Shipping (empty dir), so no engine-side XR log.
- Env observations: launcher child had TMW_* but not XR_* (fixed with tmw_launch --xr-json/--xr-log); direct exe start:
  the OpenXR loader sees XR_RUNTIME_JSON (tmwxr loads) but tmwxr's GetEnvironmentVariableA("TMW_EXPORT_DLL") and the
  exporter did nothing -> TM_* vars do not reach the direct-start game process either (Amphora logs all [wine.env]).
  => on the Quest rely on files, not env, next to the binaries.
- Workaround attempts: (1) tmwxr DllMain loads the exporter: env TMW_EXPORT_DLL or default ..\tmw_export.dll next to
  tmwxr.dll (xlog "exporter: ..."). (2) tmw_export reads tmw_export.cfg (NAME=VALUE lines) next to its DLL for env not
  already set (TMW_EXPORT_LOG, TMW_TCP_PORT, TMW_SNAP_MS, TMW_SNAP_PATH...). (3) tmw_export TMW_EXPORT_NO_VEH=1 gate.
  Probe (direct start, tmwxr.dll 253537 with the loader, tmw_export.cfg pushed): tmwxr loaded + xrCreateSession ok, but
  the tmwxr log has NO "exporter:" line and no export.log -> the exporter still was not pulled in (LoadLibrary in
  DllMain under Wine loader lock? block not reached?) - UNRESOLVED, next suspect: LoadLibrary inside DllMain deadlock
  avoidance in Wine (try loading from a thread created in DllMain, or via a timer, or MakeSureDirectoryPathExists...).

### B2/VR on Quest: exporter loading solved (tmwxr thread -> tmw_export.dll); VR session begins; ticks too slow under Godot+UE VR load
- KEY FINDING: on the Quest the OpenXR loader loads tmwxr from the BENCH dir (D:\Download\amphora-test\tmwxr\tmwxr.json
  + tmwxr.dll), not from tmw/xr (XR_RUNTIME_JSON is NOT set in the direct-start game either: export log "env
  XR_RUNTIME_JSON not set"); registry ActiveRuntime points to a nonexistent C:\openxr\wineopenxr64.json. Our new
  tmwxr builds only took effect after pushing them to /sdcard/Download/amphora-test/tmwxr/.
- tmwxr.dll DllMain now starts exporter_loader_thread (CreateThread) which LoadLibraryA's TMW_EXPORT_DLL or
  <tmwxr dir>..\tmw_export.dll -> xlog "exporter: ... -> handle". VERIFIED on Quest: "exporter: default
  'D:\Download\amphora-test\tmwxr\..\tmw_export.dll' -> 0000005FFA2A0000", exporter log: "tmw_export attached base=
  0000000140000000", "engine ... slot 95 -> rva 2fbdc90", "hook installed at tick 0", "first tick ok tid=248".
  (LoadLibrary inside DllMain itself did NOT run/log - the thread fixes it. Also log "tmwxr module: <path>".)
- tmw_export reads tmw_export.cfg next to its DLL (path bug fixed: GetModuleFileNameW(hm,...) was missing) -> on the
  Quest TMW_* env vars DO reach the direct-start game (export log env TMW_TCP_PORT=47100 etc.), XR_* do not.
- quest_hybrid.sh VR=1 recipe (works): push tmwxr.{dll,json} to %DEV_DIR%/../tmwxr, tmw_export.dll + tmw_export.cfg
  (TMW_EXPORT_LOG/TMW_SNAP_PATH/TMW_TCP_PORT/TMW_SNAP_MS + TMW_* kvs) to %DEV_DIR%/.., start the game DIRECTLY via q.sh
  start '/sdcard/Games/.../TheMidnightWalk-Win64-Shipping.exe' "TheMidnightWalk -dx11 -vr -windowed -ResX=1280 -ResY=720
  -nosplash" (no launcher, no --no-patch); pull export.log from $DEV_DIR and tmwxr.log from $DEV_DIR/xr.
- q19/q20 (Godot app hooked first, --state-tcp=47100 --state-feedback): tmwxr loaded (bench) + exporter loaded via
  thread + xrCreateSession ok (Turnip Adreno 740v3) + xrBeginSession viewConfig=2 + "first tick ok tid=248".
  BUT no snapshots: unpatched mode only looks for the world every 120 ticks and the VR-mode UE under FEX (rendering
  2x1680x1760 via D3D11) + Godot app (25% res) together ticks < ~1/s -> <120 ticks in the 170 s run. No TCP client
  connected (Godot app may have been killed by LMK or just slow). NEXT: (a) world search every few ticks in unpatched
  mode (env TMW_WORLD_EVERY?) so VR runs snapshot at tick ~10; (b) measure VR-mode tick rate with/without the Godot
  app; (c) real fix for 72fps: UE VR path must not really render (needs XR session without real RHI or tmwxr accepting
  nullrhi: under -nullrhi UE never calls xrCreateSession (probed PC)).

### B2/VR round 2: VR path streams snapshots on Quest (q22/q23/q25); MainMenu world; XR feedback not yet verified live
- World search in unpatched mode: every TMW_WORLD_EVERY ticks (default 5) + world_usable validation (before: every
  120 ticks -> VR runs never reached it); logs the world name. quest_hybrid.sh VR XENV adds
  TMWXR_RES=${TMWXR_RES:-320x336} + TMWXR_UNTHROTTLED=1 (UE VR renders tiny -> 5+ ticks/s alongside the Godot app;
  q22: 425 snapshots, q23: 771, q25: 249). Commit 09c7b18.
- q22/q23/q25: tmwxr loaded (320x336, unthrottled), exporter loaded by tmwxr's thread, xrCreateSession ok,
  xrBeginSession viewConfig=2, first tick ok, world found at tick 5, TCP client connected (q23/q25? q25: no),
  snapshots streaming. BUT the world is `MainMenu` (levels=0, alive=631, widgets=184) - VR mode boots into the menu,
  flat mode (same prefix save/Engine.ini) into the Spark world.
- Launch order: UE alone reaches xrBeginSession ~16 s after start; with the Godot app hooked+running it can take
  70 s (q23) or stall > 170 s (q24, q20). App-first is the working order for the full loop.
- XR feedback tracking was 0 on Quest: (1) xr_rig was the slice node, XRCamera3D/XRController3D are siblings ->
  changed to get_tree().root + one-shot "TMW_STATE xr: cam=... pos=... rot=..." print; (2) the Android .so had no
  set_feedback_xr (only the Windows ext was rebuilt) -> build_android.sh + FastDev APK re-export (kills adb; restart
  adb TASK) + install. Godot commits 0fa3ab0 (+ earlier 234125a haptics).
- q25 (UE started first, then app launched after xrBeginSession): app hooked (tcp=47100) and kept rendering (68 fps,
  proc 17 ms) but the app never connected to the UE's TCP listener (UE log: listening only; no bridge attach). Open.
- Docs at handoff: HANDOFF.md (this dir), PLAN_BRANCH_B.md B2 row + order of work, TOOLS.md "Hybrid (Branch B),
  Quest" section, notes updated.
