# Direction after the handoff: where the 231 ms goes, what can close it, and the framework

Written 2026-12-16 by [quick], after reading `../02_2026-12-15_deepseek-v4.1-flash-1214/HANDOFF.md` (then `notes/HANDOFF.md`), the Godot port's docs
(`the_midnight_walk/docs/QUEST_PERF_STATUS.md`, `REPORT.md`, `HANDOFF.md`), `mod dev/parity/DESIGN.md` and the
Metro / AS2 tooling, and checking the existing Quest traces. Proposal, pending the user's go-ahead.

## 1. What the existing data already says

Title scene, VR through tmwxr, 2 x 1680x1760, 599 MHz. Ultra-low fit: ~45 ms fixed + ~31.6 ms per Mpx.

| part | sp100 Low | what limits it | evidence |
|---|---|---|---|
| base pass pixels | ~58 ms | shader ALU | 2300-7300 IR3 instr per fragment, 0 half regs, 6 max waves (`captures/bench/ir3_file`) |
| translucency (1 shader, EasyFog cards) | ~75 ms | shader ALU, not bandwidth | forced GMEM made it slower (44.9 -> 56.4 ms flat), so it is not DRAM-bound |
| base pass geometry | ~30 ms | vertex work | at sp25 the base pass still costs ~30 ms vs 6.5 ms for the prepass over the same meshes; base VS ~525 instr with 17 texel-buffer fetches (GPUScene) per vertex |
| prepass + 2nd depth | ~13 ms | geometry | 2.15M tris per eye, both eyes drawn separately |
| post / compute / small passes | ~40 ms Epic, ~10-15 ultra-low | mixed | presets already reach this |

Every pass runs in sysmem (Turnip autotune: `prefer_sysmem`), LRZ is disabled in every pass (stencil-op / secondary
cmdbuf reasons in the utrace), and Amphora sets `tu_override_uncached_as_cache_coherent`.

## 2. Is our layer doing something badly wrong?

No gross bug left that we can see: FXAA and the barrier split were the two real translation faults, and the
remaining cost sits in what the shaders themselves do. Still unverified and worth one A/B each (expect 1.2-2x
together at most, not 16x):

- Turnip's compiler vs Qualcomm's on the same SPIR-V. Tried today: Amphora refuses to override
  `WINE_ANDROID_VULKAN_HAL` ("engine-owned"), so this needs a driver option in Amphora. `/vendor/lib64/hw/vulkan.adreno.so`
  is present. The Qualcomm driver would also give us ovrgpuprofiler per-draw counters (Metro's `gpuprof.py`).
- GPUScene reads as texel buffers vs raw SSBO in the vertex shaders (`dxvk.useRawSsbo`).
- LRZ, per-pass GMEM for post, the uncached-as-coherent override.
- GPU clock: kgsl lists 640/690 MHz but gpuLevel 5 caps at 599 (probably not reachable without root).

## 3. The budget, honestly

13.9 ms x 599 MHz x 768 ALU lanes = ~6.4 G lane-ops per frame = ~1080 ops per output pixel at 100% efficiency,
for everything (geometry, overdraw, post). Realistic is 400-600. The cooked PC shaders spend several thousand per
pixel (base pass) plus ~39 stacked fog cards per eye at ~2000 each. So with the shipped PC shaders running as they
are, 72 Hz at 1680x1760 is not reachable on this path. Lossless fixes plus conservative fp16 (at most 2x on ALU) don't
cover a 16x gap.

What does show it's possible: the Godot port draws this scene at near parity (SSIM ~0.96-0.97 vs PC) in ~21 ms on
the same GPU, with UE's material code at 400-570 instr and mobile lighting. So the look isn't where the cost goes.
Most of the cost is UE's generic PC forward path.

## 4. Direction: shader transplant through DXVK

Keep the shipped exe (game logic, sequencer, Niagara, animation, exact game state: everything the Godot port still
lacks) and replace the hot shaders by hash, at the DXBC->SPIR-V point we already patch. Each replacement is
checked against the original on the original's captured inputs. Order per shader, following the user's philosophy:

1. Lossless: constant-specialize uniforms that are constant in this game (verified across captures), strip dead
   feature branches, prune interpolants, early-out where a translucent layer contributes exactly nothing.
2. Conservative lossy, labelled and reviewed: fp16 for colour math, ALU noise -> baked noise texture, and similar
   rewrites that look the same.
3. Only then: game presets / artist-approved cuts.

Geometry has its own track: VS work (lossless), a research item on merging the two eyes' draw sequences into
multiview draws in DXVK (lossless, big for vertex work, hard), and pak-level LODs (lossy, reviewed).

## 5. The framework (kept small)

**A. `tmw-hooks` (one DXVK patch + one ini on the device)**, read at device creation:
- `skip` / `nullfs` / `replace=<file.spv>` / `lod0` per shader hash (replaces the hardcoded LOD-0 list).
- `profile=1`: timestamp queries between draws, accumulated per shader hash, logged every N frames: a ranked
  per-shader GPU-time table on the Quest in one run (valid because everything runs sysmem).
- `dump=1`: DXBC + SPIR-V per hash (inputs for the replacement work).
- The hooks config hash goes into DXVK's cache key so the caches can't go stale.

**B. `tmw` host CLI (Python)** over the existing bash device scripts: `bench`, `trace`, `profile`, `ablate <hash>`
(paired A/B, gpu_mhz guard, retries for the xrBeginSession hang), with results in one `captures/results.jsonl`.

**C. Parity harness (deterministic, no in-game nondeterminism):**
- Reference = RenderDoc Vulkan capture on the PC of the game running through *our DXVK built for x64* + tmwxr,
  so the capture holds the same SPIR-V the Quest runs.
- Replay with the shader module swapped (RenderDoc Python API; the Godot project's `rd_run.py` setup), read back
  that shader's pass outputs and the final frame, and compute metrics (max abs, PSNR, FLIP). Inputs are frozen, so
  original-vs-original is exactly 0 and any difference comes from the change.
- The "meshes + lighting only" view comes free: it is the base-pass target at that event, no scene editing.
- fp16 caveat: NVIDIA ignores RelaxedPrecision, so PC candidates use explicit float16; final sign-off by on-device
  A/B dumps at the fixed tmwxr pose.
- Harness self-test first: a known-lossless change must give exactly 0 and a 1-ulp mutation must show up.
- Review cards: a static HTML page per change (A/B flicker, swipe, diff heatmap with gain, 1:1 zoom; pass output
  and final frame, both eyes) with ms saved on the Quest and the label. The user approves or rejects; decisions go
  to `parity/ledger.json`, which is the list of every accepted lossy delta.

## 6. Order of work

0. `tmw-hooks` profile + skip/nullfs -> per-shader cost table and VS-vs-FS split (vr_sp100 Low).
1. Layer A/Bs from section 2.
2. Parity harness MVP (x64 DXVK on PC, capture, replay-with-replacement, review page) plus self-test.
3. First transplant: the EasyFog translucency shader (~30% of the frame).
4. Base-pass top shaders by the cost table.
5. Geometry track.
Decision point after 3-4: real ms per step, then whether 72 Hz at full res is in reach or the port stays the target.

## 7. How the hooks are implemented (agreed 2026-12-16)

Nothing on disk in the game is modified. Everything lives in DLLs we already inject, plus files on the device.

- **GPU side, DXVK patch `tmw-hooks`.** Shaders are keyed by DXVK's own name (`fs.<hash>`, `vs.<hash>`).
  `tmw_hooks.ini` next to the DLLs, read at device creation: `skip`, `nullfs`, `lod0`, `replace=<file>.spv`,
  `relax=<mask>` (RelaxedPrecision on chosen values = fp16 in ir3), `profile=1`, `dump=1`. A replacement
  starts from DXVK's own SPIR-V dump of that shader (spirv-cross -> GLSL -> edit -> glslang -> spirv-val), so
  bindings, push constants and I/O locations match by construction. A replacement that fails to compile
  falls back to the original. Override files' hashes go into the DXVK cache key.
- **Driver side, Turnip patches** for per-pass behaviour (LRZ, sysmem/GMEM) and ir3 options, only where the
  A/Bs show a gain.
- **Game side (only if needed), in-process x64 module loaded by tmwxr.dll** (the OpenXR loader already loads
  it into the game): pattern-scan for GUObjectArray / FNamePool / IConsoleManager the way Metro's
  `ue5_inspector` does, run console commands on the game thread (SetByConsole beats the SetByCode AA
  method), hide actors / set MID params. Developed on the PC (same exe, same DLL), then on the Quest.
  Offline RE with Ghidra headless, as in Metro's `decompile.py`.
- **Data side (later, lossy track)**: UE `_P.pak` overrides for LODs/materials, if the pak isn't signed or
  encrypted; check before relying on it.
- Same patch set built x64 for the PC, so the PC parity captures hold the Quest's SPIR-V. PC runs go on the
  hidden desktop (`the_midnight_walk/tools/hidden_desktop.py`, as `scripts/pc/run_xr.py` already does).

## 8. Qualcomm driver A/B

Amphora is open source (Apache-2.0, github.com/amphora-dev/amphora; runtime in amphora-dev/amphora-engine).
`EngineEnv.kt` always sets `WINE_ANDROID_VULKAN_HAL` from the runtime manifest's `mesa.vulkanDriver`, so the
env override is refused. Options, cheapest first: (1) temporary swap of the runtime's
`lib/libvulkan_freedreno.so` for a copy of `/vendor/lib64/hw/vulkan.adreno.so` via run-as, with a backup (the
same trick Amphora's own `cloud-smoke.sh` uses for Lavapipe), which may fail on vendor library namespaces;
(2) a small SDK patch adding a driver setting that leaves the HAL variable unset, so the system loader picks
the Qualcomm driver, in a rebuilt debug APK (check first that reinstalling keeps the prefix).
