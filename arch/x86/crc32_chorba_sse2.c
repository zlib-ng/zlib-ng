#include "zbuild.h"
#include "arch_functions.h"

#if defined(X86_SSE2) && defined(CRC32_CHORBA_SSE_FALLBACK)

#include "crc32_chorba_p.h"
#include "crc32_p.h"
#include <emmintrin.h>
#include "arch/x86/x86_intrins.h"

#define LSHIFT_QWORD(x)     _mm_unpacklo_epi64(_mm_setzero_si128(), (x))
#define RSHIFT_QWORD(x)     _mm_unpackhi_epi64((x), _mm_setzero_si128())
#define ALIGNR_QWORD(a, b)  _mm_castpd_si128(_mm_shuffle_pd(_mm_castsi128_pd(a), _mm_castsi128_pd(b), 1))

#define READ_NEXT(in, off, a, b) \
    do { \
        a = _mm_load_si128((__m128i*)(in + off / sizeof(uint64_t))); \
        b = _mm_load_si128((__m128i*)(in + off / sizeof(uint64_t) + 2)); \
    } while (0)

#define NEXT_ROUND(invec, a, b, c, d) \
    do { \
        a = _mm_xor_si128(_mm_slli_epi64(invec, 17), _mm_slli_epi64(invec, 55)); \
        b = _mm_xor_si128(_mm_xor_si128(_mm_srli_epi64(invec, 47), _mm_srli_epi64(invec, 9)), _mm_slli_epi64(invec, 19)); \
        c = _mm_xor_si128(_mm_srli_epi64(invec, 45), _mm_slli_epi64(invec, 44)); \
        d = _mm_srli_epi64(invec, 20); \
    } while (0)

#define ACCUM_ROUND() \
    do { \
        __m128i a4_ = _mm_unpacklo_epi64(next56, ab4); \
        __m128i b2c2 = ALIGNR_QWORD(ab2, cd2); \
        __m128i b4c4 = ALIGNR_QWORD(ab4, cd4); \
        __m128i d2_ = RSHIFT_QWORD(cd2); \
        next12 = _mm_xor_si128(_mm_xor_si128(a4_, ab3), cd1); \
        next12 = _mm_xor_si128(next12, b2c2); \
        next34 = _mm_xor_si128(b4c4, cd3); \
        next34 = _mm_xor_si128(next34, d2_); \
        next56 = RSHIFT_QWORD(cd4); \
    } while (0)

#define STORE4(out0, out1, out2, out3, out) \
    do { \
        _mm_store_si128(out++, out0); \
        _mm_store_si128(out++, out1); \
        _mm_store_si128(out++, out2); \
        _mm_store_si128(out++, out3); \
    } while (0)

Z_INTERNAL uint32_t chorba_small_nondestructive_sse2(uint32_t crc, const uint8_t *buf, size_t len) {
    /* The calling function ensured that this is aligned correctly */
    const uint64_t* input = (const uint64_t*)buf;
    uint64_t next1 = ~crc;

    __m128i next12 = _mm_cvtsi64_si128(next1);
    __m128i next34 = _mm_setzero_si128();
    __m128i next56 = _mm_setzero_si128();
    __m128i ab1, ab2, ab3, ab4, cd1, cd2, cd3, cd4;

    size_t i = 0;

    /* This is weird, doing for vs while drops 10% off the exec time */
    for (; (i + 256 + 40 + 32 + 32) < len; i += 32) {
        __m128i in1in2, in3in4;

        const uint64_t *input_ptr = input + (i / sizeof(uint64_t));
        const __m128i *input_ptr_128 = (__m128i*)input_ptr;
        __m128i chorba12 = _mm_load_si128(input_ptr_128++);
        __m128i chorba34 = _mm_load_si128(input_ptr_128++);
        __m128i chorba56 = _mm_load_si128(input_ptr_128++);
        __m128i chorba78 = _mm_load_si128(input_ptr_128++);

        chorba12 = _mm_xor_si128(chorba12, next12);
        chorba34 = _mm_xor_si128(chorba34, next34);
        chorba56 = _mm_xor_si128(chorba56, next56);
        chorba78 = _mm_xor_si128(chorba78, chorba12);
        __m128i chorba45 = ALIGNR_QWORD(chorba34, chorba56);
        __m128i chorba23 = ALIGNR_QWORD(chorba12, chorba34);

        i += 8 * 8;

        /* 0-3 */
        READ_NEXT(input, i, in1in2, in3in4);

        __m128i chorba34xor = _mm_xor_si128(chorba34, LSHIFT_QWORD(chorba12));
        in1in2 = _mm_xor_si128(in1in2, chorba34xor);

        NEXT_ROUND(in1in2, ab1, ab2, ab3, ab4);

        in3in4 = _mm_xor_si128(in3in4, ab1);
        /* _hopefully_ we don't get a huge domain switching penalty for this. This seems to be the best sequence */
        __m128i chorba56xor = _mm_xor_si128(chorba56, LSHIFT_QWORD(ab2));

        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba56xor, chorba23));
        in3in4 = _mm_xor_si128(in3in4, chorba12);

        NEXT_ROUND(in3in4, cd1, cd2, cd3, cd4);

        /* chorba56 already consumed next56, clear it so ACCUM_ROUND
           does not xor the stale value into next12 */
        next56 = _mm_setzero_si128();
        ACCUM_ROUND();

        i += 32;

        /* 4-7 */
        READ_NEXT(input, i, in1in2, in3in4);

        in1in2 = _mm_xor_si128(in1in2, next12);
        in1in2 = _mm_xor_si128(in1in2, chorba78);
        in1in2 = _mm_xor_si128(in1in2, chorba45);
        in1in2 = _mm_xor_si128(in1in2, chorba34);

        NEXT_ROUND(in1in2, ab1, ab2, ab3, ab4);

        in3in4 = _mm_xor_si128(in3in4, next34);
        in3in4 = _mm_xor_si128(in3in4, ab1);
        in3in4 = _mm_xor_si128(in3in4, chorba56);
        __m128i chorba67 = ALIGNR_QWORD(chorba56, chorba78);
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba67, LSHIFT_QWORD(ab2)));

        NEXT_ROUND(in3in4, cd1, cd2, cd3, cd4);

        ACCUM_ROUND();

        i += 32;

        /* 8-11 */
        READ_NEXT(input, i, in1in2, in3in4);

        __m128i chorba80 = RSHIFT_QWORD(chorba78);
        __m128i next12_chorba12 = _mm_xor_si128(next12, chorba12);
        in1in2 = _mm_xor_si128(in1in2, chorba80);
        in1in2 = _mm_xor_si128(in1in2, chorba78);
        in1in2 = _mm_xor_si128(in1in2, next12_chorba12);

        NEXT_ROUND(in1in2, ab1, ab2, ab3, ab4);

        in3in4 = _mm_xor_si128(next34, in3in4);
        in3in4 = _mm_xor_si128(in3in4, ab1);
        __m128i a2_ = LSHIFT_QWORD(ab2);
        in3in4 = _mm_xor_si128(in3in4, chorba34);
        in3in4 = _mm_xor_si128(in3in4, a2_);

        NEXT_ROUND(in3in4, cd1, cd2, cd3, cd4);

        ACCUM_ROUND();

        i += 32;

        /* 12-15 */
        READ_NEXT(input, i, in1in2, in3in4);

        in1in2 = _mm_xor_si128(in1in2, next12);
        __m128i chorb56xorchorb12 = _mm_xor_si128(chorba56, chorba12);
        in1in2 = _mm_xor_si128(in1in2, chorb56xorchorb12);
        __m128i chorb1_ = LSHIFT_QWORD(chorba12);
        in1in2 = _mm_xor_si128(in1in2, chorb1_);

        NEXT_ROUND(in1in2, ab1, ab2, ab3, ab4);

        in3in4 = _mm_xor_si128(next34, in3in4);
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(ab1, chorba78));
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba34, chorba12));
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba23, LSHIFT_QWORD(ab2)));

        NEXT_ROUND(in3in4, cd1, cd2, cd3, cd4);

        ACCUM_ROUND();

        i += 32;

        /* 16-19 */
        READ_NEXT(input, i, in1in2, in3in4);

        __m128i chorba1_ = LSHIFT_QWORD(chorba12);
        in1in2 = _mm_xor_si128(_mm_xor_si128(next12, in1in2), _mm_xor_si128(chorba56, chorba45));
        in1in2 = _mm_xor_si128(in1in2, _mm_xor_si128(chorba12, chorba34));
        in1in2 = _mm_xor_si128(chorba1_, in1in2);

        NEXT_ROUND(in1in2, ab1, ab2, ab3, ab4);

        a2_ = LSHIFT_QWORD(ab2);
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(ab1, chorba78));
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba56, chorba34));
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba23, chorba67));
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba1_, a2_));
        in3in4 = _mm_xor_si128(in3in4, next34);

        NEXT_ROUND(in3in4, cd1, cd2, cd3, cd4);

        ACCUM_ROUND();

        i += 32;

        /* 20-23 */
        READ_NEXT(input, i, in1in2, in3in4);

        in1in2 = _mm_xor_si128(in1in2, _mm_xor_si128(next12, chorba78));
        in1in2 = _mm_xor_si128(in1in2, _mm_xor_si128(chorba45, chorba56));
        in1in2 = _mm_xor_si128(in1in2, _mm_xor_si128(chorba23, chorba12));
        in1in2 = _mm_xor_si128(in1in2, chorba80);

        NEXT_ROUND(in1in2, ab1, ab2, ab3, ab4);

        a2_ = LSHIFT_QWORD(ab2);
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(next34, ab1));
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba78, chorba67));
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba45, chorba34));
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba1_, a2_));
        in3in4 = _mm_xor_si128(in3in4, chorba12);

        NEXT_ROUND(in3in4, cd1, cd2, cd3, cd4);

        ACCUM_ROUND();

        i += 32;

        /* 24-27 */
        READ_NEXT(input, i, in1in2, in3in4);

        in1in2 = _mm_xor_si128(in1in2, _mm_xor_si128(next12, chorba67));
        in1in2 = _mm_xor_si128(in1in2, _mm_xor_si128(chorba56, chorba34));
        in1in2 = _mm_xor_si128(in1in2, _mm_xor_si128(chorba23, chorba12));
        in1in2 = _mm_xor_si128(in1in2, chorba80);

        NEXT_ROUND(in1in2, ab1, ab2, ab3, ab4);

        a2_ = LSHIFT_QWORD(ab2);
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(next34, ab1));
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba78, chorba56));
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba45, chorba34));
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba80, a2_));

        NEXT_ROUND(in3in4, cd1, cd2, cd3, cd4);

        ACCUM_ROUND();

        i += 32;

        /* 28-31 */
        READ_NEXT(input, i, in1in2, in3in4);

        in1in2 = _mm_xor_si128(in1in2, _mm_xor_si128(next12, chorba78));
        in1in2 = _mm_xor_si128(in1in2, _mm_xor_si128(chorba67, chorba56));

        NEXT_ROUND(in1in2, ab1, ab2, ab3, ab4);

        a2_ = LSHIFT_QWORD(ab2);
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(next34, ab1));
        in3in4 = _mm_xor_si128(in3in4, _mm_xor_si128(chorba78, chorba80));
        in3in4 = _mm_xor_si128(a2_, in3in4);

        NEXT_ROUND(in3in4, cd1, cd2, cd3, cd4);

        ACCUM_ROUND();
    }

    for (; (i + 40 + 32) < len; i += 32) {
        __m128i in1in2, in3in4;

        READ_NEXT(input, i, in1in2, in3in4);

        in1in2 = _mm_xor_si128(in1in2, next12);

        NEXT_ROUND(in1in2, ab1, ab2, ab3, ab4);

        __m128i a2_ = LSHIFT_QWORD(ab2);
        __m128i ab1_next34 = _mm_xor_si128(next34, ab1);
        in3in4 = _mm_xor_si128(in3in4, ab1_next34);
        in3in4 = _mm_xor_si128(a2_, in3in4);

        NEXT_ROUND(in3in4, cd1, cd2, cd3, cd4);

        ACCUM_ROUND();
    }

    /* The carry lanes in memory are the words the tail takes, on either word width */
    ALIGNED_(16) chorba_word_t carry[48 / sizeof(chorba_word_t)];
    _mm_store_si128((__m128i*)carry, next12);
    _mm_store_si128((__m128i*)carry + 1, next34);
    _mm_store_si128((__m128i*)carry + 2, next56);
    return chorba_small_tail(buf, i, len, NULL, 0, CHORBA_CARRY_FROM(carry));
}

/* The medium kernel's buffer in words. A block that would run past it first moves the 300 words still
 * owed to the front, so the buffer stays in the L1 cache at any input length. */
#define CHORBA_SLIDE_WORDS 2048

/* XORs the block, shifted one word up, into the buffer off words past w. The offsets the kernel folds
 * at are odd, so the shift keeps every access aligned. */
#define CHORBA_FOLD_AT(off) \
    do { \
        uint64_t *p_ = bitbuffer + w + (off) - 1; \
        _mm_store_si128((__m128i*)(p_ + 0), _mm_xor_si128(_mm_load_si128((__m128i*)(p_ + 0)), up0)); \
        _mm_store_si128((__m128i*)(p_ + 2), _mm_xor_si128(_mm_load_si128((__m128i*)(p_ + 2)), up1)); \
        _mm_store_si128((__m128i*)(p_ + 4), _mm_xor_si128(_mm_load_si128((__m128i*)(p_ + 4)), up2)); \
        _mm_store_si128((__m128i*)(p_ + 6), _mm_xor_si128(_mm_load_si128((__m128i*)(p_ + 6)), up3)); \
    } while (0)

/* The Chorba kernel with the zero polynomial [0, 145, 183, 211, 300], 8 words per round. Kept out of
 * the dispatcher, so shorter inputs do not pay for its 16 KB stack frame. */
static Z_NOINLINE uint32_t chorba_medium_nondestructive_sse2(uint32_t crc, const uint8_t *buf, size_t len) {
    /* The calling function ensured that this is aligned correctly */
    const uint64_t* input = (const uint64_t*)buf;
    ALIGNED_(16) uint64_t bitbuffer[CHORBA_SLIDE_WORDS + 8];
    ALIGNED_(16) uint64_t last[2];
    __m128i prev = _mm_setzero_si128();
    size_t w = 0;  /* buffer word of the current block */
    size_t i = 0;

    /* Words below 300 are folded into before any block stores them, words from 300 are stored first */
    memset(bitbuffer, 0, 300 * sizeof(uint64_t));
    bitbuffer[0] = (uint64_t)~crc;

    for (; i + 300*8+64 < len; i += 64, w += 8) {
        if (w + 300 + 8 > CHORBA_SLIDE_WORDS) {
            memcpy(bitbuffer, bitbuffer + w, 300 * sizeof(uint64_t));
            w = 0;
        }
        const uint64_t *in = input + i / sizeof(uint64_t);
        const uint64_t *owed = bitbuffer + w;
        uint64_t *ahead = bitbuffer + w + 300;

        __m128i in12 = _mm_load_si128((const __m128i*)(in + 0));
        __m128i in34 = _mm_load_si128((const __m128i*)(in + 2));
        __m128i in56 = _mm_load_si128((const __m128i*)(in + 4));
        __m128i in78 = _mm_load_si128((const __m128i*)(in + 6));
        in12 = _mm_xor_si128(in12, _mm_load_si128((const __m128i*)(owed + 0)));
        in34 = _mm_xor_si128(in34, _mm_load_si128((const __m128i*)(owed + 2)));
        in56 = _mm_xor_si128(in56, _mm_load_si128((const __m128i*)(owed + 4)));
        in78 = _mm_xor_si128(in78, _mm_load_si128((const __m128i*)(owed + 6)));

        /* The previous block's last word and this block's first seven */
        __m128i up0 = ALIGNR_QWORD(prev, in12);
        __m128i up1 = ALIGNR_QWORD(in12, in34);
        __m128i up2 = ALIGNR_QWORD(in34, in56);
        __m128i up3 = ALIGNR_QWORD(in56, in78);
        prev = in78;

        CHORBA_FOLD_AT(145);
        CHORBA_FOLD_AT(183);
        CHORBA_FOLD_AT(211);

        _mm_store_si128((__m128i*)(ahead + 0), in12);
        _mm_store_si128((__m128i*)(ahead + 2), in34);
        _mm_store_si128((__m128i*)(ahead + 4), in56);
        _mm_store_si128((__m128i*)(ahead + 6), in78);
    }

    /* The last block's last word is still owed at each offset */
    _mm_store_si128((__m128i*)last, prev);
    bitbuffer[w + 144] ^= last[1];
    bitbuffer[w + 182] ^= last[1];
    bitbuffer[w + 210] ^= last[1];

    __m128i zero = _mm_setzero_si128();
    __m128i *tail = (__m128i*)(bitbuffer + w + 300);
    STORE4(zero, zero, zero, zero, tail);

    __m128i *out = (__m128i*)(bitbuffer + w);
    const __m128i *in = (const __m128i*)(buf + i);
    size_t rem = len - i;
    size_t j = 0;

    for (; j + 16 <= rem; j += 16) {
        _mm_store_si128(out, _mm_xor_si128(
            _mm_load_si128(out), _mm_load_si128(in++)));
        ++out;
    }

    uint8_t *bytes = (uint8_t*)(bitbuffer + w);
    for (; j < rem; ++j)
        bytes[j] ^= buf[i + j];

    return chorba_small_nondestructive_sse2(
        UINT32_MAX, bytes, rem);
}

Z_INTERNAL uint32_t crc32_chorba_sse2(uint32_t crc, const uint8_t *buf, size_t len) {
    uintptr_t align_diff = ALIGN_DIFF(buf, 16);
    /* At most 62 bytes, the tail folds anything longer */
    if (len <= align_diff + CHORBA_SMALL_THRESHOLD_64BIT)
        return ~crc32_copy_small(~crc, NULL, buf, len, 15 + CHORBA_SMALL_THRESHOLD_64BIT, 0);

    if (align_diff) {
        /* At most 15 bytes */
        crc = ~crc32_copy_small(~crc, NULL, buf, align_diff, 15, 0);
        len -= align_diff;
        buf += align_diff;
    }
    if (len > CHORBA_MEDIUM_LOWER_THRESHOLD)
        return chorba_medium_nondestructive_sse2(crc, buf, len);
    return chorba_small_nondestructive_sse2(crc, buf, len);
}

Z_INTERNAL uint32_t crc32_copy_chorba_sse2(uint32_t crc, uint8_t *dst, const uint8_t *src, size_t len) {
    crc = crc32_chorba_sse2(crc, src, len);
    memcpy(dst, src, len);
    return crc;
}
#endif
