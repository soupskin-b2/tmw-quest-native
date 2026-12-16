# agents/: working notes of the agents on this project

Everything here is written by and for the agents (and the user reviewing them): session logs, handoffs, plans,
and the reference pages that stay true across sessions. Project code and evidence live elsewhere (`scripts/`,
`patches/`, `xr/`, `native/`, `captures/`).

## Start here

**Current handoff: `sessions/03_2026-12-16_quick-smart/HANDOFF.md`** (task D1: measure the three floors, then stop
at the gates). The plan it belongs to is `sessions/03_2026-12-16_quick-smart/PLAN.md`.

Before you touch the headset, read `reference/DEVICE.md`. For what each script does, read `reference/TOOLS.md`.

## Sessions

| # | folder | agent / model | when | what it did |
|---|---|---|---|---|
| 01 | `sessions/01_2026-12-15_quick-smart/` | [quick], AWS Quick, Smart mode | 12-15 19:00-23:20 | Stack bring-up: Turnip for Quest, DXVK ARM64EC, title screen on the Quest, FXAA and barrier fixes, headless OpenXR runtime tmwxr, first VR numbers |
| 02 | `sessions/02_2026-12-15_deepseek-v4.1-flash-1214/` | [deepseek 1214], Deepseek V4.1 Flash 1214 | 12-15 23:20 to 12-16 04:45 | Presets through ini, ultra-low preset and resolution ladder to the floor, the big handoff/design brief |
| 03 | `sessions/03_2026-12-16_quick-smart/` | [quick], AWS Quick, Smart mode | 12-16 05:00-09:30 | Direction and budget, DXVK hooks and profiler, headless probes, FEX CPU profiler, native-replacement prototype, plan with gates, D1 handoff |

## Conventions

- **One folder per session**: `sessions/NN_YYYY-MM-DD_<agent>-<model>/`, NN counting up across all sessions (so
  several sessions on one date stay in order). Create yours when you start; the next free number is 04.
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
