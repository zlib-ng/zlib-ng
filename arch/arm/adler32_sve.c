/* adler32_sve.c -- SVE2 version of adler32
 * For conditions of distribution and use, see copyright notice in zlib.h
 *
 * Based on the NEON DotProd adler32 (adler32_neon_tpl.h): svdot_u32 folds four bytes into
 * one 32-bit lane. Each chunk is dotted against all-ones for the plain sum and against a
 * 64..1 tap row for the position-weighted sum; a scaled prefix sum of the plain sums
 * supplies the cross-block weighting. Four accumulator sets let the dot products pipeline.
 */

#ifdef ARM_SVE2

#include "zbuild.h"
#include "adler32_p.h"

#include <arm_sve.h>

/* Position weights, counting down 64..1 per 64-byte block (same row as NEON).
 * Must be uint8_t for svdot_u32. */
static const uint8_t ALIGNED_(64) adler32_sve_taps[64] = {
    64, 63, 62, 61, 60, 59, 58, 57,
    56, 55, 54, 53, 52, 51, 50, 49,
    48, 47, 46, 45, 44, 43, 42, 41,
    40, 39, 38, 37, 36, 35, 34, 33,
    32, 31, 30, 29, 28, 27, 26, 25,
    24, 23, 22, 21, 20, 19, 18, 17,
    16, 15, 14, 13, 12, 11, 10, 9,
    8, 7, 6, 5, 4, 3, 2, 1 };

/* Lengths at which the alignment peel starts to pay for itself; below these the  peel's scalar
 * head costs more than the misalignment it avoids. Copying peels earlier than hashing. */
#define ADLER32_SVE_COPY_PEEL_MIN ((size_t)4096)
#define ADLER32_SVE_HASH_PEEL_MIN ((size_t)65536)

/* Low-setup path for short inputs (len < 64): a single accumulator chain, which beats the
 * four-set main loop below this size because fixed setup dominates. Only the last tap row
 * {16..1} is needed; each 16-byte block is one svdot_u32.
 *
 * IN: adler and sum2 are the component sums, already split (adler is the low 16 bits). */
Z_FORCEINLINE static uint32_t adler32_sve_small(uint32_t adler, uint32_t sum2, uint8_t *dst, const uint8_t *src,
                                                size_t len, const int COPY) {
    const svbool_t b8 = svptrue_b8();
    const svbool_t b32 = svptrue_b32();

    /* Zero the accumulators; the carried sums are folded in at the end. */
    svuint32_t adacc = svdup_n_u32(0);
    svuint32_t s2acc = svdup_n_u32(0);
    svuint32_t s1sums = svdup_n_u32(0);

    svuint8_t ones = svdup_n_u8(1);
    svuint8_t taps_low = svld1_u8(b8, adler32_sve_taps + 48); /* {16, 15, ..., 1} */

    for (size_t i = 0; i < (len >> 4); ++i) {
        svuint8_t d0 = svld1_u8(b8, src);
        if (COPY) {
            svst1_u8(b8, dst, d0);
            dst += 16;
        }

        s1sums = svadd_u32_z(b32, s1sums, adacc);
        adacc = svdot_u32(adacc, d0, ones);
        s2acc = svdot_u32(s2acc, d0, taps_low);

        src += 16;
    }

    /* Add the cross-block position weight: each earlier 16-byte block shifts these sums by 16. */
    s2acc = svadd_u32_z(b32, s2acc, svmul_n_u32_z(b32, s1sums, 16));

    /* Reduce modulo BASE and process the len < 16 tail. */
    uint32_t n_proc = (uint32_t)((len >> 4) << 4);
    uint32_t s1total = svaddv_u32(b32, adacc) + adler;
    uint32_t s2total = svaddv_u32(b32, s2acc) + adler * n_proc + sum2;
    return adler32_copy_tail(s1total, dst, src, len & 15, s2total, 1, 15, COPY);
}

/* Compute Adler-32 over len bytes, copying src to dst when COPY is set.
 *
 * Works in chunks sized so the 32-bit accumulators cannot overflow (see
 * adler32_p.h). Each chunk runs through 64-byte blocks handled by four
 * accumulator sets so the dot products pipeline. Per chunk it keeps the plain
 * byte sum and the position-weighted sum, the latter corrected by a scaled
 * prefix sum for the cross-block weighting. The carried sums are folded in
 * scalar at the end of each chunk, which keeps the chunks independent. */
Z_FORCEINLINE static uint32_t adler32_sve_copy_impl(uint32_t adler, uint8_t *dst, const uint8_t *src, size_t len,
                                                    const int COPY) {
    /* split Adler-32 into component sums */
    uint32_t sum2 = (adler >> 16) & 0xffff;
    adler &= 0xffff;

    /* in case user likes doing a byte at a time, keep it fast */
    if (UNLIKELY(len == 1))
        return adler32_copy_tail(adler, dst, src, 1, sum2, 1, 1, COPY);

    /* in case short lengths are provided, keep it somewhat fast */
    if (UNLIKELY(len < 16))
        return adler32_copy_tail(adler, dst, src, len, sum2, 1, 15, COPY);

    /* Small inputs: use the low-setup single-accumulator path. */
    if (len < 64) {
        return adler32_sve_small(adler, sum2, dst, src, len, COPY);
    }

    uint32_t pair[2];
    pair[0] = adler;
    pair[1] = sum2;

    /* For long inputs, peel to an aligned boundary first so the main loop runs
     * aligned. Copying aligns the destination; hashing aligns the source. Short
     * inputs skip the peel -- the scalar head would dominate. */
    size_t align_diff = 0;
    size_t n = NMAX_ALIGNED32;
    size_t peel_min = COPY ? ADLER32_SVE_COPY_PEEL_MIN : ADLER32_SVE_HASH_PEEL_MIN;
    if (len >= peel_min) {
        align_diff = MIN(ALIGN_DIFF(COPY ? dst : src, 32), len);
        if (align_diff) {
            adler32_copy_align(&pair[0], dst, src, align_diff, &pair[1], 31, COPY);
            if (COPY)
                dst += align_diff;
            src += align_diff;
            len -= align_diff;
            n = ALIGN_DOWN(n - align_diff, (size_t)32);
        }
    }

    const svbool_t b8 = svptrue_b8();
    const svbool_t b32 = svptrue_b32();

    /* Build the all-ones vector and the four tap rows once, outside the loop. */
    svuint8_t ones = svdup_n_u8(1);
    svuint8_t t0 = svld1_u8(b8, adler32_sve_taps);
    svuint8_t t1 = svld1_u8(b8, adler32_sve_taps + 16);
    svuint8_t t2 = svld1_u8(b8, adler32_sve_taps + 32);
    svuint8_t t3 = svld1_u8(b8, adler32_sve_taps + 48);

    while (len >= 16) {
        n = MIN(len, n);

        /* Save the carried sums; they are folded back in after the loop. */
        uint32_t seed1 = pair[0];
        uint32_t seed2 = pair[1];

        /* Four independent accumulator sets so the dot products pipeline. */
        svuint32_t adacc_a = svdup_n_u32(0);
        svuint32_t adacc_b = svdup_n_u32(0);
        svuint32_t adacc_c = svdup_n_u32(0);
        svuint32_t adacc_d = svdup_n_u32(0);
        svuint32_t s2acc_a = svdup_n_u32(0);
        svuint32_t s2acc_b = svdup_n_u32(0);
        svuint32_t s2acc_c = svdup_n_u32(0);
        svuint32_t s2acc_d = svdup_n_u32(0);
        svuint32_t s1sums_a = svdup_n_u32(0);
        svuint32_t s1sums_b = svdup_n_u32(0);
        svuint32_t s1sums_c = svdup_n_u32(0);
        svuint32_t s1sums_d = svdup_n_u32(0);
        svuint32_t s3acc_0 = svdup_n_u32(0);

        size_t num_iter = (n >> 4) >> 2;   /* full 64-byte blocks */
        int rem = (n >> 4) & 3;            /* leftover 16-byte blocks */

        for (size_t i = 0; i < num_iter; ++i) {
            svuint8_t d0, d1, d2, d3;

            /* Load all four chunks before storing so the loads and stores
             * do not block each other (copying variant only). */
            if (COPY) {
                d0 = svld1_u8(b8, src);
                d1 = svld1_u8(b8, src + 16);
                d2 = svld1_u8(b8, src + 32);
                d3 = svld1_u8(b8, src + 48);

                svst1_u8(b8, dst, d0);
                svst1_u8(b8, dst + 16, d1);
                svst1_u8(b8, dst + 32, d2);
                svst1_u8(b8, dst + 48, d3);
                dst += 64;
            } else {
                d0 = svld1_u8(b8, src);
                d1 = svld1_u8(b8, src + 16);
                d2 = svld1_u8(b8, src + 32);
                d3 = svld1_u8(b8, src + 48);
            }

            s1sums_a = svadd_u32_z(b32, s1sums_a, adacc_a);
            adacc_a = svdot_u32(adacc_a, d0, ones);
            s2acc_a = svdot_u32(s2acc_a, d0, t0);

            s1sums_b = svadd_u32_z(b32, s1sums_b, adacc_b);
            adacc_b = svdot_u32(adacc_b, d1, ones);
            s2acc_b = svdot_u32(s2acc_b, d1, t1);

            s1sums_c = svadd_u32_z(b32, s1sums_c, adacc_c);
            adacc_c = svdot_u32(adacc_c, d2, ones);
            s2acc_c = svdot_u32(s2acc_c, d2, t2);

            s1sums_d = svadd_u32_z(b32, s1sums_d, adacc_d);
            adacc_d = svdot_u32(adacc_d, d3, ones);
            s2acc_d = svdot_u32(s2acc_d, d3, t3);

            src += 64;
        }

        /* Fold the four sets into single vectors. */
        svuint32_t adacc = svadd_u32_z(b32, svadd_u32_z(b32, adacc_a, adacc_b), svadd_u32_z(b32, adacc_c, adacc_d));
        svuint32_t s2acc = svadd_u32_z(b32, svadd_u32_z(b32, s2acc_a, s2acc_b), svadd_u32_z(b32, s2acc_c, s2acc_d));
        svuint32_t s1sums = svadd_u32_z(b32, svadd_u32_z(b32, s1sums_a, s1sums_b), svadd_u32_z(b32, s1sums_c, s1sums_d));
        svuint32_t adacc_prev = adacc;

        /* Process any leftover 16-byte blocks. */
        if (rem) {
            do {
                svuint8_t d0 = svld1_u8(b8, src);
                if (COPY) {
                    svst1_u8(b8, dst, d0);
                    dst += 16;
                }

                s3acc_0 = svadd_u32_z(b32, s3acc_0, adacc_prev);
                adacc = svdot_u32(adacc, d0, ones);
                s2acc = svdot_u32(s2acc, d0, t3);

                adacc_prev = adacc;
                src += 16;
            } while (--rem);
        }

        /* Add the position weighting: s1sums * 64 for the full blocks plus s3acc_0 * 16 for the remainder. */
        svuint32_t s3acc = svmul_n_u32_z(b32, s1sums, 64);
        s3acc = svadd_u32_z(b32, s3acc, svmul_n_u32_z(b32, s3acc_0, 16));
        s2acc = svadd_u32_z(b32, s2acc, s3acc);

        /* Reduce through uint32_t temporaries (this avoids a slow udiv)
         * and fold in the carried sums: s1' = s1 + sum(bytes),
         * s2' = s2 + n_proc*s1 + weighted(bytes). */
        uint32_t n_proc = (uint32_t)((n >> 4) << 4);
        uint32_t s1vec = svaddv_u32(b32, adacc);
        uint32_t s2vec = svaddv_u32(b32, s2acc);
        uint32_t s1total = s1vec + seed1;
        uint32_t s2total = s2vec + seed1 * n_proc + seed2;
        pair[0] = s1total % BASE;
        pair[1] = s2total % BASE;

        len -= (n >> 4) << 4;
        n = NMAX_ALIGNED32;
    }

    /* Process the remaining tail (len < 16). */
    return adler32_copy_tail(pair[0], dst, src, len, pair[1], len != 0 || align_diff, 15, COPY);
}

/* The kernels are written for a 16-byte SVE vector length. This reports whether the
 * running length matches, so the functable can fall back to NEON otherwise.
 * Returns 1 if svcntb() == 16. SVE must already be enabled by the caller. */
Z_INTERNAL int adler32_sve_vl_supported(void) {
    return svcntb() == 16;
}

Z_INTERNAL uint32_t adler32_sve(uint32_t adler, const uint8_t *src, size_t len) {
    return adler32_sve_copy_impl(adler, NULL, src, len, 0);
}

Z_INTERNAL uint32_t adler32_copy_sve(uint32_t adler, uint8_t *dst, const uint8_t *src, size_t len) {
#if OPTIMAL_CMP >= 32
    return adler32_sve_copy_impl(adler, dst, src, len, 1);
#else
    /* Without unaligned access the stores would be split into byte ops, so hash first and copy separately. */
    adler = adler32_sve(adler, src, len);
    memcpy(dst, src, len);
    return adler;
#endif
}

#endif /* ARM_SVE2 */
