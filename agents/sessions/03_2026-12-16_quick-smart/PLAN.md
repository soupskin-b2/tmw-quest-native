# Plan after the 2026-12-16 session: what we know, the next design step, and the branches

Written 2026-12-16 09:20 by [quick]. Builds on `../02_2026-12-15_deepseek-v4.1-flash-1214/HANDOFF.md` (state after steps 1-5) and `DIRECTION.md`
(budget, shader-transplant proposal, hook design). Goal unchanged: the unmodified UE exe of The Midnight Walk on
Quest 3 at 72 fps, 1680x1760 per eye, no AppSW, visual parity first (lossless, then labelled conservative lossy,
then presets), runtime behaviour exactly like the normal exe.

## 1. What we know (measured; source in brackets)

### GPU (title scene, VR through tmwxr, 2 x 1680x1760, 599 MHz)
| fact | number | source |
|---|---|---|
| Low preset, sp100 | 231-285 ms/frame (thermal drift: 235 last night, 281-285 today) | `bench_vr.tsv`, `results.jsonl` |
| target | 13.9 ms: a 17-20x gap | |
| EasyFog translucency shader `fs.a87537a6` | 37% of the profile; skipping it saves 87.6 ms | `tmw.py ablate` |
| next shader `fs.dadef892` | -28 ms when skipped | ablate |
| all pixel shaders `vsonly` | 77.8 ms left = geometry + fixed passes floor at sp100 | ablate |
| ultralow + sp6.25 (105x55/eye, pixels ~free) | 33-43 ms, GPU-bound (busy 93%) | `fexprof_vr_*`, `vr_ultralow_sp6_25` |
| geometry | 2.15M tris/eye, eyes drawn separately in prepass and base pass; base VS ~525 instr, 17 texel fetches | HANDOFF 4.3 |
| instanced stereo | not usable (cooked shaders) | HANDOFF 5.5 |
| Godot port, same GPU, same scene | ~21 ms at SSIM ~0.96 (multiview, culling, fog early-outs, baked constants) | DIRECTION 3 |

So even with free pixels, the exe's renderer sits at ~33 ms (2.4x over budget) on geometry plus fixed work alone.

### CPU (headset under FEX)
| fact | number | source |
|---|---|---|
| VR ultralow sp6.25 at 30 fps | RenderThread 67% of a core = ~22 ms CPU per frame, GameThread 22% = ~7 ms/frame, workers ~45% total, dxvk-cs 12% | `captures/fexprof/vr_warm/threads.txt` |
| where all-thread samples go | translated game code 58%, DXVK 11%, Wine PE DLLs 8%, Vulkan driver 7%, Wine unix + libc 6%, clock/yield syscalls 6%, FEX runtime 4% | `fexprof.py vr_warm` |
| RenderThread detail | 46% game code, 17% DXVK, 12% `clock_gettime`/`getrusage`/`sched_yield`, D3D11Query wait 3.7% | same |
| workers | ~19% of their samples in one TaskGraph scheduler function (exe 0xb5c250, contains `pause`: idle spin) | same |
| GameThread | flat profile; AngelScript VM (exe 0x39c3a70) is the top single function at 1.8% | same |
| headless `-nullrhi`, t.MaxFPS=72 | GameThread 88% busy at 1.92 GHz (12.2 ms/frame), 68% at 2.21 GHz | `captures/bench/quest_nullrhi` |
| PC `-nullrhi` | world ticks identically to a normal run (same animated components, same MIDs) | `captures/pc/headless` |

Open contradiction: in VR the GameThread spends ~7 ms per frame, but headless at 72 fps it is 88% busy (12 ms).
The likely explanation is UE's frame limiter, which sleeps and then spin-waits the remainder of the frame, but that
isn't verified. It decides whether the hybrid branch fits the CPU budget, so it is the first thing to settle.

### Method results
- The **FEX profiler** works on a normal launch: simpleperf as the app uid plus a walk of FEX's JIT code buffers
  (block tail = guest RIP), checked 2304/2304 against FEX's own perf map. `scripts/fexprof.sh`, `fexprof.py`,
  `exe_names.py`. The FEX perf-map mode (`NAMING=1`) hangs the game at startup in about half the runs.
- **Native replacement** works as a method: Niagara `SampleVectorField` rewritten in C is bit-identical to the
  x64 ISPC kernel, both on the PC (50k cases) and on the headset against the original running under FEX (20k cases,
  0 mismatches even without the safety-net hand-back). But it only **breaks even** on speed (76.6 vs 76.7 ns per
  sample): FEX translates vectorised AVX code well. Native wins must come from code that FEX translates badly
  (scalar, branchy, heavy on loads and stores under TSO, indirect calls), not from SIMD kernels. The in-game hook
  isn't built.
- The exe is built from `UEAS_Release_V6`, i.e. the Hazelight UnrealEngine-Angelscript fork, not stock 5.3.2. Any
  native replacement must be checked against that fork's source (or against the exe itself, as the oracle test does).
- **DXVK hooks**: profile, skip, vsonly and replacement by SPIR-V hash (`patches/dxvk/tmw-hooks.patch`). Dumping is
  verified on the device; replacing a shader is not yet tested on the device.
- **Thermal**: the same scene drifts by 20% between sessions, so only interleaved A/B runs are valid. Spinning
  threads (workers, RenderThread) cost power and therefore heat.

## 2. What it implies

The budget has two walls, and both have to fall for the exe's own renderer to reach 72 Hz:
- **GPU:** fog and the base-pass shaders are the big pixel costs and are fixable losslessly in part. But the
  geometry and fixed floor (~33 ms) is above budget before any pixel is shaded. The only known big lossless lever
  there is drawing both eyes at once (multiview), which the cooked shaders don't support; DXVK would have to merge
  the two eyes' draw streams. That is a research project with an uncertain outcome.
- **CPU:** the RenderThread does ~19-22 ms of work per frame under FEX against a 13.9 ms budget, part of it
  spinning and waiting.

The Godot port proves the scene can be drawn at near parity in ~21 ms, using rendering techniques the exe's renderer
can't use. That points at a hybrid: keep the exe for everything that is game behaviour, and let a native renderer
draw it. Before choosing, one cheap round of measurements can settle which walls are real.

## 3. Next design step: D1, measure the three floors (one or two headset sessions, existing tools)

Each answer feeds a gate in section 4. Use interleaved A/B runs, check `gpu_mhz`, and note battery temperature.

1. **GameThread true cost**: run `fexprof.sh <tag> 15 headless` (the headless mode exists). Find the
   frame-limiter spin (FPlatformProcess::Sleep / spin loop: look for the same `pause` pattern or
   `QueryPerformanceCounter` loops in the top functions). Repeat with `t.MaxFPS=0` and read the uncapped fps.
   Output: GameThread ms/frame without the limiter, at cpuLevel 4 and 6.
2. **RenderThread floor**: VR, sp6.25, all fragment shaders `vsonly` through `tmw_hooks.ini` (GPU nearly idle)
   and `t.MaxFPS=72`. Profile with `fexprof.sh`. Output: RenderThread ms/frame with no GPU waits, split into real
   work, spin/timing, DXVK and translated UE code.
3. **GPU geometry floor, broken down**: at sp100 with all FS `vsonly`, ablate pass by pass (prepass, base,
   shadow, post, fixed) using the profiler's per-draw times. Estimate the multiview ceiling as half of the
   per-eye vertex work. Also try the lossless cvars that remove work without changing pixels (e.g. whether the
   depth prepass can go without changing the image), each checked by frame dump.
4. **(optional, parallel) FEX/Wine settings A/B** (the user's item 2): `ProfileStats=0`, `MaxInst`, `Multiblock`,
   wine sync modes. These change no behaviour; any gain carries over to every branch.

## 4. Gates and branches

```
D1 results
 |-- G1: GPU floor (geometry + fixed, after lossless levers, multiview counted only if proven) <= ~8 ms
 |       AND RenderThread work <= ~11 ms (or a credible route to it)?
 |      yes --> Branch A: the exe's own renderer
 |      no  --> Branch B: hybrid (exe = game, native renderer)
 |-- G2 (both branches): GameThread true cost <= ~11 ms at an acceptable cpuLevel?
        no  --> Branch C runs alongside: make the CPU side fit
```

### Branch A: the exe's own renderer (only if G1 passes)
1. Test the shader-replacement hook on the device with a no-op replacement (it must be bit-exact).
2. Fog early-out (`fs.a87537a6`, both final variants `804b68e648b235d7`, `c3f1b3fc96087393`): lossless discard
   where the layer contributes nothing. Measure with interleaved A/B.
3. Parity harness MVP (DIRECTION 5C): x64 DXVK on the PC, RenderDoc capture, replay with the replacement swapped
   in, metrics, review card. Self-test first.
4. Base-pass shaders by the cost table; VS optimisation (GPUScene fetches); Qualcomm vs Turnip driver A/B
   (DIRECTION 8).
5. The multiview-in-DXVK research item, only once the numbers say it is the remaining gap.
6. Then labelled conservative lossy cards (fp16, baked noise) for user review, then presets.
- Exit criterion: if after fog plus the top 5 shaders the projected total is still more than 2x over budget,
  move to Branch B.

### Branch B: hybrid "Render(State)" (if G1 fails, which is the expected outcome)
The exe runs exactly as shipped, with `-nullrhi` on the headset, as the authority for game logic, AngelScript,
sequencer, animation, physics, audio and input. A native renderer (the Godot port's renderer) draws the frame from
a per-frame state snapshot.
1. **State contract (design, PC first)**: what the renderer needs per frame. That is camera/HMD views, component
   transforms and visibility, MID parameters, lights, skeletal poses, and Niagara particle state.
   `the_midnight_walk/tools/ue_runtime_scene.py` already walks GUObjectArray on the PC for most of it. List what
   `-nullrhi` loses that is visible:
   - **GPU-simulated Niagara**: doesn't run without an RHI. CPU sims are fine.
   - **Slate/UMG UI** (menus, subtitles): not drawn, needs its own channel.
   - **Render-thread-only state**: anything that exists only on the render thread.
   That list is the main risk of this branch; measure it on the PC before building anything.
2. **Exporter**: an in-process x64 module (tmwxr.dll is already loaded into the game) that writes the snapshot at
   the end of each game frame into shared memory or a localhost socket (Wine winsock works).
3. **B1 on the PC**: exe `-nullrhi` plus exporter plus Godot on the PC; compare Godot's frame with the normal
   exe's frame at the same state (the Godot project's SSIM tooling).
4. **B2 on the Quest**: Wine process plus the Godot APK. Godot owns the real OpenXR session and feeds the HMD
   pose back to the exe through the headless tmwxr runtime, which already supplies poses. Measure end-to-end
   latency; no interpolation, as the user wants.
- Parity question for the user: game behaviour stays exactly the exe's; the image comes from a reimplemented
  renderer, judged by measured parity. This needs an explicit yes from the user before B starts.

### Branch C: CPU fit (runs alongside A or B when G2 fails)
1. FEX/Wine settings that don't change behaviour (D1.4), plus cpuLevel 6 cost/thermal trade-off.
2. **Target-selection metric** for native replacements: per function, samples x (FEX host bytes / guest bytes),
   computed from the code dumps (block tails hold Size and GuestSize). Replace what FEX expands most, not what
   is merely hot.
3. **First real native target candidates**:
   - The AngelScript VM (exe 0x39c3a70): an interpreter loop, a classic bad case for translators. The Godot
     port already has a native AngelScript VM, and the fork's source is open.
   - Frame-limiter and worker spins: these are not work. They can be replaced by proper waits, which saves
     power and heat without changing behaviour.
4. **Hook mechanism** (not built): an ARM64EC DLL loaded by tmwxr.dll, patching the x64 function's first bytes
   with a jump to an ARM64EC export. FEX's `ExitFunctionEC` enters native code through the EC bitmap plus the
   entry-thunk offset at fn-4, which clang emits for exports. Every replacement keeps an oracle test like
   `native/vectorfield/vf_test.c` (PC plus headset) and falls back to the original code for edge cases.

## 5. Open questions for the user
- Is Branch B acceptable in principle (exe behaviour exact, image from a native renderer with measured parity)?
  It is the only path the current numbers point to for 72 Hz at full resolution without lossy cuts.
- Can the vectorfield hook be skipped? It gives nothing on speed; the method is proven without it.

## 6. Housekeeping facts for whoever continues
- adb: the server dies when a shell exits. Keep `adb -a nodaemon server start` running as a background task,
  then `adb connect 192.168.0.232:5555`.
- After any headset run: `scripts/q.sh end` / `cleanup`. Never `adb reboot`, never touch `com.mantasylum.keepalive`.
- `fexprof.sh` moves the game's FEX cache aside only with `NAMING=1`. If such a run dies, check for
  `cache/amphora/games/10b7b3cacdbb/fex-emu.bak` on the headset and move it back.
- Intermittent VR startup hang before `xrBeginSession` (about 1 in 4 runs): retry.
- Commits are tagged with the agent's name; nothing is pushed.
