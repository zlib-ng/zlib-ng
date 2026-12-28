/* adler32_avx512_vnni.c -- compute the Adler-32 checksum of a data stream
 * Based on Brian Bockelman's AVX2 version
 * Copyright (C) 1995-2011 Mark Adler
 * Authors:
 *   Adam Stylinski <kungfujesus06@gmail.com>
 *   Brian Bockelman <bockelman@gmail.com>
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#ifdef X86_AVX512VNNI

#include "zbuild.h"
#include "adler32_p.h"
#include "arch_functions.h"
#include <immintrin.h>
#include "x86_intrins.h"
#include "adler32_avx512_p.h"

Z_FORCEINLINE static uint32_t adler32_copy_impl(uint32_t adler, uint8_t *dst, const uint8_t *src, size_t len, const int COPY) {
    uint32_t adler0, adler1;
    adler1 = (adler >> 16) & 0xffff;
    adler0 = adler & 0xffff;

rem_peel:
    if (COPY && len && len < 64) {
        __mmask64 storemask = (0xFFFFFFFFFFFFFFFFUL >> (64 - len));
        __m512i copy_vec = _mm512_maskz_loadu_epi8(storemask, src);
        _mm512_mask_storeu_epi8(dst, storemask, copy_vec);
    }

    if (len < 32) {
#ifdef __clang__
        /* Clang 17+ omits vzeroupper here: https://github.com/llvm/llvm-project/issues/251253 */
        _mm256_zeroupper();
#endif
        return adler32_ssse3(adler, src, len);
    }

    if (len < 64)
        return adler32_avx2(adler, src, len);

    const __m512i dot2v = _mm512_set_epi8(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
                                          20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37,
                                          38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55,
                                          56, 57, 58, 59, 60, 61, 62, 63, 64);

    const __m512i zero = _mm512_setzero_si512();
    __m512i vs1, vs2_0;

    while (len >= 64) {
        vs1 = _mm512_setzero_si512();
        vs2_0 = _mm512_setzero_si512();
        size_t k = ALIGN_DOWN(MIN(len, NMAX), (size_t)64);
        len -= k;
        /* The sums start at zero and the incoming s1 enters s2 here, so the vector work does not wait on the
         * previous call's checksum */
        adler1 += (uint32_t)k * adler0;
        __m512i vs1_0 = vs1;
        __m512i vs3 = _mm512_setzero_si512();

        __m512i vs2_1 = _mm512_setzero_si512();
        __m512i vs2_2 = _mm512_setzero_si512();
        __m512i vs2_3 = _mm512_setzero_si512();

        __m512i vbuf0, vbuf1, vbuf2, vbuf3;

        /* Remainder peeling for 256-byte alignment boundaries */
        while (k % 256) {
            vbuf0 = _mm512_loadu_si512((__m512i*)src);
            if (COPY) {
                _mm512_storeu_si512((__m512i*)dst, vbuf0);
                dst += 64;
            }
            src += 64;
            k -= 64;

            __m512i vs1_sad = _mm512_sad_epu8(vbuf0, zero);
            vs1 = _mm512_add_epi32(vs1, vs1_sad);
            vs3 = _mm512_add_epi32(vs3, vs1_0);
            vs2_0 = _mm512_dpbusd_epi32(vs2_0, vbuf0, dot2v);
            vs1_0 = vs1;
        }

        /* Manually unrolled by 4 to maximize ILP with separate accumulators */
        while (k >= 256) {
            vbuf0 = _mm512_loadu_si512((__m512i*)src);
            vbuf1 = _mm512_loadu_si512((__m512i*)(src + 64));
            vbuf2 = _mm512_loadu_si512((__m512i*)(src + 128));
            vbuf3 = _mm512_loadu_si512((__m512i*)(src + 192));
            if (COPY) {
                _mm512_storeu_si512((__m512i*)dst, vbuf0);
                _mm512_storeu_si512((__m512i*)(dst + 64), vbuf1);
                _mm512_storeu_si512((__m512i*)(dst + 128), vbuf2);
                _mm512_storeu_si512((__m512i*)(dst + 192), vbuf3);
                dst += 256;
            }
            src += 256;
            k -= 256;

            // Chunk 0
            __m512i vs1_sad0 = _mm512_sad_epu8(vbuf0, zero);
            vs1 = _mm512_add_epi32(vs1, vs1_sad0);
            vs3 = _mm512_add_epi32(vs3, vs1_0);
            vs2_0 = _mm512_dpbusd_epi32(vs2_0, vbuf0, dot2v);

            // Chunk 1
            vs3 = _mm512_add_epi32(vs3, vs1);
            __m512i vs1_sad1 = _mm512_sad_epu8(vbuf1, zero);
            vs1 = _mm512_add_epi32(vs1, vs1_sad1);
            vs2_1 = _mm512_dpbusd_epi32(vs2_1, vbuf1, dot2v);

            // Chunk 2
            vs3 = _mm512_add_epi32(vs3, vs1);
            __m512i vs1_sad2 = _mm512_sad_epu8(vbuf2, zero);
            vs1 = _mm512_add_epi32(vs1, vs1_sad2);
            vs2_2 = _mm512_dpbusd_epi32(vs2_2, vbuf2, dot2v);

            // Chunk 3
            vs3 = _mm512_add_epi32(vs3, vs1);
            __m512i vs1_sad3 = _mm512_sad_epu8(vbuf3, zero);
            vs1 = _mm512_add_epi32(vs1, vs1_sad3);
            vs2_3 = _mm512_dpbusd_epi32(vs2_3, vbuf3, dot2v);

            vs1_0 = vs1;
        }

        /* Scale baseline accumulators by 64 bytes. 128 rolls over the sign bit
         * and the dot product instruction forces the multiplicand to be interpreted
         * as signed prior to the accumulation */
        vs3 = _mm512_slli_epi32(vs3, 6);
        vs2_0 = _mm512_add_epi32(vs2_0, vs3);

        vs2_0 = _mm512_add_epi32(vs2_0, vs2_1);
        vs2_2 = _mm512_add_epi32(vs2_2, vs2_3);
        vs2_0 = _mm512_add_epi32(vs2_0, vs2_2);

        adler0 = (adler0 + partial_hsum(vs1)) % BASE;
        adler1 = (adler1 + _mm512_reduce_add_epu32(vs2_0)) % BASE;
    }

    adler = adler0 | (adler1 << 16);

    /* Process tail (len < 64). */
    if (len) {
        goto rem_peel;
    }

    return adler;
}

Z_INTERNAL uint32_t adler32_avx512_vnni(uint32_t adler, const uint8_t *src, size_t len) {
    return adler32_copy_impl(adler, NULL, src, len, 0);
}

Z_INTERNAL uint32_t adler32_copy_avx512_vnni(uint32_t adler, uint8_t *dst, const uint8_t *src, size_t len) {
    return adler32_copy_impl(adler, dst, src, len, 1);
}

#endif
