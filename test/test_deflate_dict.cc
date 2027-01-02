/* test_deflate_dict.cc - Test deflateGetDictionary() with small buffers */

#include "zbuild.h"
#ifdef ZLIB_COMPAT
#  include "zlib.h"
#else
#  include "zlib-ng.h"
#endif

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <gtest/gtest.h>

#include "test_shared.h"

TEST(deflate, dictionary) {
    PREFIX3(stream) c_stream;
    uint8_t compr[128];
    uint32_t compr_len = sizeof(compr);
    uint8_t *dict_new = NULL;
    uint32_t *dict_len;
    int err;

    memset(&c_stream, 0, sizeof(c_stream));

    err = PREFIX(deflateInit)(&c_stream, Z_BEST_COMPRESSION);
    EXPECT_EQ(err, Z_OK);

    c_stream.next_out = compr;
    c_stream.avail_out = compr_len;

    c_stream.next_in = (z_const unsigned char *)hello;
    c_stream.avail_in = (uint32_t)hello_len;

    err = PREFIX(deflate)(&c_stream, Z_FINISH);
    EXPECT_EQ(err, Z_STREAM_END);

    dict_new = (uint8_t *)calloc(256, 1);
    ASSERT_TRUE(dict_new != NULL);
    dict_len = (uint32_t *)calloc(4, 1);
    ASSERT_TRUE(dict_len != NULL);

    err = PREFIX(deflateGetDictionary)(&c_stream, dict_new, dict_len);
    EXPECT_EQ(err, Z_OK);

    err = PREFIX(deflateEnd)(&c_stream);
    EXPECT_EQ(err, Z_OK);

    free(dict_new);
    free(dict_len);
}

/* A raw stream accepts a dictionary only on a block boundary. */
TEST(deflate, set_dictionary_raw_mid_block) {
    static const uint8_t dict[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    uint8_t plain[200], compr[512];
    int level, err;
    size_t i;

    for (i = 0; i < sizeof(plain); i++)
        plain[i] = (uint8_t)('a' + (i * 7) % 11);

    for (level = 0; level <= 9; level++) {
        PREFIX3(stream) strm;

        memset(&strm, 0, sizeof(strm));
        err = PREFIX(deflateInit2)(&strm, level, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
        ASSERT_EQ(err, Z_OK);

        err = PREFIX(deflateSetDictionary)(&strm, dict, (uint32_t)sizeof(dict));
        EXPECT_EQ(err, Z_OK) << "level " << level << " before any input";

        strm.next_in = plain;
        strm.avail_in = (uint32_t)sizeof(plain);
        strm.next_out = compr;
        strm.avail_out = (uint32_t)sizeof(compr);
        err = PREFIX(deflate)(&strm, Z_NO_FLUSH);
        EXPECT_EQ(err, Z_OK);

#ifdef S390_DFLTCC_DEFLATE
        /* DFLTCC compresses level 1 in hardware and leaves the block state untouched. */
        if (level == 1) {
            PREFIX(deflateEnd)(&strm);
            continue;
        }
#endif
        err = PREFIX(deflateSetDictionary)(&strm, dict, (uint32_t)sizeof(dict));
        EXPECT_EQ(err, Z_STREAM_ERROR) << "level " << level << " in the middle of a block";

        /* The stream is abandoned unfinished, so deflateEnd() reports Z_DATA_ERROR. */
        PREFIX(deflateEnd)(&strm);
    }
}

/* Resetting after a dictionary must produce the same output as a fresh
 * stream. Dictionary tail hashes can be computed with padding bytes that
 * later input replaces; those buckets must not survive the reset. */
TEST(deflate, set_dictionary_reset_matches_fresh_stream) {
    static const uint8_t dictionary[] = "ABCD";
    static const uint8_t input[] = "E";
    static const uint8_t payload[] = {
        'x', 'B', 'C', 'D', 'D', 'y', 'D', 'B', 'C', 'A', 'B', 'A', 0, 'C', 'D', 'y',
        'E', 'x', 'x', 'B', 'A', 'C', 'B', 'C', 'D', 0, 'C', 'x', 'C', 'E', 'y', 'D'
    };
    uint8_t reset_out[128], fresh_out[128], tmp[128];
    int level, err;

    for (level = 6; level <= 7; level++) {
        PREFIX3(stream) reset_stream, fresh_stream;

        memset(&reset_stream, 0, sizeof(reset_stream));
        err = PREFIX(deflateInit)(&reset_stream, level);
        ASSERT_EQ(err, Z_OK);
        err = PREFIX(deflateSetDictionary)(&reset_stream, dictionary, sizeof(dictionary) - 1);
        EXPECT_EQ(err, Z_OK);

        reset_stream.next_in = (z_const uint8_t *)input;
        reset_stream.avail_in = sizeof(input) - 1;
        reset_stream.next_out = tmp;
        reset_stream.avail_out = sizeof(tmp);
        err = PREFIX(deflate)(&reset_stream, Z_NO_FLUSH);
        EXPECT_EQ(err, Z_OK);
        err = PREFIX(deflateReset)(&reset_stream);
        EXPECT_EQ(err, Z_OK);

        reset_stream.next_in = (z_const uint8_t *)payload;
        reset_stream.avail_in = sizeof(payload);
        reset_stream.next_out = reset_out;
        reset_stream.avail_out = sizeof(reset_out);
        err = PREFIX(deflate)(&reset_stream, Z_FINISH);
        EXPECT_EQ(err, Z_STREAM_END);
        err = PREFIX(deflateEnd)(&reset_stream);
        EXPECT_EQ(err, Z_OK);

        memset(&fresh_stream, 0, sizeof(fresh_stream));
        err = PREFIX(deflateInit)(&fresh_stream, level);
        ASSERT_EQ(err, Z_OK);
        fresh_stream.next_in = (z_const uint8_t *)payload;
        fresh_stream.avail_in = sizeof(payload);
        fresh_stream.next_out = fresh_out;
        fresh_stream.avail_out = sizeof(fresh_out);
        err = PREFIX(deflate)(&fresh_stream, Z_FINISH);
        EXPECT_EQ(err, Z_STREAM_END);
        err = PREFIX(deflateEnd)(&fresh_stream);
        EXPECT_EQ(err, Z_OK);

        EXPECT_EQ(reset_stream.total_out, fresh_stream.total_out) << "level " << level;
        EXPECT_EQ(memcmp(reset_out, fresh_out, (size_t)fresh_stream.total_out), 0) << "level " << level;
    }
}
