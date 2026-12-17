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

## Stage 2 (exporter: per-frame state)

Patched mode (`TMW_EXPORT_PATCHED=1`), all in `tmw_export.c` / `tmw_snap.h`:

- **Hot path**: `walk_build()` walks `UWorld::Levels` (reflected TArray) -> `ULevel::Actors` (offset 0x98, found once by
  signature) -> actor components from `InstanceComponents` / `BlueprintCreatedComponents` + a SceneComponent cache
  (GUObjectArray scan refreshed every 120 frames / when the actor set changes / on keyframes). Widgets, LevelStreaming,
  MPCs and MIDs come from the same periodic scan. Falls back to the old GUObjectArray walk if the world/levels are not
  reachable. `TMW_WALK_DIFF=1` logs any SceneComponent the walk misses (0 on potboy_valley / the_fireplace).
- **Persistent entity ids**: `(generation << 20) | slot`, per-section FNV gating; unchanged sections are not emitted.
  `ent_sweep()` emits `SEC_ENTITY_DESPAWN`; a world change emits `TMW_FLAG_WORLD_RESET` + a keyframe.
- **Feedback** (applied each PreTick in patched mode): `TMW_FEEDBACK_FILE=<path>` (written atomically by the reader) or
  `TMW_FEEDBACK_SHM=<name>` (shared memory `Local\TMWFeedback`: `u32 seq, u32 size, packet`). Fields used: `vis_ids` ->
  `LastSubmitTime/LastRenderTime/LastRenderTimeOnScreen = World->TimeSeconds` on the component (`BoundsScale` offset
  +4/+8/+12), `shadow_vis_ids` -> +4/+8 only, newly spawned entities are treated as visible for 2 frames,
  `TMW_FB_REQ_KEYFRAME` -> next snapshot is a keyframe, `ack_frame_id != 0` -> lockstep (bounded wait in PreTick).
  Axes/buttons/poses are parsed and kept in memory (applied through tmwxr on the device).
- **Shared-memory slot**: `TMW_SHM_NAME` (default `Local\TMWState`), created when patched and `TMW_SHM!=0`; 16 MB:
  64-byte header (`+0 magic "TMWS", +4 version, +8 volatile state 1=writing 2=ready, +16 frame_id, +24 seq,
  +32 blob_bytes, +40 total_bytes`) followed by the same bytes as a `.tmwsnap`. Published from `snap_write()`.
- **Continuous mode**: `TMW_SNAP_EVERY=<ticks>` snapshots every N ticks (keyframe first; with the shm slot and no
  `TMW_SNAP_PATH` no files are written), `TMW_KEYFRAME_EVERY=<n>` periodic keyframes, `TMW_SNAP_FRAMES=<t1,t2,..>` /
  `TMW_SNAP_FRAME` / `TMW_SNAP_DELAY_S` for scripted tests, `TMW_SNAP_ALWAYS_KEYFRAME=1`.
- Timings on potboy_valley (PC): keyframe ~290 ms (4163 comps, 4678 assets), delta ~115 ms (walk 3 ms; 7 KB blob).
  The snapshot summary line logs `walk/loop/total ms` and `snap stages ms:` (per-stage histogram, s0..s15).
- **Session 07 performance work** (all lossless unless noted; PC delta 80 -> 10 ms, Quest 208-246 -> 42-62 ms): class-cache hash
  map, `(class,name)` property front cache, per-snapshot `obj_class` memo, per-class type bits, per-entity/per-object
  cached asset ids (validated by FName+outer+class), last-hit region in `rd_ok`. `TMW_CHECK_CACHE=1` recomputes everything
  the slow way and logs `cache check: ... bad=0`. **Cold tier** (opt-in `TMW_COLD_EVERY=N`): static/plain components are fully
  re-read every N snapshots (staggered by entity slot); in between raw watches (visibility bits, ComponentToWorld, render
  flags, materials, mesh, ISM/custom-primitive headers, identity keys) force an immediate full read on any change.
  `TMW_COLD_CHECK=1` processes everything and logs `cold miss:` + `would-miss` counters (0 in Potboy Valley idle).
  Remaining cost outside the component loop: see `agents/sessions/07_*/HANDOFF.md` 3.1.
- `viewloc_fill()` finds `UWorld::ViewLocationsRenderedLastFrame` (UWorld+0x110) empty under nullrhi_render
  (`data=0 num=0 max=0`, nothing allocates it) and leaves it alone: the slot cannot be grown without the engine's
  allocator. Persistent_Background_Objects still loads because the exporter calls `UpdateLevelStreaming` itself.
