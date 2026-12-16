# Session 04: [deepseek 1214], DeepSeek V4.1 Flash 1214, 2026-12-16 ~09:29-11:05

Working with the user through Oak. Commits are tagged `[deepseek 1214]`, body "Work by: [deepseek 1214] (DeepSeek V4.1 Flash 1214)".

## Task
D1 from `../03_2026-12-16_quick-smart/HANDOFF.md`: measure the three floors (D1.1 GameThread real cost,
D1.2 RenderThread cost per frame with GPU almost idle, D1.3 GPU geometry floor by pass, optional D1.4 FEX
settings). Stop at the gates; no branch work. Results in `RESULTS.md`.

Commit: `[deepseek 1214] D1: measure the three floors` (the commit ending this session, HEAD; hash changes when amended).

## Results (short; full tables in RESULTS.md)
- D1.1: GameThread 55.0% / 54.2% busy at 72 fps cap (cpuLevel 4 / 6); limiter spin 10.4% / 9.7% of its samples;
  real work 6.85 / 6.80 ms/frame. t.MaxFPS in Engine.ini does nothing; GameUserSettings FrameRateLimit is the knob.
- D1.2: RenderThread 18.17 ms/frame base (30 fps) / 15.00 ms/frame vsonly (37 fps), samples basis (/proc/stat
  23.3 / 18.6). vsonly did not free the GPU (33.5 -> 27.05 ms, 91% busy) so both are GPU-throttled. Spin/wait
  15.9% / 12.4%.
- D1.3: sp100 Low GPU 282.4 ms base / 75.4 ms vsonly floor; vsonly per pass: prepass 16.97, 2nd depth 3.05,
  scene FS draws 22.45, fog 1.15, shadow 0.85, compute 24.87, post/UI/bloom 0.47, rp overhead 5.62. Multiview
  ceiling 22.2 ms; floor after it >= 53.2 ms.
- D1.4: baseline 50.05%, PROFILESTATS=0 48.7% (-2.7%, within noise), MAXINST=5000 49.7% (no change),
  MULTIBLOCK=0 78.7% (+57%, method check passed).

## Left open
- Gate decision G1/G2 (PLAN.md section 4) is with the user; no branch started.
- The D1.2 vsonly run was still GPU-bound at 27 ms; a true "GPU idle" RenderThread measurement would need a
  lower-geometry scene or a way to cut draws, not vsonly alone.
- D1.1 uncapped fps is not directly measurable (no frame counter); limiter knob path is documented in TOOLS.md.

## What it did

1. **D1.1 GameThread.** Ran the two handoff runs (`d1_gt_l4`, `d1_gt_l6`, 09:31, 09:35) and found the GameThread
   busy 101.6% / 77.8% with a flat profile and no limiter code. Chased the limiter in the exe (found
   `UEngine::UpdateTimeAndHandleMaxTickRate` at exe `0x36349a0`, `FWindowsPlatformProcess::SleepNoStats` at
   `0xcfc0a0` -> `SwitchToThread`/`Sleep`) and found it had zero samples. Probes showed `t.MaxFPS` in Engine.ini
   does nothing (0 / 40 / 72 identical): the game applies `GameUserSettings` at startup and
   `ApplyNonResolutionSettings -> SetFrameRateLimitCVar(FrameRateLimit=0) -> SetMaxFPS(0)` overwrites the cvar.
   The earlier headless runs were uncapped. `FrameRateLimit` in GameUserSettings.ini does work (probe `fl40`:
   GameThread 25-26%). Fixed `scripts/fexprof.sh` headless mode to push GameUserSettings.ini with
   `FrameRateLimit=${MAXFPS:-72}` and reran with the cap: `d1_gt72_l4` (10:05), `d1_gt72_l6` (10:10). GameThread
   55.0% / 54.2% busy; limiter spin (UpdateTimeAndHandleMaxTickRate, getrusage, sched_yield, clock_gettime,
   NtYieldExecution, plt) 10.45% / 9.73% of its samples (+ syscall dispatcher -> 11.8% / 10.8%);
   real work 6.85 / 6.80 ms per 13.9 ms frame. Also fixed the pid file bug in fexprof.sh headless (the setprop
   redirect clobbered `pid`).
2. **D1.3 GPU by pass.** `tmw.py profile d1_geo_vs` (with `--ini 'vsonly fs.*'`, 10:10) and `d1_geo_base`
   (10:14), sp100, Low preset sg 0. Base 282.4 ms, vsonly floor 75.4 ms. Grouped the per-draw keys into passes
   (depth prepass 16.97, second depth pass 3.05, scene FS draws 22.45, fog 1.15, shadow 0.85, compute 24.87,
   post/UI/bloom 0.47, rp begin/end 5.62 ms in vsonly) using the session-02 utrace pass structure. Multiview
   ceiling = 0.5 x 44.47 = 22.2 ms, floor after it >= 53.2 ms.
3. **D1.2 RenderThread.** `d1_rt_base_1` (10:20), `d1_rt_vs_1` (10:26), `d1_rt_base_2` (10:34), `d1_rt_vs_2`
   (10:39), interleaved, vr, sp6.25 ultralow, 15 s simpleperf. `vsonly fs.*` did NOT free the GPU: gpu_ms
   33.6 -> 27.2 ms, fps 30 -> 37 (still 91% GPU busy); the sp6.25 ultralow frame is geometry/fixed bound.
   RenderThread 18.2 ms/frame base (both runs), 15.1 ms/frame vsonly (sample basis; /proc/stat cross-check
   23.1-23.5 / 18.3 ms/frame). Spin/wait share (timing/yield + D3D11Query wait) 16.2% / 15.7% base, 13.4% vsonly.
4. **D1.4 FEX settings** (optional): fixed `scripts/headless_quest.sh` the same way (FrameRateLimit=72 pushed
   in GameUserSettings.ini, otherwise the comparisons are uncapped and meaningless), then interleaved
   baseline / `FEX_PROFILESTATS=0` / `FEX_MAXINST=5000` / `FEX_MULTIBLOCK=0` at cpuLevel 4.

## Small fixes to existing tools
- `scripts/fexprof.sh`: headless mode pushes GameUserSettings.ini with FrameRateLimit=${MAXFPS:-72}; `pid` file
  written for real (`echo "$pid" > "$O/pid"`), setprop output no longer clobbers it.
- `scripts/headless_quest.sh`: same GameUserSettings.ini FrameRateLimit=${MAXFPS:-72} push; header comment fixed.

## Not done
- PLAN's optional "lossless cvar" sweep in D1.3 (e.g. removing the depth prepass) - not in the handoff D1.3 list.
- `t.MaxFPS=0 uncapped fps` from the handoff D1.1.2: the knob is dead in this game, and the uncapped fps is not
  directly readable without a frame counter; reported what the data gives (see RESULTS.md D1.1).
