# HANDOFF — session 06 ([deepseek 1214], 2026-12-16/17): hybrid Branch B, Stage 3 done (PC), B2 in progress (Quest)

Pickup doc for whoever continues. Read `agents/reference/PLAN_BRANCH_B.md` (plan/architecture), `STATE_CONTRACT.md`
(snapshot/feedback contract), `TOOLS.md` (every script; "Hybrid (Branch B), Quest" section added at handoff), and the
tail of `SESSION.md` (chronological log of every finding). Scratch scripts: `.oak/tmp/temp5/`, `.oak/tmp/temp6/`
(not committed). Two repos are involved:
- `tmw_quest_native` (this repo): exporter `hybrid/tmw_snap.h`, `hybrid/tmw_export.c`, launcher `hybrid/tmw_launch.c`,
  contract `hybrid/contract/tmw_contract.h`, OpenXR runtime `xr/tmwxr.c` (+`xr/build.sh` -> `out/xr/`), builds:
  `bash hybrid/build.sh` (out/hybrid), `bash xr/build.sh` (out/xr; `out/` is gitignored — built binaries are present in
  the working copy, rebuild with the scripts after pulling); Quest scripts `scripts/q.sh`,
  `scripts/quest_hybrid.sh`; captures `captures/quest/<tag>/`.
- `the_midnight_walk` (Godot repo, `C:\Users\sussy\Documents\mod dev\the_midnight_walk`, big WIP working tree from
  other sessions — commit ONLY own files, `boot_controller.gd` via partial index from HEAD + the `# Branch B Stage 3`
  hook block, see git log for the pattern): `native/src/ue_runtime/tmw_state_bridge.{h,cpp}` + `tmw_contract.h` (copy),
  `project/rendering/tmw_state_model.gd`, `tmw_state_scene.gd`, `project/ui/boot_controller.gd` (hook),
  `tools/state_parity.py` + `state_parity.gd`; Windows ext `bash .oak/tmp/shared/build_win.sh` (~30-60 s),
  Android ext `bash .oak/tmp/shared/build_android.sh` (37 s), APK export via the FastDev script
  (`python C:/Users/sussy/.gemini/antigravity/brain/5e8aa1c6-738f-4208-8a40-903e16445cb5/scratch/export_fastdev_apk.py`
  ~80-100 s, kills adb -> restart the adb server TASK, `adb connect 192.168.0.232:5555`, `adb install -r -g`).

## DONE

- Stage 1/2 (exporter, contract, PC parity) — earlier sessions.
- Stage 3 (PC, committed, green): Godot GDExtension bridge (slot / `.tmwsnap` file / TCP loopback) + model (all
  snapshot sections decoded) + driver (`TMWStateScene`: spawns, transforms, visibility, camera, level visibility
  `SEC_LEVELS`, XR feedback collection in the XR rig, haptics playback, world-bridge + scene-tree `<actor>__<comp>`
  bindings, 5 cm transform gate) + `tools/state_parity.py --port --truth`. Truth parity (masked SSIM, bench_truth
  mask, ceiling ~0.9895, normal bench ~0.968): potboy_valley file 0.9701, live slot 0.9777, TCP 0.9784 (band
  0.967-0.979 run-to-run), the_fireplace 0.9677, midnightwalk 0.9603. UE log `feedback: vis=1326 hit=1326 miss=0`.
  Open: puzzle_area needs the runtime overlay even for the normal run.
- B2 flat state loop on Quest (q16/q17): exporter (static build, `world_usable` re-resolve) -> TCP loopback
  (`TMW_TCP_PORT`, 64 B slot header + blob; feedback `[u32 size][packet]` same socket) -> Godot Android app
  (`--state-tcp=47100 --state-feedback`, INTERNET permission added to `export_presets.cfg` [preset.1]) drives 1337
  port nodes, UE `feedback: vis=1335 hit=1335 miss=0`; 70-72 fps / proc ~15-17 ms at `--ue-screen-percentage=25`.
  Launch order: Godot app first (55-60 s to hook), then the UE. Quest save `Slot01.sav` patched to "Potboy Valley" +
  `Engine.ini` GameDefaultMap override -> flat mode boots straight into the Spark gameplay world.
- XR bridge (VR path), PC-verified and partly Quest-verified:
  - Contract: `TmwXrBridgeState` in shm `Local\TMWXRBridge` (`TMW_XRB_MAGIC`): head/eye[2] poses, fov tangents, near,
    viewport, hand_aim/grip[2], `button_mask` (`TMW_FB_BTN_*`, bits 0..10), `axes[8]` (0/1 L stick, 2/3 R stick,
    4 LT, 5 RT, 6 LG, 7 RG); haptics out (`haptic_seq/hand/amp/freq_hz/dur_s`); `SEC_HAPTICS` record = hand u32,
    amplitude f32, frequency_hz f32, duration_s f32.
  - Exporter: feedback is polled+applied in pretick in BOTH modes (patched flat and unpatched VR);
    `xrb_open`/`xrb_from_feedback` publish the feedback XR state every packet; `xrb_poll_haptics` queues
    `SEC_HAPTICS`. `tmw_export.cfg` (NAME=VALUE next to the DLL) sets env vars not already set. Init logs `cmdline:`
    and `env <NAME>=...`.
  - tmwxr: `xrLocateViews` serves the live head (+-ipd eyes, fov when given); `xrLocateSpace` serves hand aim/grip
    poses (hand/grip from action name `left/right-controller-aim/grip-pose`); other spaces = head pose relative to
    base; `xrGetCurrentInteractionProfile` -> `/interaction_profiles/oculus/touch_controller` for `/user/hand/*`
    (only when the bridge is live); action state from UE action names (`<profile>_<left|right>_<input>[_axis|
    _click|_touch]`, e.g. `oculustouch_left_trigger_axis`, `_thumbstick_x/y`, `_x_click`, `_menu_click`, `_grip_click`);
    `xrApplyHapticFeedback`/`xrStopHapticFeedback` -> shm haptic request. Logs all `xrCreateAction`/`xrBind` once.
  - Godot: `TMWStateBridge.set_feedback_xr(dict)` merges eyes/hands/buttons/axes into `build_feedback`;
    `TMWStateScene._collect_xr_state()` scans the XR rig (`xr_rig` = scene tree root, set by the hook; cached,
    rescanned every 300 frames): `XRCamera3D.transform` = head pose in tracking space, `XRController3D.transform`
    (LeftHand/RightHand, trackers left_hand/right_hand) = hand aim (grip = same for now), buttons/axes read from the
    port's action map names (`trigger`, `grip`, `primary`, `trigger_click`, `ax_button`, `by_button`,
    `primary_click`, `menu_button`, `grip_click` — verified against `project/openxr_action_map.tres`).
    `_play_haptics()` -> `XRController3D.trigger_haptic_pulse("haptic", freq, amp, dur)`.
  - PC verification: `python .oak/tmp/temp6/xr_snap_test.py potboy_valley vr-nopatch` with `FB_XR=1` (writes fake
    feedback to `.oak/tmp/temp6/fb_xr.bin`): tmwxr `xr bridge: attached ... tracking=7`, `xrLocateViews(bridge):
    head=(0.268,1.700,-0.150) quat=(0,0.247,0,0.969) -> v0=(-0.032,0,0) v1=(0.055,0,0.030)`, `xrLocateSpace(hand 0
    grip): pos=(-0.220,1.200,-0.350)`, profile -> oculus touch. Also `vr-null` (`-nullrhi` patched): tmwxr loads and
    xrCreateInstance succeeds but UE never calls xrCreateSession under null RHI.
  - Quest findings (important traps): the Quest OpenXR loader takes tmwxr from the BENCH dir
    `/sdcard/Download/amphora-test/tmwxr/` (not `tmw/xr`; `XR_RUNTIME_JSON` is NOT in the direct-start game env);
    registry ActiveRuntime points to a nonexistent `C:\openxr\wineopenxr64.json`; `XR_*` wine.env vars do not reach
    the game process on Quest, `TMW_*` do. `tmwxr.dll` DllMain starts `exporter_loader_thread` which LoadLibraryA's
    `TMW_EXPORT_DLL` or `<tmwxr dir>\..\tmw_export.dll` (LoadLibrary inside DllMain itself did not run/log);
    logs `tmwxr module: <path>` and `exporter: ... -> handle`. Verified: `exporter: default 'D:\Download\amphora-test\
    tmwxr\..\tmw_export.dll' -> 0000005FFA2A0000`, exporter `tmw_export attached`, `hook installed`, `first tick ok`.
  - `quest_hybrid.sh VR=1` recipe (commit 7da131e + follow-up): push tmwxr.{dll,json} to bench dir, tmw_export.dll +
    tmw_export.cfg to `/sdcard/Download/amphora-test/`, start the game DIRECTLY (no launcher) with
    `TheMidnightWalk -dx11 -vr -windowed -ResX=1280 -ResY=720 -nosplash`; XENV has XR_RUNTIME_JSON, TMWXR_LOG,
    TMWXR_STATS_EVERY=72, `TMWXR_RES=${TMWXR_RES:-320x336}`, TMWXR_UNTHROTTLED=1. tmwxr logs to `tmw/xr/tmwxr.log`
    (TMWXR_LOG), exporter to `tmw/export.log` (cfg).
  - Quest VR results: direct start alone reaches `xrBeginSession viewConfig=2` ~15 s after start (q25); with the
    Godot app hooked first it may take 1-2 min (q23: 70 s, 771 snapshots; q24: stalled after xrCreateSession in
    170 s). In VR mode the game boots into world `MainMenu` (q22/q23/q25: levels=0, alive=631, widgets=184) — NOT
    the Spark gameplay world that flat mode boots into. With TMWXR_RES=320x336 the UE runs 5+ ticks/s alongside the
    Godot app. tmwxr bridge attach: `xr bridge: attached Local\TMWXRBridge (seq=3 tracking=0)` in q23 — tracking=0
    because `xr_rig` was the slice node (XRCamera3D/XRControllers are siblings) -> fixed to `get_tree().root`
    (Godot 0fa3ab0) + new Android .so (set_feedback_xr was missing from the APK before) + APK re-exported
    (02:03) + installed. q25 (UE started first, Godot app launched after `xrBeginSession`): app hooked at 02:10:50
    and kept rendering (68 fps, proc 17 ms, spot 03_Potboy_Valley), but the UE log shows NO `tcp: client connected` and
    tmwxr.log no bridge attach — the app's TCP connect never completed in that order (see NEXT 1).

## NEXT (in order)

1. Verify the XR feedback loop live on Quest with the fixed APK. Prefer the order that worked before: launch the
   Godot app first (wait for `TMW_STATE: hooked`), then `VR=1 LINGER_S=150 bash scripts/quest_hybrid.sh q26 tick:0
   170 TMW_TCP_PORT=47100 TMW_SNAP_MS=100` (give the UE up to ~170 s; app-first works, see q23). Check:
   logcat `TMW_STATE xr: cam=/root/TMWPlayerVR/XRCamera3D ctrls=2 pos=... rot=...` (first scan) + `TMW_STATE frame=`
   (frames arriving), UE log `tcp: client connected`/`feedback: vis=... hit=...`, tmwxr log `xr bridge: attached ...
   tracking=7` (or 3 if hands at origin), `xrLocateViews(bridge): head=(...)` matching the `TMW_STATE xr:` pos/rot,
   `xrGetCurrentInteractionProfile -> '/interaction_profiles/oculus/touch_controller'`. If the app-after-UE order is
   needed instead, debug why `StreamPeerTCP.connect_to_host` never completed in q25 (the retry code in `_tcp_poll`
   creates a fresh StreamPeerTCP every 1 s on ERROR/NONE; maybe the status stayed CONNECTING or `_tcp_poll` was not
   reached — add a one-shot print of the status).
2. Get the VR-mode UE out of `MainMenu` into the gameplay world: the flat path uses the patched `Slot01.sav`
   (PlayerStartMap tag) + `Engine.ini GameDefaultMap` and lands in the Spark world; the VR path (direct start, same
   prefix config) lands in the `MainMenu` world. Options: drive the menu through bridge input (now that buttons
   flow: X/A/trigger via feedback -> tmwxr action state), or find the config/args that makes VR start in the save
   world. Log the world name (already in the exporter log since 09c7b18) to confirm.
3. 72 fps at full quality / `XR_FB_space_warp` off / GameThread + exporter cost at 72 fps. The blocker is that the VR
   path needs a real RHI (D3D11) in UE: under `-nullrhi` UE never calls xrCreateSession (PC probe), so UE really
   renders 2x1680x1760 through Turnip while Godot renders too. `TMWXR_RES=320x336` is a loop-test workaround. Options
   to explore: make UE's OpenXR/XR init + swapchain work with the patched nullrhi path (tmwxr is our runtime — e.g.
   accept the session without graphics requirements / fake the D3D11 device), or intercept the VR render path.
4. Dynamic-state driver features not yet driven in Godot (skeletal poses/morphs, spawns/despawns via
   `primary_asset_id`, MID/MPC param values, dynamic light photometry, `SEC_ENV_STATE` fog/sky, FX state, ISM
   deltas, widgets, tracking origin/fades); unmasked animated parity on PC with `.tmwsnap` tapes; bring design items
   back to the advisor (chat 6ff762dd86cb6196 via `.oak/tmp/temp5/gem.py`, `PYTHONIOENCODING=utf-8`).

## ADVISOR (user's standing request: bring the design items back once the main parts are done)

The user runs a Gemini web chat as design advisor ("senior technical advisor / design reviewer", Google account
sandiegosaurus@gmail.com, mode "Deeper analysis 4 Neon", thinking High). The user asked: when the main parts are
done, bring all the design items back to the advisor. That review has NOT happened yet — it is the closing item.

- **How to talk to him.** He lives in the user's own Brave profile on Oak's hidden desktop, driven over CDP port
  9333. The Brave window was CLOSED at handoff (user asked) -> relaunch with the WINDOW tool, program
  `C:\Program Files\BraveSoftware\Brave-Browser\Application\brave.exe`, args
  `--user-data-dir=C:\Users\sussy\AppData\Local\BraveSoftware\Brave-Browser\User Data --remote-debugging-port=9333
  --remote-allow-origins=* --no-first-run --no-default-browser-check --window-size=1480,980
  https://gemini.google.com/app` (do not modify the profile; do not launch while the user's own Brave is open,
  same profile lock). Then `python .oak/tmp/temp5/gem.py eval "<js>" --page=gemini` (Playwright connect_over_cdp;
  `PYTHONIOENCODING=utf-8`). Existing chat: id `6ff762dd86cb6196` (the long-running design review thread).
  To send: `[contenteditable="true"]` is the composer -> `keyboard.insert_text(prompt)`, click button aria-label
  "Send message"; the answer fills the last `model-response` element's `.innerText` when generation finishes
  (while thinking it only shows the thinking title). `.oak/tmp/temp6/send6.py` is the last prompt-sender example;
  prompts 1-6 and answers are in `.oak/tmp/temp5/gemini_resp*.txt` and `.oak/tmp/temp6/{prompt6.txt,
  gemini_resp6.txt}` (scratch, not committed). Earlier advice summaries are in SESSION.md ("Gemini's advice",
  "Advisor review" sections). The advisor's advice is advisory the user wants weighed, not orders — verify his
  claims against the repo (SESSION.md has examples where he was wrong on nullrhi_render internals).
- **What he already said (standing directives from the last consult, resp6).** Keep the Godot port's scene and
  renderer (no second renderer): the hybrid owns runtime state fidelity (transforms, skeletal poses,
  spawns/despawns, MID/MPC parameters, dynamic lights, FX triggers, streaming levels, UI, XR input/poses/tracking
  origin/fades); the port's shared renderer owns static visual exactness (shader, tonemapper, lighting, shadows,
  fog, TAA). Don't block Quest B2 chasing 0.97 -> 0.99 static parity on PC (Stage 3 at 0.97-0.978 is the port's
  ceiling band). Loopback TCP fine (TCP_NODELAY). Don't 5 cm-gate moving actors: bind by stable paths + pooled
  spawns. Unmasked animated parity to be judged later with recorded `.tmwsnap` tapes.
- **Design items to put in front of him now (list formed at handoff):**
  1. The 72 fps problem on Quest: the VR path needs a real RHI in UE (under `-nullrhi` UE never calls
     xrCreateSession; `-nullrhi` patched is flat-only), so UE really renders 2x1680x1760 through Turnip under FEX
     while Godot also renders. Options: make UE's XR/session init + swapchain work with the patched null-RHI path
     (tmwxr is our runtime: accept session without graphics requirements / fake the device), intercept UE's VR
     render submission, or accept reduced `TMWXR_RES` + heavy Godot-side budget work. Ask which is least risky and
     what to measure first.
  2. Presentation pipelining (zero-lag pose -> displayed world one UE tick behind; presentation lag) and anything
     else that changes behaviour vs the shipped exe: needs the user's sign-off, worth framing for the advisor.
  3. Dynamic-state ownership split: which remaining snapshot sections Godot should drive (skeleton poses/morphs
     via a replica vs pose arrays, spawns/despawns via primary_asset_id, MID/MPC param values, dynamic light
     photometry, SEC_ENV_STATE height fog/sky, FX state (CPU Niagara particle payload vs GPU replica), ISM deltas,
     widget/UMG semantics, tracking origin/fades) and the binding strategy.
  4. VR boot flow: the VR-mode game lands in the `MainMenu` world while flat mode boots into the Spark checkpoint
     world (same prefix save/Engine.ini). Drive the menu through bridge input (X/A/trigger) or find a config route.
  5. XR feedback loop verification plan + haptics semantics (we send hand/amp/freq/dur in SEC_HAPTICS; check the
     UE->Godot direction is the right one).
  6. Parity bar for animated/unmasked content; audio listener; UMG/UI path; XR_FB_space_warp off.

## TRAPS / RULES

- Never modify the game install on disk; PC runs on the hidden desktop only; restore Engine.ini/Slot01.sav/
  GameUserSettings.ini (read `.bak` only); don't push; commit tag `[deepseek 1214]` + body
  `Work by: [deepseek 1214] (DeepSeek V4.1 Flash 1214)`; Godot repo: only own files (partial index pattern).
- Quest: adb server must run in a TASK (`adb -a nodaemon server start`); it dies on every APK export -> restart +
  `adb connect 192.168.0.232:5555`. Always `bash scripts/q.sh end; bash scripts/q.sh cleanup` after runs; app
  cleanup `am force-stop com.local.themidnightwalk` + `rm -f files/tmw_*.txt`. `export MSYS_NO_PATHCONV=1` (then adb
  local paths must be Windows paths for push/pull — `$(cd dir && pwd -W)/file`).
- Git Bash here has no `pgrep`; chained sleeps are blocked in EXECUTE (use until-loops); `logcat -d -s godot:V `
  buffer scrolls fast (TMW_QUEST_PERF each frame) — grep early or pull quickly.
- Confusion sources seen: tmwxr on Quest is loaded from the bench dir (push there!); env vars unreliable on Quest
  (files: tmw_export.cfg, tmw_extra_args.txt, tmw_render_profile.txt, tmw_lock_camera.txt, tmw_start_spot.txt);
  unpatched-mode world search happens every TMW_WORLD_EVERY ticks (default 5) — if the game is slow it may find the
  world late; `feedback` XR fields need the Godot XR rig (xr_rig = scene tree root) AND the Android ext rebuilt.
- Device state at handoff: Amphora session ended, Godot app force-stopped, its arg files removed (re-create them
  before launching the app, see TOOLS.md), tmw_extra files on /sdcard/Download/amphora-test/tmw/ + tmwxr/ hold the
  latest builds.
