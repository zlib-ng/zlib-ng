/* test_crc32_combine.cc - Verify crc32_combine() / crc32_combine_gen() / crc32_combine_op() */

#include "zbuild.h"
#ifdef ZLIB_COMPAT
#  include "zlib.h"
#else
#  include "zlib-ng.h"
#endif

#include <stddef.h>
#include <stdint.h>

#include <gtest/gtest.h>

/* crc32_combine_gen() returns a zero operator for a negative length. crc32_combine_op() must return
 * for it instead of looping in multmodp(). */
TEST(crc32, combine_op_zero) {
    uint32_t op = (uint32_t)PREFIX(crc32_combine_gen)(-1);
    EXPECT_EQ(op, 0u);
    EXPECT_EQ(PREFIX(crc32_combine_op)(0x12345678u, 0x9abcdef0u, op), 0u);
}

/* crc32_combine() equals crc32_combine_op() with the operator from crc32_combine_gen(). */
TEST(crc32, combine_gen_op) {
    const z_off_t lens[] = {0, 1, 2, 7, 128, 4096, 65536, 0x7fffffff};
    for (size_t i = 0; i < sizeof(lens) / sizeof(lens[0]); i++) {
        uint32_t combined = PREFIX(crc32_combine)(0x12345678u, 0x9abcdef0u, lens[i]);
        uint32_t op = PREFIX(crc32_combine_gen)(lens[i]);
        EXPECT_EQ(PREFIX(crc32_combine_op)(0x12345678u, 0x9abcdef0u, op), combined);
    }
}

/* x2nmodp() skips trailing zero bits and seeds from the first set bit: verify powers of 2
 * across the 64-bit range, INT64_MAX, and associativity across multi-bit lengths. */
TEST(crc32, combine_pow2_and_large_len) {
    const uint32_t c1 = 0x12345678u;
    const uint32_t c2 = 0x9abcdef0u;
    const uint32_t c3 = 0x0fedcba9u;

    EXPECT_EQ(PREFIX4(crc32_combine)(c1, c2, 0), c1 ^ c2);
    EXPECT_EQ(PREFIX4(crc32_combine_gen)(0), 0x80000000u);

    for (int shift = 0; shift < 62; shift++) {
        z_off64_t half = (z_off64_t)1 << shift;
        z_off64_t full = half + half;
        uint32_t step = PREFIX4(crc32_combine)(PREFIX4(crc32_combine)(c1, 0u, half), 0u, half);
        EXPECT_EQ(step, PREFIX4(crc32_combine)(c1, 0u, full));
        EXPECT_EQ(PREFIX4(crc32_combine_op)(c1, c2, PREFIX4(crc32_combine_gen)(full)),
                  PREFIX4(crc32_combine)(c1, c2, full));
    }

    const z_off64_t big = (z_off64_t)0x7fffffffffffffffLL;
    EXPECT_EQ(PREFIX4(crc32_combine_op)(c1, c2, PREFIX4(crc32_combine_gen)(big)),
              PREFIX4(crc32_combine)(c1, c2, big));
    const z_off64_t l2 = ((z_off64_t)1 << 40) + 12345;
    const z_off64_t l3 = ((z_off64_t)1 << 33) + 67890;
    EXPECT_EQ(PREFIX4(crc32_combine)(PREFIX4(crc32_combine)(c1, c2, l2), c3, l3),
              PREFIX4(crc32_combine)(c1, PREFIX4(crc32_combine)(c2, c3, l3), l2 + l3));
}
