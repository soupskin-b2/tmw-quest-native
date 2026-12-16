# Handoff: task D1, measure the three floors

From: [quick] (session 03), 2026-12-16. To: the next agent (planned: DeepSeek).
Read first: `PLAN.md` in this folder (sections 1-4), `../../reference/DEVICE.md`, `../../reference/TOOLS.md`.

## Your job, and its limits
Measure four things on the headset and report the numbers. **Do not start any branch (A, B or C) and don't
choose between them**: the gates in `PLAN.md` section 4 are decided with the user afterwards. Don't change any
visual output, don't modify game files, and don't build new tools beyond small fixes to the existing ones.
If something blocks you (tool broken, a number makes no sense), stop, write down what you saw, and report.

Create your session folder first: `agents/sessions/04_<date>_<agent>-<model>/` with `SESSION.md` (see
`agents/README.md`). Put the results in `RESULTS.md` there, in the table format at the end of this file.

## Setup (every time)
1. Background task: `adb kill-server; adb -a nodaemon server start`. Then `adb connect 192.168.0.232:5555` and
   `adb -s 192.168.0.232:5555 shell echo ok`.
2. Make sure no session is running: `bash scripts/q.sh end; bash scripts/q.sh cleanup`.
3. Start each headset run as a background task writing a log (`... > captures/.tmp/<tag>.log 2>&1`), then wait
   in chunks of 60 s or less. A run takes 3-6 minutes.
4. If a VR run reports fps=0 (`bench.txt` or `bench_vr.tsv` row), it hit the startup hang: retry once.
5. Write `gpu_mhz`, the time of day, and the order of runs into `RESULTS.md`: thermal drift is large. Where two
   runs are compared, interleave them (A, B, A, B) and use the mean of each.

## D1.1 GameThread: real cost per frame
The question: headless at 72 fps the GameThread is 88% busy (12.2 ms per frame), but in VR at 30 fps it uses only
~7 ms per frame. Is the difference UE's frame limiter spinning? What is the real work per frame?
1. Run `CPULEVEL=4 bash scripts/fexprof.sh d1_gt_l4 15 headless`, then `CPULEVEL=6 bash scripts/fexprof.sh d1_gt_l6 15 headless`.
2. Run `python scripts/fexprof.py captures/fexprof/<tag> --top 40` and `python scripts/exe_names.py --tsv
   captures/fexprof/<tag>/functions.tsv --top 30`.
3. In the GameThread's hottest functions, look for the limiter: functions calling QueryPerformanceCounter or
   Sleep in a loop, or containing `pause` (`scripts/exe_dis.py <rva> | grep -c pause`). Kernel32, ntdll and
   timing/yield samples on the GameThread are also waiting. `scripts/exe_callers.py <rva>` helps to name a
   function by what calls it.
4. Report: GameThread busy fraction (the `threads.txt` line), the fraction of its samples that is limiter or
   waiting, and real work per frame = 13.9 ms x (busy fraction - waiting fraction), at both CPU levels.
   Show the functions you counted as waiting and why.

## D1.2 RenderThread: cost per frame with the GPU almost idle
1. Write `captures/.tmp/vsonly.ini` containing one line: `vsonly fs.*`.
2. Interleave, two of each:
   - `bash scripts/fexprof.sh d1_rt_base_N 15 vr`
   - `HOOKS_INI=captures/.tmp/vsonly.ini bash scripts/fexprof.sh d1_rt_vs_N 15 vr`

   Use N = 1, 2. Both are sp6.25 ultra-low.
3. From each `fexprof.py` category table: RenderThread cores, and ms per frame = cores x frame_ms (frame_ms is in
   `captures/fexprof/<tag>/bench.txt`). Split it into game code, DXVK, timing/yield, Wine, FEX runtime.
4. Check the vsonly run really freed the GPU: `gpu_ms` in its `bench.txt` should drop well below 33 ms. tmwxr
   paces to 72 Hz, so fps is capped at 72. If fps hits 72, say so: the RenderThread then fits.
5. Report: RenderThread ms per frame for base and vsonly, its split, and what share of RenderThread time is
   spinning or waiting (timing/yield plus D3D11Query wait `exe:0x2251c50`).

## D1.3 GPU geometry floor, by pass
1. `python scripts/tmw.py profile d1_geo_vs --cvars 'r.ScreenPercentage=100' --ini 'vsonly fs.*' --secs 30`
   (Low preset, sg 0, the default; all fragment work off), and the same without `--ini` as `d1_geo_base`.
2. `python scripts/tmw.py report captures/bench/<tag>/prof.txt --by pass` (and `--by vs`) for both: ms per pass
   and per vertex shader.
3. Estimate the most that drawing both eyes at once could save: half of the vertex-bound time in the passes
   drawn once per eye (prepass, base pass, shadows if any). Show the arithmetic.
4. Report: per-pass ms (with and without vsonly), the floor, and the multiview ceiling. Don't try
   cvars that change the image.

## D1.4 (optional, if time is left) FEX settings that don't change behaviour
Headless CPU cost with and without each setting, interleaved, at cpuLevel 4:
`bash scripts/headless_quest.sh d1_fex_<name>_N 4 15 <wine.env lines>`. Compare the GameThread busy %:
- baseline: no extra lines
- `FEX_PROFILESTATS=0`
- `FEX_MAXINST=5000`
- `FEX_MULTIBLOCK=0` (expected slower; it confirms the method works)

Don't try TSO settings or `wine.sync`: they can change behaviour or deadlock.

## Results table for `RESULTS.md`
```
| item | measurement | value | runs / tags | notes |
| D1.1 | GameThread busy @cpuLevel 4 / 6 | ..% / ..% | | |
| D1.1 | waiting/limiter share of GameThread samples | ..% | | functions: ... |
| D1.1 | GameThread real work per frame @4 / @6 | .. ms / .. ms | | |
| D1.2 | RenderThread ms/frame, base / vsonly | .. / .. | | split: ... |
| D1.2 | RenderThread spinning/waiting share | ..% | | |
| D1.2 | fps and gpu_ms, base / vsonly | .. / .. | | |
| D1.3 | GPU ms at sp100: total / vsonly floor | .. / .. | | |
| D1.3 | per-pass vsonly ms (prepass, base, shadow, post, other) | ... | | |
| D1.3 | multiview ceiling (ms saved at most) | .. | | arithmetic: ... |
| D1.4 | GameThread busy % per FEX setting vs baseline | ... | | |
```
Then commit with your tag, update "Start here" in `agents/README.md` to point at your `RESULTS.md`, and tell
the user D1 is done.
