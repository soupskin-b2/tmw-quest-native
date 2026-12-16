# Session 03: [quick], AWS Quick (Smart mode), 2026-12-16 ~05:00-09:30

Working with the user through Oak. Commits are tagged `[quick]`, body "Work by: [quick] (AWS Quick, Smart mode)".

## Files in this folder
- `DIRECTION.md`: read of the data after session 02, the budget, the shader-transplant-through-DXVK proposal, the
  hook design (section 7), the Qualcomm driver route (section 8).
- `PLAN.md`: everything learned by the end of the session, the next design step D1 and the gated branches A/B/C.
  **Read this before deciding anything.**
- `HANDOFF.md`: task D1 for the next agent.

## What it did (commits)
- `767cc5c`, `ab86a1a` `DIRECTION.md`.
- `c067a16` DXVK `tmw-hooks`: live-reloaded skip/vsonly per shader, per-draw GPU profiler; `scripts/tmw.py`.
  Result: EasyFog shader `fs.a87537a6` = 37% of the GPU profile (skip: -87.6 ms); `fs.dadef892` -28 ms; all
  fragment shaders vsonly -> 77.8 ms left at sp100.
- `efbd36e` Headless probes: PC `-nullrhi` ticks the world identically; Quest `-nullrhi` at t.MaxFPS=72: GameThread
  88% busy at 1.92 GHz, 68% at 2.21 GHz.
- `ac1f343` FEX CPU profiler for the headset (`scripts/fexprof.sh`, `fexprof.py`, `exe_names.py`). VR sp6.25:
  58% of CPU samples in translated game code, DXVK 11%, FEX runtime only 4%; RenderThread 0.55 cores (~18 ms/frame
  at 30 fps) of which 12% clock/yield spinning; workers spend ~19% in a TaskGraph idle spin.
- `b68af66` Native ARM64EC replacement prototype (`native/vectorfield/`): bit-exact against the original on the PC
  and on the headset, but only break-even on speed. FEX translates vectorised AVX well. Also: the DXVK patch was
  regenerated to include the shader-replacement hook.
- `3b5fa64` `PLAN.md`.
- Final commit: notes reorganised into `agents/` (this structure); `scripts/threads.sh`, `exe_dis.py` and
  `exe_callers.py` moved into `scripts/` from the scratchpad; `fexprof.sh` gained SP / EXTRA_CVARS / HOOKS_INI /
  MAXFPS / CPULEVEL; `fexprof.py` prints a per-thread category table; D1 handoff.

## Left open
- D1 (handed off). The user's decision on whether the hybrid branch (B) is acceptable in principle.
- The DXVK shader-replacement hook isn't tested on the device. The fog early-out isn't written. The native hook
  mechanism isn't built.
- The user's planned swarm trial (shader rewrites compared against mine) hasn't started.
