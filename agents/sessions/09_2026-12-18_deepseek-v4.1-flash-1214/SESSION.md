# Session 09 — [deepseek 1214], DeepSeek V4.1 Flash 1214 — started 2026-12-18

User message (12-18): parity feedback (numeric per item, shader checks, isolated VFX/vignette/LOD views, full-frame SSIM
only as a gate) + decisions: (1) lossless default stays, (2) foveation 2 ok, review cards yes, (3) tick-behind "has to
be", (4) order: VR-mode path first, then UE tick/G2, then flat-mode finishing, (5) start the parity framework. Asked for
a full plan to the final goal and to consult the advisor.

## Done so far
- `reference/PARITY_FRAMEWORK.md` rewritten to v0.2: layers L0-L4 (per-section numeric tables incl. T1 tape-to-tape and
  T2 statediff; L2 shader numeric probes; L3 isolated renders R-geo / R-lit / R-lod / R-vfx / R-post; L4 frame gate),
  report format, review cards (foveation 2 approved), build order.
- `reference/PLAN_BRANCH_B.md`: "Order of work from now" replaced by the roadmap to the final goal with phases
  B (VR-mode path: B1 MainMenu -> gameplay, B2 UE VR without real RHI, B3 XR feedback live, B4 input drives gameplay,
  B5 frame contract) -> C (UE GameThread / Gate G2 on Quest, Branch C fallback) -> A (rendering gaps 1-9) -> P (parity
  framework, parallel) -> gates (G1 failed, G2 unassessed) + discrepancy -> closure table.
- `DECISIONS.md`: D-011 update (v0.2 direction), D-014 (user decisions 12-18), D-015 (parity layers L0-L4).
- Advisor: prompt in `.oak/tmp/temp9/prompt9.txt` sent to chat 6ff762dd86cb6196 (users 10 -> 11); reply polled by
  `.oak/tmp/temp9/poll9.py` -> `.oak/tmp/temp9/gemini_resp9.txt` (copy to `advisor_resp9.txt` when in).
- Framework build:
  - `scripts/pc/parity_truth.py` (L1 checkers, 13 sections; `--selftest`; identity PASS + different-scene FAIL smoke);
  - `scripts/pc/tmwsnap_dump.py` extended: skeleton poses, MID/MPC tables, decals, widgets, ISM, captures, custom prim;
  - `agents/reference/review_cards/`: README + RC-01 occlusion culling off (pending), RC-02 foveation 2 (approved 12-18),
    RC-03 vignette blur half, RC-04 occ rays 1024, RC-05 occ cap 1M (pending).
- Commits: 4604376 (decisions, parity spec v0.2, roadmap, parity_truth.py), 13e3ac4 (review cards), 22bd6b5 (L1 decode +
  checkers for the remaining sections).
- Advisor: first send (session 09 prompt) failed after ~15 min with "Can't reach Gemini (1185)"; Retry clicked; the
  second attempt completed (16,580 chars) -> `advisor_resp9.txt` (copy of `.oak/tmp/temp9/gemini_resp9.txt`). Takeaways:
  insert sp100 + foveation 2 GPU gate right after B2; measure C in VR mode; B2 probe = real -dx11 -vr + tmwxr
  (TMWXR_RES=64x64) + bIsGameRenderingEnabled=0 (UE 5.3 XR fails on -nullrhi); B6 lifecycle (BIND_IMPORTANT, sleep ->
  TMW_FLAG_PAUSED, TCP reconnect both orders); G2 fail > 12.5 ms GT alone at cpuLevel 6; Branch C order exporter ->
  spins -> AngelScript VM; parity: RenderDoc GBuffer extraction + EngineShowFlags (viewmode Exec compiled out in
  shipping), SPIR-V pair probes, tolerances, VFX/LOD/post metrics; unlisted discrepancies (hand lag at 24 Hz, blink
  gameplay, stereo specifics, morphs/WPO/mirrored transforms, sequencer cameras, audio listener/latency). Folded into
  PLAN_BRANCH_B.md (gates, B1-B6, C, A10, table), PARITY_FRAMEWORK.md, DECISIONS D-016, STATUS.

## Phase B work (same session, continued)

### B1 - why VR boots MainMenu: different Wine prefix; fixed (dev route)
- Amphora keeps per-launch-target settings: files/amphora/settings/games/<id>.json (wine.args + wine.env) and the prefix
  is files/amphora/prefixes/<ditto id>. VR launch (`TheMidnightWalk -dx11 -vr -windowed -ResX=1280 -ResY=720 -nosplash`)
  = id 10b7b3cacdbb; flat launch (tmw_launch --inject ... -nullrhi -nohmd) = id b83c5d644992. The flat prefix had
  Engine.ini `[/Script/EngineSettings.GameMapsSettings] GameDefaultMap=/Game/Levels/TMW_TheSpark_Persistent.TMW_TheSpark_Persistent`
  (line 77) + SaveGames/Slot01.sav (9035 B, BP_SaveGame with TMW_TheSpark_Persistent checkpoint actor); the VR prefix
  10b7b3cacdbb had neither (Engine.ini 4278 B, no SaveGames dir).
- Fix: backed up VR Engine.ini (`.oak/tmp/temp9/vr10b7_Engine.ini.orig`), appended the GameMapsSettings section, copied
  Slot01.sav into 10b7.../Saved/SaveGames/ (via /data/local/tmp + run-as app.amphora cp; backup/restore is app data, the
  game install was not touched). Result: the VR process boots the Spark gameplay world: export.log
  `patched mode: world ... (TMW_TheSpark_Persistent) found`, snapshot alive=4163 levels=9 widgets=227 skinned=50
  niagara=118 (MainMenu was alive=631 levels=0 widgets=184). (The authentic menu-driving route via tmwxr stays the plan
  for B3/B4 validation.)

### B2 - zero-render VR: TMW_VR_NORENDER=1 (exporter) -> real RHI + XR session, no scene draw
- hybrid/tmw_export.c: in unpatched (VR) mode with TMW_VR_NORENDER=1 pretick() calls patched_pretick(): keeps
  FViewport::bIsGameRenderingEnabled (0x7e69630) = 0 every tick (log shows the engine set it back twice: 'was 1, clearing
  (hit 0/1)'), UpdateLevelStreaming every tick, ViewLocationsRenderedLastFrame fill; tickflush cvars stay patched-only.
- s9_vr1 / s9_vr2 / s9_vr3 (UE VR alone, TMWXR_RES=320x336, cfg TMW_SNAP_MS=100): tick rate ~66-70/s (was 5.9-6.6/s
  with the render), 0 xrEndFrame calls (no frames presented), snapshot (stream) every ~100 ms, guard fires once
  (snapshot 11/13 read fault -> next snapshot keyframe, ok). UE memory during norender alone: wine PSS ~200 MB,
  app.amphora ~95 MB; MemFree 409-548 MB, MemAvailable 1.21-1.36 GB.
- UE 5.3.2 source (mirror Mccrae15/Unreal-engine-5.3.2; .oak/tmp/temp9/OpenXRHMD.cpp, ue_priv/LevelTick.cpp):
  UWorld::Tick calls XRSystem->OnStartGameFrame (LevelTick.cpp:1323) / OnEndGameFrame (1781). FOpenXRHMD::OnStartGameFrame
  (OpenXRHMD.cpp:3022) calls UpdateDeviceLocations(true) (xrLocateSpace per device, :3194) every tick and
  OnBeginSimulation_GameThread (:3191) -> xrWaitFrame + EnumerateViews (xrLocateViews) -> but that returns early unless
  bShouldWait (set only by OnBeginRendering_GameThread from the render path) and RenderBridge. Input:
  OpenXRInput FOpenXRInput::SendControllerEvents -> xrSyncActions. FOpenXRHMD::GetCurrentPose reads cached DeviceLocations.
- tmwxr instrumentation (xr/tmwxr.c): FRAMELOOP log every 72 ticks (++g_n_ticks in xrWaitFrame and xrSyncActions) with
  wait/locviews/locspace/sync/poll/end counts and rate; once-only 'first xrSyncActions call' / 'first xrLocateViews call'.
  In s9_vr1/vr2: FRAMELOOP 0 lines -> xrWaitFrame never called (bShouldWait stays false without rendering).

### B3 first light - app (hybrid) foreground + UE VR norender, app-first: WORKS (s9_co_vr2)
- h1_coexist.sh with `PKG=com.local.tmwhybrid APP_ARGS="--hybrid --spot=0 --hide-companions --no-msaa
  --ue-screen-percentage=25 --state-log --state-tcp=47100 --state-feedback --gd-prof" VR=1 TMWXR_RES=320x336 LINGER_S=70
  SNAP_MS=100 UE_EXTRA="TMW_VR_NORENDER=1"`.
- Results: app hooked 20:26:52, `tcp connected 127.0.0.1:47100` 20:27:25, UE VR world found 20:28:0x; TMW_STATE frames
  1..255 over 20:28:08-20:28:39 (~8 Hz), nodes 1337, feedback 255, unresolved 0; app 72 fps, proc_ms 11.45-11.53,
  rcpu 4.0-4.8, dc 1360 tris 747864; tmwxr: 'xr bridge: attached Local\TMWXRBridge (seq=5 tracking=7)' 20:28:09.303,
  'first xrLocateViews call cap=0', 'first xrSyncActions call' 20:28:07.893, 'xrLocateSpace(hand 0 grip)' after attach.
  VrApi FPS=72/72 App ~ (from s8: 11.1 ms). No xrEndFrame (UE presents nothing; Godot owns the real session).
- Memory: a first attempt with the old full port app (com.local.themidnightwalk, default PKG of h1_coexist) failed: the
  RunActivity app.amphora process died ~0.7 s after start (3 retries, 20:10:25-28) and a manual VR start was LMK-killed
  15 s in (free 280 MB, swap 2.6 GB used; killinfo 22551 app.amphora:wine; 'LMKKillNotifier ... Amphora'). With the
  hybrid app (--hybrid, 1.7 GB PSS) the VR norender session starts and survives alongside. Still tight: MemFree ~0.3-0.5 GB.
- Commits: 209992b (TMW_VR_NORENDER, tmwxr counters, h1_coexist UE_EXTRA); tmwxr counter extension (locspace/poll/ticks).

### s9_co_vr3 (same recipe, tmwxr with full counters) - XR calls per tick in norender VR
- FRAMELOOP lines (tmwxr.log): ticks=217..577, wait=1 (constant), locviews=2 (constant), locspace 1512 -> 4032
  (+504 per 72 ticks = 7 per tick), sync 431 -> 1151 (+144 per 72 = 2 per tick), poll 221 -> 581 (+72 per 72 = 1 per
  tick), end=0. Tick rate during the app stream 30-55/s (app at 72 fps proc 11.9 ms).
- Reading (UE 5.3.2 source): OnStartGameFrame every tick -> UpdateDeviceLocations -> xrLocateSpace x7 (head + hands
  aim/grip; live bridge poses from the app via the exporter feedback -> shm) and xrPollEvent x1; input plugin
  SendControllerEvents -> xrSyncActions x2 per tick (buttons/axes from the bridge); xrWaitFrame/xrLocateViews only the
  initial pair (bShouldWait default true in the ctor -> one WaitFrame + EnumerateViews; then false because
  OnBeginRendering_GameThread never runs without a render). xrEndFrame 0 (nothing presented; Godot owns the display).
- So gameplay sees live head/hand poses (GetCurrentPose <- DeviceLocations) and live action states every tick with zero
  UE render; no tmwxr frame pacing (UE tick limiter governs: 30-55/s with the app, 66-68/s alone).
- Still to verify for B3/B4: that UE's game camera / hand rigs actually move with the bridge poses (snapshot views vs
  app XR pose), input actually drives gameplay (needs a controller press or a synthetic feedback injection), haptics.

### B3/B4 verification - VR game mode + synthetic feedback harness (xr_inject.py)
- ROOT CAUSE of "hands don't track": the VR launch needs the launch option `-vr XRSystem` (two command-line tokens; the
  game searches the command line string for `-vr XRSystem`, code at exe rva 0x49e9160; the string sits at rva 0x6f81890,
  also mentioned in community posts). With only `-vr` the process runs the FLAT-screen player (BP_DefaultGameModeFS +
  BP_PlayerFS, with an OpenXR session and 6 fps stereo rendering): every earlier "VR" run (q25, bench_vr, s9_vr1-5) was
  in FS gameplay mode. Patched scripts/quest_hybrid.sh + scripts/bench_vr.sh to `-dx11 -vr XRSystem -windowed ...`.
  Result in the snapshots (comps 4506 -> 7327): BP_DefaultGameModeVR_C, BP_PlayerControllerVR_C, BP_PlayerVR_C (VR
  Replicated Camera, Left/Right Grip Motion Controller, MenuModePostProcess, SceneCaptureComponentCube) and hand actors
  VRHandLeftActor/VRHandRightActor (SkeletalMesh, Interactor, DistInteractorComponent, OverlapInteractor, Arrow,
  LookAtPlayer, Widget_Debug, PhysicsConstraintComponent, BP_VRHandCraneActor).
  A `?game=/Game/Core/GameModes/BP_DefaultGameModeVR.BP_DefaultGameModeVR_C` suffix in GameDefaultMap did NOT change the
  game mode (still FS) - reverted (the URL option is ignored by the game's game-instance override).
- tmwxr bug fixed: `xrGetActionStatePose` returned isActive=XR_FALSE always -> OpenXRInput's
  GetControllerOrientationAndPositionForTime returns false -> VRExpansion GripMotionControllerComponent
  (UMotionControllerComponent, PollControllerState -> IMotionController::GetControllerOrientationAndPosition ->
  xrGetActionStatePose -> OpenXRHMD->GetPoseForTime(DeviceLocations[id])) never gets a pose. Now: pose actions
  (type 4: *-grip-pose / *-aim-pose / *-palm-pose, hmd-*) are active while the bridge tracks that device
  (tracking bit per hand/HMD).
- scripts/pc/xr_inject.py (new): PC-side synthetic feedback client. `adb forward tcp:47101 tcp:47100`, connects to the
  exporter's TCP stream, parses the 64-byte tcp header ([u32 magic,ver,flags,pad][u64 frame_id][u64 seq][u32 n][u32 total])
  + snapshot blob via tmwsnap_dump.parse(bytes) (now accepts bytes), and sends TmwFeedbackPacket(s) as the Godot app
  would ([u32 384][packet]; ctypes layout checked against the C struct: size 384, eyes 16, vw 160, hand_aim 168/216,
  hand_grip 248/296, button_mask 328, axes 336, vis_count 368). Timeline (default mode, t=0 at steady stream): rest0
  0-3 s, yaw sweep +-35 deg (Y-axis) 3-9 s, rest1, head position sweep (+-0.25/0.15/0.20 m) 12-18 s, rest2, hands 21-30 s
  (left/right grip poses moving), rest3, buttons 33-43 s (RT, LT, right stick X/Y, left stick X, A, right grip), end.
  `--mode pulses`: 0.5 s presses with rests. The harness waits for a steady stream (8 snapshots within 1.2 s, >=6 s after
  the first) because UE stalls ~9.7 s after the first keyframe burst while the level loads (tmwxr FRAMELOOP: 73 ticks in
  12.8 s at startup, then 30-35 ticks/s in VR mode vs 44-53 in FS mode).
- Results (s9_vr12 whole timeline in VR mode; s9_vr10 same phase breakdown; s9_vr11 pulses):
  * head yaw: injected +-35 deg -> POV yaw tracked exactly, -175 - injected (axis mirror): inj +35.0 -> -209.7,
    inj -34.1 -> -143.5 (peaks +-35 within one 100 ms sample).
  * head position: injected ranges (0.50, 0.30, 0.40) m -> POV range (41.9, 51.8, 30.0) cm = UE dX=-z, dY=+x, dZ=+y (cm).
  * hands: hand-actor comps change in 70-91 of 81 hands-phase snapshots (and 0-3 in rest phases) -> hand rigs follow the
    bridge grip poses.
  * input: left stick X=-1 -> strafe ~350 cm/s (AddMovementInput via MW_PlayerVR::MoveRight); right stick X=1 -> snap
    turn -175 -> -145 (30 deg, MW_PlayerVR::Turn Snap30); triggers / A / right grip: no visible snapshot effect in this
    spot (no interactable in reach).
  * anomaly: with 0.5 s stick pulses the player kept walking ~4.5 s after the first release (vr11: press 2.0-2.5 s ->
    walked until ~7.0 s; second press 5.0-5.5 s changed heading, decel 6.6-7.2 s). After the snap turn the pawn slid
    downhill (no input) until it stopped at (-9650,30026,-1981). Open: game locomotion design vs injected action-state
    zero handling (OpenXRInput injects State.currentState each tick; needs a longer press/release test + BP check).
  * root cause of a harness mis-read earlier: t0 was taken from the first snapshot instead of the steady stream, so the
    yaw sweep fell into the startup stall (fixed: t0 = snap_times[-8]).
- Commits: (this turn) scripts + tmwxr fix + docs.

### Stick zero test (s9_vr13, axes timeline: -1 for 1 s, rest, -0.5 for 1 s, rest, +1 for 0.5 s, rest, turn)
- Analog magnitude IS applied: left stick X=-1 -> ~350 cm/s; X=-0.5 -> ~110-130 cm/s (about a third); +1 -> walks the
  other way immediately. So every value change (including non-zero) reaches the game and is used per tick.
- Zero does NOT stop the pawn: after release the pawn keeps the last velocity (350 or ~115 cm/s) and only stops when it
  hits an obstacle (same corner at (-8708,29725) in vr11 and vr13 after ~16 m; the unstoppable walk in vr10 ended at
  (-9650,30026)). Three runs, same behaviour. The 4.5 s "coast" in vr11 was just the time to reach the obstacle.
- Interpretation: the axis value 0 does reach Enhanced Input (UEnhancedPlayerInput::ProcessActionMappingEvent resets the
  action value to 0, trigger state -> None -> Completed should fire; the analog 0.5 reaction proves the same path).
  So the missing stop is on the game side: the VR pawn either has ~zero walk braking (no friction/braking decel) and
  relies on calls that only come from Triggered (value != 0), or the BP's stop is not wired to Completed. Need: probe the
  VR pawn's CharacterMovement props (GroundFriction, BrakingDecelerationWalking, MaxWalkSpeed, MaxAcceleration) through
  the exporter reflection, and/or list BP_PlayerVR_C's input-bound UFunctions, or read the BP from the pak. Compare with
  the FS player (MW_PlayerEnhancedInput: flags set on Triggered, cleared on Completed).
- Harness: `--mode axes` added (AXES_PHASES). Summary: captures/quest/s9_inject/xr_inject_vr13.summary.json.

### Probe: why the VR pawn keeps walking after stick release (TMW_PROBE=1/2/3, exporter reflection probe)
- `hybrid/tmw_snap.h`: env TMW_PROBE=1 one-shot dump of the VR pawn's CharacterMovement; =2 periodic state line every 15
  snapshots (candidates / loc / mode / Velocity / Acceleration / AnalogInputModifier); =3 near-list (actors + Interactable
  components with owners and world positions).  Only with TMW_PROBE set, no cost otherwise.
- Pawn: class BP_PlayerVR_C (Walk-list has TWO candidates: an inactive one at loc (0,0,0) mode 0 and the real one; pick by
  non-zero RootComponent CTW).  CharacterMovement = VRCharacterMovementComponent, MaxWalkSpeed 350, MaxAcceleration 2048,
  GroundFriction 8, BrakingDecelerationWalking 2048, BrakingFrictionFactor 2, BrakingFriction 0, bUseSeparateBrakingFriction 0,
  DefaultLandMovementMode 1 (Walking) -> with AddMovementInput stopping, UE would brake the pawn to rest in ~0.2 s.
- probe2 (s9_vr26, axes timeline): during the stick press: mode=1, vel=(-31,349,0), accel=(-178,2040,0) (|accel| = 2048),
  AnalogInputModifier=1.00.  AFTER the stick returns to 0: **unchanged** - accel still 2048, analog still 1.00 (and after a
  -0.5 pulse: analog 0.38 = (0.5-0.2)/0.8 deadzone of 0.2, kept).  So the CMC keeps receiving the LAST nonzero input every
  tick: the Enhanced Input action value the game uses is not going back to 0 (the analog value is applied correctly on every
  new nonzero value: -1 -> 350 cm/s, -0.5 -> ~115-125 cm/s = 350*0.375, +1 reverses at once).
- UE 5.3.2 Enhanced Input source (in .oak/tmp/temp9): InjectInputForAction path resets the action value each tick and
  fires Triggered only while the value is nonzero; value 0 -> trigger state None -> Completed.  So a normal
  "Triggered -> AddMovementInput(value)" binding would stop receiving Triggered at 0 and the pawn would brake.  The game's
  BP_PlayerVR_C evidently keeps the last nonzero value alive (e.g. caches it and re-applies in Tick / on Completed it does
  not clear).  Open: how the real controller path resets it (not reproduced yet); candidates: bindings on the
  Completed/Started events, or BP caches.  Class field chain (UStruct::Children at +0x50) holds 42 properties, no UFunctions
  (BP functions not enumerable this way).
- Consequence for the product: the app sending axes=0 on stick release will leave the player walking; needs a workaround
  or finding the real stop path (see below).  Note: no toggle/walk-mode setting found in exe strings or scripts.

### Harness: closed-loop navigation + interact mode (scripts/pc/xr_inject.py)
- `--mode goto --target X,Y | --waypoints "x1,y1;x2,y2;..." --orbit R [--speed S] [--then-interact]`: closed-loop stick
  controller (reads POV pos/yaw from snapshots; sticks in the pawn's local frame: ax[0] = strafe right, ax[1] = forward;
  deadzone-aware raw magnitude = 0.2 + 0.8*m; waypoints advanced when within 70 cm or after 7 s; final arrival when within
  orbit+25 cm or stuck 2 s; stuck = no move > 3 cm in 2 s while commanding).
- `--mode interact [--rhand x,y,z | --rhand-world X,Y,Z] [--ryaw deg] --then-interact`: scripted phases rest/reach/trig/
  grip/trig2/a/triggrip (+ 1.5 s holds); right hand placed at the tracking/world target (world-anchored converts via the
  live POV pos/yaw: tracking x right, y up, z back; hand world = root + right*x + up*y + fwd*(-z), root z = POV z - 165).
- Harness records right-hand component world positions during the interact phases (rec["rh"], printed "hand t=... ph=...").
- Tracking-space -> world axis check (vr12 pos_sweep): +x -> pawn right (world (-0.5,-96.9) cm/m at yaw -175), +y -> +Z
  99 cm/m, +z -> +X 102 cm/m = BEHIND the pawn (OpenXR -z forward): hand at (0.94,1.22,-0.94) lands 0.94 m right/forward/up.

### Navigation / interaction attempts (s9_vr30..vr36)
- Interactables near the start (probe3): BP_DecorativeCandle_C_5 (TorchPoi + Interactable components at (-8923,28314,-1873)
  / (-8937,28331,-1862), ~6.4 m from spawn), BP_Matchbox_C_2 (BPC_Interactable_Matchbox at (-9078,28696,-1796), ~9.5 m),
  collectibles 25 m+ (BP_CollectibleDaughter_C ...), hatches, candles, Shadowgates (all 25 m+).  BP_MatchRespawner_C
  cluster at ~9 m are enemy (Match) spawners, not interactables.
- vr30: goto straight to the candle: pawn blocked at (-8805,28221) (dist 151 cm).  vr32 (stalled start, no stream).
  vr33: waypoints (-8800,28650) -> (-8923,28314): reached (-8838,28416) dist 133 cm, blocked.  vr34/vr35: after arrival the
  scripted hand/interact phases ran (hand reached (-8916,28333,-1865), ~21-22 cm from the candle's interactable components);
  NO haptic (0 "xr bridge: haptic" in export.log), no visible interaction.  vr36 repeated with hand-position logging
  (same).  vr37 (matchbox) the UE start stalled (hook installed, no ticks; also happened vr15/vr32 - flaky start, need retry).
- Still open: whether the candle simply is not interactable at this stage (decorative; "TorchPoi" suggests lighting with the
  torch, not owned yet) or the hand/aim needs to be closer / oriented; the matchbox test is pending.

### INTERACTION + HAPTICS VERIFIED (s9_vr38): matchbox
- goto waypoints (-8800,28650) -> (-9020,28690) orbit 70, then-interact with the right hand world-anchored at the matchbox
  interactable component (-9078,28696,-1796): hand landed at (-9079,28696,-1796) (logged via right-hand component transforms).
- Result: **haptics fired end to end**: export.log `xr bridge: haptic hand=1 amp=0.98 freq=1.0 dur=0.02` /
  `hand=1 amp=0.34 freq=0.3 dur=0.13` / `hand=1 amp=0.00 freq=160.0 dur=0.01`; tmwxr.log `haptic: hand=1 amp=0.98 freq=1.0
  dur=0.020 (action='right-controller-vibration')` at 22:54:52.370, .499, .532. That is OpenXRInput
  SetHapticFeedbackValues -> xrApplyHapticFeedback -> tmwxr x_ApplyHapticFeedback -> bridge haptic_seq -> exporter
  xrb_poll_haptics (log + TmwHaptics snapshot section) -> app. Right hand (hand=1) as expected.
- And the game reacted: BP_Matchbox_C_2 (BPC_Interactable_Matchbox) spawned matches: new entities BP_Match_New_C with
  GrabInteractable / ReloadTrigger / FlammableCollider / NS_MatchFlameFX / NS_MatchSparkFX / vr_socket_r/l / HeadTransform
  (13 new comps at t=12.5 = hand arriving at the box in the "reach" phase, before any button; 12 more at t=18.1 in "grip").
  Hover/select haptic + spawn happened on hand proximity (LightMatch overlap in MW_Matchbox.as), so the trigger/grip button
  itself was not needed for this one; buttons are verified earlier (sticks drive locomotion / snap turn).
- Note: the candle (vr34-36) did not react: decorative candles are TorchPoi-type, not a pickup; the matchbox is the right
  target.  Interactables are reachable with the goto controller: pawn blocked only by meshes, the 2-waypoint route
  (-8800,28650) -> target works.
- B4 gate items now: poses (head/hands) verified vr6-vr12; buttons: sticks verified (analog + snap turn), triggers/A/grip
  press not tested against an interactable yet (the matchbox acted on proximity) - optional; haptics verified vr38;
  interaction verified vr38 (matches spawned).
- vr37: UE start stalled (hook installed, no ticks) - flaky VR start seen at vr15/vr32/vr37; retry works.

### G-GPU probe (app alone, Potboy Valley spot 0, --hybrid, --hide-companions --no-msaa, foveation level 2)
Captures captures/quest/s9_ggpu_*. `VrApi App` medians (GPU-bound frame time; GPU%=1.00 saturated unless noted):
- sp25: 10.83 ms, FPS 73, GPU% 0.89, dc 1360 tris 748,864 vram 1582 MB
- sp50: 13.49 ms, FPS 66-67
- sp100: **21.36 ms**, FPS 42-43, TW 0.97, Stale 30, proc_ms 24.4, rcpu 3.4, setup_ms 93-123 (was ~0.1 at sp25)
- sp100 --debug-pp-bypass: 19.12 ms (-2.24)  |  sp100 --no-vrs-tonemap: 20.35 ms (-1.0)
- sp100 --no-volfog --debug-no-fog: 21.41 (0)  |  sp100 --debug-black-sky: 21.39 (0)
Resolution model: cost ~ 10.9 ms fixed + per-pixel 10.5 ms at sp100 (sp50 +2.6, sp100 +10.5 over fixed) -> HALF the
sp100 cost is resolution-independent. Post (pp-bypass) is 2.2 ms of it, VRS tonemap 1.0.
VOID runs (not evidence): --debug-no-shadows / --debug-no-decals / --debug-list-shaders are checked against
OS.get_cmdline_user_args() only and _debug_hide_pass() runs only in the snapshot path (_snap_frames == 18), so
--debug-hide-shader=clay_/.gdshader did nothing live (dc stayed 1360; no TMW_DBG_HIDE line) and
--debug-hide-transp-except hid nothing (0 TMW_TRHIDE).
Verdict vs G-GPU gate (stop if sp100 > 16-18 ms with no credible lossless+approved path to <= 12.5 ms): STOP met at
21.4 ms. 12.5 ms would need sp~40-45 (sp50 is 13.5) or cutting ~9 ms: PP 2.2 + a breakdown of the fixed ~11 ms
(geometry 748k tris / 1360 dc vs post passes - needs a GPU capture or a live breakdown hook; the snap-path hide flags
are PC-only). Escalate to the user before Phase A polish (recorded in STATUS.md).

### B5 pacing - notes for the next step (not implemented yet)
- UE 5.3.2 OpenXR HMD flow (OpenXRHMD.cpp): FOpenXRHMD::OnStartGameFrame (runs every tick in VR norender: it produced
  UpdateDeviceLocations / xrLocateSpace x7 per tick) -> OnBeginSimulation_GameThread: `if (!bShouldWait || !RenderBridge)
  return;` -> xrWaitFrame(...) -> EnumerateViews -> bShouldWait=false. Only FOpenXRHMD::OnBeginRendering_GameThread (called
  from the render pipeline when a frame starts rendering; virtual on IXRTrackingSystem, IXRTrackingSystem.h:416) sets
  bShouldWait=true. In norender mode nothing calls it -> no wait -> ticks run at 66-68/s (the game's Engine.ini
  [SystemSettings] t.MaxFPS=72 limiter is what roughly holds the pace today).
- xrEndFrame is called from the pipelined RHI-thread path (OpenXRHMD.cpp:3407) after xrBeginFrame (3248); none of that
  runs without rendering.
- B5 options: (a) exporter calls IXRTrackingSystem::OnBeginRendering_GameThread each tick (needs the XRSystem object:
  GEngine field / vtable scan) -> UE calls tmwxr xrWaitFrame each tick -> tmwxr blocks until the app's frame token
  advances in the bridge state (needs a frame counter from the app feedback; today feedback ~ state rate); (b) pace in
  the exporter's pretick directly (block until a frame token from the app, timeout ~10 ms to keep the game alive
  without the app); (c) leave t.MaxFPS=72 and only measure. Also to verify: XR_FB_space_warp/ASW inactive (no
  space-warp references in the project or scripts; check the runtime side), layer pose == rendered pose.

### 10-min soak attempt 1 (s9_soak1, app sp25 + UE VR norender, h1_coexist 25 1 620): FAILED on device sleep
- App (Godot hybrid, pid 2035): alive and steady the whole 10.5 min (23:40:17-23:51:31): VrApi FPS 72-73 (per-segment
  min 68-70), App 11.2 ms, GPU% 0.94, Stale 0 after warmup, proc_ms 11.3-11.8, rcpu 3.8, dc 1360, tris 748k; no errors
  in logcat (only the 2 startup godot warnings).
- UE side died at 23:41:17, ~45 s after start: tmwxr.log ends 23:40:59 (session created state 1->2, reference spaces;
  never reached running), export.log last write 23:41 ("world found"); device ls shows the wine processes gone at t=42 s.
- Cause: the headset was asleep (not worn, user away): dumpsys power mWakefulness=Asleep, mIsPowered=true, mStayOn=false,
  stay_on_while_plugged_in=0. Logcat: 23:40:30.207 broadcast com.oculus.vrpowermanager.prox_close (the script's own prep)
  -> 23:40:36-37 wave of "Process ... has died: cch+... CEM" (identitymanagement, permissioncontroller, settings,
  socialplatform, deviceauthserver, acore, horizonos.openxr.runtimebroker) -> 23:40:42 "Test idle passed" -> 23:41:16
  WIN DEATH app.amphora RunActivity/SessionActivity -> 23:41:17 "Process app.amphora (pid 3014) has died: fg +1 TOP" +
  "app.amphora:wine (pid 3073) has died" (also com.mantasylum.keepalive died: prcp FGS, com.oculus.ocms/horizon/metacam).
  The foreground godot app survived the sleep (kept rendering at 72 fps) - only the backgrounded Amphora/wine session died.
  => B6 territory (sleep/power lifecycle): unattended runs need the device kept awake.
- Fix for retries: `adb shell settings put global stay_on_while_plugged_in 7; input keyevent KEYCODE_WAKEUP` ->
  mWakefulness=Awake, mStayOn=true (restore to 0 afterwards - the user's original value). Retry: s9_soak2.

### 10-min soak attempt 2 (s9_soak2, after stay_on_while_plugged_in=7 + WAKEUP): UE side died again, app script error
- App: steady 72 fps the whole 10.5 min (23:54:43-00:05:58): App 8.9 ms, GPU% 0.79, Stale 0 after warmup, proc_ms 10.9-11.6,
  rcpu 3.7-4.0, dc 1199 (state applied: fewer draws than the 1360 of state-less), 0 disconnects.
- State stream worked only briefly: TCP connected 23:55:15, 6 snapshots (frame 1 KEYFRAME 985,712 B; frame 2 delta 14,872 B;
  frame 3 delta 693,768 B; frames 4-6 small) 23:56:03-23:56:32 (`xr bridge: haptic hand=1 amp=1.00 freq=1.0 dur=0.13`
  x3 in VR mode - the game's own gameplay haptics reached the bridge).
- At 23:56:24 the wine/Amphora processes died again: WIN DEATH SessionActivity/RunActivity -> "Process app.amphora:wine
  (pid 14955) has died: fg +1 TOP" + "app.amphora (pid 14905) has died: fg +1 TOP". This time the device did NOT sleep:
  `dumpsys vrpowermanager` event log shows HEADSET_MOUNTED from 23:53:55 (WAKEUP keyevent) and the prox_close broadcast
  23:54:58 until the script's automation_disable at 00:05:58 (setVirtualProxState(DISABLED) -> DOFF -> goToSleep).
  Instead logcat 23:56:10-24 shows a system-wide die-off wave: backuptransportservice, com.mantasylum.keepalive,
  ocms, metacam, systemui ("com.meta.systemui has died: vis IMPF"), qgo, location proxy ... all "has died" without a
  "Killing" line; binder error -32 to frozen apps. Same kind of wave as soak1 (there 23:40:36-37 + 23:41:16-17).
  So: the UE side survives ~45 s (soak1) / ~2.5 min (soak2) in this coex setup before the system reaps a batch of
  processes; the foreground Godot app survives both times. Needs a full-tag logcat capture next time (lmkd/psimon) to
  tell OOM vs systemui crash cascade.
- App bug found: after frame 6 `SCRIPT ERROR: Trying to assign invalid previously freed instance` at
  tmw_state_scene.gd:203 (`var tn: Node3D = nodes[eid]`) in _sync <- _tcp_poll <- update (x4, 23:56:32.7). `nodes[eid]`
  holds a freed node: _despawn() calls queue_free() on the node, and a bound node can be shared by several eids via
  node_by_actor_comp/_pick_bound_node (or is a child of a node freed elsewhere) -> the dict entry is not cleared.
  After that _sync aborts on every frame. Fix candidate: before using nodes[eid] check is_instance_valid and re-ensure /
  erase; and make _despawn only free nodes it owns (not shared bound nodes). Needs an APK rebuild to test.
- Device state after: mWakefulness=Asleep, stay_on_while_plugged_in=7 still set (restore to 0 when done).

### Fix + rebuild after soak 2 (app freed-node error), verify run s9_co_vr4
- godot_hybrid 8e683ba: tmw_state_scene.gd - _sync re-ensures nodes that are no longer valid (nodes.erase + _ensure_node),
  bound scene nodes get meta "tmw_bound" and are never queue_free'd by _despawn, _despawn keeps shared nodes.
  APK rebuilt (tool 103 s) + installed 00:10:33 (lastUpdateTime verified).
- s9_co_vr4 (app + UE VR norender, 130 s): app 70-72 fps, App 11.2-11.5 ms, proc_ms 13-20, **0 SCRIPT ERROR** - but the UE
  side stalled at startup again ("hook installed at tick 0 (waiting for ticks)", export.log ends there), so no state
  arrived and the freed-node path was not exercised. The UE-start stall has now been seen at s9_vr15, vr32, vr37, co_vr4
  (random, retry usually works) - worth its own look (FEX/wine startup hang before the first tick).
- stay_on_while_plugged_in restored to 0 after the soaks.

### s9_co_vr5: freed-node fix verified under state churn
- app + UE VR norender 150 s: 9 state frames applied (frame 1/2: 1335/1336 nodes; frame 3: 1486 nodes + 739 despawns;
  frame 9: 824 nodes, 2225 despawned) -> **0 SCRIPT ERROR** (the soak2 crash point was the despawn/freed-node path).
- App 70-72 fps, App 11.2 ms; UE side died again at 00:18:17 (app.amphora + wine "has died: fg +1 TOP", ~1.5 min in) -
  the same system die-off as soak1/soak2 in the coexist setup. The 10-min soak is blocked on that (needs full-tag
  logcat next run to see what kills the batch: lmkd/psimon/systemui crash cascade), not on the app any more.

### ROOT CAUSE of the coexist die-off: lowmemorykiller (s9_co_vr6 + full logcat capture)
- co_vr6 = same coexist run (150 s) with an extra all-tags logcat capture (`*:W` + ActivityManager/WindowManager/I,
  lmkd:V psimon:V AndroidRuntime:V DEBUG:V) in `.oak/tmp/temp9/full_logcat_co6.txt` (1.7 MB), excerpt in
  captures/quest/s9_co_vr6/full_logcat_excerpt.txt. 2 state frames applied (00:23:24, 0 script errors), then the
  amphora/wine processes died 00:23:30.
- Full logcat at 00:23:28.7-00:23:30.1: E/lowmemorykiller(477) lines `process_mrelease <pid> failed: No such process`
  for exactly the pids ActivityManager logs as "has died" right after (10230 location.proxy, keepalive 12614, ocms,
  metacam, systemui, ovrmonitor, horizon ..., app.amphora 17264, wine 17321). No ActivityManager "Killing ..." line
  (not am_kill) and no sleep (vrpowermanager stayed mounted). => **LMK reclaim is the killer**.
- Memory: VrApi log `Free=` during the coexist run: 392-399 MB (at 00:23:2x) -> 2500 MB right after the UE side died;
  device MemTotal 7.94 GB, idle now MemFree 749 MB / MemAvailable 4.9 GB / SwapFree 3.79 GB. The Godot app + UE/wine
  together leave ~0.4 GB free -> LMK fires a batch kill (it took systemui/ocms/metacam/keepalive/... too).
- So the 10-min soak is blocked on MEMORY (Phase A item 7: native heap / PSS), not on protocol: app alone runs 10.5 min
  at 72 fps; the full app+UE state stream only survives while MemFree > ~0.4-0.5 GB. Plan gate needs MemAvailable >= 600 MB
  without ZRAM thrash. Next levers: app mem_static 735 MB / native heap 1.4 GB bisect, UE+wine RSS, and/or streaming state
  at lower node counts (frame 1 keyframe = 4156 comps, 1336 nodes built in the app).

### G2 pre-measurement (Phase C gate): UE VR norender alone, snapshot work off (TMW_SNAP_MS=0)
- Runs s9_g2 (00:26-00:29) and s9_g2b (00:31-00:35): `TMW_SNAP_MS=0 VR=1 TMWXR_RES=320x336 LINGER_S=160..190 bash scripts/quest_hybrid.sh <tag> tick:0 210..240 TMW_TCP_PORT=47100 TMW_VR_NORENDER=1` (cfg: TMW_SNAP_MS must be passed as env, the cfg loader only sets vars not already set). Per-thread CPU via `scripts/threads.sh 20`; tick rate from tmwxr.log FRAMELOOP: each line = 72 fl_ticks = 72 UE ticks (1 xrSyncActions + 1 xrPollEvent + 7 xrLocateSpace per tick; the g_n_sync counter is incremented twice in tmwxr.c:923-924 so ignore the sync column; FRAMELOOP "%.1f/s" = ticks/s directly; the old B2 note "sync x2/tick" was that artifact).
- s9_g2b: ticks start 00:32:58, steady 70-72 ticks/s 00:33:00-00:34:48 (t.MaxFPS=72 limiter holds it; tick period ~14.0 ms).
  cpuLevel 4 window 00:34:24-00:34:48 (71 ticks/s): GameThread 86.8% of one core, total 1.88 cores / 66 threads;
  AudioMixerRende 21.2%, RenderThread_0 14.6%, Foreground_Work 13.5+12.5%, Background_Work 8.0+7.3+7.1%, dxvk-cs 4.2%,
  dxvk-submit 3.2%, dxvk-queue 2.4%.  -> **GameThread = 0.868*1000/71 = 12.2 ms/tick**.
  cpuLevel 6: setprop debug.oculus.cpuLevel 6 at 00:34:48 -> tick rate fell to 47/s within 4 s and stayed there (46-47/s;
  same drop in s9_g2: 70 -> 47 right at the setprop; big-core freqs read 2.36 GHz before, 2.2 GHz after). Window
  00:34:53-00:35:17: GameThread 54.2%, total 1.24 cores -> **11.5 ms/tick** (cpuLevel > 4 is probably out of range on
  Quest 3 / mapped low; GT ms/tick unchanged).
- s9_g2 (first run, lvl4 window overlapped startup): lvl4 GT 79.5% at ~70 ticks/s = 11.4 ms/tick; lvl6 55.2% at 47 = 11.7.
- Verdict vs G2 (advisor 9: FAILED if UE GT alone > 12.5 ms; good <= 10 ms alone / <= 12 ms combined): GT alone is
  **11.4-12.2 ms/tick** -> passes the 12.5 ms fail line by a hair, above the 10 ms good line; at 72 Hz (13.9 ms) the GT
  already uses ~87% of the tick, so the <= 2.0 ms exporter budget cannot come out of the GameThread tick - Phase C must
  take the snapshot work off the GameThread (or the tick budget fails).  Caveats: GT includes the pretick hook work
  (UpdateLevelStreaming + viewloc) and the game's own t.MaxFPS=72 limiter; no Godot app running (not cgroup-throttled).

### Memory breakdown of the hybrid app alone (s9_mem1, dumpsys meminfo -s, sp25, --hybrid --spot=0 --hide-companions --no-msaa)
- 00:38:06, ~30 s after app up: **TOTAL PSS 3,357,765 kB (3.36 GB)**, RSS 3.43 GB, swap PSS 5.4 MB:
  Native Heap 1,356,260 kB (1.36 GB), Graphics 1,857,792 kB (1.86 GB), Code 97 MB, Java Heap 15 MB, Other 5.7 MB,
  System 24.8 MB.  Perf line: vram_mb 1581.6, mem_static_mb 735.1, dc 1360, tris 747,864.
- Device at the same moment: MemFree 298 MB, MemAvailable 1514 MB, SwapFree 3703 MB (SwapTotal 4.7 GB -> ~1 GB swapped).
  So the app alone eats most of the 7.9 GB; adding UE/wine (~1.5 GB+) drives MemFree to ~390 MB (VrApi Free= in the
  coexist runs) -> LMK batch kill.  Reducing the soak blocker means shrinking Native Heap (1.36 GB) and/or Graphics
  (1.86 GB) of the app, or streaming less state/nodes in the app (Phase A item 7: native heap bisect).
- Coexist memory sampling retry (s9_mem2) did not connect: the UE side stalled at startup again ("hook installed at
  tick 0 ..." only). UE-start stalls seen today: s9_vr15, vr32, vr37, co_vr4, mem2 (5 of ~40 VR runs) - flaky, not
  correlated with anything obvious yet.

### B5 / B6 state after today (design notes only, nothing implemented)
B5 frame-loop: UE VR norender ticks ~70-72/s held by the game's Engine.ini t.MaxFPS=72 (not by XR); no xrWaitFrame per
tick (bShouldWait only re-armed by OnBeginRendering_GameThread, never called without rendering). App runs its own 72 Hz
OpenXR loop and applies whatever snapshot arrives (state rate = exporter cadence). Options: (a) exporter calls
IXRTrackingSystem::OnBeginRendering_GameThread per tick (needs the XRSystem object: GEngine field offset unknown, could
be located by scanning the UEngine object for the tmwxr xrCreateSession handle we control) -> UE calls xrWaitFrame each
tick -> tmwxr xrWaitFrame blocks on an app frame token; (b) exporter pretick waits on an app frame token directly
(TmwFeedbackPacket has no per-frame counter today: the app sends feedback per applied state frame, fields ack_frame_id /
flags only); (c) keep t.MaxFPS=72 and just measure. XR_FB_space_warp: no reference in the project/scripts, the Godot
OpenXR path does not request ASW; runtime-side confirmation pending (the VrApi log line has no ASW field).
B6 lifecycle: TMW_FLAG_PAUSED (bit 1) exists in tmw_contract.h and the app's state model but nothing sets it (the
exporter sets only KEYFRAME / WORLD_RESET) and the app never reads it -> sleep->PAUSED unimplemented on both sides.
Observed device lifecycle today: headset asleep (off-head) -> system idle wave / prox does not matter -> background
Amphora+wine killed in 45 s-2.5 min while the foreground Godot app survives at 72 fps; with stay_on_while_plugged_in=7 +
WAKEUP the device stays mounted but the LMK batch kill (VrApi Free= ~390 MB) kills Amphora in the coexist stream.
Items: BIND_IMPORTANT service binding for Amphora (cgroup/App Freezer), pause-on-sleep -> TMW_FLAG_PAUSED, UE session
crash recovery, keep-awake for unattended device tests (stay_on_while_plugged_in=7 + KEYCODE_WAKEUP works; restore after).

### GPU breakdown at sp100+fov2 (user: sp100 non-negotiable, "optimize like hell", lossless first; details in agents/reference/GPU_BREAKDOWN.md)
- Enabled the app's breakdown hooks live (godot_hybrid ea32ba0, APK 01:15): flags via tmw_extra_args, _debug_hide_pass()
  once ~2 s after scene up. Runs s9_ggpu2_* (captures/quest).
- Numbers: baseline 21.4 ms (stable across runs, no thermal drift); all meshes hidden 4.68; shadows+decals off 21.37 (0);
  transparent-heuristic hide (1693 inst: HISM 1080, decals 204, BP 156, Niagara 113, Batch 70, StaticMesh 59) 16.18
  (-5.2 ms, dc 785, tris 569k); hide m_double_normal_core 1781 inst -> 22.53 SLOWER (non-additive, occlusion/overdraw);
  id-render (unshaded, no post) 10.56; id-render+no geometry 2.73; id-render sp25 6.50.
- Decomposition: floor 2.73 + post ~1.95 (VRS tonemap 1.0) + geometry fixed ~3.5 (748k tris, 1360 dc) + geometry
  raster ~4.3 + material fragment shading ~8.9 = 21.4 ms. Target <= 12.5 -> ~9 ms to cut.
- User decisions (this message): sp100 non-negotiable (1680x1760/eye, 72 Hz, no reprojection); cut the app native heap
  first for the soak blocker; stick-zero = known issue for now; use the swarm for bulk work after design/structure.

### Advisor 10 (neon, in-app chat 6ff762dd86cb6196, Neon High) on the GPU optimization + foveation A/B
- prompt10.txt (breakdown + questions) sent after the user closed their Brave so the logged-in profile could be launched on
  the hidden desktop with --remote-debugging-port=9333 (the temp brave_profile is signed out = flash-lite only). First
  attempt: "I encountered an error"; second: "having a hard time fulfilling"; third (same chat): full answer -> saved
  agents/sessions/09_.../advisor_resp10.txt, summary in agents/reference/GPU_BREAKDOWN.md.
- Ran its first probe: foveation 0 vs 2 at sp100: fov0 25.01 ms (36 fps) vs fov2 21.42 (42) -> fov2 saves 3.6 ms (>= 2 ms
  threshold -> FDM is on the main pass; not the missing-3-4ms case the advisor warned about).
- Next probes from advisor 10: render-pass table/timestamps, 4-way split of the transparent set, in-place shader-family
  cost table (needs --override-shader-family / hide-by-node hooks), depth prepass A/B + VRAM format dump, ue_lod.gd audit.

### Swarm job dispatched: swe-tmw-gpu-audit (issue soupskin-b2/swe-main#24, 2026-12-18 ~04:50)
- Scratch repo created from swe-template: github.com/soupskin-b2/swe-tmw-gpu-audit (private), local copy in
  .oak/tmp/temp9/swe-tmw-gpu-audit. Inputs: inputs/shaders (687 files: gdshader + gdshaderinc + compute glsl),
  inputs/audit (listing_tmw_dbg_shaders.txt, geo_census_tmw_geo.txt, trhide_tmw_trhide.txt, nodefam_staticmeshactor.txt,
  ctex_headers.csv 5628 rows, GPU_BREAKDOWN.md, gdshader_audit_first_cut.csv). JOB.md defines T01 (gdshader static audit
  CSV + top-30), T02 (candidate list with file:line: duplicate fetches, constant branches, dead code, unused uniform
  slots), T03 (texture/VRAM audit from ctex_headers.csv), T04 (geo census/LOD/draw-call audit). tools/check_task.py
  validators; swe git sync action green on commit 85457ecb.
- Issue: https://github.com/soupskin-b2/swe-main/issues/24 (Swarm: yes, Repository: swe-tmw-gpu-audit, Branch: main,
  Effort: high). When it closes: `git pull` in the scratch repo (branch main) for the results.

### Native-heap work: TMW_MEM one-shot print (godot_hybrid 43b693c, APK 03:40, run s9_mem3 sp25 app alone)
- TMW_MEM: static=744.7 MB peak=749.9 vram=1581.6 tex=1187.5 buf=244.7 video=1581.6; OS.get_memory_info() returns -1 on
  Android (physical/free/available). perf line mem_static_mb=744.7.
- So of the 1.36 GB Native Heap: 745 MB Godot static heap (OS.get_static_memory_usage), ~600 MB non-Godot libc (driver,
  wine-free app: Vulkan/Adreno allocations); Graphics 1.86 GB (dumpsys) vs RD-tracked video 1.58 GB (tex 1187 + buf 245).
- Next bisect: where the 745 MB static sits (engine resources: meshes/textures/shaders/materials/nodes). Ideas: print
  resource counts + static memory at stages (before/after spot load); check whether ArrayMesh CPU copies are kept; check
  textures (CompressedTexture2D image data); shader/material uniform arrays (ue_cb3[54] x 633 materials?).

### Native-heap bisect: TMW_MEMSTEP stage prints (godot_hybrid c5dd2e4, APK 03:5x, run s9_mem4 sp25)
- ready_start static=119.9 MB (nodes 37, objects 1734, resources 51)
- pre_level_load static=122.1 MB
- sublevel_built_Persistent_Background_Objects static=451.2 MB (+329 MB! 66 nodes, 149 resources)
- sublevel_built_TMW_TheSpark_Persistent static=463.4 MB (+12)
- sublevel_built_03_Potboy_Valley static=645.0 MB (+181; nodes 3814, resources 1379)
- sublevel_built_02_Monster_Encounter static=727.9 MB (+83; nodes 6280, resources 2000)
- steady TMW_MEM static=744.7 peak=749.9 vram 1581.6 (tex 1187.5, buf 244.7)
=> level assets are ~620 MB of the 745 MB Godot static heap; the biggest single jump is Persistent_Background_Objects (+329 MB,
91 extra resources, 15 extra nodes) - distant scenery meshes. ArrayMesh keeps no CPU arrays (Godot 4 Surface struct is
metadata only) and CompressedTexture2D keeps no Image -> the static heap must be something else in the loader (glb
PackedScenes cached? mesh_cache ArrayMeshes with per-surface data? textures as ImageTexture/Image?). Next: look at how
level_loader builds sublevels (load .glb via ResourceLoader -> PackedScene -> mesh extraction), what stays referenced.

### Heap bisect step 2: per-step TMW_MEMSTEP inside _ensure_sublevel_built (godot_hybrid 4baa8cd, APK 04:0x, run s9_mem5)
- Persistent_Background_Objects: 122.1 -> 192.1 (step1 landscapes +70 MB) -> 451.7 after step2 StaticMeshes (+260 MB,
  nodes 53->64, resources 106->139) -> steps 3-6 ~0 -> 451.2 steady. JSON has only 4 bg mesh entries (S_CoffeBroom_01,
  InvertedSphere-r100 (skipped unless is_exact), S_ClothMountain_01 x2) and their local .scn files are 0.15-0.77 MB -> the
  +260 MB must come from something those loads pull in (textures/materials of those glb? a different device-side asset?
  the InvertedSphere sky? or the hybrid bundle differs from chapter01_full.json). Open.
- TMW_TheSpark_Persistent: 451.2 -> 460.3 step2 (+9), step6 +3 -> 463.4.
- 03_Potboy_Valley: 463.4 -> 517.3 step1 (+54 landscapes) -> 591.4 step2 (+74, 1201 nodes) -> 609.6 step3 HISM (+18, 3033
  nodes) -> 623.5 step4? -> 645.0 steady (+21 after step6).
- 02_Monster_Encounter: 645.0 -> 680.5 step2 (+35) -> 690.1 step3 (+10) -> 707.5 step6 (+17) -> 727.9 steady.
- So: landscapes ~124 MB total, StaticMeshes steps ~370 MB (bg +260 of it), HISM ~28, candles/fog/etc small.

### SWARM RESULTS BACK (issue soupskin-b2/swe-main#24 closed, commit 113d31d in swe-tmw-gpu-audit; copied to agents/reference/swarm_gpu_audit/)
- T01: out/T01/audit.csv 678 rows (633 gdshader + 15 inc + 30 compute), top-30 table in reports/T01.md. Instances: gen families
  18 expanded texture calls (0d681e766388 1436 inst x18, 0f84e9c0e07a 525x18, 33f9f9cf482a 240x17, 389ad4f33e8f 214x18,
  5cfb61471ccc 204x18, f422ac4def71 178x17, 5601d18d0a61 143x17, c29fdccb5adc 109x18, e89b2ae25ea3 106x18 ...);
  m_double_normal_core 1781 inst x6 calls (not 0!); ue_mobile_decal_box 205x7; M_BP_EasyFog_OneSided 70x9; M_Groundfog 37x6;
  totals: texture_call_count 7611, dynamic branches?, render_mode tokens blend_mix 601 / depth_draw_opaque 580 /
  ambient_light_disabled 577 / cull_back 564 / cull_disabled 65 / depth_draw_never 48 / unshaded 47; 474 never-referenced uniforms.
- T02: out/T02/candidates.md (127 KB): 336 duplicate texture-fetch signatures in 325 files; 1775 constant-if lines; 9271
  constant-ternary lines; 24 uniform mix selectors; 3153 preprocessor conditional lines in 393 files; 22936 ue_cb3 vec4 slots
  declared across 598 generated shaders, 17212 referenced, **5724 never referenced** (25%). No literal #if 0 / if(false).
- T03: out/T03/vram.md: all formats 7901 MB; ETC2 subset 2057 files 1763.9 MB (RGB8 1307/896.33, RGBA8 100/114.20, RG11
  650/753.37); 280 mipmaps==0 rows (only 3 ETC2, 4.19 MB); 187 rows >=4096 (2985 MB, 0 ETC2); 17 ETC2 duplicate-candidate
  groups (2043 files, max 1744 MB if all true duplicates - need content hash); 5 lossy-suggestion upper bounds.
- T04: out/T04/lod_dc.md (15.7 KB): census totals, ShellHill/EdgyRockD top, HISM LOD levels (LOD1 200 tris for ShellHill vs
  LOD0 2803788/702 -> ~3994 tris/inst?; EdgyRockD LOD1 664), trhide split, StaticMeshActor group (1247 inst/168 keys),
  mergeable draw-call signals.
- Note: interrupted APK export from the Oak close left project/builds/TMWHybrid_FastDev.apk at 283 KB (corrupt) -> rebuild.

### HEAP: +240 MB source FOUND = _ue_gen_registry() parsing ue_gen_materials.json (godot_hybrid 51e538f, run s9_mem9)
- TMW_MEMSTEP around it: pre_read 192.1 -> post_read 291.8 (jtxt length=26,154,208 chars!) -> post_parse 531.6 ->
  bg_pre_loop 431.9 (jtxt freed). So the DEVICE pck's res://assets/materials/ue_gen_materials.json is 26 MB (the repo
  copy is 54 KB!), and the parsed Dictionary stays in _ue_gen for the process life: ~240 MB static heap (plus 100 MB temp
  text). allow_exact_batch=true even in QUEST3_LIVE (is_exact true in this profile path?) -> _ue_gen_registry() called at
  start of bg sublevel build and parsed.
- Cut candidate: do not keep the parsed JSON: lean-load only the fields the runtime needs (or binary cache), drop 'asm'/temp
  strings; expected -240 MB static (745 -> ~505). Check what fields the 26 MB device json holds (extract file from
  /sdcard/Android/data/com.local.tmwhybrid/files/tmw_assets.pck or compare with repo copy).
- Also: interrupted APK export (Oak close) left a 283 KB corrupt apk; rebuilt 04:29 190 MB OK.

### ue_gen_materials.json on device: same counts as repo copy (maps 575, mis 1903, rvt 2) but 26 MB vs 54 KB (run s9_mem10, godot_hybrid 1a29db6)
- Device entries: biggest mis ~14.8 KB each: fields map/shader/values(11 KB!)/textures(311)/vt/blend/tex_params/cb3(3 KB)/missing;
  maps ~13 KB: status/used_prim/cb3_size/asm(52)/pre(13 KB preshader blob). 1903 mis x ~14 KB = 26 MB text -> parsed
  Dictionary ~240 MB static (floats/dicts expand ~9x). values (param dict per MI, 11 KB) dominates the text; cb3 (precomputed
  const buffer, ~200 floats) is 3 KB text.
- Cut options: (a) after parse, convert to compact binary (PackedFloat32Array cb3, drop values where no MID ever overrides)
  and free the dicts; (b) binary cache file written once; (c) lazy per-MI parse from raw text slices. Expect 745 -> ~505 MB
  static if the parsed dict is not kept; the 100 MB temp text also goes away.
- Note: the repo copy godot_hybrid/project/assets/materials/ue_gen_materials.json (54 KB) is NOT what the device pck has
  (26 MB) - the device pck was built from a fuller data set; keep that in mind for any tool that reads the repo copy.
- PCK dirs on device are encrypted (flags 0x2 PACK_DIR_ENCRYPTED) - cannot extract files from the pck by parsing.

### HEAP CUT #1 implemented: compact _ue_gen registry (godot_hybrid 8f39d75 + 8815139, APK 04:48)
- After JSON.parse_string: preshader blob -> PackedByteArray, cb3 -> PackedFloat32Array, 1-element value arrays -> float
  (evaluator accepts scalars), and drop value keys not referenced by the preshader params list (values 338 -> ~47 keys per
  MI; dropped 467,064 entries; single 474,467). 
- Result app alone sp25 (run s9_mem12): static 744.7 -> 571.7 MB (-173 MB, peak 577.0), vram unchanged 1581.6, perf line
  identical (dc 1360, tris 747,864, fps 72, proc_ms 9.87 vs 10.35), 0 script errors. _ue_gen_reg_post_compact static 363.0
  (with the 100 MB text alive) -> 258.9 after return (was 192.1 pre-read -> 351.1 before).

### GPU stretch 07:40-08:40: generated-material math, attribution, tonemap 1-tap (sp100+fov2, app alone)
- --debug-strip-mat-tex: 20.31 App / Render Opaque+Transp 19.26 (-0.70); --debug-strip-mat: 16.82 / 15.34 (-4.2)
  => gen material section = 4.2 ms, textures 0.70, MATH ~3.5 ms (biggest identified lump).
- --mat-fp16 experiment (user-approved): declaration-only mediump 21.14; + mediump ue_* helpers (#define TMW_MAT_FP16
  in ue_gen_common.gdshaderinc, _cb_light_defs) 21.02 -> no ms change in either; quest-snap diffs meanabs 1.077 /
  1.107 (control 0.296) => visible precision change, zero speed => rejected (opt-in EXPERIMENT flags kept only).
- --no-rvt-height-skip 21.17 (~0): the RVT height gate block is free. --debug-strip-vs 20.91 (~-0.1): vertex free.
- Attribution via --override-shader: other gen families (17 ids, 1202 surf) 20.32 (-0.70); ue_niagara_sprite 113 surf
  20.89 (-0.10); specials (decal_box/fog/land_) did not match at tick 6 (override pass runs once ~2 s after scene up).
  Sum with earlier lwlw -3.11, mdnc -0.56, Std -0.04 = ~4.5 of the 6.78 ovr_all; left ~2.3 in fog/landscape/flame
  shaders not reached by the tick-6 override (hiding them earlier gave -1.04).
- Advisor 11 arrived (advisor_resp11.txt in this folder): tonemap cuts + priority list. Item 1 (RD timestamp split of
  the 19.98 opaque+transp pass) is blocked in Godot: RenderingDevice.capture_timestamp is draw-graph only and refuses
  inside a draw list with draws; opaque/sky/transparent are one merged subpass draw list (TMW ADI). Needs another trick.
- Implemented TMW_HFOG_1TAP (--tm-hfog-1tap, then Android default, opt-out --no-tm-hfog-1tap): edge branch of the
  hfog upsample picks the single nearest-depth quarter-res hfog texel vs full-res depth d_hi (1 texelFetch, no
  weights) instead of the 4-tap bilateral. A/B: base s9_base_after 21.03 / tonemap 2.59-2.63 -> s9_tm_1tap 20.84 /
  2.40-2.44 (-0.19 App). quest-snap vs base: mean 0.607, px>15 8,526, px>30 1,036, black 0 (control 0.544 / 7,892 /
  754, same worst tile 280,400). Default verify run s9_tm_1tap_def: 20.87, tonemap 2.37-2.43, 0 parse errors.
  Also added e = min(e, 16.0) clamp in the TMW_HFOG_MP path (safety, advisor item 4).
- Docs: D-017 written (DECISIONS.md), GPU_BREAKDOWN.md section "Session 09 (12-18 ~07:40-08:40)".

### GPU stretch 3 (09:30-11:30): transparent pass attribution, decal + EasyFog wins -> 19.67 ms
- hide-node attribution of the transparent set (see GPU_BREAKDOWN.md): DecalActor -1.85, BP_EasyFog -1.0,
  Batch_StaticMeshActor -0.4, Niagara -0.35, Groundfog -0.2, VolSphere -0.2, FlameHalo -0.1.
- Decal shader diag (--decal-diag=): nolights -0.64, nosh -0.50, nofog -0.13, noskyspec -0.06, bare -1.32, hide -1.75.
- Shipped decal fast-amb (-0.47, lossy Android default --no-decal-fast-amb) + decal dynloop (-0.42, lossless default
  --no-decal-dynloop); --decal-max-lights=2/1 no gain. 20.87 -> 19.98.
- EasyFog diag (--easyfog-diag=): noind -0.41 (per-pixel SH diffuse), rest 0; hide -1.0. Shipped EasyFog per-vertex
  SH ambient (ambvs, -0.27, lossy Android default --no-easyfog-ambvs); moved v_model_det_sign varying to TwoSided
  (OneSided was at 28 varying limit -> first ambvs attempt failed parse with 29). 19.98 -> 19.67 (def3 snap diff vs
  prev default meanabs 0.237, >15 8,454; control 0.296/14,687).
- TMW_HALFRES_FOG_Q6 is deleted at startup by tmw_asset_mount.gd (legacy) -> cannot A/B; quarter-res stays.
- Wrote agents/reference/LOSSY_CHANGES.md (consolidated pending-review list of all conservative-lossy defaults).
- Advisor check-in blocked: user's Brave is running without CDP 9333 (checked twice).
- Not yet committed at time of writing: godot_hybrid export12 build (ambvs default) installed on device.

### GPU stretch 4 (11:30-14:15): light flags, occlusion back ON (16.5 ms), lossy audit
- Gen-shader light/fog flags (base 19.67): strip-ue-light 21.81 (SLOWER +2.1), strip-indirect 22.70 (SLOWER +3.0),
  strip-fog 19.88, light-simple 19.65, light-nospec 19.63, light-prefetch 19.63 -> removing gen-shader code is
  non-monotonic on Adreno 740; light math is not the lever.
- TMW_LRZ_SORT 19.55 (noise), --godot-lod-px=4 20.52 (no gain), --no-godot-lod 32.95 (tris 3.78M vs 748k).
- OCCLUSION: --occ-exact (1024 rays) App 16.34 / 55-56 fps / dc 452 / tris 363k / rcpu 6.51 (vs 19.67 / 45-46 / 1360 /
  748k / 3.49) => -3.3 ms GPU. Rays 512: 16.51 / rcpu 4.21; 256: 16.57 / 5.48; 128: 16.51 / 4.18. Simplified-only
  occluder (--no-occ-exact --occ-max-tris=5M, 1024 rays): fps 48, dc 1149, tris 618k.
  SHIPPED: `UEGlobals.occ_culling_off()` -> ON for --hybrid on Android (opt-out --no-occlusion-culling); occ rays
  default 1024 -> 512. Default build s9_occ_def: App 16.58 / 54 fps / dc 472 / tris 367,689 / rcpu 5.03; def2 16.52/55.
  Parity snap occ-on vs pre-occ: meanabs 0.770/>15 36,890/>30 2,679 vs same-build control 0.387/18,297/1,346 (same
  fog-silhouette cells). Memory: app PSS at sp100 4.26 GB (native 1.25, graphics 2.12); TMW_MEM static 737.4 (was
  571.7: occluder ArrayOccluder3Ds +166 MB) vram 1704.2.
- Coexist at sp100: 2 attempts crashed the VR system ~10 s after the UE exporter connected (ocms/horizon/systemui/
  keepalive/app.amphora + the app all died within 1 s; VrApi Free 683-708 MB before) = OOM-class failure: coexists
  need RAM headroom (see memory workstream).
- Audit of default-on lossy flags (occ base 16.55): --no-light-fp16 16.95 (+0.40, still useful); --no-fp16-varyings
  16.69 (+0.13 weak); --no-gdf-vertex 16.55 (0); --no-post-fp16 16.58 (0); --no-fast-sphere-spec 16.60 (0);
  --no-fast-easyfog 16.52 (0) -> L-05/06/09/15 are drop candidates (re-test in Monster Encounter).
- Tools: QuestQueue (~/questqueue, daemon owns adb; wren shares the device): scripts .oak/tmp/temp9/{qrun,qpull,qco}.sh,
  runseq.sh; snapshot pull must use bare names (MSYS path-converts /sdcard args given to bash.exe).
  h1_coexist.sh: KEYCODE_HOME before start; on 90 s no-output dismisses a blocking OS permission dialog (BACK +
  force-stop com.android.permissioncontroller) and retries am start; timeout 60 on am start -W.
- Pending batch s9_o_*: --tm-hfog-nodepth, hide-node DecalActor / BP_EasyFog / Niagara with occlusion ON.

### GPU stretch 5 (14:15-15:20): occlusion-ON attribution, GPU profile, simplified occluders, coexist retry
- Attribution with occlusion ON (default 16.55): hide StaticMeshActor 14.56 (-1.99), DecalActor 15.72 (-0.83),
  HISM_BaseClass 15.98 (-0.57), BP_EasyFog 16.07 (-0.48), Batch_StaticMeshActor 16.07 (-0.48), Niagara 16.30 (-0.25),
  FakeVolumetricSphere 16.46 (-0.09), Groundfog 16.48 (-0.07), FlameHalo 16.49 (-0.06). --tm-hfog-nodepth 16.48 (0).
  --occ-max-tris=1000000 17.11 (dc 604, static -38 MB: bad trade).
- Clean --gpu-profile (s9_prof): Render Opaque+Transparent 15.15-15.20, TMW_post_begin 0.66-0.75, after_views 0.05,
  after_half 0.05, after_vb 2.37-2.42; total 18.5-19.7 profile-ms; App 16.50. --debug-no-bloom: App 16.0 (-0.5, vram
  -37 MB) -> bloom chain 0.65-0.75 ms, not adopted.
- Occluder RAM: PSS with exact occluders 4.26 GB vs 3.61 GB pre-occlusion; smaps: 540 MB [anon] = Embree BVH of
  modules/raycast/raycast_occlusion_cull.cpp over 8.6M occluder tris.
- NEW `--occ-simp-tris=N` (level_occluders.gd _make_exact_occ): occluders from the mesh's own LOD index buffers
  (finest <= N tris) + compact referenced vertices. Android default 400 (non-Android 0), opt-out --occ-simp-tris=0.
  simp400: App 16.52, dc 472, tris 367,620, [anon] 62 MB, PSS 3.81 GB; simp150: 16.52, dc 484, PSS 3.79; simp1000:
  16.52, dc 474, PSS 3.90. Shipped default run s9_simp_def: App 16.50, dc 468, static 685.2 (-53 vs 738), PSS 3.78 GB.
  Parity simp vs exact snapshot: meanabs 0.829, >15 61,092, >30 4,825 (control 0.387/18,297/1,346; same noise cells).
- Coexist retry s9_co_simp300: UE reached "hook installed at tick 0" in 323 s but 0 ticks; app 48 fps during UE
  load (proc 37.9), Free 695 MB, Swap PSS 1.46 GB -> RAM/CPU headroom needed at sp100.
- Coexist retry s9_co_simp600 (600 s window): UE got to patched mode / vr norender but died at 15:23:34 (amphora+wine
  'has died: fg +1 TOP', then another round of system-service deaths = VR system restart); 0 state frames; app 46-47
  fps during UE load (proc max 143 ms), 51 after. Coexist at sp100 blocked on RAM (Free ~0.7 GB, Swap PSS 1.5 GB).
