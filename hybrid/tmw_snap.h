/* tmw_snap.h - Stage 1b snapshot writer for tmw_export.c (included after the reflection core there).
 *
 * Walks the live UObjects on the GameThread and writes one .tmwsnap blob per the contract (tmw_contract.h):
 * SEC_VIEWS, ASSET_DECL, ENTITY_SPAWN, TRANSFORMS, SKELETONS, MIDS, MPCS, CUSTOM_PRIM_DATA, LIGHTS, ENV_STATE,
 * NIAGARA_CPU (Niagara + Cascade component state), DECALS, SCENE_CAPTURES, WIDGETS, ISM_INSTANCES, LEVELS.
 * Not yet: keyframe/delta logic (every snapshot is a full keyframe), feedback-driven LastRenderTime writes,
 * MID texture/vector params for every case (scalars/vectors/textures read via reflection, same as the probe),
 * embedded PPV settings beyond simple scalar/vector/bool/colour fields.
 */
#ifndef TMW_SNAP_H
#define TMW_SNAP_H

/* ------------------------------------------------------------------ byte buffer */
typedef struct { uint8_t *p; size_t n, cap; } Buf;
static void b_reserve(Buf *b, size_t add) {
    if (b->n + add <= b->cap) return;
    size_t nc = b->cap ? b->cap * 2 : 4096;
    while (nc < b->n + add) nc *= 2;
    b->p = (uint8_t *)realloc(b->p, nc); b->cap = nc;
}
static void b_put(Buf *b, const void *src, size_t n) { b_reserve(b, n); memcpy(b->p + b->n, src, n); b->n += n; }
static void b_zeros(Buf *b, size_t n) { b_reserve(b, n); memset(b->p + b->n, 0, n); b->n += n; }
static void b_pad8(Buf *b) { while (b->n & 7) b_put(b, "\0", 1); }
static uint32_t crc32_buf(const uint8_t *p, size_t n) {
    static uint32_t tbl[256]; static int init;
    if (!init) { init = 1; for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; tbl[i] = c; } }
    uint32_t c = 0xFFFFFFFFu; for (size_t i = 0; i < n; i++) c = tbl[(c ^ p[i]) & 0xFF] ^ (c >> 8); return c ^ 0xFFFFFFFFu;
}

/* ------------------------------------------------------------------ property layer */
enum { PT_OTHER = 0, PT_BOOL, PT_FLOAT, PT_DOUBLE, PT_INT, PT_UINT, PT_INT64, PT_BYTE, PT_ENUM, PT_NAME, PT_OBJ, PT_STRUCT, PT_ARRAY };
typedef struct TProp { uint64_t field; int32_t offset; int32_t size; int32_t dim; uint8_t type, bo, bm, fm, pad; } TProp;
typedef struct TClassCache { uint64_t cls; int n, cap; TProp *props; char **names; struct TClassCache *next; } TClassCache;
static TClassCache *g_tcc;

static int field_kind(const char *t) {
    if (!strcmp(t, "BoolProperty")) return PT_BOOL;
    if (!strcmp(t, "FloatProperty")) return PT_FLOAT;
    if (!strcmp(t, "DoubleProperty")) return PT_DOUBLE;
    if (!strcmp(t, "IntProperty")) return PT_INT;
    if (!strcmp(t, "UInt32Property")) return PT_UINT;
    if (!strcmp(t, "Int64Property")) return PT_INT64;
    if (!strcmp(t, "ByteProperty")) return PT_BYTE;
    if (!strcmp(t, "EnumProperty")) return PT_ENUM;
    if (!strcmp(t, "NameProperty")) return PT_NAME;
    if (!strcmp(t, "ObjectProperty") || !strcmp(t, "ClassProperty") || !strcmp(t, "WeakObjectProperty") ||
        !strcmp(t, "SoftObjectProperty") || !strcmp(t, "InterfaceProperty")) return PT_OBJ;
    if (!strcmp(t, "StructProperty")) return PT_STRUCT;
    if (!strcmp(t, "ArrayProperty")) return PT_ARRAY;
    return PT_OTHER;
}

/* class pointer -> TClassCache hash map (the linked-list scan ran on every property lookup, ~50k per snapshot) */
static TClassCache **g_tcc_map; static uint32_t g_tcc_cap, g_tcc_n;
static uint32_t tcc_pos(uint64_t cls) { return (uint32_t)(((cls >> 4) * 0x9E3779B97F4A7C15ull) >> 40); }
static void tcc_put(TClassCache *c) {
    if ((g_tcc_n + 1) * 10 > g_tcc_cap * 6) {
        uint32_t nc = g_tcc_cap ? g_tcc_cap * 2 : 1024; TClassCache **m2 = (TClassCache **)calloc(nc, sizeof(*m2));
        for (uint32_t i = 0; i < g_tcc_cap; i++) if (g_tcc_map[i]) { uint32_t q = tcc_pos(g_tcc_map[i]->cls) & (nc - 1); while (m2[q]) q = (q + 1) & (nc - 1); m2[q] = g_tcc_map[i]; }
        free(g_tcc_map); g_tcc_map = m2; g_tcc_cap = nc;
    }
    uint32_t q = tcc_pos(c->cls) & (g_tcc_cap - 1); while (g_tcc_map[q]) q = (q + 1) & (g_tcc_cap - 1); g_tcc_map[q] = c; g_tcc_n++;
}
static TClassCache *cls_cache(uint64_t cls) {
    if (g_tcc_cap) { uint32_t q = tcc_pos(cls) & (g_tcc_cap - 1); while (g_tcc_map[q]) { if (g_tcc_map[q]->cls == cls) return g_tcc_map[q]; q = (q + 1) & (g_tcc_cap - 1); } }
    TClassCache *c = (TClassCache *)calloc(1, sizeof(TClassCache)); c->cls = cls;
    uint64_t chain[64]; int nc = 0;
    for (uint64_t s = cls; s && nc < 64 && valid_addr(s); ) { chain[nc++] = s; uint64_t sup = 0; rd_mem(s + 0x40, &sup, 8); if (sup && !valid_addr(sup)) sup = 0; s = sup; }
    for (int ci = nc - 1; ci >= 0; ci--) {
        uint64_t f = 0; if (!rd_mem(chain[ci] + 0x50, &f, 8)) continue;
        for (int g = 0; f && valid_addr(f) && g < 6000; g++) {
            char nb[512]; fname_str(f + 0x20, nb, sizeof(nb), NULL, NULL);
            const char *nm = ue_name(0, 0); (void)nm;
            TProp tp; memset(&tp, 0, sizeof(tp));
            tp.field = f;
            memcpy(&tp.offset, (void *)(uintptr_t)(f + 0x44), 4);
            memcpy(&tp.size, (void *)(uintptr_t)(f + 0x34), 4);
            memcpy(&tp.dim, (void *)(uintptr_t)(f + 0x30), 4);
            uint64_t fcls = 0; rd_mem(f + 0x08, &fcls, 8);
            char tb[128]; if (fcls && valid_addr(fcls)) fname_str(fcls, tb, sizeof(tb), NULL, NULL); else strcpy(tb, "?");
            tp.type = (uint8_t)field_kind(tb);
            if (tp.type == PT_BOOL) { uint8_t d4[4]; memcpy(d4, (void *)(uintptr_t)(f + 0x70), 4); tp.bm = d4[0]; tp.bo = d4[1]; tp.fm = d4[2]; }   /* FieldSize, ByteOffset, ByteMask, FieldMask */
            int idx = -1;
            for (int i = 0; i < c->n; i++) if (strcmp(c->names[i], nb) == 0) { idx = i; break; }
            if (idx < 0) {
                if (c->n == c->cap) { c->cap = c->cap ? c->cap * 2 : 64; c->props = (TProp *)realloc(c->props, c->cap * sizeof(TProp)); c->names = (char **)realloc(c->names, c->cap * sizeof(char *)); }
                idx = c->n++; c->names[idx] = _strdup(nb);
            }
            c->props[idx] = tp;
            uint64_t nx = 0; if (!rd_mem(f + 0x18, &nx, 8)) break; f = nx;
        }
    }
    c->next = g_tcc; g_tcc = c; tcc_put(c);
    return c;
}
/* (cls, name) -> prop index cache: find_prop is called tens of thousands of times per frame, the linear scan was 30+ ms */
static uint64_t phash(const char *s) { uint64_t h = 1469598103934665603ull; while (*s) { h ^= (uint8_t)*s++; h *= 1099511628211ull; } return h; }
static struct PcEnt { uint64_t cls; uint32_t h; int32_t idx; } *g_pc; static uint32_t g_pc_cap, g_pc_n;
static void pc_rehash(uint32_t nc) {
    struct PcEnt *n2 = (struct PcEnt *)calloc(nc, sizeof(*n2));
    for (uint32_t i = 0; i < g_pc_cap; i++) if (g_pc[i].cls) { uint64_t hh = ((uint64_t)g_pc[i].h << 32) ^ (g_pc[i].cls * 0x9E3779B97F4A7C15ull); uint32_t q = (uint32_t)(hh >> 20) & (nc - 1); while (n2[q].cls) q = (q + 1) & (nc - 1); n2[q] = g_pc[i]; }
    free(g_pc); g_pc = n2; g_pc_cap = nc;
}
static const TProp *find_prop_slow(uint64_t cls, const char *name);
static int g_chk_fp; static uint64_t g_chk_fp_n, g_chk_fp_bad, g_chk_oc_n, g_chk_oc_bad;   /* TMW_CHECK_CACHE counters */
/* (cls, name) front cache: direct mapped on (class, name pointer), always verified by comparing the name text, so dynamic
 * name buffers stay correct; positive and negative results are kept. TProp pointers are stable once a class cache is built. */
static struct FpcEnt { uint64_t cls; const TProp *tp; char nm[48]; } g_fpc[4096];
static const TProp *find_prop(uint64_t cls, const char *name) {
    if (!cls) return NULL;
    uint32_t ix = (uint32_t)((((cls >> 4) * 0x9E3779B97F4A7C15ull) ^ ((uint64_t)(uintptr_t)name * 0xC2B2AE3D27D4EB4Full)) >> 40) & 4095;
    struct FpcEnt *e = &g_fpc[ix];
    if (e->cls == cls && !strcmp(e->nm, name)) {
        if (g_chk_fp) { g_chk_fp_n++; if (find_prop_slow(cls, name) != e->tp) g_chk_fp_bad++; }
        return e->tp;
    }
    const TProp *tp = find_prop_slow(cls, name);
    if (strlen(name) < sizeof(e->nm)) { e->cls = cls; e->tp = tp; strcpy(e->nm, name); }
    return tp;
}
static const TProp *find_prop_slow(uint64_t cls, const char *name) {
    if (!cls) return NULL;
    TClassCache *c = cls_cache(cls);
    if (!c->n) return NULL;
    if (!g_pc) { g_pc_cap = 8192; g_pc = (struct PcEnt *)calloc(g_pc_cap, sizeof(*g_pc)); }
    uint32_t h32 = (uint32_t)((phash(name) ^ (cls * 0x9E3779B97F4A7C15ull)) >> 20);
    uint32_t m = g_pc_cap - 1, p = h32 & m;
    while (g_pc[p].cls) {
        if (g_pc[p].cls == cls && g_pc[p].h == h32) { int i = g_pc[p].idx; if (i < 0) return NULL; if (strcmp(c->names[i], name) == 0) return &c->props[i]; }
        p = (p + 1) & m;
    }
    int idx = -1;
    for (int i = 0; i < c->n; i++) if (strcmp(c->names[i], name) == 0) { idx = i; break; }
    g_pc[p].cls = cls; g_pc[p].h = h32; g_pc[p].idx = idx; g_pc_n++;
    if (g_pc_n * 10 > g_pc_cap * 6) pc_rehash(g_pc_cap * 2);
    return idx < 0 ? NULL : &c->props[idx];
}
/* per-snapshot memo of obj_class (each p_* call used to re-read it through two region lookups); only valid while a snapshot runs */
static uint64_t g_oc_o[2], g_oc_c[2]; static int g_oc_i, g_oc_on;
static uint64_t obj_class_m(uint64_t o) {
    if (!g_oc_on) return obj_class(o);
    if (o == g_oc_o[0] || o == g_oc_o[1]) {
        uint64_t mc = (o == g_oc_o[0]) ? g_oc_c[0] : g_oc_c[1];
        if (g_chk_fp) { g_chk_oc_n++; if (obj_class(o) != mc) g_chk_oc_bad++; }
        return mc;
    }
    uint64_t c = obj_class(o); g_oc_i ^= 1; g_oc_o[g_oc_i] = o; g_oc_c[g_oc_i] = c; return c;
}
static const TProp *obj_prop(uint64_t o, const char *name) { return find_prop(obj_class_m(o), name); }

static int p_bool(uint64_t o, const char *name, int def) {
    const TProp *tp = obj_prop(o, name); if (!tp) return def;
    uint64_t a = o + (uint32_t)tp->offset;
    if (tp->type == PT_BOOL) { uint8_t b = 0; memcpy(&b, (void *)(uintptr_t)(a + tp->bo), 1); return (b & tp->fm) != 0; }
    if (tp->type == PT_BYTE || tp->type == PT_ENUM) { uint8_t b = 0; memcpy(&b, (void *)(uintptr_t)a, 1); return b != 0; }
    if (tp->type == PT_INT) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return v != 0; }
    return def;
}
static int32_t p_i32(uint64_t o, const char *name, int32_t def) {
    const TProp *tp = obj_prop(o, name); if (!tp) return def;
    uint64_t a = o + (uint32_t)tp->offset;
    if (tp->type == PT_INT || tp->type == PT_UINT) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return v; }
    if (tp->type == PT_BYTE || tp->type == PT_ENUM) { int32_t v = 0; memcpy(&v, (void *)(uintptr_t)a, tp->size == 1 ? 1 : 4); return v; }
    if (tp->type == PT_BOOL) return p_bool(o, name, def);
    if (tp->type == PT_FLOAT) { float v; memcpy(&v, (void *)(uintptr_t)a, 4); return (int32_t)v; }
    return def;
}
static int p_set_bool(uint64_t o, const char *name, int val) {
    const TProp *tp = obj_prop(o, name); if (!tp || tp->type != PT_BOOL) return 0;
    uint8_t *p = (uint8_t *)(uintptr_t)(o + (uint32_t)tp->offset + tp->bo);
    if (!valid_addr((uint64_t)(uintptr_t)p)) return 0;
    if (val) *p |= tp->fm; else *p &= (uint8_t)~tp->fm;
    return 1;
}

static uint8_t p_u8(uint64_t o, const char *name, uint8_t def) {
    const TProp *tp = obj_prop(o, name); if (!tp) return def;
    uint64_t a = o + (uint32_t)tp->offset;
    if (tp->type == PT_BYTE || tp->type == PT_ENUM) { uint8_t v = 0; memcpy(&v, (void *)(uintptr_t)a, 1); return v; }
    if (tp->type == PT_BOOL) return (uint8_t)p_bool(o, name, def);
    if (tp->type == PT_INT) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return (uint8_t)v; }
    return def;
}
static float p_f32(uint64_t o, const char *name, float def) {
    const TProp *tp = obj_prop(o, name); if (!tp) return def;
    uint64_t a = o + (uint32_t)tp->offset;
    if (tp->type == PT_FLOAT) { float v; memcpy(&v, (void *)(uintptr_t)a, 4); return v; }
    if (tp->type == PT_DOUBLE) { double v; memcpy(&v, (void *)(uintptr_t)a, 8); return (float)v; }
    if (tp->type == PT_INT) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return (float)v; }
    return def;
}
static uint64_t p_obj(uint64_t o, const char *name) {
    const TProp *tp = obj_prop(o, name); if (!tp || tp->type != PT_OBJ) return 0;
    uint64_t v; memcpy(&v, (void *)(uintptr_t)(o + (uint32_t)tp->offset), 8); return v;
}
static int p_name(uint64_t o, const char *name, char *out, size_t cap) {
    const TProp *tp = obj_prop(o, name); if (!tp || tp->type != PT_NAME) { snprintf(out, cap, "None"); return 0; }
    fname_str(o + (uint32_t)tp->offset, out, cap, NULL, NULL); return 1;
}
static int p_vec3d(uint64_t o, const char *name, double out[3]) {
    const TProp *tp = obj_prop(o, name); if (!tp || tp->type != PT_STRUCT) return 0;
    memcpy(out, (void *)(uintptr_t)(o + (uint32_t)tp->offset), 24); return 1;
}
/* struct-typed property -> its UStruct */
static uint64_t struct_of(const TProp *tp) { uint64_t s = 0; if (tp && tp->type == PT_STRUCT && valid_addr(tp->field)) { rd_mem(tp->field + 0x70, &s, 8); if (!valid_addr(s)) s = 0; } return s; }
static int p_struct_field(const TProp *outer, uint64_t o, const char *field, double *out) {
    uint64_t s = struct_of(outer); if (!s) return 0;
    const TProp *fp = find_prop(s, field); if (!fp) return 0;
    uint64_t a = o + (uint32_t)outer->offset + (uint32_t)fp->offset;
    if (fp->type == PT_FLOAT) { float v; memcpy(&v, (void *)(uintptr_t)a, 4); out[0] = v; return 1; }
    if (fp->type == PT_DOUBLE) { double v; memcpy(&v, (void *)(uintptr_t)a, 8); out[0] = v; return 1; }
    if (fp->type == PT_BOOL) { uint8_t b; memcpy(&b, (void *)(uintptr_t)(a + fp->bo), 1); out[0] = (b & fp->fm) ? 1 : 0; return 1; }
    if (fp->type == PT_INT) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); out[0] = v; return 1; }
    return 0;
}

/* ---- per-class hot property table: TProp pointers resolved once per class, so the per-component loop reads
 * properties without the front-cache probe + strcmp per lookup ---- */
enum { CP_AttachParent, CP_LeaderPoseComponent, CP_OverrideMaterials, CP_StaticMesh, CP_SkeletalMeshAsset, CP_SkinnedAsset, CP_PerInstanceSMData, CP_CustomPrimitiveData, CP_Asset, CP_Template,
       CP_CastShadow, CP_bRenderInMainPass, CP_bRenderInDepthPass, CP_bVisibleInSceneCaptureOnly, CP_bOnlyOwnerSee, CP_bOwnerNoSee, CP_bRenderCustomDepth, CP_CustomDepthStencilValue,
       CP_VisibilityBasedAnimTickOption, CP_DetailMode, CP_bAutoActivate, CP_bVisible, CP_bHiddenInGame, CP_bHidden, CP_Mobility, CP_bIsActive, CP_LightColor,
       CP_Intensity, CP_AttenuationRadius, CP_InnerConeAngle, CP_OuterConeAngle, CP_SourceRadius, CP_SourceLength, CP_SourceHeight, CP_Temperature, CP_IndirectLightingIntensity,
       CP_CastShadows, CP_bUseInverseSquaredFalloff, CP_bUseTemperature, CP_DecalMaterial, CP_DecalSize, CP_FadeScreenSize, CP_SortOrder,
       CP_TextureTarget, CP_FOVAngle, CP_ZOrder, CP_Visibility, CP_LoadedLevel, CP_bShouldBeLoaded, CP_bShouldBeVisible, CP_CameraCachePrivate, CP_FadeAmount, CP_FadeColor, CP_Settings,
       CP_COUNT };
static const char *const g_cp_names[CP_COUNT] = { "AttachParent", "LeaderPoseComponent", "OverrideMaterials", "StaticMesh", "SkeletalMeshAsset", "SkinnedAsset", "PerInstanceSMData", "CustomPrimitiveData", "Asset", "Template",
       "CastShadow", "bRenderInMainPass", "bRenderInDepthPass", "bVisibleInSceneCaptureOnly", "bOnlyOwnerSee", "bOwnerNoSee", "bRenderCustomDepth", "CustomDepthStencilValue",
       "VisibilityBasedAnimTickOption", "DetailMode", "bAutoActivate", "bVisible", "bHiddenInGame", "bHidden", "Mobility", "bIsActive", "LightColor",
       "Intensity", "AttenuationRadius", "InnerConeAngle", "OuterConeAngle", "SourceRadius", "SourceLength", "SourceHeight", "Temperature", "IndirectLightingIntensity",
       "CastShadows", "bUseInverseSquaredFalloff", "bUseTemperature", "DecalMaterial", "DecalSize", "FadeScreenSize", "SortOrder",
       "TextureTarget", "FOVAngle", "ZOrder", "Visibility", "LoadedLevel", "bShouldBeLoaded", "bShouldBeVisible", "CameraCachePrivate", "FadeAmount", "FadeColor", "Settings" };
static int p_bool_t(const TProp *tp, uint64_t o, int def) {
    if (!tp) return def;
    uint64_t a = o + (uint32_t)tp->offset;
    if (tp->type == PT_BOOL) { uint8_t b = 0; memcpy(&b, (void *)(uintptr_t)(a + tp->bo), 1); return (b & tp->fm) != 0; }
    if (tp->type == PT_BYTE || tp->type == PT_ENUM) { uint8_t b = 0; memcpy(&b, (void *)(uintptr_t)a, 1); return b != 0; }
    if (tp->type == PT_INT) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return v != 0; }
    return def;
}
static int32_t p_i32_t(const TProp *tp, uint64_t o, int32_t def) {
    if (!tp) return def;
    uint64_t a = o + (uint32_t)tp->offset;
    if (tp->type == PT_INT || tp->type == PT_UINT) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return v; }
    if (tp->type == PT_BYTE || tp->type == PT_ENUM) { int32_t v = 0; memcpy(&v, (void *)(uintptr_t)a, tp->size == 1 ? 1 : 4); return v; }
    if (tp->type == PT_BOOL) return p_bool_t(tp, o, def);
    if (tp->type == PT_FLOAT) { float v; memcpy(&v, (void *)(uintptr_t)a, 4); return (int32_t)v; }
    return def;
}
static uint8_t p_u8_t(const TProp *tp, uint64_t o, uint8_t def) {
    if (!tp) return def;
    uint64_t a = o + (uint32_t)tp->offset;
    if (tp->type == PT_BYTE || tp->type == PT_ENUM) { uint8_t v = 0; memcpy(&v, (void *)(uintptr_t)a, 1); return v; }
    if (tp->type == PT_BOOL) return (uint8_t)p_bool_t(tp, o, def);
    if (tp->type == PT_INT) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return (uint8_t)v; }
    return def;
}
static float p_f32_t(const TProp *tp, uint64_t o, float def) {
    if (!tp) return def;
    uint64_t a = o + (uint32_t)tp->offset;
    if (tp->type == PT_FLOAT) { float v; memcpy(&v, (void *)(uintptr_t)a, 4); return v; }
    if (tp->type == PT_DOUBLE) { double v; memcpy(&v, (void *)(uintptr_t)a, 8); return (float)v; }
    if (tp->type == PT_INT) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return (float)v; }
    return def;
}
static uint64_t p_obj_t(const TProp *tp, uint64_t o) {
    if (!tp || tp->type != PT_OBJ) return 0;
    uint64_t v = 0; memcpy(&v, (void *)(uintptr_t)(o + (uint32_t)tp->offset), 8); return v;
}
static int p_vec3d_t(const TProp *tp, uint64_t o, double out[3]) {
    if (!tp || tp->type != PT_STRUCT) return 0;
    memcpy(out, (void *)(uintptr_t)(o + (uint32_t)tp->offset), 24); return 1;
}

/* nested struct field: outer struct field f1 (a struct) -> field f2 inside it; returns value of f2 as double[0] */
static int p_nested(const TProp *outer, uint64_t o, const char *f1, const char *f2, double *out, int maxn) {
    uint64_t s1 = struct_of(outer); if (!s1) return 0;
    const TProp *p1 = find_prop(s1, f1); if (!p1 || p1->type != PT_STRUCT) return 0;
    uint64_t s2 = struct_of(p1); if (!s2) return 0;
    const TProp *p2 = find_prop(s2, f2); if (!p2) return 0;
    uint64_t a = o + (uint32_t)outer->offset + (uint32_t)p1->offset + (uint32_t)p2->offset;
    if (p2->type == PT_FLOAT) { float v; memcpy(&v, (void *)(uintptr_t)a, 4); out[0] = v; return 1; }
    if (p2->type == PT_DOUBLE) { double v; memcpy(&v, (void *)(uintptr_t)a, 8); out[0] = v; return 1; }
    if (p2->type == PT_BOOL) { uint8_t b; memcpy(&b, (void *)(uintptr_t)(a + p2->bo), 1); out[0] = (b & p2->fm) ? 1 : 0; return 1; }
    if (p2->type == PT_INT) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); out[0] = v; return 1; }
    if (p2->type == PT_STRUCT && maxn >= 3) {
        uint64_t so = struct_of(p2); char sn[64] = ""; if (so) fname_str(so + 0x18, sn, sizeof(sn), NULL, NULL);
        if (!strcmp(sn, "Vector") || !strcmp(sn, "Rotator")) { memcpy(out, (void *)(uintptr_t)a, 24); return 1; }
    }
    return 0;
}

/* object path (Outer chain names joined by '.') */
static void obj_path_str(uint64_t o, char *out, size_t cap) {
    uint64_t parts[32]; int n = 0;
    for (uint64_t c = o; c && valid_addr(c) && n < 32; ) { parts[n++] = c; c = obj_outer(c); }
    size_t pos = 0; out[0] = 0;
    for (int i = n - 1; i >= 0; i--) {
        char nm[512]; fname_str(parts[i] + 0x18, nm, sizeof(nm), NULL, NULL);
        int w = snprintf(out + pos, cap - pos, "%s%s", pos ? "." : "", nm);
        if (w < 0 || (size_t)w >= cap - pos) break;
        pos += (size_t)w;
    }
}

/* ------------------------------------------------------------------ math helpers */
/* UE FRotator in memory is (Pitch, Yaw, Roll), degrees. */
static void rotator_to_quat(const double r[3], float q[4]) {
    double p = 0.5 * r[0] * 3.14159265358979323846 / 180.0, y = 0.5 * r[1] * 3.14159265358979323846 / 180.0, h = 0.5 * r[2] * 3.14159265358979323846 / 180.0;
    double sp = sin(p), cp = cos(p), sy = sin(y), cy = cos(y), sr = sin(h), cr = cos(h);
    q[0] = (float)(cr * sp * sy - sr * cp * cy);
    q[1] = (float)(-cr * sp * cy - sr * cp * sy);
    q[2] = (float)(cr * cp * sy - sr * sp * cy);
    q[3] = (float)(cr * cp * cy + sr * sp * sy);
}
static void rotator_matrix(const double r[3], double m[3][3]) { /* same as tools/level_scene.rot_matrix(pitch, yaw, roll) */
    double p = r[0] * 3.14159265358979323846 / 180.0, y = r[1] * 3.14159265358979323846 / 180.0, ro = r[2] * 3.14159265358979323846 / 180.0;
    double cp = cos(p), sp = sin(p), cy = cos(y), sy = sin(y), cr = cos(ro), sr = sin(ro);
    m[0][0] = cp * cy; m[0][1] = sr * sp * cy - cr * sy; m[0][2] = -(cr * sp * cy + sr * sy);
    m[1][0] = cp * sy; m[1][1] = sr * sp * sy + cr * cy; m[1][2] = cy * sr - cr * sp * sy;
    m[2][0] = sp; m[2][1] = -sr * cp; m[2][2] = cr * cp;
}
static void quat_matrix(const double q[4], double m[3][3]) { /* x,y,z,w */
    double x = q[0], y = q[1], z = q[2], w = q[3];
    m[0][0] = 1 - 2 * (y * y + z * z); m[0][1] = 2 * (x * y - w * z); m[0][2] = 2 * (x * z + w * y);
    m[1][0] = 2 * (x * y + w * z); m[1][1] = 1 - 2 * (x * x + z * z); m[1][2] = 2 * (y * z - w * x);
    m[2][0] = 2 * (x * z - w * y); m[2][1] = 2 * (y * z + w * x); m[2][2] = 1 - 2 * (x * x + y * y);
}
static void matrix_to_quat(const double m[3][3], float q[4]) {
    double tr = m[0][0] + m[1][1] + m[2][2];
    double x, y, z, w;
    if (tr > 0) { double s = sqrt(tr + 1.0) * 2; w = 0.25 * s; x = (m[2][1] - m[1][2]) / s; y = (m[0][2] - m[2][0]) / s; z = (m[1][0] - m[0][1]) / s; }
    else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) { double s = sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2; w = (m[2][1] - m[1][2]) / s; x = 0.25 * s; y = (m[0][1] + m[1][0]) / s; z = (m[0][2] + m[2][0]) / s; }
    else if (m[1][1] > m[2][2]) { double s = sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2; w = (m[0][2] - m[2][0]) / s; x = (m[0][1] + m[1][0]) / s; y = 0.25 * s; z = (m[1][2] + m[2][1]) / s; }
    else { double s = sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2; w = (m[1][0] - m[0][1]) / s; x = (m[0][2] + m[2][0]) / s; y = (m[1][2] + m[2][1]) / s; z = 0.25 * s; }
    q[0] = (float)x; q[1] = (float)y; q[2] = (float)z; q[3] = (float)w;
}

/* ComponentToWorld calibration (same idea as the Python dumper): offset in USceneComponent where an unattached
   component holds its Relative transform as (quat xyzw, translation xyz, pad, scale xyz, pad) doubles. */
static int32_t g_ctw_off;
static int calibrate_ctw(uint64_t base_o) {
    int32_t votes[0x80]; memset(votes, 0, sizeof(votes)); int nv = 0;
    uint32_t num = obj_num_now(); int tried = 0; int d_seen = 0, d_sc = 0, d_np = 0, d_loc = 0, d_small = 0, d_rr = 0;
    for (uint32_t i = 0; i < num && tried < 400; i++) {
        uint64_t o = obj_at(i); if (!o) continue;
        if (obj_flags(o) & 0x30) continue;
        d_seen++;
        if (!is_a(o, "SceneComponent")) continue;
        d_sc++;
        uint64_t parent = p_obj(o, "AttachParent"); if (parent) continue;
        d_np++;
        double t[3]; if (!p_vec3d(o, "RelativeLocation", t)) continue;
        d_loc++;
        double n2 = t[0] * t[0] + t[1] * t[1] + t[2] * t[2]; if (n2 < 1.0) { d_small++; continue; }
        double rot[3], sc[3]; if (!p_vec3d(o, "RelativeRotation", rot) || !p_vec3d(o, "RelativeScale3D", sc)) { d_rr++; continue; }
        tried++;
        int32_t psz = 0; memcpy(&psz, (void *)(uintptr_t)(obj_class(o) + 0x58), 4);
        double rm[3][3]; rotator_matrix(rot, rm);
        int32_t maxoff = (psz > 0 && psz < 0x20000) ? (psz - 88) : 0x3d0; if (maxoff > 0x3d0) maxoff = 0x3d0;
        for (int32_t off = 0x20; off <= maxoff; off += 8) {
            double d[11]; memcpy(d, (void *)(uintptr_t)(o + off), 88);
            if (fabs(d[4] - t[0]) > 1e-6 || fabs(d[5] - t[1]) > 1e-6 || fabs(d[6] - t[2]) > 1e-6) continue;
            if (fabs(d[8] - sc[0]) > 1e-5 || fabs(d[9] - sc[1]) > 1e-5 || fabs(d[10] - sc[2]) > 1e-5) continue;
            double qn = d[0] * d[0] + d[1] * d[1] + d[2] * d[2] + d[3] * d[3]; if (fabs(qn - 1.0) > 1e-3) continue;
            double qm[3][3]; quat_matrix(d, qm);
            int ok = 1; for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) if (fabs(qm[r][c] - rm[r][c]) > 2e-4) ok = 0;
            if (ok) { int idx = off / 8 - 4; if (idx >= 0 && idx < 0x80) votes[idx]++; }
        }
    }
    int best = 0, bi = -1;
    for (int k = 0; k < 0x80; k++) if (votes[k] > best) { best = votes[k]; bi = k; }
    (void)d_seen; (void)d_sc; (void)d_np; (void)d_loc; (void)d_small; (void)d_rr;
    (void)nv; (void)base_o;
    if (best >= 5) { g_ctw_off = (bi + 4) * 8; return 1; }
    return 0;
}

/* ------------------------------------------------------------------ asset / section / entity tables (Stage 2: persistent) */
typedef struct AssetEnt { char *key, *path; uint16_t kind; uint32_t id, emitted_frame; } AssetEnt;
static AssetEnt *g_assets; static int g_nassets, g_assets_cap; static uint32_t g_next_asset_id = 1;
static Buf g_sec_asset;          /* SEC_ASSET_DECL rebuilt per frame: keyframe = all, delta = not yet declared */
static uint32_t g_cur_frame;     /* snapshot frame number being written (monotonic) */
static int g_keyframe;           /* 1 = full keyframe, 0 = delta */
static uint32_t g_frame_ctr;
static uint32_t g_asset_decl_cnt;

static uint64_t fnv1a(const void *p, size_t n, uint64_t h) { const uint8_t *b = (const uint8_t *)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; } return h; }
static uint64_t str_fnv(const char *s) { uint64_t h = 1469598103934665603ull; while (*s) { h ^= (uint8_t)*s++; h *= 1099511628211ull; } return h; }

/* asset string-key -> index hash map (open addressing, value = index + 1) */
static int32_t *g_amap; static uint32_t g_amap_cap, g_amap_used;
static void amap_rehash(uint32_t nc) {
    free(g_amap); g_amap = (int32_t *)malloc((size_t)nc * 4); memset(g_amap, 0, (size_t)nc * 4); g_amap_cap = nc; g_amap_used = 0;
    for (int i = 0; i < g_nassets; i++) { uint32_t m = nc - 1, p = (uint32_t)str_fnv(g_assets[i].key) & m; while (g_amap[p]) p = (p + 1) & m; g_amap[p] = i + 1; }
}
static uint32_t asset_id(uint16_t kind, const char *path) {
    if (!path || !path[0]) return 0;
    char key[1200]; snprintf(key, sizeof(key), "%u|%s", kind, path);
    if (!g_amap) amap_rehash(4096);
    { uint32_t m = g_amap_cap - 1, p = (uint32_t)str_fnv(key) & m;
      while (g_amap[p]) { int i = g_amap[p] - 1; if (strcmp(g_assets[i].key, key) == 0) return g_assets[i].id; p = (p + 1) & m; } }
    if (g_nassets == g_assets_cap) { g_assets_cap = g_assets_cap ? g_assets_cap * 2 : 1024; g_assets = (AssetEnt *)realloc(g_assets, g_assets_cap * sizeof(AssetEnt)); }
    uint32_t id = g_next_asset_id++;
    g_assets[g_nassets].key = _strdup(key); g_assets[g_nassets].path = _strdup(path); g_assets[g_nassets].kind = kind;
    g_assets[g_nassets].id = id; g_assets[g_nassets].emitted_frame = 0;
    { uint32_t m = g_amap_cap - 1, p = (uint32_t)str_fnv(key) & m; while (g_amap[p]) p = (p + 1) & m; g_amap[p] = g_nassets + 1; g_amap_used++; }
    g_nassets++;
    if (g_amap_used * 10 > g_amap_cap * 6) amap_rehash(g_amap_cap * 2);
    return id;
}
/* SEC_ASSET_DECL: keyframe = every interned asset; delta = assets first seen since they were last declared */
static void assets_build_decl(void) {
    g_sec_asset.n = 0; g_asset_decl_cnt = 0;
    for (int i = 0; i < g_nassets; i++) {
        AssetEnt *a = &g_assets[i];
        if (!g_keyframe && a->emitted_frame != 0) continue;   /* already declared earlier (world reset clears it) */
        size_t len = strlen(a->path); if (len > 60000) len = 60000;
        TmwAssetDecl d = { a->id, a->kind, (uint16_t)len }; b_put(&g_sec_asset, &d, sizeof(d)); b_put(&g_sec_asset, a->path, len); b_pad8(&g_sec_asset);
        a->emitted_frame = g_cur_frame; g_asset_decl_cnt++;
    }
}

/* sections indexed by type (1..20); entry 0 unused */
static Buf g_sec[24];
static uint32_t g_sec_cnt[24];
static void sec_reset(void) {
    for (int i = 0; i < 24; i++) { g_sec[i].n = 0; g_sec_cnt[i] = 0; }
    g_sec_asset.n = 0;
}

/* ---- entity registry: persistent ids (generation << 20) | slot, per-entity content hashes for delta gating ---- */
typedef struct EntEnt {
    uint64_t obj;                 /* component object address (0 = dead slot) */
    uint32_t id, seen_frame, spawned_frame;
    uint64_t h_spawn, h_xform, h_skel, h_light, h_env, h_decal, h_fx, h_ism, h_cpd, h_cap;
    uint64_t c_name, c_actor, c_aname, c_lvl, c_acls, c_cls;   /* validation keys of the cached name ids (FName / outer / class pointers) */
    uint32_t c_ids[3]; uint32_t c_ok;                          /* object_path_id, class_name_id, actor_class_id */
    /* cold tier: static, non-skinned, non-FX components are fully re-read only every TMW_COLD_EVERY snapshots (staggered by slot);
     * on the other snapshots only their visibility bits are polled (cached addresses) and any change forces a full read now. */
    uint64_t a_vis, a_hid, a_ahid; uint8_t m_vis, m_hid, m_ahid, d_vis, d_hid, d_ahid, cold, w_n;
    uint32_t c_sfl, c_nmat; uint32_t c_sp[10]; uint64_t ctw_addr; uint8_t ctw[88];      /* raw ComponentToWorld watch (a component that moves is picked up on the very next snapshot) */
    uint64_t w_addr[32]; uint8_t w_len[32]; uint8_t w_b[32][32]; uint8_t w_int[32]; uint32_t cpsz;   /* raw watches: material array header+elements, mesh pointer, ISM / custom-primitive-data headers; w_int = inside [obj, obj+cpsz) so one rd_ok(obj, cpsz) validates all of them */
    uint8_t cold_ok, lay_n; uint64_t lay_a[8]; uint8_t lay_len[8]; uint8_t lay_b[8][24];   /* cold_setup layout key: identity keys + TArray headers; if unchanged the watch addresses are reused and only the values re-read */
} EntEnt;
static int g_cold_every = 1, g_cold_chk, g_cold_nd; static uint64_t g_cold_skipped, g_miss[8], g_cold_full, g_cold_cls, g_mobh[6][4], g_cold_fail[3];
typedef struct EntMapSlot { uint64_t key; uint32_t idx, used; } EntMapSlot;
static EntEnt *g_ents; static int g_nents, g_ents_cap;
static EntMapSlot *g_emap; static uint32_t g_emap_cap, g_emap_used;
static uint32_t *g_slot_gen; static uint32_t g_slot_gen_cap, g_next_slot = 1;
static uint32_t *g_free_slots; static int g_nfree_slots, g_free_slots_cap;
static int32_t *g_slot_ent; static uint32_t g_slot_ent_cap;   /* slot -> g_ents index for ent_by_id() */
static void slot_ent_init(uint32_t slot) {
    if (slot < g_slot_ent_cap) return;
    uint32_t nc = g_slot_ent_cap ? g_slot_ent_cap * 2 : 1024; while (nc <= slot) nc *= 2;
    g_slot_ent = (int32_t *)realloc(g_slot_ent, (size_t)nc * sizeof(int32_t));
    for (uint32_t i = g_slot_ent_cap; i < nc; i++) g_slot_ent[i] = -1;
    g_slot_ent_cap = nc;
}
static EntEnt *ent_by_id(uint32_t id) {
    if (!id) return NULL;
    uint32_t slot = id & 0xFFFFFu;
    if (slot >= g_slot_ent_cap) return NULL;
    int32_t idx = g_slot_ent[slot]; if (idx < 0 || (uint32_t)idx >= (uint32_t)g_nents) return NULL;
    EntEnt *e = &g_ents[idx];
    return (e->obj && e->id == id) ? e : NULL;
}

static uint32_t emap_pos(uint64_t o) { uint64_t h = (o ^ (o >> 23) ^ (o >> 47)) * 0x9E3779B97F4A7C15ull; return (uint32_t)(h >> 40); }
static void emap_put(uint64_t o, uint32_t idx) {
    uint32_t m = g_emap_cap - 1, p = emap_pos(o) & m;
    while (g_emap[p].used && g_emap[p].key != o) p = (p + 1) & m;
    if (!g_emap[p].used) { g_emap[p].used = 1; g_emap[p].key = o; g_emap_used++; }
    g_emap[p].idx = idx;
}
static void emap_rehash(uint32_t ncap) {
    EntMapSlot *old = g_emap; uint32_t oc = g_emap_cap;
    g_emap = (EntMapSlot *)calloc(ncap, sizeof(EntMapSlot)); g_emap_cap = ncap; g_emap_used = 0;
    for (uint32_t i = 0; i < oc; i++) if (old[i].used) emap_put(old[i].key, old[i].idx);
    free(old);
}
static EntEnt *ent_of(uint64_t o) {
    if (!o) return NULL;
    if (!g_emap) { g_emap = (EntMapSlot *)calloc(16384, sizeof(EntMapSlot)); g_emap_cap = 16384; }
    uint32_t m = g_emap_cap - 1, p = emap_pos(o) & m, idx = 0xFFFFFFFFu;
    while (g_emap[p].used) { if (g_emap[p].key == o) { idx = g_emap[p].idx; break; } p = (p + 1) & m; }
    if (idx != 0xFFFFFFFFu) {
        EntEnt *e = &g_ents[idx];
        if (e->obj == o) { e->seen_frame = g_cur_frame; return e; }
        memset(e, 0, sizeof(*e));                        /* same address reused after despawn: same idx, new generation */
    } else {
        for (int i = 0; i < g_nents; i++) if (!g_ents[i].obj) { idx = (uint32_t)i; break; }
        if (idx == 0xFFFFFFFFu) {
            if (g_nents == g_ents_cap) { g_ents_cap = g_ents_cap ? g_ents_cap * 2 : 4096; g_ents = (EntEnt *)realloc(g_ents, g_ents_cap * sizeof(EntEnt)); }
            idx = (uint32_t)g_nents++;
        }
        memset(&g_ents[idx], 0, sizeof(EntEnt));
    }
    EntEnt *e = &g_ents[idx];
    uint32_t slot;
    if (g_nfree_slots > 0) slot = g_free_slots[--g_nfree_slots];
    else {
        slot = g_next_slot++;
        if (slot >= 0xFFFFEu) return NULL;
        if (slot >= g_slot_gen_cap) {
            uint32_t nc = g_slot_gen_cap ? g_slot_gen_cap * 2 : 1024; while (nc <= slot) nc *= 2;
            g_slot_gen = (uint32_t *)realloc(g_slot_gen, (size_t)nc * 4);
            memset(g_slot_gen + g_slot_gen_cap, 0, (size_t)(nc - g_slot_gen_cap) * 4); g_slot_gen_cap = nc;
        }
    }
    uint32_t gen = ++g_slot_gen[slot]; if (gen > 0xFFFu) gen = g_slot_gen[slot] = 1;
    e->id = (gen << 20) | (slot & 0xFFFFFu); e->obj = o; e->seen_frame = g_cur_frame; e->spawned_frame = g_cur_frame;
    emap_put(o, idx);
    slot_ent_init(slot); g_slot_ent[slot] = idx;
    if (g_emap_used * 10 > g_emap_cap * 6) emap_rehash(g_emap_cap * 2);
    return e;
}
static uint32_t ent_id_of(uint64_t o) { EntEnt *e = ent_of(o); return e ? e->id : 0; }
/* lookup without creating; marks the entity as seen this frame (keeps it from being swept) */
static EntEnt *ent_peek(uint64_t o) {
    if (!o || !g_emap) return NULL;
    uint32_t m = g_emap_cap - 1, p = emap_pos(o) & m;
    while (g_emap[p].used) {
        if (g_emap[p].key == o) { EntEnt *e = &g_ents[g_emap[p].idx]; if (e->obj != o) return NULL; e->seen_frame = g_cur_frame; return e; }
        p = (p + 1) & m;
    }
    return NULL;
}
static int bytes_differ(const uint8_t *a, const uint8_t *b, int n) {
    switch (n) {
        case 1: return a[0] != b[0];
        case 4: { uint32_t x, y; memcpy(&x, a, 4); memcpy(&y, b, 4); return x != y; }
        case 8: { uint64_t x, y; memcpy(&x, a, 8); memcpy(&y, b, 8); return x != y; }
        case 12: { uint64_t x0, y0; uint32_t x1, y1; memcpy(&x0, a, 8); memcpy(&y0, b, 8); memcpy(&x1, a + 8, 4); memcpy(&y1, b + 8, 4); return x0 != y0 || x1 != y1; }
        case 16: { uint64_t x0, y0, x1, y1; memcpy(&x0, a, 8); memcpy(&y0, b, 8); memcpy(&x1, a + 8, 8); memcpy(&y1, b + 8, 8); return x0 != y0 || x1 != y1; }
        case 24: { uint64_t x0, y0, x1, y1, x2, y2; memcpy(&x0, a, 8); memcpy(&y0, b, 8); memcpy(&x1, a + 8, 8); memcpy(&y1, b + 8, 8); memcpy(&x2, a + 16, 8); memcpy(&y2, b + 16, 8); return x0 != y0 || x1 != y1 || x2 != y2; }
        default: return memcmp(a, b, (size_t)n) != 0;
    }
}
static int cold_vis_same(const EntEnt *e) {
    /* one range check for the object itself covers every in-object watch (w_int, visibility bits, ComponentToWorld) */
    if (!e->cpsz || !rd_ok(e->obj, e->cpsz)) return 0;
    if (memcmp((const void *)(uintptr_t)e->ctw_addr, e->ctw, 88)) return 0;
    if (e->m_vis)  { uint8_t b = *(const uint8_t *)(uintptr_t)e->a_vis; if (((b & e->m_vis)  != 0) != (e->d_vis  != 0)) return 0; }
    if (e->m_hid)  { uint8_t b = *(const uint8_t *)(uintptr_t)e->a_hid; if (((b & e->m_hid)  != 0) != (e->d_hid  != 0)) return 0; }
    if (e->m_ahid) { uint8_t b; if (!rd_mem(e->a_ahid, &b, 1) || ((b & e->m_ahid) != 0) != (e->d_ahid != 0)) return 0; }
    for (int i = 0; i < e->w_n; i++) {
        const uint8_t *p = (const uint8_t *)(uintptr_t)e->w_addr[i]; uint8_t buf[32];
        if (!e->w_int[i]) { if (!rd_mem(e->w_addr[i], buf, e->w_len[i])) return 0; p = buf; }
        if (bytes_differ(p, e->w_b[i], e->w_len[i])) return 0;
    }
    return 1;
}
/* despawn sweep: entities not touched this frame emit SEC_ENTITY_DESPAWN and release their slot */
static void ent_sweep(void) {
    for (int i = 0; i < g_nents; i++) {
        EntEnt *e = &g_ents[i];
        if (!e->obj || e->seen_frame == g_cur_frame) continue;
        uint32_t id = e->id; b_put(&g_sec[SEC_ENTITY_DESPAWN], &id, 4); g_sec_cnt[SEC_ENTITY_DESPAWN]++;
        if (g_nfree_slots == g_free_slots_cap) { g_free_slots_cap = g_free_slots_cap ? g_free_slots_cap * 2 : 256; g_free_slots = (uint32_t *)realloc(g_free_slots, (size_t)g_free_slots_cap * 4); }
        g_free_slots[g_nfree_slots++] = e->id & 0xFFFFFu;
        { uint32_t sl = e->id & 0xFFFFFu; if (sl < g_slot_ent_cap) g_slot_ent[sl] = -1; }
        e->obj = 0; e->id = 0;
    }
}
/* world change: forget entity ids, re-declare every asset / MID on the next keyframe */
static void ent_world_reset(void) {
    for (int i = 0; i < g_nents; i++) { g_ents[i].obj = 0; g_ents[i].id = 0; }
    g_nfree_slots = 0; g_next_slot = 1;
    for (uint32_t i = 0; i < g_slot_ent_cap; i++) g_slot_ent[i] = -1;
    for (int i = 0; i < g_nassets; i++) g_assets[i].emitted_frame = 0;
}

/* MID table: runtime id -> object (persistent; emitted_frame gates delta emission) */
typedef struct MidEnt { uint64_t obj; uint32_t id, emitted_frame; } MidEnt;
static MidEnt *g_mids; static int g_nmids, g_mids_cap;
static struct { uint64_t obj; uint32_t id; } *g_midmap; static uint32_t g_midmap_cap, g_midmap_n;   /* obj -> mid id hash map (was a linear scan of g_mids per MID object) */
static void midmap_put(uint64_t obj, uint32_t id);
static uint32_t mid_id_of(uint64_t o) {
    if (!o) return 0;
    if (!g_midmap) { g_midmap_cap = 1024; g_midmap = calloc(g_midmap_cap, sizeof(*g_midmap)); }
    { uint32_t m = g_midmap_cap - 1, p = (uint32_t)(((o >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & m;
      while (g_midmap[p].obj) { if (g_midmap[p].obj == o) return g_midmap[p].id; p = (p + 1) & m; } }
    if (g_nmids == g_mids_cap) { g_mids_cap = g_mids_cap ? g_mids_cap * 2 : 256; g_mids = (MidEnt *)realloc(g_mids, g_mids_cap * sizeof(MidEnt)); }
    uint32_t id = (uint32_t)(g_nmids + 1);
    g_mids[g_nmids].obj = o; g_mids[g_nmids].id = id; g_mids[g_nmids].emitted_frame = 0; g_nmids++;
    midmap_put(o, id);
    return id;
}
static void midmap_put(uint64_t obj, uint32_t id) {
    if ((g_midmap_n + 1) * 10 > g_midmap_cap * 6) {
        uint32_t nc = g_midmap_cap * 2; void *n2 = calloc(nc, sizeof(*g_midmap));
        for (uint32_t i = 0; i < g_midmap_cap; i++) if (g_midmap[i].obj) { uint32_t q = (uint32_t)(((g_midmap[i].obj >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & (nc - 1); while (((typeof(*g_midmap) *)n2)[q].obj) q = (q + 1) & (nc - 1); ((typeof(*g_midmap) *)n2)[q] = g_midmap[i]; }
        free(g_midmap); g_midmap = (typeof(*g_midmap) *)n2; g_midmap_cap = nc;
    }
    uint32_t m = g_midmap_cap - 1, p = (uint32_t)(((obj >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & m;
    while (g_midmap[p].obj) p = (p + 1) & m;
    g_midmap[p].obj = obj; g_midmap[p].id = id; g_midmap_n++;
}
static uint32_t mat_ref(uint64_t mat_obj) {   /* material slot reference: asset or 0x80000000|mid_id (pointer-cached) */
    typedef struct { uint64_t obj; uint32_t val; } MRef;
    static MRef *mc; static uint32_t mc_cap, mc_n;
    if (!mat_obj) return 0;
    if (mc_cap) { uint32_t m = mc_cap - 1, p = (uint32_t)(((mat_obj >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & m;
        while (mc[p].obj) { if (mc[p].obj == mat_obj) return mc[p].val; p = (p + 1) & m; } }
    uint32_t val = 0;
    if (valid_addr(mat_obj) && obj_class(mat_obj)) {
        if (strcmp(obj_name(obj_class(mat_obj)), "MaterialInstanceDynamic") == 0) val = 0x80000000u | mid_id_of(mat_obj);
        else { char p[1024]; obj_path_str(mat_obj, p, sizeof(p)); val = asset_id(ASSET_MATERIAL, p); }
    }
    if (val) {
        if (!mc_cap) { mc_cap = 2048; mc = (MRef *)calloc(mc_cap, sizeof(MRef)); }
        if ((mc_n + 1) * 10 > mc_cap * 6) { uint32_t nc = mc_cap * 2; MRef *n2 = (MRef *)calloc(nc, sizeof(MRef)); for (uint32_t i = 0; i < mc_cap; i++) if (mc[i].obj) { uint32_t m = nc - 1, q = (uint32_t)(((mc[i].obj >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & m; while (n2[q].obj) q = (q + 1) & m; n2[q] = mc[i]; } free(mc); mc = n2; mc_cap = nc; }
        uint32_t m = mc_cap - 1, p = (uint32_t)(((mat_obj >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & m;
        while (mc[p].obj) p = (p + 1) & m;
        mc[p].obj = mat_obj; mc[p].val = val; mc_n++;
    }
    return val;
}

/* normalise per-run numeric suffixes: "_123456" -> "_#" (6+ digits), for stable object_path_id */
static void norm_name(const char *in, char *out, size_t cap) {
    size_t o = 0;
    for (size_t i = 0; in[i] && o + 2 < cap; ) {
        if (in[i] == '_') {
            size_t j = i + 1; while (in[j] >= '0' && in[j] <= '9') j++;
            if (j - (i + 1) >= 6) { out[o++] = '_'; out[o++] = '#'; i = j; continue; }
        }
        out[o++] = in[i++];
    }
    out[o] = 0;
}

/* ------------------------------------------------------------------ material parameter arrays */
static void emit_named_array(const TProp *ap, uint64_t o, uint16_t *count_out, Buf *out, int mode, uint64_t mid_obj) {
    /* mode 0: scalar (name,float), 1: vector (name,pad,rgba), 2: texture (name,tex_asset) */
    *count_out = 0;
    if (!ap || ap->type != PT_ARRAY) return;
    uint64_t data = 0; int32_t num = 0;
    memcpy(&data, (void *)(uintptr_t)(o + (uint32_t)ap->offset), 8);
    memcpy(&num, (void *)(uintptr_t)(o + (uint32_t)ap->offset + 8), 4);
    uint64_t inner = 0; if (valid_addr(ap->field)) rd_mem(ap->field + 0x78, &inner, 8);
    if (!data || num <= 0 || !valid_addr(inner)) return;
    if (num > 8192) num = 8192;
    int32_t esize = 0; memcpy(&esize, (void *)(uintptr_t)(inner + 0x34), 4);
    int32_t adim = 0; memcpy(&adim, (void *)(uintptr_t)(inner + 0x30), 4);
    if (esize <= 0 || esize > 4096 || adim != 1 || !rd_ok(data, (uint64_t)esize * (uint64_t)num)) return;
    uint64_t fcls = 0; rd_mem(inner + 0x08, &fcls, 8);
    char tb[128]; if (fcls && valid_addr(fcls)) fname_str(fcls, tb, sizeof(tb), NULL, NULL); else strcpy(tb, "?");
    if (field_kind(tb) != PT_STRUCT) return;
    uint64_t sobj = 0; rd_mem(inner + 0x70, &sobj, 8); if (!valid_addr(sobj)) return;
    const TProp *pi = find_prop(sobj, "ParameterInfo"), *pv = find_prop(sobj, "ParameterValue");
    if (!pi || !pv) return;
    uint64_t pinfo_s = struct_of(pi);
    const TProp *pn = find_prop(pinfo_s, "Name"), *pidx = find_prop(pinfo_s, "Index");
    if (!pn) return;
    int n = 0;
    for (int i = 0; i < num; i++) {
        uint64_t el = data + (uint64_t)i * (uint64_t)esize;
        char nb[512]; fname_str(el + (uint32_t)pi->offset + (uint32_t)pn->offset, nb, sizeof(nb), NULL, NULL);
        if (pidx) {
            int32_t idx = -1; memcpy(&idx, (void *)(uintptr_t)(el + (uint32_t)pi->offset + (uint32_t)pidx->offset), 4);
            if (idx != -1 && idx != 0) { size_t l = strlen(nb); snprintf(nb + l, sizeof(nb) - l, "@%d", idx); }
        }
        uint32_t name_id = asset_id(ASSET_NAME, nb);
        uint64_t va = el + (uint32_t)pv->offset;
        if (mode == 0) {
            float v = 0; if (pv->type == PT_FLOAT) memcpy(&v, (void *)(uintptr_t)va, 4); else if (pv->type == PT_DOUBLE) { double dd; memcpy(&dd, (void *)(uintptr_t)va, 8); v = (float)dd; }
            TmwScalarParam sp = { name_id, v }; b_put(out, &sp, sizeof(sp)); n++;
        } else if (mode == 1) {
            float rgba[4] = {0, 0, 0, 0};
            if (pv->type == PT_STRUCT) { uint64_t ps = struct_of(pv); (void)ps; memcpy(rgba, (void *)(uintptr_t)va, 16); }
            TmwVectorParam vp; memset(&vp, 0, sizeof(vp)); vp.name_id = name_id; memcpy(vp.rgba, rgba, 16); b_put(out, &vp, sizeof(vp)); n++;
        } else {
            uint64_t tex = 0; if (pv->type == PT_OBJ) memcpy(&tex, (void *)(uintptr_t)va, 8);
            char tp[1024] = ""; if (tex) obj_path_str(tex, tp, sizeof(tp));
            TmwTexParam tpar = { name_id, asset_id(ASSET_TEXTURE, tp) }; b_put(out, &tpar, sizeof(tpar)); n++;
        }
    }
    *count_out = (uint16_t)n;
    (void)mid_obj;
}

/* ------------------------------------------------------------------ snapshot */
struct SnapStats { int comps, skinned, niagara, cascade, lights, decals, widgets, mids, levels, env, ism, caps, alive, xforms, skels, emitted_env; };

static void emit_mid_params(uint64_t mid_obj, uint32_t sec_type, Buf *out) {
    /* header + scalars + vectors + textures */
    Buf sb = {0}, vb = {0}, tb = {0}; uint16_t ns = 0, nv = 0, nt = 0;
    emit_named_array(obj_prop(mid_obj, "ScalarParameterValues"), mid_obj, &ns, &sb, 0, mid_obj);
    emit_named_array(obj_prop(mid_obj, "VectorParameterValues"), mid_obj, &nv, &vb, 1, mid_obj);
    emit_named_array(obj_prop(mid_obj, "TextureParameterValues"), mid_obj, &nt, &tb, 2, mid_obj);
    (void)sec_type;
    TmwMatParamsHeader h; memset(&h, 0, sizeof(h));
    uint64_t par = p_obj(mid_obj, "Parent");
    if (sec_type == SEC_MIDS) { h.id = mid_id_of(mid_obj); h.parent_asset_id = mat_ref(par); }
    else { char p[1024]; obj_path_str(mid_obj, p, sizeof(p)); h.id = asset_id(ASSET_MPC, p); h.parent_asset_id = 0; }
    h.scalar_count = ns; h.vector_count = nv; h.tex_count = nt;
    b_put(out, &h, sizeof(h));
    if (sb.n) { b_put(out, sb.p, sb.n); b_pad8(out); }
    if (vb.n) { b_put(out, vb.p, vb.n); b_pad8(out); }
    if (tb.n) { b_put(out, tb.p, tb.n); b_pad8(out); }
    free(sb.p); free(vb.p); free(tb.p);
}

static int env_add_prop(Buf *rec, uint64_t o, const char *prefix, const char *name, int name_is_asset) {
    /* generic typed property emission: F32, BOOL, INT, VEC3/VEC4 (from struct), NAME(asset) */
    const TProp *tp = obj_prop(o, name); if (!tp) return 0;
    TmwEnvProp ep; memset(&ep, 0, sizeof(ep));
    char full[256]; snprintf(full, sizeof(full), "%s%s", prefix, name);
    ep.name_id = asset_id(ASSET_NAME, full);
    uint64_t a = o + (uint32_t)tp->offset;
    switch (tp->type) {
        case PT_BOOL: ep.value_type = TMW_VAL_BOOL; ep.v[0] = p_bool(o, name, 0) ? 1.0f : 0.0f; break;
        case PT_FLOAT: ep.value_type = TMW_VAL_F32; memcpy(&ep.v[0], (void *)(uintptr_t)a, 4); break;
        case PT_DOUBLE: ep.value_type = TMW_VAL_F32; { double dd; memcpy(&dd, (void *)(uintptr_t)a, 8); ep.v[0] = (float)dd; } break;
        case PT_INT: case PT_UINT: ep.value_type = TMW_VAL_I32; { int32_t iv; memcpy(&iv, (void *)(uintptr_t)a, 4); ep.v[0] = (float)iv; } break;
        case PT_BYTE: case PT_ENUM: ep.value_type = TMW_VAL_I32; { uint8_t bv = 0; memcpy(&bv, (void *)(uintptr_t)a, tp->size == 1 ? 1 : 4); ep.v[0] = (float)bv; } break;
        case PT_STRUCT: {
            /* classify by struct name: LinearColor (4f), Color (4 bytes), Vector/Vector4/Quat (doubles) */
            uint64_t so = struct_of(tp); if (!so) return 0;
            char sn[128]; fname_str(so + 0x18, sn, sizeof(sn), NULL, NULL);
            if (!strcmp(sn, "LinearColor")) { ep.value_type = TMW_VAL_COLOR; memcpy(ep.v, (void *)(uintptr_t)a, 16); }
            else if (!strcmp(sn, "Color")) { ep.value_type = TMW_VAL_COLOR; uint8_t c[4]; memcpy(c, (void *)(uintptr_t)a, 4); ep.v[0] = c[2] / 255.f; ep.v[1] = c[1] / 255.f; ep.v[2] = c[0] / 255.f; ep.v[3] = c[3] / 255.f; }
            else if (!strcmp(sn, "Vector") || !strcmp(sn, "Vector4") || !strcmp(sn, "Quat") || !strcmp(sn, "Plane")) {
                double dv[4] = {0, 0, 0, 0}; memcpy(dv, (void *)(uintptr_t)a, (!strcmp(sn, "Vector")) ? 24 : 32);
                ep.value_type = (!strcmp(sn, "Vector")) ? TMW_VAL_VEC3 : TMW_VAL_VEC4;
                for (int k = 0; k < 4; k++) ep.v[k] = (float)dv[k];
            } else return 0;
            break;
        }
        case PT_OBJ: { uint64_t po = p_obj(o, name); char pp[1024] = ""; if (po) obj_path_str(po, pp, sizeof(pp)); ep.value_type = TMW_VAL_STR; uint32_t id = asset_id(name_is_asset ? ASSET_MATERIAL : ASSET_NAME, pp); memcpy(&ep.v[0], &id, 4); break; }
        case PT_NAME: { char nb[512]; p_name(o, name, nb, sizeof(nb)); ep.value_type = TMW_VAL_STR; uint32_t id = asset_id(ASSET_NAME, nb); memcpy(&ep.v[0], &id, 4); break; }
        default: return 0;
    }
    b_put(rec, &ep, sizeof(ep));
    return 1;
}

static const char *const FOG_FIELDS[] = { "FogDensity", "FogHeightFalloff", "FogInscatteringLuminance", "FogMaxOpacity", "StartDistance",
    "FogCutoffDistance", "DirectionalInscatteringExponent", "DirectionalInscatteringStartDistance", "DirectionalInscatteringLuminance",
    "bEnableVolumetricFog", "VolumetricFogScatteringDistribution", "VolumetricFogAlbedo", "VolumetricFogEmissive",
    "VolumetricFogExtinctionScale", "VolumetricFogDistance", "VolumetricFogStartDistance", "VolumetricFogNearFadeInDistance", NULL };
static const char *const SKY_FIELDS[] = { "Intensity", "LightColor", "SourceType", "Cubemap", "SourceCubemapAngle", "CubemapResolution",
    "SkyDistanceThreshold", "bLowerHemisphereIsBlack", "LowerHemisphereColor", "OcclusionMaxDistance", "Contrast", "OcclusionExponent",
    "MinOcclusion", "OcclusionTint", "VolumetricScatteringIntensity", "IndirectLightingIntensity", "bRealTimeCapture", NULL };
static const char *const PPV_FIELDS[] = { "bEnabled", "Priority", "BlendRadius", "BlendWeight", "bUnbound", NULL };

static uint32_t st_env_props;
static void emit_env_record(Buf *out, uint64_t o, const char **fields, int asset_objs) {
    Buf rec = {0};
    TmwEnvRecord h; memset(&h, 0, sizeof(h)); h.entity_id = ent_id_of(o);
    char cn[256]; strcpy(cn, class_name_of_obj(o)); h.class_name_id = asset_id(ASSET_CLASS, cn);
    h.prop_count = 0;
    b_put(&rec, &h, sizeof(h));
    size_t start = rec.n;
    for (int i = 0; fields && fields[i]; i++) {
        if (env_add_prop(&rec, o, "", fields[i], asset_objs)) st_env_props++;
    }
    h.prop_count = (uint32_t)((rec.n - start) / sizeof(TmwEnvProp));
    memcpy(rec.p, &h, sizeof(h));
    { uint64_t he = fnv1a(rec.p, rec.n, 1469598103934665603ull); EntEnt *ee = ent_of(o);
      if (g_keyframe || !ee || he != ee->h_env) {
          if (ee) ee->h_env = he;
          b_put(out, rec.p, rec.n); b_pad8(out);
          g_sec_cnt[SEC_ENV_STATE]++;
      } }
    free(rec.p);
}

static int64_t g_snap_seq;
volatile uint32_t g_snap_i;   /* debug: current object index during the snapshot walk */
volatile uint32_t g_snap_stage;
static double g_stg_ms[32]; static LARGE_INTEGER g_stg_t; static int g_stg_on; static double g_qpf = 0.0;
static int g_stg_env = 0;   /* TMW_STAGES=1 enables the per-stage timers: on the Quest each QPC costs ~200 ns under Wine/FEX, the ~25k STG calls per snapshot cost ~5 ms */
static int g_log_snap, g_log_all;   /* snapshot summary lines: first 10, every 100th, keyframes, check runs; TMW_SNAP_LOG=1 = every snapshot */
#define STG(x) do { if (g_stg_on) { LARGE_INTEGER _n; QueryPerformanceCounter(&_n); if (!g_qpf) { LARGE_INTEGER _f; QueryPerformanceFrequency(&_f); g_qpf = (double)_f.QuadPart; } g_stg_ms[g_snap_stage & 31] += 1000.0 * (double)(_n.QuadPart - g_stg_t.QuadPart) / g_qpf; g_stg_t = _n; } g_snap_stage = (x); } while (0)

/* ---- world clock + FX age tracking ---- */
static uint64_t g_snap_world;      /* persistent UWorld, set by the exporter when found (patched mode) */
static int g_wtoff = -1;           /* byte offset of UWorld::TimeSeconds (layout signature, see scripts/pc/worldtime.py) */
static double world_time_s(void) {
    if (!g_snap_world) return 0.0;
    if (g_wtoff < 0) {
        uint8_t raw[0x4000]; size_t n = 0;
        for (size_t off = 0; off < sizeof(raw); off += 8) { uint64_t q; if (!rd_mem(g_snap_world + off, &q, 8)) break; memcpy(raw + off, &q, 8); n = off + 8; }
        for (size_t o = 0; o + 48 <= n; o += 8) {
            double a, b, c, d; float f0, f1;
            memcpy(&a, raw + o, 8); memcpy(&b, raw + o + 8, 8); memcpy(&c, raw + o + 16, 8); memcpy(&d, raw + o + 24, 8);
            memcpy(&f0, raw + o + 32, 4); memcpy(&f1, raw + o + 36, 4);
            if (!(a > 0.25 && a < 1e8)) continue;
            /* TimeSeconds == UnpausedTimeSeconds; RealTimeSeconds == AudioTimeSeconds (runs ahead: ~7% normal, much more in patched mode); f0 == f1 == delta */
            if (fabs(a - b) > 0.5 || fabs(c - d) > 0.5) continue;
            if (fabs(f0 - f1) > 0.001f + 0.05f * f0) continue;
            if (!(f0 > 1e-5f && f0 < 2.0f && f1 >= 0.0f && f1 < 2.0f)) continue;
            if (o >= 8) { double pv; memcpy(&pv, raw + o - 8, 8); if (pv > 0.25 && pv < 1e8 && fabs(pv - a) < 0.5) continue; }
            g_wtoff = (int)o; break;
        }
        if (g_wtoff < 0) { static int once; if (!once) { once = 1; logf_("world_time: TimeSeconds signature not found (will retry)"); } return 0.0; }
        logf_("world_time: TimeSeconds at UWorld+0x%x", g_wtoff);
    }
    if (g_wtoff < 0) return 0.0;
    double ts = 0; if (!rd_mem(g_snap_world + (uint64_t)g_wtoff, &ts, 8)) return 0.0;
    return ts;
}
typedef struct FxTrack { uint32_t eid, epoch; double t_on; uint8_t active; } FxTrack;
static FxTrack g_fxt[2048]; static int g_nfxt;
static FxTrack *fx_track(uint32_t eid) {
    for (int i = 0; i < g_nfxt; i++) if (g_fxt[i].eid == eid) return &g_fxt[i];
    if (g_nfxt >= 2048) return NULL;
    FxTrack *e = &g_fxt[g_nfxt++]; memset(e, 0, sizeof(*e)); e->eid = eid; return e;
}
/* Age of a Niagara/Cascade component: not a reflected property, so it is measured as world time since the component
 * was last seen starting (inactive->active or first sighting); reset_epoch counts restarts. */
static float fx_age_s(uint32_t eid, int active, double now, uint32_t *epoch_out) {
    FxTrack *e = fx_track(eid); if (!e) { *epoch_out = 0; return 0.0f; }
    if (active) {
        if (!e->active) { e->active = 1; if (e->t_on > 0) e->epoch++; e->t_on = now ? now : 0.0; }
        *epoch_out = e->epoch;
        if (!now || !e->t_on) return 0.0f;
        return (float)(now - e->t_on);
    }
    e->active = 0; *epoch_out = e->epoch; return 0.0f;
}

/* ---- class -> hot is_a bitmask cache (the per-object class checks were the bulk of the delta frame time) ---- */
enum { CI_SCENE = 1, CI_PRIM = 2, CI_SKINNED = 4, CI_STATICMESH = 8, CI_ISM = 16, CI_LIGHTBASE = 32, CI_NIAGARA = 64, CI_CASCADE = 128, CI_DECAL = 256, CI_CAPTURE = 512, CI_WIDGETCOMP = 1024, CI_MID = 2048, CI_MPC = 4096, CI_PPV = 8192, CI_PCM = 16384, CI_LSTREAM = 32768, CI_WIDGET = 65536, CI_ACTOR = 131072,
       CI_LEVEL = 262144, CI_FOG = 524288, CI_SKY = 1048576, CI_DIRLIGHT = 2097152, CI_SPOTLIGHT = 4194304, CI_RECTLIGHT = 8388608 };
struct ClsExtra { const TProp *p[CP_COUNT]; };
static struct { uint64_t cls, mask; const char *name; struct ClsExtra *x; } *g_ci; static uint32_t g_ci_cap, g_ci_n;
static uint64_t cls_info_n(uint64_t cls, const char **name_out, const TProp *const **props_out) {
    if (!g_ci_cap) { g_ci_cap = 2048; g_ci = (void *)calloc(g_ci_cap, sizeof(*g_ci)); }
    uint32_t m = g_ci_cap - 1, p = (uint32_t)(((cls >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & m;
    while (g_ci[p].cls) { if (g_ci[p].cls == cls) { if (name_out) *name_out = g_ci[p].name; if (props_out) *props_out = g_ci[p].x->p; return g_ci[p].mask; } p = (p + 1) & m; }
    if ((g_ci_n + 1) * 10 > g_ci_cap * 6) {
        uint32_t nc = g_ci_cap * 2; void *n2 = calloc(nc, sizeof(*g_ci));
        for (uint32_t i = 0; i < g_ci_cap; i++) if (g_ci[i].cls) { uint32_t q = (uint32_t)(((g_ci[i].cls >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & (nc - 1); while (((typeof(*g_ci) *)n2)[q].cls) q = (q + 1) & (nc - 1); ((typeof(*g_ci) *)n2)[q] = g_ci[i]; }
        free(g_ci); g_ci = (typeof(*g_ci) *)n2; g_ci_cap = nc;
        m = nc - 1; p = (uint32_t)(((cls >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & m; while (g_ci[p].cls) p = (p + 1) & m;
    }
    uint64_t mm = 0;
    const char *nm = cls_name_c(cls);   /* per-class type bits for the walk loop (was strcmp / is_a chain walks per object) */
    { if (!strcmp(nm, "MaterialInstanceDynamic")) mm |= CI_MID;
      if (!strcmp(nm, "MaterialParameterCollection")) mm |= CI_MPC;
      if (class_chain_has(cls, "PostProcessVolume", 64)) mm |= CI_PPV;
      if (class_chain_has(cls, "PlayerCameraManager", 64)) mm |= CI_PCM;
      if (class_chain_has(cls, "LevelStreaming", 64)) mm |= CI_LSTREAM;
      if (class_chain_has(cls, "UserWidget", 64)) mm |= CI_WIDGET;
      if (class_chain_has(cls, "Actor", 64)) mm |= CI_ACTOR;
      if (!strcmp(nm, "Level")) mm |= CI_LEVEL;
      if (class_chain_has(cls, "ExponentialHeightFogComponent", 64)) mm |= CI_FOG;
      if (class_chain_has(cls, "SkyLightComponent", 64)) mm |= CI_SKY;
      if (class_chain_has(cls, "DirectionalLightComponent", 64)) mm |= CI_DIRLIGHT;
      if (class_chain_has(cls, "SpotLightComponent", 64)) mm |= CI_SPOTLIGHT;
      if (class_chain_has(cls, "RectLightComponent", 64)) mm |= CI_RECTLIGHT; }
    if (class_chain_has(cls, "SceneComponent", 64)) {
        mm |= CI_SCENE;
        if (class_chain_has(cls, "PrimitiveComponent", 64)) mm |= CI_PRIM;
        if (class_chain_has(cls, "SkinnedMeshComponent", 64)) mm |= CI_SKINNED;
        if (class_chain_has(cls, "StaticMeshComponent", 64)) mm |= CI_STATICMESH;
        if (class_chain_has(cls, "InstancedStaticMeshComponent", 64)) mm |= CI_ISM;
        if (class_chain_has(cls, "LightComponentBase", 64)) mm |= CI_LIGHTBASE;
        if (class_chain_has(cls, "NiagaraComponent", 64)) mm |= CI_NIAGARA;
        if (class_chain_has(cls, "ParticleSystemComponent", 64)) mm |= CI_CASCADE;
        if (class_chain_has(cls, "DecalComponent", 64)) mm |= CI_DECAL;
        if (class_chain_has(cls, "SceneCaptureComponent", 64)) mm |= CI_CAPTURE;
        if (class_chain_has(cls, "WidgetComponent", 64)) mm |= CI_WIDGETCOMP;
    }
    { struct ClsExtra *xe = (struct ClsExtra *)calloc(1, sizeof(*xe));
      for (int k = 0; k < CP_COUNT; k++) xe->p[k] = find_prop_slow(cls, g_cp_names[k]);
      g_ci[p].cls = cls; g_ci[p].mask = mm; g_ci[p].name = nm; g_ci[p].x = xe; g_ci_n++;
      if (props_out) *props_out = xe->p; }
    if (name_out) *name_out = nm;
    return mm;
}
static uint64_t cls_info(uint64_t cls) { return cls_info_n(cls, NULL, NULL); }

/* ---- hot path (Stage 2): world -> Levels -> ULevel::Actors + cached component set, instead of all UObjects ----
 * UWorld::Levels is a reflected TArray<ULevel*>; ULevel::Actors is a plain TArray<AActor*> whose offset is found
 * once by signature (entries are objects with outer == level). Actor components: reflected TArray props
 * (InstanceComponents / BlueprintCreatedComponents) give the per-actor quick set, and a component cache (all
 * SceneComponents from a GUObjectArray scan, refreshed every 120 frames / when the actor set changes / on a
 * keyframe) supplies the rest (native components live only in the non-reflected TSet OwnedComponents). Cached
 * components are kept only while they validate and their outer actor is in this frame's level actor lists.
 * Widgets / LevelStreaming / MPCs are not in level actor lists: cached pointer list from the same periodic scan.
 * Any failure falls back to the old GUObjectArray walk. */
static uint64_t *g_walk; static size_t g_walk_n, g_walk_cap;
static int32_t *g_walk_eidx; static size_t g_walk_eidx_n;   /* entity index per walk slot (previous snapshot), validated against g_ents[idx].obj */
static uint64_t *g_whash; static size_t g_whash_cap; static uint32_t *g_whash_used; static size_t g_whash_nused;
static int g_lvl_actors_off = -1;
static int g_act_prop_n; static int g_act_prop_off[4];
static int g_act_props_probed;
static uint64_t *g_ccache; static size_t g_ccache_n, g_ccache_cap; static uint32_t g_ccache_frame; static int g_ccache_init;
static uint64_t g_slow[4096]; static size_t g_slow_n; static uint32_t g_slow_frame;
static uint64_t g_actor_sig; static int g_walk_fallback; static int g_walk_logged;
static uint32_t g_walk_actors, g_walk_comps, g_walk_cached;

static void walk_push(uint64_t o) {
    if (g_walk_n == g_walk_cap) { size_t oc = g_walk_cap; g_walk_cap = g_walk_cap ? g_walk_cap * 2 : 8192; g_walk = (uint64_t *)realloc(g_walk, g_walk_cap * 8);
        g_walk_eidx = (int32_t *)realloc(g_walk_eidx, g_walk_cap * 4); memset(g_walk_eidx + oc, 0xFF, (g_walk_cap - oc) * 4); }
    g_walk[g_walk_n++] = o;
}
static size_t whash_pos(uint64_t o) { return (size_t)(((o >> 4) * 0x9E3779B97F4A7C15ull) >> 33); }
static int whash_has(uint64_t o) {
    if (!g_whash) return 0;
    size_t m = g_whash_cap - 1, p = whash_pos(o) & m;
    while (g_whash[p]) { if (g_whash[p] == o) return 1; p = (p + 1) & m; }
    return 0;
}
static int whash_add(uint64_t o) {   /* 1 = already there */
    if (!g_whash) { g_whash_cap = 65536; g_whash = (uint64_t *)calloc(g_whash_cap, 8); g_whash_used = (uint32_t *)malloc(g_whash_cap * 4); }
    size_t m = g_whash_cap - 1, p = whash_pos(o) & m;
    while (g_whash[p]) { if (g_whash[p] == o) return 1; p = (p + 1) & m; }
    g_whash[p] = o; g_whash_used[g_whash_nused++] = (uint32_t)p; return 0;
}
static void walk_push_dedup(uint64_t o) { if (!whash_add(o)) walk_push(o); }
static int vobj_m(uint64_t p, uint64_t mask) {   /* valid object; mask = CI_* bits that its class must have (0 = any) */
    if (!p || (p & 7) || !valid_addr(p)) return 0;
    if (obj_flags(p) & 0x30) return 0;
    uint64_t c = obj_class(p); if (!c || !valid_addr(c)) return 0;
    if (mask && !(cls_info(c) & mask)) return 0;
    return 1;
}
static int discover_level_actors(uint64_t level) {
    for (uint32_t off = 0; off + 16 <= 0x800; off += 8) {
        uint64_t p = 0; int32_t n = 0, mx = 0;
        if (!rd_mem(level + off, &p, 8)) break;
        if (!rd_mem(level + off + 8, &n, 4)) break;
        if (!rd_mem(level + off + 12, &mx, 4)) break;
        if (n <= 0 || n > 20000 || mx < n || mx > 40000) continue;
        if (!valid_addr(p) || !rd_ok(p, (size_t)n * 8)) continue;
        int ok = 1;
        for (int k = 0; k < n; k++) {
            uint64_t a = 0; memcpy(&a, (void *)(uintptr_t)(p + (uint64_t)k * 8), 8);
            if (!vobj_m(a, CI_ACTOR) || obj_outer(a) != level) { ok = 0; break; }
        }
        if (ok) return (int)off;
    }
    return -1;
}
static void push_array(uint64_t base, uint32_t off) {
    uint64_t p = 0; int32_t n = 0;
    if (!rd_mem(base + off, &p, 8)) return;
    if (!rd_mem(base + off + 8, &n, 4)) return;
    if (!p || n <= 0 || n > 4096 || !rd_ok(p, (size_t)n * 8)) return;
    for (int k = 0; k < n; k++) {
        uint64_t x = 0; memcpy(&x, (void *)(uintptr_t)(p + (uint64_t)k * 8), 8);
        if (vobj_m(x, 0)) { walk_push_dedup(x); g_walk_comps++; }
    }
}
static void actor_components(uint64_t a) {
    if (!g_act_props_probed) {
        g_act_props_probed = 1; g_act_prop_n = 0;
        const char *names[2] = { "InstanceComponents", "BlueprintCreatedComponents" };
        for (int k = 0; k < 2; k++) { const TProp *tp = obj_prop(a, names[k]); if (tp && tp->type == PT_ARRAY) g_act_prop_off[g_act_prop_n++] = (int)(uint32_t)tp->offset; }
        logf_("walk: actor component array props: %d (offsets %x %x)", g_act_prop_n, g_act_prop_n > 0 ? (unsigned)g_act_prop_off[0] : 0, g_act_prop_n > 1 ? (unsigned)g_act_prop_off[1] : 0);
    }
    for (int k = 0; k < g_act_prop_n; k++) push_array(a, (uint32_t)g_act_prop_off[k]);
}
/* periodic GUObjectArray scan: all SceneComponents (cache) + widgets / level streaming / MPCs (slow list) */
static void comp_cache_refresh(void) {
    g_ccache_n = 0; g_slow_n = 0; g_ccache_frame = g_frame_ctr; g_ccache_init = 1;
    rd_rebuild();   /* object memory was freed/allocated since the last scan (level streaming, loading): re-query readable ranges (5 ms PC) */
    uint32_t num = obj_num_now(); if (num > (uint32_t)g_max_elements) num = (uint32_t)g_max_elements;
    for (uint32_t i = 0; i < num; i++) {
        uint64_t o = obj_at(i); if (!o || (obj_flags(o) & 0x30)) continue;
        uint64_t c = obj_class(o); if (!c) continue;
        uint64_t m = cls_info(c);   /* cached per class pointer (was obj_name() + class-chain strcmp walks for all ~67k objects: 41 ms PC / 149 ms Quest) */
        if (m & (CI_MPC | CI_MID | CI_WIDGET | CI_LSTREAM)) { if (g_slow_n < 4096) g_slow[g_slow_n++] = o; continue; }
        if (m & CI_SCENE) {
            if (g_ccache_n == g_ccache_cap) { g_ccache_cap = g_ccache_cap ? g_ccache_cap * 2 : 8192; g_ccache = (uint64_t *)realloc(g_ccache, g_ccache_cap * 8); }
            g_ccache[g_ccache_n++] = o;
        }
    }
}
static void walk_build(void) {
    g_walk_n = 0; g_walk_actors = g_walk_comps = g_walk_cached = 0;
    for (size_t i = 0; i < g_whash_nused; i++) g_whash[g_whash_used[i]] = 0;   /* clear only the slots used last snapshot (was a 512 KB memset every snapshot) */
    g_whash_nused = 0;
    uint64_t w = g_snap_world;
    int from_obj = 1;
    uint64_t sig = 1469598103934665603ull;
    if (w && !g_walk_fallback) {
        const TProp *lv = obj_prop(w, "Levels");
        if (lv && lv->type == PT_ARRAY) {
            uint64_t lp = 0; int32_t ln = 0;
            memcpy(&lp, (void *)(uintptr_t)(w + (uint32_t)lv->offset), 8); memcpy(&ln, (void *)(uintptr_t)(w + (uint32_t)lv->offset + 8), 4);
            if (lp && ln > 0 && ln <= 4096 && rd_ok(lp, (size_t)ln * 8)) {
                from_obj = 0;
                for (int li = 0; li < ln; li++) {
                    uint64_t level = 0; memcpy(&level, (void *)(uintptr_t)(lp + (uint64_t)li * 8), 8);
                    if (!vobj_m(level, CI_LEVEL)) continue;
                    if (g_lvl_actors_off < 0) { g_lvl_actors_off = discover_level_actors(level); if (!g_walk_logged) logf_("walk: ULevel::Actors offset = 0x%x", g_lvl_actors_off); }
                    if (g_lvl_actors_off < 0) { from_obj = 1; break; }
                    uint64_t ap = 0; int32_t an = 0;
                    if (!rd_mem(level + (uint32_t)g_lvl_actors_off, &ap, 8)) continue;
                    if (!rd_mem(level + (uint32_t)g_lvl_actors_off + 8, &an, 4)) continue;
                    if (!ap || an < 0 || an > 20000 || (an && !rd_ok(ap, (size_t)an * 8))) continue;
                    for (int ai = 0; ai < an; ai++) {
                        uint64_t a = 0; memcpy(&a, (void *)(uintptr_t)(ap + (uint64_t)ai * 8), 8);
                        if (!vobj_m(a, CI_ACTOR)) continue;
                        walk_push_dedup(a); g_walk_actors++;
                        sig = (sig ^ a) * 1099511628211ull;
                        actor_components(a);
                    }
                }
            }
        }
    }
    if (from_obj) {   /* fallback: every UObject (the Stage 1b behaviour) */
        if (!g_walk_logged) logf_("walk: GUObjectArray fallback (world=%llx)", (unsigned long long)w);
        uint32_t num = obj_num_now(); if (num > (uint32_t)g_max_elements) num = (uint32_t)g_max_elements;
        for (uint32_t i = 0; i < num; i++) { uint64_t o = obj_at(i); if (o) walk_push(o); }
    } else {
        if (!g_ccache_init || g_frame_ctr - g_ccache_frame >= 120 || sig != g_actor_sig || g_keyframe) comp_cache_refresh();
        g_actor_sig = sig;
        for (size_t i = 0; i < g_ccache_n; i++) {
            uint64_t c = g_ccache[i];
            if (!rd_ok(c, 0x28)) continue;   /* one range check for flags/class/outer of the object header */
            uint32_t fl = 0; memcpy(&fl, (void *)(uintptr_t)(c + 0x08), 4); if (fl & 0x30) continue;
            uint64_t cls = 0, ob = 0;
            memcpy(&cls, (void *)(uintptr_t)(c + 0x10), 8); memcpy(&ob, (void *)(uintptr_t)(c + 0x20), 8);
            if (!cls || !valid_addr(cls) || !(cls_info(cls) & CI_SCENE)) continue;
            if (!ob || !rd_ok(ob, 1)) continue;  /* same outer-validity rule as the Stage 1b walk */
            if (!whash_add(c)) { walk_push(c); g_walk_cached++; }   /* one hash probe (was whash_has + whash_add) */
        }
        for (size_t i = 0; i < g_slow_n; i++) { uint64_t o = g_slow[i]; if (vobj_m(o, 0)) walk_push_dedup(o); }
    }
    g_walk_eidx_n = g_walk_n;
    if (!g_walk_logged) { g_walk_logged = 1; logf_("walk: list %u objects (%s) actors=%u props_comps=%u cached_comps=%u slow=%u ccache=%u", (unsigned)g_walk_n, from_obj ? "objects" : "world walk", g_walk_actors, g_walk_comps, g_walk_cached, (unsigned)g_slow_n, (unsigned)g_ccache_n); }
    { static int diffdone; if (!diffdone && !from_obj && getenv("TMW_WALK_DIFF")) { diffdone = 1;
        uint32_t num = obj_num_now(); if (num > (uint32_t)g_max_elements) num = (uint32_t)g_max_elements;
        int omitted = 0, shown = 0;
        for (uint32_t i = 0; i < num; i++) { uint64_t o = obj_at(i); if (!o || (obj_flags(o) & 0x30)) continue; uint64_t c = obj_class(o); if (!c || !class_chain_has(c, "SceneComponent", 64)) continue;
            if (whash_has(o)) continue; omitted++;
            if (shown < 14) { shown++; uint64_t ob = obj_outer(o);
                logf_("walk diff: %s obj=%llx outer=%llx outercls=%s outerflags=%x", obj_name(c), (unsigned long long)o, (unsigned long long)ob, (ob && valid_addr(ob) && obj_class(ob)) ? obj_name(obj_class(ob)) : "?", (ob && valid_addr(ob)) ? obj_flags(ob) : 0); } }
        logf_("walk diff: omitted SceneComponents = %d", omitted); } }
}

/* ---- feedback channel (Godot -> UE): file on PC (TMW_FEEDBACK_FILE), shared memory on device ---- */
static wchar_t g_fb_path[520];
static uint8_t *g_fb_raw; static size_t g_fb_raw_cap;
static struct {
    int have; uint32_t flags; uint64_t ack; uint32_t nvis, nsh;
    uint32_t vis[8192], sh[4096];
    float axes[8]; uint64_t buttons;
    uint64_t last_size, last_time;
} g_fb;
static int g_fb_req_keyframe;        /* REQ_KEYFRAME: next snapshot is a keyframe */
static uint64_t g_fb_last_sent;      /* frame id of the last snapshot sent (lockstep token) */
static int g_fb_lockstep;            /* feedback uses ack_frame_id != 0 */
static int g_fb_logged;
static HANDLE g_fbshm_h; static volatile uint32_t *g_fbshm;   /* optional shared-memory feedback (device) */
static uint32_t g_fbshm_seq;

static void feedback_set_path(const wchar_t *p) { wcsncpy(g_fb_path, p, 519); g_fb_path[519] = 0; }

/* ---- XR bridge shm: feedback XR state (Godot OpenXR session) -> tmwxr.dll in the same process ---- */
static HANDLE g_xrb_map; static TmwXrBridgeState *g_xrb; static int g_xrb_tried; static uint32_t g_xrb_haptic_seen;
static void xrb_open(void) {
    if (g_xrb_tried) return; g_xrb_tried = 1;
    g_xrb_map = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, TMW_XRB_NAME);
    if (!g_xrb_map) { logf_("xr bridge: CreateFileMapping failed (%lu)", (unsigned long)GetLastError()); return; }
    g_xrb = (TmwXrBridgeState *)MapViewOfFile(g_xrb_map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if (!g_xrb) { logf_("xr bridge: MapViewOfFile failed"); return; }
    memset(g_xrb, 0, sizeof(*g_xrb));
    g_xrb->magic = TMW_XRB_MAGIC; g_xrb->version = TMW_XRB_VERSION;
    logf_("xr bridge: shm %s ready", TMW_XRB_NAME);
}
static void xrb_from_feedback(const TmwFeedbackPacket *p) {
    xrb_open();
    if (!g_xrb) return;
    uint32_t tr = 0;
    int hl = (p->eyes[0].pos[0] != 0 || p->eyes[0].pos[1] != 0 || p->eyes[0].pos[2] != 0 || p->eyes[0].quat[3] != 0);
    if (hl) tr |= 1;
    g_xrb->head.pos[0] = p->eyes[0].pos[0]; g_xrb->head.pos[1] = p->eyes[0].pos[1]; g_xrb->head.pos[2] = p->eyes[0].pos[2];
    memcpy(g_xrb->head.quat, p->eyes[0].quat, 16);
    for (int k = 0; k < 2; k++) {
        memcpy(g_xrb->eye[k].pos, p->eyes[k].pos, 24);
        memcpy(g_xrb->eye[k].quat, p->eyes[k].quat, 16);
    }
    memcpy(g_xrb->fov_lrud, p->eyes[0].fov_lrud, 16); g_xrb->near_z = p->eyes[0].near_z;
    g_xrb->viewport_w = p->viewport_w; g_xrb->viewport_h = p->viewport_h;
    for (int i = 0; i < 2; i++) {
        memcpy(g_xrb->hand_aim[i].pos, p->hand_aim_pos[i], 24); memcpy(g_xrb->hand_aim[i].quat, p->hand_aim_quat[i], 16);
        memcpy(g_xrb->hand_grip[i].pos, p->hand_grip_pos[i], 24); memcpy(g_xrb->hand_grip[i].quat, p->hand_grip_quat[i], 16);
        int ha = (p->hand_aim_pos[i][0] != 0 || p->hand_aim_pos[i][1] != 0 || p->hand_aim_pos[i][2] != 0 || p->hand_aim_quat[i][3] != 0);
        if (ha) tr |= (uint32_t)(2u << i);
    }
    g_xrb->tracking = tr;
    g_xrb->button_mask = p->button_mask;
    memcpy(g_xrb->axes, p->axes, sizeof(g_xrb->axes));
    InterlockedIncrement((volatile LONG *)&g_xrb->seq);
}
static uint32_t g_hap_pending; static TmwHaptics g_hap;
static void xrb_poll_haptics(void) {
    if (!g_xrb || g_xrb->magic != TMW_XRB_MAGIC) return;
    uint32_t hs = *(volatile uint32_t *)&g_xrb->haptic_seq;
    if (hs != g_xrb_haptic_seen) {
        g_xrb_haptic_seen = hs;
        logf_("xr bridge: haptic hand=%u amp=%.2f freq=%.1f dur=%.2f", g_xrb->haptic_hand, g_xrb->haptic_amp, g_xrb->haptic_freq_hz, g_xrb->haptic_dur_s);
        g_hap.hand = g_xrb->haptic_hand; g_hap.amplitude = g_xrb->haptic_amp; g_hap.frequency_hz = g_xrb->haptic_freq_hz; g_hap.duration_s = g_xrb->haptic_dur_s;
        g_hap_pending = 1;
    }
}
static void feedback_parse(const uint8_t *buf, size_t got) {
    if (got < sizeof(TmwFeedbackPacket)) return;
    const TmwFeedbackPacket *p = (const TmwFeedbackPacket *)buf;
    if (p->magic != TMW_FB_MAGIC) return;
    uint32_t nv = p->vis_count, ns = p->shadow_vis_count;
    if (nv > 8192) nv = 8192; if (ns > 4096) ns = 4096;
    size_t need = sizeof(TmwFeedbackPacket) + ((size_t)nv + (size_t)ns) * 4;
    if (got < need) return;
    g_fb.have = 1; g_fb.flags = p->flags; g_fb.ack = p->ack_frame_id;
    if (g_fb.ack) g_fb_lockstep = 1;
    g_fb.nvis = nv; g_fb.nsh = ns;
    const uint32_t *ids = (const uint32_t *)(buf + sizeof(TmwFeedbackPacket));
    memcpy(g_fb.vis, ids, (size_t)nv * 4); memcpy(g_fb.sh, ids + nv, (size_t)ns * 4);
    memcpy(g_fb.axes, p->axes, sizeof(g_fb.axes)); g_fb.buttons = p->button_mask;
    if (p->flags & TMW_FB_REQ_KEYFRAME) g_fb_req_keyframe = 1;
    xrb_from_feedback(p);
}
static void tcp_feedback_poll(void);
static void feedback_poll(void) {
    tcp_feedback_poll();
    xrb_poll_haptics();
    if (g_fb_path[0]) {
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (GetFileAttributesExW(g_fb_path, GetFileExInfoStandard, &fa)) {
            uint64_t sz = ((uint64_t)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
            uint64_t tm = ((uint64_t)fa.ftLastWriteTime.dwHighDateTime << 32) | fa.ftLastWriteTime.dwLowDateTime;
            if (!(sz == g_fb.last_size && tm == g_fb.last_time)) {
                g_fb.last_size = sz; g_fb.last_time = tm;
                if (sz >= sizeof(TmwFeedbackPacket) && sz <= (1u << 20)) {
                    if ((size_t)sz > g_fb_raw_cap) { g_fb_raw_cap = (size_t)sz + 4096; g_fb_raw = (uint8_t *)realloc(g_fb_raw, g_fb_raw_cap); }
                    HANDLE h = CreateFileW(g_fb_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
                    if (h != INVALID_HANDLE_VALUE) {
                        DWORD g2 = 0; BOOL ok = ReadFile(h, g_fb_raw, (DWORD)sz, &g2, NULL); CloseHandle(h);
                        if (ok && g2 >= sizeof(TmwFeedbackPacket)) { const TmwFeedbackPacket *pp = (const TmwFeedbackPacket *)g_fb_raw; logf_("fb read: got=%lu flags=%x vis=%u sh=%u", (unsigned long)g2, pp->flags, pp->vis_count, pp->shadow_vis_count); feedback_parse(g_fb_raw, g2); }
                    }
                }
            }
        }
    }
    if (g_fbshm) {   /* shared memory feedback: [u32 seq, u32 size, packet ...] */
        uint32_t seq = g_fbshm[0], sz = g_fbshm[1];
        if (seq != g_fbshm_seq && sz >= sizeof(TmwFeedbackPacket) && sz <= (2u << 20) && g_fbshm[2] == 0x46574D54u) {
            MemoryBarrier();
            feedback_parse((const uint8_t *)&g_fbshm[2], sz);
            MemoryBarrier();
            g_fbshm_seq = seq;
        }
        if (seq != g_fbshm_seq) { uint32_t seq2 = g_fbshm[0]; if (seq2 != g_fbshm_seq) feedback_parse((const uint8_t *)&g_fbshm[2], g_fbshm[1] < (2u << 20) ? g_fbshm[1] : 0); g_fbshm_seq = seq2; }
    }
}
static void feedback_open_shm(void) {   /* optional: Local\TMWFeedback (created by Godot), layout: u32 seq, u32 size, packet */
    wchar_t nm[128]; if (GetEnvironmentVariableW(L"TMW_FEEDBACK_SHM", nm, 128) <= 0 || !nm[0]) return;
    g_fbshm_h = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, nm);
    if (g_fbshm_h) g_fbshm = (volatile uint32_t *)MapViewOfFile(g_fbshm_h, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0);
}
static void feedback_wait_ack(void) {   /* lockstep: wait (bounded) until Godot finished the last frame sent */
    if (!g_fb_lockstep || !g_fb_last_sent) return;
    if (g_fb.ack >= g_fb_last_sent) return;
    uint64_t t0 = GetTickCount64();
    while (g_fb.ack < g_fb_last_sent) {
        feedback_poll();
        if (g_fb.ack >= g_fb_last_sent) break;
        if (GetTickCount64() - t0 > 40) break;
        Sleep(0);
    }
}
static int lrt_write(uint64_t o, float t, int with_onscreen) {
    const TProp *bp = obj_prop(o, "BoundsScale"); if (!bp) return 0;
    uint64_t a = o + (uint32_t)bp->offset + 4;   /* +4 LastSubmitTime, +8 LastRenderTime, +12 LastRenderTimeOnScreen */
    float tri[3] = { t, t, t };
    if (!rd_ok(a, with_onscreen ? 12 : 8)) return 0;
    memcpy((void *)(uintptr_t)a, tri, with_onscreen ? 12 : 8);
    return 1;
}
/* PreTick (patched mode): drawn lists -> LastRenderTime/OnScreen (the renderer writeback nullrhi_render lacks) */
static void feedback_apply(void) {
    if (!g_fb.have || !g_snap_world) return;
    double wts = world_time_s(); if (wts <= 0) return;
    float tt = (float)wts;
    int hit = 0, miss = 0, shit = 0, boot = 0;
    for (uint32_t i = 0; i < g_fb.nvis; i++) { EntEnt *e = ent_by_id(g_fb.vis[i]); if (!e) { miss++; continue; } if (lrt_write(e->obj, tt, 1)) hit++; }
    for (uint32_t i = 0; i < g_fb.nsh; i++) { EntEnt *e = ent_by_id(g_fb.sh[i]); if (!e) continue; if (lrt_write(e->obj, tt, 0)) shit++; }
    /* bootstrap: a newly spawned/streamed entity counts as visible for its first 2 frames */
    for (int i = 0; i < g_nents; i++) { EntEnt *e = &g_ents[i]; if (!e->obj) continue; if (g_frame_ctr - e->spawned_frame > 1) continue; if (lrt_write(e->obj, tt, 1)) boot++; }
    if (!g_fb_logged && (g_fb.nvis || g_fb.nsh || g_fb.flags)) {
        g_fb_logged = 1;
        logf_("feedback: vis=%u hit=%d miss=%d shadow=%u shit=%d boot=%d flags=%x ack=%llu buttons=%llx", g_fb.nvis, hit, miss, g_fb.nsh, shit, boot, g_fb.flags, (unsigned long long)g_fb.ack, (unsigned long long)g_fb.buttons);
    }
}
/* ViewLocationsRenderedLastFrame (UWorld+0x110, TArray<FVector>): the skipped viewport draw leaves it empty */
static int g_viewloc_logged;
static void viewloc_fill(const double loc[3]) {
    if (!g_snap_world) return;
    uint64_t data = 0; int32_t num = 0, mx = 0;
    if (!rd_mem(g_snap_world + 0x110, &data, 8)) return;
    if (!rd_mem(g_snap_world + 0x118, &num, 4)) return;
    if (!rd_mem(g_snap_world + 0x11c, &mx, 4)) return;
    if (!g_viewloc_logged) { g_viewloc_logged = 1; logf_("viewloc: data=%llx num=%d max=%d", (unsigned long long)data, num, mx); }
    if (!data || mx < 1 || !rd_ok(data, 24)) return;
    double v[3] = { loc[0], loc[1], loc[2] };
    memcpy((void *)(uintptr_t)data, v, 24);
    if (num < 1) { int32_t one = 1; memcpy((void *)(uintptr_t)(g_snap_world + 0x118), &one, 4); }
}

/* ---- shared-memory slot: [64-byte header][blob = same bytes as a .tmwsnap file] ----
 * header: +0 magic "TMWS", +4 version, +8 volatile state (1 writing, 2 ready), +16 frame_id, +24 seq, +32 blob_bytes, +40 total_bytes */
static HANDLE g_shm_h; static uint8_t *g_shm; static size_t g_shm_size;
static void shm_open(void) {
    wchar_t nm[128]; if (GetEnvironmentVariableW(L"TMW_SHM_NAME", nm, 128) <= 0) wcscpy(nm, L"Local\\TMWState");
    size_t want = 16u << 20;
    g_shm_h = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)want, nm);
    if (g_shm_h) { g_shm = (uint8_t *)MapViewOfFile(g_shm_h, FILE_MAP_ALL_ACCESS, 0, 0, want); g_shm_size = g_shm ? want : 0; }
    if (g_shm) { *(uint32_t *)(g_shm + 0) = TMW_MAGIC; *(uint32_t *)(g_shm + 4) = TMW_VERSION; *(volatile uint32_t *)(g_shm + 8) = 0; logf_("shm slot: %ls open (%u MB)", nm, (unsigned)(want >> 20)); }
    else logf_("shm slot: CreateFileMapping failed (%lu)", GetLastError());
}
static void shm_publish(const uint8_t *blob, size_t n, uint64_t frame_id) {
    if (!g_shm || n + 64 > g_shm_size) return;
    volatile uint32_t *st = (volatile uint32_t *)(g_shm + 8);
    *st = 1; MemoryBarrier();
    memcpy(g_shm + 64, blob, n);
    *(uint64_t *)(g_shm + 16) = frame_id; *(uint32_t *)(g_shm + 32) = (uint32_t)n; *(uint32_t *)(g_shm + 40) = (uint32_t)(64 + n);
    *(uint64_t *)(g_shm + 24) += 1;
    MemoryBarrier(); *st = 2;
}
/* ---- TCP loopback transport (Quest: Wine process <-> Android Godot app, same device) ----
 * env TMW_TCP_PORT=<port>: exporter listens on 127.0.0.1:port and streams the same [64-byte header][blob] as the shm
 * slot (header: +0 "TMWS", +4 version, +8 state=2, +16 frame_id, +24 seq, +32 blob_bytes, +40 total_bytes).
 * Feedback frames arrive on the same socket as [u32 size][TmwFeedbackPacket ...]. */
static SOCKET g_tcp_listen = INVALID_SOCKET, g_tcp_client = INVALID_SOCKET;
static int g_tcp_tried; static uint32_t g_tcp_seq;
static uint8_t *g_tcp_rx; static size_t g_tcp_rx_len, g_tcp_rx_cap;
static void tcp_open(void) {
    if (g_tcp_tried) return; g_tcp_tried = 1;
    wchar_t ps[16]; if (GetEnvironmentVariableW(L"TMW_TCP_PORT", ps, 16) <= 0 || !ps[0]) return;
    int port = _wtoi(ps); if (port <= 0 || port > 65535) return;
    WSADATA ws; if (WSAStartup(MAKEWORD(2, 2), &ws) != 0) { logf_("tcp: WSAStartup failed"); return; }
    g_tcp_listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g_tcp_listen == INVALID_SOCKET) { logf_("tcp: socket failed (%d)", WSAGetLastError()); return; }
    int one = 1; setsockopt(g_tcp_listen, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof(one));
    struct sockaddr_in a; memset(&a, 0, sizeof(a)); a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = htons((u_short)port);
    if (bind(g_tcp_listen, (struct sockaddr *)&a, sizeof(a)) != 0) { logf_("tcp: bind %d failed (%d)", port, WSAGetLastError()); closesocket(g_tcp_listen); g_tcp_listen = INVALID_SOCKET; return; }
    if (listen(g_tcp_listen, 4) != 0) { logf_("tcp: listen failed (%d)", WSAGetLastError()); closesocket(g_tcp_listen); g_tcp_listen = INVALID_SOCKET; return; }
    u_long nb = 1; ioctlsocket(g_tcp_listen, FIONBIO, &nb);
    logf_("tcp: listening on 127.0.0.1:%d", port);
}
static void tcp_drop_client(const char *why) {
    if (g_tcp_client != INVALID_SOCKET) { closesocket(g_tcp_client); g_tcp_client = INVALID_SOCKET; logf_("tcp: client closed (%s)", why); }
}
static int tcp_send_all(const uint8_t *p, size_t n) {
    size_t off = 0;
    while (off < n) {
        int k = send(g_tcp_client, (const char *)p + off, (int)(n - off > 262144 ? 262144 : n - off), 0);
        if (k <= 0) { int e = WSAGetLastError(); if (e == WSAEWOULDBLOCK) { Sleep(0); continue; } return 0; }
        off += (size_t)k;
    }
    return 1;
}
static void tcp_publish(const uint8_t *blob, size_t n, uint64_t frame_id) {
    if (g_tcp_listen == INVALID_SOCKET) return;
    if (g_tcp_client == INVALID_SOCKET) {
        g_tcp_client = accept(g_tcp_listen, NULL, NULL);
        if (g_tcp_client == INVALID_SOCKET) return;
        u_long nb = 1; ioctlsocket(g_tcp_client, FIONBIO, &nb);
        int one = 1; setsockopt(g_tcp_client, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
        logf_("tcp: client connected");
    }
    uint8_t h[64]; memset(h, 0, sizeof(h));
    *(uint32_t *)(h + 0) = TMW_MAGIC; *(uint32_t *)(h + 4) = TMW_VERSION; *(volatile uint32_t *)(h + 8) = 2;
    *(uint64_t *)(h + 16) = frame_id; *(uint64_t *)(h + 24) = (uint64_t)(++g_tcp_seq);
    *(uint32_t *)(h + 32) = (uint32_t)n; *(uint32_t *)(h + 40) = (uint32_t)(64 + n);
    if (!tcp_send_all(h, 64) || !tcp_send_all(blob, n)) { tcp_drop_client("send"); return; }
}
static void tcp_feedback_poll(void) {
    if (g_tcp_client == INVALID_SOCKET) return;
    for (;;) {
        if (g_tcp_rx_len + 4096 > g_tcp_rx_cap) { g_tcp_rx_cap = g_tcp_rx_cap ? g_tcp_rx_cap * 2 : 16384; g_tcp_rx = (uint8_t *)realloc(g_tcp_rx, g_tcp_rx_cap); }
        int k = recv(g_tcp_client, (char *)g_tcp_rx + g_tcp_rx_len, (int)(g_tcp_rx_cap - g_tcp_rx_len), 0);
        if (k > 0) { g_tcp_rx_len += (size_t)k; if (g_tcp_rx_len < g_tcp_rx_cap) break; continue; }
        if (k == 0) { tcp_drop_client("peer"); return; }
        { int e = WSAGetLastError(); if (e != WSAEWOULDBLOCK) { tcp_drop_client("recv"); return; } break; }
    }
    while (g_tcp_rx_len >= 4) {
        uint32_t sz; memcpy(&sz, g_tcp_rx, 4);
        if (sz < sizeof(TmwFeedbackPacket) || sz > (2u << 20)) { g_tcp_rx_len = 0; break; }   /* desync: drop */
        if (g_tcp_rx_len < 4u + (size_t)sz) break;
        feedback_parse(g_tcp_rx + 4, sz);
        memmove(g_tcp_rx, g_tcp_rx + 4 + sz, g_tcp_rx_len - 4 - sz); g_tcp_rx_len -= 4 + sz;
    }
}
static uint64_t g_h_widgets, g_h_levels, g_last_world;
/* ---- per-entity / per-asset-object caches of the string-built asset ids (lossless: keyed on the objects' FName + outer + class,
 * re-validated by three raw reads every snapshot; TMW_CHECK_CACHE=1 recomputes the slow way and counts mismatches) ---- */
static int g_chk; static uint64_t g_chk_n, g_chk_bad;
/* decide whether a fully-read entity may go cold and cache the addresses of its three visibility bits */
static int cold_watch(EntEnt *ee, uint64_t addr, int len) {
    if (ee->w_n >= 32 || len > 32 || !rd_mem(addr, ee->w_b[ee->w_n], (size_t)len)) return 0;
    ee->w_int[ee->w_n] = (addr >= ee->obj && addr + (uint64_t)len <= ee->obj + (uint64_t)ee->cpsz) ? 1 : 0;
    ee->w_addr[ee->w_n] = addr; ee->w_len[ee->w_n] = (uint8_t)len; ee->w_n++; return 1;
}
static int cold_lay(EntEnt *ee, uint64_t addr, int len) {
    if (ee->lay_n >= 8 || len > 24 || !rd_mem(addr, ee->lay_b[ee->lay_n], (size_t)len)) return 0;
    ee->lay_a[ee->lay_n] = addr; ee->lay_len[ee->lay_n] = (uint8_t)len; ee->lay_n++; return 1;
}
static int cold_setup(EntEnt *ee, uint64_t o, uint64_t actor, uint16_t kind) {
    if (ee->cold_ok) {   /* layout key unchanged: reuse the watch addresses, just re-read the watched bytes + ctw + visibility defaults */
        int ok = 1; uint8_t b[24];
        for (int k = 0; k < ee->lay_n && ok; k++) if (!rd_mem(ee->lay_a[k], b, ee->lay_len[k]) || memcmp(b, ee->lay_b[k], ee->lay_len[k])) ok = 0;
        if (ok) {
            for (int i = 0; i < ee->w_n && ok; i++) if (!rd_mem(ee->w_addr[i], ee->w_b[i], ee->w_len[i])) ok = 0;
            if (ok && rd_mem(ee->ctw_addr, ee->ctw, 88)) {
                if (ee->m_vis) ee->d_vis = ((*(const uint8_t *)(uintptr_t)ee->a_vis) & ee->m_vis) != 0;
                if (ee->m_hid) ee->d_hid = ((*(const uint8_t *)(uintptr_t)ee->a_hid) & ee->m_hid) != 0;
                if (ee->m_ahid) { uint8_t bb = 0; if (!rd_mem(ee->a_ahid, &bb, 1)) ok = 0; else ee->d_ahid = (bb & ee->m_ahid) != 0; }
                if (ok) return 1;
            }
        }
        ee->cold_ok = 0;
    }
    ee->w_n = 0; ee->cpsz = 0; ee->lay_n = 0;
    { int32_t cpsz = 0; memcpy(&cpsz, (void *)(uintptr_t)(obj_class(o) + 0x58), 4);
      if (!g_ctw_off || g_ctw_off + 88 > cpsz || !rd_mem(o + (uint32_t)g_ctw_off, ee->ctw, 88)) return 0; ee->ctw_addr = o + (uint32_t)g_ctw_off;
      if (cpsz > 0 && cpsz < 0x20000) ee->cpsz = (uint32_t)cpsz; else return 0; }
    { const TProp *om = obj_prop(o, "OverrideMaterials");
      if (om) { if (om->type != PT_ARRAY) return 0; uint64_t ad = o + (uint32_t)om->offset, data = 0; int32_t n = 0; rd_mem(ad, &data, 8); rd_mem(ad + 8, &n, 4);
        if (!cold_watch(ee, ad, 12) || !cold_lay(ee, ad, 12)) return 0; if (n > 0) { if (n > 4 || !cold_watch(ee, data, n * 8)) return 0; } } }
    { /* identity keys behind object_path_id / class ids: FName, outer and class pointers of component, actor, level and world */
      uint64_t lvl = obj_outer(actor), w = lvl ? obj_outer(lvl) : 0;
      if (!cold_watch(ee, o + 0x10, 16) || !cold_watch(ee, o + 0x18, 16)) return 0;           /* class, flags?, fname, outer (0x10..0x28 spans class/name/outer) */
      if (!cold_watch(ee, actor + 0x10, 16) || !cold_watch(ee, actor + 0x18, 16)) return 0;
      if (!cold_lay(ee, o + 0x10, 24) || !cold_lay(ee, actor + 0x10, 24)) return 0;
      if (lvl && (!cold_watch(ee, lvl + 0x18, 16) || !cold_lay(ee, lvl + 0x18, 16))) return 0;
      if (w && (!cold_watch(ee, w + 0x18, 8) || !cold_lay(ee, w + 0x18, 8))) return 0; }
    { static const char *fl[] = { "CastShadow", "bRenderInMainPass", "bRenderInDepthPass", "bVisibleInSceneCaptureOnly", "bOnlyOwnerSee", "bOwnerNoSee",
                                  "bRenderCustomDepth", "CustomDepthStencilValue", "VisibilityBasedAnimTickOption", "DetailMode", "bAutoActivate", NULL };
      for (int k = 0; fl[k]; k++) { const TProp *tp = obj_prop(o, fl[k]); if (!tp) continue;
        uint64_t a = o + (uint32_t)tp->offset + (tp->type == PT_BOOL ? tp->bo : 0);
        if (!cold_watch(ee, a, tp->type == PT_INT || tp->type == PT_UINT ? 4 : 1)) return 0; } }
    { const TProp *sm = obj_prop(o, "StaticMesh"); if (sm) { if (sm->type != PT_OBJ || !cold_watch(ee, o + (uint32_t)sm->offset, 8)) return 0; } }
    if (kind == ENT_ISM) { const TProp *ip = obj_prop(o, "PerInstanceSMData"); if (!ip || ip->type != PT_ARRAY || !cold_watch(ee, o + (uint32_t)ip->offset, 12) || !cold_lay(ee, o + (uint32_t)ip->offset, 12)) return 0; }
    { const TProp *cd = obj_prop(o, "CustomPrimitiveData");
      if (cd) { if (!(cd->type == PT_ARRAY || (cd->type == PT_STRUCT && cd->size == 16))) return 0; uint64_t ad = o + (uint32_t)cd->offset, data = 0; int32_t n = 0; rd_mem(ad, &data, 8); rd_mem(ad + 8, &n, 4);
        if (!cold_watch(ee, ad, 12) || !cold_lay(ee, ad, 12)) return 0; if (n > 0) { if (n > 8 || !cold_watch(ee, data, n * 4)) return 0; } } }
    const TProp *t[3] = { obj_prop(o, "bVisible"), obj_prop(o, "bHiddenInGame"), obj_prop(actor, "bHidden") };
    uint64_t base[3] = { o, o, actor };
    int dv[3] = { p_bool(o, "bVisible", 1), p_bool(o, "bHiddenInGame", 0), p_bool(actor, "bHidden", 0) };
    uint64_t *a[3] = { &ee->a_vis, &ee->a_hid, &ee->a_ahid }; uint8_t *m[3] = { &ee->m_vis, &ee->m_hid, &ee->m_ahid }; uint8_t *d[3] = { &ee->d_vis, &ee->d_hid, &ee->d_ahid };
    for (int i = 0; i < 3; i++) {
        *d[i] = (uint8_t)dv[i];
        if (!t[i]) { *m[i] = 0; continue; }                 /* property missing: constant default */
        if (t[i]->type != PT_BOOL || !t[i]->fm) return 0;
        *a[i] = base[i] + (uint32_t)t[i]->offset + t[i]->bo; *m[i] = t[i]->fm;
        if (i < 2 && (*a[i] < o || *a[i] + 1 > o + (uint64_t)ee->cpsz)) return 0;   /* cold_vis_same reads the component's own bits without a per-bit rd_ok */
    }
    /* sort watches by address, then merge overlapping / adjacent ones (identity keys overlap: o+0x10..0x20 and o+0x18..0x28) */
    for (int i = 1; i < ee->w_n; i++) {
        uint64_t a = ee->w_addr[i]; uint8_t l = ee->w_len[i], it = ee->w_int[i]; uint8_t b[32]; memcpy(b, ee->w_b[i], 32); int j = i - 1;
        while (j >= 0 && ee->w_addr[j] > a) { ee->w_addr[j + 1] = ee->w_addr[j]; ee->w_len[j + 1] = ee->w_len[j]; ee->w_int[j + 1] = ee->w_int[j]; memcpy(ee->w_b[j + 1], ee->w_b[j], 32); j--; }
        ee->w_addr[j + 1] = a; ee->w_len[j + 1] = l; ee->w_int[j + 1] = it; memcpy(ee->w_b[j + 1], b, 32);
    }
    { int k = 0;
      for (int i = 1; i < ee->w_n; i++) {
          uint64_t ce = ee->w_addr[k] + ee->w_len[k], ie = ee->w_addr[i] + ee->w_len[i];
          if (ee->w_addr[i] <= ce && ie > ce && ie - ee->w_addr[k] <= 32) {
              memcpy(ee->w_b[k] + ee->w_len[k], ee->w_b[i] + (ce - ee->w_addr[i]), (size_t)(ie - ce));
              ee->w_len[k] = (uint8_t)(ie - ee->w_addr[k]);
          } else if (ee->w_addr[i] > ce) {
              k++; ee->w_addr[k] = ee->w_addr[i]; ee->w_len[k] = ee->w_len[i]; ee->w_int[k] = ee->w_int[i]; memcpy(ee->w_b[k], ee->w_b[i], 32);
          }   /* else: fully contained in the previous watch -> drop */
      }
      ee->w_n = (uint8_t)(k + 1);
    }
    ee->cold_ok = 1;
    return 1;
}
static void comp_name_ids_slow(uint64_t o, uint64_t actor, const char *cn, uint32_t out[3]) {
    char comp_cls[256]; strcpy(comp_cls, cn);
    char actor_cls[256]; strcpy(actor_cls, class_name_of_obj(actor));
    char level[512]; { uint64_t lvl = obj_outer(actor); uint64_t w = lvl ? obj_outer(lvl) : 0; if (w) fname_str(w + 0x18, level, sizeof(level), NULL, NULL); else strcpy(level, "?"); }
    char aname[512], cname[512]; fname_str(actor + 0x18, aname, sizeof(aname), NULL, NULL); fname_str(o + 0x18, cname, sizeof(cname), NULL, NULL);
    char path[1600]; { char a1[512], c1[512], l1[512]; norm_name(aname, a1, sizeof(a1)); norm_name(cname, c1, sizeof(c1)); norm_name(level, l1, sizeof(l1)); snprintf(path, sizeof(path), "%s.%s.%s", l1, a1, c1); }
    out[0] = asset_id(ASSET_NAME, path); out[1] = asset_id(ASSET_CLASS, comp_cls); out[2] = asset_id(ASSET_CLASS, actor_cls);
}
static void comp_name_ids(EntEnt *ee, uint64_t o, uint64_t cls, uint64_t actor, uint64_t acls, const char *cn, uint32_t out[3]) {
    uint64_t kn = 0, ka = 0, kl = 0; rd_mem(o + 0x18, &kn, 8); rd_mem(actor + 0x18, &ka, 8); rd_mem(actor + 0x20, &kl, 8);
    if (ee->c_ok && ee->c_name == kn && ee->c_actor == actor && ee->c_aname == ka && ee->c_lvl == kl && ee->c_acls == acls && ee->c_cls == cls) {
        out[0] = ee->c_ids[0]; out[1] = ee->c_ids[1]; out[2] = ee->c_ids[2];
        if (g_chk) { uint32_t s[3]; comp_name_ids_slow(o, actor, cn, s); g_chk_n++; if (s[0] != out[0] || s[1] != out[1] || s[2] != out[2]) g_chk_bad++; }
        return;
    }
    comp_name_ids_slow(o, actor, cn, out);
    ee->c_name = kn; ee->c_actor = actor; ee->c_aname = ka; ee->c_lvl = kl; ee->c_acls = acls; ee->c_cls = cls;
    ee->c_ids[0] = out[0]; ee->c_ids[1] = out[1]; ee->c_ids[2] = out[2]; ee->c_ok = 1;
}
typedef struct { uint64_t obj, fname, outer; uint32_t id; uint16_t kind; } AoEnt;
static AoEnt *g_ao; static uint32_t g_ao_cap, g_ao_n;
static uint32_t asset_of_obj_slow(uint16_t kind, uint64_t obj) { char p[1024] = ""; obj_path_str(obj, p, sizeof(p)); return asset_id(kind, p); }
static void ao_put(const AoEnt *e) {
    if ((g_ao_n + 1) * 10 > g_ao_cap * 6) {
        uint32_t nc = g_ao_cap ? g_ao_cap * 2 : 2048; AoEnt *n2 = (AoEnt *)calloc(nc, sizeof(AoEnt));
        for (uint32_t i = 0; i < g_ao_cap; i++) if (g_ao[i].obj) { uint32_t q = (uint32_t)(((g_ao[i].obj >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & (nc - 1); while (n2[q].obj) q = (q + 1) & (nc - 1); n2[q] = g_ao[i]; }
        free(g_ao); g_ao = n2; g_ao_cap = nc;
    }
    uint32_t m = g_ao_cap - 1, p = (uint32_t)(((e->obj >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & m;
    while (g_ao[p].obj && !(g_ao[p].obj == e->obj && g_ao[p].kind == e->kind)) p = (p + 1) & m;
    if (!g_ao[p].obj) g_ao_n++;
    g_ao[p] = *e;
}
static uint32_t asset_of_obj(uint16_t kind, uint64_t obj) {
    if (!obj) return 0;
    uint64_t fn = 0, ou = 0; rd_mem(obj + 0x18, &fn, 8); rd_mem(obj + 0x20, &ou, 8);
    if (g_ao_cap) {
        uint32_t m = g_ao_cap - 1, p = (uint32_t)(((obj >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & m;
        while (g_ao[p].obj) {
            if (g_ao[p].obj == obj && g_ao[p].kind == kind) {
                if (g_ao[p].fname == fn && g_ao[p].outer == ou) {
                    if (g_chk) { g_chk_n++; if (asset_of_obj_slow(kind, obj) != g_ao[p].id) g_chk_bad++; }
                    return g_ao[p].id;
                }
                break;
            }
            p = (p + 1) & m;
        }
    }
    uint32_t id = asset_of_obj_slow(kind, obj);
    if (id) { AoEnt e; e.obj = obj; e.fname = fn; e.outer = ou; e.id = id; e.kind = kind; ao_put(&e); }
    return id;
}

static int g_probe_en = -1, g_probe_done, g_probe_n;
/* TMW_PROBE=1: one-shot reflection dump of the VR pawn's CharacterMovement settings (stick-zero investigation)
 * TMW_PROBE=2: same + a state line every 15 snapshots (candidates / pawn loc / mode / velocity / acceleration) */
static uint64_t probe_find_pawn(int *ncand) {
    uint64_t best = 0; int n = 0;
    for (size_t i = 0; i < g_walk_n; i++) {
        uint64_t o = g_walk[i]; if (!o) continue;
        const char *cn = class_name_of_obj(o); if (!cn) continue;
        if (!strstr(cn, "PlayerVR") || !strstr(cn, "_C")) continue;
        if (!obj_prop(o, "CharacterMovement")) continue;
        n++; if (!best) best = o;
    }
    if (ncand) *ncand = n;
    return best;
}
static void probe_near(void) {
    uint64_t pawn = 0; double ploc[3] = { 0, 0, 0 };
    for (size_t i = 0; i < g_walk_n && !pawn; i++) {
        uint64_t o = g_walk[i]; if (!o) continue;
        const char *cn = class_name_of_obj(o); if (!cn) continue;
        if (!strstr(cn, "PlayerVR") || !strstr(cn, "_C")) continue;
        if (!obj_prop(o, "CharacterMovement")) continue;
        uint64_t root = p_obj(o, "RootComponent"); double d[11];
        if (root && valid_addr(root) && g_ctw_off && rd_mem(root + g_ctw_off, d, 88)) {
            if (fabs(d[4]) + fabs(d[5]) + fabs(d[6]) > 1.0) { pawn = o; ploc[0] = d[4]; ploc[1] = d[5]; ploc[2] = d[6]; }
        }
    }
    if (!pawn) { logf_("probe3: no active pawn"); return; }
    logf_("probe3: pawn %llx loc=(%.0f,%.0f,%.0f)", (unsigned long long)pawn, ploc[0], ploc[1], ploc[2]);
    int n = 0, ni = 0, na = 0;
    for (size_t i = 0; i < g_walk_n; i++) {
        uint64_t o = g_walk[i]; if (!o) continue;
        uint64_t cls = obj_class(o); if (!cls) continue;
        const char *cn = NULL; const TProp *const *cp = NULL;
        if (!(cls_info_n(cls, &cn, &cp) & CI_ACTOR)) continue;
        if (!cn || strstr(cn, "PlayerVR")) continue;
        na++;
        logf_("probe3: actor %d %s", na, cn);
        uint64_t root = p_obj(o, "RootComponent"); double d[11];
        if (!root || !valid_addr(root) || !g_ctw_off || !rd_mem(root + g_ctw_off, d, 88)) continue;
        double dx = d[4] - ploc[0], dy = d[5] - ploc[1], dz = d[6] - ploc[2];
        double dist = sqrt(dx * dx + dy * dy + dz * dz);
        int itr = strstr(cn, "Grab") || strstr(cn, "Interact") || strstr(cn, "Item") || strstr(cn, "Pickup") || strstr(cn, "Door") ||
                  strstr(cn, "Lantern") || strstr(cn, "Match") || strstr(cn, "Torch") || strstr(cn, "Candle") || strstr(cn, "Coal") ||
                  strstr(cn, "Lever") || strstr(cn, "Chest") || strstr(cn, "Hold") || strstr(cn, "Trigger") || strstr(cn, "Use");
        if (itr) { ni++; logf_("probe3: intr %s dist=%.1f loc=(%.0f,%.0f,%.0f)", cn, dist, d[4], d[5], d[6]); }
        if (n < 200) { n++; logf_("probe3: near %s dist=%.1f loc=(%.0f,%.0f,%.0f)", cn, dist, d[4], d[5], d[6]); }
    }
    {   /* interactable components in the walk: class, owner actor, world location */
        int nic = 0;
        for (size_t i = 0; i < g_walk_n && nic < 60; i++) {
            uint64_t o = g_walk[i]; if (!o) continue;
            const char *cn = class_name_of_obj(o); if (!cn) continue;
            if (!strstr(cn, "Interactable")) continue;
            uint64_t owner = obj_outer(o); char pp[512] = ""; if (owner) obj_path_str(owner, pp, sizeof(pp));
            double d[11]; int have = 0;
            if (g_ctw_off && valid_addr(o) && rd_mem(o + g_ctw_off, d, 88)) have = 1;
            logf_("probe3: icomp %s owner=%s loc=(%.0f,%.0f,%.0f)", cn, pp, have ? d[4] : 0, have ? d[5] : 0, have ? d[6] : 0);
            nic++;
        }
        logf_("probe3: icomp total=%d", nic);
    }
    logf_("probe3: done actors=%d near=%d intr=%d", na, n, ni);
}
static void probe_gameplay(void) {
    if (g_probe_en < 0) { const char *e = getenv("TMW_PROBE"); g_probe_en = (e && e[0] >= '1' && e[0] <= '3') ? (e[0] - '0') : 0; }
    if (!g_probe_en || !g_walk_n) return;
    g_probe_n++;
    if (g_probe_en == 3) { if (!g_probe_done) { g_probe_done = 1; probe_near(); } return; }
    if (g_probe_done) {
        if (g_probe_en == 2 && (g_probe_n % 15) == 0) {
            int nc = 0;
            for (size_t i = 0; i < g_walk_n; i++) {
                uint64_t o = g_walk[i]; if (!o) continue;
                const char *cn = class_name_of_obj(o); if (!cn) continue;
                if (!strstr(cn, "PlayerVR") || !strstr(cn, "_C")) continue;
                if (!obj_prop(o, "CharacterMovement")) continue;
                nc++;
                uint64_t cm = p_obj(o, "CharacterMovement");
                double vel[3] = { 0, 0, 0 }, acc[3] = { 0, 0, 0 }, loc[3] = { 0, 0, 0 };
                if (cm) { p_vec3d(cm, "Velocity", vel); p_vec3d(cm, "Acceleration", acc); }
                { uint64_t root = p_obj(o, "RootComponent");
                  if (root && valid_addr(root) && g_ctw_off) { double d[11]; if (rd_mem(root + g_ctw_off, d, 88)) { loc[0] = d[4]; loc[1] = d[5]; loc[2] = d[6]; } } }
                logf_("probe2: n=%d cand=%d pawn=%llx cm=%llx loc=(%.0f,%.0f,%.0f) mode=%d vel=(%.0f,%.0f,%.0f) accel=(%.0f,%.0f,%.0f) analog=%.2f",
                      g_probe_n, nc, (unsigned long long)o, (unsigned long long)cm, loc[0], loc[1], loc[2],
                      p_i32(cm, "MovementMode", -1), vel[0], vel[1], vel[2], acc[0], acc[1], acc[2], p_f32(cm, "AnalogInputModifier", -1));
                if (nc >= 4) break;
            }
            if (!nc) logf_("probe2: n=%d no pawn", g_probe_n);
        }
        return;
    }
    for (size_t i = 0; i < g_walk_n; i++) {
        uint64_t o = g_walk[i]; if (!o) continue;
        const char *cn = class_name_of_obj(o); if (!cn) continue;
        if (!strstr(cn, "PlayerVR") || !strstr(cn, "_C")) continue;
        if (!obj_prop(o, "CharacterMovement")) continue;     /* the pawn actor, not its components */
        logf_("probe: pawn %llx class=%s", (unsigned long long)o, cn);
        uint64_t cm = p_obj(o, "CharacterMovement");
        logf_("probe: CharacterMovement %llx class=%s", (unsigned long long)cm, cm ? class_name_of_obj(cm) : "?");
        if (cm) {
            logf_("probe: MaxWalkSpeed=%.1f MaxAcceleration=%.1f GroundFriction=%.2f BrakingDecelerationWalking=%.1f BrakingDecelerationFalling=%.1f BrakingFrictionFactor=%.2f BrakingFriction=%.2f MaxWalkSpeedCrouched=%.1f",
                  p_f32(cm, "MaxWalkSpeed", -1), p_f32(cm, "MaxAcceleration", -1), p_f32(cm, "GroundFriction", -1), p_f32(cm, "BrakingDecelerationWalking", -1),
                  p_f32(cm, "BrakingDecelerationFalling", -1), p_f32(cm, "BrakingFrictionFactor", -1), p_f32(cm, "BrakingFriction", -1), p_f32(cm, "MaxWalkSpeedCrouched", -1));
            logf_("probe: bUseSeparateBrakingFriction=%d bUseControllerDesiredRotation=%d bOrientRotationToMovement=%d bRunPhysicsWithNoController=%d DefaultLandMovementMode=%d",
                  p_bool(cm, "bUseSeparateBrakingFriction", -1), p_bool(cm, "bUseControllerDesiredRotation", -1), p_bool(cm, "bOrientRotationToMovement", -1),
                  p_bool(cm, "bRunPhysicsWithNoController", -1), p_i32(cm, "DefaultLandMovementMode", -1));
        }
        { /* class field chain (UStruct::Children at +0x50, next +0x18, FName +0x20, field class +0x08): dump field names */
            uint64_t kls = obj_class(o), f = 0; rd_mem(kls + 0x50, &f, 8);
            int nf = 0, nu = 0;
            for (int g = 0; f && valid_addr(f) && g < 6000; g++) {
                char nb[256]; fname_str(f + 0x20, nb, sizeof(nb), NULL, NULL);
                uint64_t fc = 0; rd_mem(f + 0x08, &fc, 8);
                char cb[64]; cb[0] = 0; if (fc && valid_addr(fc)) fname_str(fc, cb, sizeof(cb), NULL, NULL);
                logf_("probe: child %s [%s]", nb, cb); if (strstr(cb, "Function")) nu++;
                nf++;
                uint64_t nx = 0; if (!rd_mem(f + 0x18, &nx, 8)) break; f = nx;
            }
            logf_("probe: class children n=%d functions=%d", nf, nu);
        }
        g_probe_done = 1; break;
    }
}
static int snap_write(const char *path, int want_keyframe) {
    g_chk = GetEnvironmentVariableA("TMW_CHECK_CACHE", NULL, 0) > 0;
    g_chk_fp = g_chk; g_oc_o[0] = g_oc_o[1] = 0; g_oc_on = 1;
    { static int ce_init; if (!ce_init) { ce_init = 1; char b[16]; g_cold_every = GetEnvironmentVariableA("TMW_COLD_EVERY", b, 16) > 0 ? atoi(b) : 1; if (g_cold_every < 1) g_cold_every = 1;
        g_cold_chk = GetEnvironmentVariableA("TMW_COLD_CHECK", NULL, 0) > 0; logf_("cold tier: every=%d check=%d", g_cold_every, g_cold_chk); } }
    g_cold_skipped = g_cold_full = g_cold_cls = 0; memset(g_mobh, 0, sizeof(g_mobh));
    { static int se_init; if (!se_init) { se_init = 1; char b[8]; g_stg_env = (GetEnvironmentVariableA("TMW_STAGES", b, 8) > 0 && atoi(b) != 0);
        g_log_all = GetEnvironmentVariableA("TMW_SNAP_LOG", NULL, 0) > 0; } }
    g_logf_ms = 0;
    g_log_snap = g_log_all || g_frame_ctr < 10;
    if (g_log_all) logf_("snap_write: start objs=%u", obj_num_now());
    uint32_t flags = 0;
    g_cur_frame = ++g_frame_ctr;
    sec_reset();
    if (!g_ctw_off) {
        int ok = calibrate_ctw(0);
        logf_("calibrate_ctw: %s (offset %x)", ok ? "ok" : "FAILED", (unsigned)g_ctw_off);
    }
    if (g_frame_ctr == 1) want_keyframe = 1;
    if (g_snap_world && g_last_world && g_snap_world != g_last_world) {
        ent_world_reset(); for (int i = 0; i < g_nmids; i++) g_mids[i].emitted_frame = 0;
        g_h_widgets = g_h_levels = 0; want_keyframe = 1; flags |= TMW_FLAG_WORLD_RESET;
    }
    if (g_snap_world) g_last_world = g_snap_world;
    g_keyframe = want_keyframe; if (g_keyframe) flags |= TMW_FLAG_KEYFRAME;
    g_log_snap = g_log_all || g_keyframe || g_frame_ctr <= 10 || (g_frame_ctr % 100) == 0 || g_chk || g_cold_chk;
    struct SnapStats st; memset(&st, 0, sizeof(st));
    double fx_now = world_time_s();
    Buf *S = g_sec;
    TmwViews views; memset(&views, 0, sizeof(views)); int have_cam = 0;
    LARGE_INTEGER tq0, tq1, tq2, tq15; QueryPerformanceCounter(&tq0); memset(g_stg_ms, 0, sizeof(g_stg_ms)); g_stg_t = tq0; g_stg_on = g_stg_env; g_snap_stage = 0;
    walk_build();   /* slot 0 = walk */
    probe_gameplay();
    QueryPerformanceCounter(&tq1);
    uint32_t num = (uint32_t)g_walk_n;
    if (getenv("TMW_WALK_CHECK") && !g_walk_logged) { /* debug hook */ }
    static uint64_t g_mpc_cur[256]; int g_nmpc_cur = 0;
    for (uint32_t i = 0; i < num; i++) {
        g_snap_i = i;
        uint64_t o = g_walk[i]; if (!o) continue;
        if (obj_flags(o) & 0x30) continue;
        uint64_t cls = obj_class(o); if (!cls) continue;
        STG(1); const char *cn = NULL; const TProp *const *cp = NULL; uint64_t ci0 = cls_info_n(cls, &cn, &cp); STG(2);
        if (ci0 & CI_MID) {
            mid_id_of(o); st.mids++;     /* emitted after the walk (new MIDs only, or all on a keyframe) */
            continue;
        }
        if (ci0 & CI_MPC) { if (g_nmpc_cur < 256) g_mpc_cur[g_nmpc_cur++] = o; continue; }   /* emitted after the walk from this list (was a scan of the whole walk list every snapshot) */
        if (ci0 & CI_PPV) {
            /* metadata + flattened Settings scalars */
            Buf rec = {0}; TmwEnvRecord h; memset(&h, 0, sizeof(h)); h.entity_id = ent_id_of(o);
            h.class_name_id = asset_id(ASSET_CLASS, "PostProcessVolume"); b_put(&rec, &h, sizeof(h));
            for (int k = 0; PPV_FIELDS[k]; k++) if (env_add_prop(&rec, o, "", PPV_FIELDS[k], 0)) st.env++;
            const TProp *sp = cp[CP_Settings];
            uint64_t sobj = struct_of(sp);
            if (sobj) {
                TClassCache *c = cls_cache(sobj);
                for (int k = 0; k < c->n; k++) {
                    if (env_add_prop(&rec, o + (uint32_t)sp->offset, "Settings.", c->names[k], 0)) st.env++;
                }
            }
            h.prop_count = (uint32_t)((rec.n - sizeof(h)) / sizeof(TmwEnvProp));
            memcpy(rec.p, &h, sizeof(h));
            { uint64_t he = fnv1a(rec.p, rec.n, 1469598103934665603ull); EntEnt *ee = ent_of(o);
              if (g_keyframe || !ee || he != ee->h_env) {
                  if (ee) ee->h_env = he;
                  b_put(&S[SEC_ENV_STATE], rec.p, rec.n); b_pad8(&S[SEC_ENV_STATE]); g_sec_cnt[SEC_ENV_STATE]++; st.env++;
              } }
            free(rec.p);
            continue;
        }
        if (ci0 & CI_PCM) {
            if (!have_cam) {
                const TProp *cc = cp[CP_CameraCachePrivate];
                if (cc && cc->type == PT_STRUCT) {
                    double loc[4] = {0}, rot[4] = {0, 0, 0, 0}, fov = 90, dfov = 90, aspect = 16.0 / 9.0;
                    p_nested(cc, o, "POV", "Location", loc, 3); p_nested(cc, o, "POV", "Rotation", rot, 3);
                    p_nested(cc, o, "POV", "FOV", &fov, 1); p_nested(cc, o, "POV", "DesiredFOV", &dfov, 1);
                    p_nested(cc, o, "POV", "AspectRatio", &aspect, 1);
                    if (aspect < 0.1 || aspect > 10.0) aspect = 16.0 / 9.0;
                    if (fabs(loc[0]) + fabs(loc[1]) + fabs(loc[2]) > 1.0) {
                        TmwEyeView *e = &views.eyes[0];
                        e->pos[0] = loc[0]; e->pos[1] = loc[1]; e->pos[2] = loc[2];
                        rotator_to_quat(rot, e->quat);
                        double th = tan(fov * 0.5 * 3.14159265358979323846 / 180.0), tv = th / aspect;
                        e->fov_lrud[0] = (float)-th; e->fov_lrud[1] = (float)th; e->fov_lrud[2] = (float)tv; e->fov_lrud[3] = (float)-tv;
                        e->near_z = 10.0f;
                        views.eyes[1] = views.eyes[0];
                        views.tracking_origin_world.pos[0] = loc[0]; views.tracking_origin_world.pos[1] = loc[1]; views.tracking_origin_world.pos[2] = loc[2];
                        views.tracking_origin_world.quat[3] = 1.0f; views.tracking_origin_world.world_to_meters = 0.01f;
                        float fa = p_f32_t(cp[CP_FadeAmount], o, 0.0f); double fc[4] = {0, 0, 0, 0};
                        const TProp *fcp = cp[CP_FadeColor]; if (fcp && fcp->type == PT_STRUCT) memcpy(fc, (void *)(uintptr_t)(o + (uint32_t)fcp->offset), 16);
                        views.fade_color[0] = (float)fc[0]; views.fade_color[1] = (float)fc[1]; views.fade_color[2] = (float)fc[2]; views.fade_color[3] = fa;
                        views.viewport_w = 1280; views.viewport_h = 720;
                        views.flags = TMW_VIEW_LOCKED_CAMERA;
                        have_cam = 1;
                    }
                }
            }
            continue;
        }
        if (ci0 & CI_LSTREAM) {
            TmwLevel lv; memset(&lv, 0, sizeof(lv));
            uint64_t loaded = p_obj_t(cp[CP_LoadedLevel], o); if (loaded && !valid_addr(loaded)) loaded = 0;
            char lname[512];
            if (loaded) { uint64_t w = obj_outer(loaded); if (w) fname_str(w + 0x18, lname, sizeof(lname), NULL, NULL); else strcpy(lname, "?"); }
            else fname_str(o + 0x18, lname, sizeof(lname), NULL, NULL);
            lv.level_name_id = asset_id(ASSET_NAME, lname);
            int should = p_bool_t(cp[CP_bShouldBeLoaded], o, 0), vis = p_bool_t(cp[CP_bShouldBeVisible], o, 0);
            lv.flags = (loaded ? 1u : 0u) | ((loaded && vis) ? 2u : 0u) | (should ? 4u : 0u) | (vis ? 8u : 0u);
            b_put(&S[SEC_LEVELS], &lv, sizeof(lv)); st.levels++; g_sec_cnt[SEC_LEVELS]++;
            continue;
        }
        STG(3); if (ci0 & CI_WIDGET) {
            TmwWidget wv; memset(&wv, 0, sizeof(wv));
            wv.widget_id = (uint32_t)(st.widgets + 1);
            { /* widget class name asset id: cached per class pointer */
              static struct { uint64_t cls; uint32_t id; } wc[1024];
              uint32_t h = (uint32_t)(((cls >> 4) * 0x9E3779B97F4A7C15ull) >> 54) & 1023u, cid = 0;
              for (int k = 0; k < 1024; k++) { uint32_t q = (h + (uint32_t)k) & 1023u;
                  if (wc[q].cls == cls) { cid = wc[q].id; break; }
                  if (!wc[q].cls) { char wcn[256]; strcpy(wcn, cn); cid = asset_id(ASSET_CLASS, wcn); wc[q].cls = cls; wc[q].id = cid; break; } }
              wv.class_name_id = cid;
            }
            wv.owner_entity_id = 0; wv.z_order = p_i32_t(cp[CP_ZOrder], o, 0);
            wv.visibility = p_u8_t(cp[CP_Visibility], o, 0);
            b_put(&S[SEC_WIDGETS], &wv, sizeof(wv)); st.widgets++; g_sec_cnt[SEC_WIDGETS]++;
            continue;
        }
        STG(4); uint64_t ci = ci0; if (!(ci & CI_SCENE)) continue;
        g_cold_nd = 0;
        EntEnt *e0 = NULL;
        { int32_t wi = (i < g_walk_eidx_n) ? g_walk_eidx[i] : -1;
          if (wi >= 0 && (uint32_t)wi < (uint32_t)g_nents && g_ents[wi].obj == o) e0 = &g_ents[wi]; }   /* per-walk-slot entity cache: skips the emap hash probe */
        if (g_cold_every > 1 && !g_keyframe) {
            if (!e0) { e0 = ent_peek(o); if (e0 && i < g_walk_eidx_n) g_walk_eidx[i] = (int32_t)(e0 - g_ents); }
            if (e0 && e0->cold && ((uint32_t)g_cur_frame + (e0->id & 0xFFFFFu)) % (uint32_t)g_cold_every != 0) {
                int same = cold_vis_same(e0);
                if (!g_cold_chk) { if (same) { e0->seen_frame = g_cur_frame; st.alive++; g_cold_skipped++; continue; } }
                else if (same) g_cold_nd = 1;      /* check mode: process fully but count what the cold tier would have missed */
            }
        }
        STG(25);   /* 25 = actor checks + transform read; slot 4 = cold check (eidx / ent_peek + cold_vis_same) */
        uint64_t actor = obj_outer(o); if (!actor) continue;
        const TProp *const *acp = NULL; uint64_t acls = obj_class(actor); if (!acls || !(cls_info_n(acls, NULL, &acp) & CI_ACTOR)) continue;

        /* ---- component entity ---- (name / class asset ids are built in comp_name_ids(), cached per entity) */

        /* transform: ComponentToWorld (quat xyzw, trans xyz, pad, scale xyz, pad) or fallback to relative */
        double pos[3] = {0, 0, 0}, scale[3] = {1, 1, 1}; float quat[4] = {0, 0, 0, 1};
        int32_t cpsz = 0; memcpy(&cpsz, (void *)(uintptr_t)(obj_class(o) + 0x58), 4);
        if (g_ctw_off && g_ctw_off + 88 <= cpsz) {
            double d[11]; memcpy(d, (void *)(uintptr_t)(o + g_ctw_off), 88);
            double qn = d[0] * d[0] + d[1] * d[1] + d[2] * d[2] + d[3] * d[3];
            if (fabs(qn - 1.0) < 1e-2) { quat[0] = (float)d[0]; quat[1] = (float)d[1]; quat[2] = (float)d[2]; quat[3] = (float)d[3]; pos[0] = d[4]; pos[1] = d[5]; pos[2] = d[6]; scale[0] = d[8]; scale[1] = d[9]; scale[2] = d[10]; }
        } else {
            double rot[3] = {0, 0, 0}; p_vec3d(o, "RelativeLocation", pos); p_vec3d(o, "RelativeRotation", rot); p_vec3d(o, "RelativeScale3D", scale); rotator_to_quat(rot, quat);
        }

        STG(5); /* classify */
        EntEnt *ee = e0 ? e0 : ent_of(o); if (!ee) continue;
        ee->seen_frame = g_cur_frame;
        if (i < g_walk_eidx_n) g_walk_eidx[i] = (int32_t)(ee - g_ents);
        uint32_t eid = ee->id; int ent_new = (ee->spawned_frame == g_cur_frame);
        int is_prim = (ci & CI_PRIM) != 0;
        uint16_t kind = ENT_STATIC_MESH; uint32_t primary = 0;
        uint32_t skeleton_asset = 0;
        if (ci & CI_SKINNED) {
            kind = ENT_SKEL_MESH;
            uint64_t sk = p_obj_t(cp[CP_SkeletalMeshAsset], o); if (!sk) sk = p_obj_t(cp[CP_SkinnedAsset], o);
            primary = asset_of_obj(ASSET_SKEL_MESH, sk);
            skeleton_asset = primary;
        } else if (ci & CI_STATICMESH) {
            uint64_t sm = p_obj_t(cp[CP_StaticMesh], o);
            primary = asset_of_obj(ASSET_STATIC_MESH, sm);
            if (ci & CI_ISM) {
                kind = ENT_ISM;
                const TProp *ip = cp[CP_PerInstanceSMData];
                if (ip && ip->type == PT_ARRAY) {
                    uint64_t data = 0; int32_t n = 0;
                    memcpy(&data, (void *)(uintptr_t)(o + (uint32_t)ip->offset), 8); memcpy(&n, (void *)(uintptr_t)(o + (uint32_t)ip->offset + 8), 4);
                    if (data && n > 0 && n <= 200000 && rd_ok(data, (uint64_t)n * 128)) {
                        Buf ib = {0}; TmwIsmHeader ih = { ent_id_of(o), (uint32_t)n }; b_put(&ib, &ih, sizeof(ih));
                        for (int k = 0; k < n; k++) {
                            double m16[16]; memcpy(m16, (void *)(uintptr_t)(data + (uint64_t)k * 128), 128);
                            double s2[3]; for (int r = 0; r < 3; r++) s2[r] = sqrt(m16[r*4+0]*m16[r*4+0] + m16[r*4+1]*m16[r*4+1] + m16[r*4+2]*m16[r*4+2]);
                            double rm[3][3]; for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) rm[r][c] = s2[r] > 1e-9 ? m16[r*4+c] / s2[r] : (r == c ? 1.0 : 0.0);
                            TmwIsmInstance ins; memset(&ins, 0, sizeof(ins));
                            ins.pos[0] = m16[12]; ins.pos[1] = m16[13]; ins.pos[2] = m16[14];
                            matrix_to_quat(rm, ins.quat); ins.scale[0] = (float)s2[0]; ins.scale[1] = (float)s2[1]; ins.scale[2] = (float)s2[2];
                            b_put(&ib, &ins, sizeof(ins));
                        }
                        b_pad8(&ib);
                        { uint64_t hi = fnv1a(ib.p, ib.n, 1469598103934665603ull); if (g_keyframe || hi != ee->h_ism) { if (g_cold_nd) g_miss[4]++; ee->h_ism = hi; b_put(&S[SEC_ISM_INSTANCES], ib.p, ib.n); st.ism++; g_sec_cnt[SEC_ISM_INSTANCES]++; } } free(ib.p);
                    }
                }
            }
        } else if (ci & CI_LIGHTBASE) {
            kind = ENT_LIGHT;
        } else if (ci & CI_NIAGARA) {
            kind = ENT_NIAGARA;
            uint64_t a = p_obj_t(cp[CP_Asset], o);
            primary = asset_of_obj(ASSET_NIAGARA, a);
        } else if (ci & CI_CASCADE) {
            kind = ENT_CASCADE;
            uint64_t a = p_obj_t(cp[CP_Template], o); if (!a) a = p_obj_t(cp[CP_Asset], o);
            primary = asset_of_obj(ASSET_CASCADE, a);
        } else if (ci & CI_DECAL) {
            kind = ENT_DECAL;
        } else if (ci & CI_CAPTURE) {
            kind = ENT_SCENE_CAPTURE;
        } else if (ci & CI_WIDGETCOMP) {
            kind = ENT_WIDGET3D;
        } else if (!(ci & CI_STATICMESH)) {
            kind = ENT_STATIC_MESH;
        }

        STG(6); /* flags */
        uint32_t sfl = 0;
        if (is_prim) {
            if (p_bool_t(cp[CP_CastShadow], o, 1)) sfl |= TMW_ENT_CAST_SHADOW;
            if (p_bool_t(cp[CP_bRenderInMainPass], o, 1)) sfl |= TMW_ENT_RENDER_MAIN_PASS;
            if (p_bool_t(cp[CP_bRenderInDepthPass], o, 1)) sfl |= TMW_ENT_RENDER_DEPTH_PASS;
            if (p_bool_t(cp[CP_bVisibleInSceneCaptureOnly], o, 0)) sfl |= TMW_ENT_SCENE_CAPTURE_ONLY;
            if (p_bool_t(cp[CP_bOnlyOwnerSee], o, 0)) sfl |= TMW_ENT_ONLY_OWNER_SEE;
            if (p_bool_t(cp[CP_bOwnerNoSee], o, 0)) sfl |= TMW_ENT_OWNER_NO_SEE;
            if (p_bool_t(cp[CP_bRenderCustomDepth], o, 0)) sfl |= TMW_ENT_RENDER_CUSTOM_DEPTH;
            uint32_t stencil = (uint32_t)p_i32_t(cp[CP_CustomDepthStencilValue], o, 0) & 0xFF;
            sfl |= stencil << TMW_ENT_STENCIL_SHIFT;
        }
        uint32_t tick_opt = (uint32_t)p_u8_t(cp[CP_VisibilityBasedAnimTickOption], o, 0) & 0x7;
        sfl |= tick_opt << TMW_ENT_TICK_OPT_SHIFT;
        uint32_t dmode = (uint32_t)p_u8_t(cp[CP_DetailMode], o, 0) & 0x7;
        sfl |= dmode << TMW_ENT_DETAIL_MODE_SHIFT;
        if (kind == ENT_NIAGARA) { if (p_bool_t(cp[CP_bAutoActivate], o, 0)) sfl |= TMW_ENT_AUTO_ACTIVATE; }

        STG(7); /* entity id + spawn record */
        TmwEntitySpawn sp; memset(&sp, 0, sizeof(sp));
        sp.entity_id = eid; sp.parent_entity_id = 0;
        uint64_t par = p_obj_t(cp[CP_AttachParent], o); if (par) sp.parent_entity_id = 0; /* parent may be later in the walk; filled in pass 2 (not critical) */
        uint64_t lead = p_obj_t(cp[CP_LeaderPoseComponent], o); if (lead) sp.leader_entity_id = (1u << 20) | 0; /* resolved in pass 2 */
        sp.primary_asset_id = primary;
        { uint32_t nid[3]; comp_name_ids(ee, o, cls, actor, acls, cn, nid); sp.object_path_id = nid[0]; sp.class_name_id = nid[1]; sp.actor_class_id = nid[2]; }
        sp.kind = kind; sp.static_flags = sfl; sp.skeleton_asset_id = skeleton_asset;

        /* materials: OverrideMaterials array (object pointers) */
        uint32_t mats[32]; int nmat = 0;
        const TProp *om = cp[CP_OverrideMaterials];
        if (om && om->type == PT_ARRAY) {
            uint64_t data = 0; int32_t n = 0; memcpy(&data, (void *)(uintptr_t)(o + (uint32_t)om->offset), 8); memcpy(&n, (void *)(uintptr_t)(o + (uint32_t)om->offset + 8), 4);
            if (data && n > 0 && n <= 32 && rd_ok(data, (uint64_t)n * 8)) { for (int k = 0; k < n; k++) { uint64_t mp = 0; memcpy(&mp, (void *)(uintptr_t)(data + 8 * k), 8); mats[nmat++] = mat_ref(mp); } }
        }
        sp.mat_count = (uint16_t)nmat;
        st.alive++;
        { uint64_t hs = fnv1a(&sp, sizeof(sp), 1469598103934665603ull); if (nmat) hs = fnv1a(mats, (size_t)nmat * 4, hs);
          if (g_keyframe || ent_new || hs != ee->h_spawn) {
              if (g_cold_nd && !ent_new) { g_miss[0]++; if (g_miss[0] <= 24) { uint32_t nw[10]; memcpy(nw, &sp, 40); char d[200]; int dl = 0; for (int q = 0; q < 10; q++) if (nw[q] != ee->c_sp[q]) dl += snprintf(d + dl, sizeof(d) - dl, " w%d:%x->%x", q, ee->c_sp[q], nw[q]); logf_("cold miss: eid=%x cls=%s kind=%u nmat %u -> %d diff:%s", eid, cn, (unsigned)kind, ee->c_nmat, nmat, d); } }
              ee->c_sfl = sfl; ee->c_nmat = (uint32_t)nmat; memcpy(ee->c_sp, &sp, 40);
              ee->h_spawn = hs;
              b_put(&S[SEC_ENTITY_SPAWN], &sp, sizeof(sp));
              if (nmat) { b_put(&S[SEC_ENTITY_SPAWN], mats, (size_t)nmat * 4); }
              b_pad8(&S[SEC_ENTITY_SPAWN]);
              g_sec_cnt[SEC_ENTITY_SPAWN]++; st.comps++;
          } }

        STG(8); /* transform */
        TmwTransform tr; memset(&tr, 0, sizeof(tr));
        tr.entity_id = eid;
        tr.dyn_flags = (p_bool_t(cp[CP_bVisible], o, 1) ? 1u : 0u) | (p_bool_t(cp[CP_bHiddenInGame], o, 0) ? 2u : 0u) | (p_bool_t(acp[CP_bHidden], actor, 0) ? 4u : 0u);
        tr.pos[0] = pos[0]; tr.pos[1] = pos[1]; tr.pos[2] = pos[2]; memcpy(tr.quat, quat, 16); tr.scale[0] = (float)scale[0]; tr.scale[1] = (float)scale[1]; tr.scale[2] = (float)scale[2];
        tr.bounds_r = 0; /* filled from Bounds.BoxExtent if the port needs it; 0 = unknown */
        { uint64_t hx = fnv1a(&tr.dyn_flags, sizeof(tr) - 4, 1469598103934665603ull);
          if (ent_new) tr.dyn_flags |= 8u; else if (hx != ee->h_xform) tr.dyn_flags |= 16u;   /* bit3 newly_spawned, bit4 moved_since_last_frame */
          if (g_keyframe || ent_new || hx != ee->h_xform) { if (g_cold_nd && !ent_new) g_miss[1]++; ee->h_xform = hx; b_put(&S[SEC_TRANSFORMS], &tr, sizeof(tr)); g_sec_cnt[SEC_TRANSFORMS]++; st.xforms++; } }

        STG(26);   /* 26 = cold classification + cold_setup; slot 8 = transform */
        /* cold tier classification (static, non-skinned, non-FX); re-evaluated on every full read */
        ee->cold = 0;
        if (g_cold_every > 1) {
            uint8_t mob = p_u8_t(cp[CP_Mobility], o, 255); int kk = (kind == ENT_STATIC_MESH) ? 0 : (kind == ENT_ISM) ? 1 : (kind == ENT_LIGHT) ? 2 : (kind == ENT_SKEL_MESH) ? 3 : (kind == ENT_NIAGARA || kind == ENT_CASCADE) ? 4 : 5;
            g_mobh[kk][mob > 3 ? 3 : mob]++;
            if (kk == 0 || kk == 1 || kk == 5) { ee->cold = (uint8_t)cold_setup(ee, o, actor, kind); if (!ee->cold) g_cold_fail[kk == 5 ? 2 : kk]++; }
        }
        if (ee->cold) g_cold_cls++;
        g_cold_full++;
        STG(9); /* skeleton: ComponentSpaceTransformsArray[2] at 0x608 / 0x618, 96-byte FTransform3d elements */
        if (kind == ENT_SKEL_MESH) {
            st.skinned++;
            for (int arr = 0; arr < 2; arr++) {
                if (0x608 + 16 * arr + 16 > cpsz) break;
                uint64_t data = 0; int32_t n = 0, mx = 0;
                memcpy(&data, (void *)(uintptr_t)(o + 0x608 + 16 * arr), 8);
                memcpy(&n, (void *)(uintptr_t)(o + 0x608 + 16 * arr + 8), 4);
                memcpy(&mx, (void *)(uintptr_t)(o + 0x608 + 16 * arr + 12), 4);
                if (!data || n <= 0 || n > 1024 || mx < n || mx > 4096) continue;
                int good = 1;
                for (int k = 0; k < n && good; k += (n > 8 ? n / 8 : 1)) {   /* spot-check quats (hot path: whole-array norm test every frame was 80 ms) */
                    double q[4]; memcpy(q, (void *)(uintptr_t)(data + (uint64_t)k * 96), 32);
                    double qn = q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3];
                    if (!(fabs(qn - 1.0) < 1e-2)) good = 0;
                }
                if (!good) continue;
                /* gate on the raw 96-byte FTransform3d array (the FTransform3d -> TmwBoneTRS conversion is deterministic) */
                { uint64_t hk = fnv1a((const void *)(uintptr_t)data, (size_t)n * 96, 1469598103934665603ull) ^ ((uint64_t)n * 0x9E3779B97F4A7C15ull);
                  if (g_keyframe || hk != ee->h_skel) {
                      ee->h_skel = hk;
                      Buf kb = {0}; TmwSkeletonHeader kh; memset(&kh, 0, sizeof(kh)); kh.entity_id = eid; kh.bone_count = (uint16_t)n; kh.morph_count = 0;
                      b_put(&kb, &kh, sizeof(kh));
                      for (int k = 0; k < n; k++) {
                          double d[12]; memcpy(d, (void *)(uintptr_t)(data + (uint64_t)k * 96), 96);
                          TmwBoneTRS b; memset(&b, 0, sizeof(b));
                          b.quat[0] = (float)d[0]; b.quat[1] = (float)d[1]; b.quat[2] = (float)d[2]; b.quat[3] = (float)d[3];
                          b.pos[0] = (float)d[4]; b.pos[1] = (float)d[5]; b.pos[2] = (float)d[6];
                          b.scale[0] = (float)d[8]; b.scale[1] = (float)d[9]; b.scale[2] = (float)d[10];
                          b_put(&kb, &b, sizeof(b));
                      }
                      b_pad8(&kb); b_put(&S[SEC_SKELETONS], kb.p, kb.n); g_sec_cnt[SEC_SKELETONS]++; st.skels++; free(kb.p);
                  } }
                break;   /* one array (the current read buffer that validates) */
            }
        }
        STG(10); /* lights */
        if (kind == ENT_LIGHT) {
            TmwLight L; memset(&L, 0, sizeof(L)); L.entity_id = eid;
            uint32_t type = 0;
            if (ci & CI_DIRLIGHT) type = 1; else if (ci & CI_SPOTLIGHT) type = 2; else if (ci & CI_RECTLIGHT) type = 3;
            uint32_t lf = type & 3u;
            if (p_bool_t(cp[CP_CastShadows], o, 1)) lf |= TMW_LIGHT_CAST_SHADOWS;
            if (p_bool_t(cp[CP_bUseInverseSquaredFalloff], o, 1)) lf |= TMW_LIGHT_INV_SQ_FALLOFF;
            if (p_bool_t(cp[CP_bUseTemperature], o, 0)) lf |= TMW_LIGHT_USE_TEMP;
            if (p_u8_t(cp[CP_Mobility], o, 0) == 2) lf |= TMW_LIGHT_MOVABLE;
            L.flags = lf;
            const TProp *lcp = cp[CP_LightColor];
            if (lcp && lcp->type == PT_STRUCT) { uint8_t c[4]; memcpy(c, (void *)(uintptr_t)(o + (uint32_t)lcp->offset), 4); L.color[0] = c[2] / 255.f; L.color[1] = c[1] / 255.f; L.color[2] = c[0] / 255.f; }
            else { L.color[0] = L.color[1] = L.color[2] = 1.0f; }
            L.intensity = p_f32_t(cp[CP_Intensity], o, 0); L.attenuation_radius = p_f32_t(cp[CP_AttenuationRadius], o, 0);
            L.inner_cone_rad = p_f32_t(cp[CP_InnerConeAngle], o, 0) * 0.0174532925f; L.outer_cone_rad = p_f32_t(cp[CP_OuterConeAngle], o, 0) * 0.0174532925f;
            L.source_radius = p_f32_t(cp[CP_SourceRadius], o, 0); L.source_length = p_f32_t(cp[CP_SourceLength], o, 0); L.rect_height = p_f32_t(cp[CP_SourceHeight], o, 0);
            L.temperature_k = p_f32_t(cp[CP_Temperature], o, 0); L.indirect_intensity = p_f32_t(cp[CP_IndirectLightingIntensity], o, 1);
            { uint64_t hl = fnv1a(&L, sizeof(L), 1469598103934665603ull); if (g_keyframe || hl != ee->h_light) { if (g_cold_nd) g_miss[2]++; ee->h_light = hl; b_put(&S[SEC_LIGHTS], &L, sizeof(L)); st.lights++; g_sec_cnt[SEC_LIGHTS]++; } }
        }
        STG(27);   /* 27 = fog/skylight checks; slot 10 = lights */
        /* fog / skylight */
        if (ci & CI_FOG) { emit_env_record(&S[SEC_ENV_STATE], o, FOG_FIELDS, 0); st.env++; }
        if (ci & CI_SKY) { emit_env_record(&S[SEC_ENV_STATE], o, SKY_FIELDS, 0); st.env++; }
        STG(11); /* decals */
        if (kind == ENT_DECAL) {
            TmwDecal dc; memset(&dc, 0, sizeof(dc)); dc.entity_id = eid; dc.material_id = mat_ref(p_obj_t(cp[CP_DecalMaterial], o));
            double sz[3] = {0, 0, 0}; p_vec3d_t(cp[CP_DecalSize], o, sz); dc.size[0] = (float)sz[0]; dc.size[1] = (float)sz[1]; dc.size[2] = (float)sz[2];
            dc.fade_alpha = 1.0f - p_f32_t(cp[CP_FadeScreenSize], o, 0); dc.sort_order = p_i32_t(cp[CP_SortOrder], o, 0);
            { uint64_t hd = fnv1a(&dc, sizeof(dc), 1469598103934665603ull); if (g_keyframe || hd != ee->h_decal) { if (g_cold_nd) g_miss[3]++; ee->h_decal = hd; b_put(&S[SEC_DECALS], &dc, sizeof(dc)); st.decals++; g_sec_cnt[SEC_DECALS]++; } }
        }
        STG(12); /* FX component state */
        if (kind == ENT_NIAGARA || kind == ENT_CASCADE) {
            Buf fb = {0}; TmwFxHeader fh; memset(&fh, 0, sizeof(fh)); fh.entity_id = eid; fh.system_asset_id = primary;
            uint32_t fxep = 0; int fxact = p_bool_t(cp[CP_bIsActive], o, 0);
            fh.age_s = fx_age_s(eid, fxact, fx_now, &fxep); fh.reset_epoch = fxep;
            uint32_t ff = 0;
            if (fxact) ff |= TMW_FX_ACTIVE;
            if (p_bool_t(cp[CP_bAutoActivate], o, 0)) ff |= TMW_FX_AUTO_ACTIVATE;
            fh.flags = ff; fh.scalar_count = 0; fh.vector_count = 0;
            { TmwFxHeader hq = fh; hq.age_s = floorf(fh.age_s * 20.0f + 0.5f) / 20.0f;   /* age quantised to 1/20 s for the gate */
              uint64_t hf = fnv1a(&hq, sizeof(hq), 1469598103934665603ull);
              if (g_keyframe || hf != ee->h_fx) {
                  ee->h_fx = hf;
                  b_put(&fb, &fh, sizeof(fh)); b_pad8(&fb);
                  b_put(&S[SEC_NIAGARA_CPU], fb.p, fb.n); g_sec_cnt[SEC_NIAGARA_CPU]++;
              }
              free(fb.p); }
            if (kind == ENT_NIAGARA) st.niagara++; else st.cascade++;
        }
        if (kind == ENT_SCENE_CAPTURE) {
            TmwSceneCapture sc; memset(&sc, 0, sizeof(sc)); sc.entity_id = eid;
            uint64_t rt = p_obj_t(cp[CP_TextureTarget], o); char rp[1024] = ""; if (rt) obj_path_str(rt, rp, sizeof(rp)); sc.rt_asset_id = asset_id(ASSET_RT, rp);
            sc.fov_deg = p_f32_t(cp[CP_FOVAngle], o, 90); sc.width = 0; sc.height = 0;
            { uint64_t hc = fnv1a(&sc, sizeof(sc), 1469598103934665603ull); if (g_keyframe || hc != ee->h_cap) { ee->h_cap = hc; b_put(&S[SEC_SCENE_CAPTURES], &sc, sizeof(sc)); st.caps++; g_sec_cnt[SEC_SCENE_CAPTURES]++; } }
        }
        STG(13); /* custom primitive data */
        {
            const TProp *cd = cp[CP_CustomPrimitiveData];
            if (cd && cd->type == PT_ARRAY) {
                Buf cb = {0}; uint32_t n = 0; /* FVector4-ish? CustomPrimitiveData.FData is TArray<float> inside struct; read raw floats if it is float array */
                uint64_t data = 0; int32_t numv = 0; memcpy(&data, (void *)(uintptr_t)(o + (uint32_t)cd->offset), 8); memcpy(&numv, (void *)(uintptr_t)(o + (uint32_t)cd->offset + 8), 4);
                uint64_t inner = 0; memcpy(&inner, (void *)(uintptr_t)(cd->field + 0x78), 8);
                char tb[128] = ""; if (inner) { uint64_t fc; memcpy(&fc, (void *)(uintptr_t)(inner + 8), 8); if (fc) fname_str(fc, tb, sizeof(tb), NULL, NULL); }
                if (data && numv > 0 && numv <= 1024 && !strcmp(tb, "FloatProperty")) {
                    n = (uint32_t)numv; b_put(&cb, &eid, 4); b_put(&cb, &n, 4); b_put(&cb, data, (size_t)n * 4); b_pad8(&cb);
                    TmwCustomPrimHeader ch; ch.entity_id = eid; ch.float_count = n; memcpy(cb.p, &ch, sizeof(ch));
                    { uint64_t hc = fnv1a(cb.p, cb.n, 1469598103934665603ull); if (g_keyframe || hc != ee->h_cpd) { if (g_cold_nd) g_miss[5]++; ee->h_cpd = hc; b_put(&S[SEC_CUSTOM_PRIM_DATA], cb.p, cb.n); g_sec_cnt[SEC_CUSTOM_PRIM_DATA]++; } }
                }
                free(cb.p);
            }
        }
    }

    if (g_hap_pending) { b_put(&S[SEC_HAPTICS], &g_hap, sizeof(g_hap)); g_sec_cnt[SEC_HAPTICS]++; g_hap_pending = 0; }
    STG(14);   /* 14 = walk-done log + ent_sweep */
    if (g_log_all) logf_("snap_write: walk done at obj %u comps=%d", g_snap_i, st.comps); g_snap_i = 0xFFFFFFFFu;
    QueryPerformanceCounter(&tq15);
    ent_sweep();
    STG(15);   /* 15 = whole-section hashes (widgets, levels) */
    /* sections that are cheaper to hash whole than per entity: emit only when changed (or on a keyframe) */
    { uint64_t hw = S[SEC_WIDGETS].n ? fnv1a(S[SEC_WIDGETS].p, S[SEC_WIDGETS].n, 1469598103934665603ull) : 0;
      if (!g_keyframe && hw == g_h_widgets) { S[SEC_WIDGETS].n = 0; g_sec_cnt[SEC_WIDGETS] = 0; } else g_h_widgets = hw; }
    { uint64_t hl2 = S[SEC_LEVELS].n ? fnv1a(S[SEC_LEVELS].p, S[SEC_LEVELS].n, 1469598103934665603ull) : 0;
      if (!g_keyframe && hl2 == g_h_levels) { S[SEC_LEVELS].n = 0; g_sec_cnt[SEC_LEVELS] = 0; } else g_h_levels = hl2; }
    STG(16);   /* 16 = MPC params (collected in the main loop) */
    for (int i = 0; i < g_nmpc_cur; i++) { emit_mid_params(g_mpc_cur[i], SEC_MPCS, &S[SEC_MPCS]); g_sec_cnt[SEC_MPCS]++; }
    STG(17);   /* 17 = MID loop */
    /* MID params: new MIDs only (all on a keyframe) */
    for (int i = 0; i < g_nmids; i++) {
        if (!g_keyframe && g_mids[i].emitted_frame != 0) continue;   /* already declared earlier */
        emit_mid_params(g_mids[i].obj, SEC_MIDS, &S[SEC_MIDS]); g_sec_cnt[SEC_MIDS]++; g_mids[i].emitted_frame = g_cur_frame;
    }
    STG(18);   /* 18 = views + assets_build_decl */

    /* views + levels already built; assemble */
    if (have_cam) { b_put(&S[SEC_VIEWS], &views, sizeof(views)); g_sec_cnt[SEC_VIEWS] = 1; }
    assets_build_decl();
    g_sec[SEC_ASSET_DECL] = g_sec_asset;
    STG(19);   /* 19 = section table + blob alloc + section copies */

    TmwSectionEntry ents[24]; int nent = 0;
    size_t total = sizeof(TmwFrameHeader) + 24 * sizeof(TmwSectionEntry);
    for (int t = 1; t < 21; t++) {
        if (t == SEC_ASSET_DECL) continue;
        if (g_sec[t].n == 0) continue;
        while (g_sec[t].n & 7) b_put(&g_sec[t], "\0", 1);
        ents[nent].type = (uint32_t)t; ents[nent].count = g_sec_cnt[t]; ents[nent].offset = (uint32_t)total; ents[nent].byte_size = (uint32_t)g_sec[t].n;
        nent++; total += g_sec[t].n;
    }
    if (g_sec[SEC_ASSET_DECL].n) {
        while (g_sec[SEC_ASSET_DECL].n & 7) b_put(&g_sec[SEC_ASSET_DECL], "\0", 1);
        ents[nent].type = SEC_ASSET_DECL; ents[nent].count = g_asset_decl_cnt; ents[nent].offset = (uint32_t)total; ents[nent].byte_size = (uint32_t)g_sec[SEC_ASSET_DECL].n;
        nent++; total += g_sec[SEC_ASSET_DECL].n;
    }
    uint8_t *blob = (uint8_t *)calloc(1, total);
    TmwFrameHeader h; memset(&h, 0, sizeof(h));
    h.magic = TMW_MAGIC; h.version = TMW_VERSION; h.flags = flags; h.section_count = (uint32_t)nent;
    h.frame_id = (uint64_t)g_cur_frame; h.ue_frame_counter = 0;
    { static double last_wt; double dt = (fx_now >= last_wt) ? fx_now - last_wt : 0.0; if (dt > 1.0) dt = 1.0;
      h.world_time_s = fx_now; h.real_time_s = fx_now; h.delta_time_s = (float)(g_frame_ctr > 1 ? dt : 0.0); last_wt = fx_now; }
    h.total_bytes = (uint32_t)total;
    memcpy(blob, &h, sizeof(h));
    memcpy(blob + sizeof(h), ents, (size_t)nent * sizeof(TmwSectionEntry));
    for (int k = 0; k < nent; k++) memcpy(blob + ents[k].offset, g_sec[ents[k].type].p, ents[k].byte_size);
    STG(20);   /* 20 = crc32 over the blob */
    h.crc32 = crc32_buf(blob + sizeof(h), total - sizeof(h));
    memcpy(blob, &h, sizeof(h));
    STG(21);   /* 21 = shm_publish + tcp_publish */
    shm_publish(blob, total, (uint64_t)g_cur_frame);
    tcp_publish(blob, total, (uint64_t)g_cur_frame);
    STG(22);   /* 22 = snapshot file write (only when a path was given) */
    FILE *f = NULL; int ok = 1;
    if (path && path[0]) { f = fopen(path, "wb"); if (f) { ok = fwrite(blob, 1, total, f) == total; fclose(f); } else ok = 0; }
    STG(23);   /* 23 = free(blob) */
    free(blob);
    STG(24);   /* 24 = end (timers still on) */
    QueryPerformanceCounter(&tq2); g_stg_on = 0; g_oc_on = 0;
    if (g_log_snap && g_stg_env) { char sb[512]; int sl = 0; for (int k = 0; k < 32; k++) if (g_stg_ms[k] >= 0.05) sl += snprintf(sb + sl, sizeof(sb) - sl, " s%d=%.1f", k, g_stg_ms[k]); logf_("snap stages ms:%s logf=%.1f", sb, g_logf_ms); }
    if (g_cold_every > 1 && g_keyframe) { static const char *kn[6] = { "static", "ism", "light", "skel", "fx", "other" };
        for (int k = 0; k < 6; k++) logf_("mobility %s: Static=%llu Stationary=%llu Movable=%llu other=%llu (cold setup failed: %llu)", kn[k], (unsigned long long)g_mobh[k][0], (unsigned long long)g_mobh[k][1], (unsigned long long)g_mobh[k][2], (unsigned long long)g_mobh[k][3], (unsigned long long)(k < 3 ? g_cold_fail[k] : 0)); }
    if (g_cold_every > 1 && g_log_snap) logf_("cold tier: skipped=%llu full=%llu newly_cold=%llu | would-miss(cum) spawn=%llu xform=%llu light=%llu decal=%llu ism=%llu cpd=%llu", (unsigned long long)g_cold_skipped, (unsigned long long)g_cold_full, (unsigned long long)g_cold_cls,
        (unsigned long long)g_miss[0], (unsigned long long)g_miss[1], (unsigned long long)g_miss[2], (unsigned long long)g_miss[3], (unsigned long long)g_miss[4], (unsigned long long)g_miss[5]);
    if (g_chk) logf_("cache check: ids compared=%llu bad=%llu | find_prop compared=%llu bad=%llu | obj_class compared=%llu bad=%llu", (unsigned long long)g_chk_n, (unsigned long long)g_chk_bad,
        (unsigned long long)g_chk_fp_n, (unsigned long long)g_chk_fp_bad, (unsigned long long)g_chk_oc_n, (unsigned long long)g_chk_oc_bad);
    if (g_log_snap) { LARGE_INTEGER fq; QueryPerformanceFrequency(&fq);
      double ms_walk = 1000.0 * (double)(tq1.QuadPart - tq0.QuadPart) / (double)fq.QuadPart, ms_all = 1000.0 * (double)(tq2.QuadPart - tq0.QuadPart) / (double)fq.QuadPart, ms_loop = 1000.0 * (double)(tq15.QuadPart - tq1.QuadPart) / (double)fq.QuadPart;
      logf_("snapshot %s: %zu bytes ok=%d %s frame=%u | emitted comps=%d alive=%d xform=%d skel=%d | live skinned=%d niagara=%d cascade=%d lights=%d decals=%d widgets=%d mids=%d levels=%d env=%d ism=%d caps=%d assets=%d envprops=%u | walk %.1f loop %.1f total %.1f ms logf_total=%.1f",
          (path && path[0]) ? path : "(stream)", total, ok, g_keyframe ? "KEYFRAME" : "delta", g_cur_frame, st.comps, st.alive, st.xforms, st.skels, st.skinned, st.niagara, st.cascade, st.lights, st.decals, st.widgets, st.mids, st.levels, st.env, st.ism, st.caps, g_nassets, st_env_props, ms_walk, ms_loop, ms_all, g_logf_ms); }
    return ok;
}

#endif /* TMW_SNAP_H */
