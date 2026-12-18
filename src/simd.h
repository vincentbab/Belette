#ifndef SIMD_H_INCLUDED
#define SIMD_H_INCLUDED

#include <cstdint>

#if defined(__AVX512F__) && defined(__AVX512BW__)
#define USE_AVX512
#elif defined(__AVX2__)
#define USE_AVX2
#endif

#if defined(USE_AVX512) || defined(USE_AVX2)
#define USE_SIMD
#include <immintrin.h>
#endif

#if (defined(USE_AVX512) && defined(__AVX512VNNI__)) || (defined(USE_AVX2) && defined(__AVXVNNI__))
#define USE_VNNI
#endif

namespace Belette {

#if defined(USE_AVX512)
using Vec = __m512i;

inline Vec vecLoad(const int16_t *p) { return _mm512_load_si512(p); }
inline void vecStore(int16_t *p, Vec v) { _mm512_store_si512(p, v); }
inline Vec vecZero() { return _mm512_setzero_si512(); }
inline Vec vecSet16(int16_t x) { return _mm512_set1_epi16(x); }
inline Vec vecAdd16(Vec a, Vec b) { return _mm512_add_epi16(a, b); }
inline Vec vecSub16(Vec a, Vec b) { return _mm512_sub_epi16(a, b); }
inline Vec vecMax16(Vec a, Vec b) { return _mm512_max_epi16(a, b); }
inline Vec vecMin16(Vec a, Vec b) { return _mm512_min_epi16(a, b); }
inline Vec vecMullo16(Vec a, Vec b) { return _mm512_mullo_epi16(a, b); }
inline Vec vecMulhi16(Vec a, Vec b) { return _mm512_mulhi_epi16(a, b); }
template<int N> inline Vec vecSlli16(Vec a) { return _mm512_slli_epi16(a, N); }
inline Vec vecMadd16(Vec a, Vec b) { return _mm512_madd_epi16(a, b); }
inline Vec vecAdd32(Vec a, Vec b) { return _mm512_add_epi32(a, b); }
inline int vecHsum32(Vec v) { return _mm512_reduce_add_epi32(v); }
inline Vec vecLoad8(const void *p) { return _mm512_load_si512(p); }
inline void vecStore8(void *p, Vec v) { _mm512_store_si512(p, v); }
inline Vec vecMaddubs(Vec u8, Vec i8) { return _mm512_maddubs_epi16(u8, i8); }
inline Vec vecPackus16(Vec a, Vec b) { return _mm512_packus_epi16(a, b); }
inline Vec vecSet32(int32_t x) { return _mm512_set1_epi32(x); }
inline unsigned vecNonZero32(Vec v) { return _mm512_test_epi32_mask(v, v); }
#if defined(USE_VNNI)
inline Vec vecDpbusd(Vec sum, Vec u8, Vec i8) { return _mm512_dpbusd_epi32(sum, u8, i8); }
#endif

using VecF = __m512;

inline VecF vecfLoad(const float *p) { return _mm512_load_ps(p); }
inline void vecfStore(float *p, VecF v) { _mm512_store_ps(p, v); }
inline VecF vecfSet(float x) { return _mm512_set1_ps(x); }
inline VecF vecfZero() { return _mm512_setzero_ps(); }
inline VecF vecfFromInt(Vec v) { return _mm512_cvtepi32_ps(v); }
inline VecF vecfAdd(VecF a, VecF b) { return _mm512_add_ps(a, b); }
inline VecF vecfMul(VecF a, VecF b) { return _mm512_mul_ps(a, b); }
inline VecF vecfFma(VecF a, VecF b, VecF c) { return _mm512_fmadd_ps(a, b, c); }
inline VecF vecfClamp(VecF v, VecF lo, VecF hi) { return _mm512_min_ps(_mm512_max_ps(v, lo), hi); }
inline float vecfHsum(VecF v) { return _mm512_reduce_add_ps(v); }
#elif defined(USE_AVX2)
using Vec = __m256i;

inline Vec vecLoad(const int16_t *p) { return _mm256_load_si256(reinterpret_cast<const Vec*>(p)); }
inline void vecStore(int16_t *p, Vec v) { _mm256_store_si256(reinterpret_cast<Vec*>(p), v); }
inline Vec vecZero() { return _mm256_setzero_si256(); }
inline Vec vecSet16(int16_t x) { return _mm256_set1_epi16(x); }
inline Vec vecAdd16(Vec a, Vec b) { return _mm256_add_epi16(a, b); }
inline Vec vecSub16(Vec a, Vec b) { return _mm256_sub_epi16(a, b); }
inline Vec vecMax16(Vec a, Vec b) { return _mm256_max_epi16(a, b); }
inline Vec vecMin16(Vec a, Vec b) { return _mm256_min_epi16(a, b); }
inline Vec vecMullo16(Vec a, Vec b) { return _mm256_mullo_epi16(a, b); }
inline Vec vecMulhi16(Vec a, Vec b) { return _mm256_mulhi_epi16(a, b); }
template<int N> inline Vec vecSlli16(Vec a) { return _mm256_slli_epi16(a, N); }
inline Vec vecMadd16(Vec a, Vec b) { return _mm256_madd_epi16(a, b); }
inline Vec vecAdd32(Vec a, Vec b) { return _mm256_add_epi32(a, b); }
inline int vecHsum32(Vec v) {
    __m128i s = _mm_add_epi32(_mm256_castsi256_si128(v), _mm256_extracti128_si256(v, 1));
    s = _mm_add_epi32(s, _mm_shuffle_epi32(s, _MM_SHUFFLE(1, 0, 3, 2)));
    s = _mm_add_epi32(s, _mm_shuffle_epi32(s, _MM_SHUFFLE(2, 3, 0, 1)));
    return _mm_cvtsi128_si32(s);
}
inline Vec vecLoad8(const void *p) { return _mm256_load_si256(reinterpret_cast<const Vec*>(p)); }
inline void vecStore8(void *p, Vec v) { _mm256_store_si256(reinterpret_cast<Vec*>(p), v); }
inline Vec vecMaddubs(Vec u8, Vec i8) { return _mm256_maddubs_epi16(u8, i8); }
inline Vec vecPackus16(Vec a, Vec b) { return _mm256_packus_epi16(a, b); }
inline Vec vecSet32(int32_t x) { return _mm256_set1_epi32(x); }
inline unsigned vecNonZero32(Vec v) {
    return _mm256_movemask_ps(_mm256_castsi256_ps(_mm256_cmpgt_epi32(v, _mm256_setzero_si256())));
}
#if defined(USE_VNNI)
inline Vec vecDpbusd(Vec sum, Vec u8, Vec i8) { return _mm256_dpbusd_avx_epi32(sum, u8, i8); }
#endif

using VecF = __m256;

inline VecF vecfLoad(const float *p) { return _mm256_load_ps(p); }
inline void vecfStore(float *p, VecF v) { _mm256_store_ps(p, v); }
inline VecF vecfSet(float x) { return _mm256_set1_ps(x); }
inline VecF vecfZero() { return _mm256_setzero_ps(); }
inline VecF vecfFromInt(Vec v) { return _mm256_cvtepi32_ps(v); }
inline VecF vecfAdd(VecF a, VecF b) { return _mm256_add_ps(a, b); }
inline VecF vecfMul(VecF a, VecF b) { return _mm256_mul_ps(a, b); }
#if defined(__FMA__)
inline VecF vecfFma(VecF a, VecF b, VecF c) { return _mm256_fmadd_ps(a, b, c); }
#else
inline VecF vecfFma(VecF a, VecF b, VecF c) { return _mm256_add_ps(_mm256_mul_ps(a, b), c); }
#endif
inline VecF vecfClamp(VecF v, VecF lo, VecF hi) { return _mm256_min_ps(_mm256_max_ps(v, lo), hi); }
inline float vecfHsum(VecF v) {
    __m128 s = _mm_add_ps(_mm256_castps256_ps128(v), _mm256_extractf128_ps(v, 1));
    s = _mm_add_ps(s, _mm_movehl_ps(s, s));
    s = _mm_add_ss(s, _mm_shuffle_ps(s, s, 1));
    return _mm_cvtss_f32(s);
}
#endif

#if defined(USE_SIMD)
constexpr int VEC_SIZE = sizeof(Vec) / sizeof(int16_t);

using Vec128 = __m128i;

inline Vec128 vec128Zero() { return _mm_setzero_si128(); }
inline Vec128 vec128Set16(int16_t x) { return _mm_set1_epi16(x); }
inline Vec128 vec128LoadU(const void *p) { return _mm_loadu_si128(reinterpret_cast<const Vec128*>(p)); }
inline void vec128StoreU(void *p, Vec128 v) { _mm_storeu_si128(reinterpret_cast<Vec128*>(p), v); }
inline Vec128 vec128Add16(Vec128 a, Vec128 b) { return _mm_add_epi16(a, b); }

#if !defined(USE_VNNI)
inline Vec vecDpbusd(Vec sum, Vec u8, Vec i8) { return vecAdd32(sum, vecMadd16(vecMaddubs(u8, i8), vecSet16(1))); }
#endif
#endif

} /* namespace Belette */

#endif /* SIMD_H_INCLUDED */
