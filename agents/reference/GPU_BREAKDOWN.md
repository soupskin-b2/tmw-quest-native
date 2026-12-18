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
| s9_ggpu2_fov0 | --xr-foveation=0 at sp100 | 25.01 | 36 | 1360 | 747,864 |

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

## Foveation A/B (advisor 10 probe): fov0 25.01 vs fov2 21.42 -> **fov2 saves 3.6 ms** (14%). Advisor: if fov2 saved < 2 ms the FDM
would not be on the main 3D pass; 3.6 ms >= 2 ms -> FDM is attached to the main shading pass (the VRS tonemap 1.0 ms is on top).

## Advisor 10 (Gemini Neon High, 2026-12-18, full text agents/sessions/09_.../advisor_resp10.txt) - summary
- Not one bucket: must attack floor+post (4.68 -> -1.5..-2.5), transparent+shading (~8.9 -> -4..-5), geometry fixed+raster
  (~7.8 -> -2.5..-3.5) together.
- Biggest lever: tile-memory/overdraw hygiene + confirm FDM on main pass; biggest trap: measuring opaque shaders by hiding
  meshes (hiding m_double_normal_core was slower); also grinding on fragment math while id-render is 10.56 ms.
- Order: (1) pass & floor audit (an empty unshaded stereo frame should be ~0.5-0.9 ms, not 2.73; find GMEM load/store,
  intermediate HDR resolves, FDM attachment), (2) bisect the -5.2 ms transparent heuristic set (HISM foliage vs decals
  vs Niagara vs M_Groundfog vs BP*/batches; decals off = 0 so foliage/fog/BP or a hint_screen/depth_texture pass
  break dominate), (3) top-4 shader families in-place (m_double_normal_core, 0d681e766388, 0f84e9c0e07a,
  StandardMaterial3D): dead-code/sample dedup + ASTC bandwidth first, FP16 mediump later (lossy), (4) geometry fixed:
  LOD calibration (ue_lod.gd vs UE PCVR PreviousLODLevel), HISM chunk merge (1360 -> 500-600 dc), cheap 5-15k-tri proxy
  occluders (<0.3 ms CPU) instead of 9.25M-tri TMW_OCC_EXACT (4 ms CPU).
- Shader pass structure: in-app `--override-shader-family <name>` (replace fragment body with flat colour keeping
  depth_draw/cull/ALPHA_SCISSOR) for interleaved A/B per family; static audit: .gdshader scan (sample count, dup UVs,
  hint_screen/depth_texture, discard, cull_disabled, unused BRDF features, constant-branch uniforms); offline SPIR-V ->
  Mesa ir3 register/wave audit on Linux VM; ASTC + mips, AF <= 2-4x; vertex hoisting; specialize constant branches;
  FP16 conservative lossy only with review cards.
- Checks: FDM on main pass (done: fov saves 3.6 ms), GMEM subpass/resolve (fusion of tonemap into subpass, depth storeOp
  DONT_CARE), render-pass breaks from hint_screen_texture/hint_depth_texture, depth prepass A/B + LRZ (draw solid opaque
  front-to-back before ALPHA_SCISSOR foliage), HISM/draw calls, LOD calibration, proxy occluders, texture format dump.
- 6 upfront probes (before optimizing): (1) render-pass table (RenderDoc Meta Quest fork / in-engine pass timestamps),
  (2) foveation A/B (done: 3.6 ms), (3) 4-way split of the transparent set, (4) in-place shader family cost table,
  (5) depth prepass A/B + VRAM-by-format dump, (6) ue_lod.gd audit (active LOD index, triangle-area histogram vs UE).
- Gates: interleaved base->candidate->base, locked gpuLevel, median over >=300 frames; lossless keep if >= 0.25 ms or
  >= 50 MB with parity green; lossy needs >= 0.5 ms or >= 100 MB + card; reject any GPU win that pushes proc_ms > 11.5 ms
  or increases native heap/GFX PSS.
- Swarm: deterministic offline audits only (gdshader static/ir3 audit CSV, texture/VRAM format/mip audit, scene-dump
  draw-call/LOD analyzer, bulk mechanical shader cleanups after one proven transform, proxy-occluder baker); one
  mechanical transform per PR; Windows GHA CI gate (headless import + numeric/frame parity diff); real hardware sign-off
  on Quest by us; never open-ended tuning or visual sign-off.

## Probe 2: 4-way split of the "transparent heuristic" -5.2 ms set (new hook `--debug-hide-node=<substr>` by node path, APK 02:39)
| run | hide filter | hid inst | App ms | dc | tris | delta |
|---|---|---|---|---|---|---|
| s9_ggpu2_base2 | - | - | 21.42 | 1360 | 747,864 | - |
| s9_ggpu2_hHISM | --debug-hide-node=HISM_ | 3744 | 21.09 | 957 | 624,180 | -0.33 |
| s9_ggpu2_hNiaFog | --debug-hide-node=Niagara --debug-hide-shader=M_Groundfog,M_Firegroundfog | 165 | 20.38 | 1324 | 728,598 | -1.04 |
| s9_ggpu2_hBPbatch | --debug-hide-node=BP_Groundfog,Batch_,StaticMeshActor | 1279 | 17.99 | 756 | 545,049 | -3.43 |
| s9_ggpu2_hBPgf | --debug-hide-node=BP_Groundfog | 28 | 21.34 | 1346 | 747,836 | -0.08 |
| s9_ggpu2_hBatch | --debug-hide-node=Batch_ | 70 | 21.07 | 1310 | 730,898 | -0.35 |
| s9_ggpu2_hSMA | --debug-hide-node=StaticMeshActor | 1247 | 18.03 | 774 | 547,005 | -3.39 |

Reading: the -5.2 ms transparent-heuristic saving is mostly **StaticMeshActor* nodes (-3.4 ms, 1247 inst, ~550 dc, ~200k
tris)** - the non-instanced static mesh components (almost all of them, not only the 59 flagged transparent by the
heuristic). Niagara sprites + groundfog shaders -1.0 ms; HISM instanced meshes only -0.3 ms (hiding all 3744);
Batch_ -0.35; BP_Groundfog meshes 0. Sum roughly = the -5.2 ms set. Next: which shader families do the StaticMeshActor
nodes use (in-place `--override-shader=` runs) and why do they cost so much (draw calls? alpha? shading?).

## Probe 4 (in-place shader family, first results, `--override-shader=<family>` = flat unshaded StandardMaterial3D on the
## matching surfaces, geometry/depth/draw order kept; APK 02:39)
| run | override | surfaces | App ms | delta |
|---|---|---|---|---|
| s9_ggpu2_ovr_dbl | m_double_normal_core | 159 | 20.86 | -0.56 |
| s9_ggpu2_ovr_0d6 | 0d681e766388 | 16 | 21.37 | -0.05 |
CAVEAT: the override loop only handles MeshInstance3D; MultiMeshInstance3D (HISM, 3744 nodes) surfaces are not overridden,
so families that live mostly in HISM multimeshes (0d681e766388 = S_EdgyRockA etc.) are under-covered (16 surfaces only).
Fix: extend the override to MultiMeshInstance3D (material_override) in the next APK build before trusting these two.

## Probe 4 continued (in-place shader family overrides, APK 03:07 + 03:18; baseline 21.42 ms)
| run | override | surfaces | App ms | delta |
|---|---|---|---|---|
| s9_ggpu2_ovr_0d6b | 0d681e766388 (MultiMesh now covered) | 1436 | 21.41 | 0.00 |
| s9_ggpu2_ovr_cb | lwlwlwswlclclc (all generated "cb" families) | 3197 | 18.31 | **-3.11** |
| s9_ggpu2_ovr_std | StandardMaterial3D (BaseMaterial3D) | 322 | 21.38 | -0.04 |
| s9_ggpu2_ovr_all | .gdshader (ALL ShaderMaterial surfaces, post kept) | 5486 | 14.64 | **-6.78** |
Also: s9_ggpu2_hSMA2 (--debug-hide-node=StaticMeshActor with TMW_DBG_NODEFAM): the -3.4 ms StaticMeshActor group
(1247 inst) is fragmented over many small generated families: S_MossMolgrimCave 107, Ground_Green* 142, S_BlobRock 51,
S_RedPaperRoad 49, S_Mushroom 46, S_grass 40, S_Tree_M 63, Stalactite 26, WhiteClayRock 26, WallBlueBook 25 ... (all
"..._lw*.gdshader::tmw_cb_NN" generated materials, mostly LOD1..LOD5 meshes).

Revised decomposition at sp100+fov2 (in-place numbers):
| part | ms |
|---|---|
| floor (no geometry, no post) | 2.73 |
| post (pp-bypass 2.3 incl VRS tonemap 1.0) | ~2.0 |
| geometry fixed (748k tris, 1360 dc) | ~3.5 |
| geometry raster unshaded at sp100 | ~4.3 |
| material fragment shading (all -> flat: -6.78) | ~6.8: lwlwlwswlclclc families 3.1, m_double_normal_core 0.56, StandardMaterial3D 0.04, rest ~3.1 (other generated families, Niagara/decals/groundfog, Ground/TreeSway) |
| fog / misc remaining | ~2.0 |
| total | 21.4 |

## Probe 6: --debug-geo-census at sp100 (TMW_GEO lines, captures/quest/s9_ggpu2_census)
- In frustum: 6,255,486 LOD0 tris / 13991 inst / 1810 surfaces; frustum-culled 4.92M. By kind: hism 5,201,540 (12908
  chunks), mesh 970,514, landscape 83,432. Per-instance frustum-outside (inside multimesh frusta): 4803 inst 174k LOD0 tris
  (3.3%). Actual drawn tris in TMW_QUEST_PERF = 747,864 -> the LOD selection cuts 6.26M -> 0.75M (~12%).
- Biggest: hism S_ShellHill_01 2,803,788 LOD0 tris / 702 inst / 280 surf; S_EdgyRockD_01 1,547,700 / 350; Ground_Green_6K_Half
  370,448 / 104; ShellHill_GR_LOD2 123,024; S_Mushroom_01_LOD1 78,936 / 132 inst (also S_Mushroom_01 LOD0 43,056 / 36);
  T_CoffeDrawer_01 63,288 / 12; S_SpikeyMountain_02 60,320; TreeSway-003_LOD4 56,445 / 71; S_MatchBox_B 46,404 / 3 inst.
- Census written to /data/data/com.local.tmwhybrid/files/tmw_geo_ids.txt (3322 ids).
- Open: compare ue_lod.gd decisions against UE PCVR PreviousLODLevel (advisor probe 6); check the huge per-instance LOD0
  lists above (S_ShellHill_01 702 inst at LOD0 4k tris each? - drawn 748k total says LODs are usually picked).
- Remaining advisor probes: depth-prepass A/B (no hook yet; Godot default unknown from project.godot - would need a
  code toggle + APK rebuild), VRAM-by-format dump (texture formats/mips), render-pass table (RenderDoc Quest fork /
  in-engine pass timestamps - not attempted yet).

## Static shader audit (first cut, agents/reference/GDSHADER_AUDIT.csv; join of TMW_DBG_SHADERS listing counts and gdshader sources)
- Instances by texture() sample count: 10 samples 3218 inst, 0 samples 2005, 9 -> 242, 6 -> 213, 5 -> 125, 4 -> 99,
  11 -> 30, 12 -> 16, 13 -> 7, 14 -> 4.
- The generated families (~560-820 lines, 7 sampler uniforms, 10 texture() calls, constants/uniforms, no loops):
  0d681e766388 1436, 0f84e9c0e07a 525, 33f9f9cf482a 240, 389ad4f33e8f 214, 5cfb61471ccc 204, 5601d18d0a61 143,
  c29fdccb5adc 109, e89b2ae25ea3 106, 86e3ead47dda 70, 335802bd2945 41 ... -> these are the -3.1 ms in-place group.
  m_double_normal_core 1781 inst: 67 lines, 0 texture() -> only -0.56 ms. StandardMaterial3D 1876 inst: -0.04 ms.
  ue_mobile_decal_box 205: 6 samples + hint_screen_texture? (1 hint flag) + discard; M_Groundfog 37: 5 samples + hint;
  ue_niagara_sprite 113: 0 samples, 2 discard, cull_disabled.
- Note: hint_screen_texture/hint_depth_texture appear in 26 gdshader files (decal box, M_Groundfog, easy_fog, postprocess
  shaders, some gen sprites) - the advisor's "render-pass break" check candidate list.

## Probe 5b: VRAM-by-format (offline dump of godot_hybrid/project/.godot/imported/*.ctex headers; GST2 -> w/h/datfmt/mips/fmt)
All format variants exist in the import cache; the device PCK uses the ETC2 set (sum 1.76 GB ~= vram_mb 1704 in the perf line):
| format | files | MB | note |
|---|---|---|---|
| ETC2_RGB8 | 1307 | 896 | base colour (4 bpp) |
| ETC2_RGB8A1? / ETC2_RGBA8 | 100 | 114 | |
| ETC2_RG11 (normal maps) | 650 | 753 | 8 bpp normals - biggest single chunk after colour |
| RGB8 / RGBA8 (uncompressed) | 88 / 1131 | 363 / 1337 | desktop/fallback variants in the cache (not the device set) |
| ASTC_4x4 (142 files) | 142 | 1308 | variant exists in the cache (not used by the device PCK unless flagged) |
| BPTC_RGBA / DXT1 / DXT5 / RGTC_RG (desktop variants) | same counts as ETC2 | | |
Sizes: 1024^2 x3740, 4096^2 x177, 2048^2 x181, 512^2 x414 ...; 280 files without mipmaps.
Notes: device textures are ETC2 (not ASTC); 650 RG11 normal maps = 753 MB (candidate: repack normals, but lossy); 177 4096^2
textures exist (>=4096 in cache: RGBA8 1000 MB, ASTC 868, RGB8 239) - check whether any are on the device path.

Swarm task specs (offline audits T1-T4 + CI gate): agents/reference/SWARM_TASKS_GPU.md

## Render-pass table (code + measurement view; NOT a GPU capture - RenderDoc Quest fork still to do)
Known from ue5_postprocess_compositor.gd / render_forward_mobile.cpp / measurements:
- Scene: Godot mobile renderer (Vulkan, multiview stereo 1680x1760x2, RGBA16F HDR scene buffer). No depth prepass exists in
  the fork's mobile renderer (render_forward_mobile.cpp has no depth_pre_pass path; only Forward+ uses the setting).
  Opaque geometry drawn in forward pass; PRE_OPAQUE scissored full-screen light-function (ue_light_function.gd) and
  DBuffer decal pass (ue_dbuffer.gd) exist as separate steps after the depth prepass comment (mobile: after opaque
  depth is there). Transparent pass after opaque.
- CompositorEffect (ue5_postprocess_compositor.gd, _render_callback ~1515-1993): bloom chain (half-res prefilter frag +
  down/up blur levels, per-eye or multiview MRT), optional TAA, fused post (tonemap + vignette blur + encode) written to
  the swapchain RT through _fused_post/_direct_rt_view; multiview VRS/FDM tonemap pass (1.0 ms measured with
  --no-vrs-tonemap) rendered directly into the OpenXR swapchain image (direct-RT, "Surface 4 foveated" comment);
  mobile_bridge paths (_mobile_copy_in/_mobile_blit_out) used when direct RT is not available.
- Measured costs: post total ~2.0-2.3 ms (pp-bypass 19.12 vs 21.42; no-vrs-tonemap 20.35 = -1.0); fog flags 0;
  shadows+decals off 0; foveation 0 vs 2: 25.01 vs 21.42 (FDM on main pass).
Not yet known (needs a GPU capture / in-engine timestamps): loadOp/storeOp per attachment, whether the HDR scene buffer
is resolved to LPDDR5 between passes (GMEM subpass question), exact per-pass ms for bloom/TAA/tonemap/light-function.

## Own timestamps (Godot GPU profiler + RenderingDevice.capture_timestamp labels; no RenderDoc needed)
The app is exported with `--gpu-profile` (Godot's built-in GPU profiler prints "GPU PROFILE (total X ms)" every ~1 s with
per-scope GPU ms). Labels added in ue5_postprocess_compositor.gd _render_callback (godot_hybrid f9939d4 + f20f35a):
TMW_post_begin (start of the compositor effect), TMW_after_mvbloom (before the per-view loop), TMW_after_views (before
the mv VRS tonemap block), TMW_after_half (after the half-res tonemap draw), TMW_after_vb (after the two separable vb
draws), TMW_post_end (end of the effect). Time between two consecutive timestamps is reported under the first name.
Measured at sp100+fov2 (s9_prof1/prof2, App 21.4 ms unchanged):
| stage (GPU PROFILE) | ms |
|---|---|
| Prepare Render Frame | 0.03 |
| Setup 3D Scene | 0.03 |
| Render Opaque + Transparent (engine mobile renderer scene: all geometry/materials/lights/decals) | **19.98** |
| TMW_post_begin (compositor setup + mv bloom chain + half-res bloom/fused pre-things) | 0.70 |
| TMW_after_views (half-res tonemap draw) | 0.05 |
| TMW_after_half (2 separable vignette-blur draws) | 0.05 |
| TMW_after_vb -> TMW_post_end (fused multiview VRS/FDM tonemap draw: scene HDR + bloom + vb + depth + hfog -> swapchain) | **3.03** |
| total (GPU PROFILE) | 24.4 |
So the post chain is ~3.8 ms, not ~2 ms: the fused VRS tonemap draw alone is 3.03 ms (the earlier --no-vrs-tonemap delta of
1.0 ms was only the VRS-vs-non-VRS difference because the non-VRS path does an equivalent tonemap in the per-view loop).
"Render Opaque + Transparent" (19.98 ms) has no finer engine timestamps (mobile renderer has only the RT-level scope);
splitting it needs engine-side labels (C++ fork change / rebuild) or the A/B experiments already done.

## Fused mv VRS tonemap draw decomposition (3.03 ms at sp100+fov2; compile-time A/B defines in ue5_tonemap_hdr.glslfrag)
A/B flags added in ue5_postprocess_compositor.gd (godot_hybrid 19de0e2, 3324c61, 36da0ed, 3f1efb5, + mediump/vbpow/fix):
| variant | TMW_after_vb (fused tonemap draw) ms | delta | VrApi App ms |
|---|---:|---:|---:|
| base | 3.03 | | 21.42 |
| --tm-nohfog (hfog block removed) | 1.92 | -1.11 | 20.43 |
| --tm-hfog-fast (always bilinear hfog; slow branch dead) | 1.99 | -1.04 | 20.54 |
| --tm-hfog-gather (1 textureGather instead of 4 texelFetch for the depth test) | 3.06 | 0 | 21.46 |
| --tm-hfog-nodepth (slow branch uses dmax instead of fetching full-res depth) | 2.57 | -0.46 | 20.98 |
| --tm-hfog-mp (mediump weight math in the slow branch) | 2.60 | -0.43 | 21.05 |
| --tm-nolut (LUT sample -> lin*1.05) | 2.80 | -0.23 | 21.22 |
| --tm-noblur (no periphery blur composite) | 2.79 | -0.24 | 21.23 |
| --tm-nodither (tri=0) | 2.88 | -0.15 | 21.34 |
| --tm-novbpow (skip display-linearization pow block) | 2.91 | -0.12 | 21.40 |
Breakdown: hfog bilateral slow branch ~1.04 ms (full-res depth texelFetch ~0.46 + weight math/4 hfog fetches ~0.58; mediump
saves 0.43), hfog fast bilinear sample 0.07, LUT 0.23, vb composite 0.24, vb pow 0.12, dither ~0.15, remainder ~1.2-1.4
(scene R11G11B10F fetch 4B/px + bloom sample + tonemap math + RGBA8 write: bandwidth). textureGather gave nothing on Adreno.
--tm-hfog-mp is a conservative-lossy candidate win (-0.43 ms tonemap, -0.37 ms App) that still needs a quest-snap pixel diff.

### Tonemap result: hfog mediump weights (scaled depth) now Android default (godot_hybrid, APK 07:0x)
- First --tm-hfog-mp version (raw mediump) broke precision: reversed-Z depth ~2e-6 (sky) is an fp16 denormal and
  1/d ~ 4.5e5 overflows fp16 -> quest-snap diff vs base: meanabs 0.625, >8: 73,669 px, max 189 (worse than run-to-run noise).
- Fix: scale depth by 4096 before the mediump weight math (s_hi = d_hi*4096, inv_d = 1/max(s_hi,1e-3), e = |d*4096 - s_hi|*inv_d;
  d_hi kept highp for the 0.90/1.12 comparisons). After: quest-snap diff vs base: meanabs 0.094, >8: 4,126 px, max 128.
- Noise control (two separate base runs, same flags): meanabs 0.222, >8: 14,642 px, max 163 -> the mediump change is closer
  to base than the run-to-run scene animation noise (app-alone scene is not fully static between runs).
- Default-on-Android with --no-tm-hfog-mp opt-out (godot_hybrid commit after 70d948f). Verified plain sp100+fov2 run:
  App 21.42 -> 21.01 ms (min 20.90), fused tonemap draw 3.03 -> 2.60 ms, dc/tris unchanged, 0 shader parse errors.
- Remaining tonemap cost (2.60): hfog slow branch ~0.61 (full-res depth fetch 0.46 + math 0.15), hfog fast 0.07, LUT 0.23,
  vb composite 0.24, vb pow 0.12, dither 0.15, rest ~1.15 (scene fetch + bloom + math + write, bandwidth).

### hfog-mp black-dot artifact and fix (godot_hybrid fix commit after the default switch; run s9_snap_mp3)
- User spotted black spots on some edges in the mp2 capture. Cause: the rejection factor 1e-5 and the weight-sum floor
  1e-6 are fp16 subnormals; when all four bilateral weights are rejected and wsum is flushed to 0, max(wsum, 1e-6) is 0
  -> 0/0 -> NaN fog -> black pixel. Detector: base brightness > 8 and candidate < 3 -> 339 px in mp2, 0 in base-vs-base2
  control, 0 in mp3.
- Fix: fp16-normal 1e-4 in the MP path for both the rejection factor and the wsum floor. After fix (mp3 = default):
  base vs mp3 meanabs 0.128, >8: 5,603 px, darker-by->15: 839, brighter-by->15: 784 (noise control base vs base2:
  0.222, 14,642, 2,620 / 2,242). No black pixels remain; remaining diffs are small edge weight rounding (fp16 weights).
- Pictures: .oak/tmp/temp9/vis/{montage,diff_base_vs_mp2_x8,diff_base_vs_mp3?,crop_mp2,crop_mp3}.png
  (crop box x 630-840, y 660-880, 3x zoom: base | variant | control diff x8 | variant diff x8).
- App time unchanged by the fix: s9_snap_mp3 App 20.98 ms, fused tonemap 2.58 ms.

## Session 09 (12-18 ~07:40-08:40): generated-material math, attribution, tonemap 1-tap

All app-alone, sp100 + foveation 2, `--no-msaa`, Potboy Valley (spot 0), `h1_coexist.sh`, ggpu_sum App med ms unless
noted. Baseline at the start of this stretch: App ~21.0 (20.98-21.03), Render Opaque + Transparent 19.98, TMW_after_vb
(fused tonemap) 2.58, dc 1360, tris 747,864. Noise of a repeat base run: ~±0.15 ms App, ±0.05 tonemap.

### Generated material section = 4.2 ms, of which textures only 0.70
| run tag | flag | App med | Render Opaque+Transp | delta |
|---|---|---:|---:|---:|
| s9_f_striptex | --debug-strip-mat-tex (material-section texture() -> grey, math kept) | 20.31 | 19.26 | -0.70 |
| s9_f_stripmat | --debug-strip-mat (whole translated material section removed; lighting/fog/indirect kept) | 16.82 | 15.34 | -4.2 |
=> material-section MATH ~3.5 ms across all gen families; it is the biggest identified lump in the scene.

Sub-parts tested and found ~free:
| flag | what it removes | App med | note |
|---|---|---:|---|
| --no-rvt-height-skip | RVT-direct height gate: t25 height fetch, dFdx/dFdy x4, branch, textureGrad | 21.17 | ~0 |
| --debug-strip-vs | vertex basis: ue_local_vf_basis(MODEL_MATRIX)^T -> mat3, drop sign(determinant) | 20.91 | ~-0.1 (vertex not the bottleneck) |
| --mat-fp16 (declarations only) | mediump rf*/r2.. + vec4/float locals in the material section | 21.14 | no gain; quest-snap diff meanabs 1.077, >15 107,654 px vs control 0.296 / 14,687 |
| --mat-fp16 (+ #define TMW_MAT_FP16: mediump ue_dmax/dmin/fmul/dsat helpers in ue_gen_common.gdshaderinc) | as above + helpers FP16 | 21.02 | no gain; diff meanabs 1.107, >15 98,845 px; snapshot differs from the first variant (meanabs 0.384) so the helpers did take effect |
=> FP16/mediump is NOT the limiter of the material math on Adreno 740 (throughput or precision of the ALU path does
not change the time). Both --mat-fp16 variants stay opt-in EXPERIMENT flags only, never default (lossy, no win).

### Remaining "ovr_all" -6.78 ms attributed with in-place --override-shader (flat unshaded, post kept)
| overridden | surfaces | App med | delta |
|---|---:|---:|---:|
| lwlwlwswlclclc (all gen families with that suffix) | 3197 | 18.31 (earlier run) | -3.11 |
| m_double_normal_core | 159 | 20.86 (earlier run) | -0.56 |
| other gen families (0f84e9c0e07a, 5cfb61471ccc, f422ac4def71, ... 17 ids) s9_f_ovr_gen2 | 1202 | 20.32 | -0.70 |
| ue_niagara_sprite s9_f_ovr_spec (113 = niagara only; decal box/fog/landscape names did not match at tick 6) | 113 | 20.89 | -0.10 |
| StandardMaterial3D | 322 | 21.38 (earlier run) | -0.04 |
Sum ~4.5 of 6.78. Left ~2.3 ms sits in .gdshader surfaces the tick-6 override did not reach (M_Groundfog /
M_Firegroundfog / M_BP_EasyFog_* / land_* / flame_halo): hiding them (`--debug-hide-shader=...` + Niagara nodes,
hNiaFog earlier) gave -1.04. NB the --override-shader/--debug-hide pass runs once at _live_debug_ticks == 6, so
nodes streamed in later are not covered.

### Tonemap: single nearest-depth hfog texel in the bilateral edge branch (TMW_HFOG_1TAP)
ue5_tonemap_hdr.glslfrag: in the slow (depth-discontinuity) branch, after the full-res depth fetch d_hi, pick the
one of the 4 quarter-res hfog texels whose depth is closest to d_hi and texelFetch only that one (no 4-tap bilateral
weights, no 3 extra RGBA16F fetches). d_hi stays the full-res depth so silhouettes keep native-res selection.
- A/B (same session, interleaved): base s9_base_after App med 21.03, TMW_after_vb 2.59-2.63; candidate s9_tm_1tap
  App med 20.84 (min 20.78), TMW_after_vb 2.40-2.44 => -0.19 ms App / -0.17 ms tonemap.
- Parity (quest-snap left eye, sp100, frame ~45): base mp3 vs 1tap: mean 0.607 max-chan, px>15 8,526, px>30 1,036,
  max 166, black px 0; run-to-run control base vs base2: mean 0.544, px>15 7,892, px>30 754. Same worst tile (280,400).
  Visual crop vis/d_1tap_worstcrop.png: silhouette edge fog only, no block seams in the crop.
- Shipped as Android default with opt-out --no-tm-hfog-1tap; verified default build (s9_tm_1tap_def): App med 20.87,
  TMW_after_vb 2.37-2.43, 0 parse errors.
- Also added (MP path, not the 1-tap path): safety clamp e = min(e, 16.0) before e*e*144 so fp16 cannot overflow to
  +inf on near-foreground vs sky edges; and the fp16-normal 1e-4 rejection/floor constants were already in.
- Variants of the slow branch for reference: base 4-tap bilateral + full-res depth; --tm-hfog-nodepth (-0.46, lossy,
  snaps edges to dmax); --tm-hfog-mp (-0.43, shipped); --tm-hfog-fast (-1.04, always bilinear, lossy).

### Transparent-pass attribution and decal / EasyFog wins (session 09, 09:30-11:30, sp100+fov2 app alone)

Baseline 20.87-21.03 ms App; `--debug-hide-node=` family hides (dc/tris from the perf line):

| hidden | App med | delta | dc / tris drop |
|---|---:|---:|---:|
| DecalActor (204 nodes, ~9 dc in view) | 19.12 | -1.85 | -9 dc, -108 tris |
| BP_EasyFog (78 nodes, 53 dc, 6.7k tris; quarter-res halfres-fog layer 1<<7) | 19.96 | -1.0 | -53, -6676 |
| Batch_StaticMeshActor (exact-mode MultiMesh batches) | 20.55 | -0.4 | -46, -15038 |
| Niagara emitters | 20.61 | -0.35 | -3, -19200 |
| BP_Groundfog planes (full-res ADI transparent subpass) | 20.79 | -0.2 | -14, -28 |
| BP_FakeVolumetricSphere | 20.77 | -0.2 | -15, -406 |
| FlameHalo | 20.84 | -0.1 | 0, 0 |

Decal box shader (`ue_mobile_decal_box.gdshader`) cost split (`--decal-diag=`, base s9_d_base 20.87):
nolights 20.23 (-0.64); nosh 20.37 (-0.50, reproduced); noskyspec 20.81 (-0.06); nospec 20.90 (0); nofog 20.74 (-0.13);
bare 19.55 (-1.32); hide 19.12 (-1.75).
- Shipped: per-decal SkyLight SH ambient (level_fx.gd `_decal_sh_ambient`, instance uniform `decal_amb`,
  `TMW_DEC_FAST_AMB`, Android default, opt-out `--no-decal-fast-amb`): 20.87 -> 20.40 (-0.47). quest-snap vs old
  shader: meanabs 0.259, px>15 7,444, 0 black px.
- Shipped: dynamic light-loop trip count (`TMW_DEC_DYN_LOOP`, `decal_amb.w` = light count of the decal; opt-out
  `--no-decal-dynloop`), identical math: 20.40 -> 19.98 (-0.42). `--decal-max-lights=2/1` gave nothing (20.43/20.43):
  the loop's cost is code size / register pressure from the constant 4x unroll, not the iteration count.
- Not adopted: skylight cubemap specular skip (-0.06), decal height fog skip (-0.13).

EasyFog (`--easyfog-diag=`, base 20.40): nolight 20.38 (0); nononoise 20.43 (0); nonormal 20.40 (0); noind 19.99
(-0.41); diffonly 20.36 (0 - TMW_NO_SKY_SPEC is already defined for EasyFog, so indirect == SH diffuse only);
bare 19.95 (-0.45); hide 19.96 (-1.0). Bulk of the EasyFog cost is fill/blending of the stacked cards + the per-pixel
SH diffuse.
- Shipped: per-vertex SkyLight SH ambient for the one-sided EasyFog shader (`TMW_EF_AMB_VS`, Android default, opt-out
  `--no-easyfog-ambvs`): 19.94 -> 19.67 (-0.27). quest-snap vs default: meanabs 0.237, px>15 8,454 (control 0.296 /
  14,687). `v_model_det_sign` varying moved from the shared inc to the two-sided shader (OneSided is at the 28-varying
  limit; first attempt with an extra varying failed to parse: "29 used, maximum supported is 28").
- TMW_HALFRES_FOG_Q6 cannot be tested via flag file: tmw_asset_mount.gd deletes it at startup (legacy Q6 removed:
  it caused 6x6 foliage fog halos).

### Light/fog/indirect flags, LOD, sort, occlusion (session 09, 11:40-12:40, sp100+fov2 app alone)

Gen-shader DIAG flags (base 19.67 = s9_e_def3 default build):
| flag | App med | note |
|---|---:|---|
| --debug-strip-ue-light | 21.81 | +2.1 SLOWER (removing code shifts Adreno scheduling) |
| --debug-strip-indirect | 22.70 | +3.0 SLOWER |
| --debug-strip-fog | 19.88 | +0.2 |
| --debug-light-simple | 19.65 | 0 |
| --debug-light-nospec | 19.63 | 0 |
| --debug-light-prefetch | 19.63 | 0 |
=> gen-shader light/fog/indirect math is not a cost lever and code removal is non-monotonic on Adreno 740.

Other flags: TMW_LRZ_SORT (user:// file; sort_by_lrz_and_key: non-discard first + 2 m near-depth buckets) 19.55
(-0.12, noise level). --godot-lod-px=4 20.52 (no gain; tris 851k vs 748k). --no-godot-lod 32.95 (tris 3.78M vs 748k:
the Godot index-only LODs already cut 80% of triangles).

Occlusion culling (`--occ-exact`, Godot HZB culler + ArrayOccluder3D occluders): App med 16.34 (56 fps), dc 452
(vs 1360), tris 363,385 (vs 747,864): **-3.33 ms GPU**; rcpu_ms 3.49 -> 6.51 (+3.0 ms render CPU). Occluder sets:
Persistent 4 inst/30k tris (13 ms build), Spark 19/164k (39 ms), Potboy Valley 1111 inst/4.57M tris (618 ms),
Monster Encounter 773/3.84M (681 ms). Setup: rays per thread 1024 x 6 threads (viewport_set_occlusion_rays_per_thread).
Godot's culler builds an HZ buffer sized from rays*threads, renders the occluder meshes into it depth-only and tests
every instance AABB against the HZ mips (fork renderer_scene_occlusion_cull.cpp: tmw slab test, 512-sample limit).

### Occlusion culling back ON by default (session 09, 12-18 ~13:00-13:45)

Measured with exact occluders at sp100+fov2 (app alone, Potboy Valley):
| run | rays/thread | App med | fps | dc | tris | rcpu_ms |
|---|---:|---:|---:|---:|---:|---:|
| default before (no culling) | - | 19.67 | 45-46 | 1360 | 747,864 | 3.49 |
| --occ-exact | 1024 | 16.34 | 55-56 | 452 | 363,385 | 6.51 |
| --occ-exact --occ-rays=512 | 512 | 16.51 | 54-55 | 472 | 367,689 | 4.21 |
| --occ-exact --occ-rays=256 | 256 | 16.57 | 54 | 472 | 367,623 | 5.48 |
| --occ-exact --occ-rays=128 | 128 | 16.51 | 55 | 471 | 367,563 | 4.18 |
| --no-occ-exact --occ-max-tris=5M (simplified sublevel occluder only) | 1024 | (fps 48) | 48 | 1149 | 618,056 | 5.48 |

Shipped: `UEGlobals.occ_culling_off()` now leaves culling ON for --hybrid on Android (opt-out `--no-occlusion-culling`),
`s9_occ_def` default build: App med 16.58 / fps 54 / dc 472 / tris 367,689 / rcpu 5.03; `s9_occ_def2` 16.52 / 55.
OCCTENE: occluder builds at load: Persistent 4 inst/30k tris 12 ms, Spark 19/164k 41 ms, Potboy Valley 1111 inst/4.57M
tris 600 ms, Monster Encounter 773 inst/3.84M 656 ms; rays 512 x 6 threads printed as `TMW_OCC: rays per thread 512`.
Parity: quest-snap occ-on vs pre-occlusion snapshot: meanabs 0.770, px>15 36,890, px>30 2,679; same-build run-to-run
control: 0.387 / 18,297 / 1,346; the >30 differences sit in the same fog/tree-silhouette cells as the control noise
(no coherent missing geometry). RC-01 needs a re-check in the L4 harness.
Queues: coexist UE+app run attempts (s9_co_occ512/b) did not get UE state frames: the UE exporter stopped at
"waiting for GameEngine: objs=29659" before the 171 s window ended (host app had a 200 s start due to a lingering
permission dialog from another app; also learned that a /sdcard argv passed to bash.exe by QuestQueue gets MSYS
path-converted, so qpull.sh takes bare names).

### Audit of default-on lossy flags with occlusion ON (session 09, 12-18 ~13:45-14:00, sp100+fov2, PV)

Default build now: App 16.55-16.58 ms (s9_occ_def 16.58, s9_occ_def2 16.52). One flag added per run:

| run | flag | App med | vs default |
|---|---|---:|---:|
| s9_a_nolightfp16 | --no-light-fp16 | 16.95 | +0.40 (default still helps) |
| s9_a_nofp16v | --no-fp16-varyings | 16.69 | +0.13 (weak) |
| s9_a_nogdfv | --no-gdf-vertex | 16.55 | 0 |
| s9_a_nopostfp16 | --no-post-fp16 | 16.58 | 0 |
| s9_a_nofastspec | --no-fast-sphere-spec | 16.60 | 0 |
| s9_a_nofastef | --no-fast-easyfog | 16.52 | 0 |

=> L-15 (gdf-vertex), L-06/-post-fp16 (TMW_POST_FP16), L-05 (fast-sphere-spec), L-09 (fast-easyfog) show no measurable
gain any more at sp100 PV with occlusion on: candidates to drop from the lossy list after a re-test in Monster
Encounter (keep for now). All six opt-out flags verified present in the code.
Coexist note: the sp100 + UE attempts died in a VR system restart at 13:18:30 (ocms/horizon/systemui/keepalive/
app.amphora and the Godot app all "has died" within 1 s, VrApi Free=683-708 MB just before) - memory/VR-shell
instability when UE loads next to the sp100 app; coexist re-test needs memory headroom.

### Attribution with occlusion ON + clean GPU profile (session 09, 12-18 14:05-14:45; default App 16.5-16.6, dc 472)

`--gpu-profile` (s9_prof, app alone default build): GPU PROFILE (total 18.5-19.7): Render Opaque + Transparent
15.15-15.20, TMW_post_begin 0.66-0.75, TMW_after_views 0.05, TMW_after_half 0.05, TMW_after_vb 2.37-2.42; App 16.50.

hide-node (`--debug-hide-node=`) with occlusion ON (default 16.55):
| hidden | App med | delta | dc |
|---|---:|---:|---:|
| StaticMeshActor | 14.56 | -1.99 | 395 |
| DecalActor | 15.72 | -0.83 | 463 |
| HISM_BaseClass | 15.98 | -0.57 | 381 |
| BP_EasyFog | 16.07 | -0.48 | 429 |
| Batch_StaticMeshActor | 16.07 | -0.48 | 458 |
| Niagara | 16.30 | -0.25 | 469 |
| BP_FakeVolumetricSphere | 16.46 | -0.09 | 462 |
| BP_Groundfog | 16.48 | -0.07 | 472 |
| FlameHalo | 16.49 | -0.06 | 468 |

Other: `--tm-hfog-nodepth` 16.48 (0); `--occ-exact --occ-max-tris=1000000` 17.11 (dc 604, tris 385k, mem static 699.1
vs 737.4 = -38 MB: cap applies per sublevel and the view regressed) -> not useful.

### Simplified occluders (--occ-simp-tris, Android default 400) -> memory win (session 09, 12-18 ~14:45-15:05)

Occlusion culling cost RAM: at sp100 the app PSS was 4.26 GB with exact occluders vs 3.61 GB without; smaps showed a
540 MB [anon] region (Embree RaycastOcclusionCull BVH over 8.6M occluder tris in modules/raycast) + static 737 MB.
`--occ-simp-tris=N`: the exact occluders are built from the mesh's own LOD index buffers (finest LOD <= N tris), with
the referenced vertices compacted. A/B (app alone, sp100+fov2, PV):
| run | occ tris PV / Monster | App | dc | tris drawn | PSS | [anon] | static |
|---|---:|---:|---:|---:|---:|---:|---:|
| exact (default before) | 4.57M / 3.84M | 16.55 | 472 | 367,689 | 4.26 GB | 540 MB | 737 MB |
| --occ-simp-tris=1000 | 1.07M / n.a. | 16.52 | 474 | 367,649 | 3.90 GB | - | - |
| --occ-simp-tris=400 | 458k / 502k | 16.52 | 472 | 367,620 | 3.81 GB | 62 MB | 738 MB |
| --occ-simp-tris=150 | 287k / n.a. | 16.52 | 484 | 369,807 | 3.79 GB | - | - |
Shipped: Android default 400 (non-Android 0), vertices compacted too (s9_simp_def: App 16.50, dc 468, tris 367,367,
static 685.2 (-53), [anon] 61.6 MB, PSS 3.78 GB = -0.48 GB). Parity snap simp-400 vs exact: meanabs 0.829, px>15
61,092, px>30 4,825 (control exact-vs-exact 0.387 / 18,297 / 1,346; worst cells = the same fog/silhouette noise cells +
one structure edge speckle; no missing geometry seen). `--debug-no-bloom`: App 16.0 (-0.5; bloom chain = 0.65-0.75
post_begin + vram -37 MB) - not adopted (visual feature).

### Coexist at sp100 after the occluder memory cut (s9_co_simp300, 15:04-15:12)

h1_coexist app (sp100+fov2, simplified occluders default) + UE VR norender (tmwxr 320x336), wait window 300 s:
app up 55 s, hooked + tcp connected; the UE reached "hook installed at tick 0 (waiting for ticks)" this time (earlier
runs died before that) but produced 0 state frames within 323 s: the game had not started ticking yet.
While the UE was loading: app fps 48 (proc_ms 37.9 vs 21.5 before UE), Free RAM 695 MB, app PSS 3.69 GB with
Swap PSS 1.46 GB (heavy swap-in/out). No crash this time (the previous 2 attempts ended in a VR-system restart).
=> at sp100 the coexist needs both more RAM headroom (swap thrash) and CPU headroom for the UE startup; app-alone
GPU is still the primary gap (16.5 ms vs 13.2-13.4 needed).
Terrain/rock hide probes (names did not match the PV terrain tiles): Ground_ 16.60 (no match), Cliff_ 16.48 (no
match), Rock_ 16.41 (-0.15, dc 467).
Follow-up s9_co_simp600 (window 600 s): UE exporter reached "hook installed at tick 0 ... patched mode" + "vr norender mode"
within ~4 min, but at 15:23:34 both app.amphora:wine and app.amphora died ("has died: fg +1 TOP") followed ~25 s later
by another round of system-service deaths (deviceauthserver, backuptransportservice, horionmediaplayer, guidebook) -
a second VR-system restart; 0 state frames. App fps 46-47 while the UE loaded (proc max 143 ms), back to 51 after.
=> coexist at sp100 is not achievable in the current memory situation (Free ~0.7 GB / Swap PSS ~1.5 GB while the UE
loads; the earlier sp25 coexists had ~1.4 GB more free RAM because the app's graphics memory is smaller).
