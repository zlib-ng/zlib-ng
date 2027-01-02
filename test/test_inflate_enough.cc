/* test_inflate_enough.cc - Test inflate with the largest code tables that a dynamic block can need */

#include "zbuild.h"
#ifdef ZLIB_COMPAT
#  include "zlib.h"
#else
#  include "zlib-ng.h"
#endif

#include <stdint.h>
#include <string.h>

#include <vector>

#include <gtest/gtest.h>

/* Bit that zlibCompileFlags() sets when the library is built with PKZIP_BUG_WORKAROUND */
#define PKZIP_BUG_WORKAROUND_FLAG (1UL << 20)

#define CODELEN_COUNT 19
#define END_BLOCK 256

struct bit_writer {
    std::vector<uint8_t> bytes;
    int used = 0;       /* bits used in the last byte */

    /* Least significant bit first, for header fields */
    void put(uint32_t value, int count) {
        for (int i = 0; i < count; i++) {
            if (used == 0)
                bytes.push_back(0);
            bytes.back() |= (uint8_t)(((value >> i) & 1) << used);
            used = (used + 1) & 7;
        }
    }

    /* Most significant bit first, for Huffman codes */
    void put_code(uint32_t code, int len) {
        for (int i = len - 1; i >= 0; i--)
            put((code >> i) & 1, 1);
    }
};

static std::vector<uint32_t> make_codes(const std::vector<uint8_t> &lens) {
    uint32_t count[16] = {0}, next[16] = {0}, code = 0;
    std::vector<uint32_t> codes(lens.size());

    for (size_t i = 0; i < lens.size(); i++)
        count[lens[i]]++;
    count[0] = 0;
    for (int bits = 1; bits <= 15; bits++) {
        code = (code + count[bits - 1]) << 1;
        next[bits] = code;
    }
    for (size_t i = 0; i < lens.size(); i++) {
        if (lens[i])
            codes[i] = next[lens[i]]++;
    }
    return codes;
}

/* Final dynamic block that holds only an end-of-block code */
static std::vector<uint8_t> make_block(const std::vector<uint8_t> &litlen_lens, const std::vector<uint8_t> &dist_lens) {
    static const int order[CODELEN_COUNT] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    std::vector<uint32_t> litlen_codes = make_codes(litlen_lens);
    bit_writer bw;

    bw.put(1, 1);       /* last block */
    bw.put(2, 2);       /* dynamic codes */
    bw.put((uint32_t)litlen_lens.size() - 257, 5);
    bw.put((uint32_t)dist_lens.size() - 1, 5);
    bw.put(CODELEN_COUNT - 4, 4);
    /* Code lengths 0 to 15 get a 4-bit code each, so repeat codes are not needed */
    for (int i = 0; i < CODELEN_COUNT; i++)
        bw.put(order[i] < 16 ? 4 : 0, 3);
    for (uint8_t len : litlen_lens)
        bw.put_code(len, 4);
    for (uint8_t len : dist_lens)
        bw.put_code(len, 4);
    bw.put_code(litlen_codes[END_BLOCK], litlen_lens[END_BLOCK]);
    return bw.bytes;
}

static void append(std::vector<uint8_t> &lens, int count, int len) {
    lens.insert(lens.end(), (size_t)count, (uint8_t)len);
}

/* The workaround permits 288 literal/length and 32 distance codes. Without it inflate rejects the
   block for having too many symbols. */
static void inflate_tables(const std::vector<uint8_t> &litlen_lens, const std::vector<uint8_t> &dist_lens) {
#ifdef S390_DFLTCC_INFLATE
    GTEST_SKIP() << "DFLTCC decodes the block in hardware";
#endif
    std::vector<uint8_t> compr = make_block(litlen_lens, dist_lens);
    uint8_t out[16];
    PREFIX3(stream) strm;
    int err;

    memset(&strm, 0, sizeof(strm));
    err = PREFIX(inflateInit2)(&strm, -MAX_WBITS);
    ASSERT_EQ(err, Z_OK);
    strm.next_in = compr.data();
    strm.avail_in = (uint32_t)compr.size();
    strm.next_out = out;
    strm.avail_out = (uint32_t)sizeof(out);

    err = PREFIX(inflate)(&strm, Z_FINISH);
    if (PREFIX(zlibCompileFlags)() & PKZIP_BUG_WORKAROUND_FLAG) {
        EXPECT_EQ(err, Z_STREAM_END) << (strm.msg ? strm.msg : "");
    } else {
        EXPECT_EQ(err, Z_DATA_ERROR);
    }

    err = PREFIX(inflateEnd)(&strm);
    EXPECT_EQ(err, Z_OK);
}

/* Worst case for ENOUGH_LENS: "enough 288 11 15" gives 2342 entries. Five short codes leave 1/32 of the
   code space for 283 codes of 12 to 15 bits. */
TEST(inflate, enough_lens) {
    std::vector<uint8_t> litlen_lens, dist_lens;

    for (int len = 1; len <= 5; len++)
        append(litlen_lens, 1, len);
    append(litlen_lens, 3, 12);
    append(litlen_lens, 221, 13);
    append(litlen_lens, 57, 14);
    append(litlen_lens, 2, 15);
    append(dist_lens, 32, 5);
    inflate_tables(litlen_lens, dist_lens);
}

/* Worst case for ENOUGH_DISTS: "enough 32 9 15" gives 594 entries. Six short codes leave 1/64 of the
   code space for 26 codes of 10 to 15 bits. */
TEST(inflate, enough_dists) {
    std::vector<uint8_t> litlen_lens(257, 0), dist_lens;

    litlen_lens[0] = 1;
    litlen_lens[END_BLOCK] = 1;
    for (int len = 1; len <= 6; len++)
        append(dist_lens, 1, len);
    append(dist_lens, 11, 10);
    append(dist_lens, 9, 11);
    append(dist_lens, 1, 12);
    append(dist_lens, 1, 13);
    append(dist_lens, 4, 15);
    inflate_tables(litlen_lens, dist_lens);
}

/* Begin a final dynamic block with 257 literal/length codes and one distance code.
   Code length symbols 0, 3, 16, 17, 18 have canonical codes 00, 01, 10, 110, 111. */
static bit_writer repeat_header() {
    static const int order[CODELEN_COUNT] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    bit_writer bw;
    bw.put(5, 3);                   /* final dynamic block */
    bw.put(0, 10);                  /* HLIT and HDIST */
    bw.put(CODELEN_COUNT - 4, 4);   /* HCLEN */
    for (int sym : order)
        bw.put(sym == 17 || sym == 18 ? 3 : sym == 0 || sym == 3 || sym == 16 ? 2 : 0, 3);
    return bw;
}

TEST(inflate, codelens_refill_preserves_block_boundary) {
#ifdef S390_DFLTCC_INFLATE
    GTEST_SKIP() << "DFLTCC can decode the block in hardware";
#endif
    bit_writer bw = repeat_header();
    bw.put_code(1, 2);             /* literal 0 has length 3 */
    bw.put_code(2, 2);             /* symbol 16: six more codes of length 3 */
    bw.put(3, 2);
    bw.put_code(7, 3);             /* symbol 18: 138 zero lengths */
    bw.put(127, 7);
    bw.put_code(7, 3);             /* symbol 18: 108 zero lengths */
    bw.put(97, 7);
    bw.put_code(6, 3);             /* symbol 17: three zero lengths */
    bw.put(0, 3);
    bw.put_code(1, 2);             /* end-of-block symbol has length 3 */
    bw.put_code(0, 2);             /* no distance codes */
    const size_t header_bytes = bw.bytes.size();
    const int header_unused_bits = (8 - bw.used) & 7;
    bw.put_code(6, 3);             /* decode literal 6 from the repeated lengths */
    bw.put_code(7, 3);             /* end of block */
    const size_t stream_bytes = bw.bytes.size();
    bw.bytes.insert(bw.bytes.end(), 16, 0xa5);

    /* Split at each header byte, then supply everything in one call to hit the wide refill. */
    for (size_t split = 1; split <= header_bytes + 1; split++) {
        SCOPED_TRACE(split);
        const size_t first = split <= header_bytes ? split : bw.bytes.size();
        uint8_t out[8] = {};
        PREFIX3(stream) strm = {};
        ASSERT_EQ(PREFIX(inflateInit2)(&strm, -MAX_WBITS), Z_OK);
        strm.next_in = bw.bytes.data();
        strm.avail_in = (uint32_t)first;
        strm.next_out = out;
        strm.avail_out = sizeof(out);

        int err = PREFIX(inflate)(&strm, Z_TREES);
        EXPECT_EQ(err, Z_OK);
        if ((strm.data_type & 256) == 0) {
            strm.avail_in += (uint32_t)(bw.bytes.size() - first);
            err = PREFIX(inflate)(&strm, Z_TREES);
            EXPECT_EQ(err, Z_OK);
        }
        EXPECT_NE(strm.data_type & 256, 0);
        EXPECT_EQ(strm.data_type & 63, header_unused_bits);
        EXPECT_EQ(strm.total_in, header_bytes);
        EXPECT_EQ(strm.next_in, bw.bytes.data() + header_bytes);
        EXPECT_EQ(strm.total_out, 0U);

        strm.avail_in = (uint32_t)(bw.bytes.data() + bw.bytes.size() - strm.next_in);
        EXPECT_EQ(PREFIX(inflate)(&strm, Z_FINISH), Z_STREAM_END);
        EXPECT_EQ(strm.total_out, 1U);
        EXPECT_EQ(out[0], 6);
        EXPECT_EQ(strm.total_in, stream_bytes);
        EXPECT_EQ(strm.next_in, bw.bytes.data() + stream_bytes);
        EXPECT_EQ(strm.avail_in, bw.bytes.size() - stream_bytes);
        EXPECT_EQ(PREFIX(inflateEnd)(&strm), Z_OK);
    }
}

TEST(inflate, codelens_refill_rejects_invalid_repeats) {
#ifdef S390_DFLTCC_INFLATE
    GTEST_SKIP() << "DFLTCC can decode the block in hardware";
#endif
    for (bool overruns_lengths : {false, true}) {
        SCOPED_TRACE(overruns_lengths);
        bit_writer bw = repeat_header();
        if (overruns_lengths) {
            for (int rep = 0; rep < 2; rep++) {
                bw.put_code(7, 3); /* two runs of 138 zeros exceed the 258 slots */
                bw.put(127, 7);
            }
        } else {
            bw.put_code(2, 2);     /* symbol 16 with no previous length */
            bw.put(0, 2);
        }
        const size_t header_bytes = bw.bytes.size();
        bw.bytes.insert(bw.bytes.end(), 16, 0xa5);
        uint8_t out[8] = {};
        PREFIX3(stream) strm = {};
        ASSERT_EQ(PREFIX(inflateInit2)(&strm, -MAX_WBITS), Z_OK);
        strm.next_in = bw.bytes.data();
        strm.avail_in = (uint32_t)bw.bytes.size();
        strm.next_out = out;
        strm.avail_out = sizeof(out);
        EXPECT_EQ(PREFIX(inflate)(&strm, Z_NO_FLUSH), Z_DATA_ERROR);
        EXPECT_STREQ(strm.msg, "invalid bit length repeat");
        EXPECT_EQ(strm.total_out, 0U);
        EXPECT_LE(strm.total_in, header_bytes);
        EXPECT_EQ(PREFIX(inflateEnd)(&strm), Z_OK);
    }
}

/* Code lengths of 8 and 9 fill 129 bytes and leave no zero byte. A call that gets 8 or more of those bytes
   refills several at once, then reads the rest of its input one byte at a time. Each call's input is its
   own allocation, so a read past avail_in is a read past the buffer. */
TEST(inflate, codelens_refill_split_input) {
#ifdef S390_DFLTCC_INFLATE
    GTEST_SKIP() << "DFLTCC can decode the block in hardware";
#endif
    std::vector<uint8_t> litlen_lens(257, 8), dist_lens(2, 1);

    litlen_lens[255] = 9;
    litlen_lens[END_BLOCK] = 9;
    std::vector<uint8_t> compr = make_block(litlen_lens, dist_lens);

    for (size_t chunk = 1; chunk <= 24; chunk++) {
        SCOPED_TRACE(chunk);
        uint8_t out[8];
        PREFIX3(stream) strm = {};
        int err = Z_OK;
        ASSERT_EQ(PREFIX(inflateInit2)(&strm, -MAX_WBITS), Z_OK);
        strm.next_out = out;
        strm.avail_out = sizeof(out);

        while (err == Z_OK && strm.total_in < compr.size()) {
            const uint8_t *in = compr.data() + strm.total_in;
            std::vector<uint8_t> piece(in, in + MIN(chunk, compr.size() - strm.total_in));
            strm.next_in = piece.data();
            strm.avail_in = (uint32_t)piece.size();
            err = PREFIX(inflate)(&strm, Z_NO_FLUSH);
        }
        EXPECT_EQ(err, Z_STREAM_END) << (strm.msg ? strm.msg : "");
        EXPECT_EQ(strm.total_in, compr.size());
        EXPECT_EQ(strm.total_out, 0U);
        EXPECT_EQ(PREFIX(inflateEnd)(&strm), Z_OK);
    }
}
