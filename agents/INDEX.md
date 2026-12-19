# INDEX (where everything is)

## Start here
`agents/STATUS.md` (state) -> `agents/DECISIONS.md` (why) -> the newest `sessions/NN_*/HANDOFF.md` (what next) ->
`reference/` pages as needed. Conventions and the session table: `agents/README.md`.

## agents/
| path | what |
|---|---|
| `STATUS.md`, `DECISIONS.md`, `INDEX.md` | the one-page state, decision log, this map |
| `HANDOFF_ADVISOR.md` | **2026-12-19 handoff for the advisor** (mission, state, numbers, dead ends, open problems, how to run things, file map) |
| `README.md` | conventions, session table, current pointers |
| `reference/PLAN_BRANCH_B.md` | architecture, stages, open design items, order of work |
| `reference/STATE_CONTRACT.md` | per-frame snapshot + feedback contract (normative) |
| `reference/TOOLS.md` | what every script does, how to run PC/Quest benches |
| `reference/PARITY_FRAMEWORK.md` | spec for the per-component parity checks + lossy-change review cards (session 08) |
| `reference/DEVICE.md` | headset rules (read before touching it) |
| `sessions/NN_*/` | history: `SESSION.md` log, `HANDOFF.md`/`RESULTS.md` when present. Never rewrite |

## Code and evidence
| path | what |
|---|---|
| `hybrid/` | UE-side: `tmw_launch.c` (patch + inject), `tmw_export.c` + `tmw_snap.h` (exporter), `contract/tmw_contract.h` (wire format), `build.sh` -> `out/hybrid/` |
| `xr/` | `tmwxr.c` headless OpenXR runtime + bridge (`build.sh` -> `out/xr/`) |
| `godot_hybrid/` | nested git repo: the Godot hybrid renderer (copy of the remake, `--hybrid`, package `com.local.tmwhybrid`) |
| `scripts/` | Quest drivers (`q.sh`, `quest_hybrid.sh`, `h1_coexist.sh`, `ue_mem.sh`, `probe_amph.sh`, `smaps_app.sh`), build/deploy scripts |
| `scripts/pc/` | PC tools (`exp_bench.py` exporter bench, `tmwsnap_dump.py`, `statediff*.py`, RenderDoc helpers) |
| `patches/`, `native/`, `work/` | DXVK/Mesa patches, native replacement prototypes, toolchains (work/ untracked toolchain dirs) |
| `captures/` | evidence: `captures/quest/<tag>/` (q* = session 06, h1_* = session 07), `captures/pc/` |
| `out/` | gitignored build outputs (rebuild with `hybrid/build.sh`, `xr/build.sh`); `tmw_export.base.dll` = pre-session-07 exporter |
| `.oak/tmp/tempN/` | scratch per Oak conversation (gitignored) |

## Related repos
`C:\Users\sussy\Documents\mod dev\the_midnight_walk` = the Godot remake (reference renderer; big WIP tree: commit only own files).
GitHub `soupskin-b2/swe-main` = the swarm for bulk jobs.
