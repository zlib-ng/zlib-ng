/* test_inflate_invalid_code.cc - Test the reporting of the invalid fixed literal/length codes 286 and 287 */

#include "zbuild.h"
#ifdef ZLIB_COMPAT
#  include "zlib.h"
#else
#  include "zlib-ng.h"
#endif

#include <stdint.h>
#include <string.h>

#include <gtest/gtest.h>

/* Raw deflate streams with one fixed block, which holds three literals 'a' and then the
   8-bit code for the invalid symbol 286 or 287. The stream ends with that code. */
static z_const uint8_t sym286_at_end[] = { 0x4b, 0x4c, 0x4c, 0x1c, 0x03 };
static z_const uint8_t sym287_at_end[] = { 0x4b, 0x4c, 0x4c, 0x1c, 0x07 };
#define AT_END_LITERALS 3

/* Raw deflate stream with one fixed block, which holds 40 literals 'a' and then the code
   for the invalid symbol 287, followed by 40 zero bytes so that inflate_fast() decodes it */
static z_const uint8_t sym287_fast[] = {
    0x4b, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c,
    0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c,
    0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x4c, 0x1c, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00
};
#define FAST_LITERALS 40
/* Bytes up to and including the one that holds the last bit of the invalid code */
#define FAST_USED 42

/* Inflate the whole stream in one call and expect the invalid code to be reported */
static void inflate_invalid(z_const uint8_t *stream, uint32_t stream_len, uint32_t literals, uint32_t used) {
    PREFIX3(stream) strm;
    uint8_t out[1024];
    int err;

    memset(&strm, 0, sizeof(strm));
    err = PREFIX(inflateInit2)(&strm, -MAX_WBITS);
    ASSERT_EQ(err, Z_OK);

    strm.next_in = stream;
    strm.avail_in = stream_len;
    strm.next_out = out;
    strm.avail_out = sizeof(out);

    err = PREFIX(inflate)(&strm, Z_NO_FLUSH);
    EXPECT_EQ(err, Z_DATA_ERROR);
#ifdef S390_DFLTCC_INFLATE
    /* DFLTCC sets its own error message and counts input only up to the last valid symbol */
    EXPECT_NE(strm.msg, nullptr);
    EXPECT_LE(strm.total_in, used);
#else
    EXPECT_STREQ(strm.msg, "invalid literal/length code");
    EXPECT_EQ(strm.total_in, used);
#endif
    EXPECT_EQ(strm.total_out, literals);
    for (uint32_t i = 0; i < literals && i < strm.total_out; i++)
        EXPECT_EQ(out[i], 'a');

    PREFIX(inflateEnd)(&strm);
}

TEST(inflate_invalid_code, sym286_at_end) {
    inflate_invalid(sym286_at_end, sizeof(sym286_at_end), AT_END_LITERALS, sizeof(sym286_at_end));
}

TEST(inflate_invalid_code, sym287_at_end) {
    inflate_invalid(sym287_at_end, sizeof(sym287_at_end), AT_END_LITERALS, sizeof(sym287_at_end));
}

TEST(inflate_invalid_code, sym287_fast) {
    inflate_invalid(sym287_fast, sizeof(sym287_fast), FAST_LITERALS, FAST_USED);
}

/* Give inflateBack() the whole stream at once */
static z_uint32_t pull_once(void *desc, z_const unsigned char **buf) {
    PREFIX3(stream) *strm = (PREFIX3(stream) *)desc;
    z_uint32_t avail = strm->avail_in;
    *buf = strm->next_in;
    strm->avail_in = 0;
    return avail;
}

static z_int32_t push_none(void *desc, unsigned char *buf, z_uint32_t len) {
    Z_UNUSED(desc);
    Z_UNUSED(buf);
    Z_UNUSED(len);
    return 0;
}

TEST(inflate_invalid_code, back_sym287_at_end) {
    PREFIX3(stream) strm;
    PREFIX3(stream) in_desc;
    uint8_t window[1 << MAX_WBITS];
    int err;

    memset(&strm, 0, sizeof(strm));
    err = PREFIX(inflateBackInit)(&strm, MAX_WBITS, window);
    ASSERT_EQ(err, Z_OK);

    memset(&in_desc, 0, sizeof(in_desc));
    in_desc.next_in = sym287_at_end;
    in_desc.avail_in = sizeof(sym287_at_end);

    err = PREFIX(inflateBack)(&strm, pull_once, &in_desc, push_none, NULL);
    EXPECT_EQ(err, Z_DATA_ERROR);
    EXPECT_STREQ(strm.msg, "invalid literal/length code");

    PREFIX(inflateBackEnd)(&strm);
}
