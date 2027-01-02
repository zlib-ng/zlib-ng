/* test_deflate.cc -- Test deflate/inflate round-trip with various levels, sizes, and strategies */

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

#include <algorithm>

#include <gtest/gtest.h>

#include "test_data_p.h"
#include "test_shared.h"

extern "C" {
#  include "deflate.h"
}

#define MAX_SIZE (1024 * 1024)

class deflate_variant : public testing::TestWithParam<std::tuple<size_t, int, int, int>> {
public:
    static void SetUpTestSuite() {
        inbuf = gen_test_data(TEST_DATA_TEXT, MAX_SIZE);
        ASSERT_TRUE(inbuf != NULL);
    }
    static void TearDownTestSuite() {
        free(inbuf);
        inbuf = NULL;
    }
    void SetUp() override {
        compbuf = NULL;
        decompbuf = NULL;
    }
    void TearDown() override {
        free(compbuf);
        free(decompbuf);
    }

    static uint8_t *inbuf;
    uint8_t *compbuf;
    uint8_t *decompbuf;
};

uint8_t *deflate_variant::inbuf = NULL;

TEST_P(deflate_variant, round_trip) {
    size_t size = std::get<0>(GetParam());
    int level = std::get<1>(GetParam());
    int window_bits = std::get<2>(GetParam());
    int strategy = std::get<3>(GetParam());
    PREFIX3(stream) c_stream, d_stream;
    int err;

    /* Allocate output buffer */
    unsigned long compbuf_size = PREFIX(deflateBound)(NULL, (unsigned long)size);
    compbuf = (uint8_t *)malloc((size_t)compbuf_size);
    ASSERT_TRUE(compbuf != NULL);

    /* Compress */
    memset(&c_stream, 0, sizeof(c_stream));
    err = PREFIX(deflateInit2)(&c_stream, level, Z_DEFLATED,
                               window_bits, MAX_MEM_LEVEL, strategy);
    ASSERT_EQ(err, Z_OK) << "deflateInit2 failed";

    c_stream.next_in = inbuf;
    c_stream.avail_in = (uint32_t)size;
    c_stream.next_out = compbuf;
    c_stream.avail_out = (uint32_t)compbuf_size;

    err = PREFIX(deflate)(&c_stream, Z_FINISH);
    ASSERT_EQ(err, Z_STREAM_END) <<
        "size: " << size << "\n" <<
        "level: " << level << "\n" <<
        "window_bits: " << window_bits << "\n" <<
        "strategy: " << strategy;

    size_t comp_size = (size_t)c_stream.total_out;

    err = PREFIX(deflateEnd)(&c_stream);
    EXPECT_EQ(err, Z_OK);

    /* Decompress and verify round-trip */
    decompbuf = (uint8_t *)malloc(size);
    ASSERT_TRUE(decompbuf != NULL);

    memset(&d_stream, 0, sizeof(d_stream));
    err = PREFIX(inflateInit2)(&d_stream, window_bits);
    ASSERT_EQ(err, Z_OK) << "inflateInit2 failed";

    d_stream.next_in = compbuf;
    d_stream.avail_in = (uint32_t)comp_size;
    d_stream.next_out = decompbuf;
    d_stream.avail_out = (uint32_t)size;

    err = PREFIX(inflate)(&d_stream, Z_FINISH);
    ASSERT_EQ(err, Z_STREAM_END) <<
        "size: " << size << "\n" <<
        "level: " << level << "\n" <<
        "window_bits: " << window_bits << "\n" <<
        "strategy: " << strategy;

    EXPECT_EQ(d_stream.total_in, comp_size);
    EXPECT_EQ(d_stream.total_out, size);
    EXPECT_EQ(memcmp(inbuf, decompbuf, size), 0) << "round-trip data mismatch";

    err = PREFIX(inflateEnd)(&d_stream);
    EXPECT_EQ(err, Z_OK);
}

static std::string deflate_test_name(const testing::TestParamInfo<deflate_variant::ParamType> &info) {
    size_t size = std::get<0>(info.param);
    int level = std::get<1>(info.param);
    int window_bits = std::get<2>(info.param);
    int strategy = std::get<3>(info.param);

    char size_str[32];
    if (size >= 1048576 && size % 1048576 == 0)
        snprintf(size_str, sizeof(size_str), "%zuM", size / 1048576);
    else if (size >= 1024 && size % 1024 == 0)
        snprintf(size_str, sizeof(size_str), "%zuK", size / 1024);
    else
        snprintf(size_str, sizeof(size_str), "%zu", size);

    const char *wrap_str = (window_bits < 0) ? "raw" : "zlib";

    const char *strategy_str;
    switch (strategy) {
        case Z_FILTERED:     strategy_str = "filtered"; break;
        case Z_HUFFMAN_ONLY: strategy_str = "huffman"; break;
        case Z_RLE:          strategy_str = "rle"; break;
        case Z_FIXED:        strategy_str = "fixed"; break;
        default:             strategy_str = "default"; break;
    }

    char name[64];
    snprintf(name, sizeof(name), "%s_level%d_%s_%s", size_str, level, wrap_str, strategy_str);
    return name;
}

INSTANTIATE_TEST_SUITE_P(deflate, deflate_variant,
    testing::Combine(
        testing::Values(1024, 16384, 131072, 1048576),          /* size */
        testing::Values(1, 3, 6, 9),                            /* level */
        testing::Values(MAX_WBITS, -MAX_WBITS),                 /* window_bits */
        testing::Values(Z_DEFAULT_STRATEGY, Z_FILTERED,
                        Z_HUFFMAN_ONLY, Z_RLE, Z_FIXED)         /* strategy */
    ),
    deflate_test_name);

/* Windows below 32K slide the window buffer by more than w_size. */
INSTANTIATE_TEST_SUITE_P(deflate_small_window, deflate_variant,
    testing::Combine(
        testing::Values(131072, 1048576),                       /* size */
        testing::Values(1, 3, 6, 9),                            /* level */
        testing::Values(-9),                                    /* window_bits */
        testing::Values(Z_DEFAULT_STRATEGY)                     /* strategy */
    ),
    deflate_test_name);

/* deflateResetKeep() in the middle of a stream drops the input that was buffered but not yet
 * compressed, so none of it ends up in the next stream. */
TEST(deflate, reset_keep_drops_buffered_input) {
    static uint8_t first[5000], second[3000], out[8192], decoded[8192];
    /* No byte of the second input occurs in the first, so no match reaches back into it. */
    memset(first, 0, sizeof(first));
    for (size_t i = 0; i < sizeof(second); i++)
        second[i] = (uint8_t)(1 + i % 255);

    for (int level = 0; level <= 9; level++) {
        PREFIX3(stream) c_strm, d_strm;
        memset(&c_strm, 0, sizeof(c_strm));
        ASSERT_EQ(PREFIX(deflateInit2)(&c_strm, level, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY), Z_OK);
        c_strm.next_in = first;
        c_strm.avail_in = sizeof(first);
        c_strm.next_out = out;
        c_strm.avail_out = sizeof(out);
        ASSERT_EQ(PREFIX(deflate)(&c_strm, Z_NO_FLUSH), Z_OK);
        ASSERT_EQ(PREFIX(deflateResetKeep)(&c_strm), Z_OK);
        c_strm.next_in = second;
        c_strm.avail_in = sizeof(second);
        c_strm.next_out = out;
        c_strm.avail_out = sizeof(out);
        ASSERT_EQ(PREFIX(deflate)(&c_strm, Z_FINISH), Z_STREAM_END);
        uint32_t comp_len = (uint32_t)c_strm.total_out;
        EXPECT_EQ(PREFIX(deflateEnd)(&c_strm), Z_OK);

        memset(&d_strm, 0, sizeof(d_strm));
        ASSERT_EQ(PREFIX(inflateInit2)(&d_strm, -MAX_WBITS), Z_OK);
        d_strm.next_in = out;
        d_strm.avail_in = comp_len;
        d_strm.next_out = decoded;
        d_strm.avail_out = sizeof(decoded);
        EXPECT_EQ(PREFIX(inflate)(&d_strm, Z_FINISH), Z_STREAM_END) << "level " << level;
        EXPECT_EQ(d_strm.total_out, sizeof(second)) << "level " << level;
        EXPECT_EQ(memcmp(decoded, second, sizeof(second)), 0) << "level " << level;
        EXPECT_EQ(PREFIX(inflateEnd)(&d_strm), Z_OK);
    }
}

/* Exercise the minimum and maximum RLE match lengths, with and without
 * a sync flush between the first byte and its repeats. */
TEST(deflate_rle, run_boundaries) {
    /* A three-byte run followed by a mismatch, then a run of zeros. */
    const uint32_t prefix = 4;
    uint8_t input[prefix + 517] = {'A', 'A', 'A', 'B'}, compressed[1024], decoded[sizeof(input)];

    for (uint32_t length : {1u, 2u, 3u, 4u, 5u, 257u, 258u, 259u, 260u, 517u}) {
        const uint32_t size = prefix + length;
        for (uint32_t split : {0u, prefix + 1u}) {
            SCOPED_TRACE(testing::Message() << "length " << length << ", split " << split);
            PREFIX3(stream) strm = {};
            ASSERT_EQ(PREFIX(deflateInit2)(&strm, 6, Z_DEFLATED, MAX_WBITS, MAX_MEM_LEVEL, Z_RLE), Z_OK);
            strm.next_in = input;
            strm.next_out = compressed;
            strm.avail_out = sizeof(compressed);
            if (split) {
                strm.avail_in = split;
                EXPECT_EQ(PREFIX(deflate)(&strm, Z_SYNC_FLUSH), Z_OK);
            }
            strm.avail_in = size - split;
            EXPECT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);
            z_uintmax_t compressed_len = strm.total_out;
            EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);

            /* A literal-only encoding needs at least one bit per byte. */
            if (length >= 257) {
                EXPECT_LT(compressed_len * 8, length);
            }
            z_uintmax_t decoded_len = sizeof(decoded);
            EXPECT_EQ(PREFIX(uncompress)(decoded, &decoded_len, compressed, compressed_len), Z_OK);
            EXPECT_EQ(decoded_len, size);
            EXPECT_EQ(memcmp(input, decoded, size), 0);
        }
    }
}

static ptrdiff_t used_buckets(const deflate_state *s) {
    return std::count_if(s->head, s->head + HASH_SIZE, [](Pos pos) { return pos != 0; });
}

/* Insertions at the end of the input can hash padding bytes past the last
 * input byte. They set head_past_end: clearing still scans the window,
 * padding included, but new input replacing the padding promotes it to
 * head_unknown, forcing the next clear to zero every bucket. */
TEST(deflate, past_end_hash_marks_head_past_end) {
    static const uint8_t input[] = "abcdabcdabcdabcdabcdabcdabcdab";
    static const uint8_t extra[] = "E";
    uint8_t out[256];

    /* deflate_fast short tail (level 2) and deflate_slow capped batch
     * insert (levels 7 and 8) hash past the end of this input. Z_FILTERED
     * keeps S390 DFLTCC hardware compression from bypassing the software
     * hash insertions asserted below. */
    for (int level : {2, 7, 8}) {
        PREFIX3(stream) strm = {};
        ASSERT_EQ(PREFIX(deflateInit2)(&strm, level, Z_DEFLATED, MAX_WBITS, 8, Z_FILTERED), Z_OK);
        strm.next_in = (z_const uint8_t *)input;
        strm.avail_in = sizeof(input) - 1;
        strm.next_out = out;
        strm.avail_out = sizeof(out);
        EXPECT_EQ(PREFIX(deflate)(&strm, Z_SYNC_FLUSH), Z_OK);
        deflate_state *state = (deflate_state *)strm.state;
        EXPECT_EQ(state->head_past_end, 1u) << "level " << level;
        EXPECT_EQ(state->head_unknown, 0u) << "level " << level;
        EXPECT_EQ(PREFIX(deflateReset)(&strm), Z_OK);
        EXPECT_EQ(state->head_past_end, 0u) << "level " << level;
        EXPECT_EQ(state->head_unknown, 0u) << "level " << level;
        EXPECT_EQ(used_buckets(state), 0) << "level " << level;
        EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
    }

    /* More input replaces the padding, promoting head_past_end to
     * head_unknown. The reset must still leave the table empty. */
    {
        static const uint8_t more[] = "EFGHEFGHEFGHEFGHEFGHEFGHEFGHEFGHEFGHEFGHEFGHEFGHEFGHEFGHEFGH";
        PREFIX3(stream) strm = {};
        ASSERT_EQ(PREFIX(deflateInit2)(&strm, 2, Z_DEFLATED, MAX_WBITS, 8, Z_FILTERED), Z_OK);
        strm.next_in = (z_const uint8_t *)input;
        strm.avail_in = sizeof(input) - 1;
        strm.next_out = out;
        strm.avail_out = sizeof(out);
        EXPECT_EQ(PREFIX(deflate)(&strm, Z_SYNC_FLUSH), Z_OK);
        deflate_state *state = (deflate_state *)strm.state;
        EXPECT_EQ(state->head_past_end, 1u);
        strm.next_in = (z_const uint8_t *)more;
        strm.avail_in = sizeof(more) - 1;
        strm.next_out = out;
        strm.avail_out = sizeof(out);
        EXPECT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_OK);
        EXPECT_EQ(state->head_unknown, 1u);
        EXPECT_EQ(PREFIX(deflateReset)(&strm), Z_OK);
        EXPECT_EQ(used_buckets(state), 0);
        EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
    }

    /* fill_window batch insert with a single byte of lookahead hashes
     * padding at level 6, where the sync flush itself does not. */
    PREFIX3(stream) strm = {};
    ASSERT_EQ(PREFIX(deflateInit2)(&strm, 6, Z_DEFLATED, MAX_WBITS, 8, Z_FILTERED), Z_OK);
    strm.next_in = (z_const uint8_t *)input;
    strm.avail_in = sizeof(input) - 1;
    strm.next_out = out;
    strm.avail_out = sizeof(out);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_SYNC_FLUSH), Z_OK);
    deflate_state *state = (deflate_state *)strm.state;
    EXPECT_EQ(state->head_unknown, 0u);
    strm.next_in = (z_const uint8_t *)extra;
    strm.avail_in = sizeof(extra) - 1;
    strm.next_out = out;
    strm.avail_out = sizeof(out);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_OK);
    EXPECT_EQ(state->head_unknown, 1u);
    EXPECT_EQ(PREFIX(deflateReset)(&strm), Z_OK);
    EXPECT_EQ(used_buckets(state), 0);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* Resetting mid-stream drops the lookahead, but positions in that
 * lookahead may already be inserted in the hash table. The reset must
 * not leave their buckets behind. Z_FILTERED keeps S390 DFLTCC hardware
 * compression from bypassing the software hash insertions. */
TEST(deflate, reset_mid_stream) {
    uint8_t input[300];
    uint8_t out[2048];
    for (size_t i = 0; i < sizeof(input); i++)
        input[i] = (uint8_t)('a' + (i / 13) % 26);

    PREFIX3(stream) strm = {};
    ASSERT_EQ(PREFIX(deflateInit2)(&strm, 6, Z_DEFLATED, MAX_WBITS, 8, Z_FILTERED), Z_OK);
    strm.next_in = (z_const uint8_t *)input;
    strm.avail_in = sizeof(input);
    strm.next_out = out;
    strm.avail_out = sizeof(out);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_OK);
    deflate_state *state = (deflate_state *)strm.state;
    EXPECT_GT(state->lookahead, 0u);
    EXPECT_EQ(PREFIX(deflateReset)(&strm), Z_OK);
    EXPECT_EQ(used_buckets(state), 0);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* Switching to the rolling hash with buffered input can insert entries into
 * buckets that re-hashing the window does not visit. The stream is finished
 * first, so only the MIN_ROLL_LEVEL check forces the full clear. */
TEST(deflate, reset_after_switch_to_rolling_hash) {
    static const uint8_t input[] = "bbbabbaaaa";
    uint8_t out[256];
    PREFIX3(stream) strm = {};

    ASSERT_EQ(PREFIX(deflateInit2)(&strm, 7, Z_DEFLATED, MAX_WBITS, 8, Z_FILTERED), Z_OK);
    strm.next_in = (z_const uint8_t *)input;
    strm.avail_in = sizeof(input) - 1;
    strm.next_out = out;
    strm.avail_out = sizeof(out);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_OK);
    EXPECT_EQ(PREFIX(deflateParams)(&strm, 9, Z_FILTERED), Z_OK);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);
    deflate_state *state = (deflate_state *)strm.state;
    EXPECT_EQ(state->lookahead, 0u);
    EXPECT_EQ(state->head_unknown, 0u);
    EXPECT_EQ(PREFIX(deflateReset)(&strm), Z_OK);
    EXPECT_EQ(used_buckets(state), 0);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* Stored mode does not pad the window, so clearing the hash table must not
 * read bytes past the data that were never written. MemorySanitizer and
 * Valgrind report a failure of this test. */
TEST(deflate, stored_full_flush_clears_without_uninitialized_reads) {
    static const uint8_t input[] = "a";
    uint8_t out[256];
    PREFIX3(stream) strm = {};

    ASSERT_EQ(PREFIX(deflateInit)(&strm, 0), Z_OK);
    strm.next_out = out;
    strm.avail_out = sizeof(out);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_FULL_FLUSH), Z_OK);
    strm.next_in = (z_const uint8_t *)input;
    strm.avail_in = sizeof(input) - 1;
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_FULL_FLUSH), Z_OK);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}
