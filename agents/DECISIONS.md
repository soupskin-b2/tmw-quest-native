# DECISIONS (one entry per decision; newest last; never rewrite an entry - supersede it with a new one)

Format: **ID - title** (who, when) - decision. Why. Evidence. Status.

**D-001 - Hybrid architecture: UE is the authority, Godot only renders** (user + sessions 03-06, 12-16)
The unmodified exe runs all game behaviour in `nullrhi_render`; Godot renders from the snapshot stream and feeds back
visibility + XR input. Why: the exe's own renderer cost 282 ms GPU/frame under DXVK/Turnip (geometry floor 75 ms) and a
standalone port cannot guarantee identical behaviour. Evidence: `sessions/04_*/RESULTS.md` (D1), `sessions/06_*/B1_RESULTS.md`,
`reference/STATE_CONTRACT.md`. Status: active.

**D-002 - Hard targets** (user) Native 1680x1760/eye, 72 Hz, no AppSW/reprojection. Visuals as close to PCVR as
possible: lossless first, then small labelled lossy changes, each approved by the user. Status: active.

**D-003 - No interpolation or extrapolation** (user, 12-17) Everything native at the rate a normal game would run.
The only latency measure in scope: Godot reads the live head pose every vsync and draws the latest UE snapshot. Status: active.

**D-004 - Keep the remake and strip its runtime logic; do not rewrite** (user, 12-17)
Rewrite rejected: it would discard extracted levels, materials and shaders and would not fix exactness. Replace single
systems only where measured wrong/too slow, with the remake as reference. Status: active.

**D-005 - Hybrid build is a separate copy: `godot_hybrid/` (nested git repo, outer repo ignores it)** (user, 12-17)
Source: `the_midnight_walk` @ `0fa3ab0` + 476 uncommitted files (`ORIGIN_COMMIT.txt`, `ORIGIN_DIRTY_FILES.txt`).
`project/assets` is a junction to the remake's assets (never delete through it). RenderDoc-injection helper scripts were
deliberately not copied. Status: active.

**D-006 - Split first, then strip** (user, 12-17) `spark_slice.gd` (6779 lines, the whole level loader) became a
13-module `extends` chain under `project/level/` (blocks moved verbatim; verified: every block byte-identical in one
module; Potboy Valley node tree 19424 nodes, 0 diff). Then `--hybrid` strips live runtime, flow graphs, collision.
Evidence: SESSION.md 04:50 and 05:05 entries, `godot_hybrid/tools/verify_level_split.py`. Status: done (strip step 1).

**D-007 - Own Android package `com.local.tmwhybrid`** (quick, 12-17) So the remake install stays untouched for A/B.
Costs: packs must be copied/chmod 644 on the device. Status: active.

**D-008 - Exporter optimisations: lossless by construction, verified by recomputation; cold tier opt-in** (quick, 12-17)
Every cache is keyed on raw object identity (FName/outer/class pointers) and re-validated each snapshot;
`TMW_CHECK_CACHE=1` recomputes the slow way (8.4M id, 96M property, 86M class comparisons: 0 mismatches). The cold tier
(`TMW_COLD_EVERY=N`) skips full reads of unchanged static components but watches raw bytes; `TMW_COLD_CHECK=1` counts
misses (0 in 1956 snapshots, idle scene only). Default stays OFF until validated in motion. Evidence: commits `0a0ddc8`,
`d435b19`; SESSION.md 06:40. Status: active.

**D-009 - Advisor (Gemini "Neon") advice is advisory** (user allowed, 12-17) Adopted: strip at build/load time not just
tick time; measure RAM owners first; bind Godot sublevel residency to UE streaming; C++ batch driver only if the GDScript
apply loop > ~1.5 ms. Not adopted (unverified): BCn->RGBA8 texture guess, 18-25 ms GPU guess, BIND_IMPORTANT service.
Evidence: `.oak/tmp/temp8/gemini_resp7.txt` (scratch, not committed). Status: closed.

**D-010 - Bulk work goes to the swe-main swarm** (user, 12-17) Up to 10 agents (GitHub `soupskin-b2/swe-main`).
Reserved for per-component parity checks and dynamic-state driver features; mechanical splits stay with a script. Status: available, unused.

**D-011 - Parity is checked per component with maths, plus human review of lossy changes** (user, 12-17)
Full-screenshot parity alone is rejected ("stupid in design at its core"). Framework and review cards are NOT built. Status: open requirement.
- Update (session 08): spec v0.1 written (`reference/PARITY_FRAMEWORK.md`). Update (session 09, user 12-18): v0.2 = primary
  per-item numeric checks, numeric shader probes, isolated renders (geometry+textures unlit, lighting-only, LOD sweep,
  one FX system at a time, post/vignette alone), full-frame SSIM only an aggregate gate. Building started (session 09).

**D-012 - Exporter snapshots are guarded; the readable-range table is rebuilt on cache refresh** (12-17) The exporter
reads game memory that can be freed underneath it (level streaming, async loading). `rd_ok()`'s cached readable-range
table can be stale, so a direct read can still fault (that was the recurring `CRASH ... snap_i=4294967295 mod_rva=0x93f0`
line = walk_build ccache loop, and it killed UE once in coexistence at a level transition). `snap_write` now runs under
`setjmp`; an access violation on the snapshot thread longjmps out, the snapshot is skipped, `rd_rebuild()` runs and the
next snapshot is forced to be a keyframe. `comp_cache_refresh()` also rebuilds the table before scanning. Evidence:
commit `f521eca`; s8_co2b log `guard: snapshot 9 aborted ... next snapshot will be a keyframe` then a 1 MB keyframe. Status: active.

**D-013 - Hybrid app: occlusion culling off by default (`--occ-exact` / `--occ-max-tris=N` re-enable)** (12-17) Measured on
Quest sp25 with UE running (s8_co2b vs s8_co2c): occluders (Embree raycasts + exact occluders, 8.6M tris, +575 MB PSS:
a 540 MB anon occlusion buffer) cost ~4 ms CPU/frame; with them the app fell to 53-62 fps during a 17.7 Hz state stream and
UE ticked slower; without them the app holds 71-72 fps, the UE stream runs 23.5 Hz and GPU App is 11.1 ms (< 13.9). Alone:
proc_ms 10.9 -> 9.8, rcpu 5.9 -> 3.2, dc 450 -> 1360, mem_static -94 MB. Lossy in cost only (more drawn, never wrong culling).
Also `_apply_levels` now hides every non-persistent sublevel root not listed visible in SEC_LEVELS. Evidence: godot_hybrid
commits `8294de6`, `ec4a702`; s8_app26/26cap/27, s8_co2b/c/d. Status: active.

**D-014 - User decisions 2026-12-18: lossless default, foveation 2 approved, tick-behind accepted, order B -> C -> A,
parity isolation** (user, 12-18) (1) Cold tier stays opt-in, lossless is the default (confirms D-008). (2) Foveation
level 2 is APPROVED (lossy; other lossy items still need review cards). (3) "World is one UE tick behind the live head
pose, no interpolation" is accepted as inherent (`STATE_CONTRACT.md` section 7 sign-off; D-003). (4) Work order: first
the VR-mode path (B: MainMenu -> gameplay in the VR process, UE's VR path without a real RHI, XR feedback loop live,
input drives gameplay), then the UE GameThread cost / Gate G2 assessment on Quest (C, Branch C levers if G2 fails),
then the flat-mode rendering gaps (A: keyframe hitch, SEC_LEVELS sublevel build, remaining state sections,
dynamic-actor registry, audio, UI, heap). (5) Parity framework: full-frame SSIM is too broad to be the measure ("shoot
ourselves in the foot"), VFX are non-deterministic; numeric checks on every item plus shader checks and isolated views
(VFX alone, vignette alone, LOD/comparison shots of a scene stripped to geometry+textures, with or without lighting vs
the original exe); the full frame stays as one gate. Start the framework now. Evidence: this conversation; roadmap in
`reference/PLAN_BRANCH_B.md`. Status: active.

**D-015 - Parity framework v0.2 = layers L0-L4** (session 09) `reference/PARITY_FRAMEWORK.md`: L0 self-consistency
(`TMW_CHECK_CACHE`, `TMW_COLD_CHECK`, tape replay); L1 per-section numeric tables (T1 tape-to-tape PC vs Quest, T2
exporter vs normal-renderer statediff); L2 shader numeric probes (probe geometry, fixed light rig, parameter grid,
linear output, dE per pixel + analytic curve checks); L3 isolated renders (R-geo unlit geometry+textures, R-lit,
R-lod distance sweep, R-vfx one system at a time with distribution metrics over N seeds, R-post/vignette alone);
L4 full frame (masked SSIM/FLIP, regression gate only); review cards for lossy items (foveation 2 = approved).
Exe-side isolation mechanism to validate first: `GEngine->Exec` viewmode / reflection PP or ShowFlag overrides from
the injected module. Status: spec active, build started.

**D-016 - Advisor 9 review adopted into the roadmap and the parity spec** (session 09) Gemini's 12-18 review
(`sessions/09_*/advisor_resp9.txt`, advisory per D-009), kept where it survived checking against the repo/code:
- Inserted gate G-GPU: measure Godot standalone at sp100 + foveation 2 on Potboy Valley right after B2 (sp25 is already
  10.8-11.1 ms GPU of 13.9 before skinning/MIDs/VFX and ~9-10x pixels).
- Phase B: probe 1 = real `-dx11 -vr` + tmwxr (`TMWXR_RES=64x64`) + `FViewport::bIsGameRenderingEnabled = 0` + PSO/
  pipeline caches off + Niagara tick-flush cvar (UE 5.3 OpenXRHMD `CreateGraphicsBinding` requires a real RHI type, no
  headless path -> do not patch it onto nullrhi); production fallback `TMW_NULL_DEVICE=1` in the custom DXVK; B1:
  check Engine.ini/Slot01.sav in the same prefix + grep for HMD-only boot redirect, and drive the MainMenu through
  tmwxr actions for the authentic route; B6: BIND_IMPORTANT service binding against Android 14 background cgroup /
  App Freezer, headset sleep -> `TMW_FLAG_PAUSED`, movie player flag, crash recovery without adb; TCP order-independent
  reconnect.
- Phase C: measure in VR mode once B2 works; `FEX_PROFILESTATS=0`; warm-up + interleaved exporter-off/on/with-Godot;
  G2 failed if UE GT alone (exporter off, unthrottled, cpuLevel 6) > 12.5 ms; Branch C order: exporter, idle/limiter
  spins (0xb5c250, SwitchToThread), then the top FEX-expanded hotspot (likely AngelScript VM 0x39c3a70).
- Parity: `GEngine->Exec("viewmode ...")` and cheat cvars are compiled out of UE 5.3 shipping -> use RenderDoc GBuffer/
  pass extraction + in-process `UGameViewportClient::EngineShowFlags` toggles; shader checks = offline SPIR-V pair
  probes + GBuffer channel diff with tolerances (normals 1 deg p95, base colour/roughness MAE 0.005, HDR lighting
  SMAPE 3-5 %, post FLIP mean <= 0.03-0.05); VFX = fixed DeltaSeconds + blurred silhouette IoU, moments, integrated
  energy, histogram distance, energy-vs-age; LOD = transitions +-10 %, LOD index, triangle counts, silhouette XOR,
  screen-space area distribution; post/vignette = RenderDoc replay with flat/checker synthetic inputs; keep the
  elaborate probes lean until B+C pass.
- Added discrepancies (A10 + table): hand/held-prop lag at 24-25 Hz state, eyelid blink mechanic as core gameplay,
  VR stereo specifics (WorldToMeters, near clip, bOwnerNoSee, per-eye billboards), morph targets / WPO clocks /
  mirrored transforms, sequencer camera handoffs + SceneCapture viewers, audio listener rotation + AAudio latency.
Rejected/not adopted: none outright; the "exporter hot loop <= 1.5 ms" target is kept as the aspirational exporter
goal in phase C (the 0.2-0.5 ms estimate still ignores FEX; PC lossless is 4.2 ms).

**D-017 - User direction 2026-12-18 01:00 (via opencode): GPU workstream rules for the Quest 3 build** (session 09)
Quest 3 is mechanically identical to PCVR-streamed; the render target is stable 72 Hz at 1680x1760/eye (sp100) with
foveation level 2 and NO reprojection - non-negotiable. Max visual parity. Strict order: lossless first, then
conservative lossy. Every lossy change must pass the parity harness (numeric/shader checks; frame SSIM only as a
regression gate) and a noticeable one needs a review card for the user to accept (D-014: foveation 2 approved).
No random knob tweaking - each change is a measured, named A/B. Optimise aggressively; use the swarm for bulk work
(deterministic offline audits only; Quest sign-off stays with us). Cut the native app heap first (heap work already
started: registry compact -173 MB, see GPU_BREAKDOWN.md). Known issue (not a blocker): VR stick-zero keeps the last
velocity - game-side. Phase A polish does NOT block GPU work.
Adopted under this rule in session 09 (each with an A/B and a quest-snap diff vs base + noise control): hfog
mediump weight math with scaled depth (--tm-hfog-mp, -0.43 ms tonemap, 0 black px after the 1e-4 fp16-normal fix);
hfog single nearest-depth texel in the edge branch (--tm-hfog-1tap, -0.17 ms tonemap, diff == run-to-run noise);
earlier Android defaults: GDF off/vertex, RVT direct, light fp16, fast sphere spec, no sharpen, fast dither.
Rejected on measurement: mediump material-section math (--mat-fp16, both declaration-only and with mediump ue_*
helpers: no ms change, visible precision diff).

## Retractions (kept so nobody repeats them)
- R-1 "Memory wall: app + UE do not fit in RAM": wrong. UE is ~0.93 GB PSS; the earlier 2.9 GB was a system delta.
- R-2 "State stream stalls after 13-20 s": wrong. The last frame coincides with UE being stopped; UE boots in ~80 s.
- R-3 "Pure renderer is a new idea": no, it is the existing contract (`STATE_CONTRACT.md`); the remake build simply never stripped its logic.
- Real limit found instead: exporter cost per snapshot (180-260 ms on Quest at the time), now 32-62 ms.
