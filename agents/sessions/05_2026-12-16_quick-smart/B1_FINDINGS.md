# B.1 findings (PC): what turning rendering off changes in the exe

Session 05, [quick], 2026-12-16 11:00-11:22. Tools: `scripts/pc/statediff.py`, `scripts/pc/statediff_cmp.py` (see
`../../reference/TOOLS.md`). Data: `captures/pc/statediff/menu_{normal,nullrhi,nullrhi_render}/`. Main menu scene only.

## 1. `-nullrhi` alone changes game behaviour (not acceptable as is)
`FApp::CanEverRender()` (UE `Misc/App.h`) returns false under `-nullrhi`. 107 engine call sites check it. Effects:
- **Niagara and Cascade never activate** (`NiagaraComponent.cpp:1181`, `ParticleComponents.cpp:6189/6576`,
  `GameplayStatics.cpp:1223` spawn). Measured: menu FX active 2/2 normal -> 0/2 `-nullrhi`.
- **Skeletal meshes with `OnlyTickPoseWhenRendered`** get their component tick disabled at BeginPlay
  (`SkeletalMeshComponent.cpp:658`).
- **`LastRenderTime` is never set** (it is written by the renderer), so `bRecentlyRendered` stays false and
  `ShouldTickPose()` (`SkinnedMeshComponent.cpp:1304`) is false for every mesh with
  `VisibilityBasedAnimTickOption >= OnlyTickMontagesWhenNotRendered` (value 2+; the menu meshes use 1 =
  AlwaysTickPose, so they keep ticking). Measured: `bRecentlyRendered` true on 2 menu meshes normally, false on all
  with `-nullrhi`. **This also happens in forced-on mode below (no renderer = no LastRenderTime).**
- HUD::DrawHUD, DrawMaterialToRenderTarget, skinned-mesh render objects and PSO precache are skipped (no game effect
  expected, to confirm).
- Scene components, transforms and MID parameters were the same as a normal run (631 components, 76-78 changing
  between dumps, 6 live MIDs, in all modes).

## 2. Forced-on mode `nullrhi_render`: null RHI, but CanEverRender() = true
All 114 inlined CanEverRender sites in the exe read one static: byte `bHasNullRHIOnCommandline` at rva **0x80059c8**,
its thread-safe-static guard (int32) at **0x80059cc**. Patches, applied in memory to the suspended process
(nothing on disk changes):
1. flag = 0, guard = 0x80000000 (initialised) -> CanEverRender() true everywhere.
2. RHIInit (fn 0x23c1330) must still pick the null RHI: NOP the `je` at **0x23c13bb** (`0f 84 2a 01 00 00`).
   Without this the game creates a real D3D11 device (GPU 90%).
3. `GRHIGlobals.MaxDispatchThreadGroupsPerDimension` (3 x int32 at **0x8202e88**) is 0 under the null RHI; Niagara
   GPU-dispatch setup (fn 0x4528d50) divides by it -> crash. Set to 65535 x3 (D3D11's value); the probe re-writes it
   if it is reset (it was written once at startup).
4. Niagara's GPU paths still crash further on (access violation in the indirect-draw update, 0x453a040 ->
   0x21fc481). Turned off by config: `fx.NiagaraAllowGPUParticles=0; fx.NiagaraAllowComputeShaders=0`. That is
   acceptable for the hybrid: GPU-sim particles are visual only, the native renderer must simulate them itself.

Result (`menu_nullrhi_render`): no crash, GPU 6.5%, RSS 663 MB, CPU-sim FX active (1/2; the other one,
BP_DarknessCloudRoom's Niagara, is a GPU emitter and is off as expected). Same components/MIDs as normal (the 4
"missing/extra" are runtime-spawned components whose names carry a per-run number, a cmp normalisation gap).
**Open:** CPU 3.15 cores vs 2.35 normal and 1.53 `-nullrhi`: something spins or does extra work in this mode.
**Open:** `bRecentlyRendered` false everywhere (see 1).

## 3. Game script that reads rendering state
AngelScript (`TheMidnightWalk/Script`, 301 files): no WasRecentlyRendered / LastRenderTime / ProjectWorldToScreen /
viewport calls. Uses SceneCapture only in `MW_VRSpectator.as` (spectator screen, VR mirror only).
Blueprints (binary grep of the Godot project's `tools/cache/gameplay_bps`): `ProjectWorldToScreen` in
`BP_ScreenInteractionWidgetActor`; `GetViewportSize` there and in `BP_PlayerVR`; SceneCapture in
`BP_DarknesCloudsSceneCapt` (CaptureScene), `BPC_BlinkComponent`, `BP_PlayerFS`, `BP_PlayerVR`, `BP_VRSpectator`,
`BP_PlayerSequencePawn`, `BP_ItemInvestigate`, `WBP_ItemCollection_Item`. These need checking: a capture's result is
a render target the native renderer must produce, and viewport size must match the real HMD view.

## 4. Known gaps in the probe
- Pose check: `statediff.py`'s ComponentSpaceTransforms finder finds 3 candidate arrays per mesh but none change
  between dumps, even in a normal run. Either the wrong arrays, or the menu poses really are static over 4 s.
  Must be fixed before poses can be trusted (read the real `ComponentSpaceTransformsArray[CurrentReadComponentTransforms]`
  layout or compare `BoneSpaceTransforms`).
- Only the main menu was tested. Checkpoints (`--scene potboy_valley|the_fireplace|puzzle_area|midnightwalk`) are
  wired (save-file patch + two Enter presses on the hidden window) but untested.
