# Swarm task specs: G-GPU-2 offline audits (deterministic, Linux VM friendly, no Quest needed)

Rules (advisor 10, adopted): swarm agents do offline deterministic audits / mechanical transforms only - no open-ended
tuning, no visual sign-off. One mechanical transform per PR. Every PR must pass a CI gate (headless Godot import with 0
warnings on the Windows GHA runner, then the parity diff: numeric + full-frame SSIM/FLIP vs baseline; lossless = strict
~0 delta). Hardware A/B on the Quest is done by the main agent, not by the swarm.

Inputs the agents get: the repo (godot_hybrid/project, this repo's agents/reference), the baseline captures
(captures/quest/s9_ggpu2_*), agents/reference/GPU_BREAKDOWN.md and GDSHADER_AUDIT.csv.

## T1. Extended gdshader static audit (highest value, start here)
Goal: a ranked CSV/markdown of shader optimization opportunities, weighted by how many instances/surfaces use each shader.
- Input: godot_hybrid/project/shaders/**/*.gdshader (633 files), shaders/ue/*.gdshaderinc; instance weights from
  captures/quest/s9_ggpu2_list/logcat.txt (`TMW_DBG_SHADERS: <n> <mesh,shader,shader...>` lines) and the surface counts
  from the override runs (GPU_BREAKDOWN.md probe 4).
- Per shader: texture()/textureLod()/textureGrad() call count; distinct UV argument expressions and duplicate fetches
  (same coordinate expression sampled twice); sampler hint flags (anisotropic/filter/repeat); math op estimate (count of
  *, +, /, sqrt, pow, exp, normalize, cross, dot, matrix ops); dynamic branches/loops; `if` on uniforms (constant-branch
  specialization candidates); unused uniforms/uniform arrays (ue_cb3[54] etc. elements never read); discard/depth_draw
  modes; render_mode feature list (ambient_light_disabled, specular_disabled, ...); hint_screen_texture/hint_depth_texture;
  cull_disabled; lines.
- Output: agents/reference/GDSHADER_AUDIT2.csv (one row per shader) + a top-30 markdown table sorted by
  instances * estimated fragment cost; a list of "duplicate fetch" and "constant-branch" candidates with line numbers.
- First transform candidates to propose (do NOT edit shaders yet): dedupe identical texture fetches; strip unused
  render_mode features; hoist loop/uniform-invariant math to vertex().

## T2. Texture / VRAM audit (extend the offline .ctex dump)
Goal: full VRAM table + waste list. Input: godot_hybrid/project/.godot/imported/*.ctex (GST2 header: u32 version,
u32 w, u32 h, u32 data_fmt, u32 mip_limit + reserved, then payload: u32 data_format, u16 w, u16 h, u32 mipmaps,
u32 Image::Format) - see core/io/image.h enum Format in the fork for the numbers (30=ETC2_RGB8, 31=ETC2_RGBA8,
28=ETC2_RG11, 35=ASTC_4x4, 17=DXT1/19=DXT5/21=RGTC_RG/22=BPTC_RGBA/5=RGBA8/4=RGB8...).
- Output: table by format (done: ETC2_RGB8 896 MB/1307 files, ETC2_RG11 753 MB/650, ETC2_RGBA8 114 MB/100, total ~1.76 GB
  = perf vram_mb 1704); duplicate textures by content hash (same data under 2 names); 4096^2 list (177 in cache) and
  whether they are referenced by the device PCK paths; files without mipmaps (280); normal maps in RG11 (753 MB) ranked by
  size; candidates for a lossy review card (e.g. normal map packing, ASTC) listed separately with expected MB saved.

## T3. Scene-dump draw-call / LOD analyzer
- Input: `--debug-list-shaders` (TMW_DBG_SHADERS), `--debug-geo-census` (TMW_GEO lines, captures/quest/s9_ggpu2_census),
  the scene dump (`--dump-scene=`), the `TMW_TRHIDE` listing.
- Output: mergeable HISM clusters (same mesh+material in nearby cells), materials that only differ by uniform sets that
  break batching, tiny-triangle mesh list (tri area histogram target: <4 px^2, 4-16, >16 at sp100), ue_lod.gd LOD choice vs
  mesh LOD chain audit (which LOD meshes are in use: e.g. Ground_Green_6K_smooth_LOD5 appears in StaticMeshActor list).

## T4. Proxy-occluder baker (offline decimation)
- Goal: ~5-15k-tri watertight inner-hull occluders from ShellHill / S_EdgyRockD / cliff meshes (the two big HISM families:
  S_ShellHill_01 2.8M LOD0 tris/702 inst, S_EdgyRockD_01 1.55M/350) to replace TMW_OCC_EXACT (9.25M tris, 4 ms CPU).
- Output: decimated meshes + a manifest (instance -> occluder mesh), CPU and RAM budget < 0.3 ms / < 5 MB.

## CI gate (Windows GHA runner)
- `godot --headless --path godot_hybrid/project --import` (or --export-debug as in tools/export_hybrid_apk.sh) must succeed
  with 0 new warnings; run scripts/pc/parity_truth.py checks on the PC renders if the change touches shaders (needs the
  PC harness: scripts/pc/...).
