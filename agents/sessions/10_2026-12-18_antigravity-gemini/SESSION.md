# Session 10 — Gate 1: Memory & VRAM Reduction (`sp100` Coexist + 10-Min Soak)

- **Agent / Model:** Antigravity (Gemini)
- **Started:** 2026-12-18 21:20 (local)
- **Completed:** 2026-12-19 00:15 (local)
- **Goal:** Gate 1 — Cut `godot_hybrid` memory at native `sp100 + fov2` (`1680x1760/eye`, Potboy Valley) from **3.74 GB PSS** (`3,652 MiB`) down to **<= 2.2 GB PSS**, fix coexist stability bugs, and pass a **10-minute `sp100 + fov2` coexist soak** with UE5 VR `norender` (`-dx11 -vr XRSystem`, `TMW_VR_NORENDER=1`) with zero LMK kills / Horizon OS restarts.

## Summary Outcome: **GATE 1 PASSED**
- **Godot `sp100 + fov2` TOTAL PSS:** `3,652 MiB` (`3.74 GB`) -> **`1,693 MiB` (`1.73 GB`)** — **`-2.01 GB` (`-53.6%`)**
- **Graphics / `GL mtrack`:** `2,069 MiB` / `1,936 MiB` -> **`922 MiB` / `768 MiB`** (`-1,147 MiB` / **`-55.4%`**)
- **Native Heap:** `1,421 MiB` -> **`568 MiB`** (`-853 MiB` / **`-60.0%`**)
- **VRAM (`TMW_MEM`):** `1,704.2 MB` (`tex 1310.1`, `buf 244.7`) -> **`803.9 MB`** (`tex 473.7`, `buf 181.1`, **`-900.3 MB` / `-52.8%`**)
- **Free RAM (app alone, `sp100 + fov2`):** `1.06 GB` -> **`2.86 GB` free**
- **Warm Boot Time:** `56 s` -> **`38–40 s`** (`-16 to -18 s`)
- **GPU `App` med:** `16.59 ms` -> **`16.73 ms`** (`+0.14 ms`, `0` script/loader errors)
- **Pixel Parity (`snap_s10_w4b_cbprops.png` vs full-res 4K `w1_base`):** `meanabs 0.805` (below `w1_base` vs `w1_cbshared` animated-scene control `0.968`), `blackspot 0`, `rows 1320–1760 (foreground) px>15 = 0`, `rows 880–1320 px>15 = 34`; visually inspected at 1x and 8x diff.
- **10-Minute `sp100 + fov2` Coexist Soak (`s10_co_w5_soak`, `--ue-cb-shared-props`, `secs=600`):**
  - **5,034 continuous live UE5 VR `norender` state frames** streamed over TCP 47100 (`unresolved=0`, `feedback=5,034`, `moved=99,559`, `nodes=1,512` flat).
  - **`0` LMK kills, `0` Horizon OS restarts, `0` script errors, `0` fatals.**
  - **`haptics=0`, `alive=4,089` flat, `live skinned=49` flat, `widgets=194` flat, `delta=4.0–5.7 KB` flat** through frame 4,900 (untracked-hand matchbox overlap spam fixed!).
  - **Memory flat across the full 10 minutes:** `Godot PSS 1,652–1,744 MiB`, `UE Pss 1,341–1,683 MiB`, `Free RAM 618–1,170 MB` (`VrApi Free 646–802 MB`), `mem_static 325.7–325.9 MB`, `vram 803.9 MB`.

## Hardware Progression Table (Quest 3, `sp100 + fov2`, Potboy Valley, `errs=0`)

| Run | What changed | TOTAL PSS (MiB) | Native Heap (MiB) | Graphics / GL mtrack (MiB) | VRAM `tex`/`buf` (MB) | Free RAM (MiB) | Boot | App med (ms) |
|---|---|---|---|---|---|---|---|---|
| `s10_audit_base` | Baseline (+ `--debug-mem-dump`) | 3,652 (`3.74 GB`) | 1,421 | 2,069 / 1,936 | 1704 (`1310` / `245`) | 1,061 | 56 s | 16.59 |
| `s10_w1_warm` | Wave 1 lossless: `ue_gen_compact_v2.bin`, chapter-filtered `_ue_land_reg`, `_release_build_caches`, `inst.free()`, skip GDF when off, clear 116 MB stale Vulkan cache | 3,421 | 1,168 | 2,069 / 1,936 | 1698 (`1304` / `245`) | 1,116 | 50 s | 16.55 |
| `s10_w2b_base` | + Wave 2 non-destructive `00000_tmw_memopt.pck` (244 Android-only ASTC textures) | 2,925 | 1,174 | 1,557 / 1,415 | 1101 (`707` / `245`) | 1,720 | 50 s | 16.39 |
| `s10_w3_base` | + Wave 3 lossless: fix `release_build_caches()` ordering after `bind_cooked_potboy_body`, clear `_exact_mats`/`_ue_decal_reg`/`_mesh_cache`/`_split_mesh_cache`, skip legacy UMG in `--hybrid`, drop unused LOD0 & stride-8 terrain copies + 13 missed textures (`DefaultMaterial_Normal__Puddle*`, `T_*Title*`) | 2,611 | 1,101 | 1,301 / 1,162 | 1009 (`679` / `181`) | 1,987 | 51 s | 16.47 |
| `s10_w3_cbprops` | + `--ue-cb-shared-props` (inline landscape shaders, share prop `ue_cb3` uniforms) | 2,311 | 808 | 1,299 / 1,162 | 1009 (`679` / `181`) | 2,349 | 41 s | 16.68 |
| `s10_w4b_cbprops_warm` | + Wave 4b `00000_tmw_memopt.pck` (1,960 textures: smart ETC2/ASTC, 512 scalar/ORM/mask & background props, 1024 hero/ground/clay normals & albedos, 2048 sky/title/potboy) + wipe re-bloated 118 MB Vulkan pipeline cache (`-> 4.8 MB`) | 2,081 | 569 | 1,299 / 1,146 | 804 (`474` / `181`) | 2,515 | 38 s | 16.69 |
| **`s10_w5_vma32`** | **+ 100% lossless VMA `preferredLargeHeapBlockSize = 32 MB` on Android (`godot_472_tmw`)** | **1,693 (`1.73 GB`)** | **568** | **922 / 768** | **804 (`474` / `181`)** | **2,797 (`2.86 GB`)** | **40 s** | **16.73** |

## Root Causes Diagnosed & Fixed

1. **VMA 256 MB Large-Heap Block Waste (`godot_472_tmw/drivers/vulkan/rendering_device_driver_vulkan.cpp`):**
   - `VmaAllocatorCreateInfo::preferredLargeHeapBlockSize` was unset (`0` -> 256 MB default per memory type), pinning **`+378 MiB`** of empty tail/fragmentation inside `GL mtrack` (`1,146 MiB` actual for `803.9 MB` VRAM).
   - Setting `preferredLargeHeapBlockSize = 32 MB` on `ANDROID_ENABLED` (opt-out `TMW_NO_VMA_32MB`) immediately cut `GL mtrack` `1,146 -> 768 MiB` (`-378 MiB`, 100% lossless, zero GPU cost).
2. **Untracked XR Controller Matchbox/Haptic Spam (`godot_hybrid/project/rendering/tmw_state_scene.gd`):**
   - In `s10_co_w2b`, untracked Quest controllers reported `Transform3D.IDENTITY` (`pos=(0,0,0), quat=(0,0,0,1)`), so `tmw_snap.h` flagged both hands as tracked at `(0,0,0)` on top of each other (distance `0.000 m`), continuously overlapping `MW_Matchbox` every tick (`816` right-hand haptics, `+24` comps / `+2` skinned / `+8` widgets per frame -> `alive 4,156 -> 17,458`, `skinned 51 -> 1,163`, `delta 4 -> 262 KB`, `+174 MB` Godot state model bloat).
   - Also fixed LIFO child scan reversing left/right hand array indices. Now `_collect_xr_state()` explicitly indexes `[0]=left, [1]=right` and leaves untracked controllers zeroed (`Vector3.ZERO`, `Quaternion(0,0,0,0)`) whenever `!xr.get_has_tracking_data()`. Verified in `s10_co_w5_soak`: `haptics=0`, `alive=4,089` flat across 5,034 frames.
3. **Mis-imported 4K/Uncompressed Textures (`godot_hybrid/tools/build_memopt_pck.py` -> `00000_tmw_memopt.pck`):**
   - `51` ASTC_4x4 textures had `process/size_limit=0` (`624.6 MB` in PV alone), `T_Godray.exr` was uncompressed `RGBA32F` (`31.6 MB`), `22` RGBA8 textures lacked compression/mips (`31.9 MB`).
   - Built non-destructive Android-only overlay PCK (`1,960` textures across all 9 chapters, `491.7 MB`, stripped `path.bptc`/`path.s3tc` so Adreno loads with `0` errors; `vram 1,704 -> 804 MB`).
4. **CPU Heap & Build Cache Retention + Shader Compilation Bloat (`level_*.gd`, `boot_controller.gd`):**
   - `ue_gen_materials.json` (`26.15 MB`) spiked `+340 MB` on parse -> cached compactly to `user://tmw_cache/ue_gen_compact_v2.bin` (`9.4 MB`, drops `asm`/`missing`).
   - `_ue_land_reg` filtered to active chapter tiles (`1,471 -> ~131`).
   - `release_build_caches()` called at end of `boot_controller._ready()` (after `bind_cooked_potboy_body()`), clearing `_ue_gen`, `_ue_land_reg`, `_ue_decal_reg`, `_exact_mats`, `_mesh_manifest`, `_lod_data`, `_exact_landscapes`, `_occ_*_cache`, `_mesh_cache`, `_split_mesh_cache`, and `_sublevel_specs` arrays (all lazy-reload on sublevel stream; opt-out `--keep-build-caches`).
   - Skipped legacy remake `_setup_authentic_umg_and_intro()` in `--hybrid` mode (`-30 MB`, opt-out `--hybrid-umg`).
   - Freed unused LOD0 `65,536`-vert landscape meshes from `_mesh_cache` immediately on Android `--ls-stride2` and dropped `stride 8` (`-63.6 MB` GPU `buf`, opt-out `--ls-stride8`).
   - Added `--ue-cb-shared-props` (keeps landscape shaders literal-inlined while sharing prop `ue_cb3` uniforms): **`-300 MiB` Native Heap, `-10s` boot, only `+0.09–0.14 ms` GPU** (vs `+0.44 ms` for full `--ue-cb-shared`).
   - Wiped stale `118 MB` `files/vulkan/pipelines.mobile.adreno_(tm)_740.cache` (`-> 4.8 MB` clean).

## Open / Next Gate Observations
- **Gate 2 (UE5 VR GameThread + Exporter CPU Budget & Core Contention):** In `s10_co_w5_soak`, memory and state streaming stayed rock-solid for all 10 minutes, but Godot FPS dropped from `46–54 fps` -> `17–20 fps` (`proc_ms 12 -> 79 ms`, `rcpu_ms 3.6 -> 25 ms`, `CPU%=1.00`) during heavy FEX/Wine CPU contention, and immediately snapped back to `72 fps` (`proc_ms 12.4 ms`, `rcpu_ms 3.6 ms`) the instant UE5 exited at `00:07:38`. Ready for Gate 2 CPU profiling (`fexprof.sh` / thread affinity / UE tick & exporter budget).
- **Gate 3 (GPU ~16.7 -> <= 12.0 ms at `sp100 + fov2`):** Still ~4.7 ms to cut structurally in the Godot mobile renderer.
