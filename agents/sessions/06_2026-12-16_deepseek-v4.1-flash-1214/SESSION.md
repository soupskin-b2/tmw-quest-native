# Session 06: [deepseek 1214], DeepSeek V4.1 Flash 1214, 2026-12-16 ~11:45-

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
