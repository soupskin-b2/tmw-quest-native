# Conservative-lossy changes - consolidated review list (D-017)

User rule (D-017): lossless first, then conservative lossy; every lossy change is implemented with a switch that turns
it off, measured (A/B) and must be reviewed later. This file lists every conservative-lossy path that is **on by
default on Android/Quest 3** (plus the opt-in ones), with its opt-out switch. Status is `pending` until the user
reviews it; `review_cards/RC-NN-*.md` has the long-form cards for the older items (RC-01..05).

How to A/B any row: append the opt-out flag to `tmw_extra_args.txt` / `APP_ARGS` (see GPU_BREAKDOWN.md).

## Session 10 (2026-12-18 / 2026-12-19) - Gate 1 Memory & Coexist workstream additions (pending review)

| id | change | where | opt-out | measured gain (app alone, sp100+fov2, Potboy Valley) | parity evidence | status |
|---|---|---|---|---|---|---|
| L-10a | Non-destructive Android texture overlay PCK (`00000_tmw_memopt.pck`, 1,960 textures across all 9 chapters): fixes mis-imported 4K `size_limit=0` / uncompressed RGBA8 / `T_Godray.exr`, caps scalar/ORM/mask/detail & background prop albedos/normals to `512` ETC2 while keeping all hero/ground/clay normals & albedos at `1024` and sky/title/potboy at `2048` (all data/RVT/heightmap/UI untouched) | `godot_hybrid/tools/build_memopt_pck.py`, `/sdcard/Android/data/com.local.tmwhybrid/files/00000_tmw_memopt.pck` | remove `00000_tmw_memopt.pck` | `vram` 1,704 -> 804 MB (`tex` 1,310 -> 474 MB), `Graphics` 2,069 -> 1,299 MiB (922 MiB with VMA 32 MB), `App` 16.59 -> 16.39..16.73 ms | `snap_s10_w4b_cbprops.png` vs full-res 4K `w1_base`: `meanabs 0.805` (control `0.968`), `blackspot 0`, foreground rows 1320-1760 `px>15 = 0`, 1x & 8x visually inspected | pending |
| L-10b | Drop landscape `stride 8` LOD (`[2, 4]` instead of `[2, 4, 8]`) on Android `--ls-stride2` to eliminate one duplicate 65,536-vertex GPU buffer per tile (distant >250m tiles stay at stride-4 8k tris instead of 2k tris) | `level/level_geometry.gd _build_landscape_lod_meshes` | `--ls-stride8` | part of `buf` 244.7 -> 181.1 MB (-63.6 MB with unused LOD0 release), 0 ms GPU | same `snap_s10_w3_cbprops` / `w4b_cbprops` parity green | pending |

Lossless changes of Session 10 (no review needed):
- **VMA 32 MB large-heap blocks on Android** (`godot_472_tmw/drivers/vulkan/rendering_device_driver_vulkan.cpp`, opt-out `TMW_NO_VMA_32MB`): `GL mtrack` 1,146 -> 768 MiB (**-378 MiB**), `TOTAL PSS` 2,081 -> 1,693 MiB, 0 ms GPU.
- **Compact `ue_gen` binary cache + chapter-filtered `_ue_land_reg` + post-boot `release_build_caches()`** (opt-out `--keep-build-caches`), skip legacy remake UMG in `--hybrid` (opt-out `--hybrid-umg`), `inst.free()` in `_load_mesh()`, skip GDF bind when off, immediate `_mesh_cache.erase` of unused LOD0 terrain tiles: ~-260 MiB Native Heap + -42 MB `buf` VRAM, -16s boot.
- **Opt-in `--ue-cb-shared-props`** (keeps landscape shaders literal-inlined while sharing prop `ue_cb3` uniforms; opt-in via CLI, lossless math): -300 MiB Native Heap, -10s boot, +0.09..0.14 ms GPU.
- **Untracked XR controller fix** (`rendering/tmw_state_scene.gd`): zeroes pose/quat when `!get_has_tracking_data()` and fixes left/right index order (stops continuous UE5 `MW_Matchbox` overlap/haptic/actor spam in coexist).

## Session 09 (2026-12-18) - GPU workstream additions (new, pending)

| id | change | where | opt-out | measured gain (app alone, sp100+fov2, Potboy Valley) | parity evidence | status |
|---|---|---|---|---|---|---|
| L-09a | Tonemap hfog bilateral slow branch in mediump with depth scaled x4096 (weights, rejection, 1e-4 fp16-normal constants) | `shaders/compute/ue5_tonemap_hdr.glslfrag` (`TMW_HFOG_MP`) | `--no-tm-hfog-mp` | tonemap 3.03 -> 2.60 ms (-0.43), App -0.37 | quest-snap vs base: meanabs 0.094, px>8 4,126 (run-to-run control 0.222 / 14,642); black-dot detector 0 px | pending |
| L-09b | Tonemap hfog edge branch: single nearest-depth quarter-res texel against full-res depth instead of the 4-tap bilateral blend | same file (`TMW_HFOG_1TAP`) | `--no-tm-hfog-1tap` | tonemap 2.59 -> 2.42 ms (-0.17), App 21.03 -> 20.84 (-0.19) | quest-snap vs base: mean 0.607, px>15 8,526 (control 0.544 / 7,892), same worst tile, 0 black px | pending |
| L-09c | Decal boxes: SkyLight SH9 diffuse * skylight color precomputed per decal at its projection normal instead of per-pixel SH | `level/level_fx.gd _decal_sh_ambient`, `shaders/ue/ue_mobile_decal_box.gdshader` (`TMW_DEC_FAST_AMB`) | `--no-decal-fast-amb` | App 20.87 -> 20.40 ms (-0.47); full decal cost was 1.75 ms | quest-snap vs old shader: meanabs 0.259, px>15 7,444, 0 black px; worst-tile crop only edge noise | pending |
| L-09d | EasyFog cards: SkyLight SH9 diffuse * skylight color evaluated per vertex (interpolated) instead of per pixel (per-pixel normal-map perturbation not part of the SH term) | `shaders/ue/M_BP_EasyFog_OneSided.gdshader` (`TMW_EF_AMB_VS`) | `--no-easyfog-ambvs` | App 19.94 -> 19.67 ms (-0.27) | quest-snap vs default: meanabs 0.237, px>15 8,454 (control 0.296 / 14,687), worst tile = same silhouette noise tile as the control | pending |

Lossless changes of the same session (no review needed): decal light loop with dynamic trip count (`TMW_DEC_DYN_LOOP`,
opt-out `--no-decal-dynloop`, -0.42 ms, identical math), `e = min(e, 16)` clamp in the hfog MP weights.

## Earlier Android/Quest 3 defaults (implemented in previous sessions, still pending a user pass)

| id | change | opt-out | measured gain where recorded | status |
|---|---|---|---|---|
| L-01 | XR fixed foveation level 2 (periphery shading rate) | `--xr-foveation=0` | 3.6 ms at sp100 (fov0 25.01 vs fov2 21.42) | approved 2026-12-18 (RC-02) |
| L-02 | Half-resolution vignette blur | `--no-vblur-half` | PC MAE 0.16 | pending (RC-03) |
| L-03 | Light math fp16 + analytic sky-radiance specular instead of the RGBA16F cubemap lookup (`TMW_LIGHT_FP16`) | `--no-light-fp16` | -2.5 to -4.0 ms across 5 scenes (session 08) | pending |
| L-04 | fp16 (mediump) varyings for unit normal/tangent interpolants | `--no-fp16-varyings` | not isolated in this session | pending |
| L-05 | Fast sphere specular (skip the 40-ALU Newton sphere-angle solver when roughness >= 0.45) | `--no-fast-sphere-spec` | recorded in session 08 | pending |
| L-06 | Tonemapper sharpen stripped | `--ue-sharpen` | -0.4 ms | pending |
| L-07 | Post colour math in fp16 (`TMW_POST_FP16`) | `--no-post-fp16` | not isolated | pending |
| L-08 | Fast dither (`TMW_FAST_DITHER`) | `--no-fast-dither` | not isolated | pending |
| L-09 | EasyFog fast noise: 1 octave 3D noise squared instead of 2 x 3 octaves | `--no-fast-easyfog` | recorded in session 08 | pending |
| L-10 | Bloom quarter-res chain (420x440, skip Bloom1) | `--no-bloom-quarter` | Bloom ~0.35 ms | pending |
| L-11 | Vignette blur quarter-res / separable / 1/8-res multiview | `--no-vblur-quarter` / `--no-vblur-sep` / `--no-vblur-eighth` / `--no-vblur-mv` | -0.37 ms for the 1/8 multiview path | pending |
| L-12 | Anisotropic filtering 1x (trilinear) instead of 8x | `--aniso=2/4/8` | ~-1.1 ms (40.7 dB PSNR on clay) | pending |
| L-13 | Godot index-only meshopt LODs at 2.0 px geometric error on top of the UE LOD chain (skinned meshes stay 128 bias) | `--no-godot-lod` / `--godot-lod-px=0` | recorded in session 08 | pending |
| L-14 | Landscape tiles start at stride-2 LOD | `--no-landscape-lod` / `--ls-lod0` | recorded in session 08 | pending |
| L-15 | Material DistanceFieldApproxAO per vertex (`TMW_GDF_VERTEX`) | `--no-gdf-vertex` | recorded in session 08 | pending |
| L-16 | Static lights: real-time shadow-atlas rendering disabled (baked vertex irradiance already has them) | `--keep-baked-light-shadows` | 0.8-1.1 ms/frame | pending |
| L-17 | Light bake merge (static + draw-distance directional irradiance) | `--no-bake-merge` | halves interpolants | pending |
| L-18 | BP light bake includes static local world-prop BP lights (Proposal E) | `--no-bp-light-bake` | recorded in session 08 | pending |
| L-19 | ~~Occlusion ray count 1024~~ superseded 2026-12-18 by L-22 (512 rays, occlusion now ON by default); was: 1024 rays | `--occ-rays=1024` | 2.5-3.7 ms CPU render thread (old Embree culler) | superseded by L-22 |
| L-20 | ~~Occluder triangle cap 1M~~ NOT a default (opt-in `--occ-max-tris=N` only; measured 17.11 ms / dc 604 / static -38 MB -> bad trade) | `--occ-max-tris=N` | none (not enabled) | dropped 2026-12-18 |
| L-21 | ~~`--hybrid` default: occlusion culling off~~ REVERSED 2026-12-18: occlusion culling is ON by default on Quest again (exact occluders, 512 rays: App 19.67 -> 16.5 ms, rcpu 3.49 -> 4.21; opt-out `--no-occlusion-culling`) | `--no-occlusion-culling` / `--no-occ-exact` | -3.2 ms GPU (session 09) | pending (RC-01) |
| L-22 | Occlusion rays 512 per thread (was 1024): coarser HZ buffer, same culled set (dc 472 vs 452), rcpu 4.21 vs 6.51 | `--occ-rays=1024` | -2.3 ms render CPU, same GPU | pending |
| L-23 | Occluder meshes built from the mesh LODs (<=400 tris, compacted verts) instead of LOD0: same culled set at PV (dc 472, App 16.52 vs 16.55), PSS -0.48 GB (Embree BVH 540 -> 62 MB) | `--occ-simp-tris=0` | 0 ms, -450..-480 MB RAM | pending |

Opt-in only (off by default, no review needed): `--vtx-fog`, `--decal-max-lights=N`, `--drop-wpos-varying`,
`--ue-light-dead-sr`, `--ue-light-dead-lf`, `--debug-*` / `--tm-*` / `--mat-fp16` / `--decal-diag=*` /
`--easyfog-diag=*` diagnostic switches.

## Re-audit 2026-12-18 14:00 (occlusion-ON base, sp100+fov2, Potboy Valley; default App 16.55-16.58 ms)

Turning each default off, one at a time: `--no-light-fp16` 16.95 (+0.40 -> still useful), `--no-fp16-varyings` 16.69
(+0.13 weak), `--no-gdf-vertex` 16.55 (0), `--no-post-fp16` 16.58 (0), `--no-fast-sphere-spec` 16.60 (0),
`--no-fast-easyfog` 16.52 (0). L-05, L-06, L-09, L-15 are candidates to drop (no measurable gain any more in this
section); re-test in Monster Encounter before flipping the defaults to lossless.
