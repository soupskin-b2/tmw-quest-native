// vf_test <game.exe> <log> [cases=20000] [bench_ms=1500]
// Oracle test for vf.c: maps the game exe's sections into memory, calls the original ISPC AVX1 kernel
// (rva 0x7c1d10) and vf_sample() on identical inputs, compares output bits (+ canaries past the end).
// x86_64 build: the original runs natively (PC). arm64ec build: the original runs under FEX exactly as in the
// game, vf_sample is native ARM64 - this is the real parity check.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include "vf.h"

#define RVA_AVX1 0x7c1d10u
static FILE* L;
#define P(...) do { printf(__VA_ARGS__); if (L) { fprintf(L, __VA_ARGS__); fflush(L); } } while (0)

static uint64_t rs = 0x9E3779B97F4A7C15ull;
static uint64_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static double ru(void) { return (rnd() >> 11) * (1.0 / 9007199254740992.0); }
static int ri(int n) { return (int)(rnd() % (uint64_t)n); }
static float fbits(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }

static uint8_t* map_exe(const char* path) {
  FILE* f = fopen(path, "rb"); if (!f) return NULL;
  fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
  uint8_t* raw = malloc(sz); if (fread(raw, 1, sz, f) != (size_t)sz) return NULL; fclose(f);
  uint32_t pe = *(uint32_t*)(raw + 0x3c);
  uint16_t nsec = *(uint16_t*)(raw + pe + 6), optsz = *(uint16_t*)(raw + pe + 20);
  uint32_t img = *(uint32_t*)(raw + pe + 24 + 56), hdr = *(uint32_t*)(raw + pe + 24 + 60);
  uint8_t* base = VirtualAlloc(NULL, img, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  if (!base) return NULL;
  memcpy(base, raw, hdr);
  for (int i = 0; i < nsec; i++) {
    uint8_t* s = raw + pe + 24 + optsz + 40 * i;
    uint32_t vsz = *(uint32_t*)(s + 8), va = *(uint32_t*)(s + 12), rsz = *(uint32_t*)(s + 16), rp = *(uint32_t*)(s + 20);
    memcpy(base + va, raw + rp, rsz < vsz || vsz == 0 ? rsz : vsz);
  }
  free(raw);
  FlushInstructionCache(GetCurrentProcess(), base, img);
  return base;
}

static int g_specials = 1;
static float rand_pos(double mn, double ext) {
  int k = g_specials ? ri(100) : ri(84);
  if (k < 55) return (float)(mn + ru() * ext);
  if (k < 70) return (float)(mn - 0.1 * ext + ru() * 1.2 * ext);
  if (k < 78) return (float)(mn + (ru() * 20 - 10) * ext);
  if (k < 84) return (float)(mn + ext * ri(9) / 8.0);            // exact cell-ish boundaries
  switch (ri(10)) {
    case 0: return NAN; case 1: return INFINITY; case 2: return -INFINITY;
    case 3: return 0.0f; case 4: return -0.0f; case 5: return fbits(rnd() & 0x807fffffu);  // denormal
    case 6: return FLT_MAX; case 7: return -FLT_MAX; case 8: return fbits((uint32_t)rnd());
    default: return (float)(mn + ext * 0.5);
  }
}
static int16_t rand_half(void) {
  if (ri(10) < 8) { int e = 1 + ri(30); return (int16_t)(((rnd() & 1) << 15) | (e << 10) | (rnd() & 0x3ff)); }
  return (int16_t)rnd();
}

int main(int argc, char** argv) {
  if (argc < 3) { printf("usage: vf_test <game.exe> <log> [cases] [bench_ms]\n"); return 2; }
  L = fopen(argv[2], "w");
  int cases = argc > 3 ? atoi(argv[3]) : 20000, bench_ms = argc > 4 ? atoi(argv[4]) : 1500;
  uint8_t* img = map_exe(argv[1]);
  if (!img) { P("cannot map %s\n", argv[1]); return 1; }
  vf_fn orig = (vf_fn)(img + RVA_AVX1);
  P("mapped exe at %p, kernel %p, first bytes %02x %02x %02x %02x\n", img, (void*)orig,
    ((uint8_t*)orig)[0], ((uint8_t*)orig)[1], ((uint8_t*)orig)[2], ((uint8_t*)orig)[3]);
  vf_original = orig;

  enum { MAXN = 1100, CAN = 8 };
  static float X[MAXN], Y[MAXN], Z[MAXN], A[3][MAXN + CAN], B[3][MAXN + CAN], C[3][MAXN + CAN];
  static float Xa[MAXN], Ya[MAXN], Za[MAXN];
  long mism = 0, pure_lane_mism = 0, pure_clean_mism = 0, lanes = 0, fast_chunks = 0, fb_chunks = 0, alias_cases = 0;
  for (int t = 0; t < cases; t++) {
    static const double sizes[] = {1, 2, 3, 4, 5, 7, 8, 16, 32, 64};
    vf_vec S, MN, OOB, T;
    double ext[3];
    size_t vox = 1;
    for (int c = 0; c < 3; c++) {
      S.V[c] = ri(40) == 0 ? 2.5 + ri(5) : sizes[ri(10)];
      vox *= (size_t)ceil(S.V[c]);
      MN.V[c] = ru() * 2000 - 1000; ext[c] = 1 + ru() * 2000; OOB.V[c] = 1.0 / ext[c];
      T.V[c] = ri(2);
    }
    if (ri(300) == 0) { int c = ri(3); switch (ri(4)) { case 0: S.V[c] = 0; break; case 1: OOB.V[c] = INFINITY; break; case 2: T.V[c] = NAN; break; default: S.V[c] = -4; } }
    int32_t datasize = (int32_t)(3 * vox) - 6;
    if (ri(20) == 0) datasize = ri((int)(3 * vox) + 10) - 8;
    size_t nh = 3 * ((datasize > (int32_t)vox ? (size_t)datasize : vox) + 2);
    int16_t* D = malloc(nh * 2);
    for (size_t i = 0; i < nh; i++) D[i] = rand_half();
    g_specials = ri(4) == 0;   // 1 in 4 cases may contain NaN/inf/denormal/... positions
    int n = ri(8) == 0 ? ri(MAXN) : ri(200);
    uint8_t bx = ri(6) == 0, by = ri(6) == 0, bz = ri(6) == 0;
    for (int i = 0; i < n || i < 1; i++) { X[i] = rand_pos(MN.V[0], ext[0]); Y[i] = rand_pos(MN.V[1], ext[1]); Z[i] = rand_pos(MN.V[2], ext[2]); }
    int alias = !bx && ri(10) == 0;   // OutX == XParam (in-place)
    alias_cases += alias;
    float* outs[3][3] = {{A[0], A[1], A[2]}, {B[0], B[1], B[2]}, {C[0], C[1], C[2]}};
    for (int r = 0; r < 3; r++) {
      for (int c = 0; c < 3; c++) for (int i = 0; i < MAXN + CAN; i++) outs[r][c][i] = fbits(0x7fc0dead);
      memcpy(Xa, X, sizeof X); memcpy(Ya, Y, sizeof Y); memcpy(Za, Z, sizeof Z);
      float* ox = alias ? Xa : outs[r][0];
      long f0 = vf_stat_fast, b0 = vf_stat_fallback;
      if (r == 0) orig(Xa, Ya, Za, bx, by, bz, ox, outs[r][1], outs[r][2], D, datasize, &MN, &OOB, &S, &T, n);
      else vf_sample(Xa, Ya, Za, bx, by, bz, ox, outs[r][1], outs[r][2], D, datasize, &MN, &OOB, &S, &T, n, r == 1);
      if (r == 1) { fast_chunks += vf_stat_fast - f0; fb_chunks += vf_stat_fallback - b0; }
      if (alias) { memcpy(outs[r][0], Xa, sizeof X); for (int i = n; i < MAXN + CAN; i++) outs[r][0][i] = fbits(0x7fc0dead); }
    }
    lanes += n;
    int bad = 0;
    for (int c = 0; c < 3; c++) {
      if (memcmp(A[c], B[c], (n + CAN) * sizeof(float))) bad = 1;
      for (int i = 0; i < n; i++) if (memcmp(&A[c][i], &C[c][i], 4)) {
        float in[3] = {X[bx ? 0 : i], Y[by ? 0 : i], Z[bz ? 0 : i]}; int clean = 1;
        for (int q = 0; q < 3; q++) if (!isfinite(in[q]) || (in[q] != 0 && fabsf(in[q]) < FLT_MIN) || fabsf(in[q]) > 1e30f) clean = 0;
        for (int q = 0; q < 3; q++) if (!isfinite(S.V[q]) || !(S.V[q] > 0) || !isfinite(OOB.V[q]) || !isfinite(T.V[q])) clean = 0;
        if (clean) { pure_clean_mism++; if (pure_clean_mism <= 5) { uint32_t a, b; memcpy(&a, &A[c][i], 4); memcpy(&b, &C[c][i], 4);
          P("PURE-NATIVE MISMATCH on clean input: case %d lane %d comp %d orig %08x native %08x in (%a %a %a) S(%g %g %g) T(%g %g %g)\n", t, i, c, a, b, in[0], in[1], in[2], S.V[0], S.V[1], S.V[2], T.V[0], T.V[1], T.V[2]); } }
        pure_lane_mism++; break; }
    }
    if (bad && mism < 10) {
      for (int i = 0; i < n + CAN; i++) for (int c = 0; c < 3; c++) if (memcmp(&A[c][i], &B[c][i], 4)) {
        uint32_t a, b; memcpy(&a, &A[c][i], 4); memcpy(&b, &B[c][i], 4);
        P("MISMATCH case %d lane %d comp %d: orig %08x (%g) native %08x (%g) in (%a %a %a) S(%g %g %g) T(%g %g %g) n=%d const=%d%d%d ds=%d\n",
          t, i, c, a, A[c][i], b, B[c][i], X[bx ? 0 : i], Y[by ? 0 : i], Z[bz ? 0 : i], S.V[0], S.V[1], S.V[2], T.V[0], T.V[1], T.V[2], n, bx, by, bz, datasize);
        i = n + CAN; break;
      }
    }
    mism += bad;
    free(D);
  }
  P("cases %d, lanes %ld, in-place cases %ld: MISMATCHING CASES %ld (fast chunks %ld, handed back %ld)\n",
    cases, lanes, alias_cases, mism, fast_chunks, fb_chunks);
  P("info: pure-native (no hand-back) lane mismatches vs original: %ld, of which on clean inputs: %ld\n", pure_lane_mism, pure_clean_mism);

  // benchmark: realistic case, 32^3 field, positions inside the bounds
  {
    enum { BN = 4096 };
    static float bx_[BN], by_[BN], bz_[BN], o[3][BN];
    vf_vec S = {{32, 32, 32}}, MN = {{-500, -500, -100}}, OOB = {{1 / 1000.0, 1 / 1000.0, 1 / 400.0}}, T = {{0, 0, 0}};
    int16_t* D = malloc(3 * 32 * 32 * 32 * 2); for (int i = 0; i < 3 * 32 * 32 * 32; i++) D[i] = (int16_t)(0x3000 + (rnd() & 0xfff));
    for (int i = 0; i < BN; i++) { bx_[i] = (float)(-500 + ru() * 1000); by_[i] = (float)(-500 + ru() * 1000); bz_[i] = (float)(-100 + ru() * 400); }
    LARGE_INTEGER fq, t0, t1; QueryPerformanceFrequency(&fq);
    for (int r = 0; r < 2; r++) {
      long it = 0; QueryPerformanceCounter(&t0);
      do {
        if (r == 0) orig(bx_, by_, bz_, 0, 0, 0, o[0], o[1], o[2], D, 3 * 32768 - 6, &MN, &OOB, &S, &T, BN);
        else vf_sample(bx_, by_, bz_, 0, 0, 0, o[0], o[1], o[2], D, 3 * 32768 - 6, &MN, &OOB, &S, &T, BN, 1);
        it++; QueryPerformanceCounter(&t1);
      } while ((t1.QuadPart - t0.QuadPart) * 1000 < (long long)bench_ms * fq.QuadPart);
      double ns = (double)(t1.QuadPart - t0.QuadPart) * 1e9 / fq.QuadPart / ((double)it * BN);
      P("bench %s: %.2f ns/instance (%ld calls of %d)\n", r == 0 ? "original x64 AVX1" : "native vf_sample", ns, it, BN);
    }
  }
  if (L) fclose(L);
  return mism ? 1 : 0;
}
