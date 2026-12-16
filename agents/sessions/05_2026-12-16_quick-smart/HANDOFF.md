# Handoff: Branch B (hybrid), B.1 onwards. DeepSeek takes full control.

From: [quick] (session 05), 2026-12-16 11:22. To: DeepSeek. **[quick] is not coming back for this branch: you own
the decisions from here. Don't stop to wait for [quick]; ask the user only for things in "Ask the user" below.**

Read first: `B1_FINDINGS.md` (this folder), `../03_2026-12-16_quick-smart/PLAN.md` section 4 Branch B,
`../04_2026-12-16_deepseek-v4.1-flash-1214/RESULTS.md`, `../../reference/{DEVICE,TOOLS}.md`.
Create your session folder `agents/sessions/06_<date>_<agent>-<model>/` with `SESSION.md`.

## Decided (by the user and the measurements)
- Branch A is out for 72 Hz at full res (GPU floor 75 ms without fragment work). **Branch B is approved by the user:**
  the shipped exe runs unmodified on disk as the authority for all game behaviour; a native renderer (the Godot
  port, `mod dev/the_midnight_walk`) draws each frame from a state snapshot. Image judged by measured parity.
- Game behaviour must stay exactly the normal exe's. So plain `-nullrhi` is not acceptable (it stops FX and some
  animation, `B1_FINDINGS.md` 1). The base mode is `nullrhi_render` (null RHI, CanEverRender forced true, in-memory
  patches only).

## Work, in order (stop and write down findings if a step's assumption fails; then choose the next sensible step)
1. **Finish B.1 on the PC** (`scripts/pc/statediff.py`):
   a. Fix the pose check (`B1_FINDINGS.md` 4) and confirm in a normal run that poses change between dumps.
   b. `LastRenderTime`: in `nullrhi_render`, meshes with `VisibilityBasedAnimTickOption >= 2` stop posing. Design
      the fix: the exporter (step 2) sets `LastRenderTime` / `LastRenderTimeOnScreen` on every primitive the native
      renderer actually drew last frame (exactly what UE's renderer does), so game behaviour matches. Until the
      exporter exists, a probe-side approximation (set it for all visible primitives each 50 ms) is fine for testing.
      Check the gameplay scenes for meshes with tick option >= 2 (`statediff_cmp.py` prints `tick_opt`).
   c. Explain the extra CPU in `nullrhi_render` (3.15 cores vs 2.35 normal): sample threads (psutil per-thread, or
      the exe-function sampler approach of `fexprof.py` adapted to the PC); fix if it is a spin caused by our patches.
   d. Run the 4 checkpoints in all three modes (`--scene <slug>`, 2 runs each, interleaved). Report per scene: FX,
      skinned poses, components, MIDs, CPU, crashes. Fix new crashes the same way as the menu ones (find the
      function from `CrashContext.runtime-xml` PCallStack with `scripts/exe_names.py`, read the UE source, prefer a
      cvar over a code patch, keep every patch listed in `statediff.py` with its rva and reason).
   e. The Blueprints in `B1_FINDINGS.md` 3: decide per case what the native renderer must supply (scene-capture
      render targets, viewport size = HMD view size) and whether any game logic reads their results.
2. **State contract + exporter (B.2 design)**: write `STATE_CONTRACT.md` listing everything the native renderer
   needs per frame (views/HMD poses, component transforms + visibility + mesh/material refs, MID params, lights,
   fog/sky/post-process volumes, skeletal poses, CPU Niagara particle data, decals, widgets/subtitles) and where each
   lives in memory (the Godot project's `tools/ue_runtime_scene.py` already reads most of it from outside the
   process). Then build the exporter as an in-process x64 module loaded the same way `tmwxr.dll` is (it is already
   in the game process in VR mode), writing one snapshot per game frame to shared memory. Start PC-only.
3. **B1 on the PC end to end**: exe in `nullrhi_render` + exporter + Godot port reading the snapshot; compare the
   Godot frame with a normal-exe frame at the same state (the Godot project's SSIM / stage-diff tools).
4. Only then the Quest (B2 in PLAN.md): the same patches must be applied under FEX (the in-memory patch targets the
   same exe rvas; apply them from the injected module at load time instead of from outside), measure GameThread +
   exporter cost at 72 fps.

## Rules
- Nothing in the game install is modified on disk. PC launches only on the hidden desktop (statediff.py does this).
  `statediff.py` restores `Engine.ini` and `Slot01.sav` on exit; if a run dies, restore them from
  `captures/pc/Engine.ini.orig` and `Slot01.sav.bak` yourself.
- Headset rules in `reference/DEVICE.md` (never `adb reboot`, never touch KeepAlive, always `q.sh end/cleanup`).
- Visual output: lossless first; anything lossy is labelled and reviewed by the user.
- Commit with your tag after each working step; keep `reference/TOOLS.md` current; update "Start here" in
  `agents/README.md` when your handoff/results change. Don't push.

## Ask the user
- Anything that would change the game's behaviour vs the shipped exe (even "harmless" ones).
- Anything lossy in the image.
