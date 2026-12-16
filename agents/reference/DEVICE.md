# Headset (Quest 3) rules, setup and traps

Living page; update it when you learn something new. Last updated 2026-12-16 by [quick] (session 03).

## Hard rules
- Never `adb reboot`. Never force-stop or touch `com.mantasylum.keepalive`.
- End every headset session with `bash scripts/q.sh end` and `bash scripts/q.sh cleanup`.
- No root. Nothing in the game install is modified; all our code is in DLLs we inject (DXVK, `tmwxr.dll`) or in
  files on the device. PC game launches only on the hidden desktop (`the_midnight_walk/tools/hidden_desktop.py`).
- Visual changes: lossless first; anything lossy must be labelled and reviewed by the user before it is used.

## Connecting
- Headset `192.168.0.232:5555` (Wi-Fi adb). Each EXECUTE/TASK shell exits and takes the adb server with it.
  Keep one background task running: `adb kill-server; adb -a nodaemon server start`, then
  `adb connect 192.168.0.232:5555` from any shell.
- The headset sleeps off the charger and Wi-Fi adb then times out. After a reboot `adb tcpip 5555` is lost:
  USB, `adb tcpip 5555`, `adb connect 192.168.0.232:5555`.
- In Git Bash always `export MSYS_NO_PATHCONV=1` before adb commands with device paths.
- Long waits: a single tool wait longer than about 60-80 s can fail with an outpost error. Start long jobs as
  background tasks writing to a log file, and poll or wait in chunks of 60 s or less.

## Runtime facts
- Debug Amphora app `app.amphora`; prefix `files/amphora/prefixes/10b7b3cacdbb` (run-as app.amphora). Game exe at
  `/sdcard/Games/The Midnight Walk/...` = `D:\Games\...` inside Wine. Game config:
  `<prefix>/drive_c/users/steamuser/AppData/Local/TheMidnightWalk/Saved/Config/Windows`.
- `wine.sync=wineserver` is required (Amphora's fsync deadlocks the game).
- FEX config comes from the runtime's `share/fex-emu/Config.json` (TSOEnabled=1, HalfBarrierTSOEnabled=1,
  ProfileStats=1, MaxInst=500, Multiblock=1); `wine.env=FEX_<KEY>=<v>` overrides it (env layer wins). FEX code
  cache: `cache/amphora/games/10b7b3cacdbb/fex-emu/` (setting `cache.fex`, on by default).
- `debug.oculus.gpuLevel 5` holds the GPU at 599 MHz; `debug.oculus.cpuLevel 4` = 1.92 GHz, 6 = 2.21 GHz (max
  2.36). Always check `gpu_mhz` in result rows.
- simpleperf works as the app's uid (`run-as app.amphora simpleperf record -m 8 -p <pid> ...`); `-m 8` keeps it
  under the 516 KB mlock limit, otherwise it fails trying to raise limits. Needs `setprop security.perf_harden 0`.

## Traps
- Intermittent VR startup hang before `xrBeginSession` (about 1 in 4 launches; GameThread waiting on a futex,
  RenderThread idle). Retry. FEX's own perf-map mode (`FEX_BLOCKJITNAMING=1`) made it hang in about half the runs.
- If a `NAMING=1` `fexprof.sh` run dies, check for `cache/amphora/games/10b7b3cacdbb/fex-emu.bak` and move it back.
- Thermal drift: the same scene moved from 235 to 285 ms between sessions. Only interleaved A/B comparisons count.
- The prefix keeps the last pushed `Scalability.ini` until a `bench_vr.sh` run without `SCALABILITY_INI` removes it.
