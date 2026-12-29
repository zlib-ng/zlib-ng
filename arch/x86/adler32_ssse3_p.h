/* adler32_ssse3_p.h -- adler32 ssse3 utility functions
 * Copyright (C) 2022 Adam Stylinski
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#ifndef ADLER32_SSSE3_P_H_
#define ADLER32_SSSE3_P_H_

#ifdef X86_SSSE3

#include <immintrin.h>
#include <stdint.h>

/* Keeps the last n bytes of a vector, loaded at tail_mask + 16 + n for 16 bytes or tail_mask + n for 32 */
static const uint8_t ALIGNED_(64) tail_mask[64] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255
};

/* Add the last n bytes of vbuf, the 16 bytes the input ends with, to sums that already hold the rest */
Z_FORCEINLINE static void adler32_tail_ssse3(__m128i *vs1, __m128i *vs2, __m128i vbuf, size_t n, __m128i weights) {
    vbuf = _mm_and_si128(vbuf, _mm_loadu_si128((const __m128i*)(tail_mask + 16 + n)));
    *vs2 = _mm_add_epi32(*vs2, _mm_mul_epu32(*vs1, _mm_set1_epi32((int)n)));
    *vs2 = _mm_add_epi32(*vs2, _mm_madd_epi16(_mm_maddubs_epi16(vbuf, weights), _mm_set1_epi16(1)));
    *vs1 = _mm_add_epi32(*vs1, _mm_sad_epu8(vbuf, _mm_setzero_si128()));
}

static inline uint32_t partial_hsum(__m128i x) {
    __m128i second_int = _mm_srli_si128(x, 8);
    __m128i sum = _mm_add_epi32(x, second_int);
    return (uint32_t)_mm_cvtsi128_si32(sum);
}

static inline uint32_t hsum(__m128i x) {
    __m128i sum1 = _mm_unpackhi_epi64(x, x);
    __m128i sum2 = _mm_add_epi32(x, sum1);
    __m128i sum3 = _mm_shuffle_epi32(sum2, 0x01);
    __m128i sum4 = _mm_add_epi32(sum2, sum3);
    return (uint32_t)_mm_cvtsi128_si32(sum4);
}
#endif

#endif
