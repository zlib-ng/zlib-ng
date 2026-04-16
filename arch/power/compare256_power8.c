/* compare256_power8.c - Power8 VSX version of compare256
 * Copyright (C) 2026 Contributors to the zlib-ng project
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#ifdef POWER8_VSX

#include "zbuild.h"
#include "zendian.h"
#include "fallback_builtins.h"
#include "deflate.h"

#include <altivec.h>

/* Load the bytes directly into a VSX register.  The comparison below only
 * tests equality, so it does not need the C vector element ordering that
 * vec_xl_be/vec_xl impose (and GCC may implement with a vperm on LE).
 */
static inline vector unsigned char load_vsx_bytes(const uint8_t *src) {
#if defined(__GNUC__) || defined(__clang__)
    vector unsigned char value;
    __asm__("lxvw4x %x0, 0, %1"
            : "=wa"(value)
            : "b"(src), "m"(*(const uint8_t (*)[16])src));
    return value;
#else
    return vec_xl_be(0, src);
#endif
}

/* IN: src1 and src2 each point to at least 256 readable bytes.
 * OUT: Return the index of the first differing byte, or 256 if all bytes match.
 */
static inline uint32_t compare256_power8_static(const uint8_t *src1, const uint8_t *src2) {
    uint32_t len = 0;
    const vector unsigned char zero = {0};

    /* Short and medium matches often end here; 64-bit compares avoid VSX setup. */
    for (; len < 32; len += 8) {
        uint64_t diff = zng_memread_8(src1 + len) ^ zng_memread_8(src2 + len);
        if (diff)
            return len + zng_first_diff_byte64(diff);
    }

    while (len < 256) {
        vector unsigned char diff0 = vec_xor(load_vsx_bytes(src1 + len),
                                              load_vsx_bytes(src2 + len));
        vector unsigned char diff1 = vec_xor(load_vsx_bytes(src1 + len + 16),
                                              load_vsx_bytes(src2 + len + 16));
        vector unsigned char diff = vec_or(diff0, diff1);

        if (!vec_all_eq(diff, zero)) {
            /* Use word compares to locate the first difference in this block. */
            for (uint32_t idx = 0; idx < 32; idx += 8) {
                uint64_t word_diff = zng_memread_8(src1 + len + idx) ^
                                     zng_memread_8(src2 + len + idx);
                if (word_diff)
                    return len + idx + zng_first_diff_byte64(word_diff);
            }
        }

        len += 32;
    }

    return 256;
}


Z_INTERNAL uint32_t compare256_power8(const uint8_t *src0, const uint8_t *src1) {
    return compare256_power8_static(src0, src1);
}

#define LONGEST_MATCH       longest_match_power8
#define COMPARE256          compare256_power8_static

#include "match_tpl.h"

#define LONGEST_MATCH_SLOW
#define LONGEST_MATCH       longest_match_slow_knuth_power8
#define COMPARE256          compare256_power8_static

#include "match_tpl.h"

#define LONGEST_MATCH_SLOW
#define LONGEST_MATCH_SLOW_ROLL
#define LONGEST_MATCH       longest_match_slow_roll_power8
#define COMPARE256          compare256_power8_static

#include "match_tpl.h"

#endif
