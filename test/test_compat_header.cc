/* Test the zlib 1.3.2 size_t aliases against the native zlib-ng library. */

#include <vector>
#include <gtest/gtest.h>

#include "zlib-ng-compat.h"

TEST(compat_header, compress_z_round_trip) {
    const std::vector<uint8_t> input = {0, 1, 2, 0, 3};
    std::vector<uint8_t> compressed(compressBound_z(input.size()));
    std::vector<uint8_t> output(input.size() + 1);
    z_size_t compressed_len = compressed.size();
    z_size_t output_len = output.size();

    ASSERT_EQ(compress_z(compressed.data(), &compressed_len, input.data(), input.size()), Z_OK);
    EXPECT_EQ(uncompress_z(output.data(), &output_len, compressed.data(), compressed_len), Z_OK);
    EXPECT_EQ(output_len, input.size());
    output.resize(input.size());
    EXPECT_EQ(output, input);
}
