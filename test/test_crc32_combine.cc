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

/* crc32_combine() and crc32_combine_gen() with the widest offset type of this build. */
#if !defined(ZLIB_COMPAT)
typedef z_off64_t combine_off_t;
#  define COMBINE_CRC32 PREFIX(crc32_combine)
#  define COMBINE_GEN   PREFIX(crc32_combine_gen)
#elif defined(Z_LARGE64)
typedef z_off64_t combine_off_t;
#  define COMBINE_CRC32 PREFIX4(crc32_combine)
#  define COMBINE_GEN   PREFIX4(crc32_combine_gen)
#elif defined(Z_WANT64)
typedef z_off_t combine_off_t;
#  define COMBINE_CRC32 PREFIX4(crc32_combine)
#  define COMBINE_GEN   PREFIX4(crc32_combine_gen)
#else
typedef z_off_t combine_off_t;
#  define COMBINE_CRC32 PREFIX(crc32_combine)
#  define COMBINE_GEN   PREFIX(crc32_combine_gen)
#endif

/* True when combine_off_t is narrower than the 64-bit offsets this test probes. */
static bool combine_off_is_narrow() {
    return sizeof(combine_off_t) < sizeof(int64_t);
}

/* Check combine against an independent CRC of the concatenated data, with second-part
 * lengths chosen to exercise different trailing-zero counts. */
TEST(crc32, combine_known_answer) {
    const size_t second_lengths[] = {1, 2, 12, 4096};
    uint8_t data[4096 + 64];
    for (size_t i = 0; i < sizeof(data); i++) {
        data[i] = (uint8_t)((i * 37u + 11u) & 0xffu);
    }
    const uint32_t expected = (uint32_t)PREFIX(crc32_z)(0, data, sizeof(data));
    for (size_t i = 0; i < sizeof(second_lengths) / sizeof(second_lengths[0]); i++) {
        const size_t second_len = second_lengths[i];
        const size_t first_len = sizeof(data) - second_len;
        const uint32_t first = (uint32_t)PREFIX(crc32_z)(0, data, first_len);
        const uint32_t second = (uint32_t)PREFIX(crc32_z)(0, data + first_len, second_len);
        const combine_off_t len = (combine_off_t)second_len;
        EXPECT_EQ(COMBINE_CRC32(first, second, len), expected);
        EXPECT_EQ(PREFIX(crc32_combine_op)(first, second, COMBINE_GEN(len)), expected);
    }
}

/* x2nmodp() skips trailing zero bits and seeds from the first set bit: verify powers of 2
 * across the offset type's range, INT64_MAX, and associativity across multi-bit lengths. */
TEST(crc32, combine_pow2_and_large_len) {
    const uint32_t c1 = 0x12345678u;
    const uint32_t c2 = 0x9abcdef0u;
    const uint32_t c3 = 0x0fedcba9u;

    EXPECT_EQ(COMBINE_CRC32(c1, c2, 0), c1 ^ c2);
    EXPECT_EQ(COMBINE_GEN(0), 0x80000000u);

    // half + half must fit in combine_off_t (signed 32-bit allows shifts 0..29).
    const int max_shift = combine_off_is_narrow() ? 30 : 62;
    for (int shift = 0; shift < max_shift; shift++) {
        combine_off_t half = (combine_off_t)1 << shift;
        combine_off_t full = half + half;
        uint32_t step = COMBINE_CRC32(COMBINE_CRC32(c1, 0u, half), 0u, half);
        EXPECT_EQ(step, COMBINE_CRC32(c1, 0u, full));
        EXPECT_EQ(PREFIX(crc32_combine_op)(c1, c2, COMBINE_GEN(full)),
                  COMBINE_CRC32(c1, c2, full));
    }

    if (combine_off_is_narrow()) {
        GTEST_SKIP() << "combine_off_t is narrower than 64 bits";
    }

    auto to_off = [](int64_t v) { return static_cast<combine_off_t>(v); };
    const combine_off_t big = to_off(INT64_MAX);
    EXPECT_EQ(PREFIX(crc32_combine_op)(c1, c2, COMBINE_GEN(big)),
              COMBINE_CRC32(c1, c2, big));
    const combine_off_t l2 = to_off(((int64_t)1 << 40) + 12345);
    const combine_off_t l3 = to_off(((int64_t)1 << 33) + 67890);
    EXPECT_EQ(COMBINE_CRC32(COMBINE_CRC32(c1, c2, l2), c3, l3),
              COMBINE_CRC32(c1, COMBINE_CRC32(c2, c3, l3), l2 + l3));
}
