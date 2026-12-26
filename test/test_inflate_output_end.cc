/* test_inflate_output_end.cc - Test that inflate() never writes past the end of the output buffer */

#include "zbuild.h"
#ifdef ZLIB_COMPAT
#  include "zlib.h"
#else
#  include "zlib-ng.h"
#endif

#include <string.h>

#include <algorithm>
#include <vector>

#include <gtest/gtest.h>

/* Long matches whose source starts in the window and ends in the output buffer */
TEST(inflate, output_end) {
    static const size_t guard_size = 64;
    std::vector<uint8_t> src;
    uint32_t seed = 1;
    while (src.size() < 100000) {
        seed = seed * 1103515245 + 12345;
        size_t len = 3 + (seed >> 16) % 400;
        size_t dist = 1 + (seed >> 8) % 700;
        if (dist > src.size() || (seed >> 28) == 0) {
            src.push_back((uint8_t)(seed >> 20));
            continue;
        }
        for (size_t i = 0; i < len; i++)
            src.push_back(src[src.size() - dist]);
    }

    z_uintmax_t comp_len = PREFIX(compressBound)((z_uintmax_t)src.size());
    std::vector<uint8_t> comp(comp_len);
    ASSERT_EQ(PREFIX(compress2)(comp.data(), &comp_len, src.data(), (z_uintmax_t)src.size(), 9), Z_OK);

    for (uint32_t size = 1; size <= 600; size++) {
        SCOPED_TRACE(size);
        PREFIX3(stream) strm;
        memset(&strm, 0, sizeof(strm));
        ASSERT_EQ(PREFIX(inflateInit)(&strm), Z_OK);
        strm.next_in = comp.data();
        strm.avail_in = (uint32_t)comp_len;

        std::vector<uint8_t> out(size + guard_size);
        size_t pos = 0;
        bool data_ok = true, guard_ok = true;
        int err = Z_OK;
        while (err == Z_OK && data_ok && guard_ok) {
            std::fill(out.begin(), out.end(), (uint8_t)0x5a);
            strm.next_out = out.data();
            strm.avail_out = size;
            err = PREFIX(inflate)(&strm, Z_NO_FLUSH);
            size_t have = size - strm.avail_out;
            data_ok = have <= src.size() - pos && memcmp(out.data(), src.data() + pos, have) == 0;
            guard_ok = std::count(out.begin() + size, out.end(), (uint8_t)0x5a) == (ptrdiff_t)guard_size;
            pos += have;
        }
        EXPECT_EQ(err, Z_STREAM_END);
        EXPECT_EQ(pos, src.size());
        EXPECT_TRUE(data_ok);
        EXPECT_TRUE(guard_ok);
        PREFIX(inflateEnd)(&strm);
    }
}
