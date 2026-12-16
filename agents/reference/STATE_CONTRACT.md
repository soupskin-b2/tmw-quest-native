# STATE_CONTRACT v0.1 (Branch B hybrid)

Status: v0.1 draft (session 06, written by DeepSeek, reviewed by Neon "High"). The C header `tmw_contract.h` to be
written with the exporter is the byte-level source of truth and must match this page.

Branch B: TheMidnightWalk (Unreal 5.3 shipping exe, running under Wine/FEX on Quest 3) keeps all gameplay logic,
physics, AI, audio, UMG logic and streaming; it runs in memory-patched `nullrhi_render` mode (null RHI with
`FApp::CanEverRender()` = true). A native Godot renderer draws the world from a snapshot stream. The native
renderer is the only thing that actually draws, so it also tells UE what it drew (feedback).

## 1. Data flow

```
UE GameThread (exporter, in-process)                     Godot (native renderer, foreground)
  apply feedback (input, LastRenderTime, ack)  <---------- feedback packet (ack_frame_id, views, input, vis ids)
  UGameEngine::Tick (gameplay advances)
  write snapshot frame N+1  ------------------------------> shared-memory slot (same bytes as a .tmwsnap file)
```

- One-way state stream UE → Godot, one small feedback packet per frame Godot → UE.
- A snapshot is a self-contained blob (header + section table + sections). The bytes in a shared-memory slot are
  identical to a `.tmwsnap` file on disk: a tape of `.tmwsnap` files is an exact record/replay of what Godot saw.
- All state in a snapshot is raw UE state (UE world coordinates: cm, left-handed, Z-up; LWC doubles for world
  roots). Basis/unit conversion for Godot happens inside the GDExtension. The exporter does no rendering math.
- Godot owns no game state. The only simulation Godot runs is visual effects replicas that UE cannot export
  cheaply (GPU Niagara), and those are labelled as replicas.

## 2. Conventions

- Little-endian; every struct 8-byte aligned; sections start on 8-byte offsets; every variable-length record is
  padded to 8 bytes. Offsets are byte offsets from the start of the header. Never send pointers or sizes of
  in-memory structs (FString, TArray, FName are converted by the exporter).
- `entity_id` is a `uint32_t`: 0 = invalid; otherwise `(generation << 20) | slot`. The exporter interns every UE
  component object address (UPrimitiveComponent, lights, decals, Niagara components, scene captures, widgets) to an
  entity id. Address reuse gets a new generation. An entity id never changes while the object lives.
- `asset_id` is a `uint32_t` interned on first sighting by (asset kind, UE object path). Strings (asset paths,
  parameter names, widget class names) are emitted once as UTF-8 in `SEC_ASSET_DECL` with kind `ASSET_NAME`
  (names are also assets) and are referenced afterwards only by id. A keyframe re-declares all ids.
- The contract deliberately carries what the live UE objects hold (current UPROPERTY values); it does not try to
  re-derive authored data that the Godot port already has in its level files. Components that the Godot port
  knows statically are bound on first sighting by `object_path_id` (a stable `ASSET_NAME` string such as
  `LevelName.ActorName.ComponentName`, normalised like `ue_runtime_scene.py` keys); `entity_id` is only the
  runtime key used in later frames. If an `object_path_id` was spawned dynamically (no match in the Godot
  scene), the GDExtension creates a node for it from `primary_asset_id`.

## 3. Frame format

```c
#define TMW_MAGIC   0x53574D54u  /* "TMWS" */
#define TMW_VERSION 1u

enum { TMW_FLAG_KEYFRAME = 1u, TMW_FLAG_PAUSED = 2u, TMW_FLAG_WORLD_RESET = 4u };

struct TmwFrameHeader {          /* 64 bytes */
    uint32_t magic, version, flags, section_count;
    uint64_t frame_id;           /* monotonic exporter frame counter */
    uint64_t ue_frame_counter;   /* GFrameCounter */
    double   world_time_s;       /* UWorld::TimeSeconds (paused/dilated clock) */
    double   real_time_s;        /* UWorld::RealTimeSeconds */
    float    delta_time_s;       /* game delta for this frame */
    uint32_t total_bytes;        /* whole blob */
    uint32_t crc32;              /* 0 = not computed; else CRC32 over [after header .. end) */
    uint32_t _pad;
};                                /* followed by TmwSectionEntry[section_count] */

struct TmwSectionEntry {
    uint32_t type, count, offset, byte_size;   /* offset from blob start, 8-byte aligned */
};
```

`TMW_FLAG_KEYFRAME`: the frame contains `SEC_ASSET_DECL`, all `SEC_ENTITY_SPAWN`, all MIDs/MPCs, all skeletons,
all transforms. Delta frames carry only dirty/spawned/despawned items plus `SEC_VIEWS` and `SEC_ENV_STATE`.
`TMW_FLAG_WORLD_RESET`: a different UWorld (map load); the receiver drops all state first.
`TMW_FLAG_PAUSED`: `world_time_s` did not advance. The exporter may send "keep-alive" frames with only `SEC_VIEWS`.

Section types: `SEC_VIEWS=1 SEC_ASSET_DECL=2 SEC_ENTITY_SPAWN=3 SEC_ENTITY_DESPAWN=4 SEC_TRANSFORMS=5
SEC_SKELETONS=6 SEC_MIDS=7 SEC_MPCS=8 SEC_CUSTOM_PRIM_DATA=9 SEC_LIGHTS=10 SEC_ENV_STATE=11 SEC_NIAGARA_CPU=12
SEC_NIAGARA_GPU=13 SEC_DECALS=14 SEC_SCENE_CAPTURES=15 SEC_WIDGETS=16 SEC_ISM_INSTANCES=17 SEC_MAT_SLOTS=18
SEC_LEVELS=19 SEC_HAPTICS=20`

## 4. Sections

### SEC_VIEWS (1 record)
```c
struct TmwEyeView {            /* 72 bytes */
    double pos[3];             /* world-space eye origin, cm */
    float  quat[4];            /* xyzw, world-space eye rotation */
    float  fov_lrud[4];        /* OpenXR tangent angles: left, right, up, down */
    float  near_z;             /* cm */
    float  _pad[3];
};
struct TmwViews {              /* 224 bytes */
    TmwEyeView eyes[2];        /* UE world-space eyes: authoritative only with VIEW_FLAG_LOCKED_CAMERA */
    struct { double pos[3]; float quat[4]; float world_to_meters; float _pad; } tracking_origin_world;
                               /* XR tracking space -> UE world; the game owns pawn/crouch/snap-turn/platform motion here */
    float  fade_color[4];      /* APlayerCameraManager fade colour rgb, a = fade amount (0..1) */
    uint32_t viewport_w, viewport_h;
    uint32_t flags;            /* bit0 stereo_active, bit1 vr_mode, bit2 paused, bit3 VIEW_FLAG_LOCKED_CAMERA
                                  (flat PC, Sequencer/cutscene camera that overrides XR tracking) */
    uint32_t _pad;
};
```
Camera authority (review with Neon): Godot owns the final view. On Quest the feedback packet carries the live
OpenXR eye poses and tangent FOVs in **tracking space** (stage/local-floor); tmwxr returns exactly those poses to
UE (no double prediction: ignore UE's predictedDisplayTime), so UE's camera code, `ProjectWorldToScreen` and the
controller interaction ray all work from the same head/controller tracking. UE replies with
`tracking_origin_world`, the pose of the XR tracking origin in world space. Godot composes
`world_eye[i] = tracking_origin_world(N) * tracking_eye[i](current OpenXR frame)` with the same XrViews it passes
to `xrEndFrame` as the composition-layer pose: the head pose is always this frame's, while the world (and the
tracking origin) comes from UE tick N. `VIEW_FLAG_LOCKED_CAMERA` is set when UE's camera is not driven by XR
tracking (flat PC Stage 1, Sequencer cutscenes): then `eyes[2]` (UE world-space) are authoritative and rendered
directly for 1:1 parity. `viewport_w/h` carries the size the game's XR `GetViewportSize` sees (per-eye size;
verify on Quest whether UE returns 1680x1760 or the mirror size). `APlayerCameraManager::CameraCache.POV`
(location/rotation/FOV 75/DesiredFOV 90 at potboy_valley) feeds the tracking origin and diagnostics.

### SEC_ASSET_DECL (variable)
```c
enum { ASSET_STATIC_MESH=1, ASSET_SKEL_MESH=2, ASSET_MATERIAL=3, ASSET_TEXTURE=4, ASSET_NIAGARA=5, ASSET_MPC=6,
       ASSET_RT=7, ASSET_FONT=8, ASSET_NAME=9, ASSET_CLASS=10, ASSET_SKELETON=11, ASSET_CASCADE=12 };
struct TmwAssetDecl { uint32_t asset_id; uint16_t kind; uint16_t str_len; /* UTF-8 bytes follow, padded to 8 */ };
```
`ASSET_CLASS` holds the native UE class name of a component/actor (`NiagaraComponent`, `BP_Potboy_C`, ...) because
several UE classes map to the same Godot kind (e.g. fog cards and volumetric spheres are StaticMeshComponents).
`ASSET_NAME` is used for material parameter names, bone names (if ever needed) and property names.

### SEC_ENTITY_SPAWN (variable: header + uint32_t material_ids[mat_count], padded to 8)
```c
enum { ENT_STATIC_MESH=1, ENT_SKEL_MESH=2, ENT_ISM=3, ENT_LIGHT=4, ENT_NIAGARA=5, ENT_DECAL=6,
       ENT_SCENE_CAPTURE=7, ENT_WIDGET3D=8, ENT_CASCADE=9 };
struct TmwEntitySpawn {        /* 40 bytes + materials */
    uint32_t entity_id;
    uint32_t parent_entity_id; /* attach parent entity, 0 = none/root */
    uint32_t primary_asset_id; /* static mesh, skeletal mesh, niagara/cascade system, decal material, RT ... */
    uint32_t leader_entity_id; /* USkinnedMeshComponent::LeaderPoseComponent, 0 = none */
    uint32_t object_path_id;   /* ASSET_NAME: stable cross-run key "Level.Actor.Component" (bind to Godot node) */
    uint32_t class_name_id;    /* ASSET_CLASS of the component */
    uint32_t actor_class_id;   /* ASSET_CLASS of the owning actor (fog cards, volumetric spheres, BP props ...) */
    uint16_t kind;             /* ENT_* */
    uint16_t mat_count;        /* followed by material slot ids */
    uint32_t static_flags;     /* bit0 cast_shadow, bit1 render_main_pass, bit2 render_depth_pass,
                                  bit3 visible_in_scene_capture_only, bit4 only_owner_see, bit5 owner_no_see,
                                  bit6 auto_activate, bit7 render_custom_depth, bits 8..15 stencil value,
                                  bits 16..18 VisibilityBasedAnimTickOption (skinned), bits 19..21 DetailMode */
    uint32_t skeleton_asset_id;/* ASSET_SKELETON for skinned meshes (Godot binds bones by order) */
};
```
Material slot ids are `asset_id` (plain UMaterialInterface) or `0x80000000 | mid_id` for a MID; runtime slot
swaps are sent in `SEC_MAT_SLOTS`. The exporter filters components with the same rule as `ue_runtime_scene.py`
(PrimitiveComponent / light set); visibility/hidden flags travel in `SEC_TRANSFORMS` and `static_flags`. Custom
depth / stencil bits are carried because outlines and Potboy command indicators may use the custom depth pass
(check with the Godot port before relying on them). Followers of a `LeaderPoseComponent` emit no `SEC_SKELETONS`
record; they inherit the leader's pose.

### SEC_MAT_SLOTS (delta, when `SetMaterial(slot, ...)` changes a live component)
`struct { uint32_t entity_id; uint16_t slot; uint16_t _pad; uint32_t mat_id; }` (12 bytes → pad record array to 8).

### SEC_ENTITY_DESPAWN
Packed `uint32_t entity_id[count]`.

### SEC_TRANSFORMS (hot; 64 bytes)
```c
struct TmwTransform {
    uint32_t entity_id;
    uint32_t dyn_flags;   /* bit0 visible, bit1 hidden_in_game, bit2 actor_hidden, bit3 newly_spawned,
                             bit4 moved_since_last_frame */
    double   pos[3];      /* world location (LWC), cm */
    float    quat[4];     /* world rotation xyzw */
    float    scale[3];
    float    bounds_r;    /* world-space bounding sphere radius, cm (for Godot culling / LOD) */
};
```
Every live entity has its transform in every keyframe (the receiver may rebuild after a reset); delta frames carry
dirty entities only (`moved_since_last_frame` or a flag change). `bounds_r` lets the GDExtension do its own
conservative frustum test for the first frames of new entities (bootstrap rule, section 5).

### SEC_SKELETONS (variable per skinned entity)
```c
struct TmwBoneTRS { float pos[3]; float quat[4]; float scale[3]; };   /* 40 bytes per bone */
struct TmwMorphWeight { uint32_t name_id; float weight; };
struct TmwSkeletonHeader { uint32_t entity_id; uint16_t bone_count; uint16_t morph_count; uint32_t _pad[2]; };
```
Source: the component's component-space transforms (the array the renderer uses; in this exe build
`ComponentSpaceTransformsArray[2]` at component offsets 0x608 / 0x618, index by `CurrentReadComponentTransforms`;
each element is a 96-byte `FTransform3d`: quat 4 doubles, translation 3 doubles + pad, scale 3 doubles + pad).
The exporter converts 96 B doubles → 40 B floats (pos, quat xyzw, scale) without matrix math. Records are
**component-space** bone TRS (what UE's renderer consumes); the GDExtension multiplies each bone by its inverse
rest pose (or the equivalent bind transform from its own skeleton asset import) before
`RenderingServer::skeleton_bone_set_transform`. Emitted for every skinned entity whose pose hash changed since
its last emission, plus all skinned entities in keyframes. The exporter does not decide which meshes pose: UE's
own VisibilityBasedAnimTickOption logic does that, driven by the feedback's LastRenderTime writes (section 5).

### SEC_MIDS / SEC_MPCS
```c
struct TmwScalarParam { uint32_t name_id; float value; };
struct TmwVectorParam { uint32_t name_id; uint32_t _pad; float rgba[4]; };
struct TmwTexParam    { uint32_t name_id; uint32_t texture_asset_id; };
struct TmwMatParamsHeader {
    uint32_t id;               /* mid_id (SEC_MIDS) or mpc asset_id (SEC_MPCS) */
    uint32_t parent_asset_id;  /* parent UMaterialInterface for MIDs; 0 for MPCs */
    uint16_t scalar_count, vector_count, tex_count, _pad;
    /* Scalar[], Vector[], Tex[] follow, each array padded to 8 */
};
```
MIDs are created at runtime (405 live at potboy_valley) and referenced from spawn material slots; on a keyframe
every live MID is declared. Delta frames carry MIDs whose parameter hash changed (probe: 0 of 405 changed over
11.6 s at the checkpoint, menu: 6). MPCs: asset_id is in the ASSET_DECL as kind ASSET_MPC; parameters change
rarely. Texture params reference ASSET_TEXTURE; the Godot side maps UE texture paths to its imported assets.

### SEC_CUSTOM_PRIM_DATA
`struct { uint32_t entity_id; uint32_t float_count; }` followed by `float[float_count]`, padded to 8. Emitted when
the component has a non-empty custom primitive data array (grep found no game script writing it; carried for
completeness).

### SEC_LIGHTS
```c
struct TmwLight {              /* 64 bytes */
    uint32_t entity_id;
    uint32_t flags;            /* bits0..1 type (0 point,1 directional,2 spot,3 rect); bit4 cast_shadows;
                                  bit5 inverse_squared_falloff; bit6 use_temperature; bit7 movable */
    float    color[3];
    float    intensity;        /* Intensity (candelas/lux as authored) */
    float    attenuation_radius;
    float    inner_cone_rad, outer_cone_rad;
    float    source_radius, source_length, rect_height;
    float    temperature_k;
    float    indirect_intensity;
    float    _pad[2];
};
```
Sent for every light component (keyframe: all; delta: changed). The Godot port's `patch.lights` currently carries
`intensity` per key; extra fields follow as `TmwLight` grows. `LightFunctionMaterial` asset id, shadow bias and
volumetric flags are appended in a v0.1 extension record only if the port uses them.

### SEC_ENV_STATE
Environment components are low-count, high-field-count objects (ExponentialHeightFog, SkyLight, PostProcess
volumes and components, DirectionalLight sun). Instead of one struct per class, a generic typed property record
keeps the contract stable while the Godot port decides which fields it honours:

```c
enum { TMW_VAL_F32=1, TMW_VAL_I32=2, TMW_VAL_BOOL=3, TMW_VAL_VEC3=4, TMW_VAL_VEC4=5, TMW_VAL_COLOR=6,
       TMW_VAL_STR=7 };
struct TmwEnvProp { uint32_t name_id; uint16_t value_type; uint16_t _pad;
                    float v[4]; /* or asset/string id in v[0] as uint32 bits */ };   /* 24 bytes */
struct TmwEnvRecord { uint32_t entity_id; uint32_t class_name_id; uint32_t prop_count; uint32_t _pad;
                      /* TmwEnvProp[prop_count] follows */ };
```
Records: every live ExponentialHeightFogComponent, SkyLightComponent, PostProcessComponent/Volume and the
DirectionalLight sun. Post-process volumes additionally carry their spatial metadata as properties
(`bUnbound`, `Priority`, `BlendRadius`, `BlendWeight`, volume transform + bounds) so the Godot port can blend
dynamic PPVs the way it already blends the offline truth. Emitted on keyframes and whenever a property hash changes.

### SEC_NIAGARA_CPU / SEC_NIAGARA_GPU (and ENT_CASCADE)
```c
struct TmwNiagaraHeader {
    uint32_t entity_id;
    uint32_t system_asset_id;  /* ASSET_NIAGARA or, for ENT_CASCADE, ASSET_CASCADE */
    float    age_s;
    uint32_t reset_epoch;      /* increments on Activate(true)/ResetSystem; drives replica restarts */
    uint32_t flags;            /* bit0 active, bit1 auto_activate, bit2 asset requests GPU sim, bit3 is GPU sim */
    uint16_t scalar_count, vector_count;
    /* scalar/vector component parameters follow: TmwScalarParam, TmwVectorParam (padded to 8) */
};
```
The same header carries Niagara and Cascade (`ENT_CASCADE`) components. v0.1 records component state only
(active flag, age, parameters). Particle payload strategy (Neon review): inventory the FX instances by unique
system asset, emitter SimTarget (CPU/GPU) and max particle count first; then two tiers —
Tier A: gameplay-coupled/hero CPU Niagara and Cascade export per-particle SOA buffers (pos, colour, size, rot,
subimage; typically a few hundred to ~2,000 particles, < 60 KB/frame) for 1:1 parity;
Tier B: ambient GPU Niagara (dust, clouds) are native Godot GPU replicas driven by `{system_asset_id, transform,
active, age_s, reset_epoch, params}`. Note (probe): the exporter's `bIsActive` must be trustworthy for GPU
systems too: `fx.NiagaraAllowGPUParticles=0` auto-completes GPU-only systems in UE (active=false) — see section 8.

### SEC_DECALS
`struct { uint32_t entity_id; uint32_t material_id; float size[3]; float fade_alpha; int32_t sort_order; uint32_t _pad; }`

### SEC_SCENE_CAPTURES
`entity_id, rt_asset_id, capture_epoch (increments on CaptureScene/Reset), flags, fov_deg, width, height`.
Gameplay never reads a capture target (verified: no ReadRenderTarget*/DrawMaterialToRenderTarget* in blueprints or
AngelScript; captures are visual only). v0.1 carries component state for completeness; producing capture textures
is the native renderer's job only where a capture is actually displayed (BP_VRSpectator mirror etc.).

### SEC_WIDGETS
v0.1 semantic-first:
```c
struct TmwWidget { uint32_t widget_id; uint32_t class_name_id; uint32_t owner_entity_id; /* 0 = screen HUD */
                   int32_t z_order; uint32_t visibility; /* ESlateVisibility */
                   float rect[4]; /* x,y,w,h if known, else 0 */ uint32_t _pad; };
```
The C layout is `hybrid/contract/tmw_contract.h` (compiled and size-checked against this page).
The Godot port has its own UMG reconstruction; the exporter reports live widget object state (class, visibility)
and, where available, semantic text (subtitles, interaction prompts) as `TmwWidgetText { widget_id, text_len,
UTF-8 }`. Under null RHI Slate uses its null renderer: `CachedGeometry`/`SlatePrepass` may be zero, so rects are
best-effort (open item).

### SEC_ISM_INSTANCES
Only for instanced/hierarchical instanced static mesh components whose instance data changed at runtime (foliage
density/transform changes). Record: `entity_id, instance_count`, then `{ double pos[3]; float quat[4]; float
scale[3]; }` per instance (padded to 8). Static foliage stays in the Godot level files.

### SEC_LEVELS
```c
struct TmwLevel { uint32_t level_name_id; uint32_t flags; };  /* bit0 loaded, bit1 visible,
                                                                 bit2 should_be_loaded, bit3 should_be_visible */
```
Every streaming level of the current UWorld (TMW_TheSpark_Persistent + sublevels). Emitted on keyframes and
whenever any level's flags change. This is the live equivalent of the overlay's `loaded_levels`; the GDExtension
shows/hides its sublevel nodes from it.

### SEC_HAPTICS (reverse channel UE → Godot, one-shot events)
```c
struct TmwHaptics { uint32_t hand; /* 0 L, 1 R, 2 both */ float amplitude; float frequency_hz; float duration_s; };
```
Emitted when the game calls `xrApplyHapticFeedback` (through tmwxr): the exporter forwards it so Godot's OpenXR
session can call `xrApplyHapticFeedback`. Without it the Quest controllers have no rumble.

## 5. Feedback packet (Godot → UE)

```c
struct TmwFeedbackPacket {     /* 384 bytes + vis id arrays */
    uint32_t magic;            /* "TMWF" */
    uint32_t flags;            /* bit0 REQ_KEYFRAME, bit1 PAUSE, bit2 SHUTDOWN */
    uint64_t ack_frame_id;     /* Godot finished frame with this frame_id; lockstep token (0 = PC free-run) */
    TmwEyeView eyes[2];        /* live HMD eye poses in XR TRACKING space (per-eye pose + tangent FOVs) */
    uint32_t viewport_w, viewport_h;
    double   hand_aim_pos[2][3];   /* left/right aim (pointer) pose, tracking space, cm */
    float    hand_aim_quat[2][4];
    double   hand_grip_pos[2][3];  /* left/right grip (palm) pose, tracking space, cm */
    float    hand_grip_quat[2][4];
    uint64_t button_mask;      /* OpenXR boolean actions mapped to the game's input (tmwxr action table) */
    float    axes[8];          /* triggers, grips, thumbstick x/y */
    uint32_t vis_count, shadow_vis_count, _pad, _pad2;
    /* uint32_t vis_ids[vis_count] (drawn in the main stereo view), then shadow_vis_ids[shadow_vis_count]
       (drawn in shadow maps only), padded to 8 */
};
```
Feedback is applied on the UE GameThread at the start of the next engine tick (PreTick):
- **Input and poses** → tmwxr action states and HMD pose proxy in tracking space (so UE's XR/Enhanced Input and
  camera code see a real HMD). tmwxr returns the tracking-space pose Godot already predicted for this OpenXR
  frame and ignores UE's `predictedDisplayTime` (double prediction adds phase jitter). Aim and grip poses are
  both sent because held items use grip while rays/menus use aim.
- **Views** → see `SEC_VIEWS` (tracking_origin_world * tracking eye).
- **Drawn lists → LastRenderTime** (the renderer writeback that no longer exists in nullrhi_render):
  - every id in `vis_ids`: write `FPlatformTime`-independent `LastSubmitTime = World->TimeSeconds`,
    `LastRenderTime = World->TimeSeconds`, `LastRenderTimeOnScreen = World->TimeSeconds` into the component's
    `UPrimitiveComponent` fields (`BoundsScale` offset +4/+8/+12);
  - every id in `shadow_vis_ids` only: `LastSubmitTime` and `LastRenderTime` (+4/+8), not `OnScreen`;
  - bootstrap: a newly spawned/streamed entity is treated as visible for its first 2 frames (conservative
    frustum test using `bounds_r` and the view), so meshes tick pose on the frame they appear;
  - never mark all visible entities: at potboy_valley 49 skinned meshes exist, 40 tick only when rendered, and 1
    is rendered normally. The probe approximation (writing all visible skinned components every 50 ms) changed
    pose-changing arrays from 3 (normal) to 9 and moved CPU from 0.35 to 0.81 cores.
  - `World->TimeSeconds` is needed for these writes; it is not reflected. The exporter locates it once at start
    (layout signature, see `scripts/pc/worldtime.py`) and caches the offset for the lifetime of the UWorld.
- **ack_frame_id** is the lockstep token: with `FrameRateLimit=0` UE's PreTick waits for `ack_frame_id == last
  sent frame_id` (bounded wait) and then runs the engine tick once; one UE tick per Godot frame, no second 72 Hz
  clock. Godot never hard-blocks on UE (see section 7).

## 6. Hook points in the exe (verified RVAs, session 06)

| what | rva | notes |
|---|---|---|
| `bHasNullRHIOnCommandline` static / guard | 0x80059c8 / 0x80059cc | set 0 / 0x80000000 before first code runs → CanEverRender() true |
| `RHIInit` je taken over real-RHI branch | 0x23c13bb | NOP 6 bytes → falls into `InitNullRHI()` (GUsingNullRHI=true) |
| `GRHIGlobals.MaxDispatchThreadGroupsPerDimension` | 0x8202e88 | 3×int32 = 65535 (null RHI leaves 0; GPU Niagara divides by it) |
| `FViewport::Draw` | 0x3614ec0 | references r.BufferVisualizationDumpFrames, r.VSync |
| `FViewport::bIsGameRenderingEnabled` | 0x7e69630 | byte; 0 → FViewport::Draw takes the branch that calls UpdateLevelStreaming |
| `UWorld::UpdateLevelStreaming` | 0x36a3170 | called from FViewport::Draw at 0x3614fa7 when game world && byte==0 |
| `UWorld` LWC anchors | +0x110 ViewLocationsRenderedLastFrame, +0x120 CachedViewInfoRenderedLastFrame, +0x130 LastRenderTime | debug only |

Startup patches must be in place before `RHIInit`: `tmwxr.dll` is loaded by the engine's XR init (~13 s after
start), too late. A tiny `tmw_launch.exe` (CreateProcessW suspended → verify PE TimeDateStamp + bytes → patch →
ResumeThread) or an early Wine proxy DLL does it; the probe (`scripts/pc/statediff.py`) currently does the same
from Python.

Per-frame hook: swap `UGameEngine::Tick`'s vtable slot (copy the vtable, replace the slot) on the `GEngine` object
rather than writing a 5-byte jump into the exe text (FEX translates transparently when the code page is patched
before translation; a vtable swap does not depend on that and survives re-entry). PreTick: feedback, streaming,
LastRenderTime, `ViewLocationsRenderedLastFrame`. PostTick: snapshot. In nullrhi_render the viewport's own draw
never runs, so the exporter itself calls `UWorld::UpdateLevelStreaming()` once per GameThread tick (or keeps
`bIsGameRenderingEnabled` 0; a movie player transition may set it back to 1) and fills
`UWorld::ViewLocationsRenderedLastFrame` (UWorld + 0x110, one `FVector` per camera view) every frame: skipping
`UGameViewportClient::Draw` leaves it empty, which disables level-streaming volumes (missing
`Persistent_Background_Objects`) and makes Niagara scalability cull all FX by visibility (section 8). The audio
listener update, which also lives in the skipped draw path, is handled explicitly if a parity test shows it
matters.

## 7. Frame loop (Quest, live)

```
Godot frame N: xrWaitFrame → bounded wait (2-3 ms) for snapshot N in the slot
               → read (zero-copy) → convert/cull → compose world eyes = tracking_origin_world(N) * live OpenXR
                 eye pose → render stereo (exactly the XrView poses passed to xrEndFrame) → submit OpenXR
               → collect drawn entity ids (main view, shadow view) → write feedback(ack=N, vis, shadow, input, eyes)
UE tick N+1:   PreTick waits ack==N → apply feedback → LastRenderTime writes → ViewLocationsRenderedLastFrame
               → UpdateLevelStreaming → original Tick → PostTick writes snapshot N+1 (signals slot)
```
- If snapshot N is not ready within the bounded wait (UE in a GC/streaming hitch), Godot re-renders snapshot N-1
  with the fresh live OpenXR head pose and submits normally; world entities pause for one 13.9 ms frame (no
  synthetic extrapolation), head tracking stays at 72 Hz and there is no backlog. A `REQ_KEYFRAME` flag asks UE
  for a full keyframe if Godot dropped frames.
- The zero-lag head pose means the displayed world is one UE tick behind the input/pose; this is presentation
  pipelining (the same one-frame CPU/GPU pipeline as normal UE), not interpolation: every displayed world state
  comes from a real completed UE tick. Needs the user's sign-off.
- Godot XR settings: disable `XR_FB_space_warp` explicitly so the runtime never engages AppSW; keep the
  composition layer pose equal to the rendered eye pose (so depth-layer positional reprojection stays clean).
- PC parity stages run free-running (`ack_frame_id = 0`): the exporter ticks at its normal rate and overwrites
  the slot.

## 8. Parity rules and open items

- **Zero-drift parity**: the same exporter binary/module runs in the normal renderer exe (`normal` mode) and in
  `nullrhi_render`. In Stage 1 the normal exe freezes at a frame (trigger by `GetAsyncKeyState` or frame count),
  writes frame K's stereo PNG and `frame_K.tmwsnap` from the same tick (PostTick), then exits; Godot's GDExtension
  loads the `.tmwsnap` and renders the same frame; compare image (SSIM/flip) and state diff against the dump.
  Later: snapshot-vs-snapshot diff of normal vs nullrhi_render at the same checkpoint.
- **Open (probe data, potboy_valley, fixed nullrhi_render vs normal, identical across r1/r2)**: 3923 vs 3964
  components (missing `Persistent_Background_Objects` level, 40 components, +1 component in
  `02_Monster_Encounter`), 400 vs 405 MIDs, 74 Niagara components active in normal are inactive in
  nullrhi_render (NA_Dust, NA_Dust1, NS_StarsSpawn, NS_TunnelDustBright, NS_ShadowGate, NS_DarknessCloudsParticles;
  Cascade stays active in both, 28/28). Candidate causes (Neon): (1) `fx.NiagaraAllowGPUParticles=0` /
  `fx.NiagaraAllowComputeShaders=0` auto-completes GPU-only systems in UE, so `bIsActive` becomes false for
  GPU-sim ambient dust; (2) `FNiagaraScalabilityManager` culls by visibility when `LastRenderTime` is never
  written and `ViewLocationsRenderedLastFrame` is empty (skipped draw path); Cascade has no such manager.
  `Persistent_Background_Objects` is likely missing for the same reason (level-streaming volumes test
  `ViewLocationsRenderedLastFrame`). Diagnostic: nullrhi_render + `fx.Niagara.Scalability.Enabled=0` + probe writes
  camera POV into UWorld+0x110 each tick; inventory the 114 Niagara components by unique asset and emitter
  SimTarget. Whatever the cause, the exporter must report the real active state, and GPU-only systems need a
  stub at the Niagara GPU compute dispatch crash site (0x4528d50 / 0x453a040) or a hook on
  `Activate/Deactivate` so GPU systems stay active/aging for Godot's replicas.
- **Open (UI)**: UMG layout under the null RHI Slate renderer may give zero `CachedGeometry`; semantic subtitles
  and prompts come first; full UMG primitive export is a later section.
- **Open (FX particles)**: Niagara CPU particle payload vs native replica split; GPU Niagara is a labelled
  visual replica in Godot.

## 9. Mapping to the Godot port's existing runtime overlay

The port already renders a level from `assets/levels/runtime/<slug>.json` (`loaded_levels`, `camera`, `env`,
`patch.{meshes,lights,decals,skeletal_props,fog_cards,volumetric_spheres,groundfog_planes}`, `add_meshes`).
Contract sections map onto that vocabulary: VIEWS → `camera`; ENV_STATE → `env`; TRANSFORMS+SPAWN →
`patch.meshes/decals/skeletal_props/...` and `add_meshes`; MIDS → material parameter overrides; SKELETONS →
bone poses for `skeletal_props`; LIGHTS → `patch.lights`; NIAGARA_* → FX state. The GDExtension should receive the
contract directly (zero-copy cast from the shared slot) and update its own scene objects; the JSON overlay stays
the offline/static fallback.
