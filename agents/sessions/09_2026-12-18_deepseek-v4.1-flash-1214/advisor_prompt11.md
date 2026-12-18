# Advisor prompt 11 — quest renderer, after the tonemap work (sp100 21.0 ms, budget 12.5)
Attachments (please upload if it lets you): `advisor11_attachments/ue5_tonemap_hdr.glslfrag.txt` (the full fused
multiview tonemap shader), `GPU_BREAKDOWN.md` (all measured numbers), `swarm_T01..T04*.md` (offline audits).

## Where we are (what happened since your last answer)
Device: Quest 3 (Adreno 740), Godot 4.7 fork "hybrid" renderer, Vulkan multiview stereo at 1680x1760/eye (sp100),
XR foveation level 2 (hardware FDM / VRS), 72 Hz, no reprojection. Budget <= 12.5 ms VrApi App ms; currently 21.0 ms
(app alone, Potboy Valley). We followed your plan: did the probes, then got timestamps, then decomposed the post chain.

Probe results (all at sp100+fov2, app alone, baseline 21.42 ms):
- foveation A/B: fov0 25.01 vs fov2 21.42 -> FDM is on the main pass (3.6 ms).
- in-place family overrides (flat unshaded in place, keeping depth/cull/alpha scissor): ALL ShaderMaterial surfaces flat
  14.64 (-6.78); the generated `lwlwlwswlclclc` families 18.31 (-3.11, 3197 surfaces); `m_double_normal_core` 20.86 (-0.56,
  1781 inst x 6 tex calls); `0d681e766388` 21.41 (0.00, 1436 inst); StandardMaterial3D 21.38 (-0.04).
- transparent-heuristic set split: StaticMeshActor nodes -3.39 (1247 inst, 586 draw calls, many small generated families),
  Niagara+fog -1.04, HISM -0.33, Batch -0.35, BP_Groundfog 0.
- geo census: 6.26M LOD0 tris in frustum (S_ShellHill_01 2.8M/702 inst, S_EdgyRockD_01 1.55M/350) but only 748k tris
  drawn (12%), 1360 draw calls. Depth prepass: the mobile renderer has none (nothing to A/B).
- shadows/decals off: 0. fog flags: 0. VRAM: device set ETC2, 1764 MB (RGB8 896, RG11 normals 753, RGBA8 114).
- static audit of the 633 gdshader families (swarm T01/T02): generated families are literal DXBC->GLSL translations,
  600-820 lines, 7 sampler uniforms, 18 expanded texture calls (e.g. 0d681e766388 1436 inst x18, 0f84e9c0e07a 525x18,
  33f9f9cf482a 240x17, 389ad4f33e8f 214x18, 5cfb61471ccc 204x18). Candidates: 336 duplicate fetch signatures, 1775 const-if,
  9271 const-ternary (mostly `ue_rvt_reference ? ... : ...` uniform selects), 5724 of 22936 ue_cb3 vec4 slots never
  referenced. No #if 0. "High" candidates = the 3 `if (ue_dbuffer_enabled>0.5 && ue_decal_receiver>0.5)` and unused cb3.

## Own GPU timestamps (no RenderDoc needed)
The app is exported with `--gpu-profile` -> Godot's built-in GPU profiler prints "GPU PROFILE (total X ms)" every ~1 s
with per-scope GPU ms. We added `RenderingDevice.capture_timestamp()` labels in the compositor effect
(`ue5_postprocess_compositor.gd::_render_callback`, runs in the render thread). Time between two consecutive timestamps
is reported under the first name. Measured at sp100+fov2 (VrApi App 21.42):
```
Prepare Render Frame                 0.03
Setup 3D Scene                       0.03
Render Opaque + Transparent         19.98   <- the engine mobile renderer scene (all geometry/materials/lights/decals)
TMW_post_begin                       0.70   <- compositor setup + mv bloom chain (half-res bloom)
  half-res tonemap draw              0.05
  2 separable vb blur draws          0.05
TMW_after_vb -> TMW_post_end         3.03   <- fused multiview VRS/FDM tonemap draw (scene+bloom+vb+depth+hfog -> swapchain)
GPU PROFILE total                   24.4
```
So post is 3.83 ms, dominated by ONE draw: the fused tonemap (3.03). Scene is 19.98 ms with no finer engine timestamps
(mobile renderer only has the RT-level scope; the fork's C++ has no per-pass timestamps; rebuilding the engine is possible
but heavy).

## The fused tonemap draw (3.03 ms) — compile-time A/B decomposition (shader = attachment)
All A/B via `#define`s added at shader compile in the compositor; measured with TMW_after_vb:
| variant | tonemap ms | delta | VrApi App |
| base | 3.03 | | 21.42 |
| no hfog block at all | 1.92 | -1.11 | 20.43 |
| hfog fast path only (always bilinear; slow branch dead) | 1.99 | -1.04 | 20.54 |
| 1 textureGather instead of 4 texelFetch (depth test) | 3.06 | 0 | 21.46 |
| slow branch: dmax instead of full-res depth texelFetch | 2.57 | -0.46 | 20.98 |
| slow branch weight math in mediump | 2.60 | -0.43 | 21.05 |
| LUT sample -> lin*1.05 | 2.80 | -0.23 | 21.22 |
| no periphery blur composite (blur sample + mix) | 2.79 | -0.24 | 21.23 |
| no dither (tri=0) | 2.88 | -0.15 | 21.34 |
| skip display-linearization pow block (pc.vb.w<0.5) | 2.91 | -0.12 | 21.40 |
Texture formats: scene color = R11G11B10F (4 B/px, 1680x1760x2 read), output = RGBA8 swapchain (write 23.6 MB), bloom =
half-res chain (per-eye textures), hfog colour = 420x440 RGBA16F per eye (quarter res), hfog depth = 420x440 checkerboard
min/max of 4x4 blocks (R? 1 channel), full_depth = full-res scene depth (D32F).
The slow branch (taken when the 2x2 hfog-depth footprint is not smooth: dmax-dmin > 0.14*dmax; "~92% fast early-out" per
comment) does: texelFetch(full_depth, uv) -> d_hi; e_k = |d_k - d_hi|/d_hi; w_k = bilinear_weight / (1e-4 + e_k^2*144);
reject w_k *= 1e-5 when d_k outside [0.90,1.12]*d_hi; wsum; 4 texelFetch of hfog colour; hfog = sum(c_k w_k)/max(wsum,1e-6).
App note: 1.11 ms for a branch stated to be skipped on 92% of pixels means divergence makes nearly every wave pay it.

## What we shipped (validated by pixel diff)
--tm-hfog-mp: scaled depth by 4096 inside the mediump weight math (reversed-Z depth ~2e-6 for sky is an fp16 denormal,
1/d ~4.5e5 overflows fp16), then fixed fp16 subnormal guards (rejection factor and wsum floor 1e-5/1e-6 -> 0/0 NaN
black dots; now 1e-4). Validation with the app's `--quest-snap` left-eye 1680x1760 RGBA8 capture, diff vs base:
meanabs 0.128, >8-level 5,603 px; noise control (two identical base runs): meanabs 0.222, >8-level 14,642 px; 0 black-spot
pixels (was 339). Now Android default (--no-tm-hfog-mp opt-out): App 21.42 -> 21.01 ms; tonemap 3.03 -> 2.60 ms.

Remaining tonemap cost (2.60 ms):
- hfog slow branch ~0.61 (full-res depth fetch 0.46 + math 0.15)
- hfog fast bilinear sample 0.07
- LUT sample 0.23 (32^3 3D texture, log2 mapping, *1.05)
- vb composite 0.24 (in periphery, `if (vmask < 1.0)`: one blur textureLod + mix)
- vb pow 0.12 (sRGB->linear pow on pc.vb.w<0.5; `mix(outc/12.92, pow((outc+0.055)/1.055, 2.4), >0.04045)`)
- dither ~0.15 (fast 4-ALU triangular IGN dither)
- rest ~1.15 (scene fetch + bloom sample + tonemap math (lut log2 etc.) + RGBA8 write)

## Questions
1. Tonemap: can the 0.46 ms full-res depth fetch in the hfog bilateral slow branch be removed or made cheaper while
   keeping the silhouette parity (it must reject fog texels occluded by foreground geometry)? E.g. is there a cheaper
   depth proxy from the quarter-res checkerboard min/max map, a smarter branch structure (the divergence means every wave
   pays both paths), or a different bilateral formulation (e.g. compute the weights from the same 4 depth fetches, or
   half-res depth test)? Any way to cut the "rest" ~1.15 ms (scene fetch/bloom/math/write) without touching resolution?
   Is mediump weights + fp16-normal guards the right precision design, or would a mixed-precision split be safer?
2. Next item after the tonemap: the 19.98 ms scene. Given the data above (in-place family table, swarm T01-T04, geo census
   showing only 748k tris drawn but 1360 draw calls and 6.26M LOD0 tris in frustum), and given lossless-first, what would
   you prioritize and how would you measure each step? Specifically: the 18-sample generated families (-3.1 ms in place;
   static candidates mostly uniform selects + unused cb3 slots, so the win needs restructuring the sample flow), the
   fragmented StaticMeshActor group (-3.4 ms hide; 1247 inst / 586 dc / many LOD1-5 gen families), LOD selection, HISM
   chunk merge (1360 -> 500-600 dc), proxy occluders, or getting real per-pass timings from the engine (fork rebuild)?
   What is the highest expected ms per unit of risk in your view?
