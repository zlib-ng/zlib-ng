/* adler32_avx2.c -- compute the Adler-32 checksum of a data stream
 * Copyright (C) 1995-2011 Mark Adler
 * Copyright (C) 2022 Adam Stylinski
 * Authors:
 *   Brian Bockelman <bockelman@gmail.com>
 *   Adam Stylinski <kungfujesus06@gmail.com>
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#ifdef X86_AVX2

#include "zbuild.h"
#include <immintrin.h>
#include "adler32_p.h"
#include "adler32_avx2_p.h"
#include "x86_intrins.h"

extern uint32_t adler32_copy_sse42(uint32_t adler, uint8_t *dst, const uint8_t *src, size_t len);
extern uint32_t adler32_ssse3(uint32_t adler, const uint8_t *src, size_t len);

/* Adds the 64 bytes at src + off to the sums, copying them to dst + off when COPY. Each 64 bytes add 64 times the
 * preceding vs1 to vs2, which vs3 defers. Adding both SADs to vs1 at once keeps vs1 one add deep per 64 bytes. */
Z_FORCEINLINE static void adler32_avx2_step(__m256i *vs1, __m256i *vs2, __m256i *vs2_0, __m256i *vs3, uint8_t *dst,
                                            const uint8_t *src, size_t off, const __m256i *dot2v,
                                            const __m256i *dot2v_0, const __m256i *dot3v, const int COPY) {
    const __m256i zero = _mm256_setzero_si256();
    __m256i vbuf = _mm256_loadu_si256((__m256i*)(src + off));
    if (COPY)
        _mm256_storeu_si256((__m256i*)(dst + off), vbuf);
    __m256i vbuf_0 = _mm256_loadu_si256((__m256i*)(src + off + 32));
    if (COPY)
        _mm256_storeu_si256((__m256i*)(dst + off + 32), vbuf_0);
    *vs3 = _mm256_add_epi32(*vs3, *vs1);
    *vs1 = _mm256_add_epi32(*vs1, _mm256_add_epi32(_mm256_sad_epu8(vbuf, zero), _mm256_sad_epu8(vbuf_0, zero)));
    __m256i vsum2 = _mm256_madd_epi16(_mm256_maddubs_epi16(vbuf, *dot2v), *dot3v); // sum 32 uint8s to 8 uint32s
    __m256i vsum2_0 = _mm256_madd_epi16(_mm256_maddubs_epi16(vbuf_0, *dot2v_0), *dot3v);
    *vs2 = _mm256_add_epi32(*vs2, vsum2);
    *vs2_0 = _mm256_add_epi32(*vs2_0, vsum2_0);
}

Z_FORCEINLINE static uint32_t adler32_copy_impl(uint32_t adler, uint8_t *dst, const uint8_t *src, size_t len, const int COPY) {
    uint32_t adler0, adler1;
    adler1 = (adler >> 16) & 0xffff;
    adler0 = adler & 0xffff;

rem_peel:
    if (len < 16) {
        return adler32_copy_tail(adler0, dst, src, len, adler1, 1, 15, COPY);
    } else if (len < 32) {
#ifdef __clang__
        /* Clang 17+ omits vzeroupper here: https://github.com/llvm/llvm-project/issues/251253 */
        _mm256_zeroupper();
#endif
        if (COPY) {
            return adler32_copy_sse42(adler, dst, src, len);
        } else {
            return adler32_ssse3(adler, src, len);
        }
    }

    const __m256i dot2v = _mm256_setr_epi8(64, 63, 62, 61, 60, 59, 58, 57, 56, 55, 54, 53, 52, 51, 50, 49, 48, 47,
                                           46, 45, 44, 43, 42, 41, 40, 39, 38, 37, 36, 35, 34, 33);
    const __m256i dot2v_0 = _mm256_setr_epi8(32, 31, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15,
                                             14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1);
    const __m256i dot3v = _mm256_set1_epi16(1);

    while (len >= 32) {
        __m256i vs1 = _mm256_setzero_si256();
        __m256i vs2 = _mm256_setzero_si256();
        __m256i vs3 = _mm256_setzero_si256();
        __m256i vs2_0 = _mm256_setzero_si256();

        size_t k = ALIGN_DOWN(MIN(len, NMAX), (size_t)32);
        len -= k;
        /* The sums start at zero and the incoming s1 enters s2 here, so the vector work does not wait on the
         * previous call's checksum */
        adler1 += (uint32_t)k * adler0;

        /* Four steps per trip. GCC's loop header copying leaves each accumulator in two registers with a copy on
         * every back edge, which this amortizes, and the longer stride of each load lets the hardware stride
         * prefetcher run further ahead once the data is out of L1. The exit test between the halves ends a basic
         * block: MSVC loads every step of a block up front, and it and GCC's copy loop spill four steps. */
        while (k >= 128) {
            adler32_avx2_step(&vs1, &vs2, &vs2_0, &vs3, dst, src, 0, &dot2v, &dot2v_0, &dot3v, COPY);
            adler32_avx2_step(&vs1, &vs2, &vs2_0, &vs3, dst, src, 64, &dot2v, &dot2v_0, &dot3v, COPY);
            if (k < 256) {
                src += 128;
                if (COPY)
                    dst += 128;
                k -= 128;
                break;
            }
            adler32_avx2_step(&vs1, &vs2, &vs2_0, &vs3, dst, src, 128, &dot2v, &dot2v_0, &dot3v, COPY);
            adler32_avx2_step(&vs1, &vs2, &vs2_0, &vs3, dst, src, 192, &dot2v, &dot2v_0, &dot3v, COPY);
            src += 256;
            if (COPY)
                dst += 256;
            k -= 256;
        }

        /* Under 128 bytes remain */
        if (k >= 64) {
            adler32_avx2_step(&vs1, &vs2, &vs2_0, &vs3, dst, src, 0, &dot2v, &dot2v_0, &dot3v, COPY);
            src += 64;
            if (COPY)
                dst += 64;
            k -= 64;
        }
        /* Defer the multiplication with 64 to outside of the loop */
        vs2 = _mm256_add_epi32(_mm256_add_epi32(vs2, vs2_0), _mm256_slli_epi32(vs3, 6));

        /* The last 32 bytes, if any, add 32 times the preceding vs1 to vs2. They come after the merge, which keeps
         * its adds off the path from their multiplies to the horizontal sum */
        if (k) {
            __m256i vbuf = _mm256_loadu_si256((__m256i*)src);
            if (COPY)
                _mm256_storeu_si256((__m256i*)dst, vbuf);
            __m256i vsum2 = _mm256_madd_epi16(_mm256_maddubs_epi16(vbuf, dot2v_0), dot3v);
            vs2 = _mm256_add_epi32(_mm256_add_epi32(vs2, _mm256_slli_epi32(vs1, 5)), vsum2);
            vs1 = _mm256_add_epi32(vs1, _mm256_sad_epu8(vbuf, _mm256_setzero_si256()));
            src += 32;
            if (COPY)
                dst += 32;
        }

        /* The compiler is generating the following sequence for this integer modulus
         * when done the scalar way, in GPRs:

         adler = (s1_unpack[0] % BASE) + (s1_unpack[1] % BASE) + (s1_unpack[2] % BASE) + (s1_unpack[3] % BASE) +
                 (s1_unpack[4] % BASE) + (s1_unpack[5] % BASE) + (s1_unpack[6] % BASE) + (s1_unpack[7] % BASE);

         mov    $0x80078071,%edi // move magic constant into 32 bit register %edi
         ...
         vmovd  %xmm1,%esi // move vector lane 0 to 32 bit register %esi
         mov    %rsi,%rax  // zero-extend this value to 64 bit precision in %rax
         imul   %rdi,%rsi // do a signed multiplication with magic constant and vector element
         shr    $0x2f,%rsi // shift right by 47
         imul   $0xfff1,%esi,%esi // do a signed multiplication with value truncated to 32 bits with 0xfff1
         sub    %esi,%eax // subtract lower 32 bits of original vector value from modified one above
         ...
         // repeats for each element with vpextract instructions

         This is tricky with AVX2 for a number of reasons:
             1.) There's no 64 bit multiplication instruction, but there is a sequence to get there
             2.) There's ways to extend vectors to 64 bit precision, but no simple way to truncate
                 back down to 32 bit precision later (there is in AVX512)
             3.) Full width integer multiplications aren't cheap

         We can, however, do a relatively cheap sequence for horizontal sums.
         Then, we simply do the integer modulus on the resulting 64 bit GPR, on a scalar value. It was
         previously thought that casting to 64 bit precision was needed prior to the horizontal sum, but
         that is simply not the case, as NMAX is defined as the maximum number of scalar sums that can be
         performed on the maximum possible inputs before overflow
         */


         /* In AVX2-land, this trip through GPRs will probably be unavoidable, as there's no cheap and easy
          * conversion from 64 bit integer to 32 bit (needed for the inexpensive modulus with a constant).
          * This casting to 32 bit is cheap through GPRs (just register aliasing). See above for exactly
          * what the compiler is doing to avoid integer divisions. */
         adler0 = (adler0 + partial_hsum256(vs1)) % BASE;
         adler1 = (adler1 + hsum256(vs2)) % BASE;
    }

    adler = adler0 | (adler1 << 16);

    if (len) {
        goto rem_peel;
    }

    return adler;
}

Z_INTERNAL uint32_t adler32_avx2(uint32_t adler, const uint8_t *src, size_t len) {
    return adler32_copy_impl(adler, NULL, src, len, 0);
}

Z_INTERNAL uint32_t adler32_copy_avx2(uint32_t adler, uint8_t *dst, const uint8_t *src, size_t len) {
    return adler32_copy_impl(adler, dst, src, len, 1);
}

#endif
