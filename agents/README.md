# agents/: working notes of the agents on this project

Everything here is written by and for the agents (and the user reviewing them): session logs, handoffs, plans,
and the reference pages that stay true across sessions. Project code and evidence live elsewhere (`scripts/`,
`patches/`, `xr/`, `native/`, `captures/`).

## Start here

**Read first: `STATUS.md` (one page), `DECISIONS.md` (why), `INDEX.md` (where). Advisor handoff 2026-12-19: `HANDOFF_ADVISOR.md` (state after session 09: sp100+fov2 app alone 16.5 ms / 54-55 fps with occlusion on + simplified occluders; open: ~4.5 ms GPU gap, sp100 coexist RAM/CPU, CPU budget; how to run, traps). Current handoff: `sessions/08_2026-12-17_deepseek-v4.1-flash-1214/HANDOFF.md`** (session 08, [deepseek 1214]: 3.1 closed (exporter 8-10.5 ms cold / 12-13.5 lossless on Quest), 3.2 cold tier check-clean on PC in motion, 3.3 hybrid app 72 fps alone and 70-72 with UE (occluders off by default, D-013), guarded snapshots (D-012); next = `reference/PLAN_BRANCH_B.md` roadmap: VR-mode path, then UE tick / Gate G2, then flat-mode gaps). Session 09 ([deepseek 1214], 12-18): user decisions D-014 (lossless default, foveation 2 approved, tick-behind accepted, order B -> C -> A) and parity framework v0.2 (D-015). Previous handoffs: `sessions/07_*/HANDOFF.md`, `sessions/06_*/HANDOFF.md` (Stage 3 PC + flat state loop), `sessions/05_*/HANDOFF.md` (work order Branch B).
Before you touch the headset, read `reference/DEVICE.md`. For what each script does, read `reference/TOOLS.md`. Branch B plan going forward (consolidated, current): `reference/PLAN_BRANCH_B.md`; per-frame state contract: `reference/STATE_CONTRACT.md`.

## Sessions

| # | folder | agent / model | when | what it did |
|---|---|---|---|---|
| 01 | `sessions/01_2026-12-15_quick-smart/` | [quick], AWS Quick, Smart mode | 12-15 19:00-23:20 | Stack bring-up: Turnip for Quest, DXVK ARM64EC, title screen on the Quest, FXAA and barrier fixes, headless OpenXR runtime tmwxr, first VR numbers |
| 02 | `sessions/02_2026-12-15_deepseek-v4.1-flash-1214/` | [deepseek 1214], Deepseek V4.1 Flash 1214 | 12-15 23:20 to 12-16 04:45 | Presets through ini, ultra-low preset and resolution ladder to the floor, the big handoff/design brief |
| 03 | `sessions/03_2026-12-16_quick-smart/` | [quick], AWS Quick, Smart mode | 12-16 05:00-09:30 | Direction and budget, DXVK hooks and profiler, headless probes, FEX CPU profiler, native-replacement prototype, plan with gates, D1 handoff |
| 04 | `sessions/04_2026-12-16_deepseek-v4.1-flash-1214/` | [deepseek 1214], DeepSeek V4.1 Flash 1214 | 12-16 09:29-10:51 | D1 measured: GameThread 6.8 ms/frame at 72 fps (t.MaxFPS in Engine.ini was dead, cap moved to GameUserSettings FrameRateLimit), RenderThread 18.2/15.0 ms/frame (GPU still 27 ms with vsonly), GPU sp100 282 ms / vsonly floor 75.4 ms, multiview ceiling 22 ms, FEX settings no win |
| 05 | `sessions/05_2026-12-16_quick-smart/` | [quick], AWS Quick, Smart mode | 12-16 10:57-11:22 | Gates read (A out, B approved by the user); B.1 started on the PC: -nullrhi stops FX/some animation; forced-on mode (null RHI + CanEverRender patched in memory) runs crash-free on the menu; handoff of Branch B to DeepSeek |
| 06 | `sessions/06_2026-12-16_deepseek-v4.1-flash-1214/` | [deepseek 1214], DeepSeek V4.1 Flash 1214 | 12-16 ~11:45 to 12-17 02:25 | Branch B: B.1 on PC (nullrhi_render, Niagara cvar fix), STATE_CONTRACT + exporter (`hybrid/tmw_export.c`, static+TCP, feedback, slot), Stage 3 Godot GDExtension (`tmw_state_bridge`, `tmw_state_model/scene.gd`, boot hook) + truth parity vs normal renderer green on PC (0.97-0.978, ceiling 0.9895); B2 Quest: flat state loop over TCP works end to end, XR bridge tmwxr <-> exporter <-> Godot (poses/profile/actions/haptics, PC-verified), Quest VR path via tmwxr streams snapshots; `HANDOFF.md` (pickup doc, includes the advisor section) |

| 07 | `sessions/07_2026-12-17_quick-smart/` | [quick], AWS Quick, Smart mode | 12-17 ~00:30-06:50 | Remake+UE coexistence measured on the headset (RAM is not the blocker; exporter cost is), `godot_hybrid/` copy: level loader split + `--hybrid` strip + own package (50 fps alone), exporter lossless speedups (Quest delta 208-246 -> 42-62 ms) + opt-in cold tier, STATUS/DECISIONS/INDEX, handoff |
| 08 | `sessions/08_2026-12-17_deepseek-v4.1-flash-1214/` | [deepseek 1214], DeepSeek V4.1 Flash 1214 | 12-17 ~07:00-10:00 | 3.1 closed (Quest delta lossless 12-13.5 ms, cold 8-10.5; timer/file-write costs found), guarded snapshots (VEH longjmp, D-012), 3.2 cold tier check-clean in motion (PC), 3.3 hybrid app 72 fps alone / 70-72 with UE (slice 2.08 -> 0.20 ms/frame, occlusion culling off default D-013), parity spec v0.1, advisor resp 8, handoff |
| 09 | `sessions/09_2026-12-18_deepseek-v4.1-flash-1214/` | [deepseek 1214], DeepSeek V4.1 Flash 1214 | 12-18 | user decisions D-014, parity framework v0.2 (D-015), roadmap B -> C -> A, advisor consult 9, framework build start |
| 10 | `sessions/10_2026-12-18_antigravity-gemini/` | [antigravity], Antigravity (Gemini) | 12-18 to 12-19 | **Gate 1 PASSED**: cut `godot_hybrid` `sp100+fov2` PSS `3.74 -> 1.73 GB` (`-2.01 GB` / `-53.6%`) via lossless VMA 32 MB blocks (`-378 MiB`), build-cache release + binary `ue_gen` cache + `--ue-cb-shared-props`, terrain buf cleanup, and non-destructive `00000_tmw_memopt.pck` (parity `meanabs 0.805`, `0` blackspot); fixed untracked XR hand matchbox/haptic spam; passed 10-min `sp100+fov2` coexist soak (`5,034` live UE5 VR frames, `0` LMK kills, `0` restarts) |

## Conventions

- **One folder per session**: `sessions/NN_YYYY-MM-DD_<agent>-<model>/`, NN counting up across all sessions (so
  several sessions on one date stay in order). Create yours when you start; the next free number is 10.
- **Every session folder has a `SESSION.md`**: agent and model, start/end time, what was done (with commit
  hashes), results, and what was left open. Write it as you go, not only at the end.
- **`HANDOFF.md`** only when you hand work to someone else: the task, the exact steps, stop conditions, and how
  to report. When you write one, point "Start here" above at it.
- Other files as needed (`PLAN.md`, `DIRECTION.md`, `RESULTS.md`...). Session folders are history: after the
  session ends, only fix paths or links in them, never rewrite content. Corrections go in a later session's files.
- **`reference/`** holds pages that must stay current (device rules, tools). Any session updates them in place
  and notes the change in its own `SESSION.md`.
- Commit messages start with your tag (`[quick]`, `[deepseek 1214]`, ...), and the body names the agent and model.
  Don't push unless the user asks.
