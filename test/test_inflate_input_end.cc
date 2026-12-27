/* test_inflate_input_end.cc - Test that inflate() stops at the end of short input pieces */

#include "zbuild.h"
#ifdef ZLIB_COMPAT
#  include "zlib.h"
#else
#  include "zlib-ng.h"
#endif

#include <string.h>

#include <vector>

#include <gtest/gtest.h>

/* After a first piece that lets inflate() use its fastest loop, every piece ends inside other data */
TEST(inflate, input_end) {
    static const char words[][12] = {"alpha ", "beta ", "gamma, ", "delta ", "epsilon ", "zeta. ", "eta ", "theta\n"};
    std::vector<uint8_t> src;
    uint32_t seed = 1;
    while (src.size() < 200000) {
        seed = seed * 1103515245 + 12345;
        const char *word = words[(seed >> 16) & 7];
        src.insert(src.end(), word, word + strlen(word));
        if ((seed >> 20) % 3 == 0)
            src.push_back((uint8_t)('a' + (seed >> 24) % 26));
    }

    z_uintmax_t comp_len = PREFIX(compressBound)((z_uintmax_t)src.size());
    std::vector<uint8_t> comp(comp_len);
    ASSERT_EQ(PREFIX(compress2)(comp.data(), &comp_len, src.data(), (z_uintmax_t)src.size(), 9), Z_OK);
    ASSERT_GT(comp_len, 8192U);

    for (uint32_t piece = 1; piece <= 40; piece++) {
        SCOPED_TRACE(piece);
        PREFIX3(stream) strm;
        memset(&strm, 0, sizeof(strm));
        ASSERT_EQ(PREFIX(inflateInit)(&strm), Z_OK);

        std::vector<uint8_t> out(src.size());
        strm.next_out = out.data();
        strm.avail_out = (uint32_t)out.size();
        size_t pos = 0;
        int err = Z_OK;
        while (err == Z_OK && pos < comp_len) {
            size_t len = pos == 0 ? 4096 : piece;
            if (len > comp_len - pos)
                len = comp_len - pos;
            std::vector<uint8_t> in(len + 64, 0x5a);
            memcpy(in.data(), comp.data() + pos, len);
            strm.next_in = in.data();
            strm.avail_in = (uint32_t)len;
            err = PREFIX(inflate)(&strm, Z_NO_FLUSH);
            EXPECT_EQ(strm.avail_in, 0U);
            pos += len;
        }
        EXPECT_EQ(err, Z_STREAM_END);
        EXPECT_EQ(strm.total_out, src.size());
        EXPECT_TRUE(out == src);
        PREFIX(inflateEnd)(&strm);
    }
}
