/* test_dict.cc - Test deflate() and inflate() with preset dictionary */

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

#include "test_shared.h"

#include <gtest/gtest.h>

#include "test_data_p.h"

/* Maximum dictionary size, according to inflateGetDictionary() description. */
#define MAX_DICTIONARY_SIZE 32768

static const char dictionary[] = "hello";

TEST(dictionary, basic) {
    PREFIX3(stream) c_stream, d_stream;
    uint8_t compr[128], uncompr[128];
    z_size_t compr_len = sizeof(compr), uncompr_len = sizeof(uncompr);
    uint32_t dict_adler = 0;
    uint8_t check_dict[MAX_DICTIONARY_SIZE];
    uint32_t check_dict_len = 0;
    int err;

    memset(&c_stream, 0, sizeof(c_stream));
    memset(&d_stream, 0, sizeof(d_stream));

    err = PREFIX(deflateInit)(&c_stream, Z_BEST_COMPRESSION);
    EXPECT_EQ(err, Z_OK);

    err = PREFIX(deflateSetDictionary)(&c_stream,
        (const unsigned char *)dictionary, (int)sizeof(dictionary));
    EXPECT_EQ(err, Z_OK);

    dict_adler = c_stream.adler;
    c_stream.next_out = compr;
    c_stream.avail_out = (uint32_t)compr_len;

    c_stream.next_in = (z_const unsigned char *)hello;
    c_stream.avail_in = (uint32_t)hello_len;

    err = PREFIX(deflate)(&c_stream, Z_FINISH);
    EXPECT_EQ(err, Z_STREAM_END);

    err = PREFIX(deflateEnd)(&c_stream);
    EXPECT_EQ(err, Z_OK);

    compr_len = (z_size_t)c_stream.total_out;

    strcpy((char*)uncompr, "garbage garbage garbage");

    d_stream.next_in  = compr;
    d_stream.avail_in = (unsigned int)compr_len;

    err = PREFIX(inflateInit)(&d_stream);
    EXPECT_EQ(err, Z_OK);

    d_stream.next_out = uncompr;
    d_stream.avail_out = (unsigned int)uncompr_len;

    for (;;) {
        err = PREFIX(inflate)(&d_stream, Z_NO_FLUSH);
        if (err == Z_STREAM_END)
            break;
        if (err == Z_NEED_DICT) {
            EXPECT_EQ(d_stream.adler, dict_adler);
            err = PREFIX(inflateSetDictionary)(&d_stream, (const unsigned char*)dictionary,
                (uint32_t)sizeof(dictionary));
            EXPECT_EQ(d_stream.adler, dict_adler);
        }
        EXPECT_EQ(err, Z_OK);
    }

    err = PREFIX(inflateGetDictionary)(&d_stream, NULL, &check_dict_len);
    EXPECT_EQ(err, Z_OK);
#ifndef S390_DFLTCC_INFLATE
    EXPECT_GE(check_dict_len, sizeof(dictionary));
#endif

    err = PREFIX(inflateGetDictionary)(&d_stream, check_dict, &check_dict_len);
    EXPECT_EQ(err, Z_OK);
#ifndef S390_DFLTCC_INFLATE
    EXPECT_TRUE(memcmp(dictionary, check_dict, sizeof(dictionary)) == 0);
#endif

    err = PREFIX(inflateEnd)(&d_stream);
    EXPECT_EQ(err, Z_OK);

    EXPECT_TRUE(strncmp((char*)uncompr, hello, sizeof(hello)) == 0);
}

/* The header and dictionary id consumed before Z_NEED_DICT count toward total_in. */
TEST(dictionary, need_dict_total_in) {
    PREFIX3(stream) c_stream, d_stream;
    uint8_t compr[128], uncompr[128];
    uint32_t compr_len;
    int err;

    memset(&c_stream, 0, sizeof(c_stream));
    memset(&d_stream, 0, sizeof(d_stream));

    err = PREFIX(deflateInit)(&c_stream, Z_DEFAULT_COMPRESSION);
    ASSERT_EQ(err, Z_OK);
    err = PREFIX(deflateSetDictionary)(&c_stream, (const unsigned char *)dictionary, (int)sizeof(dictionary));
    EXPECT_EQ(err, Z_OK);

    c_stream.next_in = (z_const unsigned char *)hello;
    c_stream.avail_in = (uint32_t)hello_len;
    c_stream.next_out = compr;
    c_stream.avail_out = (uint32_t)sizeof(compr);
    err = PREFIX(deflate)(&c_stream, Z_FINISH);
    EXPECT_EQ(err, Z_STREAM_END);
    compr_len = (uint32_t)c_stream.total_out;
    err = PREFIX(deflateEnd)(&c_stream);
    EXPECT_EQ(err, Z_OK);

    err = PREFIX(inflateInit)(&d_stream);
    ASSERT_EQ(err, Z_OK);
    d_stream.next_in = compr;
    d_stream.avail_in = compr_len;
    d_stream.next_out = uncompr;
    d_stream.avail_out = (uint32_t)sizeof(uncompr);

    err = PREFIX(inflate)(&d_stream, Z_NO_FLUSH);
    EXPECT_EQ(err, Z_NEED_DICT);
    /* Two header bytes and four dictionary id bytes. */
    EXPECT_EQ(d_stream.total_in, 6U);
    EXPECT_EQ(d_stream.avail_in, compr_len - 6);

    err = PREFIX(inflateSetDictionary)(&d_stream, (const unsigned char *)dictionary, (int)sizeof(dictionary));
    EXPECT_EQ(err, Z_OK);
    err = PREFIX(inflate)(&d_stream, Z_FINISH);
    EXPECT_EQ(err, Z_STREAM_END);
    EXPECT_EQ(d_stream.total_in, compr_len);
    EXPECT_EQ(d_stream.total_out, (uint32_t)hello_len);

    err = PREFIX(inflateEnd)(&d_stream);
    EXPECT_EQ(err, Z_OK);
    EXPECT_TRUE(strncmp((char *)uncompr, hello, sizeof(hello)) == 0);
}

/* Inflate in one call, or in two when first_out is set, with the last bytes of the trailer missing.
   The dictionary must hold all of the output. */
static void dictionary_at_trailer(int32_t window_bits, uint32_t first_out, uint32_t missing) {
    PREFIX3(stream) strm;
    uint8_t compr[8192], uncompr[4096], dict[MAX_DICTIONARY_SIZE];
    uint32_t dict_len = 0;

    SCOPED_TRACE(testing::Message() << "window_bits " << window_bits << ", first_out " << first_out
                                    << ", missing " << missing);

    uint8_t *text = gen_text_data(sizeof(uncompr));
    ASSERT_NE(text, nullptr);

    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, window_bits, 8, Z_DEFAULT_STRATEGY), Z_OK);
    strm.next_in = text;
    strm.avail_in = (uint32_t)sizeof(uncompr);
    strm.next_out = compr;
    strm.avail_out = (uint32_t)sizeof(compr);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);
    uint32_t compr_len = (uint32_t)strm.total_out;
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);

    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(inflateInit2)(&strm, window_bits), Z_OK);
    strm.next_in = compr;
    strm.avail_in = compr_len - missing;
    strm.next_out = uncompr;
    if (first_out) {
        strm.avail_out = first_out;
        EXPECT_EQ(PREFIX(inflate)(&strm, Z_NO_FLUSH), Z_OK);
    }
    strm.avail_out = (uint32_t)sizeof(uncompr) - first_out;
    EXPECT_EQ(PREFIX(inflate)(&strm, Z_NO_FLUSH), missing ? Z_OK : Z_STREAM_END);
    EXPECT_EQ(strm.avail_out, 0u);

    EXPECT_EQ(PREFIX(inflateGetDictionary)(&strm, dict, &dict_len), Z_OK);
    EXPECT_EQ(dict_len, (uint32_t)sizeof(uncompr));
    EXPECT_EQ(memcmp(dict, text, MIN(dict_len, sizeof(uncompr))), 0);

    EXPECT_EQ(PREFIX(inflateEnd)(&strm), Z_OK);
    free(text);
}

TEST(inflate, dictionary_at_trailer) {
    for (uint32_t first_out = 0; first_out <= 3000; first_out += 3000) {
        for (uint32_t missing = 0; missing <= 4; missing++)
            dictionary_at_trailer(MAX_WBITS, first_out, missing);
        for (uint32_t missing = 0; missing <= 8; missing++)
            dictionary_at_trailer(MAX_WBITS + 16, first_out, missing);
    }
}
