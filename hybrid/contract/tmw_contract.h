/* tmw_contract.h - byte-level source of truth for the Branch B hybrid state contract (v0.1).
 *
 * Normative description and rationale: agents/reference/STATE_CONTRACT.md.
 * Producer: the in-process exporter (UE side). Consumer: the Godot GDExtension. Both compile this header.
 *
 * Rules:
 *  - little-endian, every struct 8-byte aligned, sections start on 8-byte offsets, variable-length records
 *    are padded to 8 bytes;
 *  - the bytes of one shared-memory slot are identical to one .tmwsnap file on disk;
 *  - all positions/quaternions are raw UE world space (cm, left-handed, Z-up) unless a record says
 *    "tracking space" (then they are OpenXR stage/local-floor space, metres, right-handed Y-up, as returned by
 *    xrLocateSpace - the GDExtension converts to Godot);
 *  - no pointers, no FString/TArray/FName on the wire.
 */
#ifndef TMW_CONTRACT_H
#define TMW_CONTRACT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TMW_MAGIC    0x53574D54u /* "TMWS" */
#define TMW_FB_MAGIC 0x46574D54u /* "TMWF" */
#define TMW_VERSION  1u

enum TmwFrameFlags {
    TMW_FLAG_KEYFRAME    = 1u << 0,
    TMW_FLAG_PAUSED      = 1u << 1,
    TMW_FLAG_WORLD_RESET = 1u << 2
};

enum TmwSectionType {
    SEC_VIEWS            = 1,
    SEC_ASSET_DECL       = 2,
    SEC_ENTITY_SPAWN     = 3,
    SEC_ENTITY_DESPAWN   = 4,
    SEC_TRANSFORMS       = 5,
    SEC_SKELETONS        = 6,
    SEC_MIDS             = 7,
    SEC_MPCS             = 8,
    SEC_CUSTOM_PRIM_DATA = 9,
    SEC_LIGHTS           = 10,
    SEC_ENV_STATE        = 11,
    SEC_NIAGARA_CPU      = 12,
    SEC_NIAGARA_GPU      = 13,
    SEC_DECALS           = 14,
    SEC_SCENE_CAPTURES   = 15,
    SEC_WIDGETS          = 16,
    SEC_ISM_INSTANCES    = 17,
    SEC_MAT_SLOTS        = 18,
    SEC_LEVELS           = 19,
    SEC_HAPTICS          = 20
};

/* ------------------------------------------------------------------ frame */
typedef struct TmwFrameHeader {
    uint32_t magic;            /* TMW_MAGIC */
    uint32_t version;          /* TMW_VERSION */
    uint32_t flags;            /* TmwFrameFlags */
    uint32_t section_count;
    uint64_t frame_id;         /* monotonic exporter frame counter */
    uint64_t ue_frame_counter; /* GFrameCounter */
    double   world_time_s;     /* UWorld::TimeSeconds */
    double   real_time_s;      /* UWorld::RealTimeSeconds */
    float    delta_time_s;
    uint32_t total_bytes;      /* whole blob */
    uint32_t crc32;            /* 0 = not computed; else CRC32 over bytes after the header */
    uint32_t _pad;
} TmwFrameHeader;              /* 64 bytes */

typedef struct TmwSectionEntry {
    uint32_t type;             /* TmwSectionType */
    uint32_t count;            /* logical record count */
    uint32_t offset;           /* from blob start, 8-byte aligned */
    uint32_t byte_size;
} TmwSectionEntry;             /* 16 bytes */

/* ------------------------------------------------------------------ views */
#define TMW_VIEW_STEREO_ACTIVE  (1u << 0)
#define TMW_VIEW_VR_MODE        (1u << 1)
#define TMW_VIEW_PAUSED         (1u << 2)
#define TMW_VIEW_LOCKED_CAMERA  (1u << 3)

typedef struct TmwEyeView {
    double pos[3];             /* world space, cm (UE eyes) or tracking space, m (feedback eyes) */
    float  quat[4];            /* xyzw */
    float  fov_lrud[4];        /* OpenXR tangent angles: left, right, up, down */
    float  near_z;             /* cm */
    float  _pad[3];
} TmwEyeView;                  /* 72 bytes */

typedef struct TmwTrackingOrigin {
    double pos[3];             /* XR tracking space -> UE world */
    float  quat[4];            /* xyzw */
    float  world_to_meters;    /* metres per UE unit = 0.01 */
    float  _pad;
} TmwTrackingOrigin;           /* 48 bytes */

typedef struct TmwViews {
    TmwEyeView       eyes[2];  /* UE world-space eyes; authoritative only with TMW_VIEW_LOCKED_CAMERA */
    TmwTrackingOrigin tracking_origin_world;
    float    fade_color[4];    /* rgb + fade amount in a */
    uint32_t viewport_w, viewport_h;
    uint32_t flags;            /* TMW_VIEW_* */
    uint32_t _pad;
} TmwViews;                    /* 224 bytes */

/* ------------------------------------------------------------------ assets */
enum TmwAssetKind {
    ASSET_STATIC_MESH = 1, ASSET_SKEL_MESH = 2, ASSET_MATERIAL = 3, ASSET_TEXTURE = 4, ASSET_NIAGARA = 5,
    ASSET_MPC = 6, ASSET_RT = 7, ASSET_FONT = 8, ASSET_NAME = 9, ASSET_CLASS = 10, ASSET_SKELETON = 11,
    ASSET_CASCADE = 12
};

typedef struct TmwAssetDecl {
    uint32_t asset_id;
    uint16_t kind;             /* TmwAssetKind */
    uint16_t str_len;          /* UTF-8 bytes follow, padded to 8 */
} TmwAssetDecl;                /* 8 bytes + string */

/* ------------------------------------------------------------------ entities */
#define TMW_MAT_ID_IS_MID 0x80000000u

enum TmwEntityKind {
    ENT_STATIC_MESH = 1, ENT_SKEL_MESH = 2, ENT_ISM = 3, ENT_LIGHT = 4, ENT_NIAGARA = 5, ENT_DECAL = 6,
    ENT_SCENE_CAPTURE = 7, ENT_WIDGET3D = 8, ENT_CASCADE = 9
};

#define TMW_ENT_CAST_SHADOW        (1u << 0)
#define TMW_ENT_RENDER_MAIN_PASS   (1u << 1)
#define TMW_ENT_RENDER_DEPTH_PASS  (1u << 2)
#define TMW_ENT_SCENE_CAPTURE_ONLY (1u << 3)
#define TMW_ENT_ONLY_OWNER_SEE     (1u << 4)
#define TMW_ENT_OWNER_NO_SEE       (1u << 5)
#define TMW_ENT_AUTO_ACTIVATE      (1u << 6)
#define TMW_ENT_RENDER_CUSTOM_DEPTH (1u << 7)
#define TMW_ENT_STENCIL_SHIFT      8   /* bits 8..15: stencil value */
#define TMW_ENT_STENCIL_MASK       0xFFu
#define TMW_ENT_TICK_OPT_SHIFT     16  /* bits 16..18: VisibilityBasedAnimTickOption */
#define TMW_ENT_TICK_OPT_MASK      0x7u
#define TMW_ENT_DETAIL_MODE_SHIFT  19  /* bits 19..21: DetailMode */
#define TMW_ENT_DETAIL_MODE_MASK   0x7u

typedef struct TmwEntitySpawn {
    uint32_t entity_id;
    uint32_t parent_entity_id;  /* attach parent entity, 0 = none/root (hint only; transforms are world space) */
    uint32_t primary_asset_id;  /* mesh / niagara / cascade / decal material / capture RT */
    uint32_t leader_entity_id;  /* LeaderPoseComponent, 0 = none (followers emit no skeleton record) */
    uint32_t object_path_id;    /* ASSET_NAME: stable cross-run key "Level.Actor.Component" */
    uint32_t class_name_id;     /* ASSET_CLASS of the component */
    uint32_t actor_class_id;    /* ASSET_CLASS of the owning actor */
    uint16_t kind;              /* TmwEntityKind */
    uint16_t mat_count;         /* followed by uint32_t mat_ids[mat_count] */
    uint32_t static_flags;      /* TMW_ENT_* */
    uint32_t skeleton_asset_id; /* ASSET_SKELETON for skinned meshes */
} TmwEntitySpawn;               /* 40 bytes + materials (padded to 8) */

typedef struct TmwTransform {
    uint32_t entity_id;
    uint32_t dyn_flags;         /* bit0 visible, bit1 hidden_in_game, bit2 actor_hidden, bit3 newly_spawned,
                                   bit4 moved_since_last_frame */
    double   pos[3];            /* world space, cm */
    float    quat[4];           /* xyzw */
    float    scale[3];
    float    bounds_r;          /* world-space bounding sphere radius, cm */
} TmwTransform;                 /* 64 bytes */

/* ------------------------------------------------------------------ skeleton */
typedef struct TmwBoneTRS {
    float pos[3];
    float quat[4];              /* xyzw */
    float scale[3];
} TmwBoneTRS;                   /* 40 bytes (component-space bone transform) */

typedef struct TmwMorphWeight {
    uint32_t name_id;           /* ASSET_NAME */
    float    weight;
} TmwMorphWeight;               /* 8 bytes */

typedef struct TmwSkeletonHeader {
    uint32_t entity_id;
    uint16_t bone_count;
    uint16_t morph_count;
    uint32_t _pad[2];
} TmwSkeletonHeader;            /* 16 bytes; TmwBoneTRS[bone_count] then TmwMorphWeight[morph_count] */

/* ------------------------------------------------------------------ materials */
typedef struct TmwScalarParam { uint32_t name_id; float value; } TmwScalarParam;            /* 8 */
typedef struct TmwVectorParam { uint32_t name_id; uint32_t _pad; float rgba[4]; } TmwVectorParam; /* 24 */
typedef struct TmwTexParam    { uint32_t name_id; uint32_t tex_asset_id; } TmwTexParam;     /* 8 */

typedef struct TmwMatParamsHeader {
    uint32_t id;                /* mid_id (SEC_MIDS) or mpc asset id (SEC_MPCS) */
    uint32_t parent_asset_id;   /* parent material for MIDs, 0 for MPCs */
    uint16_t scalar_count, vector_count, tex_count, _pad;
} TmwMatParamsHeader;           /* 16 bytes; Scalar[], Vector[], Tex[] follow, each array padded to 8 */

typedef struct TmwMatSlot {
    uint32_t entity_id;
    uint16_t slot;
    uint16_t _pad;
    uint32_t mat_id;
} TmwMatSlot;                   /* 12 bytes */

typedef struct TmwCustomPrimHeader {
    uint32_t entity_id;
    uint32_t float_count;       /* float[float_count] follows, padded to 8 */
} TmwCustomPrimHeader;          /* 8 bytes */

/* ------------------------------------------------------------------ lights */
#define TMW_LIGHT_TYPE_MASK     0x3u
#define TMW_LIGHT_CAST_SHADOWS  (1u << 4)
#define TMW_LIGHT_INV_SQ_FALLOFF (1u << 5)
#define TMW_LIGHT_USE_TEMP      (1u << 6)
#define TMW_LIGHT_MOVABLE       (1u << 7)

typedef struct TmwLight {
    uint32_t entity_id;
    uint32_t flags;             /* type bits0..1: 0 point, 1 directional, 2 spot, 3 rect; TMW_LIGHT_* */
    float    color[3];
    float    intensity;
    float    attenuation_radius;
    float    inner_cone_rad, outer_cone_rad;
    float    source_radius, source_length, rect_height;
    float    temperature_k;
    float    indirect_intensity;
    float    _pad[2];
} TmwLight;                     /* 64 bytes */

/* ------------------------------------------------------------------ environment */
enum TmwValueType { TMW_VAL_F32 = 1, TMW_VAL_I32 = 2, TMW_VAL_BOOL = 3, TMW_VAL_VEC3 = 4, TMW_VAL_VEC4 = 5,
                    TMW_VAL_COLOR = 6, TMW_VAL_STR = 7 };

typedef struct TmwEnvProp {
    uint32_t name_id;           /* ASSET_NAME */
    uint16_t value_type;        /* TmwValueType */
    uint16_t _pad;
    float    v[4];              /* or an asset/string id in v[0] as uint32 bits */
} TmwEnvProp;                   /* 24 bytes */

typedef struct TmwEnvRecord {
    uint32_t entity_id;
    uint32_t class_name_id;     /* ASSET_CLASS */
    uint32_t prop_count;
    uint32_t _pad;
} TmwEnvRecord;                 /* 16 bytes; TmwEnvProp[prop_count] follows */

/* ------------------------------------------------------------------ FX */
#define TMW_FX_ACTIVE       (1u << 0)
#define TMW_FX_AUTO_ACTIVATE (1u << 1)
#define TMW_FX_WANTS_GPU    (1u << 2)
#define TMW_FX_IS_GPU       (1u << 3)

typedef struct TmwFxHeader {
    uint32_t entity_id;
    uint32_t system_asset_id;   /* ASSET_NIAGARA or ASSET_CASCADE */
    float    age_s;
    uint32_t reset_epoch;
    uint32_t flags;             /* TMW_FX_* */
    uint16_t scalar_count, vector_count;
    /* TmwScalarParam[scalar_count], TmwVectorParam[vector_count] follow, padded to 8 */
} TmwFxHeader;                  /* 24 bytes */

/* ------------------------------------------------------------------ decals / captures */
typedef struct TmwDecal {
    uint32_t entity_id;
    uint32_t material_id;
    float    size[3];
    float    fade_alpha;
    int32_t  sort_order;
    uint32_t _pad;
} TmwDecal;                     /* 32 bytes */

typedef struct TmwSceneCapture {
    uint32_t entity_id;
    uint32_t rt_asset_id;
    uint32_t capture_epoch;
    uint32_t flags;             /* bit0 show_only_mode, bit1 ortho */
    float    fov_deg;
    uint16_t width, height;
    uint32_t filter_count;      /* uint32_t filter_entity_ids[filter_count] follows, padded to 8 */
    uint32_t _pad;
} TmwSceneCapture;              /* 32 bytes */

/* ------------------------------------------------------------------ widgets */
typedef struct TmwWidget {
    uint32_t widget_id;
    uint32_t class_name_id;     /* ASSET_CLASS */
    uint32_t owner_entity_id;   /* 0 = screen HUD */
    int32_t  z_order;
    uint32_t visibility;        /* ESlateVisibility */
    float    rect[4];           /* x, y, w, h if known, else 0 */
    uint32_t _pad;
} TmwWidget;                    /* 40 bytes */

typedef struct TmwWidgetText {
    uint32_t widget_id;
    uint32_t text_len;          /* UTF-8 bytes follow, padded to 8 */
} TmwWidgetText;                /* 8 bytes + string */

/* ------------------------------------------------------------------ ISM */
typedef struct TmwIsmHeader {
    uint32_t entity_id;
    uint32_t instance_count;    /* TmwIsmInstance[instance_count] follows */
} TmwIsmHeader;                 /* 8 bytes */

typedef struct TmwIsmInstance {
    double pos[3];
    float  quat[4];
    float  scale[3];
    float  _pad;
} TmwIsmInstance;               /* 56 bytes */

/* ------------------------------------------------------------------ levels / misc */
typedef struct TmwLevel {
    uint32_t level_name_id;     /* ASSET_NAME */
    uint32_t flags;             /* bit0 loaded, bit1 visible, bit2 should_be_loaded, bit3 should_be_visible */
} TmwLevel;                     /* 8 bytes */

typedef struct TmwHaptics {
    uint32_t hand;              /* 0 left, 1 right, 2 both */
    float    amplitude;
    float    frequency_hz;
    float    duration_s;
} TmwHaptics;                   /* 16 bytes */

/* ------------------------------------------------------------------ feedback (Godot -> UE) */
#define TMW_FB_REQ_KEYFRAME (1u << 0)
#define TMW_FB_PAUSE        (1u << 1)
#define TMW_FB_SHUTDOWN     (1u << 2)
/* feedback button_mask bits (Godot XR rig -> tmwxr bridge) */
#define TMW_FB_BTN_A         (1ull << 0)   /* right A / RT click (secondary click) */
#define TMW_FB_BTN_B         (1ull << 1)   /* right B */
#define TMW_FB_BTN_X         (1ull << 2)   /* left X */
#define TMW_FB_BTN_Y         (1ull << 3)   /* left Y */
#define TMW_FB_BTN_MENU      (1ull << 4)
#define TMW_FB_BTN_L3        (1ull << 5)   /* left stick click */
#define TMW_FB_BTN_R3        (1ull << 6)   /* right stick click */
#define TMW_FB_BTN_LT_CLICK  (1ull << 7)   /* left trigger click */
#define TMW_FB_BTN_RT_CLICK  (1ull << 8)   /* right trigger click */
#define TMW_FB_BTN_LG_CLICK  (1ull << 9)   /* left grip/squeeze click */
#define TMW_FB_BTN_RG_CLICK  (1ull << 10)  /* right grip/squeeze click */

typedef struct TmwFeedbackPacket {
    uint32_t magic;             /* TMW_FB_MAGIC */
    uint32_t flags;             /* TMW_FB_* */
    uint64_t ack_frame_id;      /* Godot finished frame with this frame_id; 0 = free-run */
    TmwEyeView eyes[2];         /* live HMD eyes in XR tracking space (m, right-handed Y-up) */
    uint32_t viewport_w, viewport_h;
    double   hand_aim_pos[2][3];   /* tracking space, m */
    float    hand_aim_quat[2][4];  /* xyzw */
    double   hand_grip_pos[2][3];  /* tracking space, m */
    float    hand_grip_quat[2][4]; /* xyzw */
    uint64_t button_mask;       /* TMW_FB_BTN_* (see below) */
    float    axes[8];           /* 0/1 left stick, 2/3 right stick, 4 LT, 5 RT, 6 LG, 7 RG */
    uint32_t vis_count, shadow_vis_count, _pad, _pad2;
    /* uint32_t vis_ids[vis_count], then uint32_t shadow_vis_ids[shadow_vis_count], padded to 8 */
} TmwFeedbackPacket;            /* 384 bytes + arrays */


/* ------------------------------------------------------------------ XR bridge (tmw_export <-> tmwxr, same process)
 * Named shared memory (TMW_XRB_NAME). tmw_export writes the live XR state received in the feedback packet
 * (Godot app's real OpenXR session, tracking space = floor/stage space in metres, right-handed Y-up) and bumps seq.
 * tmwxr reads it for xrLocateSpace/xrLocateViews/action state and writes haptic requests (haptic_seq++). */
#define TMW_XRB_NAME  "Local\\TMWXRBridge"
#define TMW_XRB_MAGIC 0x42525854u   /* "TXRB" */
#define TMW_XRB_VERSION 1u
typedef struct TmwXrPose {
    double pos[3];      /* stage space, m, right-handed Y-up */
    float  quat[4];     /* xyzw */
} TmwXrPose;            /* 40 bytes */
typedef struct TmwXrBridgeState {
    uint32_t magic;             /* TMW_XRB_MAGIC */
    uint32_t version;           /* TMW_XRB_VERSION */
    uint32_t seq;               /* bumped by tmw_export after every feedback XR update */
    uint32_t tracking;          /* bit0 head, bit1 left hand, bit2 right hand */
    TmwXrPose head;             /* HMD pose (stage space) */
    TmwXrPose eye[2];           /* per-eye poses (stage space) */
    float    fov_lrud[4];       /* HMD tangents L,R,U,D (all 0 = runtime default) */
    float    near_z;            /* m (0 = default) */
    uint32_t viewport_w, viewport_h;
    TmwXrPose hand_aim[2];
    TmwXrPose hand_grip[2];
    uint64_t button_mask;       /* TMW_FB_BTN_* */
    float    axes[8];           /* 0/1 L stick, 2/3 R stick, 4 LT, 5 RT, 6 LG, 7 RG */
    uint32_t haptic_seq;        /* bumped by tmwxr on every haptic request */
    uint32_t haptic_hand;       /* 0 left, 1 right, 2 both */
    float    haptic_amp, haptic_freq_hz, haptic_dur_s;
} TmwXrBridgeState;

#if defined(__cplusplus)
static_assert(sizeof(TmwFrameHeader) == 64, "TmwFrameHeader");
static_assert(sizeof(TmwSectionEntry) == 16, "TmwSectionEntry");
static_assert(sizeof(TmwEyeView) == 72, "TmwEyeView");
static_assert(sizeof(TmwTrackingOrigin) == 48, "TmwTrackingOrigin");
static_assert(sizeof(TmwViews) == 224, "TmwViews");
static_assert(sizeof(TmwAssetDecl) == 8, "TmwAssetDecl");
static_assert(sizeof(TmwEntitySpawn) == 40, "TmwEntitySpawn");
static_assert(sizeof(TmwTransform) == 64, "TmwTransform");
static_assert(sizeof(TmwBoneTRS) == 40, "TmwBoneTRS");
static_assert(sizeof(TmwMorphWeight) == 8, "TmwMorphWeight");
static_assert(sizeof(TmwSkeletonHeader) == 16, "TmwSkeletonHeader");
static_assert(sizeof(TmwMatParamsHeader) == 16, "TmwMatParamsHeader");
static_assert(sizeof(TmwMatSlot) == 12, "TmwMatSlot");
static_assert(sizeof(TmwCustomPrimHeader) == 8, "TmwCustomPrimHeader");
static_assert(sizeof(TmwLight) == 64, "TmwLight");
static_assert(sizeof(TmwEnvProp) == 24, "TmwEnvProp");
static_assert(sizeof(TmwEnvRecord) == 16, "TmwEnvRecord");
static_assert(sizeof(TmwFxHeader) == 24, "TmwFxHeader");
static_assert(sizeof(TmwDecal) == 32, "TmwDecal");
static_assert(sizeof(TmwSceneCapture) == 32, "TmwSceneCapture");
static_assert(sizeof(TmwWidget) == 40, "TmwWidget");
static_assert(sizeof(TmwWidgetText) == 8, "TmwWidgetText");
static_assert(sizeof(TmwIsmHeader) == 8, "TmwIsmHeader");
static_assert(sizeof(TmwIsmInstance) == 56, "TmwIsmInstance");
static_assert(sizeof(TmwLevel) == 8, "TmwLevel");
static_assert(sizeof(TmwHaptics) == 16, "TmwHaptics");
static_assert(sizeof(TmwFeedbackPacket) == 384, "TmwFeedbackPacket");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(TmwFrameHeader) == 64, "TmwFrameHeader");
_Static_assert(sizeof(TmwViews) == 224, "TmwViews");
_Static_assert(sizeof(TmwEntitySpawn) == 40, "TmwEntitySpawn");
_Static_assert(sizeof(TmwTransform) == 64, "TmwTransform");
_Static_assert(sizeof(TmwLight) == 64, "TmwLight");
_Static_assert(sizeof(TmwFeedbackPacket) == 384, "TmwFeedbackPacket");
#endif

#ifdef __cplusplus
}
#endif
#endif /* TMW_CONTRACT_H */
