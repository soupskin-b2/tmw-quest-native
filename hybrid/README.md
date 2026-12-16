# hybrid/ (Branch B: UE gameplay + native Godot renderer)

Design and data contract: `agents/reference/STATE_CONTRACT.md` (normative page), `contract/tmw_contract.h`
(byte layout; C/C++ compatible, size-checked by static_asserts).

| file | what |
|---|---|
| `contract/tmw_contract.h` | shared wire format (snapshot sections + feedback packet) |
| `tmw_launch.c` | launcher: starts the game exe suspended, verifies the exe build, applies the in-memory `nullrhi_render` patches (CanEverRender static, RHIInit branch, dispatch limits), injects `tmw_export.dll`, resumes and waits. `--desktop <name>` starts the game on a hidden desktop (PC probes). |
| `tmw_export.c` | in-process exporter. Stage 1a done: FNamePool/GUObjectArray discovery from data invariants, live `GameEngine` object lookup, vtable swap of the `UGameEngine::Tick` slot (slot 95, rva 0x2fbdc90) -> PreTick/PostTick hooks, tick counting, log (`TMW_EXPORT_LOG`). Stage 1b next: `.tmwsnap` writer + LastRenderTime/viewloc writeback + `UpdateLevelStreaming`. |

Build: `bash hybrid/build.sh` -> `out/hybrid/`.

Usage (Quest, through Amphora): push `tmw_launch.exe`, `tmw_export.dll` and the config, then
`q.sh start /sdcard/Download/amphora-test/tmw/tmw_launch.exe "D:\Games\The Midnight Walk\TheMidnightWalk\Binaries\Win64\TheMidnightWalk-Win64-Shipping.exe TheMidnightWalk -vr ..."`.
PC: start `tmw_launch.exe --desktop tmw_bench_hidden ...`.
