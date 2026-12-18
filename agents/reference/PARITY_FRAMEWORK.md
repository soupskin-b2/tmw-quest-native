# Per-component parity framework + review cards (spec v0.2, session 09)

Requirement (user, D-011 and 12-18): parity is checked **per component with numbers**; full-frame SSIM is too broad to be
the measure ("a nice way to shoot ourselves in the foot"); VFX are non-deterministic and smear image metrics. Numeric
checks on every item, numeric checks for the shaders, and **isolated renders** wherever possible (the thing under test is
the only thing rendered). The full frame stays as one aggregate regression gate. Every lossy change gets a review card
the user approves. v0.1 (session 08) had T1/T2/T3 only; this version adds the isolation layers.

## 1. Layers

| layer | what | compares | mechanism |
|---|---|---|---|
| **L0** self-consistency | exporter and stream maths | optimised path vs slow path; delta stream vs keyframe recomputation | `TMW_CHECK_CACHE=1`, `TMW_COLD_CHECK=1` (0 bad, 0 would-miss); replay a `.tmwsnap` tape through the decoder twice (streamed vs keyframe-only) |
| **L1** per-section numeric | contract items | T1: PC truth tape vs Quest tape at the same checkpoint; app state after `apply_blob`+`_sync` vs the decoded tape. T2: exporter tape vs the normal renderer's own state (`statediff.py` dumps) | tables in section 2, one row per item, tolerances |
| **L2** shader probes | the port's shaders vs the exe's shading | known material inputs on probe geometry rendered by both engines; parameter sweep; per-pixel linear-space error | section 3 |
| **L3** isolated renders | one subsystem at a time | stripped-scene screenshots + numeric image metrics: geometry+textures unlit (`R-geo`), lighting-only (`R-lit`), post/vignette alone (`R-post`), one FX system alone (`R-vfx`), LOD distance sweep (`R-lod`) | section 4 |
| **L4** full frame | the game frame, stereo, fixed camera | masked SSIM / FLIP / per-tile error map; regression gate only, never the sole acceptance measure | existing `tools/state_parity.py` + `statediff` truth PNGs |

Pass rule: a change is acceptable when L0 clean, every affected L1 item PASS, the affected L2/L3 probes PASS, and the L4
score did not drop more than its noise band (VFX-active frames are excluded or masked). A lossy change needs its card.

## 2. L1 checks per section (identity, metric, tolerance)

Identity is the normalised object path (`_C_<6+ digits>` -> `_C_#`, `_<6+ digits>` -> `_#`) or the asset id resolved
to its path; game-generated numeric suffixes are normalised the same way on both sides.

| section | identity | numeric metric | tolerance |
|---|---|---|---|
| SEC_ENTITY_SPAWN | object path + kind | missing / extra / duplicate; `flags` equal | set equality; 0 missing/extra |
| SEC_TRANSFORMS | eid | abs position (cm); quaternion angle (deg); scale rel err | p95 <= 0.01 cm, 0.01 deg, 1e-4; max <= 0.1 cm |
| SEC_LIGHTS | eid | colour rel err per channel; intensity W rel; attenuation radius cm abs; cone angles deg abs; source radius/length cm abs; temperature K abs; flags equal | ints/flags exact; floats rel 1e-3; angles 0.01 deg |
| SEC_DECALS | eid | asset id equal; size 3-vector abs (cm); fade screen size; sort order | exact / 1e-3 rel |
| SEC_SKELETONS | eid | bone count equal; per-bone component-space TRS: position cm, angle deg, scale rel | same as SEC_TRANSFORMS |
| SEC_MIDS / SEC_MPCS / SEC_MAT_SLOTS | material id + param index | per-scalar abs (float), rel (colour), int/flag equality; table lengths equal | 1e-4 abs, 1e-3 rel |
| SEC_ENV_STATE | eid / field | fog, sky, ambient, star scalars abs; colour rel | 1e-3 rel, 0.01 abs |
| SEC_NIAGARA_CPU | eid | active flag, asset id, age (s) abs, loop; particle payload counts | age p95 <= 0.05 s; counts exact where exported |
| SEC_WIDGETS | eid / widget | visibility/disabling flags, text, quad transform, vb ratio | flags/text exact, 1e-3 |
| SEC_ISM_INSTANCES | eid | instance count equal; per-instance matrix max abs element error | 1e-4 |
| SEC_SCENE_CAPTURES / SEC_CUSTOM_PRIM_DATA | eid | ids, transforms, params | as SEC_TRANSFORMS / SEC_MIDS |
| SEC_LEVELS | level name | flags equal (loaded/visible/should_be_*) | exact |
| SEC_VIEWS | eye 0/1 | position cm, angle deg, fov/ipd | 0.01 cm, 0.01 deg |

T1 stream-to-stream: PC tape (`exp_bench.py ... TMW_SNAP_FILES=1`, `nullrhi_render`) vs Quest tape
(`quest_hybrid.sh ... TMW_SNAP_FILES=1 TMW_SNAP_MS=1000`), same checkpoint, same frame age: every item above must match
(normalised paths, ids resolved by path; eids differ and are not compared directly). T2 exporter-vs-game: the normal
exe (`statediff.py <tag> normal`) vs `nullrhi_render` + exporter at the same checkpoint; the known historical FAIL rows
(potboy 3923 vs 3964 components, 400 vs 405 MIDs, 74 Niagara inactive -> fixed) are the first regression set.
Exporter blind spots (GPU Niagara particles, UMG primitive geometry) are reported as `N/A (blind spot)`, never passed.

## 3. L2 shader numeric probes

Goal: the port reimplements UE5 material graphs and the forward-lighting/fog/post shaders in Godot shader language
(`shaders/ue/ue_forward_lighting.gdshaderinc`, other `ue_*.gdshader*`); each shader feature is validated numerically,
not only inside the whole frame.

- **Probe geometry**: a UV plane, a normal-mapped sphere and a vertex-colour cube at fixed camera, orthographic when
  possible; a fixed light rig (1 directional + 1 point + 1 spot with known world transforms; environment black).
- **Inputs under test**: albedo texture (or constant), normal map, roughness, metallic, specular, emissive, opacity,
  UV transforms, vertex colour, MID scalar/vector params, and the light parameters. A parameter grid (e.g. 3 albedos x
  3 roughness x 2 metal x 4 light directions x 5 pixels-across-NdotL) with deterministic inputs, no stochastic inputs.
- **Both sides render the same probe**: Godot: the probe scene in the hybrid project (`--probe=<name>`), rendering
  linear output (disable tonemap / use a raw viewport); exe: the probe actor + material spawned into the UE world by
  the exporter module (reflection: `StaticLoadObject` + `SpawnActor` / a test map) with the same camera and light rig,
  viewmode/full shading as required; `r.PostProcess` off or a linear output where possible.
- **Two tiers (advisor 9)**: (1) offline shader-pair probe: both shaders over a fixed synthetic input grid (view,
  light vectors, roughness in [0.05..1], metallic in {0,1}, base colour, real captured uniform buffers) and a diff of
  the linear outputs; (2) in-scene GBuffer channel diff on the same `.tmwsnap` frame: UE GBufferA/B/C vs Godot's
  unshaded albedo / normal / roughness debug buffers.
- **Tolerances (advisor 9, calibrate on the first probe and record)**: normals <= 1.0 deg p95 / <= 2.5 deg p99; linear
  BaseColor and Roughness MAE <= 0.005, p99 <= 0.02; pre-tonemap HDR lighting SMAPE <= 3-5 % or log-luminance MAE
  <= 0.03 (no raw abs error on HDR fire/highlights); post-tonemap sRGB FLIP mean <= 0.03-0.05. Plus feature-specific
  analytic checks where the model is known (Lambert NdotL curve, GGX roughness lobe, Fresnel, fog exp falloff): fit
  the measured curve and compare the parameters.
- Lean until Phase B/C pass (advisor 9): start with L0/L1 and RenderDoc buffer extraction (the offline SPIR-V pair
  probe can reuse the cooked UE SPIR-V already dumped by tmw-hooks); no elaborate synthetic shader pipeline before
  the VR loop and Gate G2 clear.
- **Coverage list**: every shader file and lighting/fog/post branch gets a probe row: forward lighting (opaque,
  translucent, two-sided), normal maps / tangents, specular/roughness, fog (height + exp), sky/atmosphere, decals,
  emissive, unlit, outline/hair if present in the game, post chain (tone map, bloom, vignette, blur, foveated shading
  excluded). The list is enumerated from the port's shader folder and the remake's material dump; gaps = missing probes.
- Static check as a cheaper first line: a shader-source map (which GLSL file implements which UE shader family) so a
  shader change names the probes it must re-run.

## 4. L3 isolated renders

All L3 captures are at fixed cameras (a list of named camera poses per checkpoint: "potboy_wide", "fireplace_close",
"monster_mid", ...), stereo where it matters, PNG + linear EXR where the engine allows it.

- **R-geo (geometry + textures only, no lighting)**: lighting off on both sides. Godot: unlit/albedo debug pass
  (override shading mode, no lights, tonemap off). Exe: `viewmode unlit` (or an unlit material override) through the
  injected module's `GEngine->Exec`, or ShowFlags/PP override via reflection. Compare per tile (64x64): SSIM, mean
  abs error; silhouette/edge masks (coverage IoU); numeric geometry counters (triangle count rendered, LOD index) from
  both sides. This layer carries the LOD/texture/UV/colour-space checks.
- **R-lit (lighting only)**: clay/lighting-only view both sides (exe `viewmode lightingonly`; Godot unlit-off, albedo
  constant): per-tile error, shadow coverage IoU, light falloff profiles at sampled lines. Catches light transforms,
  intensities, shadows, lightmaps.
- **R-lod**: one mesh asset (or a scene strip) rendered from the same camera at a distance sweep (e.g. 5/10/20/40/80 m):
  per distance the exe's chosen LOD index and triangle count (exporter reads the component's forced LOD), Godot's
  `ue_lod.gd` choice and triangle count must be equal; R-geo tile SSIM at each distance; the transition distance is
  reported for both and must match within one step. Advisor 9 additions: distances bracketing each LOD transition
  (near, mid, far, +-10 % around the transition), binary silhouette mask XOR %, screen-space triangle area
  distribution, per-draw triangle counts. Exe side: GBufferC + SceneDepth (or EngineShowFlags unlit, no fog/post/FX)
  vs Godot `DEBUG_DRAW_UNSHADED`.
- **R-vfx (one FX system at a time)**: the FX alone on a black or flat background, everything else hidden
  (`R-geo`-style hide of all other actors; Godot: hide all but the FX entity), same camera, world paused at named ages
  (fixed DeltaSeconds in the Tick hook, ages e.g. 0.25 / 1.0 / 3.0 s; non-VFX hidden via EngineShowFlags; background
  solid black for additive/emissive fire/sparks, 0.18 mid-grey for alpha smoke/dust). Non-deterministic systems: run
  N = 5-10 captures/seeds and compare distributions, not pixels: Gaussian-blurred silhouette IoU (mask > 0.02), 2D
  spatial moments (centroid drift % of bbox, bbox aspect/size ratio), photometric parity (integrated linear energy,
  colour histogram Wasserstein/Bhattacharyya over masked pixels, energy-vs-age curve over the lifetime), radial
  luminance profile in 8 rings, active-particle count if exported. Deterministic systems (ribbons, fixed-seed):
  per-pixel dE as L2. Inputs are the ones the game uses (same activation parameters / same MID params from the
  snapshot), or the FX rendered in a normal scene with the snapshot state.
- **R-post (post effects alone, e.g. the vignette blur)**: the effect captured as in the game with everything else
  removed: feed a known flat/checker input through the post chain with the game's parameters (Godot viewport with a
  constant-colour backdrop and no geometry; exe: hide all geometry + sky, or viewmode with post only), compare the
  attenuation profile: sampled luminance/colour along radial lines from the screen centre (e.g. 16 rays x 32 radii),
  fit the falloff and report max deviation; plus per-pixel dE on the flat input. Blink/eyelid and other full-screen
  effects the same way (on/off states).

Exe-side mechanisms (advisor 9 + repo check): `GEngine->Exec("viewmode unlit")` / cheat `r.*` cvars are compiled
OUT of UE 5.3 shipping builds, so do not rely on them. Use instead:
- **RenderDoc pass / GBuffer extraction (PC, normal renderer, zero game mutation, preferred)**: GBufferC (BaseColor) +
  GBufferA (normals) + GBufferB (metallic/roughness) + SceneDepth straight out of the BasePass; lighting-only by
  clearing GBufferC to 0.5 linear in replay (or `SceneColor_PrePost / max(BaseColor, 0.05)` for non-metallic diffuse);
  post passes (MI_Eyelids, PP_VignetteBlur5_Spiral_Inst, tonemap) replayed with synthetic inputs (flat 0.5 linear ->
  vignette radial luminance profile + grading; 16x16 checkerboard / impulse grid -> PSF / blur kernel); the same
  synthetic inputs go through Godot's post pass.
- **In-process `UGameViewportClient::EngineShowFlags` bitfield** (exists in memory in shipping builds): toggle
  Lighting, PostProcessing, Fog, Bloom, Particles, Translucency, Shadows, AntiAliasing from the injected module for
  live stripped captures; actor hiding via `SetActorHiddenInGame`.
- Fixed time/age for VFX: step a fixed `DeltaSeconds` in the Tick hook (or `WorldSettings::TimeDilation`), trigger
  `ResetSystem/Activate(true)`, evaluate at named ages (0.25 / 1.0 / 3.0 s).

## 5. L4 full frame (aggregate gate only)

Fixed-camera stereo frames at the named cameras, masked SSIM / FLIP / per-tile error map; VFX-active frames excluded
or masked when comparing. Used as a regression gate and as the headline number in reports; never the sole measure.

## 6. Report and artifacts

- `captures/parity/<tag>/report.json` (every row: layer, section, item, metric, truth, got, error, tol, PASS/FAIL/N-A)
  and `report.md`: summary per layer/section, worst 10 per section, missing/extra lists, blind spots. Exit code 1 on FAIL.
- L3/L2 images under `captures/parity/<tag>/<layer>/<probe>/`.
- In-app sampler (`--parity`): after `apply_blob` + `_sync`, compare Godot node state (global_transform, light
  properties, visibility, mesh) against the decoded snapshot: 100% on keyframes, 5% of deltas; `PARITY ...` log lines.

## 7. Review cards (lossy changes)

`agents/reference/review_cards/<id>.md`: id/title, date, commits, the single change in one sentence, affected sections,
before/after captures at the named cameras (L3/L4), the numeric loss (dE / SSIM per tile / profile deviation), the
measured gain (GPU ms, CPU ms, MB), the switch that turns it off (verified in the build), status (pending / approved /
rejected, only the user approves).
Status: **foveation level 2 approved by the user 2026-12-18**. Cards live in `reference/review_cards/` (`README.md` =
template + status table): RC-01 occlusion culling off in `--hybrid` (D-013; expected pixel-identical in L3/L4 because
culling never hides visible geometry — prove it with a frame diff), RC-02 foveation level 2 (approved),
RC-03 half-resolution vignette blur (`--no-vblur-half`), RC-04 occ rays 1024 (`--occ-rays=`), RC-05 occluder cap 1M
(only meaningful with `--occ-exact`).

## 8. Build order

1. `scripts/pc/parity_truth.py`: tape loader (reuse `tmwsnap_dump.parse`), path normalisation, section checkers for L1
   (table section 2), report writer, self-test (identical file PASS, perturbed FAIL). T2 adapter reads
   `statediff` JSON dumps.
2. L3 exe-side probe: prove `viewmode unlit` / actor hiding / spawn-probe through the injected module on the PC; then
   `isolated_capture.py` for R-geo / R-lit at the named cameras (both sides).
3. L2 probe scene + first shader probes (forward lighting, fog, normal map).
4. R-lod, R-vfx, R-post.
5. Review cards, wire checklists: L0+L1 on every exporter change; affected L2/L3 on shader/renderer changes; L4 gate
   on both; cards on lossy.

Swarm-sized chunks (D-010): L1 section checkers, probe scenes' image metrics, R-vfx distribution metrics.
