/* test_gzio.cc - Test read/write of .gz files */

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
#include <vector>
#if !defined(_WIN32) && (!defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__))
#  include <chrono>
#  include <future>
#  include <unistd.h>
#endif

#include <gtest/gtest.h>

#include "test_shared.h"

#define TESTFILE "foo.gz"

TEST(gzip, readwrite) {
#ifdef NO_GZCOMPRESS
    fprintf(stderr, "NO_GZCOMPRESS -- gz* functions cannot compress\n");
    GTEST_SKIP();
#else
    uint8_t uncompr[128];
    uint32_t compr_len, uncompr_len = sizeof(uncompr);
    int64_t pos;
    gzFile file;
    int err;

    /* Write gz file with test data */
    file = PREFIX(gzopen)(TESTFILE, "wb");
    ASSERT_TRUE(file != NULL);
    /* Write hello, hello! using gzputs and gzprintf */
    PREFIX(gzputc)(file, 'h');
    EXPECT_EQ(PREFIX(gzputs)(file, "ello"), 4);
    EXPECT_EQ(PREFIX(gzprintf)(file, ", %s!", "hello"), 8);
    /* Write string null-teriminator using gzseek */
    EXPECT_GE(PREFIX(gzseek)(file, 1L, SEEK_CUR), 0);
    /* Write hello, hello! using gzfwrite using best compression level */
    EXPECT_EQ(PREFIX(gzsetparams)(file, Z_BEST_COMPRESSION, Z_DEFAULT_STRATEGY), Z_OK);
    EXPECT_NE(PREFIX(gzfwrite)(hello, hello_len, 1, file), 0UL);
    /* Flush compressed bytes to file */
    EXPECT_EQ(PREFIX(gzflush)(file, Z_SYNC_FLUSH), Z_OK);
    compr_len = (uint32_t)PREFIX(gzoffset)(file);
    EXPECT_GE(compr_len, 0UL);
    PREFIX(gzclose)(file);

    /* Open gz file we previously wrote */
    file = PREFIX(gzopen)(TESTFILE, "rb");
    ASSERT_TRUE(file != NULL);

    /* Read uncompressed data - hello, hello! string twice */
    strcpy((char*)uncompr, "garbages");
    EXPECT_EQ(PREFIX(gzread)(file, uncompr, (unsigned)uncompr_len), (int)(hello_len + hello_len));
    EXPECT_STREQ((char*)uncompr, hello);

    /* Check position at the end of the gz file */
    EXPECT_EQ(PREFIX(gzeof)(file), 1);

    /* Seek backwards mid-string and check char reading with gzgetc and gzungetc */
    pos = PREFIX(gzseek)(file, -22L, SEEK_CUR);
    EXPECT_EQ(pos, 6);
    EXPECT_EQ(PREFIX(gztell)(file), pos);
    EXPECT_EQ(PREFIX(gzgetc)(file), ' ');
    EXPECT_EQ(PREFIX(gzungetc)(' ', file), ' ');
    /* Read first hello, hello! string with gzgets */
    strcpy((char*)uncompr, "garbages");
    PREFIX(gzgets)(file, (char*)uncompr, (int)uncompr_len);
    EXPECT_EQ(strlen((char*)uncompr), 7UL); /* " hello!" */
    EXPECT_STREQ((char*)uncompr, hello + 6);

    /* Seek to second hello, hello! string */
    pos = PREFIX(gzseek)(file, 14L, SEEK_SET);
    EXPECT_EQ(pos, 14);
    EXPECT_EQ(PREFIX(gztell)(file), pos);

    /* Check position not at end of file */
    EXPECT_EQ(PREFIX(gzeof)(file), 0);
    /* Read first hello, hello! string with gzfread */
    strcpy((char*)uncompr, "garbages");
    PREFIX(gzfread)(uncompr, uncompr_len, 1, file);
    EXPECT_STREQ((const char *)uncompr, hello);

    pos = PREFIX(gzoffset)(file);
    EXPECT_GE(pos, 0);
    EXPECT_EQ(pos, (compr_len + 10));

    /* Trigger an error and clear it with gzclearerr */
    PREFIX(gzfread)(uncompr, (size_t)-1, (size_t)-1, file);
    PREFIX(gzerror)(file, &err);
    EXPECT_NE(err, 0);

    PREFIX(gzclearerr)(file);
    PREFIX(gzerror)(file, &err);
    EXPECT_EQ(err, 0);

    PREFIX(gzclose)(file);

    EXPECT_EQ(PREFIX(gzclose)(NULL), Z_STREAM_ERROR);
#endif
}

TEST(gzip, setparams_invalid_parameters) {
#ifdef NO_GZCOMPRESS
    fprintf(stderr, "NO_GZCOMPRESS -- gz* functions cannot compress\n");
    GTEST_SKIP();
#else
    gzFile file = PREFIX(gzopen)(TESTFILE, "wb");
    ASSERT_TRUE(file != NULL);
    EXPECT_EQ(PREFIX(gzsetparams)(file, Z_BEST_COMPRESSION + 1, Z_DEFAULT_STRATEGY), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(gzclose)(file), Z_OK);

    file = PREFIX(gzopen)(TESTFILE, "wb");
    ASSERT_TRUE(file != NULL);
    EXPECT_EQ(PREFIX(gzsetparams)(file, Z_DEFAULT_COMPRESSION, Z_FIXED + 1), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(gzclose)(file), Z_OK);

    file = PREFIX(gzopen)(TESTFILE, "wb");
    ASSERT_TRUE(file != NULL);
    EXPECT_EQ(PREFIX(gzwrite)(file, "x", 1), 1);
    EXPECT_EQ(PREFIX(gzsetparams)(file, Z_BEST_COMPRESSION + 1, Z_DEFAULT_STRATEGY), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(gzsetparams)(file, Z_DEFAULT_COMPRESSION, Z_FIXED + 1), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(gzclose)(file), Z_OK);
#endif
}

TEST(gzip, setparams_small_output_buffer) {
#ifdef NO_GZCOMPRESS
    fprintf(stderr, "NO_GZCOMPRESS -- gz* functions cannot compress\n");
    GTEST_SKIP();
#else
    std::vector<uint8_t> input(100000);
    std::vector<uint8_t> output(input.size());
    uint32_t random = 1;

    for (uint8_t &byte : input) {
        random = random * 1664525U + 1013904223U;
        byte = (uint8_t)(random >> 24);
    }

    gzFile file = PREFIX(gzopen)(TESTFILE, "wb1");
    ASSERT_TRUE(file != NULL);
    ASSERT_EQ(PREFIX(gzbuffer)(file, 9), 0);
    ASSERT_EQ(PREFIX(gzwrite)(file, input.data(), (unsigned)input.size()), (int)input.size());
    EXPECT_EQ(PREFIX(gzsetparams)(file, 9, Z_DEFAULT_STRATEGY), Z_OK);
    ASSERT_EQ(PREFIX(gzclose)(file), Z_OK);

    file = PREFIX(gzopen)(TESTFILE, "rb");
    ASSERT_TRUE(file != NULL);
    EXPECT_EQ(PREFIX(gzread)(file, output.data(), (unsigned)output.size()), (int)output.size());
    EXPECT_EQ(output, input);
    EXPECT_EQ(PREFIX(gzclose)(file), Z_OK);
#endif
}

#if !defined(_WIN32) && (!defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__))
/* A request larger than the configured buffer is read directly into the
 * user buffer, so gzread returns once the requested bytes have arrived
 * instead of waiting to fill the internal buffer from a blocking pipe
 * whose writer is still open. */
TEST(gzip, read_small_buffer_pipe) {
    int fds[2];
    ASSERT_EQ(pipe(fds), 0);

    std::vector<uint8_t> input(1001);
    std::vector<uint8_t> output(input.size());
    for (size_t i = 0; i < input.size(); i++)
        input[i] = (uint8_t)('a' + (i % 26));

    size_t sent = 0;
    while (sent < input.size()) {
        ssize_t written = write(fds[1], input.data() + sent, input.size() - sent);
        ASSERT_GT(written, 0);
        sent += (size_t)written;
    }

    gzFile file = PREFIX(gzdopen)(fds[0], "rb");
    ASSERT_TRUE(file != NULL);
    EXPECT_EQ(PREFIX(gzbuffer)(file, 8), 0);

    std::future<int> result = std::async(std::launch::async, [&]() {
        return PREFIX(gzread)(file, output.data(), (unsigned)output.size());
    });
    bool ready = result.wait_for(std::chrono::seconds(5)) == std::future_status::ready;
    EXPECT_TRUE(ready) << "gzread waited for bytes beyond the requested length";

    /* Closing the writer unblocks the read if it regressed, and provides
     * EOF for the close below. */
    close(fds[1]);
    EXPECT_EQ(result.get(), (int)input.size());
    EXPECT_EQ(output, input);
    EXPECT_EQ(PREFIX(gzclose)(file), Z_OK);
}
#endif

/* Bytes still buffered must precede a large transparent write. */
TEST(gzip, transparent_buffered_then_large) {
    const char *path = "test_gzio_writev.bin";
    std::vector<uint8_t> input(16 + 300000);
    for (size_t i = 0; i < input.size(); i++)
        input[i] = (uint8_t)(i % 251);

    gzFile file = PREFIX(gzopen)(path, "wbT");
    ASSERT_TRUE(file != NULL);
    EXPECT_EQ(PREFIX(gzwrite)(file, input.data(), 16), 16);
    EXPECT_EQ(PREFIX(gzwrite)(file, input.data() + 16, 300000), 300000);
    EXPECT_EQ(PREFIX(gztell)(file), (z_off_t)input.size());
    EXPECT_EQ(PREFIX(gzclose)(file), Z_OK);

    std::vector<uint8_t> output(input.size() + 1);
    file = PREFIX(gzopen)(path, "rb");
    ASSERT_TRUE(file != NULL);
    EXPECT_EQ(PREFIX(gzread)(file, output.data(), (unsigned)output.size()), (int)input.size());
    output.resize(input.size());
    EXPECT_EQ(output, input);
    EXPECT_EQ(PREFIX(gzclose)(file), Z_OK);
    remove(path);
}
