# RC-01 - `--hybrid` default: occlusion culling OFF -> BACK ON for Quest 2026-12-18 (`--no-occlusion-culling` opt-out)
status: pending (reversed on Quest 2026-12-18, session 09; see "reversal" below)

reversal 2026-12-18 (session 09, sp100+fov2 app alone, Potboy Valley, commits c9473fc/a231cff):
- `occ_culling_off()` now returns false for `--hybrid` on Android (Quest): exact occluders + HZ culling are ON by
  default, `--occ-rays` default 1024 -> 512 (`boot_controller.gd`). Opt-out `--no-occlusion-culling`.
- A/B: default (no culling) App 19.67 ms / 45-46 fps / dc 1360 / tris 747,864 / rcpu 3.49; with exact occluders
  (512 rays) App 16.51 ms / 54-55 fps / dc 472 / tris 367,689 / rcpu 4.21; with 1024 rays App 16.34 / rcpu 6.51.
  So -3.2 ms GPU for +0.7 ms render-thread CPU (512 rays). Earlier session-08 measurement at sp25 saw +2.5-3 ms CPU
  (1024 rays + Embree-era culler) that starved the UE stream; with 512 rays and the HZ culler the CPU cost is much
  smaller (rcpu 4.21 vs 3.49) - coexist with UE still to be re-measured at sp100.
- simplified-only occluders (`--no-occ-exact --occ-max-tris=5M`): fps 48, dc 1149, tris 618,056, rcpu 5.48.
- parity: quest-snap occ-on vs pre-occlusion build: meanabs 0.770, px>15 36,890, px>30 2,679; same-build run-to-run
  control 0.387 / 18,297 / 1,346; >30 diffs concentrate in the same fog/tree-silhouette cells as the control noise.
- memory: the old 540 MB Embree occlusion buffer is gone in the current fork culler (HZ buffer only); occluder mesh
  data 8.6M tris is still held by the ArrayOccluder3Ds (RAM figure to re-check, `dumpsys meminfo` not yet redone).
- lossy note: occlusion culling is a "cost" change; it can over-cull only if the HZ depth is wrong (identical logic
  to the PC/Godot path). Kept in LOSSY_CHANGES.md as L-22 (pending review).
where: `godot_hybrid/project/rendering/ue_globals.gd` `occ_culling_off(hybrid)`; `boot_controller.gd`,
`level_occluders.gd`, `level_build.gd`; commit `ec4a702`.

the change (one sentence): in `--hybrid` the Godot app no longer builds exact occluders or runs viewport occlusion
culling (`OccluderInstance3D` + Embree raycasts); more geometry is drawn per frame.

affected: performance only. Occlusion culling never hides visible geometry (the occluders are the opaque meshes
themselves), so the image is expected to be identical; the proof is a frame diff with occluders on vs off at the same
snapshot (`R-geo`/L4, pending - not yet run). Lossy in cost only: GPU work goes up.

numeric loss (image): expected 0 (pending frame diff).
gain (measured, Quest 3, `--hybrid --spot=0 --no-msaa --ue-screen-percentage=25`):
- alone: proc_ms 10.9 -> 9.8/10.8, render-thread CPU (rcpu) 5.9 -> 3.1-3.2 ms, draw calls 450 -> 1360 (tris 363k -> 748k),
  VrApi App (GPU) 7.8 -> 10.8 ms, PSS -575 MB (a 540 MB anon occlusion buffer disappears, Native Heap -60 MB),
  mem_static -94 MB. 72 fps alone either way.
- with UE running (s8_co2b vs s8_co2c/d/e): with occluders the app fell to 53-62 fps during the state stream (proc_ms
  17-49, CPU-starved) and the UE stream ran 17.7 Hz; without occluders the app holds 70-72 fps, the UE stream runs
  23.5-24.7 Hz, GPU App 11.1-11.2 ms (< 13.9 ms), rcpu 3.7-4.7 ms.
- occluder data: 8.6M tris / 1884 instances (4.57M Potboy + 3.84M Monster + 0.19M persistent).

switch to turn it off: `--occ-exact` (full occluders) or `--occ-max-tris=N` (capped occluders, see RC-05); both verified
present in `UEGlobals.occ_culling_off`.
verification pending: frame diff occluders-on vs off at a fixed camera (L4 + R-geo) -> file under
`captures/parity/rc01/`.
