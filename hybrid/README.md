# hybrid/ (Branch B: UE gameplay + native Godot renderer)

Design and data contract: `agents/reference/STATE_CONTRACT.md` (normative page), `contract/tmw_contract.h`
(byte layout; C/C++ compatible, size-checked by static_asserts).

| file | what |
|---|---|
| `contract/tmw_contract.h` | shared wire format (snapshot sections + feedback packet) |
| `tmw_launch.c` | launcher: starts the game exe suspended, verifies the exe build, applies the in-memory `nullrhi_render` patches (CanEverRender static, RHIInit branch, dispatch limits), injects `tmw_export.dll`, resumes and waits. `--desktop <name>` starts the game on a hidden desktop (PC probes). |
| `tmw_export.c` + `tmw_snap.h` | in-process exporter. Stage 1a: FNamePool/GUObjectArray discovery, live `GameEngine` object, vtable swap of the `UGameEngine::Tick` slot (slot 95, rva 0x2fbdc90) -> PreTick/PostTick, tick counting. Stage 1b: full `.tmwsnap` writer on the GameThread (reflection property layer, ComponentToWorld calibration (0x240), views, assets, spawn, transforms, skeletons, MIDs/MPCs, lights, env (fog/sky/PPV + flattened PPV settings), FX component state, decals, scene captures, widgets, ISM, levels, custom primitive data). Trigger: `TMW_SNAP_DELAY_S` (after hook install) or `TMW_SNAP_FRAME`, path `TMW_SNAP_PATH`, log `TMW_EXPORT_LOG`. Validated on PC: menu + potboy_valley checkpoint (4164 components = Python dump, same keys). In patched (nullrhi_render) mode it keeps FViewport::bIsGameRenderingEnabled=0 and calls UWorld::UpdateLevelStreaming on the game world every PreTick (rva 0x36a3170) - that is what makes Persistent_Background_Objects load under null RHI; readable-range guards make the walk safe while the game runs; VEH/crash filter logs crashes. Patched mode sets the engine's own Niagara tick-flush cvars in-process (fx.Niagara.Batcher.TickFlush.Mode=2, MaxQueuedFrames=1, MaxPendingTicks=1; `set_tickflush_cvars()`): queued GPU ticks are discarded/freed every frame, GPU-sim Niagara systems stay active on the GameThread, RSS flat, and the null-RHI dummy-view flush crash (0x21fc481) is gone. No Niagara code stub is needed by default (`TMW_NIAGARA_STUB=a|b|ab` remains for experiments). |b|ab|0` overrides): GPU-sim Niagara systems stay active/aging on the GameThread while GPU compute never runs; tick lifecycle stays intact (flat RSS). Do NOT stub 0x453a040 (b): its bookkeeping releases tick data, stubbing it leaks ~8 MB/s. Stage 2 next: per-frame deltas + feedback (LastRenderTime, viewloc, input/haptics) and shared-memory slot. |
| `../scripts/pc/tmwsnap_dump.py` | reads a `.tmwsnap` and prints header/counts/samples (validation tool) |

Build: `bash hybrid/build.sh` -> `out/hybrid/`.

Usage (Quest, through Amphora): push `tmw_launch.exe`, `tmw_export.dll` and the config, then
`q.sh start /sdcard/Download/amphora-test/tmw/tmw_launch.exe "D:\Games\The Midnight Walk\TheMidnightWalk\Binaries\Win64\TheMidnightWalk-Win64-Shipping.exe TheMidnightWalk -vr ..."`.
PC: start `tmw_launch.exe --desktop tmw_bench_hidden ...`.
