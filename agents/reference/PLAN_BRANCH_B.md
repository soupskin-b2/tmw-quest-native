# Branch B (hybrid) plan going forward

Consolidated from `sessions/05_.../HANDOFF.md` (work order), `reference/STATE_CONTRACT.md` v0.1 (contract, hook
points, frame loop, parity rules; reviewed with Neon), `sessions/06_.../B1_RESULTS.md` + `SESSION.md` + `HANDOFF.md` (current pickup doc)
(measurements, fixes, open items). Keep this page current when a stage closes or the order changes.

## Goal

The shipped exe runs unmodified on disk on the Quest 3 (Wine/FEX) as the authority for every game behaviour
(logic, physics, AI, audio, UMG logic, streaming). It runs in memory-patched `nullrhi_render` mode (null RHI with
`FApp::CanEverRender()` = true; patches in memory only). The native Godot port (`mod dev/the_midnight_walk`) is
the renderer: it draws the world from a per-frame state stream and tells UE what it drew. Visual parity is judged
on PC against the normal renderer (same exporter binary, same frame); lossless first, anything lossy is labelled
and needs the user's review. Anything that changes game behaviour vs the shipped exe needs the user's sign-off.

## Architecture (STATE_CONTRACT v0.1, byte layout in `hybrid/contract/tmw_contract.h`)

- **Exporter** = `tmw_export.dll`, injected in-process, GameThread only. Hook: vtable swap on the live `UGameEngine`
  object's `Tick` slot (slot 95, rva 0x2fbdc90). PreTick: apply feedback (input, `LastRenderTime`, ack), fill
  `UWorld::ViewLocationsRenderedLastFrame`, call `UWorld::UpdateLevelStreaming`, keep
  `FViewport::bIsGameRenderingEnabled` = 0. Then the original `Tick`. PostTick: write snapshot N+1.
- **Launcher** `tmw_launch.exe`: CreateProcess suspended → verify exe stamp/bytes → apply nullrhi_render patches
  (flag/guard, `RHIInit` je, maxgroups) → resume → inject `tmw_export.dll` (600 ms later; loader must be up).
- **Snapshot** `.tmwsnap`: self-contained blob (64 B header + section table + sections), little-endian, 8-byte
  aligned, raw UE state (world cm, left-handed, Z-up, doubles for world roots). Interned `asset_id`s (paths,
  names, classes, meshes, materials, textures, Niagara, ...) and `entity_id`s = (generation << 20) | slot per
  live component object. Keyframe re-declares all ids; deltas carry only changes. Transport on device: one
  shared-memory slot holding the same bytes; a tape of `.tmwsnap` files is an exact record/replay.
- **Feedback packet** (384 B, Godot → UE, one per rendered frame): ack_frame_id, eyes/head poses (tracking
  space), input, drawn/visible entity ids (main + shadow), haptics events, flags (REQ_KEYFRAME, PAUSE, SHUTDOWN).
- **Frame loop (Quest, live)**: Godot: `xrWaitFrame` → bounded wait 2–3 ms for snapshot N → zero-copy read →
  compose world eyes = `tracking_origin_world(N)` × live OpenXR eye pose → stereo render at exactly the
  `XrView` poses passed to `xrEndFrame` → submit → collect drawn ids → feedback(ack = N). On miss: re-render
  snapshot N−1 with fresh pose (no extrapolation; head tracking stays 72 Hz). Zero-lag pose means the displayed
  world is one UE tick behind input = **presentation pipelining (needs the user's sign-off)**; no
  `XR_FB_space_warp`; layer pose == rendered pose. PC parity runs free-running (`ack_frame_id = 0`).

## Stages

| stage | what | state |
|---|---|---|
| B.1 | Measure `nullrhi_render` vs normal on PC (4 checkpoints × 3 modes × 2), fix divergences | **done** (B1_RESULTS.md). Divergences now: PBO level **solved** (exporter calls `UpdateLevelStreaming` each PreTick → sublevel loads, sky MID present); GPU Niagara active state (**open**, see below); 4 UI/blink MIDs (`DefaultTextMaterialOpaque`, `MI_Eyelids`, `PP_VignetteBlur5_Spiral_Inst` ×2) tied to the skipped viewport/UI draw path. `tick_opt ≥ 2` animation needs `LastRenderTime` feedback (exporter Stage 2). |
| Contract | `STATE_CONTRACT.md` v0.1 + `tmw_contract.h` (static asserts) | **done** (Neon review applied, v0.1). Update when a section gains fields. |
| Launcher | `tmw_launch.exe` patches + injects | **done, verified** normal + patched. |
| Exporter Stage 1a | in-process reflection (FNamePool/GUObjectArray from invariants), GameEngine lookup, Tick hook | **done, verified**. |
| Exporter Stage 1b | full snapshot writer (all contract sections) by walking GUObjectArray on the GameThread | **done, verified** (menu; potboy checkpoint: 4164 components = Python dump, views POV exact, FX active 107/146 = dump). |
| Exporter Stage 2 | per-frame exporter: hot path via World→Levels→Actors→OwnedComponents (not GUObjectArray per frame); persistent entity ids/generation + epoch sweep with despawn; delta snapshots (hash/dead-band) + keyframes on request; MID/param discovery from visited components; PreTick feedback: `LastRenderTime`/`OnScreen` writes for the drawn list, viewloc fill, input, haptics; FX state/age source; shared-memory slot + frame signalling; PC free-running first | **done (PC)** — world→levels→actors walk + SceneComponent cache (0 omitted), persistent ids/generation/despawn/world reset, hash-gated deltas (~7 KB, 115 ms vs 2.2 s keyframe), FX age from TimeSeconds, feedback file/shm → LastRenderTime/OnScreen (+ shadow, 2-frame bootstrap, REQ_KEYFRAME, ack lockstep), shared-memory slot `Local\TMWState` + `TMW_SNAP_EVERY` continuous mode; verified potboy/the_fireplace counts == baseline. Not applicable on PC: input/poses→tmwxr and haptics (parsed, device integration in B2); `ViewLocationsRenderedLastFrame` is empty (data=0) so it cannot be filled without the engine allocator. |
| Stage 3 (Godot) | GDExtension: zero-copy cast from the slot, bind entities to the Godot scene by `object_path_id` (fallback: create node from `primary_asset_id`), dynamic spawns, stereo render, feedback write, `.tmwsnap` replay loader; parity run vs normal frame (SSIM/FLIP) on PC | **done (PC, PCVR path)** — TMWStateBridge (slot poll zero-copy, `.tmwsnap` replay, feedback file/shm writer) + TMWStateModel (all sections decoded) + TMWStateScene (spawn/transform/visibility/camera/feedback, world-bridge + bundle scene-tree binding `<actor>__<comp>`, transform-matched to reject sublevel duplicates/bone-space components) + boot hook `--state-file=/--state-slot=/--state-feedback` + tools/state_parity.py truth scoring (bench_truth dynamic mask). Truth parity masked SSIM (ceiling): potboy_valley file 0.9701, live slot 0.9777 (ceiling 0.9895; normal bench 0.9681/0.9686), the_fireplace 0.9677 (0.9898; normal 0.9716), midnightwalk 0.9603 (0.9682; normal 0.9646); live feedback verified: UE log `feedback: vis=1326 hit=1326 miss=0`. Open: puzzle_area cannot snap without the runtime overlay (also true for the normal no-overlay run); binding covers the actor__comp-named nodes only (audio/other scene comps, ISM/skel special nodes not yet driven); stereo render (VR) not exercised on PC. |
| B2 (Quest) | same patches under FEX from the injected module; integrate with `tmwxr.dll`/OpenXR; frame loop above; measure GameThread + exporter cost at 72 fps; disable `XR_FB_space_warp` | **in progress** — flat state loop works on device end to end (q17: export -> TCP loopback -> Godot drives 1337 port nodes -> feedback 1335/1335 hits; 70-72 fps / proc ~15-17 ms at `--ue-screen-percentage=25`). Quest VR path (q19-q25): the game runs `-dx11 -vr` directly (no launcher) with our `tmwxr.dll` (installed in the bench dir, where the Quest OpenXR loader takes it); `tmwxr.dll` pulls `tmw_export.dll` in on a helper thread (`..\tmw_export.dll`), exporter cfg via `tmw_export.cfg`; `xrCreateSession` ok on Turnip Adreno 740v3 and `xrBeginSession viewConfig=2` + ticks reached (q22/q23/q25) with `TMWXR_RES=320x336`, `TMWXR_UNTHROTTLED=1`. XR feedback bridge done on PC (Godot fills eyes/hand aim+grip/buttons/axes from its XR rig via `set_feedback_xr`; exporter -> `Local\TMWXRBridge` shm -> tmwxr poses/profile/action state/haptics -> `SEC_HAPTICS` -> Godot hand pulse; PC verified with fake feedback). On Quest the Godot side collecting XR state is fixed (xr_rig = scene tree root; new APK) but **not yet verified live** (q25: app hooked and rendering, TCP connect did not complete — see HANDOFF). NB: in VR mode the game boots into the `MainMenu` map (levels=0), not the checkpoint world like flat mode — needs the menu driven via bridge input or a config route. Full-quality 72 fps budget and `XR_FB_space_warp` still open. |
| B3 | streaming wins on device only if parity holds (repo boundaries etc. unchanged until then) | open |

## Open design items

- **GPU Niagara active state in `nullrhi_render` — RESOLVED**: the crash was `FNiagaraGpuComputeDispatch::ProcessPendingTicksFlush` running its default dummy-view flush (Mode 1) with no scene render draining ticks; the exporter now sets the engine's own cvars in-process (`fx.Niagara.Batcher.TickFlush.Mode=2`, `MaxQueuedFrames=1`, `MaxPendingTicks=1` -> kill pending ticks). FX stay active (potboy 108/146 vs 107/146 normal; fireplace 55/90), RSS flat over 110 s, no crash, no code stub. (History below for reference.)
- *(history)* with `fx.NiagaraAllowGPUParticles=0` the GPU-sim systems
  auto-complete (inactive). With the cvars at default they stay active (potboy 108/146 vs normal 107/146) but the
  render-side GPU dispatch crashes (`0x21fc481`, after `0x4528d50`/`0x453a040`). Stub `ab` (ret on both rvas):
  no crash, FX active, but tick release stalls (~8 MB/s RSS leak). Stub `a` only: flat RSS on fireplace and no
  crash, potboy still crashes; `b` only: leaks. Root fix: stub the GameThread-side GPU tick submission so no GPU
  ticks are queued (pending: locate the submission function; the exporter has a GT stack sampler for that), or an
  equivalent leak-free variant. FX `age_s` is 0 in snapshots (no reflected `Age` property found) — needs hooking
  Activate/ResetSystem or a layout offset.
- **`tick_opt ≥ 2` animation**: PreTick writes `LastRenderTime`/`LastRenderTimeOnScreen` from Godot's drawn list
  (equals UE's own behaviour). Until Stage 2 exists, snapshots of such meshes may show frozen poses in
  `nullrhi_render`.
- **FX particles**: CPU Niagara particle payload (section SEC_NIAGARA_CPU) vs Godot replica split; GPU Niagara is a
  labelled visual replica in Godot driven by the active/age/params state.
- **UI**: UMG CachedGeometry under the null RHI Slate renderer may be zero; semantic subtitles/prompts first
  (SEC_WIDGETS), full UMG primitive export later; the 4 UI MIDs belong here.
- **Audio listener**: lives in the skipped draw path; handle explicitly only if a parity test shows it matters
  (audio stays in UE either way).

## Session 07 update (2026-12-17; state page: `agents/STATUS.md`, handoff: `sessions/07_*/HANDOFF.md`)

- Real limit found: the UE-side exporter, not RAM (UE ~0.93 GB PSS). Exporter lossless speedups + opt-in cold tier:
  Quest delta snapshot 208-246 -> 42-62 ms (32-41 ms with `TMW_COLD_EVERY=16`), PC 80 -> 10 (7) ms. 72 Hz state needs
  ~14 ms; still open: ~13 ms outside the component loop, cold tier unvalidated in moving scenes.
- Godot side: `godot_hybrid/` (nested repo; level loader split into 13 modules; `--hybrid` strips live runtime, flow
  graphs, collision; package `com.local.tmwhybrid`): 50 fps / App 18.0 ms / PSS 4.25 GB at native res in Potboy
  Valley (remake as-is: 40-42 fps / 5.3 GB). Open: stream only UE-loaded sublevels, 1.45 GB native heap, snapshot-fed
  dynamic-actor registry (world bridge removed), 13.9 ms target.
- New requirement recorded (DECISIONS D-011): per-component parity checks + human review cards for lossy changes.

## Order of work from now

0. (session 07 additions, user priority) exporter: cut the remaining ~13 ms; validate cold tier in motion; app to 72 fps
   (see HANDOFF 3.1-3.3). Then the items below.

Stage 1/2/3 and the flat B2 state loop are done. Remaining for B2 (see `sessions/06_2026-12-16_deepseek-v4.1-flash-1214/HANDOFF.md`):
1. Verify the XR feedback loop live on Quest (new APK: `TMW_STATE xr:` logcat line, tmwxr `xr bridge: attached ...
   tracking=7`, `xrLocateViews(bridge)` with the real head pose, `feedback: vis=... hit=...`), fix the TCP connect in
   the app-after-UE order (or always launch the app first with enough time).
2. Get the VR-mode game out of `MainMenu` into the gameplay world (drive the menu through bridge input, or a config
   route).
3. 72 fps budget at full quality on the Quest (UE VR path currently has to really render 2x1680x1760 under FEX ->
   with Godot rendering too it starves; `TMWXR_RES` is a workaround for the loop test only). Options: make UE's XR
   session run without a real RHI (nullrhi patched never calls xrCreateSession — PC probe), or tmwxr accepting a
   null-RHI video path; disable `XR_FB_space_warp`; measure GameThread + exporter cost at 72 fps.
4. Dynamic-state driver features still to do in Godot (skeletal poses/morphs, spawns/despawns via asset id, MID/MPC
   params, dynamic light photometry, env state, FX state, ISM, widgets, tracking origin/fades); unmasked animated
   parity on PC with `.tmwsnap` tapes; bring design items back to the advisor (user's standing request; mechanics,
   his standing advice and the item list are in the session-06 HANDOFF.md "ADVISOR" section - NOT done yet).
Then decide streaming.
