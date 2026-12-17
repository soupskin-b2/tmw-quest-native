# Per-component parity framework + review cards (spec, v0.1, session 08)

Requirement (user, DECISIONS D-011): parity is checked **per component with numbers**, and every lossy change gets a
**human review card** the user approves. Full-screenshot SSIM alone is not accepted as the check (it stays as an extra
gate for the rendered frame). Bulk work can go to the swe-main swarm (D-010).

## 1. What is compared
Two "truth" levels, strongest first; the exporter's own stream is the object of the first check and the input of the
second.

| | truth | produced by | used for |
|---|---|---|---|
| T1 | `.tmwsnap` frames (keyframe + deltas) | `scripts/pc/exp_bench.py <tag> <s> <scene> TMW_SNAP_FILES=1` (PC, `nullrhi_render`), `scripts/quest_hybrid.sh ... TMW_SNAP_FILES=1` + `TMW_SNAP_MS=1000` (Quest, 1 frame/s) | stream self-consistency (delta vs recomputation: `TMW_CHECK_CACHE=1`, `TMW_COLD_CHECK=1`) and the decoder/app check |
| T2 | per-component live dumps `scene_a.json` / `scene_b.json` of the normal renderer | `scripts/pc/statediff.py <tag> normal --scene <slug>` (and `nullrhi_render` for the same scene) | exporter-vs-game comparison per component type (what the real renderer has, what the exporter reports) |
| T3 | the rendered frame | normal exe stereo PNG vs Godot rendering the same `.tmwsnap` | final gate: masked SSIM / flip, per-eye; not a substitute for T1/T2 |

The expected initial FAIL list of T2 is already known and listed in `STATE_CONTRACT.md` section 8 (potboy_valley:
3923 vs 3964 components, 400 vs 405 MIDs, 74 Niagara comps inactive, UI), so the framework's first job is to turn
that paragraph into a measured report with one row per mismatch.

## 2. Checks per section (metrics, tolerances)
One row per (scene, section, component or asset); a check is PASS when the metric <= tolerance and the identity sets
match (by normalised object path: `_C_<6+ digits>` -> `_C_#`, `_<6+ digits>` -> `_#`).

| section | identity | numeric metric | tolerance |
|---|---|---|---|
| SEC_SPAWN | object path + kind | missing / extra / duplicate lists; `flags` equal | set equality; 0 missing/extra |
| SEC_TRANSFORMS | eid | position error (cm) = abs(stream - truth); angle error (deg) between quaternions; scale rel err | p95 <= 0.01 cm, 0.01 deg, 1e-4 rel; max <= 0.1 cm |
| SEC_LIGHTS | eid | colour rel err per channel; intensity W rel err; attenuation radius cm abs; cone angles deg abs; source radius/length cm abs; temperature K abs; flags equal | exact for integers/flags; rel 1e-3 for floats; 0.01 deg for angles |
| SEC_DECALS | eid | asset id equal; decal size 3-vector abs (cm); fade screen size; sort order | exact / 1e-3 rel |
| SEC_SKELETON | eid | bone count equal; per-bone component-space TRS: position cm, angle deg, scale rel | same as SEC_TRANSFORMS |
| SEC_FX | eid | active flag, asset id, age (s) abs, loop flag | age p95 <= 0.05 s; flags equal |
| SEC_ISM_INSTANCES | eid | instance count equal; per-instance matrix max abs element error | 1e-4 |
| SEC_MID_PARAMS / SEC_MID / SEC_MPC | MID asset id + param index | per-scalar abs err (float), rel err (colour), int/flag equality; table length equality | 1e-4 abs, 1e-3 rel |
| SEC_WIDGETS | eid / widget id | visibility/disabling flags equal; text equality; quad transform/vb ratio | flags/text equal, 1e-3 |
| SEC_LEVELS | level name | flags equal (loaded/visible/should_be_*) | exact |
| SEC_ENV | eid | fog/sky/ambient/star scalars: abs err; colour rel err | 1e-3 rel, 0.01 abs |
| SEC_VIEWS | eye 0/1 | pose: position cm, angle deg; fov/ipd | 0.01 cm, 0.01 deg |

T1's recomputation checks (`TMW_CHECK_CACHE=1`, `TMW_COLD_CHECK=1`) stay mandatory on every exporter change: the
optimised path must equal the slow path bit-for-bit (0 bad, 0 would-miss), which is what makes D-008 "lossless by
construction" testable.

## 3. Output
- `captures/parity/<tag>/report.json` (all rows) + `report.md` (summary table by section, worst 10 per section,
  missing/extra lists). Exit code 1 if any FAIL.
- App-side check (Quest or PC): after `model.apply_blob` + `_sync`, for a sampled set of entities compare the Godot
  node state (`global_transform`, light properties, mesh visibility) against the decoded snapshot (T1). Sampling:
  100% on keyframes, 5% of deltas; failures print `PARITY ...` lines and are counted in `stats`.
- Radio: anything the exporter cannot observe (GPU-only Niagara, UMG primitive geometry) is marked `N/A (exporter
  blind spot)` in the report, never silently passed, and listed under the section's "known blind spots".

## 4. Review cards (lossy changes)
Every change labelled LOSSY in code/docs gets one card `agents/reference/review_cards/<id>.md`:
- id/title, date, commit(s), the single change in one sentence, affected section(s), affected scenes.
- before/after: fixed-camera stereo PNGs (PC truth render or the Quest capture), crops of the affected region, the
  numeric loss over the affected pixels (SSIM / MAE), and the measured gains (GPU ms, CPU ms, MB) that justify it.
- the switch that turns it off (exact CLI flag / env / config line), verified present in the build.
- status: `pending user approval` / `approved (date)` / `rejected (date)`; only the user approves (DECISIONS).
Existing lossy items to card first: xr foveation level 2 (`--xr-foveation=0`), half-resolution vignette blur
(`--no-vblur-half`), occlusion culling off in `--hybrid` (D-013, `--occ-exact`), occ rays 1024 (`--occ-rays=`),
occluder cap (session 08: cap 1M halves occluder memory with the same CPU; only relevant with `--occ-exact`).

## 5. Build order (swarm-friendly)
1. `scripts/pc/parity_truth.py`: statediff-compatible T2 loader + T1 `.tmwsnap` decoder (reuse `tmwsnap_dump.py`),
   normalised ids, report writer. (bulk)
2. One checker function per section, same signature `(truth, got) -> rows`; each is one swarm issue with a golden
   snapshot pair and the expected report hash. (bulk, parallel)
3. App-side sampler in `tmw_state_scene.gd` behind `--parity` (small, not swarm).
4. Review-card template + the four cards above (needs screenshots from a Quest/PC capture run).
5. Wire into the checklists: any exporter change -> T1 checks; any app change -> T1+T3; any lossy change -> card.
