/* chunkset_ssse3.c -- SSSE3 inline functions to copy small data chunks.
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#ifdef X86_SSSE3

#include "zbuild.h"
#include "zsanitizer.h"
#include "zmemory.h"

#include <immintrin.h>
#include "arch/shared/chunk_128bit_perm_idx_lut.h"

typedef __m128i chunk_t;

#define HAVE_CHUNKMEMSET_2
#define HAVE_CHUNKMEMSET_4
#define HAVE_CHUNKMEMSET_8
#define HAVE_CHUNK_MAG


static inline void chunkmemset_2(uint8_t *from, chunk_t *chunk) {
    *chunk = _mm_set1_epi16((int16_t)zng_memread_2(from));
}

static inline void chunkmemset_4(uint8_t *from, chunk_t *chunk) {
    *chunk = _mm_set1_epi32((int32_t)zng_memread_4(from));
}

static inline void chunkmemset_8(uint8_t *from, chunk_t *chunk) {
    *chunk = _mm_set1_epi64x((int64_t)zng_memread_8(from));
}

static inline void loadchunk(uint8_t const *s, chunk_t *chunk) {
    *chunk = _mm_loadu_si128((__m128i *)s);
}

static inline void storechunk(uint8_t *out, chunk_t *chunk) {
    _mm_storeu_si128((__m128i *)out, *chunk);
}

static inline chunk_t GET_CHUNK_MAG(uint8_t *buf, size_t *chunk_rem, size_t dist) {
    lut_rem_pair lut_rem = perm_idx_lut[dist - 3];
    __m128i perm_vec, ret_vec;
    /* Important to note:
     * This is _not_ to subvert the memory sanitizer but to instead unpoison some
     * bytes we willingly and purposefully load uninitialized that we swizzle over
     * in a vector register, anyway.  If what we assume is wrong about what is used,
     * the memory sanitizer will still usefully flag it */
    __msan_unpoison(buf + dist, 16 - dist);
    ret_vec = _mm_loadu_si128((__m128i*)buf);
    *chunk_rem = lut_rem.remval;

    perm_vec = _mm_load_si128((__m128i*)(permute_table + lut_rem.idx));
    ret_vec = _mm_shuffle_epi8(ret_vec, perm_vec);

    return ret_vec;
}

#define CHUNKSIZE        chunksize_ssse3
#define CHUNKMEMSET      chunkmemset_ssse3
#define CHUNKMEMSET_SAFE chunkmemset_safe_ssse3
#define CHUNKCOPY        chunkcopy_ssse3
#define CHUNKUNROLL      chunkunroll_ssse3

#include "chunkset_tpl.h"

/* Copy more than two chunks with aligned stores between the first and the last */
static Z_NOINLINE uint8_t* chunkcopy_aligned(uint8_t *out, uint8_t const *from, size_t len) {
    uint8_t *last = out + len - sizeof(chunk_t);
    uint8_t const *from_last = from + len - sizeof(chunk_t);
    size_t align = sizeof(chunk_t) - ((uintptr_t)out % sizeof(chunk_t));
    chunk_t chunk;
    loadchunk(from, &chunk);
    storechunk(out, &chunk);
    out += align;
    from += align;
    do {
        loadchunk(from, &chunk);
        _mm_store_si128((__m128i *)out, chunk);
        out += sizeof(chunk_t);
        from += sizeof(chunk_t);
    } while (out < last);
    loadchunk(from_last, &chunk);
    storechunk(last, &chunk);
    return last + sizeof(chunk_t);
}

/* For CPUs without SSE4.2, which are slow at unaligned stores */
#define INFLATE_FAST     inflate_fast_aligned_ssse3
#define COPY_LONG        chunkcopy_aligned

#include "inffast_tpl.h"

#define INFLATE_FAST     inflate_fast_wide_ssse3
#define USE_WIDE_COPY

#include "inffast_tpl.h"

#define INFLATE_FAST     inflate_fast_ssse3
#define DISPATCH_WIDE    inflate_fast_wide_ssse3

#include "inffast_tpl.h"

#define INFLATE_FAST     inflate_fast_safe_ssse3
#define USE_SAFE_MODE

#include "inffast_tpl.h"

#endif
