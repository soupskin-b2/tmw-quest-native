# RC-01 - `--hybrid` default: occlusion culling OFF
status: pending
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
