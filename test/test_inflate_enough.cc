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
