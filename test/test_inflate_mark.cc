/* test_inflate_mark.cc - Test inflateMark() when a match does not fit in the output buffer */

#include "zbuild.h"
#ifdef ZLIB_COMPAT
#  include "zlib.h"
#else
#  include "zlib-ng.h"
#endif

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <gtest/gtest.h>

#include "test_data_p.h"

/* Raw deflate stream with one fixed block, which holds the literals a to z, a match of
   234 bytes at distance 26, the literals 0 to 9 and A to J, and the end of block code */
static z_const uint8_t match_stream[] = {
    0x4b, 0x4c, 0x4a, 0x4e, 0x49, 0x4d, 0x4b, 0xcf, 0xc8, 0xcc, 0xca, 0xce, 0xc9, 0xcd, 0xcb, 0x2f,
    0x28, 0x2c, 0x2a, 0x2e, 0x29, 0x2d, 0x2b, 0xaf, 0xa8, 0xac, 0x1a, 0x39, 0x32, 0x06, 0x86, 0x46,
    0xc6, 0x26, 0xa6, 0x66, 0xe6, 0x16, 0x96, 0x8e, 0x4e, 0xce, 0x2e, 0xae, 0x6e, 0xee, 0x1e, 0x9e,
    0x5e, 0x00
};

/* Raw deflate stream with one dynamic block, whose literals have codes of 1 to 14 bits. It holds 28
   literals, a match of 210 bytes at distance 28 whose length code has 15 bits, and 42 literals */
static z_const uint8_t long_code_stream[] = {
    0xdd, 0xe9, 0xd1, 0x82, 0x24, 0x49, 0x92, 0x24, 0x49, 0x7e, 0x2b, 0x20, 0xb1, 0xa8, 0x79, 0x64,
    0xf5, 0xec, 0xff, 0x3f, 0xde, 0x7f, 0xdc, 0x33, 0x68, 0xf7, 0xbe, 0xdf, 0xdf, 0xbf, 0xff, 0xfe,
    0xf7, 0x7f, 0xff, 0xef, 0xff, 0xd3, 0xee, 0x7d, 0xbf, 0xbf, 0x7f, 0xff, 0xfd, 0xef, 0xff, 0xfe,
    0xdf, 0xff, 0xf7, 0xff, 0x7f, 0xf6, 0xff, 0xfd, 0xbf, 0xff, 0xfb, 0xdf, 0x7f, 0xff, 0xfe, 0x7e,
    0xdf, 0xbb, 0xe5, 0xff, 0xfb, 0x7f, 0xff, 0xf7, 0xbf, 0xff, 0xfe, 0xfd, 0xfd, 0xbe, 0x77, 0xcb,
    0xff, 0xf7, 0xff, 0xfe, 0xef, 0x7f, 0xff, 0xfd, 0xfb, 0xfb, 0x7d, 0xef, 0x96, 0xff, 0x1f
};

/* Raw deflate streams with a literal and a match of 258 bytes. The first writes the length as the last
   value of code 284, which inflate() accepts, and the second as code 285 */
static z_const uint8_t code_284_stream[] = { 0x73, 0x1c, 0xf9, 0x00, 0x00 };
static z_const uint8_t code_285_stream[] = { 0x73, 0x1c, 0x05, 0x00 };

#define LITERALS_LEN 26
#define MATCH_LEN 234

static const char match_text[] =
    "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz"
    "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz"
    "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz"
    "abcdefghijklmnopqrstuvwxyz0123456789ABCDEFGHIJ";
#define MATCH_TEXT_LEN (sizeof(match_text) - 1)

/* Fill the state with a pattern, so that a field inflate() does not set cannot pass as zero */
static void *alloc_fill(void *opaque, unsigned int items, unsigned int size) {
    size_t len = (size_t)items * size;
    void *ptr = malloc(len);
    Z_UNUSED(opaque);
    if (ptr != NULL)
        memset(ptr, 0xa5, len);
    return ptr;
}

static void free_fill(void *opaque, void *ptr) {
    Z_UNUSED(opaque);
    free(ptr);
}

/* End the output buffer inside the match and check how much of it inflateMark() reports */
static void mark_inside_match(uint32_t out_len) {
    PREFIX3(stream) strm;
    uint8_t uncompr[MATCH_TEXT_LEN];
    int err;

    memset(&strm, 0, sizeof(strm));
    strm.zalloc = alloc_fill;
    strm.zfree = free_fill;

    err = PREFIX(inflateInit2)(&strm, -MAX_WBITS);
    ASSERT_EQ(err, Z_OK);

    strm.next_in = match_stream;
    strm.avail_in = (uint32_t)sizeof(match_stream);
    strm.next_out = uncompr;
    strm.avail_out = out_len;

    err = PREFIX(inflate)(&strm, Z_NO_FLUSH);
    EXPECT_EQ(err, Z_OK);
    EXPECT_EQ(strm.avail_out, 0u);
    /* The lower 16 bits are the number of bytes already written for the match */
    EXPECT_EQ(PREFIX(inflateMark)(&strm) & 0xffff, (long)(out_len - LITERALS_LEN));

    /* The count goes on from there with more output */
    strm.avail_out = 1;
    err = PREFIX(inflate)(&strm, Z_NO_FLUSH);
    EXPECT_EQ(err, Z_OK);
    EXPECT_EQ(PREFIX(inflateMark)(&strm) & 0xffff, (long)(out_len - LITERALS_LEN + 1));

    strm.avail_out = (uint32_t)MATCH_TEXT_LEN - out_len - 1;
    err = PREFIX(inflate)(&strm, Z_FINISH);
    EXPECT_EQ(err, Z_STREAM_END);

    ASSERT_EQ(strm.total_out, MATCH_TEXT_LEN);
    EXPECT_EQ(memcmp(uncompr, match_text, MATCH_TEXT_LEN), 0);

    err = PREFIX(inflateEnd)(&strm);
    EXPECT_EQ(err, Z_OK);
}

TEST(inflate, mark_inside_match) {
#ifdef S390_DFLTCC_INFLATE
    GTEST_SKIP() << "inflateMark is not supported with S390_DFLTCC_INFLATE";
#endif

    /* Every output size that ends at least two bytes before the end of the match */
    for (uint32_t out_len = LITERALS_LEN + 1; out_len < LITERALS_LEN + MATCH_LEN - 1; out_len++) {
        SCOPED_TRACE(testing::Message() << "out_len " << out_len);
        mark_inside_match(out_len);
    }
}

/* End the output buffer inside the match, which follows lits_len literals, and check the whole mark.
   The upper bits hold the number of bits in the codes of the match. */
static void mark_match_bits(z_const uint8_t *stream, uint32_t stream_len, uint32_t lits_len, uint32_t match_len,
                            long bits) {
    for (uint32_t done = 1; done < match_len; done++) {
        PREFIX3(stream) strm;
        uint8_t uncompr[MATCH_TEXT_LEN];

        SCOPED_TRACE(testing::Message() << "stream_len " << stream_len << ", done " << done);
        memset(&strm, 0, sizeof(strm));
        EXPECT_EQ(PREFIX(inflateInit2)(&strm, -MAX_WBITS), Z_OK);

        strm.next_in = stream;
        strm.avail_in = stream_len;
        strm.next_out = uncompr;
        strm.avail_out = lits_len + done;
        EXPECT_EQ(PREFIX(inflate)(&strm, Z_NO_FLUSH), Z_OK);
        EXPECT_EQ(PREFIX(inflateMark)(&strm), bits * 65536 + (long)done);

        EXPECT_EQ(PREFIX(inflateEnd)(&strm), Z_OK);
    }
}

TEST(inflate, mark_match_bits) {
#ifdef S390_DFLTCC_INFLATE
    GTEST_SKIP() << "inflateMark is not supported with S390_DFLTCC_INFLATE";
#endif

    /* Length code 8 + 5 extra, distance code 5 + 3 extra */
    mark_match_bits(match_stream, (uint32_t)sizeof(match_stream), LITERALS_LEN, MATCH_LEN, 21);
    /* Length code 15 + 5 extra, distance code 1 + 3 extra */
    mark_match_bits(long_code_stream, (uint32_t)sizeof(long_code_stream), 28, 210, 24);
    /* Length code 8 + 5 extra, distance code 5 */
    mark_match_bits(code_284_stream, (uint32_t)sizeof(code_284_stream), 1, 258, 18);
    /* Length code 8, distance code 5 */
    mark_match_bits(code_285_stream, (uint32_t)sizeof(code_285_stream), 1, 258, 13);
}

/* Inflate one byte per call, and check that each code starts where the one before it ended */
static void mark_without_gaps(int strategy) {
    PREFIX3(stream) strm;
    uint8_t compr[8192], byte;
    unsigned long last_end = 0;
    uint32_t matches = 0;

    SCOPED_TRACE(testing::Message() << "strategy " << strategy);
    uint8_t *text = gen_text_data(4096);
    ASSERT_NE(text, nullptr);

    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, strategy), Z_OK);
    strm.next_in = text;
    strm.avail_in = 4096;
    strm.next_out = compr;
    strm.avail_out = (uint32_t)sizeof(compr);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);
    uint32_t compr_len = (uint32_t)strm.total_out;
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
    free(text);

    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(inflateInit2)(&strm, -MAX_WBITS), Z_OK);
    strm.next_in = compr;
    strm.avail_in = compr_len;
    for (;;) {
        strm.next_out = &byte;
        strm.avail_out = 1;
        int err = PREFIX(inflate)(&strm, Z_NO_FLUSH);
        if (err != Z_OK) {
            EXPECT_EQ(err, Z_STREAM_END);
            break;
        }

        long mark = PREFIX(inflateMark)(&strm);
        unsigned long end = (unsigned long)strm.total_in * 8 - (strm.data_type & 63);
        if (last_end != 0 && end != last_end) {
            EXPECT_EQ(end - (unsigned long)(mark >> 16), last_end) << "total_out " << strm.total_out;
        }
        if ((mark & 0xffff) == 1)
            matches++;
        last_end = end;
    }
    EXPECT_EQ(strm.total_out, 4096u);
    EXPECT_GT(matches, 100u);
    EXPECT_EQ(PREFIX(inflateEnd)(&strm), Z_OK);
}

TEST(inflate, mark_without_gaps) {
#ifdef S390_DFLTCC_INFLATE
    GTEST_SKIP() << "inflateMark is not supported with S390_DFLTCC_INFLATE";
#endif

    mark_without_gaps(Z_DEFAULT_STRATEGY);
    mark_without_gaps(Z_FIXED);
}
