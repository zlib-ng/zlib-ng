/* test_deflate_fill_window.cc - Test that fill_window() does not link a position to itself */

#include "zbuild.h"
#ifdef ZLIB_COMPAT
#  include "zlib.h"
#else
#  include "zlib-ng.h"
#endif

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "deflate.h"
#include "insert_string_p.h"

#include <gtest/gtest.h>

#include "test_shared.h"

/* Issue: https://github.com/zlib-ng/zlib-ng/issues/2665 */

static uint64_t state = 0x9e3779b97f4a7c15ULL;
static uint64_t next_random(void) {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

TEST(deflate, fill_window_no_forward_prev_link) {
    const size_t input_len = 200000;
    const size_t input_chunk = 5000;
    uint8_t *input = (uint8_t *)malloc(input_len);
    uint8_t *output = (uint8_t *)malloc(1 << 20);
    ASSERT_TRUE(input != NULL);
    ASSERT_TRUE(output != NULL);

    for (size_t i = 0; i < 2 * input_len; i++)
        next_random();
    for (size_t i = 0; i < input_len; i++)
        input[i] = (uint8_t)"ab"[next_random() % 2];

    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    ASSERT_EQ(PREFIX(deflateInit)(&strm, 6), Z_OK);
    ASSERT_EQ(PREFIX(deflateTune)(&strm, 258, 258, 258, 16777216), Z_OK);

    deflate_state *s = (deflate_state *)strm.state;
    size_t in_pos = 0;
    size_t out_pos = 0;
    uint32_t forward_links = 0;

    for (;;) {
        size_t take = input_len - in_pos < input_chunk ? input_len - in_pos : input_chunk;
        uint32_t strstart = s->strstart;
        strm.next_in = input + in_pos;
        strm.avail_in = (uint32_t)take;
        strm.next_out = output + out_pos;
        strm.avail_out = 333;
        uLong total_in = strm.total_in;
        uLong total_out = strm.total_out;
        int err = PREFIX(deflate)(&strm, in_pos + take == input_len ? Z_FINISH : Z_NO_FLUSH);
        in_pos += (size_t)(strm.total_in - total_in);
        out_pos += (size_t)(strm.total_out - total_out);

        /* A position must never be its own predecessor in the hash chain. */
        if (strstart >= 1) {
            Pos link = s->prev[(strstart - 1) & W_MASK(s)];
            if ((uint32_t)link == strstart)
                forward_links++;
        }

        if (err == Z_STREAM_END)
            break;
        EXPECT_TRUE(err == Z_OK || err == Z_BUF_ERROR);
    }

    EXPECT_EQ(forward_links, 0u);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
    free(input);
    free(output);
}

/* A position hashed by a refill must be findable under the hash of its four
 * bytes, even when the refill that inserted it had no fourth byte yet. */
TEST(deflate, fill_window_knuth_position_waits_for_fourth_byte) {
    PREFIX3(stream) strm;
    unsigned char out[1 << 16];

    memset(&strm, 0, sizeof(strm));
    ASSERT_EQ(PREFIX(deflateInit)(&strm, 6), Z_OK);
    deflate_state *s = (deflate_state *)strm.state;

#ifdef S390_DFLTCC_DEFLATE
    /* With DFLTCC_LEVEL_MASK overridden to include level 6, the hardware
     * compresses it and fill_window() never runs. */
    if (PREFIX(dfltcc_can_deflate)(&strm)) {
        PREFIX(deflateEnd)(&strm);
        GTEST_SKIP() << "level 6 is compressed by DFLTCC";
    }
#endif

    strm.next_in = (z_const unsigned char *)"Xabc";
    strm.avail_in = 4;
    strm.next_out = out;
    strm.avail_out = sizeof(out);
    ASSERT_EQ(PREFIX(deflate)(&strm, Z_SYNC_FLUSH), Z_OK);
    EXPECT_EQ(s->insert, 2u);

    strm.next_in = (z_const unsigned char *)"de";
    strm.avail_in = 2;
    ASSERT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_OK);
    EXPECT_EQ(s->insert, 1u);

    strm.next_in = (z_const unsigned char *)"f";
    strm.avail_in = 1;
    ASSERT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_OK);

    /* Position 3 now holds the four bytes "cdef". */
    uint32_t val = Z_U32_FROM_LE(zng_memread_4(s->window + 3));
    uint32_t h;
    UPDATE_HASH_KNUTH(h, val);
    EXPECT_EQ((uint32_t)s->head[h], 3u);

    strm.next_in = Z_NULL;
    strm.avail_in = 0;
    strm.next_out = out;
    strm.avail_out = sizeof(out);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}
