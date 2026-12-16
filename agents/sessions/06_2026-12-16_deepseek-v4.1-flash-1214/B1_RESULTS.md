# B.1 results: what the game's state looks like with rendering off (session 06, DeepSeek)

Measured on the PC with `scripts/pc/statediff.py`: 4 checkpoints x 3 modes x 2 runs = 24 runs
(`s06_cp_<scene>_<mode>_r<N>`, logs `.oak/tmp/temp5/matrix.log`, dumps `captures/pc/statediff/<tag>/`), plus
diagnostics `s06_diag_*`. All numbers below are from `scene_a.json` / `result.json` unless stated.

Modes: `normal` (real D3D11 renderer), `nullrhi` (the exe's own `-nullrhi`: null RHI, `FApp::CanEverRender()` false),
`nullrhi_render` (null RHI kept, `CanEverRender()` forced true everywhere: `bHasNullRHIOnCommandline` static 0x80059c8
= 0 + guard 0x80059cc, RHIInit je 0x23c13bb NOPed, dispatch limits 0x8202e88 = 65535 x3; cvars
`fx.NiagaraAllowGPUParticles=0;fx.NiagaraAllowComputeShaders=0`).

## 0. Three blockers found on the way and their fixes

1. **Menu input is dead under the null RHI** (both `-nullrhi` and `nullrhi_render`): synthetic Enter (PostMessage,
   SendMessage, ShowWindow+SetForegroundWindow, mouse clicks, space, repeats) never leaves `MainMenu`; the game's
   Slate runs on the null renderer (no layout/focus). Not pursued (tmwxr supplies input in Branch B).
   Workaround used everywhere: **direct checkpoint boot**.
2. **Direct checkpoint boot** (`--direct`): all 4 checkpoints are sublevels of `TMW_TheSpark_Persistent`. Appending
   `[/Script/EngineSettings.GameMapsSettings] GameDefaultMap=/Game/Levels/TMW_TheSpark_Persistent.TMW_TheSpark_Persistent`
   to Saved `Engine.ini` and launching with Slot01.sav's `PlayerStartMap` patched boots straight into the chapter;
   the game's own save loader restores the checkpoint. Verified: normal direct == normal menu->Story state
   (potboy_valley: 4164 components, 11 levels, 146 FX keys / 107 active, 405 MIDs, 385 widgets, identical camera POV
   `[-8288.06, 28287.55, -1802.3]`; the only differences are 76 leftover menu widgets (385 vs 461) and 2 fog-card
   timing diffs, i.e. direct boot is the cleaner state).
3. **Streamed sublevels never load in `nullrhi_render`** (the persistent level loaded, 5 levels / 479 components after
   90 s; the BP streamers sat at `CurrentStreamTime=83.3`, `ULevelStreamingDynamic_*` had `bShouldBeLoaded=true`,
   `LoadedLevel=0`). Cause: the viewport's own draw never runs under the null RHI, so nothing calls
   `UWorld::UpdateLevelStreaming()`: `UWorld::ViewLocationsRenderedLastFrame` (+0x110) and
   `CachedViewInfoRenderedLastFrame` (+0x120) are empty and `UWorld::LastRenderTime` (+0x130) stays 0 (normal: 1 view
   entry, LastRenderTime 29.08) -> `UGameViewportClient::Draw` is never reached. Plain `-nullrhi` loads levels because
   its `FViewport::Draw` takes the `!bIsGameRenderingEnabled` branch.
   **Fix `--stream-fix`**: zero `FViewport::bIsGameRenderingEnabled` (rva **0x7e69630**) 2 s after start. Then
   `FViewport::Draw` (root rva **0x3614ec0**, references `r.BufferVisualizationDumpFrames` 0x64c6320 and `r.VSync`
   0x613d0b8) takes its headless branch and calls `UWorld::UpdateLevelStreaming` (rva **0x36a3170**). Verified: the
   checkpoint sublevels load (see section 1). For the exporter hook this means: call `UpdateLevelStreaming` yourself
   (or keep that byte 0) on the GameThread every frame, and fill `ViewLocationsRenderedLastFrame` if anything needs it.
4. **LastRenderTime probe approximation** (`--lrt-approx 50`, `scripts/pc/worldtime.py`): locates
   `UWorld::TimeSeconds` empirically (4 near-equal doubles + 2 float deltas inside UWorld, verified advancing at
   wall rate) and writes it into `LastRenderTime` / `OnScreen` (+8/+12 from `BoundsScale`) of every visible
   SkinnedMeshComponent every 50 ms. In `nullrhi_render` potboy_valley this gives 43/50 recently rendered and 9
   pose-changing arrays (normal: 1 and 3) - over-ticking, as predicted; probe only. The real fix is the exporter
   writing only the ids the native renderer drew (contract section 5).

## 1. Matrix, per scene

Values: components (levels) | MIDs (live between dumps) | widgets | FX active keys (Niagara active/total, Cascade
active/total) | skinned (recently rendered, LRT moving, pose arrays changing) | CPU cores | RSS MB.
r1 and r2 are identical within each mode except where noted.

| scene | mode | comps (levels) | MIDs | widgets | FX active (Niagara, Cascade) | skinned recent / pose-chg | CPU | RSS |
|---|---|---|---|---|---|---|---|---|
| potboy_valley | normal | 3964 (11) | 405 (0-1) | 385 | 103/142 (75/114, 28/28) | 1 / 3 | 1.52-1.61 | 1336-1338 |
| | nullrhi | 3964 (11) | 403 (0) | 385 | 0/142 (0/114, 0/28) | 0 / 3 | 0.43-0.60 | 1307 |
| | nullrhi_render | 3923 (10) | 400 (0) | 385 | 29/142 (1/114, 28/28) | 0 / 3 | 0.41-0.42 | 939 |
| the_fireplace | normal | 4361 (11) | 529 (8) | 697 | 47/82 (42/76, 5/6) | 17 / 44-48 | 1.76 | 1436-1462 |
| | nullrhi | 4360 (11) | 527 (8) | 697 | 0/82 (0/75, 0/6) | 0 / 27 | 0.51-0.65 | 1536-1537 |
| | nullrhi_render | 4321 (10) | 524 (8) | 697 | 11/82 (6/76, 5/6) | 0 / 23-25 | 0.36-0.53 | 1058-1060 |
| puzzle_area | normal | 5089 (11) | 551 (1) | 644 | 130/168 (113/151, 17/17) | 12 / 15-17 | 2.02-2.12 | 1403-1413 |
| | nullrhi | 5089 (11) | 549 (1) | 644 | 0/168 (0/151, 0/17) | 0 / 9 | 0.57-0.73 | 1396-1397 |
| | nullrhi_render | 5048 (10) | 546 (1) | 644 | 30/168 (13/151, 17/17) | 0 / 7 | 0.46 | 980-982 |
| midnightwalk | normal | 4476 (11) | 502 (1) | 479 | 100/132 (91/123, 9/9) | 4 / 17 | 1.88-1.92 | 1433-1474 |
| | nullrhi | 4475 (11) | 500 (1) | 479 | 0/131 (0/122, 0/9) | 0 / 9 | 0.59-0.80 | 1294-1296 |
| | nullrhi_render | 4435 (10) | 497 (1) | 479 | 22/132 (13/123, 9/9) | 0 / 9 | 0.52-0.61 | 1019-1022 |

Reproducibility: normal r1 vs r2 = 0 missing/extra components, same FX active, same MIDs (potboy 405=405; the 1
"live" MID differs run to run), same pose counts. nullrhi and nullrhi_render r1 vs r2 are the same to the digit
above.

## 2. What matches, what differs (`nullrhi_render` vs normal; plain `nullrhi` noted)

Matches in `nullrhi_render`:
- All scene components, transforms, visibility flags, static/skinned mesh assets, override materials, lights,
  decals, post-process volumes, ISM instances of the 10 loaded levels. Live component sets between the two dumps
  (11.6 s apart) are equal (47-107 per scene; 0 live-there-frozen-here in potboy, fireplace, 2-4 in puzzle/midnight
  = the recently-rendered ticking meshes, see below).
- Widgets: identical object sets and classes in every mode and scene.
- Cascade particle components: same active state as normal (28/28, 5/6, 17/17, 9/9).
- Skinned: same mesh count, same tick-opt histogram, same `bRecentlyRendered=false` / LastRenderTime=0 state on the
  non-rendered ones. The `tick_opt=3` (OnlyTickPoseWhenRendered) meshes that are recently rendered in normal stop
  posing on the GameThread when no renderer writes LastRenderTime: the_fireplace 7 (`BP_Critter_C_0..2`,
  `BP_CrowMother_C_1`, `BP_GiantLookAt_C_0..1`, ...), puzzle_area 2 (`BP_Crawler_C_1`, `BP_PotBoyFire_C_#`),
  midnightwalk 2 (`BP_PotBoyFire_C_#`, `BP_TwinWitch_C_0`), potboy_valley 0 (its 3 pose-changing arrays are
  `tick_opt=0` meshes). `--lrt-approx` shows the pose data is intact and resumes as soon as LastRenderTime is
  written (9 pose-changing arrays at potboy_valley, over-ticking).

Differs in `nullrhi_render` (all 4 scenes, both repeats):
1. **`Persistent_Background_Objects` sublevel never loads** (40 components): the 10 `ExponentialHeightFog` actors,
   `SkyLight_0`, `SpotLight_0`, 8 `StaticMeshActor_*` (sky sphere / background cards), `BP_FogControl_C_0`,
   4 `BP_FogControlTrigger_v2_C_*`, `BP_HeightFogPlacement_C_0`, `BP_LevelUtil_C_0`.
   In `nullrhi_render` + stream fix, the world's streaming levels show `LevelStreamingDynamic_1/_5/_8` loaded
   (`LoadedLevel != 0`) but `LevelStreamingDynamic_2` (= this level) with the SAME flags (`bShouldBeLoaded=true`,
   `bShouldBeVisible=true`, `bShouldBlockOnLoad=true`, `bShouldBlockOnUnload=true`, `Blocked=false`) and
   `LoadedLevel=0` at 30 s and at 90 s. In plain `-nullrhi` Dynamic_2 loads fine.
   Diagnostics (`s06_diag_viewloc_r1`, `s06_diag_viewloc_scal_r1`): keeping
   `UWorld::ViewLocationsRenderedLastFrame` = camera POV (1353 writes) and `fx.Niagara.Scalability.Enabled=0` does
   NOT load it. Open.
   (It holds the scene's height fog + sky light + fog-control triggers, so both visuals and gameplay triggers need
   it; the exporter must either make it load or the hybrid must carry its state another way.)
2. **5 fewer MIDs in every scene**: `DefaultTextMaterialOpaque`, `MI_Eyelids`, `PP_VignetteBlur5_Spiral_Inst` x2,
   `MI_SkySphereBlue` exist only in normal (and plain nullrhi). Probably created by that level or by the skipped
   draw/UI path.
3. **Niagara active state**: in `nullrhi_render` only 1/75, 6/76, 13/151, 13/123 Niagara components are active vs
   75/114, 42/76, 113/151, 91/123 in normal (same key set). The systems that stay active are
   `NS_DrippingWaterMasked` (6/6, the_fireplace), `NS_Marker` (12/12, puzzle_area), `NS_BirdFlyingAcross1` (1/1);
   everything else (ambient dust/cloud/smoke/fire: `NA_Dust`, `NA_Dust1`, `NS_DarknessCloudsParticles`,
   `NS_StarsSpawn`, `NS_TunnelDustBright`, `NS_ShadowGate`, `NS_TrailSmoke_5`, `NS_SnowIntense`, `NS_PotboyFire2`,
   `NS_Tentacles_02`, `NS_glow`, `NS_BirdFlyingAcross`, ...) is inactive. Plain `-nullrhi` has 0/151 active for both
   Niagara and Cascade (CanEverRender false gates activation). The pattern fits the GPU-sim hypothesis:
   `fx.NiagaraAllowGPUParticles=0` (and null RHI having no compute shaders) makes GPU-only systems complete
   immediately; CPU systems stay active. This is game-visible state for the hybrid: the exporter must report
   active/epoch truthfully and GPU systems need a stub/hook so they stay active while aging (Neon: stub the GPU
   compute dispatch or hook Activate/Deactivate).
4. **FX asset inventory** (normal dumps): the 114-151 Niagara components per scene collapse to 21-30 unique system
   assets (potboy_valley 21, the_fireplace 30, puzzle_area 21). Most instances are `NA_Dust` / `NA_Dust1` (dust
   emitters, 38+34 at potboy_valley) - the Tier B (native Godot replica) candidates; hero effects are few.
5. Plain `-nullrhi` vs normal: same components/levels/widgets as normal except the idle Banner menu leftovers don't
   apply (direct boot), FX all inactive, the same ticking-mesh poses frozen, 2 fewer MIDs; CPU 0.43-0.80 cores.

## 3. CPU / RSS summary (72 fps cap)

| mode | CPU cores (gameplay) | RSS MB |
|---|---|---|
| normal (D3D11) | 1.52 - 2.12 | 1336 - 1474 |
| nullrhi | 0.43 - 0.80 | 1294 - 1537 |
| nullrhi_render | 0.36 - 0.61 (no LRT approx) | 939 - 1060 |

`nullrhi_render` without renderer feedback does NOT tick the recently-rendered skinned meshes (0.36-0.61 cores);
with `--lrt-approx` (all visible skinned meshes marked rendered) it was 0.81 cores at potboy_valley. The real
budget depends on how many meshes the Godot renderer actually draws (feedback), which is Gate 0A's job.

## 4. Open items / next

- Why `LevelStreamingDynamic_2` (`Persistent_Background_Objects`) does not complete in `nullrhi_render` (not
  viewloc, not scalability); ask Neon, test `World->BlockTillLevelStreamingCompleted` / explicit request from the
  in-process exporter.
- GPU-only Niagara active state (Neon: stub GPU compute dispatch check or hook Activate/Deactivate).
- Exporter (Stage 1): `hybrid/tmw_launch.c` done (starts the exe suspended, verifies the exe bytes, patches,
  injects `tmw_export.dll`); next `tmw_export.c` (in-process reflection walker ported from
  `ue_runtime.py`/`ue_runtime_scene.py`, Tick hook, `.tmwsnap` writer per `agents/reference/STATE_CONTRACT.md`).

## 5. Files / commits (session 06)

- `scripts/pc/statediff.py`: `--direct`, `--stream-fix`, `--lrt-approx`, `--viewloc`.
- `scripts/pc/worldtime.py`: `find_world`, `find_world_time`, `LrtApprox`, `ViewLocWriter`.
- `scripts/pc/statediff_cmp.py`: component-name suffix normalisation.
- `hybrid/contract/tmw_contract.h`, `hybrid/tmw_launch.c`, `hybrid/build.sh`, `hybrid/README.md`.
- `agents/reference/STATE_CONTRACT.md` (v0.1, Neon-reviewed).
- Commits: 6eaa8ee, 108ccb3, 620e575, 2cf5e08, 0343e2a (+ next).
