# Handoff / design brief: The Midnight Walk on Quest 3 (original exe path)

Written 2026-12-16 by [deepseek 1214], after finishing the user's plan steps 1-5.
Reader: a higher-level agent doing design work on how to get from the measured state to 72 Hz.
You are not expected to touch the Quest to understand the situation; everything needed is in this file.

## 0. Summary in one paragraph

We run the unmodified Windows UE 5.3.2 exe of The Midnight Walk on Quest 3 through our own stack:
debug Amphora app (Wine ARM64EC + FEX JIT) + our DXVK ARM64EC build + our Turnip build + our headless
OpenXR runtime `tmwxr.dll`, and we measure the game's real VR path. Two translation bugs (FXAA sampler
gradients, base-pass barrier splits) are fixed in DXVK. Presets work through ini: `GameUserSettings.ini`
`[ScalabilityGroups]` plus user-layer `Saved/Config/Windows/Scalability.ini` overrides, so no binary hook
was needed. At the target resolution (1680x1760 per eye) the title scene takes **240.6 ms (4.16 fps) at
Epic** and **231.4 ms (4.32 fps) at an invented "ultra-low" preset** that turns off almost everything
(shadows, Lumen GI/DFAO, bloom, DOF, AA quality, most post). That is 16.6x short of 13.9 ms / 72 Hz.
Lowering the render resolution helps linearly down to 25% screen percentage and then stops: at
105x55 per eye it is still **43.2 ms (23 fps)**. The floor is geometry/draw work: 2.15M triangles per
eye drawn separately for each eye in both prepass and base pass, plus 79 full-screen translucent
fog-card draws (one shader) and ~12 ms post at full res. Instanced stereo is not usable (the cooked
shaders have no INSTANCED_STEREO variants; verified on PC and Quest). The user's plan has reached
step 5 ("ultra-low preset: everything as low as possible until 72 fps, to size the gap"). Step 6
(lossless -> lossy, e.g. FP16) is where the open design question is: see section 6.

## 1. Goal, constraints, ordered plan

Goal: the original `TheMidnightWalk-Win64-Shipping.exe` (UE 5.3.2, forward shading, DX11 via DXVK)
running on Quest 3 (Adreno 740, no root) at 72 Hz = 13.9 ms GPU at 1680x1760 per eye (5.91 Mpx
total, 2 views, no AppSW).

User's ordered plan:

1. Fix the FXAA translation problem properly. Done (DXVK per-shader LOD-0 sampling).
2. Search the remaining passes for translation problems. Done (FXAA + relaxed barriers were the only
   translation wins; the rest is material cost and the lack of FP16).
3. Headless OpenXR runtime + real stereo measurement on the Quest. Done (`tmwxr.dll`, vr_sp100 baseline).
4. Presets via binary hook (user's preference over menu automation). Done differently: presets do work
   through ini, no hook needed. `r.AntiAliasingMethod` is the one cvar the game forces at runtime.
5. "Ultra-low" preset: everything as low as possible until 72 fps, to size the gap. Done (section 5.4).
6. Lossless -> conservative lossy (FP16 etc.), carrying over shader work from the Godot port. Not started.

Hard limits: no root on the Quest; never `adb reboot`; never touch `com.mantasylum.keepalive`; the
shipped exe cannot be rebuilt or have its shaders recompiled; the only native code injected into the
game process is ours (DXVK DLLs, `tmwxr.dll`), so any hook would have to live there.

`PLAN.md` in the repo root (moved 2026-12-16 to `agents/sessions/01_2026-12-15_quick-smart/PLAN.md`) is the original Phase 0 plan (flat boot deliverable); the ordered plan
above supersedes it.

## 2. Where things live

Repository: `C:\Users\sussy\Documents\mod dev\tmw_quest_native` (git `master`,
`https://github.com/soupskin-b2/tmw-quest-native.git`).

- `xr/tmwxr.c`: headless OpenXR runtime DLL (+ `xr/include`, `xr/build.sh` -> `out/xr/tmwxr.{dll,json}`).
- `scripts/`: Quest bench/driver scripts and trace analysis (cheat sheet in section 7).
- `scripts/pc/`: PC-side tools (RenderDoc capture, tmwxr runs).
- `patches/dxvk/`, `patches/mesa/`: our DXVK and Turnip patches (built by `scripts/build_*.sh`).
- `captures/`: evidence. Tracked: configs, logs, TSVs, frame PNGs. Gitignored (local only):
  `captures/pc/`, `captures/bench/**/utrace.csv`, raw `mesa.log`.
- `notes/`: this file (moved 2026-12-16 to `agents/sessions/02_2026-12-15_deepseek-v4.1-flash-1214/HANDOFF.md`).

External (same PC):

- Game install: `C:/Users/sussy/Documents/.games/The-Midnight-Walk/The Midnight Walk/`.
- Godot port of the same game (separate project, useful reference): `C:\Users\sussy\Documents\mod dev\the_midnight_walk`
  (docs: `docs/QUEST_PERF_STATUS.md`, `HANDOFF.md`, `REPORT.md`; PC capture/RenderDoc tools in `tools/`,
  extracted game configs in `tools/cache/config/`, cooked SM5 pixel-shader disassembly in
  `tools/cache/shaders/gen/`).
- UE 5.3.2 source subset (no Launch module): `C:/Users/sussy/Documents/mod dev/ue_source/5.3.2/Engine`.
  A full UE 5.3.2 mirror on GitHub (`Mccrae15/Unreal-engine-5.3.2`) was used via curl for
  `LaunchEngineLoop.cpp` and `ConfigCacheIni.cpp`; `.oak/tmp/temp0/` has some copies (scratch, ignored).
- PC save/config: `C:\Users\sussy\AppData\Local\TheMidnightWalk\Saved\Config\Windows\`
  (original `Engine.ini` backed up as `captures/pc/Engine.ini.orig`).
- `mod dev/arizonasunshine2`: the user's other Quest project; its README documents the Quest 3 adb /
  KeepAlive setup.

## 3. The stack in one frame

- `app.amphora` (debug Amphora app, not ours) starts a Wine prefix at
  `/data/user/0/app.amphora/files/amphora/prefixes/10b7b3cacdbb` on the Quest; the game sits at
  `/sdcard/Games/The Midnight Walk/TheMidnightWalk/Binaries/Win64/TheMidnightWalk-Win64-Shipping.exe`
  (`D:\Games\...` inside Wine). Wine sync must be `wine.sync=wineserver` (Amphora's fsync deadlocks TMW).
- x86-64 game code runs through FEX's ARM64EC JIT; DXVK runs native ARM64EC, talks through winevulkan to
  our Turnip (dlopen'd from the APK) and KGSL. GPU is held at 599 MHz by `debug.oculus.gpuLevel 5`
  (the bench scripts set it; always check the `gpu_mhz` column, see section 8).
- `tmwxr.dll` is registered as the OpenXR ActiveRuntime in the prefix registry
  (`scripts/set_xr_runtime.sh`; backup `captures/bench/system.reg.orig`). The game launches with
  `TheMidnightWalk -dx11 -vr -windowed -ResX=1280 -ResY=720 -nosplash`; it sees an OpenXR runtime,
  creates a session on its own D3D11 device and renders its real stereo path into the runtime's
  3360x1760 side-by-side swapchain (`R8G8B8A8_SRGB`, 1680x1760 per eye, fixed pose, estimated
  L-52/R42/U46/D-50 deg FOV, IPD 0.063 m). tmwxr paces to 72 Hz (or runs unthrottled with
  `TMWXR_UNTHROTTLED=1`), logs `STATS frame= fps= cpu_ms= gpu_ms= gpu_max=`, and can dump frames (left
  eye by default, whole swapchain with `TMWXR_DUMP_FULL=1`).
- Our DXVK patches (in the build, version tag encodes the patch hash so the shader cache invalidates):
  - `present-force-opaque-alpha`: Horizon OS panel compositor applies swapchain alpha.
  - `tmw-fxaa-lod0-sampling`: UE's FXAA computes a sampler gradient with a translated instruction that
    sampled a coarse LOD; per-shader LOD-0 override (19.8 -> 2.8 ms).
  - `tmw-app-profile`: relaxed graphics barriers for the TMW exe (a distance-field streaming UAV
    split the base pass into 67 render passes; now 2).
- Turnip patches: Quest KGSL GPUOBJ allocator (no root), poll timestamps via WAITTIMESTAMP_CTXTID
  (READTIMESTAMP is denied on Horizon OS), gralloc linear fallback without gmsm, TP UBWC hint.

## 4. Measurements

All Quest numbers: VR through tmwxr, 2 views, GPU 599 MHz unless stated, fps/frame from the average of
tmwxr `STATS` over the 10 s window (`captures/bench_vr.tsv`). Target is 13.9 ms.

### 4.1 Headline numbers (title scene)

| run | preset | ScreenPercentage | per eye | frame ms | fps | note |
|---|---|---|---|---|---|---|
| `vr_profile` | Epic (sg=3) | 75 (project default) | 1260x1320 | 173.3 | 5.77 | |
| `vr_sp100` | Epic (sg=3) | 100 | 1680x1760 | 240.6 | 4.16 | GPU busy 99%, gpumem 1906 MB, sys_avail 969 MB, rss 1613 MB, game_cpu_cores 1.28 |
| `vr_low_sp100` | Low (sg=0) | 100 | 1680x1760 | 235.3 | 4.25 | with utrace |
| `vr_low_sp50` | Low | 50 | 840x440 | 114.6 | 8.73 | with utrace |
| `vr_low_sp25` | Low | 25 | 420x220 | 74.7 | 13.38 | with utrace; steady-frame avg busy 57.5 ms |
| `vr_ultralow_sp100` | ultra-low | 100 | 1680x1760 | 231.4 | 4.32 | |
| `vr_ultralow_sp50` | ultra-low | 50 | 840x440 | 104.0 | 9.62 | |
| `vr_ultralow_sp25` | ultra-low | 25 | 420x220 | 51.9 / 56.5 (two probes), 63.8 (utrace run) | 17.7-19.3 | steady-frame avg busy 45.7 ms |
| `vr_ultralow_sp12_5` | ultra-low | 12.5 | 210x110 | 48.2 | 20.74 | |
| `vr_ultralow_sp6_25` | ultra-low | 6.25 | 105x55 | 43.2 | 23.14 | |

Flat (non-VR, `bench_flat.tsv`, for reference): 3360x1760 Epic was 176 ms before the FXAA fix and
155.8-160 ms after it (fxaa_ir3, relaxed, profile runs); 1280x720 window is 64.8 ms Low / 65.6 ms Epic
(CPU/submission-bound, not useful for GPU work). Ultra-low fit over the four sp100/sp50/sp25/sp12.5
points: about **47-49 ms fixed + ~31 ms per Mpx**, i.e. a ~21-23 fps floor at any resolution.

### 4.2 vr_sp100 Epic frame, per pass (`utrace_frame.py`, median frame, GPU busy 222.9 ms of a 230.3 ms span)

Times are totals per line (a line with `xN` merges N consecutive identical passes, its `draws` is the sum).

| ms | passes | draws | what |
|---|---|---|---|
| 11.71 | 1 | 197 | depth prepass, 3360x1760, att=1 (res-independent) |
| 1.22 | 1 | 208 | second depth-only pass, 3360x1760 |
| 0.76 | 1 | 45 | shadow, 2048x1024 |
| 5.45 | 1 | 8 | att=2 3360x1760 (Lumen/scene lighting cards) |
| 2.31 | 1 | 48 | att=4 3360x1760 (velocity / DFAO style pass) |
| 95.34 | 2 | 229 | **base pass** (att=2 3360x1760; 199 draws 87.4 ms + 30 draws 8.0 ms; split by relaxed barriers) |
| 61.37 | 1 | 71 | **translucency** (att=2 3360x1760; 79 in low/ultra-low traces) |
| 3.82 | 1 | 0 | post resolve, 3360x1760 att=1 |
| 2.20 + 6.78 + 9.63 | 1+2+3 | 1+2+5 | full-res post passes at 3360x1760 (tonemap / FXAA class, 2.2-3.2 ms each) |
| 2.6 | 6 | 8 | small post passes at 1680x1760 / 840x880 / 1680x880 (0.36-0.59 each) |
| 0.74 | 4 | 10 | UI 1280x720 (welcome card / menu) |
| 13.0 | 8 | 0 | compute passes: 2.90 + 2.90 + 4.12 + 0.53 + 0.64 + 0.66 + 0.61 + 0.66 (Lumen/DFAO etc.) |
| 1.17 | 3 | 3 | 2048x2048 bloom chain |
| <0.3 each | | | remaining passes |

At Low (`vr_low_sp100`): shadow pass gone (a 0.41 ms 512x512 28-draw one replaces it), bloom smaller,
base 88.2 ms (2 passes, 245 draws), translucency 75.4 ms 75 draws, prepass 11.0 ms 213 draws, post/CS similar.
At sp25 ultra-low (steady-frame averages, `utrace_avg.py`): 318 draws in att=2 passes = 34.50 ms
(base x2 passes + translucency), prepass 6.53 ms (384 draws = 2 eyes x ~192), CS 1.59 ms, 2048x2048
passes 2.5 ms, 3360x1760 post 0.96 ms, 840x440 shows 0.83 ms, UI 0.76 ms, att=4 48 draws 0.65 ms,
420x440 3 draws 0.63 ms. Total busy 45.7 ms.

### 4.3 Geometry and per-draw facts (PC RenderDoc capture `captures/pc/epic_3360_dx11`, flat, 1 eye, 1200x676 scene)

| pass | draws | triangles |
|---|---|---|
| prepass | 87 | 2,147,547 |
| base pass | 88 | 2,147,547 |
| extra pass after base (14 draws) | 14 | 1,159,483 |
| translucency | 39 | 78 (full-screen 2-tri cards) |
| shadow | 21 | 69,084 |

- In VR both eyes go into the same pass: the Quest traces show about 2x the single-eye draw counts
  (197 prepass draws, 229 base draws, 71-79 translucency draws per frame).
- Base pass top pixel shaders (IR3 instruction counts): 7262 (2886 instr), 7428, 7245; many att=2 draws.
- Translucency is dominated by one pixel shader, 7331 (2027 IR3 instr, 8 waves, DXBC hash
  `a63775a8-...`), used by ~39 draws per eye: 2-triangle full-screen cards (fog/light-ray cards,
  likely the `BP_EasyFog` actors the Godot port documents on the title scene). It is 21% of the PC
  capture's frame and 61-75 ms (27-32%) on the Quest at sp100: massive translucent overdraw of one
  expensive shader. At sp25 it is still 79 draws.
- FXAA is a separate full-res pass (ps 7056, fixed by the LOD-0 patch); tonemap ps 7605.
- PC VR captures under tmwxr (`scripts/pc/rd_xr.py`, 740 MB each, local only): `captures/pc/base_rd`
  and `captures/pc/isr_rd3`. VR base pass on PC = 270 draws to a 2520x1320 R16G16B16A16 target.

## 5. What was tried, and what it gave

### 5.1 FXAA (step 1)
UE's FXAA samples a texture with an explicit gradient computed from a translated instruction; Turnip
resolved it to a coarse LOD (19.8 ms). Per-shader LOD-0 sampling for the verified FXAA shader brings
that pass to ~2.8 ms (flat 3360x1760: ~176 -> ~156-160 ms). Lossless.

### 5.2 Remaining passes (step 2)
- Base pass was 67 render passes because of a distance-field streaming UAV hazard; relaxed barriers
  merge it into 2 (~lossless, main win). Forcing GMEM was worse. LRZ off by default.
- Everything else in the frame was checked shader by shader: no other translation fault; the cost is
  the material shaders themselves (no FP16 anywhere in the cooked SM5 shaders, 2900-7300 IR3
  instructions in the heavy base-pass shaders, 2027 in the translucency shader).

### 5.3 Presets and cvars (step 4)
- Presets DO apply through `GameUserSettings.ini` `[ScalabilityGroups]` `sg.<Group>Quality=0..4`
  (Low is 0). Low vs Epic at sp100: 235.3 vs 240.6 ms; Low removes the shadow pass, shrinks bloom and
  a few post passes. The base pass and translucency, which dominate, are preset-insensitive.
- Engine.ini `[SystemSettings]` cvars work (Saved/Config/Windows/Engine.ini). Priority order of cvar
  setters (UE 4.26/5.x): Constructor < Scalability (Scalability.ini `@N` sections) < GameSetting <
  ProjectSetting (`DefaultEngine.ini [/Script/Engine.RendererSettings]`) < SystemSettingsIni
  (`[SystemSettings]`, our tool) < DeviceProfile < ConsoleVariablesIni < Commandline < Code < Console.
  ReadOnly cvars CAN be set from ini at startup (`r.ForwardShading=False` via `[SystemSettings]` gives
  a black window: proof it applied and that the game only has forward-shaded shaders cooked).
  "True"/"False" values are converted to 1/0 on load.
- `r.ScreenPercentage` via `[SystemSettings]` controls the eye render resolution (100 -> 1680x1760 per
  eye; 50 -> 840x440; the swapchain stays 3360x1760).
- `r.AntiAliasingMethod` is the exception: setting it via `[SystemSettings]` does nothing. The game
  runs FXAA (visible in traces) although `DefaultEngine.ini` says `r.AntiAliasingMethod=2`, so game
  code sets the method at runtime (SetByCode beats ini). Not resolved which code path does it. A
  binary hook would be needed to change AA method, but AA is already cheap after the FXAA fix.
- User-layer `Saved/Config/Windows/Scalability.ini` works: it is the top layer of the merged
  `GScalabilityIni` hierarchy (`Scalability::LoadState` -> `ApplyCVarSettingsFromIni("<Group>@<level>",
  GScalabilityIni, ECVF_SetByScalability)`). Only cvars flagged ECVF_Scalability are accepted from it
  (others are ignored by the engine). `bench_vr.sh` pushes it with `SCALABILITY_INI`.
  `scripts/Scalability.ultralow.ini` overrides every `@0` group below Low: shadows off / 64 px CSM,
  `r.ShadowQuality=0`, `r.DistanceFieldAO=0`, `r.Lumen.DiffuseIndirect.Allow=0`, `r.BloomQuality=0`,
  DOF 0, EyeAdaptation 0, Tonemapper 0, Upscale 0, FXAA quality 0, TSR off, translucency volume dim 8,
  emitter rate 0, view distance 0.1, LOD bias 3, streaming pool 100.

### 5.4 Ultra-low (step 5)
- At sg=0, sp25: steady-frame GPU busy 57.5 -> 45.7 ms. Lumen/DFAO compute 7.3 -> 1.6 ms, the 27x28
  bloom-helper pass gone, UI draws 10 -> 6, base+translucency 38.1 -> 34.5 ms, prepass 7.3 -> 6.5 ms.
  The frame is darker (no bloom, tonemapper/eye-adaptation quality 0) but renders the scene correctly.
- At sp100 ultra-low only saves ~4 ms vs Low (231.4 vs 235.3): base pass + translucency pixel work
  dominates there and is unaffected by presets.
- The resolution ladder shows the floor: 100% 231.4 ms, 50% 104.0, 25% ~52-56, 12.5% 48.2, 6.25% 43.2.
  Going below 25% buys almost nothing because what remains is fixed: base pass geometry/draws
  (~30-34 ms), prepass (~6.5 ms), 79 translucent card draws, fixed parts of post/UI. View distance 0.1
  and LOD bias 3 did not change draw counts (384 prepass / 318 att=2 draws before and after) and barely
  moved the prepass, so LOD/cull cvars are not a geometry lever.
- Linear fit: ~47 ms fixed (~21 fps cap) + ~31.6 ms/Mpx.

### 5.5 Instanced stereo (closed)
- `vr.InstancedStereo` exists in UE 5.3.2 (`SceneRendering.cpp`, ECVF_ReadOnly, default 0); Windows
  SM5 reports `bSupportsInstancedStereo=true`, `SupportsMultiViewport=RuntimeDependent`.
  `FStereoShaderAspects` reads the cvar live, but the renderer needs shaders compiled with the
  cook-time `INSTANCED_STEREO` define (`ShaderCompiler.cpp` `GenerateInstancedStereoCode`), and Epic's
  docs say enabling it requires an engine restart and shader recompile.
- Tested on PC: `vr.InstancedStereo=1` in `[SystemSettings]` gives an identical RenderDoc draw
  structure (270 base draws to 2520x1320 HDR, 406/413 prepass, same instancing), stereo disparity
  intact in whole-swapchain dumps, unchanged unthrottled fps. The extracted cooked SM5 pixel shaders
  have no ISR signatures.
- Tested on the Quest: same draw counts as Low (base 228 draws x2 eye passes, transl 79, 2nd depth 225),
  full-frame dump still real stereo. Note that run sat at 456 MHz (just after a headset reboot), so
  ignore its timings. Do not spend more time on instanced stereo.

### 5.6 Other facts worth knowing
- Lumen diffuse GI and DFAO are ON even at Low (the game's ini comments say "Minimum for the ghost
  girl"); turning both off works (ultra-low) and saves ~6 ms at sp25 / ~4 ms at sp100.
- Game CPU side is not the bottleneck: `game_cpu_cores` 1.2-1.6 of 8; GPU busy 94-99%.
- At sp6.25 the wall time (43.2 ms) equals gpu_ms (43.5), so it is still GPU-bound, not CPU/submission.

## 6. The design problem (open)

Target: 13.9 ms at 1680x1760 per eye. Current: 231 ms at that resolution with everything off
(16.6x), ~156-176 ms flat; floor at any resolution ~43-47 ms (~21-23 fps).

Where the 231 ms goes at sp100 ultra-low (approximate, from the traces):

| part | ms at sp100 | scaling | can presets/cvars touch it? |
|---|---|---|---|
| base pass (2 RPs, 229 draws, 2.15M tris/eye) | 95 Epic / 88 Low | ~9.7 ns/kpx + ~30 ms fixed geometry | no |
| translucency (71-79 draws/eye of one 2027-instr fog-card shader, huge overdraw) | 61 Epic / 75 Low | pixel bound (~10 ns/kpx) + fixed | no |
| prepass + 2nd depth pass (197 + 208 draws, 2.15M tris/eye each) | 12.9 | fixed (res-independent) | no |
| post RPs (26.2) + compute (13.0) + bloom (1.2) + UI (0.7) | ~41 Epic; ultra-low removes most (~4 ms left at sp25, ~10-15 est. at sp100) | mixed, mostly full-res | yes, via ultra-low Scalability.ini |
| other attachment passes (5.45 ms 8 draws att=2, 2.31 ms 48 draws att=4, 0.76 ms shadow) | 8.5 | mixed | partly |

So: at full resolution roughly 163 ms is base pass + translucency (95 + 61 Epic, 88 + 75 Low), ~13 ms
is geometry prepass, ~41 ms is post/compute/bloom/UI at Epic (ultra-low removes most of that), and
8.5 ms is other attachment passes. At any resolution there is still ~45 ms of geometry/draw work.

Candidate directions (for the design agent to evaluate, not a recommendation list):

1. Lossy shader work on the original exe (plan step 6). Only realistic route is inside the SPIR-V /
   IR3 compilation (DXVK dxbc-spirv -> winevulkan -> Turnip), since the cooked DXBC cannot be
   recompiled: e.g. relax float32 to float16 (mediump) on color math where safe (Adreno 740 executes
   fp16 at 2x rate; the cooked shaders have no FP16 at all; UE's own mobile path compiles materials at
   half precision by default). Potential ceiling: a 2x win on ALU-bound shaders; that would take
   base+transl from ~163 ms to maybe ~80-90 ms, still far from 13.9 ms. Also consider algebraic
   simplifications, early-outs, or replacing the 2027-instr fog-card shader (translucency) by
   something cheaper via DXVK shader translation (DXBC->SPIR-V peephole passes are feasible; the
   Godot port has an equivalent hand-written fog material of ~1783 Godot instructions).
2. Geometry. 2.15M tris/eye x 2 eyes x (prepass + base) is fixed at ~36-40 ms with no cvars affecting
   it (draw counts unchanged by view distance/LOD bias). Instanced stereo is out. Options would need
   data-level changes (LODs are in the pak) or engine-level culling, neither available without engine
   code. Note the Godot port cut tris from 1532k to 1298k with per-instance HISM culling in its own
   renderer; that is not portable to the shipped exe.
3. Translucency overdraw: 39 full-screen 2-tri cards per eye of one translucent material. If those
   actors could be disabled or their material replaced (game setting? binary hook? data patch?), that
   would remove up to ~27-32% of the full-res frame cost. So far no cvar touches it; the Godot port's
   `BP_EasyFog` actors are the likely source. Not investigated on the original exe beyond identifying
   the shader/draw pattern.
4. Redirect effort to the Godot port renderer (the_midnight_walk): it renders the same title scene at
   21-22 ms native at 2x1680x1760 on the same GPU, with documented next levers (FP16 for color math,
   more per-instance culling, post ALU cuts, see `docs/QUEST_PERF_STATUS.md`). The original-exe
   stack's value then is reference behaviour, faithful baseline and a measurement harness.
5. Anything else the design agent thinks of (e.g. foveated/VRS is not reachable: D3D11 SM5 path has no
   VRS, DX12 vkd3d route is unexplored; dynamic resolution gives no gain per section 5.4; driver-level
   tricks such as framebuffer compression or binning changes).

The user explicitly prefers lossless, then conservative lossy (labelled), then presets; and the
"binary hook" idea was on the table before ini presets made it unnecessary. Any plan should state
expected ms per step and whether 72 Hz is ever reachable on the original-exe path, or whether the port
is the real target.

## 7. Tools cheat sheet

Quest scripts (all over adb to `192.168.0.232:5555`; run from Git Bash; `export MSYS_NO_PATHCONV=1`):

- `scripts/q.sh prep|start '<exe>' '<args>' k=v...|end|pull|shot|running`: drives the debug Amphora app
  (`am start` `DebugInputReceiver` etc.). `start` sets `exe`, `args`, `set k=v|...` (Amphora settings
  such as `wine.sync=wineserver`, `wine.env=...`).
- `scripts/bench_vr.sh <tag> <sg 0-4> [warm=60] [win=20] [extra k=v...]`: writes GameUserSettings.ini
  (all `sg.*=<sg>`, vsync off, DLSS off) + Engine.ini (`captures/bench/Engine.base.ini` + `[SystemSettings]`
  from env `CVARS='r.Foo=1;r.Bar=0'`), optionally `SCALABILITY_INI=<host ini>` -> `Saved/Config/Windows/Scalability.ini`
  (removed when unset), starts the game in VR with tmwxr (pushes `out/xr/tmwxr.dll`), waits for
  `xrBeginSession` (env `BEGIN_WAIT`, default 150 s), presses gamepad A at 20 s (dismiss welcome card),
  samples 10 s, appends a row to `captures/bench_vr.tsv`, pulls tmwxr.log and the last frame dump
  (`captures/bench/<tag>/`). Env `TMWXR_EXTRA="NAME=1\nNAME2=2"` adds tmwxr env
  (`TMWXR_DUMP_FULL=1`, `TMWXR_DUMP_EVERY=150`, `TMWXR_UNTHROTTLED=1`, ...). Extra `wine.env=...`
  lines are merged into the Amphora wine env (that is how utrace is enabled:
  `MESA_GPU_TRACES=print_csv` + `MESA_GPU_TRACEFILE=/data/user/0/app.amphora/cache/amphora/tmp/utrace_%p.csv`).
- `scripts/bench_flat.sh <tag> <sg> W H [warm] [win] [extra]`: same without -vr (windowed desktop).
- `scripts/deploy_dxvk.sh [run]|--restore`, `scripts/build_dxvk.sh`, `scripts/deploy_turnip.sh`,
  `scripts/build_turnip.sh`: CI-built DXVK/Turnip deployment to `/sdcard/Download/amphora-test`.
- `scripts/set_xr_runtime.sh`: register tmwxr as ActiveRuntime in the prefix.
- `scripts/ab.sh <tag> <secs> '<args>' [k=v]`: simple boot A/B run.

Trace analysis (host Python):

- `scripts/utrace_frame.py <csv> [frame_back=2] [min_ms=0.1] prepass`: one-frame pass table (VR frames
  start at the depth prepass). `scripts/utrace_avg.py <csv> [skip_s=2]`: averaged per-pass timings over
  the steady frames at the end of the trace. `scripts/utrace_passes.py`, `scripts/utrace_summary.py`,
  `scripts/ir3_stats.py` (IR3_SHADER_DEBUG disasm stats).
- Typical utrace pull: `adb shell "run-as app.amphora sh -c 'ls -S cache/amphora/tmp/ | grep utrace | head -1'"`,
  then `adb exec-out "run-as app.amphora cat cache/amphora/tmp/<f>" > captures/bench/<tag>/utrace.csv`.

PC tools (RTX2060; RenderDoc + hidden desktop):

- `scripts/pc/run_xr.py <tag> <secs> -vr`: runs the PC game in VR through tmwxr (unthrottled with
  `TMWXR_UNTHROTTLED=1`, dumps with `TMWXR_DUMP_FULL=1 TMWXR_DUMP_EVERY=300`), saves to
  `captures/pc/xr_<tag>/`. PC `Saved/Config/Windows/Engine.ini` can take the same `[SystemSettings]`
  lines (restore from `captures/pc/Engine.ini.orig`). PC unthrottled fps depends on the menu animation
  (~92 -> 71 fps over 14 s), so compare paired runs at the same time.
- `scripts/pc/rd_xr.py <tag> [wait_s=28]`: RenderDoc capture of the PC game in VR through tmwxr on the
  hidden desktop (needs ~28 s wait: the XR session starts ~22 s after launch; earlier captures are
  blank UI frames). Produces `captures/pc/<tag>/rdc/*.rdc`, then replay with
  `the_midnight_walk/tools/rd_run.py the_midnight_walk/tools/rd/dump_capture.py`
  (`TMW_RD_CAP`, `TMW_RD_OUT`).
- `scripts/pc/capture_menu.py <tag> W H`: flat non-VR RenderDoc capture + frame; `rd_timings.py`,
  `rd_pass_times.py`, `rd_shaders.py`, `rd_samplers.py`, `rd_uavs.py`, `rd_api_calls.py`.

## 8. Quest device rules and traps

- Headset: Quest 3 at `192.168.0.232:5555`, Android 14, no root. adb daemon on the PC disappears
  between separate shell invocations, so keep a background task alive that runs adb commands (a loop
  that reconnects when missing works: `adb connect 192.168.0.232:5555` every ~20 s).
- The headset sleeps when off the charger; Wi-Fi adb then times out (`Destination host unreachable`).
  After ANY reboot `adb tcpip 5555` is lost: plug USB, `adb tcpip 5555`, `adb connect 192.168.0.232:5555`
  (same IP; verify with `adb shell ip -4 addr show wlan0`). KeepAlive (`com.mantasylum.keepalive`)
  auto-restarts after a reboot (check `pidof`). Never `adb reboot`, never force-stop KeepAlive.
- Intermittent startup hang (VR path): about 4 of 17 VR launches stalled after `xrCreateSession` and
  never called `xrBeginSession` (process alive, GPU idle, rss ~1300 MB). Retrying the same command
  works. Use `BEGIN_WAIT=45..60` and retry.
- GPU clock: normally 599 MHz with `debug.oculus.gpuLevel 5`. One run right after a reboot sat at
  456 MHz; always check the `gpu_mhz` column in `bench_vr.tsv` before comparing timings.
- GameCPU cores: 1.2-1.6; not a limiter.
- The Quest prefix keeps the last pushed `Scalability.ini` until a `bench_vr.sh` run without
  `SCALABILITY_INI` removes it. The prefix's Engine.ini / GameUserSettings.ini are rewritten every run.

## 9. Data map

- `captures/bench_vr.tsv`: VR results (failed/probe rows removed; `vr_isr_sp25` is the ISR test at 456 MHz).
- `captures/bench_flat.tsv`: flat results (includes old failed rows with fps=0).
- `captures/bench/<tag>/`: Engine.ini, GameUserSettings.ini, Scalability.ini (if any), session.log,
  tmwxr.log, frame dumps (PNG). `utrace.csv` for the runs that had utrace is local only.
- `captures/pc/`: RenderDoc captures and PC XR runs (local only, ~3 GB).
- `captures/{alphafix,alphatest,menu_black,wineserver,bench,...}`: earlier evidence from steps 1-2.

## 10. Commit history (newest first)

```
76bcc07 2026-12-16 [deepseek 1214] VR ultra-low: user-layer Scalability.ini overrides + resolution ladder to the floor
ef13399 2026-12-16 [deepseek 1214] tmwxr: TMWXR_DUMP_FULL=1 dumps the whole swapchain texture
ae114d0 2026-12-15 [deepseek 1214] VR ultra-low sweep: Low preset at ScreenPercentage 100/50/25
28c2762 2026-12-15 [quick] VR on Quest: first results, sp100 baseline, VR bench tools and registry evidence
dbfeb9f 2026-12-15 [quick] Flat-bench evidence and analysis captures (alpha fix, FXAA LOD0, relaxed barriers, TBO profile)
ce5e07a 2026-12-15 Headless OpenXR runtime (tmwxr) + PC/Quest VR bench scripts, prefix runtime registration
9fd9e99 2026-12-15 DXVK app profile: relaxed graphics barriers for TMW (distance-field streaming UAV split the base pass); trace tools
c28b4b6 2026-12-15 DXVK: per-shader LOD-0 sampling for verified shaders (UE FXAA), replaces global experiment; version string tagged with patch-set hash (invalidates DXVK shader cache)
95bc489 2026-12-15 Bench + GPU trace tools; DXVK_TMW_GRAD_LOD0 experiment patch (explicit-gradient samples -> LOD 0)
036fd9f 2026-12-15 Title screen 3D scene renders on Quest panel with DXVK opaque-alpha present fix
799fed8 2026-12-15 DXVK ARM64EC build (amphora pins) + force opaque alpha at present for Horizon OS panels
eb46874 2026-12-15 Evidence: Horizon panel compositor applies swapchain alpha (alpha-0 clear shows black)
21aa0b8 2026-12-15 ab.sh boot A/B harness; first boot: menu renders with wine.sync=wineserver (Amphora fsync deadlocks TMW)
443a4ac 2026-12-15 Turnip: poll KGSL timestamps via WAITTIMESTAMP_CTXTID (READTIMESTAMP denied on Horizon OS); q.sh force-stop before start
08f3ecd 2026-12-15 q.sh Quest helper (prep/cleanup from metro_awakening questlib)
508fe6a 2026-12-15 Turnip for Quest 3: amphora patches + Quest KGSL GPUOBJ allocator, CI build
944d144 2026-12-15 Plan
```

Commit style: subject `[deepseek 1214] ...` with a trailing `Model: Deepseek V4.1 Flash 1214` body line
for work by the deepseek agent; earlier agent work is labelled `[quick]`. Push to `origin master`.
