/* test_raw.cc - Test raw streams. */

#include "zbuild.h"
#ifdef ZLIB_COMPAT
#  include "zlib.h"
#else
#  include "zlib-ng.h"
#endif

#include <gtest/gtest.h>

TEST(raw, basic) {
    PREFIX3(stream) stream;
    int err;
    unsigned char plain[512];
    size_t i;
    unsigned char compr[sizeof(plain)];
    unsigned int compr_len;
    unsigned char plain_again[sizeof(plain)];

    memset(&stream, 0, sizeof(stream));
    err = PREFIX(deflateInit2)(&stream, Z_BEST_SPEED, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
    EXPECT_EQ(err, Z_OK);

    for (i = 0; i < sizeof(plain); i++)
        plain[i] = (unsigned char)i;
    stream.adler = 0x12345678;
    stream.next_in = plain;
    stream.avail_in = (uint32_t)sizeof(plain);
    stream.next_out = compr;
    stream.avail_out = (uint32_t)sizeof(compr);
    err = PREFIX(deflate)(&stream, Z_FINISH);
    EXPECT_EQ(err, Z_STREAM_END);
    EXPECT_EQ(stream.adler, 0x12345678);
    compr_len = sizeof(compr) - stream.avail_out;

    err = PREFIX(deflateEnd)(&stream);
    EXPECT_EQ(err, Z_OK);

    memset(&stream, 0, sizeof(stream));
    err = PREFIX(inflateInit2)(&stream, -MAX_WBITS);
    EXPECT_EQ(err, Z_OK);

    stream.adler = 0x87654321;
    stream.next_in = compr;
    stream.avail_in = compr_len;
    stream.next_out = plain_again;
    stream.avail_out = (unsigned int)sizeof(plain_again);

    err = PREFIX(inflate)(&stream, Z_NO_FLUSH);
    EXPECT_EQ(err, Z_STREAM_END);
    EXPECT_EQ(stream.adler, 0x87654321);

    err = PREFIX(inflateEnd)(&stream);
    EXPECT_EQ(err, Z_OK);

    EXPECT_TRUE(memcmp(plain_again, plain, sizeof(plain)) == 0);
}

/* A raw stream that exactly fills the output buffer finishes in that call. */
TEST(raw, finish_exact_capacity) {
    static const int strategies[] = {Z_DEFAULT_STRATEGY, Z_FILTERED, Z_HUFFMAN_ONLY, Z_RLE, Z_FIXED};
    uint8_t plain[5000], expected[6000], compr[6000];
    uint32_t seed = 11;
    size_t i;
    int level, err;

    for (i = 0; i < sizeof(plain); i++) {
        seed = seed * 1103515245U + 12345U;
        plain[i] = (i % 7 < 4 && i >= 16) ? plain[i - 1 - (seed >> 28)] : (uint8_t)('a' + (seed >> 16) % 6);
    }

    for (size_t s = 0; s < sizeof(strategies) / sizeof(strategies[0]); s++) {
        for (level = 0; level <= 9; level++) {
            PREFIX3(stream) strm;
            uint32_t expected_len;

            memset(&strm, 0, sizeof(strm));
            err = PREFIX(deflateInit2)(&strm, level, Z_DEFLATED, -MAX_WBITS, 8, strategies[s]);
            ASSERT_EQ(err, Z_OK);
            strm.next_in = plain;
            strm.avail_in = (uint32_t)sizeof(plain);
            strm.next_out = expected;
            strm.avail_out = (uint32_t)sizeof(expected);
            err = PREFIX(deflate)(&strm, Z_FINISH);
            ASSERT_EQ(err, Z_STREAM_END);
            expected_len = (uint32_t)sizeof(expected) - strm.avail_out;
            err = PREFIX(deflateEnd)(&strm);
            EXPECT_EQ(err, Z_OK);

            memset(&strm, 0, sizeof(strm));
            err = PREFIX(deflateInit2)(&strm, level, Z_DEFLATED, -MAX_WBITS, 8, strategies[s]);
            ASSERT_EQ(err, Z_OK);
            strm.next_in = plain;
            strm.avail_in = (uint32_t)sizeof(plain);
            strm.next_out = compr;
            strm.avail_out = expected_len;
            err = PREFIX(deflate)(&strm, Z_FINISH);
            EXPECT_EQ(err, Z_STREAM_END) << "strategy " << strategies[s] << " level " << level;
            EXPECT_EQ(strm.avail_in, 0U);
            EXPECT_EQ(strm.avail_out, 0U);
            EXPECT_TRUE(memcmp(compr, expected, expected_len) == 0);
            err = PREFIX(deflateEnd)(&strm);
            EXPECT_EQ(err, Z_OK);
        }
    }
}
