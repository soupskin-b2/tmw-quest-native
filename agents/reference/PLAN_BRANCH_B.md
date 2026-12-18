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

## Roadmap to the final goal (session 09; user-approved order 2026-12-18: B -> C -> A, parity in parallel)

**Final goal**: the shipped exe (unmodified on disk) runs on the Quest 3 as the authority for every game behaviour;
Godot renders native 1680x1760/eye at 72 Hz, no AppSW, no interpolation; parity against the normal PC renderer is
verified per item (`reference/PARITY_FRAMEWORK.md`), lossless first, anything lossy approved by the user on a review
card; every discrepancy in the table below is closed by a numeric check or an explicit user sign-off.

**Gates**: G1 (GPU floor in the exe's own renderer) failed -> Branch B (D-001). **G2** (UE GameThread true cost
<= ~11 ms at an acceptable cpuLevel on Quest): UNASSESSED -> phase C decides. Branch C (CPU fit, `sessions/03_*/PLAN.md`
section 4) is the fallback when G2 fails.

### Phase B - VR-mode path live (first)
The shipping form is VR mode: Godot owns the real OpenXR session; UE runs VR with our headless runtime tmwxr as its
pose/action source. Flat mode (`-nohmd` + patched save + launcher patches) is only the test harness. Today: the UE VR
process boots into the `MainMenu` world and renders for real under Turnip, so with Godot rendering too it starves; the
XR feedback loop has never been verified live on the Quest. (VR-mode facts: `reference/TOOLS.md` "Hybrid (Branch B),
Quest (B2)"; session 06 HANDOFF.)
- **B1 MainMenu -> gameplay world in the VR process.** Why does VR boot MainMenu while flat (-nohmd) resumes the
  checkpoint save? Routes: drive the menu with bridge input (tmwxr actions); Exec the map load / save-load flow through
  the exporter's engine pointer; args/config. Acceptance: the VR process reaches the Potboy Valley gameplay world at
  the save checkpoint and streams snapshots.
- **B2 UE's VR path with no real RHI (or zero render cost).** Probe whether UE 5.3's XR session/swapchains work with
  `-nullrhi` (patched nullrhi never calls `xrCreateSession` — find the gate); or tmwxr offers a null-RHI/dummy video
  path; or an in-process patch skips UE's render submit in VR. `TMWXR_RES` stays a loop-test workaround only.
  Acceptance: VR session active, UE GPU time ~0, GameThread unaffected by rendering.
- **B3 Verify the XR feedback loop live on Quest**: live head pose in snapshots, tmwxr `xr bridge: attached ...
  tracking=7`, `xrLocateViews(bridge)` = Godot's XR pose, buttons/axes -> UE Enhanced Input actions, haptics ->
  `SEC_HAPTICS` -> Godot pulse, vis ids -> LastRenderTime; launch order (app first, or fix app-after-UE TCP connect).
- **B4 Input drives gameplay**: walk / look / interact from the controllers inside the VR loop; UE streams levels as
  the player moves; save, pause and menu flows work.
- **B5 Frame-loop contract**: `XR_FB_space_warp` disabled, layer pose == rendered pose, state rate and frame times
  recorded at 72 fps.
Acceptance: a person puts on the headset, starts the game in the proper order, sees the checkpoint world rendered by
Godot in VR and plays it with the controllers while UE is the authority.

### Phase C - UE GameThread cost on Quest / Gate G2
- `scripts/fexprof.sh <tag> [secs] [vr|headless]` + `python scripts/fexprof.py captures/fexprof/<tag>` and simpleperf
  on the game thread: exporter off vs on, flat (and VR once B works), with and without the Godot app in foreground.
- Check whether Horizon OS confines/throttles Amphora while the Godot app is foreground (`/proc/<pid>/cgroup`, cpufreq,
  `top -H`); the earlier finding (session 06: state S, cpuset /top-app, oom_score_adj 1) was without the app running.
- Split: game tick vs exporter (8-13.5 ms lossless / 8-10.5 ms cold 16; per-stage histogram via `TMW_STAGES=1`).
  Cut the exporter's fixed per-tick parts; cold tier stays opt-in (user, 12-18).
- Verdict on G2: if the game tick alone is > ~11 ms at an acceptable cpuLevel -> G2 fails -> Branch C: FEX settings
  that do not change behaviour, cpuLevel trade-off, frame-limiter/worker spins, target-selection native replacements
  (AngelScript VM, exe 0x39c3a70, first candidate; `native/` oracle-test pattern).
Acceptance: measured breakdown recorded; G2 verdict in DECISIONS; a realistic state-rate target (>= 36 Hz interim,
72 Hz parity) derived from the numbers.

### Phase A - rendering gaps (flat-mode renderer parity)
1. Keyframe apply hitch: first keyframe ~340 ms (st_apply ~100 ms for a 1 MB blob + st_sync ~220 ms = 1337
   `_ensure_node` + 4197 transforms), ~160 ms after the guard keyframe. Chunk across frames or optimise the loops.
2. Sublevel build/residency from `SEC_LEVELS` (today the app builds the boot `--spot` groups: 02+03+persistent; the
   build is 13-21 s for a sublevel, so it must become incremental/prewarmed). `_apply_levels` visibility is done.
3. Drive the remaining state sections in the app: skeletal poses/morphs, MID/MPC/MAT_SLOTS, env state, Niagara CPU/FX
   state (+ FX age export), decals, ISM instances, widgets, scene captures, CustomPrimData.
4. Dynamic-actor registry: spawn/despawn by asset id, binding for unbound nodes (128/1337 in potboy), ISM/skel special
   nodes, audio/other scene components; `SparkSlice` lookup by name -> group.
5. Audio: listener update lives in the skipped draw path; verify 3D positioning and that audio plays on the Quest.
6. UI/UMG: geometry under null RHI, subtitles/prompts, eyelid blink and the post MIDs.
7. Native heap bisect: mem_static 727-821 MB of the 1.37-1.44 GB libc heap; menu floor; per-sublevel A/B; Vulkan
   driver share.
8. Perf: sp100 re-test once CPU fits; state rate >= 36 Hz then towards 72 Hz; `_lf_update` 0.16 ms/frame.
9. Main menu counters look too small (`h1_menu`), never visually checked (session 07 item 3.5).

### Phase P - parity framework (parallel, starts now)
`reference/PARITY_FRAMEWORK.md` v0.2: L0 self-consistency (done), L1 per-section numeric (T1 tape-to-tape, T2
exporter vs normal renderer), L2 shader numeric probes, L3 isolated renders (R-geo geometry+textures unlit, R-lit,
R-lod distance sweep, R-vfx one system at a time, R-post/vignette alone), L4 full frame as one aggregate gate, review
cards for lossy changes. Build order in the doc; bulk chunks go to the swe-main swarm (D-010).

### Discrepancy -> closure map
| discrepancy today | closed by | check |
|---|---|---|
| state sections decoded but not applied (skeletons, MIDs, env, FX, decals, ISM, widgets, captures) | A3 | L1 + L3 R-geo/R-lit/R-vfx |
| dynamic actors / unbound nodes not driven | A4 | L1 SEC_SPAWN/TRANSFORMS T1 + T2 |
| sublevels built only from the boot spot | A2 | L1 SEC_LEVELS + R-geo at the_fireplace |
| no player input / gameplay in flat mode | B (VR loop) | B4 play test |
| VR process boots MainMenu | B1 | B1 acceptance |
| UE VR renders for real (starves) | B2 | B5 frame times |
| XR feedback loop unverified on Quest | B3 | `TMW_STATE xr:` / tmwxr logs, haptic pulse |
| UE GameThread cost / state rate 24-25 Hz | C, A8 | fexprof breakdown, state Hz |
| one UE tick behind head pose, no interpolation | accepted by user 12-18 (D-003/D-014) | sign-off recorded |
| keyframe hitch ~340 / ~160 ms | A1 | state-log hitch ms |
| audio listener in skipped draw path | A5 | listen test + L1 |
| UMG geometry under null RHI, blink/vignette MIDs | A6, L3 R-post | R-post vs normal frame |
| GPU Niagara = labelled replica, age not exported | exporter age hook + L3 R-vfx | R-vfx distribution metrics |
| PC truth SSIM 0.96-0.978 vs ceiling ~0.99 | L2/L3 per-item checks | reports |
| foveation level 2 (lossy) | APPROVED by user 12-18 | review card (status approved) |
| occlusion culling off in `--hybrid` (lossy in cost only) | review card pending | frame diff (expected 0) |
| half-res vignette blur, occ rays 1024, occ cap 1M | review cards pending | L3 R-post / numbers |
| main menu counters look too small | A9 | screenshot check |
