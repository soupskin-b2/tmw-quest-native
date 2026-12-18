/* tmwxr: headless OpenXR 1.x runtime (Windows DLL, D3D11 only) for measuring the game's real VR path.
 *
 * Reports a Quest 3-like HMD (2 views, 1680x1760 recommended, 72 Hz, fixed head pose), accepts the
 * app's D3D11 swapchains, paces frames, limits frames in flight to 2, and logs CPU fps + GPU time per
 * frame (D3D11 timestamp queries between consecutive xrEndFrame calls). Optionally dumps the left eye.
 * Nothing is displayed. Step 2 replaces the backend with a bridge to the headset's own runtime.
 *
 * Env: TMWXR_LOG (log path), TMWXR_RES=WxH, TMWXR_HZ, TMWXR_FOV="l,r,u,d" (left eye, degrees),
 *      TMWXR_IPD (m), TMWXR_HEIGHT (m), TMWXR_UNTHROTTLED=1, TMWXR_DUMP_EVERY=N, TMWXR_DUMP_DIR,
 *      TMWXR_DUMP_FULL=1 (dump the whole swapchain texture instead of the first view rect),
 *      TMWXR_STATS_EVERY=frames (default 72).
 */
#define COBJMACROS
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D11
#include <windows.h>
#include <unknwn.h>
#include <d3d11.h>
#include <dxgi.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <openxr/openxr_loader_negotiation.h>
#include "../hybrid/contract/tmw_contract.h"

#define EXPORT __declspec(dllexport)
#define MAX_PATHS 4096
#define NUM_IMAGES 3
#define NQ 4

/* ------------------------------------------------------------------ config, log, time */
static struct {
    uint32_t w, h;
    double hz;
    float fov[4]; /* left eye: angleLeft, angleRight, angleUp, angleDown (radians) */
    float ipd, height;
    int unthrottled, dump_every, stats_every, dump_full;
    char dump_dir[MAX_PATH];
} cfg;
static FILE *g_log;
static CRITICAL_SECTION g_cs;
static LARGE_INTEGER g_qpf;

static void xlog(const char *fmt, ...) {
    if (!g_log) return;
    SYSTEMTIME t; GetLocalTime(&t);
    EnterCriticalSection(&g_cs);
    fprintf(g_log, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list a; va_start(a, fmt); vfprintf(g_log, fmt, a); va_end(a);
    fputc('\n', g_log); fflush(g_log);
    LeaveCriticalSection(&g_cs);
}
static const char *envs(const char *n, char *buf, DWORD sz) {
    DWORD r = GetEnvironmentVariableA(n, buf, sz);
    return (r > 0 && r < sz) ? buf : NULL;
}

static XrTime now_ns(void) {
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    return (XrTime)((c.QuadPart / g_qpf.QuadPart) * 1000000000LL + (c.QuadPart % g_qpf.QuadPart) * 1000000000LL / g_qpf.QuadPart);
}
static long long g_n_wait, g_n_locview, g_n_sync, g_n_end, g_nf_t0, g_n_locspace, g_n_poll, g_n_ticks;
static void fl_tick(const char *who) { (void)who; long long n = ++g_n_ticks; if ((n % 72) == 1) { long long t1 = now_ns();
    if (g_nf_t0 > 0) xlog("FRAMELOOP: ticks=%lld wait=%lld locviews=%lld locspace=%lld sync=%lld poll=%lld end=%lld in %.0f ms (%.1f/s)",
        n, g_n_wait, g_n_locview, g_n_locspace, g_n_sync, g_n_poll, g_n_end, (double)(t1 - g_nf_t0) / 1e6, 72000.0 * 1e6 / (double)(t1 - g_nf_t0));
    g_nf_t0 = t1; } }


static void sleep_until(XrTime t) {
    for (;;) {
        XrTime n = now_ns();
        if (n >= t) return;
        XrTime d = t - n;
        if (d > 2000000) Sleep((DWORD)((d - 1500000) / 1000000));
        else SwitchToThread();
    }
}

static void load_config(void) {
    char b[MAX_PATH];
    const float D = 3.14159265f / 180.0f;
    cfg.w = 1680; cfg.h = 1760; cfg.hz = 72.0;
    /* ESTIMATE of Quest 3 per-eye FOV; replaced by the real runtime's values in the bridge. */
    cfg.fov[0] = -52.0f * D; cfg.fov[1] = 42.0f * D; cfg.fov[2] = 46.0f * D; cfg.fov[3] = -50.0f * D;
    cfg.ipd = 0.063f; cfg.height = 1.65f; cfg.stats_every = 72;
    if (envs("TMWXR_RES", b, sizeof b)) sscanf(b, "%ux%u", &cfg.w, &cfg.h);
    if (envs("TMWXR_HZ", b, sizeof b)) cfg.hz = atof(b);
    if (envs("TMWXR_FOV", b, sizeof b)) {
        float f[4];
        if (sscanf(b, "%f,%f,%f,%f", &f[0], &f[1], &f[2], &f[3]) == 4)
            for (int i = 0; i < 4; i++) cfg.fov[i] = f[i] * D;
    }
    if (envs("TMWXR_IPD", b, sizeof b)) cfg.ipd = (float)atof(b);
    if (envs("TMWXR_HEIGHT", b, sizeof b)) cfg.height = (float)atof(b);
    if (envs("TMWXR_UNTHROTTLED", b, sizeof b)) cfg.unthrottled = atoi(b);
    if (envs("TMWXR_DUMP_EVERY", b, sizeof b)) cfg.dump_every = atoi(b);
    if (envs("TMWXR_DUMP_FULL", b, sizeof b)) cfg.dump_full = atoi(b);
    if (envs("TMWXR_STATS_EVERY", b, sizeof b)) cfg.stats_every = atoi(b) > 0 ? atoi(b) : 72;
    if (!envs("TMWXR_DUMP_DIR", cfg.dump_dir, sizeof cfg.dump_dir)) cfg.dump_dir[0] = 0;
}

/* ------------------------------------------------------------------ objects */
typedef struct { int magic; } Instance;
typedef struct {
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    ID3D11Query *qdis[NQ], *qts[NQ], *qev[NQ];
    XrSessionState state;
    XrTime last_wake;
    int64_t frame;
    /* stats window */
    XrTime win_start; int win_frames; double win_gpu_ms; int win_gpu_n; double win_gpu_max;
} Session;
typedef struct { int action; XrReferenceSpaceType type; XrPosef pose; int hand; int grip; } Space;
typedef struct {
    ID3D11Texture2D *img[NUM_IMAGES];
    uint32_t n, next, w, h, arr, mips;
    int64_t fmt;
    int depth;
} Swapchain;
typedef struct { int dummy; } ActionSet;
typedef struct { int dummy; XrActionType type; char name[64]; int logged; } Action;

static char *g_paths[MAX_PATHS];
static uint32_t g_npaths;
static XrEventDataSessionStateChanged g_events[32];
static uint32_t g_ev_head, g_ev_tail;
static Session *g_session;

static void push_state(Session *s, XrSessionState st) {
    EnterCriticalSection(&g_cs);
    XrEventDataSessionStateChanged *e = &g_events[g_ev_tail % 32];
    memset(e, 0, sizeof *e);
    e->type = XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED;
    e->session = (XrSession)s; e->state = st; e->time = now_ns();
    g_ev_tail++;
    s->state = st;
    LeaveCriticalSection(&g_cs);
    xlog("session state -> %d", (int)st);
}

#define TWO_CALL(capIn, cntOut, arr, src, n) do { \
    *(cntOut) = (n); \
    if ((capIn) == 0) return XR_SUCCESS; \
    if ((capIn) < (n)) return XR_ERROR_SIZE_INSUFFICIENT; \
    for (uint32_t _i = 0; _i < (n); _i++) (arr)[_i] = (src)[_i]; \
    return XR_SUCCESS; } while (0)

/* ------------------------------------------------------------------ instance */
static const char *k_exts[] = { XR_KHR_D3D11_ENABLE_EXTENSION_NAME, XR_KHR_COMPOSITION_LAYER_DEPTH_EXTENSION_NAME };
#define NEXTS (sizeof k_exts / sizeof k_exts[0])

static XRAPI_ATTR XrResult XRAPI_CALL x_EnumerateApiLayerProperties(uint32_t cap, uint32_t *cnt, XrApiLayerProperties *p) {
    (void)cap; (void)p; *cnt = 0; return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_EnumerateInstanceExtensionProperties(const char *layer, uint32_t cap, uint32_t *cnt, XrExtensionProperties *p) {
    (void)layer;
    *cnt = NEXTS;
    if (cap == 0) return XR_SUCCESS;
    if (cap < NEXTS) return XR_ERROR_SIZE_INSUFFICIENT;
    for (uint32_t i = 0; i < NEXTS; i++) {
        strncpy(p[i].extensionName, k_exts[i], XR_MAX_EXTENSION_NAME_SIZE - 1);
        p[i].extensionVersion = 1;
    }
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_CreateInstance(const XrInstanceCreateInfo *ci, XrInstance *out) {
    xlog("xrCreateInstance app='%s' engine='%s' api=%u.%u", ci->applicationInfo.applicationName, ci->applicationInfo.engineName,
         (unsigned)XR_VERSION_MAJOR(ci->applicationInfo.apiVersion), (unsigned)XR_VERSION_MINOR(ci->applicationInfo.apiVersion));
    for (uint32_t i = 0; i < ci->enabledExtensionCount; i++) {
        int ok = 0;
        for (uint32_t j = 0; j < NEXTS; j++) ok |= !strcmp(ci->enabledExtensionNames[i], k_exts[j]);
        xlog("  extension %s%s", ci->enabledExtensionNames[i], ok ? "" : " (NOT SUPPORTED)");
        if (!ok) return XR_ERROR_EXTENSION_NOT_PRESENT;
    }
    Instance *in = calloc(1, sizeof *in);
    in->magic = 0x584d5754;
    *out = (XrInstance)in;
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_DestroyInstance(XrInstance i) { xlog("xrDestroyInstance"); free((void *)i); return XR_SUCCESS; }

static XRAPI_ATTR XrResult XRAPI_CALL x_GetInstanceProperties(XrInstance i, XrInstanceProperties *p) {
    (void)i; p->runtimeVersion = XR_MAKE_VERSION(0, 1, 0);
    strncpy(p->runtimeName, "tmwxr headless (Quest 3 profile)", XR_MAX_RUNTIME_NAME_SIZE - 1);
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_PollEvent(XrInstance i, XrEventDataBuffer *b) {
    ++g_n_poll;
    (void)i;
    XrResult r = XR_EVENT_UNAVAILABLE;
    EnterCriticalSection(&g_cs);
    if (g_ev_head != g_ev_tail) {
        memcpy(b, &g_events[g_ev_head % 32], sizeof(XrEventDataSessionStateChanged));
        g_ev_head++; r = XR_SUCCESS;
    }
    LeaveCriticalSection(&g_cs);
    return r;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_ResultToString(XrInstance i, XrResult v, char buf[XR_MAX_RESULT_STRING_SIZE]) {
    (void)i; snprintf(buf, XR_MAX_RESULT_STRING_SIZE, v >= 0 ? "XR_SUCCESS_%d" : "XR_ERROR_%d", (int)v); return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_StructureTypeToString(XrInstance i, XrStructureType v, char buf[XR_MAX_STRUCTURE_NAME_SIZE]) {
    (void)i; snprintf(buf, XR_MAX_STRUCTURE_NAME_SIZE, "XR_TYPE_%d", (int)v); return XR_SUCCESS;
}

/* ------------------------------------------------------------------ system */
static XRAPI_ATTR XrResult XRAPI_CALL x_GetSystem(XrInstance i, const XrSystemGetInfo *gi, XrSystemId *id) {
    (void)i;
    if (gi->formFactor != XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY) return XR_ERROR_FORM_FACTOR_UNSUPPORTED;
    *id = 1; return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_GetSystemProperties(XrInstance i, XrSystemId id, XrSystemProperties *p) {
    (void)i; (void)id;
    p->systemId = 1; p->vendorId = 0x2833;
    strncpy(p->systemName, "Meta Quest 3 (tmwxr headless)", XR_MAX_SYSTEM_NAME_SIZE - 1);
    p->graphicsProperties.maxSwapchainImageWidth = 4096;
    p->graphicsProperties.maxSwapchainImageHeight = 4096;
    p->graphicsProperties.maxLayerCount = 16;
    p->trackingProperties.orientationTracking = XR_TRUE;
    p->trackingProperties.positionTracking = XR_TRUE;
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_EnumerateEnvironmentBlendModes(XrInstance i, XrSystemId id, XrViewConfigurationType t, uint32_t cap, uint32_t *cnt, XrEnvironmentBlendMode *m) {
    (void)i; (void)id; (void)t;
    static const XrEnvironmentBlendMode k[] = { XR_ENVIRONMENT_BLEND_MODE_OPAQUE };
    TWO_CALL(cap, cnt, m, k, 1u);
}

static XRAPI_ATTR XrResult XRAPI_CALL x_EnumerateViewConfigurations(XrInstance i, XrSystemId id, uint32_t cap, uint32_t *cnt, XrViewConfigurationType *t) {
    (void)i; (void)id;
    static const XrViewConfigurationType k[] = { XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO };
    TWO_CALL(cap, cnt, t, k, 1u);
}

static XRAPI_ATTR XrResult XRAPI_CALL x_GetViewConfigurationProperties(XrInstance i, XrSystemId id, XrViewConfigurationType t, XrViewConfigurationProperties *p) {
    (void)i; (void)id;
    if (t != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO) return XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
    p->viewConfigurationType = t; p->fovMutable = XR_FALSE;
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_EnumerateViewConfigurationViews(XrInstance i, XrSystemId id, XrViewConfigurationType t, uint32_t cap, uint32_t *cnt, XrViewConfigurationView *v) {
    (void)i; (void)id;
    if (t != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO) return XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
    *cnt = 2;
    if (cap == 0) return XR_SUCCESS;
    if (cap < 2) return XR_ERROR_SIZE_INSUFFICIENT;
    for (int k = 0; k < 2; k++) {
        v[k].recommendedImageRectWidth = cfg.w; v[k].recommendedImageRectHeight = cfg.h;
        v[k].maxImageRectWidth = 4096; v[k].maxImageRectHeight = 4096;
        v[k].recommendedSwapchainSampleCount = 1; v[k].maxSwapchainSampleCount = 4;
    }
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_GetD3D11GraphicsRequirementsKHR(XrInstance i, XrSystemId id, XrGraphicsRequirementsD3D11KHR *r) {
    (void)i; (void)id;
    IDXGIFactory1 *f = NULL; IDXGIAdapter1 *a = NULL;
    memset(&r->adapterLuid, 0, sizeof r->adapterLuid);
    if (SUCCEEDED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&f))) {
        if (SUCCEEDED(IDXGIFactory1_EnumAdapters1(f, 0, &a))) {
            DXGI_ADAPTER_DESC1 d; IDXGIAdapter1_GetDesc1(a, &d);
            r->adapterLuid = d.AdapterLuid;
            xlog("graphics requirements: adapter '%ls' luid %08lx:%08lx", d.Description, d.AdapterLuid.HighPart, d.AdapterLuid.LowPart);
            IDXGIAdapter1_Release(a);
        }
        IDXGIFactory1_Release(f);
    }
    r->minFeatureLevel = D3D_FEATURE_LEVEL_11_0;
    return XR_SUCCESS;
}

/* ------------------------------------------------------------------ session */
static XRAPI_ATTR XrResult XRAPI_CALL x_CreateSession(XrInstance i, const XrSessionCreateInfo *ci, XrSession *out) {
    (void)i;
    const XrBaseInStructure *n = ci->next;
    const XrGraphicsBindingD3D11KHR *gb = NULL;
    for (; n; n = n->next)
        if (n->type == XR_TYPE_GRAPHICS_BINDING_D3D11_KHR) gb = (const XrGraphicsBindingD3D11KHR *)n;
    if (!gb || !gb->device) { xlog("xrCreateSession: no D3D11 binding"); return XR_ERROR_GRAPHICS_DEVICE_INVALID; }
    Session *s = calloc(1, sizeof *s);
    s->dev = gb->device; ID3D11Device_AddRef(s->dev);
    g_session = s;
    xlog("xrCreateSession ok (device %p, feature level %x)", (void *)s->dev, (unsigned)ID3D11Device_GetFeatureLevel(s->dev));
    *out = (XrSession)s;
    push_state(s, XR_SESSION_STATE_IDLE);
    push_state(s, XR_SESSION_STATE_READY);
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_DestroySession(XrSession h) {
    Session *s = (Session *)h;
    xlog("xrDestroySession after %lld frames", (long long)s->frame);
    for (int k = 0; k < NQ; k++) {
        if (s->qdis[k]) ID3D11Query_Release(s->qdis[k]);
        if (s->qts[k]) ID3D11Query_Release(s->qts[k]);
        if (s->qev[k]) ID3D11Query_Release(s->qev[k]);
    }
    if (s->ctx) ID3D11DeviceContext_Release(s->ctx);
    if (s->dev) ID3D11Device_Release(s->dev);
    if (g_session == s) g_session = NULL;
    free(s);
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_BeginSession(XrSession h, const XrSessionBeginInfo *bi) {
    Session *s = (Session *)h;
    xlog("xrBeginSession viewConfig=%d", (int)bi->primaryViewConfigurationType);
    push_state(s, XR_SESSION_STATE_SYNCHRONIZED);
    push_state(s, XR_SESSION_STATE_VISIBLE);
    push_state(s, XR_SESSION_STATE_FOCUSED);
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_EndSession(XrSession h) {
    Session *s = (Session *)h;
    push_state(s, XR_SESSION_STATE_IDLE);
    push_state(s, XR_SESSION_STATE_EXITING);
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_RequestExitSession(XrSession h) {
    Session *s = (Session *)h;
    push_state(s, XR_SESSION_STATE_STOPPING);
    return XR_SUCCESS;
}

/* ------------------------------------------------------------------ spaces */
static float space_y(const Space *s) {
    if (s->action) return cfg.height;
    switch (s->type) {
    case XR_REFERENCE_SPACE_TYPE_STAGE: return 0.0f;
    default: return cfg.height; /* LOCAL origin and VIEW at head height above the floor */
    }
}

/* ---- XR bridge shm: tmw_export.dll (same process) publishes the Godot OpenXR session state ---- */
static HANDLE g_xrb_map; static TmwXrBridgeState *g_xrb;
static TmwXrBridgeState *xrb(void) {
    if (g_xrb) return g_xrb;
    static uint64_t last_try;
    uint64_t now = (uint64_t)now_ns();
    if (last_try && now - last_try < 500000000ull) return NULL;
    last_try = now ? now : 1;
    HANDLE h = OpenFileMappingA(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, TMW_XRB_NAME);
    if (!h) return NULL;
    TmwXrBridgeState *m = (TmwXrBridgeState *)MapViewOfFile(h, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0);
    if (!m || m->magic != TMW_XRB_MAGIC) { if (m) UnmapViewOfFile(m); CloseHandle(h); return NULL; }
    g_xrb_map = h; g_xrb = m;
    xlog("xr bridge: attached %s (seq=%u tracking=%u)", TMW_XRB_NAME, m->seq, m->tracking);
    return g_xrb;
}
static int xb_read(TmwXrBridgeState *out) {
    TmwXrBridgeState *m = xrb();
    if (!m) return 0;
    for (int k = 0; k < 4; k++) {
        uint32_t s1 = *(volatile uint32_t *)&m->seq;
        if (!s1) return 0;
        *out = *m;
        if (*(volatile uint32_t *)&m->seq == s1) return 1;
    }
    return 0;
}
static void qmul(const float a[4], const float b[4], float o[4]) {
    float r[4];
    r[0] = a[3]*b[0] + a[0]*b[3] + a[1]*b[2] - a[2]*b[1];
    r[1] = a[3]*b[1] - a[0]*b[2] + a[1]*b[3] + a[2]*b[0];
    r[2] = a[3]*b[2] + a[0]*b[1] - a[1]*b[0] + a[2]*b[3];
    r[3] = a[3]*b[3] - a[0]*b[0] - a[1]*b[1] - a[2]*b[2];
    memcpy(o, r, sizeof r);
}
static void qrot(const float q[4], const double v[3], double o[3]) {
    double qx = q[0], qy = q[1], qz = q[2], qw = q[3];
    double tx = 2.0 * (qy * v[2] - qz * v[1]), ty = 2.0 * (qz * v[0] - qx * v[2]), tz = 2.0 * (qx * v[1] - qy * v[0]);
    o[0] = v[0] + qw * tx + (qy * tz - qz * ty);
    o[1] = v[1] + qw * ty + (qz * tx - qx * tz);
    o[2] = v[2] + qw * tz + (qx * ty - qy * tx);
}
/* Space origin in stage space: stage at the floor, LOCAL/VIEW raised to head height (tmwxr's fixed-pose convention);
 * a VIEW space sits on the live head pose when the bridge has one. */
static void base_origin(const Space *b, const XrPosef *head, double pos[3], float quat[4]) {
    float bo[4] = { b->pose.orientation.x, b->pose.orientation.y, b->pose.orientation.z, b->pose.orientation.w };
    if (b->type == XR_REFERENCE_SPACE_TYPE_VIEW && !b->action && head) {
        pos[0] = head->position.x; pos[1] = head->position.y; pos[2] = head->position.z;
        float hq[4] = { head->orientation.x, head->orientation.y, head->orientation.z, head->orientation.w };
        float tmp[4]; qmul(bo, hq, tmp); memcpy(quat, tmp, sizeof tmp);
        return;
    }
    pos[0] = b->pose.position.x; pos[1] = b->pose.position.y + space_y(b); pos[2] = b->pose.position.z;
    memcpy(quat, bo, sizeof bo);
}
static void pose_to_base(const Space *b, const XrPosef *head, const double wp[3], const float wq[4], XrPosef *out) {
    double bp[3]; float bq[4]; base_origin(b, head, bp, bq);
    double rel[3] = { wp[0] - bp[0], wp[1] - bp[1], wp[2] - bp[2] };
    float bi[4] = { -bq[0], -bq[1], -bq[2], bq[3] };
    double rp[3]; qrot(bi, rel, rp);
    float rq[4]; qmul(bi, wq, rq);
    out->position = (XrVector3f){ (float)rp[0], (float)rp[1], (float)rp[2] };
    out->orientation = (XrQuaternionf){ rq[0], rq[1], rq[2], rq[3] };
}
static void bridge_head(const TmwXrBridgeState *st, XrPosef *out) {
    out->position = (XrVector3f){ (float)st->head.pos[0], (float)st->head.pos[1], (float)st->head.pos[2] };
    out->orientation = (XrQuaternionf){ st->head.quat[0], st->head.quat[1], st->head.quat[2], st->head.quat[3] };
}

static XRAPI_ATTR XrResult XRAPI_CALL x_EnumerateReferenceSpaces(XrSession h, uint32_t cap, uint32_t *cnt, XrReferenceSpaceType *t) {
    (void)h;
    static const XrReferenceSpaceType k[] = { XR_REFERENCE_SPACE_TYPE_VIEW, XR_REFERENCE_SPACE_TYPE_LOCAL, XR_REFERENCE_SPACE_TYPE_STAGE };
    TWO_CALL(cap, cnt, t, k, 3u);
}

static XRAPI_ATTR XrResult XRAPI_CALL x_CreateReferenceSpace(XrSession h, const XrReferenceSpaceCreateInfo *ci, XrSpace *out) {
    (void)h;
    Space *s = calloc(1, sizeof *s);
    s->type = ci->referenceSpaceType; s->pose = ci->poseInReferenceSpace;
    xlog("xrCreateReferenceSpace type=%d offset=(%.3f,%.3f,%.3f)", (int)s->type, s->pose.position.x, s->pose.position.y, s->pose.position.z);
    *out = (XrSpace)s;
    return XR_SUCCESS;
}

static const char *ts_path(XrPath p) {
    if (!p || p > g_npaths) return "";
    return g_paths[p - 1];
}
static XRAPI_ATTR XrResult XRAPI_CALL x_CreateActionSpace(XrSession h, const XrActionSpaceCreateInfo *ci, XrSpace *out) {
    (void)h;
    const Action *a = (const Action *)ci->action;
    const char *sub = ts_path(ci->subactionPath), *nm = a ? a->name : "";
    Space *s = calloc(1, sizeof *s); s->action = 1;
    if (strstr(sub, "left")) s->hand = 0; else if (strstr(sub, "right")) s->hand = 1;
    else if (strstr(nm, "left")) s->hand = 0; else s->hand = 1;
    s->grip = (strstr(nm, "grip") || strstr(nm, "palm")) ? 1 : 0;
    xlog("xrCreateActionSpace action='%s' sub='%s' -> hand=%d %s", nm, sub, s->hand, s->grip ? "grip" : "aim");
    *out = (XrSpace)s;
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_DestroySpace(XrSpace s) { free((void *)s); return XR_SUCCESS; }

static XRAPI_ATTR XrResult XRAPI_CALL x_GetReferenceSpaceBoundsRect(XrSession h, XrReferenceSpaceType t, XrExtent2Df *b) {
    (void)h;
    if (t != XR_REFERENCE_SPACE_TYPE_STAGE) { b->width = b->height = 0; return XR_SPACE_BOUNDS_UNAVAILABLE; }
    b->width = 2.0f; b->height = 2.0f;
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_LocateSpace(XrSpace sp, XrSpace base, XrTime t, XrSpaceLocation *loc) {
    (void)t;
    ++g_n_locspace;
    const Space *s = (const Space *)sp, *b = (const Space *)base;
    XrSpaceVelocity *vel = NULL;
    for (XrBaseOutStructure *n = (XrBaseOutStructure *)loc->next; n; n = n->next)
        if (n->type == XR_TYPE_SPACE_VELOCITY) vel = (XrSpaceVelocity *)n;
    if (vel) { vel->velocityFlags = 0; memset(&vel->linearVelocity, 0, sizeof(XrVector3f) * 2); }
    loc->pose.orientation = (XrQuaternionf){ 0, 0, 0, 1 };
    loc->pose.position = (XrVector3f){ 0, space_y(s) - space_y(b), 0 };
    TmwXrBridgeState st;
    int live = xb_read(&st);
    XrPosef head; bridge_head(&st, &head);
    if (s->action) {
        if (live && (st.tracking & (2u << s->hand))) {
            const TmwXrPose *hp = s->grip ? &st.hand_grip[s->hand] : &st.hand_aim[s->hand];
            pose_to_base(b, (st.tracking & 1) ? &head : NULL, hp->pos, hp->quat, &loc->pose);
            loc->locationFlags = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT |
                                 XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
            { static int lg; if (!lg) { lg = 1; xlog("xrLocateSpace(hand %d %s): pos=(%.3f,%.3f,%.3f) quat=(%.3f,%.3f,%.3f,%.3f) base_type=%d", s->hand, s->grip ? "grip" : "aim", loc->pose.position.x, loc->pose.position.y, loc->pose.position.z, loc->pose.orientation.x, loc->pose.orientation.y, loc->pose.orientation.z, loc->pose.orientation.w, (int)b->type); } }
            return XR_SUCCESS;
        }
        loc->locationFlags = 0; return XR_SUCCESS; /* controllers: not tracked */
    }
    if (live && (st.tracking & 1)) {
        XrPosef out; pose_to_base(b, NULL, st.head.pos, st.head.quat, &out);
        loc->pose = out;
    }
    loc->locationFlags = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT |
                         XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_LocateViews(XrSession h, const XrViewLocateInfo *li, XrViewState *vs, uint32_t cap, uint32_t *cnt, XrView *v) {
    (void)h;
    ++g_n_locview;
    { static int lg; if (!lg) { lg = 1; xlog("first xrLocateViews call cap=%u", cap); } }
    const Space *b = (const Space *)li->space;
    *cnt = 2;
    vs->viewStateFlags = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT |
                         XR_VIEW_STATE_ORIENTATION_TRACKED_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
    if (cap == 0) return XR_SUCCESS;
    if (cap < 2) return XR_ERROR_SIZE_INSUFFICIENT;
    TmwXrBridgeState st;
    int live = xb_read(&st);
    if (live && (st.tracking & 1)) {
        XrPosef head; bridge_head(&st, &head);
        for (int k = 0; k < 2; k++) {
            /* per-eye pose: bridge eye[k] when distinct from the head, else head +- ipd/2 along head local X */
            double ep[3] = { st.eye[k].pos[0], st.eye[k].pos[1], st.eye[k].pos[2] };
            float eq[4]; memcpy(eq, st.eye[k].quat, 16);
            int eye_distinct = (fabs(ep[0] - st.head.pos[0]) + fabs(ep[1] - st.head.pos[1]) + fabs(ep[2] - st.head.pos[2])) > 1e-4;
            if (!eye_distinct) {
                double lx[3] = { (k ? 0.5 : -0.5) * cfg.ipd, 0, 0 }, ox[3];
                qrot(st.head.quat, lx, ox);
                ep[0] = st.head.pos[0] + ox[0]; ep[1] = st.head.pos[1] + ox[1]; ep[2] = st.head.pos[2] + ox[2];
                memcpy(eq, st.head.quat, 16);
            }
            pose_to_base(b, &head, ep, eq, &v[k].pose);
            if (k == 1) { static int lg; if (!lg) { lg = 1; xlog("xrLocateViews(bridge): head=(%.3f,%.3f,%.3f) quat=(%.3f,%.3f,%.3f,%.3f) base_type=%d -> v0=(%.3f,%.3f,%.3f) v1=(%.3f,%.3f,%.3f)", st.head.pos[0], st.head.pos[1], st.head.pos[2], st.head.quat[0], st.head.quat[1], st.head.quat[2], st.head.quat[3], (int)b->type, v[0].pose.position.x, v[0].pose.position.y, v[0].pose.position.z, v[1].pose.position.x, v[1].pose.position.y, v[1].pose.position.z); } }
            if (st.fov_lrud[0] > 0.0f || st.fov_lrud[1] > 0.0f) {
                float l = atanf(st.fov_lrud[0]), r = atanf(st.fov_lrud[1]), u = atanf(st.fov_lrud[2]), d = atanf(st.fov_lrud[3]);
                if (k == 0) { v[k].fov.angleLeft = -l; v[k].fov.angleRight = r; }
                else        { v[k].fov.angleLeft = -r; v[k].fov.angleRight = l; }
                v[k].fov.angleUp = u; v[k].fov.angleDown = -d;
            } else if (k == 0) { v[k].fov.angleLeft = cfg.fov[0]; v[k].fov.angleRight = cfg.fov[1]; v[k].fov.angleUp = cfg.fov[2]; v[k].fov.angleDown = cfg.fov[3]; }
            else { v[k].fov.angleLeft = -cfg.fov[1]; v[k].fov.angleRight = -cfg.fov[0]; v[k].fov.angleUp = cfg.fov[2]; v[k].fov.angleDown = cfg.fov[3]; }
        }
        return XR_SUCCESS;
    }
    float y = cfg.height - space_y(b);
    if (b->type == XR_REFERENCE_SPACE_TYPE_VIEW && !b->action) y = 0.0f;
    for (int k = 0; k < 2; k++) {
        v[k].pose.orientation = (XrQuaternionf){ 0, 0, 0, 1 };
        v[k].pose.position = (XrVector3f){ (k ? 0.5f : -0.5f) * cfg.ipd, y, 0 };
        if (k == 0) { v[k].fov.angleLeft = cfg.fov[0]; v[k].fov.angleRight = cfg.fov[1]; }
        else        { v[k].fov.angleLeft = -cfg.fov[1]; v[k].fov.angleRight = -cfg.fov[0]; }
        v[k].fov.angleUp = cfg.fov[2]; v[k].fov.angleDown = cfg.fov[3];
    }
    return XR_SUCCESS;
}

/* ------------------------------------------------------------------ swapchains */
static const int64_t k_color_fmts[] = { DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM,
                                        DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT,
                                        DXGI_FORMAT_D24_UNORM_S8_UINT, DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_D16_UNORM, DXGI_FORMAT_D32_FLOAT_S8X24_UINT };

static XRAPI_ATTR XrResult XRAPI_CALL x_EnumerateSwapchainFormats(XrSession h, uint32_t cap, uint32_t *cnt, int64_t *f) {
    (void)h;
    uint32_t n = sizeof k_color_fmts / sizeof k_color_fmts[0];
    TWO_CALL(cap, cnt, f, k_color_fmts, n);
}

static DXGI_FORMAT typeless_of(DXGI_FORMAT f, int *is_depth) {
    *is_depth = 1;
    switch (f) {
    case DXGI_FORMAT_D24_UNORM_S8_UINT: return DXGI_FORMAT_R24G8_TYPELESS;
    case DXGI_FORMAT_D32_FLOAT: return DXGI_FORMAT_R32_TYPELESS;
    case DXGI_FORMAT_D16_UNORM: return DXGI_FORMAT_R16_TYPELESS;
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return DXGI_FORMAT_R32G8X24_TYPELESS;
    default: break;
    }
    *is_depth = 0;
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_R8G8B8A8_UNORM: return DXGI_FORMAT_R8G8B8A8_TYPELESS;
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8A8_UNORM: return DXGI_FORMAT_B8G8R8A8_TYPELESS;
    case DXGI_FORMAT_R10G10B10A2_UNORM: return DXGI_FORMAT_R10G10B10A2_TYPELESS;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return DXGI_FORMAT_R16G16B16A16_TYPELESS;
    default: return f;
    }
}

static XRAPI_ATTR XrResult XRAPI_CALL x_CreateSwapchain(XrSession h, const XrSwapchainCreateInfo *ci, XrSwapchain *out) {
    Session *s = (Session *)h;
    int depth = 0;
    DXGI_FORMAT tl = typeless_of((DXGI_FORMAT)ci->format, &depth);
    int mutable_ = (ci->usageFlags & XR_SWAPCHAIN_USAGE_MUTABLE_FORMAT_BIT) != 0;
    D3D11_TEXTURE2D_DESC d;
    memset(&d, 0, sizeof d);
    d.Width = ci->width; d.Height = ci->height; d.MipLevels = ci->mipCount ? ci->mipCount : 1;
    d.ArraySize = ci->arraySize ? ci->arraySize : 1;
    d.SampleDesc.Count = ci->sampleCount ? ci->sampleCount : 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    /* Depth that is sampled, and mutable colour, need typeless resources; otherwise use the exact format. */
    int sampled = (ci->usageFlags & XR_SWAPCHAIN_USAGE_SAMPLED_BIT) != 0;
    d.Format = ((depth && sampled) || mutable_) ? tl : (DXGI_FORMAT)ci->format;
    if (depth) d.BindFlags = D3D11_BIND_DEPTH_STENCIL | (sampled ? D3D11_BIND_SHADER_RESOURCE : 0);
    else {
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (ci->usageFlags & (XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT)) d.BindFlags |= D3D11_BIND_RENDER_TARGET;
        if (ci->usageFlags & XR_SWAPCHAIN_USAGE_UNORDERED_ACCESS_BIT) d.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
        if (!(d.BindFlags & D3D11_BIND_RENDER_TARGET)) d.BindFlags |= D3D11_BIND_RENDER_TARGET;
    }
    Swapchain *sc = calloc(1, sizeof *sc);
    sc->n = NUM_IMAGES; sc->w = d.Width; sc->h = d.Height; sc->arr = d.ArraySize; sc->mips = d.MipLevels;
    sc->fmt = ci->format; sc->depth = depth;
    for (uint32_t k = 0; k < sc->n; k++) {
        HRESULT hr = ID3D11Device_CreateTexture2D(s->dev, &d, NULL, &sc->img[k]);
        if (FAILED(hr)) {
            xlog("xrCreateSwapchain: CreateTexture2D failed hr=%08lx", (unsigned long)hr);
            for (uint32_t j = 0; j < k; j++) ID3D11Texture2D_Release(sc->img[j]);
            free(sc);
            return XR_ERROR_RUNTIME_FAILURE;
        }
    }
    xlog("xrCreateSwapchain %ux%u arr=%u mips=%u samples=%u fmt=%lld (tex fmt %d) usage=0x%llx face=%u",
         ci->width, ci->height, d.ArraySize, d.MipLevels, d.SampleDesc.Count, (long long)ci->format, (int)d.Format,
         (unsigned long long)ci->usageFlags, ci->faceCount);
    *out = (XrSwapchain)sc;
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_DestroySwapchain(XrSwapchain h) {
    Swapchain *sc = (Swapchain *)h;
    for (uint32_t k = 0; k < sc->n; k++) if (sc->img[k]) ID3D11Texture2D_Release(sc->img[k]);
    free(sc);
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_EnumerateSwapchainImages(XrSwapchain h, uint32_t cap, uint32_t *cnt, XrSwapchainImageBaseHeader *imgs) {
    Swapchain *sc = (Swapchain *)h;
    *cnt = sc->n;
    if (cap == 0) return XR_SUCCESS;
    if (cap < sc->n) return XR_ERROR_SIZE_INSUFFICIENT;
    XrSwapchainImageD3D11KHR *d = (XrSwapchainImageD3D11KHR *)imgs;
    for (uint32_t k = 0; k < sc->n; k++) d[k].texture = sc->img[k];
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_AcquireSwapchainImage(XrSwapchain h, const XrSwapchainImageAcquireInfo *ai, uint32_t *idx) {
    (void)ai;
    Swapchain *sc = (Swapchain *)h;
    *idx = sc->next; sc->next = (sc->next + 1) % sc->n;
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_WaitSwapchainImage(XrSwapchain h, const XrSwapchainImageWaitInfo *wi) { (void)h; (void)wi; return XR_SUCCESS; }
static XRAPI_ATTR XrResult XRAPI_CALL x_ReleaseSwapchainImage(XrSwapchain h, const XrSwapchainImageReleaseInfo *ri) { (void)h; (void)ri; return XR_SUCCESS; }

/* ------------------------------------------------------------------ frame loop */
/* FRAMELOOP counters (B2 probe / B5): how often the game's XR frame loop calls wait/locate/views/sync/end per 72 waits. */
static XRAPI_ATTR XrResult XRAPI_CALL x_WaitFrame(XrSession h, const XrFrameWaitInfo *wi, XrFrameState *fs) {
    (void)wi;
    Session *s = (Session *)h;
    ++g_n_wait; fl_tick("wait");
    XrTime period = (XrTime)(1e9 / cfg.hz);
    XrTime t = now_ns();
    XrTime wake = t;
    if (!cfg.unthrottled) {
        wake = s->last_wake ? s->last_wake + period : t;
        if (wake < t) wake = t;              /* missed: no catching up */
        sleep_until(wake);
    }
    s->last_wake = wake;
    fs->predictedDisplayTime = wake + 2 * period;
    fs->predictedDisplayPeriod = period;
    fs->shouldRender = (s->state == XR_SESSION_STATE_VISIBLE || s->state == XR_SESSION_STATE_FOCUSED) ? XR_TRUE : XR_FALSE;
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_BeginFrame(XrSession h, const XrFrameBeginInfo *bi) { (void)h; (void)bi; return XR_SUCCESS; }

static uint8_t to8(float v) { if (!(v > 0)) return 0; if (v >= 1) return 255; return (uint8_t)(v * 255.0f + 0.5f); }
static float half_to_float(uint16_t h) {
    uint32_t s = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023;
    float f = e == 0 ? ldexpf((float)m, -24) : e == 31 ? 65504.0f : ldexpf((float)(m | 1024), (int)e - 25);
    return s ? -f : f;
}

static void dump_view(Session *s, const XrSwapchainSubImage *si) {
    Swapchain *sc = (Swapchain *)si->swapchain;
    if (!sc || sc->depth || !cfg.dump_dir[0]) return;
    uint32_t img = (sc->next + sc->n - 1) % sc->n;           /* last acquired */
    D3D11_TEXTURE2D_DESC d; ID3D11Texture2D_GetDesc(sc->img[img], &d);
    if (d.SampleDesc.Count > 1) return;
    D3D11_TEXTURE2D_DESC sd = d;
    sd.ArraySize = 1; sd.MipLevels = 1; sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ; sd.MiscFlags = 0;
    ID3D11Texture2D *st = NULL;
    if (FAILED(ID3D11Device_CreateTexture2D(s->dev, &sd, NULL, &st))) return;
    UINT sub = si->imageArrayIndex * d.MipLevels; /* D3D11CalcSubresource(0, slice, mips) */
    ID3D11DeviceContext_CopySubresourceRegion(s->ctx, (ID3D11Resource *)st, 0, 0, 0, 0, (ID3D11Resource *)sc->img[img], sub, NULL);
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ID3D11DeviceContext_Map(s->ctx, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &m))) {
        char path[MAX_PATH * 2];
        snprintf(path, sizeof path, "%s\\frame_%06lld.ppm", cfg.dump_dir, (long long)s->frame);
        FILE *f = fopen(path, "wb");
        uint32_t x0 = si->imageRect.offset.x, y0 = si->imageRect.offset.y;
        uint32_t w = si->imageRect.extent.width, hh = si->imageRect.extent.height;
        if (cfg.dump_full) { x0 = 0; y0 = 0; w = d.Width; hh = d.Height; }
        if (f) {
            fprintf(f, "P6\n%u %u\n255\n", w, hh);
            uint8_t *row = malloc(w * 3);
            for (uint32_t y = 0; y < hh; y++) {
                const uint8_t *src = (const uint8_t *)m.pData + (size_t)(y0 + y) * m.RowPitch;
                for (uint32_t x = 0; x < w; x++) {
                    uint8_t *o = row + x * 3;
                    uint32_t px = x0 + x;
                    switch (d.Format) {
                    case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
                        o[0] = src[px * 4 + 2]; o[1] = src[px * 4 + 1]; o[2] = src[px * 4 + 0]; break;
                    case DXGI_FORMAT_R10G10B10A2_TYPELESS: case DXGI_FORMAT_R10G10B10A2_UNORM: {
                        uint32_t v; memcpy(&v, src + px * 4, 4);
                        o[0] = (uint8_t)((v & 1023) >> 2); o[1] = (uint8_t)(((v >> 10) & 1023) >> 2); o[2] = (uint8_t)(((v >> 20) & 1023) >> 2); break; }
                    case DXGI_FORMAT_R16G16B16A16_TYPELESS: case DXGI_FORMAT_R16G16B16A16_FLOAT: {
                        uint16_t c[3]; memcpy(c, src + px * 8, 6);
                        for (int k = 0; k < 3; k++) o[k] = to8(powf(half_to_float(c[k]) > 0 ? half_to_float(c[k]) : 0, 1.0f / 2.2f));
                        break; }
                    default:
                        o[0] = src[px * 4 + 0]; o[1] = src[px * 4 + 1]; o[2] = src[px * 4 + 2]; break;
                    }
                }
                fwrite(row, 1, w * 3, f);
            }
            free(row); fclose(f);
            xlog("dumped %s (%ux%u fmt %d)", path, w, hh, (int)d.Format);
        }
        ID3D11DeviceContext_Unmap(s->ctx, (ID3D11Resource *)st, 0);
    }
    ID3D11Texture2D_Release(st);
}

static void gpu_timing(Session *s) {
    if (!s->ctx) {
        ID3D11Device_GetImmediateContext(s->dev, &s->ctx);
        D3D11_QUERY_DESC qd; memset(&qd, 0, sizeof qd);
        for (int k = 0; k < NQ; k++) {
            qd.Query = D3D11_QUERY_TIMESTAMP_DISJOINT; ID3D11Device_CreateQuery(s->dev, &qd, &s->qdis[k]);
            qd.Query = D3D11_QUERY_TIMESTAMP;          ID3D11Device_CreateQuery(s->dev, &qd, &s->qts[k]);
            qd.Query = D3D11_QUERY_EVENT;              ID3D11Device_CreateQuery(s->dev, &qd, &s->qev[k]);
        }
        ID3D11DeviceContext_Begin(s->ctx, (ID3D11Asynchronous *)s->qdis[0]);
        s->win_start = now_ns();
    }
    int k = (int)(s->frame % NQ);
    ID3D11DeviceContext *c = s->ctx;
    ID3D11DeviceContext_End(c, (ID3D11Asynchronous *)s->qts[k]);
    ID3D11DeviceContext_End(c, (ID3D11Asynchronous *)s->qdis[k]);
    ID3D11DeviceContext_End(c, (ID3D11Asynchronous *)s->qev[k]);
    ID3D11DeviceContext_Begin(c, (ID3D11Asynchronous *)s->qdis[(k + 1) % NQ]);
    ID3D11DeviceContext_Flush(c);
    /* at most 2 frames in flight: wait for the previous frame's GPU work */
    if (s->frame >= 1) {
        BOOL done = FALSE;
        int p = (int)((s->frame - 1) % NQ);
        while (ID3D11DeviceContext_GetData(c, (ID3D11Asynchronous *)s->qev[p], &done, sizeof done, 0) == S_FALSE) SwitchToThread();
    }
    /* GPU time of frame N-1 = ts[N-1] - ts[N-2] (both complete now) */
    if (s->frame >= 2) {
        int a = (int)((s->frame - 1) % NQ), b = (int)((s->frame - 2) % NQ);
        UINT64 ta = 0, tb = 0;
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
        if (ID3D11DeviceContext_GetData(c, (ID3D11Asynchronous *)s->qts[a], &ta, sizeof ta, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
            ID3D11DeviceContext_GetData(c, (ID3D11Asynchronous *)s->qts[b], &tb, sizeof tb, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
            ID3D11DeviceContext_GetData(c, (ID3D11Asynchronous *)s->qdis[a], &dj, sizeof dj, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
            !dj.Disjoint && dj.Frequency && ta > tb) {
            double ms = (double)(ta - tb) * 1000.0 / (double)dj.Frequency;
            s->win_gpu_ms += ms; s->win_gpu_n++;
            if (ms > s->win_gpu_max) s->win_gpu_max = ms;
        }
    }
    s->win_frames++;
    if (s->win_frames >= cfg.stats_every) {
        XrTime t = now_ns();
        double secs = (double)(t - s->win_start) / 1e9;
        xlog("STATS frame=%lld fps=%.2f cpu_ms=%.2f gpu_ms=%.2f gpu_max=%.2f n=%d", (long long)s->frame,
             s->win_frames / secs, secs * 1000.0 / s->win_frames,
             s->win_gpu_n ? s->win_gpu_ms / s->win_gpu_n : 0.0, s->win_gpu_max, s->win_gpu_n);
        s->win_start = t; s->win_frames = 0; s->win_gpu_ms = 0; s->win_gpu_n = 0; s->win_gpu_max = 0;
    }
}

static XRAPI_ATTR XrResult XRAPI_CALL x_EndFrame(XrSession h, const XrFrameEndInfo *ei) {
    ++g_n_end;
    Session *s = (Session *)h;
    if (s->frame == 0 || s->frame == 1) {
        xlog("xrEndFrame #%lld: %u layers, blend %d", (long long)s->frame, ei->layerCount, (int)ei->environmentBlendMode);
        for (uint32_t i = 0; i < ei->layerCount; i++) {
            const XrCompositionLayerBaseHeader *l = ei->layers[i];
            if (l->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
                const XrCompositionLayerProjection *p = (const XrCompositionLayerProjection *)l;
                for (uint32_t v = 0; v < p->viewCount; v++) {
                    const XrSwapchainSubImage *si = &p->views[v].subImage;
                    xlog("  projection view %u: rect %d,%d %dx%d array %u", v, si->imageRect.offset.x, si->imageRect.offset.y,
                         si->imageRect.extent.width, si->imageRect.extent.height, si->imageArrayIndex);
                }
            } else xlog("  layer type %d", (int)l->type);
        }
    }
    gpu_timing(s);
    if (cfg.dump_every > 0 && s->frame > 0 && s->frame % cfg.dump_every == 0) {
        for (uint32_t i = 0; i < ei->layerCount; i++)
            if (ei->layers[i]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
                const XrCompositionLayerProjection *p = (const XrCompositionLayerProjection *)ei->layers[i];
                if (p->viewCount) dump_view(s, &p->views[0].subImage);
                break;
            }
    }
    s->frame++;
    return XR_SUCCESS;
}

/* ------------------------------------------------------------------ paths + actions (inert) */
static XRAPI_ATTR XrResult XRAPI_CALL x_StringToPath(XrInstance i, const char *str, XrPath *p) {
    (void)i;
    EnterCriticalSection(&g_cs);
    for (uint32_t k = 0; k < g_npaths; k++)
        if (!strcmp(g_paths[k], str)) { *p = k + 1; LeaveCriticalSection(&g_cs); return XR_SUCCESS; }
    if (g_npaths >= MAX_PATHS) { LeaveCriticalSection(&g_cs); return XR_ERROR_PATH_COUNT_EXCEEDED; }
    g_paths[g_npaths] = _strdup(str);
    *p = ++g_npaths;
    LeaveCriticalSection(&g_cs);
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_PathToString(XrInstance i, XrPath p, uint32_t cap, uint32_t *cnt, char *buf) {
    (void)i;
    if (p == 0 || p > g_npaths) return XR_ERROR_PATH_INVALID;
    const char *s = g_paths[p - 1];
    uint32_t n = (uint32_t)strlen(s) + 1;
    *cnt = n;
    if (cap == 0) return XR_SUCCESS;
    if (cap < n) return XR_ERROR_SIZE_INSUFFICIENT;
    memcpy(buf, s, n);
    return XR_SUCCESS;
}

static XRAPI_ATTR XrResult XRAPI_CALL x_CreateActionSet(XrInstance i, const XrActionSetCreateInfo *ci, XrActionSet *o) { (void)i; (void)ci; *o = (XrActionSet)calloc(1, sizeof(ActionSet)); return XR_SUCCESS; }
static XRAPI_ATTR XrResult XRAPI_CALL x_DestroyActionSet(XrActionSet a) { free((void *)a); return XR_SUCCESS; }
static XRAPI_ATTR XrResult XRAPI_CALL x_CreateAction(XrActionSet s, const XrActionCreateInfo *ci, XrAction *o) {
    (void)s; Action *a = calloc(1, sizeof *a); a->type = ci->actionType;
    snprintf(a->name, sizeof a->name, "%s", ci->actionName);
    xlog("xrCreateAction name='%s' type=%d localized='%s'", ci->actionName, (int)ci->actionType, ci->localizedActionName);
    *o = (XrAction)a; return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_DestroyAction(XrAction a) { free((void *)a); return XR_SUCCESS; }
static XRAPI_ATTR XrResult XRAPI_CALL x_SuggestInteractionProfileBindings(XrInstance i, const XrInteractionProfileSuggestedBinding *b) {
    (void)i;
    for (uint32_t k = 0; k < b->countSuggestedBindings; k++) {
        const Action *a = (const Action *)b->suggestedBindings[k].action;
        xlog("xrBind action='%s' path='%s' profile='%s'", a ? a->name : "?", ts_path(b->suggestedBindings[k].binding), ts_path(b->interactionProfile));
    }
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_AttachSessionActionSets(XrSession h, const XrSessionActionSetsAttachInfo *a) { (void)h; (void)a; return XR_SUCCESS; }
/* ---- live input from the bridge: UE names its actions per interaction profile (<profile>_<left|right>_<input>) ---- */
static XrPath ts_path_of(const char *str) {
    EnterCriticalSection(&g_cs);
    for (uint32_t k = 0; k < g_npaths; k++)
        if (!strcmp(g_paths[k], str)) { LeaveCriticalSection(&g_cs); return k + 1; }
    if (g_npaths >= MAX_PATHS) { LeaveCriticalSection(&g_cs); return XR_NULL_PATH; }
    g_paths[g_npaths] = _strdup(str);
    XrPath p = ++g_npaths;
    LeaveCriticalSection(&g_cs);
    return p;
}
static int ts_hand_of(const char *nm) {
    if (strstr(nm, "left")) return 0;
    if (strstr(nm, "right")) return 1;
    return -1;
}
static const char *ts_input_of(const char *nm) {
    const char *p = strstr(nm, "left"); if (!p) p = strstr(nm, "right");
    if (!p) return nm;
    p += (p[0] == 'l') ? 4 : 5;
    if (*p == '_' || *p == '-') p++;
    return p;
}
static float ts_axis_val(const TmwXrBridgeState *st, int hand, const char *inp) {
    int i = -1;
    if (strstr(inp, "thumbstick_x")) i = hand ? 2 : 0;
    else if (strstr(inp, "thumbstick_y")) i = hand ? 3 : 1;
    else if (strstr(inp, "trigger")) i = 4 + hand;
    else if (strstr(inp, "grip") || strstr(inp, "squeeze")) i = 6 + hand;
    else if (strstr(inp, "trackpad_x")) i = hand ? 2 : 0;
    else if (strstr(inp, "trackpad_y")) i = hand ? 3 : 1;
    else if (!strcmp(inp, "x") || !strcmp(inp, "y")) i = -1;
    return (i >= 0) ? st->axes[i] : 0.0f;
}
static uint64_t ts_btn_mask(const char *inp, int hand) {
    uint64_t none = 0;
    if (strstr(inp, "thumbstick")) {
        if (strstr(inp, "click")) return hand ? TMW_FB_BTN_R3 : TMW_FB_BTN_L3;
        return none;
    }
    if (strstr(inp, "trigger") && strstr(inp, "click")) return hand ? TMW_FB_BTN_RT_CLICK : TMW_FB_BTN_LT_CLICK;
    if ((strstr(inp, "grip") || strstr(inp, "squeeze")) && strstr(inp, "click")) return hand ? TMW_FB_BTN_RG_CLICK : TMW_FB_BTN_LG_CLICK;
    if (strstr(inp, "menu")) return TMW_FB_BTN_MENU;
    if (strstr(inp, "trackpad") && strstr(inp, "click")) return 0;
    if (!strncmp(inp, "a_", 2) || !strcmp(inp, "a")) return hand == 1 ? TMW_FB_BTN_A : 0;
    if (!strncmp(inp, "b_", 2) || !strcmp(inp, "b")) return hand == 1 ? TMW_FB_BTN_B : 0;
    if (!strncmp(inp, "x_", 2) || !strcmp(inp, "x")) return hand == 0 ? TMW_FB_BTN_X : 0;
    if (!strncmp(inp, "y_", 2) || !strcmp(inp, "y")) return hand == 0 ? TMW_FB_BTN_Y : 0;
    return none;
}
static int ts_bool_eval(const TmwXrBridgeState *st, int hand, const char *inp) {
    if (hand < 0 || hand > 1) return 0;
    if (!(st->tracking & (2u << hand))) return 0;
    if (strstr(inp, "touch")) {
        if (strstr(inp, "trigger")) return ts_axis_val(st, hand, inp) > 0.1f;
        if (strstr(inp, "thumbstick")) { float x = st->axes[hand ? 2 : 0], y = st->axes[hand ? 3 : 1]; return (x * x + y * y) > 0.04f; }
        if (strstr(inp, "x") || strstr(inp, "y") || strstr(inp, "a") || strstr(inp, "b")) return (st->button_mask & ts_btn_mask(inp, hand)) != 0;
        return 0;
    }
    if (strstr(inp, "click")) {
        if (strstr(inp, "trigger")) return ts_axis_val(st, hand, inp) >= 0.5f;
        if (strstr(inp, "grip") || strstr(inp, "squeeze")) return ts_axis_val(st, hand, inp) >= 0.5f;
        return (st->button_mask & ts_btn_mask(inp, hand)) != 0;
    }
    return (st->button_mask & ts_btn_mask(inp, hand)) != 0;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_GetCurrentInteractionProfile(XrSession h, XrPath top, XrInteractionProfileState *s) {
    (void)h;
    const char *tp = ts_path(top);
    s->interactionProfile = XR_NULL_PATH;
    if (strstr(tp, "/user/hand/")) {
        TmwXrBridgeState st;
        if (xb_read(&st) && (st.tracking & 1)) s->interactionProfile = ts_path_of("/interaction_profiles/oculus/touch_controller");
    }
    { static int lg; if (!lg) { lg = 1; xlog("xrGetCurrentInteractionProfile top='%s' -> '%s'", tp, s->interactionProfile ? ts_path(s->interactionProfile) : "(null)"); } }
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_SyncActions(XrSession h, const XrActionsSyncInfo *i) {
    { static int lg; if (!lg) { lg = 1; xlog("first xrSyncActions call"); } }
    ++g_n_sync; fl_tick("sync");
    ++g_n_sync;
    (void)h;
    (void)i;
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_GetActionStateBoolean(XrSession h, const XrActionStateGetInfo *g, XrActionStateBoolean *s) {
    (void)h;
    const Action *a = (const Action *)g->action;
    TmwXrBridgeState st; int live = xb_read(&st);
    int hand = a ? ts_hand_of(a->name) : -1;
    XrBool32 v = (live && a) ? (ts_bool_eval(&st, hand, ts_input_of(a->name)) ? XR_TRUE : XR_FALSE) : XR_FALSE;
    XrBool32 changed = (v != s->currentState) ? XR_TRUE : XR_FALSE;
    s->currentState = v; s->changedSinceLastSync = changed; s->lastChangeTime = (changed ? now_ns() : 0);
    s->isActive = (live && hand >= 0 && (st.tracking & (2u << hand))) ? XR_TRUE : XR_FALSE;
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_GetActionStateFloat(XrSession h, const XrActionStateGetInfo *g, XrActionStateFloat *s) {
    (void)h;
    const Action *a = (const Action *)g->action;
    TmwXrBridgeState st; int live = xb_read(&st);
    int hand = a ? ts_hand_of(a->name) : -1;
    float v = (live && a && hand >= 0) ? ts_axis_val(&st, hand, ts_input_of(a->name)) : 0.0f;
    XrBool32 changed = (v != s->currentState) ? XR_TRUE : XR_FALSE;
    s->currentState = v; s->changedSinceLastSync = changed; s->lastChangeTime = (changed ? now_ns() : 0);
    s->isActive = (live && hand >= 0 && (st.tracking & (2u << hand))) ? XR_TRUE : XR_FALSE;
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_GetActionStateVector2f(XrSession h, const XrActionStateGetInfo *g, XrActionStateVector2f *s) {
    (void)h;
    const Action *a = (const Action *)g->action;
    TmwXrBridgeState st; int live = xb_read(&st);
    int hand = a ? ts_hand_of(a->name) : -1;
    float x = 0.0f, y = 0.0f;
    if (live && a && hand >= 0 && strstr(a->name, "thumbstick")) { x = st.axes[hand ? 2 : 0]; y = st.axes[hand ? 3 : 1]; }
    XrVector2f v = { x, y };
    XrBool32 changed = (v.x != s->currentState.x || v.y != s->currentState.y) ? XR_TRUE : XR_FALSE;
    s->currentState = v; s->changedSinceLastSync = changed; s->lastChangeTime = (changed ? now_ns() : 0);
    s->isActive = (live && hand >= 0 && (st.tracking & (2u << hand))) ? XR_TRUE : XR_FALSE;
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_GetActionStatePose(XrSession h, const XrActionStateGetInfo *g, XrActionStatePose *s) {
    (void)h;
    const Action *a = (const Action *)g->action;
    TmwXrBridgeState st; int live = xb_read(&st);
    XrBool32 act = XR_FALSE;
    if (live && a && a->type == 4) {   /* pose input action: active while the bridge tracks that device */
        int hand = ts_hand_of(a->name);
        if (strstr(a->name, "hmd")) act = (st.tracking & 1) ? XR_TRUE : XR_FALSE;
        else if (hand >= 0) act = (st.tracking & (2u << hand)) ? XR_TRUE : XR_FALSE;
    }
    s->isActive = act;
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_EnumerateBoundSourcesForAction(XrSession h, const XrBoundSourcesForActionEnumerateInfo *i, uint32_t cap, uint32_t *cnt, XrPath *p) {
    (void)h; (void)i; (void)cap; (void)p; *cnt = 0; return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_GetInputSourceLocalizedName(XrSession h, const XrInputSourceLocalizedNameGetInfo *i, uint32_t cap, uint32_t *cnt, char *buf) {
    (void)h; (void)i; *cnt = 1; if (cap) buf[0] = 0; return XR_SUCCESS;
}
static void ts_haptic(const XrHapticActionInfo *i, float amp, float freq_hz, float dur_s) {
    const Action *a = (const Action *)i->action;
    const char *nm = a ? a->name : "";
    int hand = ts_hand_of(nm);
    if (hand < 0) return;
    TmwXrBridgeState *m = xrb();
    if (!m) return;
    if (freq_hz <= 0.0f) freq_hz = 160.0f;
    if (dur_s <= 0.0f) dur_s = 0.05f;
    m->haptic_hand = (uint32_t)hand; m->haptic_amp = amp; m->haptic_freq_hz = freq_hz; m->haptic_dur_s = dur_s;
    InterlockedIncrement((volatile LONG *)&m->haptic_seq);
    xlog("haptic: hand=%d amp=%.2f freq=%.1f dur=%.3f (action='%s')", hand, amp, freq_hz, dur_s, nm);
}
static XRAPI_ATTR XrResult XRAPI_CALL x_ApplyHapticFeedback(XrSession h, const XrHapticActionInfo *i, const XrHapticBaseHeader *f) {
    (void)h;
    if (f && f->type == XR_TYPE_HAPTIC_VIBRATION) {
        const XrHapticVibration *v = (const XrHapticVibration *)f;
        ts_haptic(i, v->amplitude, v->frequency, (float)v->duration / 1e9f);
    }
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL x_StopHapticFeedback(XrSession h, const XrHapticActionInfo *i) { (void)h; ts_haptic(i, 0.0f, 160.0f, 0.01f); return XR_SUCCESS; }

/* ------------------------------------------------------------------ dispatch */
static XRAPI_ATTR XrResult XRAPI_CALL x_GetInstanceProcAddr(XrInstance inst, const char *name, PFN_xrVoidFunction *fn);

#define F(n) { "xr" #n, (PFN_xrVoidFunction)x_##n }
static const struct { const char *name; PFN_xrVoidFunction fn; } k_fns[] = {
    F(GetInstanceProcAddr), F(EnumerateApiLayerProperties), F(EnumerateInstanceExtensionProperties), F(CreateInstance),
    F(DestroyInstance), F(GetInstanceProperties), F(PollEvent), F(ResultToString), F(StructureTypeToString), F(GetSystem),
    F(GetSystemProperties), F(EnumerateEnvironmentBlendModes), F(CreateSession), F(DestroySession), F(EnumerateReferenceSpaces),
    F(CreateReferenceSpace), F(GetReferenceSpaceBoundsRect), F(CreateActionSpace), F(LocateSpace), F(DestroySpace),
    F(EnumerateViewConfigurations), F(GetViewConfigurationProperties), F(EnumerateViewConfigurationViews),
    F(EnumerateSwapchainFormats), F(CreateSwapchain), F(DestroySwapchain), F(EnumerateSwapchainImages), F(AcquireSwapchainImage),
    F(WaitSwapchainImage), F(ReleaseSwapchainImage), F(BeginSession), F(EndSession), F(RequestExitSession), F(WaitFrame),
    F(BeginFrame), F(EndFrame), F(LocateViews), F(StringToPath), F(PathToString), F(CreateActionSet), F(DestroyActionSet),
    F(CreateAction), F(DestroyAction), F(SuggestInteractionProfileBindings), F(AttachSessionActionSets),
    F(GetCurrentInteractionProfile), F(GetActionStateBoolean), F(GetActionStateFloat), F(GetActionStateVector2f),
    F(GetActionStatePose), F(SyncActions), F(EnumerateBoundSourcesForAction), F(GetInputSourceLocalizedName),
    F(ApplyHapticFeedback), F(StopHapticFeedback), F(GetD3D11GraphicsRequirementsKHR),
};

static XRAPI_ATTR XrResult XRAPI_CALL x_GetInstanceProcAddr(XrInstance inst, const char *name, PFN_xrVoidFunction *fn) {
    (void)inst;
    for (size_t k = 0; k < sizeof k_fns / sizeof k_fns[0]; k++)
        if (!strcmp(k_fns[k].name, name)) { *fn = k_fns[k].fn; return XR_SUCCESS; }
    xlog("xrGetInstanceProcAddr: unsupported %s", name);
    *fn = NULL;
    return XR_ERROR_FUNCTION_UNSUPPORTED;
}

EXPORT XRAPI_ATTR XrResult XRAPI_CALL xrNegotiateLoaderRuntimeInterface(const XrNegotiateLoaderInfo *li, XrNegotiateRuntimeRequest *rr) {
    if (!li || !rr || li->structType != XR_LOADER_INTERFACE_STRUCT_LOADER_INFO ||
        rr->structType != XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST)
        return XR_ERROR_INITIALIZATION_FAILED;
    if (li->minInterfaceVersion > XR_CURRENT_LOADER_RUNTIME_VERSION || li->maxInterfaceVersion < XR_CURRENT_LOADER_RUNTIME_VERSION)
        return XR_ERROR_INITIALIZATION_FAILED;
    rr->runtimeInterfaceVersion = XR_CURRENT_LOADER_RUNTIME_VERSION;
    rr->runtimeApiVersion = li->maxApiVersion < XR_CURRENT_API_VERSION ? li->maxApiVersion : XR_CURRENT_API_VERSION;
    rr->getInstanceProcAddr = x_GetInstanceProcAddr;
    xlog("negotiated: loader api %u.%u..%u.%u -> runtime api %u.%u", (unsigned)XR_VERSION_MAJOR(li->minApiVersion),
         (unsigned)XR_VERSION_MINOR(li->minApiVersion), (unsigned)XR_VERSION_MAJOR(li->maxApiVersion),
         (unsigned)XR_VERSION_MINOR(li->maxApiVersion), (unsigned)XR_VERSION_MAJOR(rr->runtimeApiVersion),
         (unsigned)XR_VERSION_MINOR(rr->runtimeApiVersion));
    return XR_SUCCESS;
}

static DWORD WINAPI exporter_loader_thread(LPVOID param) {
    HINSTANCE h = (HINSTANCE)param;
    xlog("exporter thread: start");
    char ed[520]; int from_env = envs("TMW_EXPORT_DLL", ed, sizeof ed) != NULL;
    if (!from_env) {
        DWORD n = GetModuleFileNameA(h, ed, sizeof ed);
        while (n && ed[n - 1] != '\\' && ed[n - 1] != '/') n--;
        ed[n] = 0;
        strncat(ed, "..\\tmw_export.dll", sizeof ed - strlen(ed) - 1);
    }
    HMODULE eh = LoadLibraryA(ed);
    xlog("exporter: %s '%s' -> %p", from_env ? "TMW_EXPORT_DLL" : "default", ed, (void *)eh);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r) {
    (void)r;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        InitializeCriticalSection(&g_cs);
        QueryPerformanceFrequency(&g_qpf);
        load_config();
        char p[MAX_PATH];
        if (!envs("TMWXR_LOG", p, sizeof p)) {
            DWORD n = GetModuleFileNameA(h, p, sizeof p);
            while (n && p[n - 1] != '\\' && p[n - 1] != '/') n--;
            p[n] = 0; strncat(p, "tmwxr.log", sizeof p - strlen(p) - 1);
        }
        g_log = fopen(p, "w");
        { char mp[520]; GetModuleFileNameA(h, mp, sizeof mp); xlog("tmwxr module: %s", mp); }
        xlog("tmwxr loaded: %ux%u/eye %.1f Hz fov(L) %.1f %.1f %.1f %.1f deg ipd %.3f height %.2f unthrottled %d",
             cfg.w, cfg.h, cfg.hz, cfg.fov[0] * 57.29578f, cfg.fov[1] * 57.29578f, cfg.fov[2] * 57.29578f, cfg.fov[3] * 57.29578f,
             cfg.ipd, cfg.height, cfg.unthrottled);
        /* optional: load the snapshot exporter into this process (Quest VR hybrid: the game is started directly, so the
         * companion tmw_export.dll is pulled in here by a helper thread - not inside DllMain, where LoadLibrary can
         * fail/deadlock under the loader lock) */
        { HANDLE th = CreateThread(NULL, 0, exporter_loader_thread, (LPVOID)h, 0, NULL); xlog("exporter thread: %p (err %lu)", th, (unsigned long)GetLastError()); if (th) CloseHandle(th); }
    }
    return TRUE;
}
