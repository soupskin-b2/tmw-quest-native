#pragma once
#include <stdint.h>
typedef struct { double V[3]; } vf_vec;   // ispc::FVector with LWC (3 doubles, 24 bytes)
// C ABI of the ISPC export SampleVectorField (uniform bool -> 1 byte, int -> int32)
typedef void (*vf_fn)(const float*, const float*, const float*, uint8_t, uint8_t, uint8_t,
                      float*, float*, float*, const int16_t*, int32_t,
                      const vf_vec*, const vf_vec*, const vf_vec*, const vf_vec*, int32_t);
extern vf_fn vf_original;
extern volatile long vf_stat_fast, vf_stat_fallback, vf_stat_calls;
void vf_sample(const float* XParam, const float* YParam, const float* ZParam,
               uint8_t bXConst, uint8_t bYConst, uint8_t bZConst,
               float* OutX, float* OutY, float* OutZ,
               const int16_t* Data, int32_t DataSize,
               const vf_vec* MinB, const vf_vec* OOB, const vf_vec* Size, const vf_vec* Tiling,
               int32_t NumInstances, int allow_fallback);
