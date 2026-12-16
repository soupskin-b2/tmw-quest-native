# D1 results: the three floors (session 04, [deepseek 1214])

Headset: Quest 3, `192.168.0.232:5555`, GPU 599 MHz (`gpuLevel 5`), 2026-12-16 ~09:29-10:51.
All runs in run order below; timestamps are device local time (MST, UTC-7). Thermal state: the headset had
been idle before 09:29; results are only compared within a session or with interleaved A/B.

## Status
- D1.1 done (Tables 1, plus the t.MaxFPS finding that changes how headless runs must be read)
- D1.2 done (Table 2; note the GPU was not idle: vsonly at sp6.25 leaves 27 ms)
- D1.3 done (Table 3)
- D1.4 optional done (Table 4)

## Results table (handoff format)

| item | measurement | value | runs / tags | notes |
|---|---|---|---|---|
| D1.1 | GameThread busy @cpuLevel 4 / 6 | 55.0% / 54.2% | `d1_gt72_l4`, `d1_gt72_l6` | 72 fps cap active (FrameRateLimit=72, see below); 10:04-10:10 |
| D1.1 | waiting/limiter share of GameThread samples | 10.4% / 9.7% (+1.4% / +1.1% syscall dispatcher = 11.8% / 10.8%) | same | limiter spin loop only; functions listed in Table 1b |
| D1.1 | GameThread real work per frame @4 / @6 | 6.85 ms / 6.80 ms | same | 13.9 x (busy - waiting) |
| D1.2 | RenderThread ms/frame, base / vsonly | 18.17 / 15.00 ms (samples) or 23.3 / 18.6 ms (/proc/stat) | `d1_rt_base_1,2`, `d1_rt_vs_1,2` (10:17-10:32, interleaved) | split base: game code 8.24, DXVK 3.08, timing/yield 2.23, Wine PE 1.59, FEX 1.10, driver 0.94, Wine unix 0.89; vsonly: game 7.77, DXVK 2.31, timing/yield 1.40, Wine PE 1.27, FEX 0.92, Wine unix 0.63, driver 0.62 |
| D1.2 | RenderThread spinning/waiting share | 15.9% (2.90 ms) base / 12.4% (1.86 ms) vsonly | same | timing/yield 12.3%/9.3% + D3D11Query wait 3.7%/3.0% |
| D1.2 | fps and gpu_ms, base / vsonly | 29.98 fps, 33.5 ms / 37.24 fps, 27.05 ms | same | vsonly did NOT free the GPU (91% busy, fps 37, not 72); sp6.25 ultralow is geometry/fixed bound |
| D1.3 | GPU ms at sp100: total / vsonly floor | 282.4 / 75.4 | `d1_geo_base`, `d1_geo_vs` | Low preset sg 0, GPU 599 MHz; unprofiled re-read in the profile run 275.3 / 80.2 |
| D1.3 | per-pass vsonly ms (prepass, base, shadow, post, other) | prepass 16.97, 2nd depth 3.05, base+other scene 22.45, fog 1.15, shadow 0.85, compute 24.87, post/UI/bloom 0.47, rp overhead 5.62 | same | ms/frame scaled to the unprofiled frame; see Table 3 |
| D1.3 | multiview ceiling (ms saved at most) | 22.2 ms (21.7 ms if fog excluded) | same | 0.5 x (16.97 + 3.05 + 22.45 + 1.15 + 0.85) = 22.2; floor after it >= 53.2 ms |
| D1.4 | GameThread busy % per FEX setting vs baseline | baseline 50.05% (49.9/50.2); `FEX_PROFILESTATS=0` 48.7% (47.9/49.5, -2.7%); `FEX_MAXINST=5000` 49.7% (50.2/49.2, -0.7%); `FEX_MULTIBLOCK=0` 78.7% (80.9/76.5, +57%) | `d1_fex_{base,pstats,maxinst,multi}_{1,2}` | cpuLevel 4, 72 fps cap, two rounds (R1 base,pstats,maxinst,multi; R2 multi,maxinst,pstats,base), 10:33-10:50 |

## D1.1 GameThread: real cost per frame

### The frame cap: t.MaxFPS in Engine.ini does not work
The earlier headless numbers ("88% busy at 72 fps") were not taken at 72 fps. `t.MaxFPS=72` in
`Saved/Config/Windows/Engine.ini [SystemSettings]` has **no effect** in this game: on startup the game applies
`UGameUserSettings` (`GameUserSettings.cpp` `ApplyNonResolutionSettings` -> `SetFrameRateLimitCVar(
GetEffectiveFrameRateLimit())` -> `UEngine::SetMaxFPS(0)`), which overwrites the cvar with 0
(`FrameRateLimit=0.000000` in the GameUserSettings.ini that `bench_vr.sh` pushes). Headless runs were therefore
running **uncapped**.

Evidence (headless CPU probe, `captures/bench/d1_probe_*`, GameThread % of one core from `/proc/stat`):

| run | setting | GameThread @cpuLevel 6 | @cpuLevel 4 |
|---|---|---|---|
| `d1_probe_72` | Engine.ini `t.MaxFPS=72` | 66.8% | 86.8% |
| `d1_probe_0` | Engine.ini `t.MaxFPS=0` | 66.4% | 87.4% |
| `d1_probe_40` | Engine.ini `t.MaxFPS=40` | 65.8% | 86.6% |
| `fl40` | **GameUserSettings `FrameRateLimit=40`** | **25.0%** | **26.0%** |

With `FrameRateLimit` in GameUserSettings.ini the cap works: at 40 fps the GameThread drops to ~25% of a core
(0.25/40 = 6.25 ms on-CPU per 25 ms frame at cpuLevel 6, 6.5 ms at cpuLevel 4). `scripts/fexprof.sh` (headless
mode) was fixed to write `FrameRateLimit=${MAXFPS:-72}` into GameUserSettings.ini and push it (before this fix the
prefix's stale GameUserSettings.ini was in effect). `scripts/headless_quest.sh` had the same issue and was fixed
the same way before D1.4; any headless run before that was uncapped.

### Measurement at 72 fps (cap working)
Runs `d1_gt72_l4` (10:04-10:07, cpuLevel 4 -> 1920 MHz) and `d1_gt72_l6` (10:07-10:10, cpuLevel 6 -> 2208 MHz):
`CPULEVEL=4|6 bash scripts/fexprof.sh d1_gt72_l4|l6 15 headless` with the fixed fexprof.sh; simpleperf 1000 Hz,
15 s; `threads.sh` right after.

- GameThread off-CPU gaps: 72 per second > 5 ms, mean 9.4 ms (l4) / 9.0 ms (l6) -> one `Sleep(ms)` per frame,
  plus a short on-CPU spin. The limiter is working and the game is at 72 fps in both runs.
- GameThread busy (threads.txt): **55.0%** at cpuLevel 4, **54.2%** at cpuLevel 6 -> 7.64 ms / 7.53 ms on-CPU
  per 13.9 ms frame (0.550 x 13.9, 0.542 x 13.9).
- Limiter / waiting share of GameThread samples (Table 1b): **10.45%** (486/4649) at cpuLevel 4, **9.73%**
  (435/4469) at cpuLevel 6. Add the Wine unix syscall-dispatcher frames those calls go through
  (`ntdll.so+0x5c8e0..0x5c9d0`, 1.4% / 1.1%) -> 11.8% / 10.8%.

Table 1b. GameThread samples counted as limiter / waiting, `d1_gt72_l4` / `d1_gt72_l6`:

| function | samples l4 / l6 | share l4 / l6 | why it is waiting |
|---|---|---|---|
| `libc.so:getrusage` | 171 / 151 | 3.68% / 3.38% | called by Wine `NtYieldExecution` before and after `sched_yield` |
| `[vdso]:__kernel_clock_gettime`, `libc.so:clock_gettime`, `ntdll.so:NtQueryPerformanceCounter` | 108+8+10 / 97+7+2 | 2.71% / 2.37% | `FPlatformTime::Seconds()` in the limiter's `while (Seconds() < WaitEndTime)` loop |
| `libc.so:sched_yield` | 74 / 83 | 1.59% / 1.86% | the yield itself, from `NtYieldExecution` |
| `exe:0x36349a0` | 41 / 41 | 0.88% / 0.92% | `UEngine::UpdateTimeAndHandleMaxTickRate` (references `MaxTickRateHandler`, calls `SleepNoStats`) |
| `ntdll.so:NtYieldExecution` | 39 / 34 | 0.84% / 0.76% | Wine's `NtYieldExecution` (the `SwitchToThread` target) |
| `ntdll.so:@plt` | 35 / 20 | 0.75% / 0.45% | PLT thunks for the libc calls above |
| **clear set** | **486 / 435** | **10.45% / 9.73%** | |
| `ntdll.so+0x5c8e0..0x5c9d0` (syscall dispatcher) | ~65 / ~50 | 1.4% / 1.1% | register save + syscall table lookup for those syscalls |
| **including dispatcher** | ~551 / ~485 | **11.8% / 10.8%** | |

How the limiter spends the frame (UE 5.3 `UEngine::UpdateTimeAndHandleMaxTickRate`, `UnrealEngine.cpp:2491`;
`FWindowsPlatformProcess::SleepNoStats`: ms==0 -> `SwitchToThread`, else `Sleep(ms)`):
WaitTime = 13.9 ms - work. WaitTime > 5 ms -> `SleepNoStats(WaitTime - 2 ms)` (off-CPU for ~5-6 ms per frame, the
72 gaps/s above), then `while (FPlatformTime::Seconds() < WaitEndTime) SleepNoStats(0)` -> `SwitchToThread` ->
Wine `NtYieldExecution` = `getrusage` + `sched_yield` + `getrusage`, looped for ~0.8 ms until the deadline.
That spin is the ~10% above.

Real work per frame = 13.9 ms x (busy fraction - waiting fraction):
- cpuLevel 4: 13.9 x (0.550 - 0.550 x 0.1045) = **6.85 ms** (6.74 ms if the dispatcher entries are included)
- cpuLevel 6: 13.9 x (0.542 - 0.542 x 0.0973) = **6.80 ms** (6.74 ms including dispatcher)

Both levels give the same ~6.8 ms; the clock difference (1.92 vs 2.21 GHz) is inside the run-to-run noise
(threads.sh busy 55.0 vs 54.2% at the 72 fps cap). This agrees with the VR number in the plan (GameThread ~7.2 ms
per frame at 30 fps in `captures/fexprof/vr_warm`): there is no hidden spin in the headless profile and no
contradiction left. In VR the GameThread is throttled by the frame pipeline to 30 fps and uses 0.22 cores; at 72
fps (cap working) it uses 0.55 cores; uncapped it saturates at ~102% (cpuLevel 4).

### Uncapped reference runs (before the cap was found to be dead)
Runs `d1_gt_l4` (09:31-09:34, cpuLevel 4) and `d1_gt_l6` (09:34-09:37, cpuLevel 6), uncapped (FrameRateLimit=0):
- `threads.txt`: GameThread **101.6%** (l4) / **77.8%** (l6); cpufreq 1920 / 2208 MHz.
- GameThread samples 11109 (l4) / 8736 (l6), flat: top function `exe:0x39c3a70` (AngelScript VM, strings
  "Overflow in exponent operation", "Unbound function called") 2.3% / 2.2%; nothing above 2.3%.
- Limiter samples: `exe:0x36349a0` 7 (0.06%) / 5 (0.06%); `getrusage` 2 / 1; `sched_yield` 1 / 0;
  `NtYieldExecution` 1 / 0. The limiter is inactive (WaitTime = 0, t.MaxFPS = 0 and smoothing off).
- GameThread off-CPU gaps are short (2.2 ms mean, 233-342 per s) and not periodic = waits for task-graph work,
  not the limiter. Category table l6: game code 90%, Wine PE DLLs 4%, Wine unix + libc 3%, FEX runtime 3%,
  timing/yield 0%.
- The busy fraction here is fps x real work; with ~6.8 ms real work per frame it implies ~130-150 fps (l4) /
  ~110-120 fps (l6). It is not 72 fps and must not be multiplied by 13.9 ms.

Table 1a. Category split of GameThread samples (fexprof.py `== categories`):

| run | cores (samples/15s/1000) | game code | timing/yield | Wine PE | Wine unix+libc | FEX runtime | other |
|---|---|---|---|---|---|---|---|
| `d1_gt72_l4` | 0.31 | 77% | 9% | 5% | 5% | 4% | 0% |
| `d1_gt72_l6` | 0.30 | 78% | 8% | 6% | 5% | 4% | 0% |
| `d1_gt_l4` (uncapped) | 0.74 | 89% | 0% | 4% | 3% | 3% | 0% |
| `d1_gt_l6` (uncapped) | 0.58 | 90% | 0% | 4% | 3% | 3% | 0% |

(Note: sample counts under-count /proc/stat cores on this device: ~0.63-0.78 of the threads.sh cores. Shares are
from samples, busy fractions in the table above are from `threads.sh`.)

Files: `captures/fexprof/{d1_gt_l4,d1_gt_l6,d1_gt72_l4,d1_gt72_l6}/` (samples.txt, functions.tsv, threads.txt,
summary.txt, cpufreq.txt, pid), probes in `captures/bench/d1_probe_{72,0,40}`, `captures/bench/d1_probe_fl40`.
Probe and analysis scripts were scratch only: `.oak/tmp/temp4/{probe_headless.sh,gt_wait.py,gt_gaps.py}`.

## D1.3 GPU geometry floor, by pass (Low preset, sg 0, r.ScreenPercentage=100, GPU 599 MHz)

Runs: `python scripts/tmw.py profile d1_geo_vs --cvars 'r.ScreenPercentage=100' --ini 'vsonly fs.*' --secs 30`
(10:10-10:13) and `python scripts/tmw.py profile d1_geo_base --cvars 'r.ScreenPercentage=100' --secs 30`
(10:13-10:16), same order as handoff. `captures/bench_vr.tsv` rows:

| tag | fps | frame_ms | gpu_ms | gpu_max | gpu_busy | gpu_mhz | game_cpu_cores |
|---|---|---|---|---|---|---|---|
| `d1_geo_base` | 3.54 | 282.5 | 282.4 | 301.9 | 99% | 599 | 1.22 |
| `d1_geo_vs` | 13.36 | 74.9 | 75.4 | 131.6 | 97% | 599 | 1.48 |

Unprofiled re-read inside the profile run (`unprofiled gpu_ms`): 275.3 (base) / 80.2 (vsonly). The profiled
window's own cadence: base 3.4 fps (smallest key count 6.8/s = 2 draws/frame), gpu 964.9 ms/s = 283.8 ms/frame;
vsonly 12.2 fps, gpu 861.9 ms/s = 70.6 ms/frame (the timestamps themselves distort a pixel-bound frame a bit).

`tmw.py report --by pass` groups by *frame-buffer size*, not by UE pass (the hook keys carry no pass name):
`pass 3360x1760` 57.8% of vsonly, `cs` 28.9%, `pass 512x512` 0.8%, `pass 256x256` 0.3%, `pass 2048x2048` 0.3%.
So the per-pass table below was built from the per-draw keys (resolution, VS, FS, `vsonly` flag) and the pass
structure of the same settings from the session-02 Turnip utrace (`captures/bench/vr_low_sp100/utrace.csv`,
ordered pass list: 197-draw depth pass 11.6 ms, 211-225-draw second depth pass 1.06 ms, 512x512 shadow 28 draws
0.40 ms, 256x256 15 draws 0.21 ms, 8-draw att=2 pass 1.20 ms, 48-draw att=4 pass 1.9-2.2 ms, 199+30+79-draw
base/translucency RPs 88.8+4.2+64.7 ms, post/UI/bloom/compute). `tmw.py report --by vs` tables are kept in the
`tmw_hooks.ini`/`prof.txt` files.

Table 3. Profile keys grouped into passes, ms per frame (share x unprofiled frame_ms = 283.6 / 75.4), from
`captures/bench/{d1_geo_base,d1_geo_vs}/prof.txt` window 1 (10 s; 169 / 142 keys):

| pass group | keys / draws per frame | base ms | vsonly ms | vsonly share | note |
|---|---|---|---|---|---|
| depth prepass (depth-only, 12 VSs) | 12 keys, 225 draws | 16.45 | 16.97 | 22.5% | vertex-bound; utrace pass-level time 11.6 ms on 197 draws |
| second depth pass (depth-only, vs.095e951b) | 1 key, 212 draws | 2.81 | 3.05 | 4.0% | vertex-bound; utrace pass-level time 1.06 ms |
| scene draws with FS at 3360x1760 (base pass, att=4 velocity/DFAO, 8-draw pass, non-fog translucency) | 42 keys, 270 draws | 141.77 | 22.45 | 29.8% | vertex-bound after vsonly |
| fog cards (vs.e4a4a943 fs.a87537a6) | 1 key, 74 draws | 89.36 | 1.15 | 1.5% | 88.2 ms of fragment work |
| shadow (512x512 28 draws + 256x256 15 draws) | 9-11 keys, 43-44 draws | 0.71 | 0.85 | 1.1% | Low preset |
| compute (cs) | 27-29 keys, 125-131 dispatches | 23.99 | 24.87 | 33.0% | not touched by vsonly; same in both (+/-3%) |
| bloom / small materials (2048x2048, 264x264) | 3-6 keys | 1.36 | 0.22 | 0.3% | |
| post / small passes (other sizes, incl. 840x440, 420x220, ...) | 15-21 keys | 0.62 | 0.23 | 0.3% | |
| UI 1280x720 | 2 keys, 2 draws | 0.28 | 0.02 | 0.0% | |
| rp_begin + rp_end 3360x1760 | 2 keys, ~29 events | 5.27 | 5.16 | 6.8% | render-pass begin/end fixed cost |
| rp_begin + rp_end other sizes | 28-42 keys | 0.77 | 0.46 | 0.6% | |
| **total** | | **283.40** | **75.45** | 100% | bench gpu_ms 282.4 / 75.4 |

Top single keys, base (`--by key`, ms/frame): fog `vs.e4a4a943 fs.a87537a6` 89.36 (31.5%); `vs.cf6836d6
fs.dadef892` 29.21 (10.3%, 2 draws/frame, drops to 0.12 ms with vsonly = heavy pixel shader on big geometry);
`vs.2847031e` (base VS) with 20 FS variants 49.74 total (largest single FS 13.07 `fs.5ec50f61`, 9.70
`fs.2543942a`); `vs.a0c2b87b fs.43acf349` 9.87; `vs.ab8f49d1 fs.253dfcc5` 9.05; `vs.61af796d fs.8c7e67e4` 7.09
(36 draws/frame); `vs.7118255f fs.4543e73a` 7.37; `vs.76f1f5bd fs.df7b84a5` 6.30; `vs.4b7cbfdf fs.25d639fa`
5.76 (51 draws/frame); `cs.4fabd4cd` 12.79; `cs.85bff47e` 4.37. After vsonly the top 3360x1760 keys are `vs.ab8f49d1 fs.253dfcc5` 7.74 (2 draws; base 9.05, so 7.7 ms of it
was already vertex/fixed work, only 1.3 ms pixels) and `vs.03e450d3 -` 6.17 (68 draws of the depth passes).

Multiview ceiling (handoff rule: half of the vertex-bound time in the passes drawn once per eye: prepass, base
pass, shadows):
- vertex-bound (vsonly) time of once-per-eye passes = 16.97 (prepass) + 3.05 (second depth) + 22.45 (scene draws
  with FS) + 1.15 (fog cards, also drawn per eye) + 0.85 (shadow) = **44.47 ms** (43.32 ms without fog).
- ceiling = 44.47 / 2 = **22.2 ms** (21.7 ms without fog) saved at most, i.e. 7.8% of the 282 ms frame at sp100.
- floor after multiview >= 75.4 - 22.2 = **53.2 ms** at sp100 Low; the compute (24.9 ms), post/UI/bloom (0.5 ms)
  and render-pass overhead (5.6 ms) are not vertex work and would stay.
- This is an upper bound: it assumes the per-eye vertex work itself halves. Real multiview (two views in one
  draw) mostly removes per-eye draw submission/binning and lets the driver share vertex fetch, not the per-view
  vertex transform. Not measurable on the cooked shaders anyway (PLAN 1: instanced stereo unusable).

Not done: the PLAN's extra "lossless cvar" sweep (e.g. removing the depth prepass) was not in the handoff's D1.3
list and was skipped for time; no cvars that change the image were tried.

## D1.2 RenderThread: cost per frame (VR, sp6.25, ultra-low sg, GPU 599 MHz)

Runs, interleaved A B A B (all `scripts/fexprof.sh <tag> 15 vr`, i.e. `bench_vr.sh fexprof_<tag> 0 40 5`,
`SCALABILITY_INI=scripts/Scalability.ultralow.ini`, `r.ScreenPercentage=6.25`, 15 s simpleperf at 1000 Hz):

| tag | time | hooks | fps | frame_ms | gpu_ms | gpu_max | gpu_busy | gpu_mhz | game_cpu_cores | RT threads.txt | RT samples -> ms/frame |
|---|---|---|---|---|---|---|---|---|---|---|---|
| `d1_rt_base_1` | 10:17-10:21 | none | 29.93 | 33.4 | 33.6 | 82.1 | 93% | 599 | 1.78 | 70.4% | 8162 = 0.54 c -> 18.17 |
| `d1_rt_vs_1` | 10:21-10:24 | `vsonly fs.*` | 37.18 | 26.9 | 27.2 | 78.0 | 91% | 599 | 1.93 | 68.2% | 8433 = 0.56 c -> 15.12 |
| `d1_rt_base_2` | 10:24-10:28 | none | 30.02 | 33.3 | 33.4 | 78.8 | 93% | 599 | 1.79 | 69.4% | 8183 = 0.55 c -> 18.17 |
| `d1_rt_vs_2` | 10:28-10:32 | `vsonly fs.*` | 37.30 | 26.8 | 26.9 | 70.3 | 91% | 599 | 1.95 | 70.0% | 8327 = 0.56 c -> 14.88 |

`vsonly fs.*` was active in the two `vs` runs (pushed as `/sdcard/Download/amphora-test/tmwxr/tmw_hooks.ini`,
env `TMW_HOOKS` set, 3-line ini `profile 1 / window 10 / vsonly fs.*` in `captures/fexprof/<tag>/tmw_hooks.ini`).

**The GPU was not freed.** gpu_ms only went 33.5 -> 27.05 ms (-6.5 ms), GPU still 91% busy, and fps only
29.98 -> 37.24, nowhere near 72. The sp6.25 ultra-low frame is geometry + compute + fixed-pass bound (~27 ms):
at 105x55 per eye there is almost no fragment work left to remove (the same conclusion as D1.3, where all-FS
off at sp100 leaves 75.4 ms). So both rows are still GPU-throttled; the RenderThread cost below is "at 30 fps"
and "at 37 fps", not "with the GPU idle". The RenderThread is not the frame limiter in either case (it is busy
0.55-0.70 of a core and the framerate follows gpu_ms).

Table 2. RenderThread, mean of the two runs of each kind. `fexprof.py` category table shares x RenderThread
ms/frame (= cores x frame_ms, 0.54-0.56 cores in both kinds):

| category | base % (ms/frame) | vsonly % (ms/frame) |
|---|---|---|
| game code (FEX) | 45.4% (8.24) | 51.8% (7.77) |
| DXVK (`d3d11.dll`/`dxgi.dll`) | 17.0% (3.08) | 15.4% (2.31) |
| timing/yield (getrusage, clock_gettime, sched_yield, NtYield) | 12.3% (2.23) | 9.3% (1.40) |
| Wine PE DLLs | 8.8% (1.59) | 8.5% (1.27) |
| FEX runtime | 6.0% (1.10) | 6.1% (0.92) |
| Vulkan driver (libvulkan_freedreno, winevulkan) | 5.2% (0.94) | 4.2% (0.62) |
| Wine unix + libc | 4.9% (0.89) | 4.2% (0.63) |
| other | 0.5% (0.10) | 0.6% (0.08) |
| **sum** | **18.17** | **15.00** |

Top RenderThread functions (share of its samples; base / vsonly): `[vdso]:__kernel_clock_gettime` 5.4 / 4.4%,
`exe:0x2251c50` (D3D11Query wait, `D3D11Query.cpp`) 3.8 / 3.5%, `libc.so:getrusage` 3.9 / 3.0%,
`libc.so:sched_yield` 2.1 / 1.6%, `NtYieldExecution` 0.9 / 0.9%, `ucrtbase.dll+0xf0300` 3.0 / 3.1%,
`ntdll.dll+0xb8d00` 1.5 / 1.2%, `d3d11.dll+13b548` 1.6 / 1.4%.

Spinning / waiting share of RenderThread samples = timing/yield + `exe:0x2251c50`:
- base: timing/yield 12.4% + 12.2% = 12.3% mean (2.23 ms) + D3D11Query 3.8% + 3.5% = 3.7% mean (0.66 ms) =
  **15.9%** (2.90 ms/frame).
- vsonly: 9.9% + 8.8% = 9.3% (1.40 ms) + 3.5% + 2.6% = 3.0% (0.45 ms) = **12.4%** (1.86 ms/frame).

Notes on the units: simpleperf samples under-read /proc/stat on this device by ~20-25% (total samples here
20355/22310/... = 1.36-1.49 cores vs `threads.txt` total 1.67-1.93 cores). `threads.txt` says RenderThread_0
70.4/69.4% (base) and 68.2/70.0% (vsonly); x frame_ms that is **23.3 ms/frame base and 18.6 ms/frame vsonly**
(mean of the two runs). The handoff asks for the `fexprof.py` table (samples) figure: **18.17 / 15.00 ms/frame**.
Either way the RenderThread is 15-23 ms/frame against a 13.9 ms 72 Hz budget (15.0 ms is at 37 fps with the GPU
still 27 ms; non-timing non-query work alone is 15.00 - 1.40 - 0.45 = 13.15 ms), so it does not fit 72 Hz and
does not meet the ~11 ms G1 target. It scales with the frame: dropping fps 30 -> 37 (-20% frame time) cut
RenderThread 18.17 -> 15.00 ms (-17%), so part of its cost is GPU-wait / per-frame sync that would grow back at
72 Hz.

## D1.4 (optional) FEX settings that don't change behaviour

`bash scripts/headless_quest.sh d1_fex_<name>_N 4 15 [wine.env line]` at cpuLevel 4 (1920 MHz), 72 fps cap
active (headless_quest.sh fixed first, see SESSION.md). GameThread busy % from `threads.txt`. Two rounds,
round 1 order base, pstats, maxinst, multi; round 2 reversed (multi, maxinst, pstats, base). 10:33-10:50.
Each run 2-3 min apart; device clock in RESULTS.md is the headset's.

| setting | run 1 | run 2 | mean | vs baseline | total cores (r1/r2) |
|---|---|---|---|---|---|
| baseline (no extra wine.env) | 49.9% | 50.2% | 50.05% | | 0.73 / 0.74 |
| `FEX_PROFILESTATS=0` | 47.9% | 49.5% | 48.70% | -1.35 pts (-2.7%) | 0.70 / 0.73 |
| `FEX_MAXINST=5000` | 50.2% | 49.2% | 49.70% | -0.35 pts (-0.7%) | 0.74 / 0.73 |
| `FEX_MULTIBLOCK=0` | 80.9% | 76.5% | 78.70% | +28.65 pts (+57%) | 1.72 / 1.13 |

- The env line reached the game in every run (session.log: `amphora: env FEX_... [wine.env]`), and the baseline
  runs had none of them.
- `FEX_PROFILESTATS=0`: -2.7% on the mean, but the two runs spread 47.9-49.5% while baseline spreads 49.9-50.2%
  -> at best a small gain (~1-2%, inside the noise of this setup; the spread of the two pstats runs is 1.6 pts).
- `FEX_MAXINST=5000`: no change (49.7% vs 50.05%, spread overlaps baseline).
- `FEX_MULTIBLOCK=0`: clearly slower as expected (+57%, 78.7% vs 50.05%); run 1 also spawned a `FEX:DiskCache`
  thread at 55.3% of a core (0.55 cores; run 2 did not show it, total 1.13 vs 1.72 cores). This confirms the
  method: a real regression in FEX translation shows up as a large GameThread busy change.
- Conclusion: none of the three safe settings gives a usable GameThread win (PROFILESTATS=0 within noise).
