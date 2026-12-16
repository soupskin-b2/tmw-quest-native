// Native replacement for the ISPC kernel ispc::SampleVectorField (Niagara, UE 5.3 / UEAS_Release_V6,
// Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraDataInterfaceVectorField.ispc), as the game runs it
// under FEX: the AVX1 target (exe rva 0x7c1d10; ISPC level global rva 0x7ed9e60 == 2).
//
// Parity contract: bit-identical outputs to the original x64 kernel. IEEE add/sub/mul/floor/float<->double
// conversions are exact on both ISAs given the same operation order and no FMA contraction (build with
// -ffp-contract=off). Where x86 and AArch64 differ (min/max with NaN or signed zeros, cvttpd2dq overflow, NaN
// sign/payload, DAZ/FTZ), the code emulates x86 (max86/min86/cvtt86) and, in addition, any chunk with a
// non-finite or denormal input, a non-finite intermediate position or a non-finite/denormal output is handed
// back to the original x64 code (lanes are independent, so chunking does not change results).
// Written as structure-of-arrays passes over chunks of 64 so the compiler vectorises them (NEON f64x2).
// Checked against the original by native/vectorfield/vf_test.c (PC: x64 original; Quest: original under FEX).
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "vf.h"

vf_fn vf_original = 0;
volatile long vf_stat_fast = 0, vf_stat_fallback = 0, vf_stat_calls = 0;

#define CHUNK 64

static inline double max86(double a, double b) { return a > b ? a : b; }   // maxpd a, b
static inline double min86(double a, double b) { return a < b ? a : b; }   // minpd a, b
static inline int32_t cvtt86(double x) {                                   // cvttpd2dq
  return (x > -2147483649.0 && x < 2147483648.0) ? (int32_t)x : INT32_MIN;
}
// 1 when x is NaN/inf or a nonzero denormal (float bits)
static inline uint32_t bad_f(uint32_t b) {
  uint32_t e = b & 0x7f800000u, m = b & 0x007fffffu;
  return (e == 0x7f800000u) | ((e == 0) & (m != 0));
}
static inline uint64_t bad_d_inf(double x) {   // 1 when NaN/inf
  uint64_t b; memcpy(&b, &x, 8);
  return (b & 0x7ff0000000000000ull) == 0x7ff0000000000000ull;
}
static inline float h2f_fast(uint16_t h) {     // ISPC half_to_float_fast
  uint32_t s = (uint32_t)(int32_t)(int16_t)h & 0x80000000u;
  uint32_t b = (s | (((uint32_t)h << 13) & 0x0fffe000u)) + 0x38000000u;
  float f; memcpy(&f, &b, 4); return f;
}

void vf_sample(const float* XParam, const float* YParam, const float* ZParam,
               uint8_t bXConst, uint8_t bYConst, uint8_t bZConst,
               float* OutX, float* OutY, float* OutZ,
               const int16_t* Data, int32_t DataSize,
               const vf_vec* MinB, const vf_vec* OOB, const vf_vec* Size, const vf_vec* Tiling,
               int32_t NumInstances, int allow_fallback)
{
  vf_stat_calls++;
  const int chk = allow_fallback;   // 0 = pure native (test mode): no hand-back
  double S[3], SM1[3], OOS[3], MN[3], OB[3], T[3];
  int uniform_ok = 1;
  for (int c = 0; c < 3; c++) {
    S[c] = Size->V[c]; MN[c] = MinB->V[c]; OB[c] = OOB->V[c]; T[c] = Tiling->V[c];
    SM1[c] = S[c] - 1.0; OOS[c] = 1.0 / S[c];
    if (bad_d_inf(S[c]) || !(S[c] > 0.0) || bad_d_inf(MN[c]) || bad_d_inf(OB[c]) || bad_d_inf(T[c]) || bad_d_inf(OOS[c]))
      uniform_ok = 0;
  }
  const double S0 = S[0], SxSy = S[0] * S[1];
  if (!(S[0] * S[1] * S[2] < 2147483647.0)) uniform_ok = 0;
  const float* In[3] = { XParam, YParam, ZParam };
  const uint8_t Cst[3] = { bXConst, bYConst, bZConst };
  const uint16_t* D = (const uint16_t*)Data;

  for (int32_t base = 0; base < NumInstances; base += CHUNK) {
    const int32_t n = NumInstances - base < CHUNK ? NumInstances - base : CHUNK;
    double I0[3][CHUNK], I1[3][CHUNK], F[3][CHUNK];
    uint32_t bad = (uint32_t)(!uniform_ok && chk);
    for (int c = 0; c < 3 && !bad; c++) {
      float fin[CHUNK];
      if (Cst[c]) for (int k = 0; k < n; k++) fin[k] = In[c][0];
      else memcpy(fin, In[c] + base, n * sizeof(float));
      uint32_t bi = 0; uint64_t bp = 0;
      const double mn = MN[c], ob = OB[c], s = S[c], oos = OOS[c], t = T[c], sm1 = SM1[c];
      for (int k = 0; k < n; k++) {
        uint32_t fb; memcpy(&fb, &fin[k], 4); bi |= bad_f(fb);
        double p = (double)fin[k];
        p = (p - mn) * ob;
        p = p * s;
        p = p - 0.5;
        bp |= bad_d_inf(p);
        double i0 = floor(p), i1 = i0 + 1.0;
        F[c][k] = p - i0;
        i0 = i0 - t * floor(i0 * oos) * s;
        i1 = i1 - t * floor(i1 * oos) * s;
        I0[c][k] = min86(max86(i0, 0.0), sm1);
        I1[c][k] = min86(max86(i1, 0.0), sm1);
      }
      if (chk) bad |= bi | (uint32_t)bp;
    }
    if (!bad) {
      // corner indices (ISPC order of operations), clamp to [0, DataSize] as ReadHalfVector does
      int32_t idx[8][CHUNK];
      for (int k = 0; k < n; k++) {
        const double y0 = S0 * I0[1][k], y1 = S0 * I1[1][k], z0 = SxSy * I0[2][k], z1 = SxSy * I1[2][k];
        const double x0 = I0[0][k], x1 = I1[0][k];
        int32_t v[8] = { cvtt86(x0 + y0 + z0), cvtt86(x1 + y0 + z0), cvtt86(x0 + y1 + z0), cvtt86(x1 + y1 + z0),
                         cvtt86(x0 + y0 + z1), cvtt86(x1 + y0 + z1), cvtt86(x0 + y1 + z1), cvtt86(x1 + y1 + z1) };
        for (int j = 0; j < 8; j++) idx[j][k] = (v[j] >= 0 && v[j] <= DataSize) ? v[j] : 0;
      }
      float out[3][CHUNK];
      uint32_t bo = 0;
      for (int c = 0; c < 3; c++) {
        float cv[8][CHUNK];
        for (int j = 0; j < 8; j++)
          for (int k = 0; k < n; k++) cv[j][k] = h2f_fast(D[(int64_t)(int32_t)((uint32_t)idx[j][k] * 3u) + c]);
        for (int k = 0; k < n; k++) {
          const double fx = F[0][k], fy = F[1][k], fz = F[2][k];
          const double v000 = cv[0][k], v100 = cv[1][k], v010 = cv[2][k], v110 = cv[3][k];
          const double v001 = cv[4][k], v101 = cv[5][k], v011 = cv[6][k], v111 = cv[7][k];
          const double V00 = v000 + (v100 - v000) * fx;
          const double V10 = v010 + (v110 - v010) * fx;
          const double V0 = V00 + (V10 - V00) * fy;
          const double V01 = v001 + (v101 - v001) * fx;
          const double V11 = v011 + (v111 - v011) * fx;
          const double V1 = V01 + (V11 - V01) * fy;
          const float o = (float)(V0 + (V1 - V0) * fz);
          uint32_t ob; memcpy(&ob, &o, 4); bo |= bad_f(ob);
          out[c][k] = o;
        }
      }
      if (chk) bad |= bo;
      if (!bad) {
        memcpy(OutX + base, out[0], n * sizeof(float));
        memcpy(OutY + base, out[1], n * sizeof(float));
        memcpy(OutZ + base, out[2], n * sizeof(float));
        vf_stat_fast++;
        continue;
      }
    }
    if (vf_original) {
      vf_original(bXConst ? XParam : XParam + base, bYConst ? YParam : YParam + base, bZConst ? ZParam : ZParam + base,
                  bXConst, bYConst, bZConst, OutX + base, OutY + base, OutZ + base,
                  Data, DataSize, MinB, OOB, Size, Tiling, n);
    }
    vf_stat_fallback++;
  }
}
