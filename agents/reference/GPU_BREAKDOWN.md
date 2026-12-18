# GPU breakdown at sp100 + foveation 2 (hybrid app alone, Potboy Valley spot 0, `--hybrid --hide-companions --no-msaa`)
Session 09, 2026-12-18 01:15-01:50. Device Quest 3, VrApi `App` median of the last 30 samples (ms), FPS, dc/tris from
TMW_QUEST_PERF (frame averages, not the TMW_DBG listing counts).

| run (captures/quest/...) | flags | App ms | FPS | dc | tris |
|---|---|---|---|---|---|
| s9_ggpu_sp100 (earlier) | baseline | 21.36 | 42-43 | 1360 | 747,864 |
| s9_ggpu2_base2 | baseline re-run (no drift) | 21.42 | 42 | 1360 | 747,864 |
| s9_ggpu_sp50 | sp50 | 13.49 | 66-67 | 1360 | 747,864 |
| s9_ggpu_sp25 | sp25 | 10.83 | 73 | 1360 | 747,864 |
| s9_ggpu_sp100_ppbyp | --debug-pp-bypass | 19.12 | 47 | | |
| s9_ggpu_sp100_novrs | --no-vrs-tonemap | 20.35 | 44 | | |
| s9_ggpu_sp100_nofog | --no-volfog --debug-no-fog | 21.41 | 42 | | |
| s9_ggpu_sp100_blacksky | --debug-black-sky | 21.39 | 42 | | |
| s9_ggpu2_noshdec | --debug-no-shadows --debug-no-decals (live hooks, applied) | 21.37 | 42 | 1360 | 747,864 |
| s9_ggpu2_notransp | --debug-hide-transp-except=__none__ (1693 instances hidden, TMW_TRHIDE) | 16.18 | 55-56 | 785 | 568,924 |
| s9_ggpu2_hdbl | --debug-hide-shader=m_double_normal_core (1781 inst hidden) | 22.53 (!) | 40 | 1045 | 685,505 |
| s9_ggpu2_hgeom | --debug-hide-shader=mesh: (6019 inst hidden = all meshes) | 4.68 | 73 | 0 | 0 |
| s9_ggpu2_idrender | --debug-id-render (unshaded flat colours, post/fog/AA off) | 10.56 | 72 (GPU% .87) | 1360 | 747,864 |
| s9_ggpu2_id_hgeom | --debug-id-render + --debug-hide-shader=mesh: (floor without post) | 2.73 | 72 (GPU% .28) | 0 | 0 |
| s9_ggpu2_id_sp25 | --debug-id-render at sp25 | 6.50 | 72-73 (GPU% .56) | 1360 | 747,864 |

Live hooks: boot_controller.gd now honors the breakdown flags from tmw_extra_args (`_has_flag`, `_detect_arg`) and calls
`_debug_hide_pass()` once ~2 s after scene up in live mode (`TMW_LIVE_DEBUG: applying breakdown flags`, then
`TMW_DBG_HIDE: hid N instances matching ...`, `TMW_DBG_SHADERS:` listing, `TMW_TRHIDE` lines). godot_hybrid ea32ba0,
APK 01:15:00.

## Reading
- **All meshes off = 4.68 ms** (FPS 73, GPU% 0.43): sky + post + VRS tonemap + UI + swap. This is the floor with the
  current pipeline. Of it: pp-bypass saves 2.24 ms, no-vrs-tonemap 1.0 ms. Fog/sky colour 0.
- **Geometry = 21.4 - 4.68 = 16.7 ms** (1360 dc, 748k tris).
  - Resolution scaling (sp25/50/100 fit): fixed ~10.9 ms + per-pixel ~10.5 ms at sp100. With the no-geometry floor at
    4.68 ms, the fixed geometry part (vertex shading / draw calls / state) is ~6.2 ms and the fragment shading of
    geometry ~10.5 ms.
  - The "transparent heuristic" set (TMW_TRHIDE: 1693 instances = 1080 HISM MultiMeshInstance3D, 204 DecalActor quads,
    156 BP*, 113 Niagara, 70 Batch*, 59 StaticMeshActor ...: anything whose shader code mentions depth_draw_never /
    blend_add / blend_premul / ALPHA / screen or depth texture, or any non-MeshInstance3D GeometryInstance3D) costs
    **5.2 ms** and 575 draw calls / 179k tris. The `ALPHA` substring likely pulls in alpha-tested (opaque) foliage/HISM.
  - Hiding a single big opaque shader family (`m_double_normal_core`, 1781 inst, ShellHill + S_* rocks/hills) made it
    **slower** (22.5 ms): costs are not additive (occlusion/overdraw: hidden hills expose sky/other geometry). Judge any
    change by the frame time, not by summing "hidden" deltas.
- Listing (s9_ggpu2_list, TMW_DBG_SHADERS, 6021 instances / 425 unique keys): mesh-row counts are per-instance keys
  (unique param suffixes), the biggest mesh groups: S_* 3508, ShellHill 720, EdgyRockA 447, Ground 174, TreeSway 143,
  Engine 129; shader families: StandardMaterial3D 1876, m_double_normal_core 1781, 0d681e766388 1436,
  0f84e9c0e07a 525, ue_niagara_sprite 113, ue_mobile_decal_box 205, M_Groundfog 37 ...

## Open breakdown questions (next runs)
- Split the TMW_TRHIDE 5.2 ms: HISM instanced foliage vs decal quads vs Niagara sprites vs BP effects (needs a
  hide-by-node-path/class hook, e.g. `--debug-hide-node=HISM_` / `--debug-hide-class=MultiMeshInstance3D`).
- What the opaque fragment cost (10.5 ms) eats: the terrain/rock shaders (StandardMaterial3D 1876, 0d681e766388 1436,
  m_double_normal_core 1781) vs texture bandwidth vs light loops.
- Fixed geometry cost 6.2 ms: vertex count (748k tris), draw calls (1360), state changes; test hide-by-LOD / measure
  with `--debug-hide-shader=` on the biggest tri contributors.

## Decomposition (id-render runs)
- Floor without post (id-render + no geometry): 2.73 ms. Floor with post (no geometry): 4.68 ms -> post chain ~1.95 ms
  (of which VRS tonemap 1.0; pp-bypass saved 2.24 from 21.36 incl. its own geometry-side effects).
- Unshaded geometry draw (id-render minus floor-no-post): sp100 10.56-2.73 = 7.83 ms; sp25 6.50-2.73 = 3.77 ms
  -> per-pixel raster/depth part ~4.3 ms at sp100, fixed part (vertex 748k tris + 1360 dc) ~3.5 ms.
- Material fragment shading (full 21.42 - floor-with-post 4.68 - unshaded geometry 7.83): **~8.9 ms**.

| part | ms at sp100+fov2 |
|---|---|
| floor (sky/UI/swap, no post) | 2.73 |
| post chain (incl. VRS tonemap 1.0) | ~1.95 |
| geometry fixed (vertex/draw 748k tris, 1360 dc) | ~3.5 |
| geometry raster/depth at sp100 | ~4.3 |
| material fragment shading | ~8.9 |
| **total** | **21.4** (budget 13.9 at 72 Hz; target <= 12.5 for the app) |

## What this means for the optimization direction (to be designed; lossless first)
- Biggest single lever: the material fragment shaders (~8.9 ms): the reverse-engineered UE material shaders
  (StandardMaterial3D 1876 inst, m_double_normal_core 1781, 0d681e766388 1436, 0f84e9c0e07a 525, ...) - look at texture
  sample counts / light loops / normal maps; the TMW_TRHIDE set (HISM 1080 + decals 204 + Niagara 113 + BP 156 ...) is
  5.2 ms of it.
- Raster 4.3 ms + vertex/draw 3.5 ms: LOD choice (LOD0..6 chains exist), draw-call merging / instancing, overdraw.
- Post 1.95 ms (VRS tonemap 1.0) and floor 2.73 ms: last.
