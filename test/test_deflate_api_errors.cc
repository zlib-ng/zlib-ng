/* test_deflate_api_errors.cc - Verify that the deflate-family API functions reject invalid parameters */

#include "zbuild.h"
#ifdef ZLIB_COMPAT
#  include "zlib.h"
#else
#  include "zlib-ng.h"
#endif

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include <gtest/gtest.h>

#include "test_data_p.h"

/* A zeroed stream stands in for an uninitialized (or already ended) stream. */
static PREFIX3(stream) zeroed_stream(void) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    return strm;
}

/* Initialize a zlib-wrapped stream with the given window size. The stream is zeroed first, as callers must. */
static int32_t init_deflate(PREFIX3(stream) *strm, int32_t window_bits) {
    memset(strm, 0, sizeof(*strm));
    return PREFIX(deflateInit2)(strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, window_bits, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY);
}

/* Initialize a gzip-wrapped stream (windowBits > MAX_WBITS selects the gzip wrapper). */
static int32_t init_gzip(PREFIX3(stream) *strm) {
    memset(strm, 0, sizeof(*strm));
    return PREFIX(deflateInit2)(strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS + 16, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY);
}

/* Feed a little input so the stream leaves INIT_STATE and becomes BUSY. */
static int32_t start_compression(PREFIX3(stream) *strm) {
    uint8_t output[256];
    strm->next_in = (z_const unsigned char *)"hello, world";
    strm->avail_in = 12;
    strm->next_out = output;
    strm->avail_out = (unsigned int)sizeof(output);
    return PREFIX(deflate)(strm, Z_NO_FLUSH);
}

/* ========================================================================== */
/* zng_compress                                                               */
/* ========================================================================== */

/* compress() with a NULL destLen pointer:
 * - in native mode the call is rejected with Z_STREAM_ERROR;
 * - in compat mode a NULL destLen is treated as a zero-byte buffer, so the
 *   call runs out of output space and returns Z_BUF_ERROR;
 * - the caller's output length is left untouched either way. */
TEST(deflate_api_errors, compress_null_dest_len) {
    uint8_t output[64];
    z_uintmax_t output_length = sizeof(output);
#ifdef ZLIB_COMPAT
    /* The compat wrapper treats a NULL destLen as a zero-byte buffer. */
    EXPECT_EQ(PREFIX(compress)(output, NULL, (const uint8_t *)"hello", 5), Z_BUF_ERROR);
#else
    EXPECT_EQ(PREFIX(compress)(output, NULL, (const uint8_t *)"hello", 5), Z_STREAM_ERROR);
#endif
    EXPECT_EQ(output_length, sizeof(output));
}

/* zng_compress with a NULL source and a non-zero sourceLen:
 * - rejected with Z_STREAM_ERROR;
 * - the error path does not touch destLen. */
TEST(deflate_api_errors, compress_null_source_with_length) {
    uint8_t output[64];
    z_uintmax_t output_length = sizeof(output);
    EXPECT_EQ(PREFIX(compress)(output, &output_length, NULL, 5), Z_STREAM_ERROR);
    EXPECT_EQ(output_length, sizeof(output));
}

/* zng_compress with a NULL output buffer and a non-zero destLen:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, compress_null_output_with_length) {
    z_uintmax_t output_length = 64;
    EXPECT_EQ(PREFIX(compress)(NULL, &output_length, (const uint8_t *)"hello", 5), Z_STREAM_ERROR);
}

/* zng_compress with a zero-length source:
 * - a NULL source is legal when sourceLen is 0, the one case the
 *   validation allows;
 * - the empty stream compresses successfully (Z_OK). */
TEST(deflate_api_errors, compress_empty_source) {
    uint8_t output[64];
    z_uintmax_t output_length = sizeof(output);
    EXPECT_EQ(PREFIX(compress)(output, &output_length, NULL, 0), Z_OK);
}

/* ========================================================================== */
/* zng_compress2                                                              */
/* ========================================================================== */

/* compress2() with a NULL destLen pointer:
 * - in native mode the call is rejected with Z_STREAM_ERROR;
 * - in compat mode a NULL destLen is treated as a zero-byte buffer, so the
 *   call runs out of output space and returns Z_BUF_ERROR. */
TEST(deflate_api_errors, compress2_null_dest_len) {
    uint8_t output[64];
#ifdef ZLIB_COMPAT
    /* The compat wrapper treats a NULL destLen as a zero-byte buffer. */
    EXPECT_EQ(PREFIX(compress2)(output, NULL, (const uint8_t *)"hello", 5, Z_DEFAULT_COMPRESSION), Z_BUF_ERROR);
#else
    EXPECT_EQ(PREFIX(compress2)(output, NULL, (const uint8_t *)"hello", 5, Z_DEFAULT_COMPRESSION), Z_STREAM_ERROR);
#endif
}

/* zng_compress2 with a NULL source and a non-zero sourceLen:
 * - rejected with Z_STREAM_ERROR;
 * - the error path does not touch destLen. */
TEST(deflate_api_errors, compress2_null_source_with_length) {
    uint8_t output[64];
    z_uintmax_t output_length = sizeof(output);
    EXPECT_EQ(PREFIX(compress2)(output, &output_length, NULL, 5, Z_DEFAULT_COMPRESSION), Z_STREAM_ERROR);
    EXPECT_EQ(output_length, sizeof(output));
}

/* zng_compress2 with a NULL output buffer and a non-zero destLen:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, compress2_null_output_with_length) {
    z_uintmax_t output_length = 64;
    EXPECT_EQ(PREFIX(compress2)(NULL, &output_length, (const uint8_t *)"hello", 5, Z_DEFAULT_COMPRESSION), Z_STREAM_ERROR);
}

/* zng_compress2 with out-of-range compression levels:
 * - level -2, below the valid range, is rejected with Z_STREAM_ERROR;
 * - level 10, above the valid range, is rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, compress2_invalid_level) {
    uint8_t output[64];
    z_uintmax_t output_length = sizeof(output);
    EXPECT_EQ(PREFIX(compress2)(output, &output_length, (const uint8_t *)"hello", 5, -2), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(compress2)(output, &output_length, (const uint8_t *)"hello", 5, 10), Z_STREAM_ERROR);
}

/* zng_compress2 whose output buffer cannot hold the compressed data:
 * - 64 bytes of input do not fit in a 4-byte buffer -> Z_BUF_ERROR. */
TEST(deflate_api_errors, compress2_small_output) {
    uint8_t input[64];
    uint8_t output[4];
    z_uintmax_t output_length = sizeof(output);
    memset(input, 'a', sizeof(input));
    EXPECT_EQ(PREFIX(compress2)(output, &output_length, input, sizeof(input), Z_DEFAULT_COMPRESSION), Z_BUF_ERROR);
}

/* zng_compress2 with an empty source: even an empty stream must emit its
 * wrapper header, block, and checksum, so the buffer must hold that framing:
 * - a 4-byte buffer is too small -> Z_BUF_ERROR;
 * - a compressBound(0)-sized buffer is always sufficient -> Z_OK. */
TEST(deflate_api_errors, compress2_empty_source_small_output) {
    uint8_t output[64];
    z_uintmax_t output_length = 4; /* too small for the empty stream's framing */
    EXPECT_EQ(PREFIX(compress2)(output, &output_length, (const uint8_t *)"", 0, Z_DEFAULT_COMPRESSION), Z_BUF_ERROR);
    output_length = PREFIX(compressBound)(0);
    EXPECT_EQ(PREFIX(compress2)(output, &output_length, (const uint8_t *)"", 0, Z_DEFAULT_COMPRESSION), Z_OK);
}

/* ========================================================================== */
/* zng_compressBound                                                          */
/* ========================================================================== */

/* zng_compressBound sanity check across source sizes (0 to 65536):
 * - the bound is always at least as large as the source. */
TEST(deflate_api_errors, compress_bound_sanity) {
    z_uintmax_t source_sizes[] = { 0, 1, 8, 64, 1024, 65536 };
    for (size_t index = 0; index < sizeof(source_sizes) / sizeof(source_sizes[0]); index++) {
        EXPECT_GE(PREFIX(compressBound)(source_sizes[index]), source_sizes[index]);
    }
}

/* zng_compressBound with the largest length its parameter can hold:
 * - callers size their output buffer from the result, so the bound must not
 *   wrap around to a small value; it saturates at the maximum instead;
 * - half of that maximum cannot saturate, so the arithmetic is exercised and
 *   the bound still has to stay at or above the source length.
 * The widest value differs per build: the compat signature takes an unsigned
 * long, the native one a size_t. */
TEST(deflate_api_errors, compress_bound_saturates_for_huge_source) {
#ifdef ZLIB_COMPAT
    const unsigned long huge = ULONG_MAX;
#else
    const size_t huge = (size_t)-1;
#endif
    EXPECT_GE((z_uintmax_t)PREFIX(compressBound)(huge), (z_uintmax_t)huge);

    const z_uintmax_t half = (z_uintmax_t)huge / 2;
    EXPECT_GE((z_uintmax_t)PREFIX(compressBound)(half), half);
}

/* ========================================================================== */
/* zng_deflate                                                                */
/* ========================================================================== */

/* zng_deflate on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_null_stream) {
    EXPECT_EQ(PREFIX(deflate)(NULL, Z_NO_FLUSH), Z_STREAM_ERROR);
}

/* zng_deflate on a zeroed (uninitialized) stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_STREAM_ERROR);
}

/* zng_deflate with out-of-range flush values on an initialized stream:
 * - flush -1, below Z_NO_FLUSH, is rejected with Z_STREAM_ERROR;
 * - flush Z_BLOCK + 1, above the maximum, is rejected with Z_STREAM_ERROR;
 * - a writable output buffer with space is provided, so the rejection can
 *   only come from the flush-range validation itself (a NULL next_out would
 *   be rejected independently);
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_flush_out_of_range) {
    PREFIX3(stream) strm;
    uint8_t output[64];
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    strm.next_out = output;
    strm.avail_out = sizeof(output);
    EXPECT_EQ(PREFIX(deflate)(&strm, -1), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_BLOCK + 1), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflate with space but no output buffer (next_out NULL, avail_out > 0):
 * - rejected with Z_STREAM_ERROR;
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_missing_output_buffer) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    strm.next_out = NULL;
    strm.avail_out = 64;
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflate with pending input but no input buffer (next_in NULL, avail_in > 0):
 * - rejected with Z_STREAM_ERROR;
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_input_without_buffer) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    strm.next_in = NULL;
    strm.avail_in = 12;
    strm.next_out = (uint8_t *)"";
    strm.avail_out = 64;
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflate with zero output space on an initialized stream:
 * - reported as Z_BUF_ERROR (a buffer problem, not a state error);
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_zero_output_space) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    strm.next_out = (uint8_t *)"";
    strm.avail_out = 0;
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_BUF_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* ========================================================================== */
/* zng_deflateBound                                                           */
/* ========================================================================== */

/* zng_deflateBound on broken streams must fall back to the conservative
 * bound instead of crashing:
 * - a NULL stream yields a bound of at least sourceLen;
 * - a zeroed (uninitialized) stream does the same. */
TEST(deflate_api_errors, deflate_bound_null_stream) {
    EXPECT_GE(PREFIX(deflateBound)(NULL, 1024), 1024UL);
    PREFIX3(stream) strm = zeroed_stream();
    EXPECT_GE(PREFIX(deflateBound)(&strm, 1024), 1024UL);
}

/* zng_deflateBound with very large source lengths:
 * - a broken stream falls back to the conservative bound, which must saturate
 *   at the maximum instead of wrapping to a small value that a caller would go
 *   on to allocate;
 * - the size_t variant returns exactly the maximum for the maximum length;
 * - on a live stream the computed bound stays at or above the requested length
 *   for both the size_t and the unsigned long entry points. */
TEST(deflate_api_errors, deflate_bound_huge_source) {
    EXPECT_GE(PREFIX(deflateBound)(NULL, ULONG_MAX), ULONG_MAX);
    EXPECT_EQ(PREFIX(deflateBound_z)(NULL, (size_t)-1), (size_t)-1);

    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    const size_t half = (size_t)-1 / 2;
    EXPECT_GE(PREFIX(deflateBound_z)(&strm, half), half);
    EXPECT_GE(PREFIX(deflateBound)(&strm, ULONG_MAX), ULONG_MAX);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* ========================================================================== */
/* zng_deflateCopy                                                            */
/* ========================================================================== */

/* zng_deflateCopy with a NULL destination:
 * - rejected with Z_STREAM_ERROR;
 * - the source stream is unaffected and ends cleanly. */
TEST(deflate_api_errors, deflate_copy_null_dest) {
    PREFIX3(stream) source;
    ASSERT_EQ(init_deflate(&source, MAX_WBITS), Z_OK);
    EXPECT_EQ(PREFIX(deflateCopy)(NULL, &source), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&source), Z_OK);
}

/* zng_deflateCopy with a NULL source:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_copy_null_source) {
    PREFIX3(stream) dest;
    memset(&dest, 0, sizeof(dest));
    EXPECT_EQ(PREFIX(deflateCopy)(&dest, NULL), Z_STREAM_ERROR);
}

/* zng_deflateCopy from a zeroed (uninitialized) source:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_copy_uninitialized_source) {
    PREFIX3(stream) dest;
    PREFIX3(stream) source = zeroed_stream();
    memset(&dest, 0, sizeof(dest));
    EXPECT_EQ(PREFIX(deflateCopy)(&dest, &source), Z_STREAM_ERROR);
}

/* ========================================================================== */
/* zng_deflateEnd                                                             */
/* ========================================================================== */

/* zng_deflateEnd on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_end_null_stream) {
    EXPECT_EQ(PREFIX(deflateEnd)(NULL), Z_STREAM_ERROR);
}

/* zng_deflateEnd on a zeroed (uninitialized) stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_end_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_STREAM_ERROR);
}

/* zng_deflateEnd called twice on the same stream:
 * - the first end succeeds;
 * - the second fails with Z_STREAM_ERROR, as the state is already gone. */
TEST(deflate_api_errors, deflate_end_twice) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_STREAM_ERROR);
}

/* zng_deflateEnd on a stream that is still mid-compression:
 * - rejected with Z_DATA_ERROR, as in upstream zlib. */
TEST(deflate_api_errors, deflate_end_mid_stream) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    ASSERT_EQ(start_compression(&strm), Z_OK);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_DATA_ERROR);
}

/* ========================================================================== */
/* zng_deflateGetDictionary                                                   */
/* ========================================================================== */

/* zng_deflateGetDictionary on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_get_dictionary_null_stream) {
    uint32_t dict_length = 0;
    EXPECT_EQ(PREFIX(deflateGetDictionary)(NULL, NULL, &dict_length), Z_STREAM_ERROR);
}

/* zng_deflateGetDictionary on a zeroed (uninitialized) stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_get_dictionary_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    uint32_t dict_length = 0;
    EXPECT_EQ(PREFIX(deflateGetDictionary)(&strm, NULL, &dict_length), Z_STREAM_ERROR);
}

/* zng_deflateGetDictionary with NULL out-params on an initialized stream:
 * - both out-params NULL is legal -> Z_OK;
 * - a NULL dictionary with a live length is legal -> Z_OK, reporting the
 *   (empty) dictionary as 0 bytes. */
TEST(deflate_api_errors, deflate_get_dictionary_null_out_params) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    EXPECT_EQ(PREFIX(deflateGetDictionary)(&strm, NULL, NULL), Z_OK);
    uint32_t dict_length = 123;
    EXPECT_EQ(PREFIX(deflateGetDictionary)(&strm, NULL, &dict_length), Z_OK);
    EXPECT_EQ(dict_length, 0U);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* ========================================================================== */
/* zng_deflateGetParams (native API only)                                     */
/* ========================================================================== */

#ifndef ZLIB_COMPAT

/* zng_deflateGetParams on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_get_params_null_stream) {
    int32_t value = 0;
    zng_deflate_param_value params[1];
    memset(params, 0, sizeof(params));
    params[0].param = Z_DEFLATE_LEVEL;
    params[0].buf = &value;
    params[0].size = sizeof(value);
    EXPECT_EQ(zng_deflateGetParams(NULL, params, 1), Z_STREAM_ERROR);
}

/* zng_deflateGetParams on a zeroed (uninitialized) stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_get_params_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    int32_t value = 0;
    zng_deflate_param_value params[1];
    memset(params, 0, sizeof(params));
    params[0].param = Z_DEFLATE_LEVEL;
    params[0].buf = &value;
    params[0].size = sizeof(value);
    EXPECT_EQ(zng_deflateGetParams(&strm, params, 1), Z_STREAM_ERROR);
}

/* zng_deflateGetParams with a NULL params array but count > 0:
 * - rejected with Z_BUF_ERROR (the documented buffer-problem code) instead
 *   of dereferencing the NULL array;
 * - a NULL array is accepted when the count is zero (Z_OK);
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_get_params_null_params) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    EXPECT_EQ(zng_deflateGetParams(&strm, NULL, 1), Z_BUF_ERROR);
    /* A NULL array is fine when there are no parameters to process. */
    EXPECT_EQ(zng_deflateGetParams(&strm, NULL, 0), Z_OK);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateGetParams with a value buffer too small for the parameter:
 * - the call reports Z_BUF_ERROR;
 * - the per-parameter status carries Z_BUF_ERROR as well. */
TEST(deflate_api_errors, deflate_get_params_buffer_too_small) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    int32_t value = 0;
    zng_deflate_param_value params[1];
    memset(params, 0, sizeof(params));
    params[0].param = Z_DEFLATE_LEVEL;
    params[0].buf = &value;
    params[0].size = 1; /* too small for an int */
    EXPECT_EQ(zng_deflateGetParams(&strm, params, 1), Z_BUF_ERROR);
    EXPECT_EQ(params[0].status, Z_BUF_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateGetParams with a NULL value buffer but an adequate size:
 * - reported as Z_BUF_ERROR, both as the return value and in the
 *   per-parameter status, instead of writing the value through NULL;
 * - entries with a usable buffer are still written, so one bad entry does not
 *   suppress the others (the second parameter receives the strategy);
 * - the stream is unaffected and ends cleanly. */
TEST(deflate_api_errors, deflate_get_params_null_buf) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    int32_t level = -1;
    int32_t strategy = -1;
    zng_deflate_param_value params[2];
    memset(params, 0, sizeof(params));
    params[0].param = Z_DEFLATE_LEVEL;
    params[0].buf = NULL; /* adequate size, no buffer to write to */
    params[0].size = sizeof(int32_t);
    params[1].param = Z_DEFLATE_STRATEGY;
    params[1].buf = &strategy;
    params[1].size = sizeof(strategy);
    EXPECT_EQ(zng_deflateGetParams(&strm, params, 2), Z_BUF_ERROR);
    EXPECT_EQ(params[0].status, Z_BUF_ERROR);
    EXPECT_EQ(params[1].status, Z_OK);
    EXPECT_EQ(strategy, Z_DEFAULT_STRATEGY);
    EXPECT_EQ(level, -1);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateGetParams with an unknown parameter id:
 * - rejected with Z_VERSION_ERROR, the code the API uses for unsupported
 *   parameters. */
TEST(deflate_api_errors, deflate_get_params_unknown_param) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    int32_t value = 0;
    zng_deflate_param_value params[1];
    memset(params, 0, sizeof(params));
    params[0].param = (zng_deflate_param)(Z_DEFLATE_REPRODUCIBLE + 1);
    params[0].buf = &value;
    params[0].size = sizeof(value);
    EXPECT_EQ(zng_deflateGetParams(&strm, params, 1), Z_VERSION_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

#endif /* ZLIB_COMPAT */

/* ========================================================================== */
/* zng_deflateInit / zng_deflateInit_                                         */
/* ========================================================================== */

/* zng_deflateInit on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_init_null_stream) {
    EXPECT_EQ(PREFIX(deflateInit)(NULL, Z_DEFAULT_COMPRESSION), Z_STREAM_ERROR);
}

/* zng_deflateInit with out-of-range compression levels:
 * - level -2 is rejected with Z_STREAM_ERROR;
 * - level 10 is rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_init_level_out_of_range) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(deflateInit)(&strm, -2), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateInit)(&strm, 10), Z_STREAM_ERROR);
}

#ifdef ZLIB_COMPAT
/* zng_deflateInit_ (compat-only versioned entry point) with bad version
 * arguments:
 * - a NULL version string is rejected with Z_VERSION_ERROR;
 * - a wrong stream size is rejected with Z_VERSION_ERROR, before any
 *   allocation happens. */
TEST(deflate_api_errors, deflate_init_versioned_bad_args) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    /* NULL version and wrong stream size are both rejected before any allocation. */
    EXPECT_EQ(PREFIX(deflateInit_)(&strm, Z_DEFAULT_COMPRESSION, NULL, (int32_t)sizeof(strm)), Z_VERSION_ERROR);
    EXPECT_EQ(PREFIX(deflateInit_)(&strm, Z_DEFAULT_COMPRESSION, ZLIB_VERSION, 12), Z_VERSION_ERROR);
}
#endif /* ZLIB_COMPAT */

/* ========================================================================== */
/* zng_deflateInit2 / zng_deflateInit2_                                       */
/* ========================================================================== */

/* zng_deflateInit2 on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_init2_null_stream) {
    EXPECT_EQ(PREFIX(deflateInit2)(NULL, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY),
              Z_STREAM_ERROR);
}

/* zng_deflateInit2 with out-of-range compression levels:
 * - level -2 is rejected with Z_STREAM_ERROR;
 * - level 10 is rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_init2_level_out_of_range) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, -2, Z_DEFLATED, MAX_WBITS, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, 10, Z_DEFLATED, MAX_WBITS, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY), Z_STREAM_ERROR);
}

/* zng_deflateInit2 with an unsupported compression method:
 * - Z_DEFLATED + 1 is rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_init2_bad_method) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED + 1, MAX_WBITS, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY),
              Z_STREAM_ERROR);
}

/* zng_deflateInit2 with out-of-range windowBits:
 * - a raw window larger than MAX_WBITS (-MAX_WBITS - 1) is rejected;
 * - a zlib-wrapped window below MIN_WBITS (MIN_WBITS - 1) is rejected;
 * - an 8-bit window is only allowed with the zlib wrapper, so its raw
 *   form (-MIN_WBITS) is rejected;
 * - a gzip window below MIN_WBITS + 16 (MAX_WBITS + 1) is rejected;
 * - a gzip window above MAX_WBITS + 16 (MAX_WBITS + 16 + 1) is rejected. */
TEST(deflate_api_errors, deflate_init2_window_bits_out_of_range) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    /* Raw windows below MIN_WBITS, the 16-bit gzip window, and out-of-range gzip sizes. */
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS - 1, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY),
              Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MIN_WBITS - 1, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY),
              Z_STREAM_ERROR);
    /* windowBits == 8 is only allowed with the zlib wrapper. */
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MIN_WBITS, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY),
              Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS + 1, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY),
              Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS + 16 + 1, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY),
              Z_STREAM_ERROR);
}

/* zng_deflateInit2 with out-of-range memory levels:
 * - memLevel 0 is rejected with Z_STREAM_ERROR;
 * - memLevel MAX_MEM_LEVEL + 1 is rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_init2_mem_level_out_of_range) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS, 0, Z_DEFAULT_STRATEGY), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS, MAX_MEM_LEVEL + 1, Z_DEFAULT_STRATEGY),
              Z_STREAM_ERROR);
}

/* zng_deflateInit2 with out-of-range strategies:
 * - strategy -1 is rejected with Z_STREAM_ERROR;
 * - strategy Z_FIXED + 1 is rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_init2_strategy_out_of_range) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS, MAX_MEM_LEVEL, -1), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS, MAX_MEM_LEVEL, Z_FIXED + 1), Z_STREAM_ERROR);
}

#ifdef ZLIB_COMPAT
/* zng_deflateInit2_ (compat-only versioned entry point) with a NULL
 * version string:
 * - rejected with Z_VERSION_ERROR before any allocation happens. */
TEST(deflate_api_errors, deflate_init2_versioned_bad_args) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(deflateInit2_)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY,
                                    NULL, (int32_t)sizeof(strm)),
              Z_VERSION_ERROR);
}

/* The versioned entry points compare only the leading character of the version
 * string plus the stream size, exactly as upstream zlib does:
 * - a version whose first character differs from the library's is rejected with
 *   Z_VERSION_ERROR by both zng_deflateInit_ and zng_deflateInit2_;
 * - any other string is accepted on its own merit, so "1.0.0" passes while the
 *   stream size stays correct, which is the documented compatibility rule
 *   rather than a bug;
 * - the library's own version with the right size is accepted and yields a
 *   usable stream.
 * This is compat-only: the native API has no versioned entry points. */
TEST(deflate_api_errors, deflate_init_versioned_first_character_only) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(deflateInit_)(&strm, Z_DEFAULT_COMPRESSION, "2.0.0", (int32_t)sizeof(strm)), Z_VERSION_ERROR);

    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(deflateInit2_)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS, MAX_MEM_LEVEL,
                                    Z_DEFAULT_STRATEGY, "2.0.0", (int32_t)sizeof(strm)), Z_VERSION_ERROR);

    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(deflateInit_)(&strm, Z_DEFAULT_COMPRESSION, "1.0.0", (int32_t)sizeof(strm)), Z_OK);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);

    memset(&strm, 0, sizeof(strm));
    EXPECT_EQ(PREFIX(deflateInit_)(&strm, Z_DEFAULT_COMPRESSION, ZLIB_VERSION, (int32_t)sizeof(strm)), Z_OK);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}
#endif /* ZLIB_COMPAT */

/* ========================================================================== */
/* zng_deflateParams                                                          */
/* ========================================================================== */

/* zng_deflateParams on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_params_null_stream) {
    EXPECT_EQ(PREFIX(deflateParams)(NULL, Z_DEFAULT_COMPRESSION, Z_DEFAULT_STRATEGY), Z_STREAM_ERROR);
}

/* zng_deflateParams on a zeroed (uninitialized) stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_params_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    EXPECT_EQ(PREFIX(deflateParams)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFAULT_STRATEGY), Z_STREAM_ERROR);
}

/* zng_deflateParams with out-of-range values on an initialized stream:
 * - level -2 is rejected with Z_STREAM_ERROR;
 * - level 10 is rejected with Z_STREAM_ERROR;
 * - strategy -1 is rejected with Z_STREAM_ERROR;
 * - strategy Z_FIXED + 1 is rejected with Z_STREAM_ERROR;
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_params_out_of_range) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    EXPECT_EQ(PREFIX(deflateParams)(&strm, -2, Z_DEFAULT_STRATEGY), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateParams)(&strm, 10, Z_DEFAULT_STRATEGY), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateParams)(&strm, Z_DEFAULT_COMPRESSION, -1), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateParams)(&strm, Z_DEFAULT_COMPRESSION, Z_FIXED + 1), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* ========================================================================== */
/* zng_deflatePending                                                         */
/* ========================================================================== */

/* zng_deflatePending on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_pending_null_stream) {
    uint32_t pending = 0;
    int32_t bits = 0;
    EXPECT_EQ(PREFIX(deflatePending)(NULL, &pending, &bits), Z_STREAM_ERROR);
}

/* zng_deflatePending on a zeroed (uninitialized) stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_pending_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    uint32_t pending = 0;
    int32_t bits = 0;
    EXPECT_EQ(PREFIX(deflatePending)(&strm, &pending, &bits), Z_STREAM_ERROR);
}

/* zng_deflatePending with NULL out-params on an initialized stream:
 * - each combination of NULL pending/bits out-params is legal -> Z_OK;
 * - the stream ends cleanly. */
TEST(deflate_api_errors, deflate_pending_null_out_params) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    uint32_t pending = 0;
    int32_t bits = 0;
    EXPECT_EQ(PREFIX(deflatePending)(&strm, NULL, &bits), Z_OK);
    EXPECT_EQ(PREFIX(deflatePending)(&strm, &pending, NULL), Z_OK);
    EXPECT_EQ(PREFIX(deflatePending)(&strm, NULL, NULL), Z_OK);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* ========================================================================== */
/* zng_deflatePrime                                                           */
/* ========================================================================== */

/* zng_deflatePrime on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_prime_null_stream) {
    EXPECT_EQ(PREFIX(deflatePrime)(NULL, 8, 0xff), Z_STREAM_ERROR);
}

/* zng_deflatePrime on a zeroed (uninitialized) stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_prime_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    EXPECT_EQ(PREFIX(deflatePrime)(&strm, 8, 0xff), Z_STREAM_ERROR);
}

/* zng_deflatePrime with out-of-range bit counts on an initialized stream:
 * - bits -1 is rejected with Z_BUF_ERROR;
 * - bits 65, above the bit buffer capacity, is rejected with Z_BUF_ERROR;
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_prime_bits_out_of_range) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    EXPECT_EQ(PREFIX(deflatePrime)(&strm, -1, 0xff), Z_BUF_ERROR);
    EXPECT_EQ(PREFIX(deflatePrime)(&strm, 65, 0xff), Z_BUF_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflatePrime accepts bit counts up to the width of its 64-bit bit buffer,
 * which is wider than upstream zlib's 16-bit limit:
 * - 0, 1, 8, 16 and 64 bits are all accepted with Z_OK on a fresh stream;
 * - each stream still ends cleanly.
 * Pinning the accepted range makes any future narrowing of it visible rather
 * than silent. */
TEST(deflate_api_errors, deflate_prime_bits_accepted_range) {
    const int32_t bit_counts[] = { 0, 1, 8, 16, 64 };
    for (size_t index = 0; index < sizeof(bit_counts) / sizeof(bit_counts[0]); index++) {
        PREFIX3(stream) strm;
        ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
        EXPECT_EQ(PREFIX(deflatePrime)(&strm, bit_counts[index], 0x5a5a5a5a), Z_OK);
        EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
    }
}

/* ========================================================================== */
/* zng_deflateReset / zng_deflateResetKeep                                    */
/* ========================================================================== */

/* zng_deflateReset / zng_deflateResetKeep on a NULL stream:
 * - both are rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_reset_null_stream) {
    EXPECT_EQ(PREFIX(deflateReset)(NULL), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateResetKeep)(NULL), Z_STREAM_ERROR);
}

/* zng_deflateReset / zng_deflateResetKeep on a zeroed (uninitialized) stream:
 * - both are rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_reset_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    EXPECT_EQ(PREFIX(deflateReset)(&strm), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateResetKeep)(&strm), Z_STREAM_ERROR);
}

/* Preset dictionary and text whose compressed size depends on that dictionary
 * being available to the compressor. */
static const char kPresetDictionary[] =
    "the quick brown fox jumps over the lazy dog. pack my box with five dozen "
    "liquor jugs. sphinx of black quartz judge my vow. how vexingly quick daft "
    "zebras jump!";
static const char kMatchedText[] = "zebras jump! five dozen liquor jugs.";

/* Compress kMatchedText with a raw stream primed by kPresetDictionary.
 * Returns the number of compressed bytes written, or 0 on failure. */
static size_t compress_matched_with_preset(uint8_t *buffer, size_t buffer_size) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    if (PREFIX(deflateInit2)(&strm, Z_BEST_COMPRESSION, Z_DEFLATED, -MAX_WBITS,
                             MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY) != Z_OK)
        return 0;
    if (PREFIX(deflateSetDictionary)(&strm, (const uint8_t *)kPresetDictionary,
                                     (uint32_t)strlen(kPresetDictionary)) != Z_OK) {
        PREFIX(deflateEnd)(&strm);
        return 0;
    }
    strm.next_in = (z_const unsigned char *)kMatchedText;
    strm.avail_in = (unsigned int)strlen(kMatchedText);
    strm.next_out = buffer;
    strm.avail_out = (unsigned int)buffer_size;
    int32_t ret = PREFIX(deflate)(&strm, Z_FINISH);
    size_t produced = (size_t)strm.total_out;
    PREFIX(deflateEnd)(&strm);
    return (ret == Z_STREAM_END) ? produced : 0;
}

/* Inflate a raw stream and check that the result matches kMatchedText exactly.
 * With use_dictionary set the preset dictionary is supplied first, which is
 * what a stream compressed against that context needs in order to resolve its
 * back-references. */
static bool inflate_matched_text(const uint8_t *compressed, size_t compressed_len, int use_dictionary) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    if (PREFIX(inflateInit2)(&strm, -MAX_WBITS) != Z_OK)
        return false;
    if (use_dictionary &&
        PREFIX(inflateSetDictionary)(&strm, (const uint8_t *)kPresetDictionary,
                                     (uint32_t)strlen(kPresetDictionary)) != Z_OK) {
        PREFIX(inflateEnd)(&strm);
        return false;
    }
    uint8_t output[128];
    strm.next_in = (z_const unsigned char *)compressed;
    strm.avail_in = (unsigned int)compressed_len;
    strm.next_out = output;
    strm.avail_out = (unsigned int)sizeof(output);
    bool ok = PREFIX(inflate)(&strm, Z_FINISH) == Z_STREAM_END &&
              strm.total_out == strlen(kMatchedText) &&
              memcmp(output, kMatchedText, strlen(kMatchedText)) == 0;
    PREFIX(inflateEnd)(&strm);
    return ok;
}

/* deflateResetKeep() keeps the window that deflateSetDictionary() loaded while
 * deflateReset() discards it. This is the only observable difference between
 * the two: both clear the bit buffer, the counters and msg.
 * - compressing kMatchedText against the preset dictionary yields far fewer
 *   bytes than the text itself, which only holds if the compressor referenced
 *   the dictionary;
 * - after deflateResetKeep() the window is still reported by
 *   deflateGetDictionary(), and re-compressing the same text stays small;
 * - after deflateReset() the window is reported as empty and the same text
 *   needs noticeably more bytes, because there is nothing left to reference;
 * - the stream produced after deflateReset() is self-contained: it inflates
 *   back to the original text without any dictionary, which shows that the
 *   reset really removed all dependence on the preset.
 *
 * The kept-window output is not inflated back: its references reach into
 * history from the earlier pass, beyond the preset dictionary. */
TEST(deflate_api_errors, deflate_reset_keep_preserves_window) {
    uint8_t reference[128];
    size_t reference_len = compress_matched_with_preset(reference, sizeof(reference));
    ASSERT_GT(reference_len, 0u);
    /* Only possible if the compressor used the preset dictionary. */
    ASSERT_LT(reference_len, strlen(kMatchedText));
    ASSERT_TRUE(inflate_matched_text(reference, reference_len, 1));

    /* deflateResetKeep(): window retained. */
    size_t kept_len = 0;
    {
        PREFIX3(stream) strm;
        ASSERT_EQ(init_deflate(&strm, -MAX_WBITS), Z_OK);
        ASSERT_EQ(PREFIX(deflateSetDictionary)(&strm, (const uint8_t *)kPresetDictionary,
                                                (uint32_t)strlen(kPresetDictionary)), Z_OK);
        uint8_t first[128];
        strm.next_in = (z_const unsigned char *)kMatchedText;
        strm.avail_in = (unsigned int)strlen(kMatchedText);
        strm.next_out = first;
        strm.avail_out = (unsigned int)sizeof(first);
        ASSERT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);

        uint32_t loaded = 0;
        ASSERT_EQ(PREFIX(deflateGetDictionary)(&strm, NULL, &loaded), Z_OK);
        ASSERT_GT(loaded, 0u);

        EXPECT_EQ(PREFIX(deflateResetKeep)(&strm), Z_OK);
        uint32_t kept = 0;
        EXPECT_EQ(PREFIX(deflateGetDictionary)(&strm, NULL, &kept), Z_OK);
        EXPECT_EQ(kept, loaded);

        strm.next_in = (z_const unsigned char *)kMatchedText;
        strm.avail_in = (unsigned int)strlen(kMatchedText);
        strm.next_out = first;
        strm.avail_out = (unsigned int)sizeof(first);
        ASSERT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);
        kept_len = (size_t)strm.total_out;
        /* Still short: the retained window is available as compression context. */
        EXPECT_LT(kept_len, strlen(kMatchedText));
        EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
    }

    /* deflateReset(): window discarded. */
    size_t dropped_len = 0;
    {
        PREFIX3(stream) strm;
        ASSERT_EQ(init_deflate(&strm, -MAX_WBITS), Z_OK);
        ASSERT_EQ(PREFIX(deflateSetDictionary)(&strm, (const uint8_t *)kPresetDictionary,
                                                (uint32_t)strlen(kPresetDictionary)), Z_OK);
        uint8_t first[128];
        strm.next_in = (z_const unsigned char *)kMatchedText;
        strm.avail_in = (unsigned int)strlen(kMatchedText);
        strm.next_out = first;
        strm.avail_out = (unsigned int)sizeof(first);
        ASSERT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);

        uint32_t loaded = 0;
        ASSERT_EQ(PREFIX(deflateGetDictionary)(&strm, NULL, &loaded), Z_OK);
        ASSERT_GT(loaded, 0u);

        EXPECT_EQ(PREFIX(deflateReset)(&strm), Z_OK);
        uint32_t dropped = 1;
        EXPECT_EQ(PREFIX(deflateGetDictionary)(&strm, NULL, &dropped), Z_OK);
        EXPECT_EQ(dropped, 0u);

        strm.next_in = (z_const unsigned char *)kMatchedText;
        strm.avail_in = (unsigned int)strlen(kMatchedText);
        strm.next_out = first;
        strm.avail_out = (unsigned int)sizeof(first);
        ASSERT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);
        dropped_len = (size_t)strm.total_out;
        /* No dictionary needed: nothing in the stream refers to the preset. */
        EXPECT_TRUE(inflate_matched_text(first, dropped_len, 0));
        EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
    }

    /* Keeping the window must give better compression than discarding it. The
     * retained-window result can be shorter than the single-pass reference,
     * because the earlier pass left additional history behind as well. */
    EXPECT_GT(dropped_len, kept_len);
}

/* deflateResetKeep() on a live stream:
 * - returns Z_OK and clears msg, data_type and both byte counters;
 * - the stream stays usable for a fresh payload. */
TEST(deflate_api_errors, deflate_reset_keep_clears_counters) {
    PREFIX3(stream) strm;
    uint8_t input[64];
    uint8_t output[128];
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    memset(input, 'a', sizeof(input));
    strm.next_in = input;
    strm.avail_in = (unsigned int)sizeof(input);
    strm.next_out = output;
    strm.avail_out = (unsigned int)sizeof(output);
    ASSERT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_OK);
    ASSERT_GT(strm.total_out, 0u);

    EXPECT_EQ(PREFIX(deflateResetKeep)(&strm), Z_OK);
    EXPECT_EQ(strm.msg, (char *)NULL);
    EXPECT_EQ(strm.data_type, Z_UNKNOWN);
    EXPECT_EQ(strm.total_in, 0u);
    EXPECT_EQ(strm.total_out, 0u);

    strm.next_in = input;
    strm.avail_in = (unsigned int)sizeof(input);
    strm.next_out = output;
    strm.avail_out = (unsigned int)sizeof(output);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);
    EXPECT_GT(strm.total_out, 0u);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* ========================================================================== */
/* zng_deflateSetDictionary                                                   */
/* ========================================================================== */

/* zng_deflateSetDictionary on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_set_dictionary_null_stream) {
    EXPECT_EQ(PREFIX(deflateSetDictionary)(NULL, (const uint8_t *)"abc", 3), Z_STREAM_ERROR);
}

/* zng_deflateSetDictionary on a zeroed (uninitialized) stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_set_dictionary_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    EXPECT_EQ(PREFIX(deflateSetDictionary)(&strm, (const uint8_t *)"abc", 3), Z_STREAM_ERROR);
}

/* zng_deflateSetDictionary with a NULL dictionary on an initialized stream:
 * - rejected with Z_STREAM_ERROR even when the length is 0;
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_set_dictionary_null_dictionary) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    EXPECT_EQ(PREFIX(deflateSetDictionary)(&strm, NULL, 0), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateSetDictionary on a gzip-wrapped stream:
 * - rejected with Z_STREAM_ERROR, as dictionaries are not supported for
 *   gzip streams;
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_set_dictionary_gzip_stream) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_gzip(&strm), Z_OK);
    EXPECT_EQ(PREFIX(deflateSetDictionary)(&strm, (const uint8_t *)"abc", 3), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateSetDictionary after compression has started:
 * - rejected with Z_STREAM_ERROR once the stream is BUSY;
 * - the half-used stream ends with Z_DATA_ERROR, as it never finished. */
TEST(deflate_api_errors, deflate_set_dictionary_after_compression) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    ASSERT_EQ(start_compression(&strm), Z_OK);
    EXPECT_EQ(PREFIX(deflateSetDictionary)(&strm, (const uint8_t *)"abc", 3), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_DATA_ERROR);
}

/* ========================================================================== */
/* zng_deflateSetHeader                                                       */
/* ========================================================================== */

/* zng_deflateSetHeader on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_set_header_null_stream) {
    PREFIX(gz_header) header;
    memset(&header, 0, sizeof(header));
    EXPECT_EQ(PREFIX(deflateSetHeader)(NULL, &header), Z_STREAM_ERROR);
}

/* zng_deflateSetHeader on a zeroed (uninitialized) stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_set_header_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    PREFIX(gz_header) header;
    memset(&header, 0, sizeof(header));
    EXPECT_EQ(PREFIX(deflateSetHeader)(&strm, &header), Z_STREAM_ERROR);
}

/* zng_deflateSetHeader on a zlib-wrapped (non-gzip) stream:
 * - rejected with Z_STREAM_ERROR, even when the header is NULL;
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_set_header_non_gzip_stream) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    EXPECT_EQ(PREFIX(deflateSetHeader)(&strm, NULL), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateSetHeader on a gzip-wrapped stream:
 * - a NULL header is legal (it means "no extra header") -> Z_OK;
 * - a zeroed gz_header is accepted -> Z_OK;
 * - the stream ends cleanly. */
TEST(deflate_api_errors, deflate_set_header_gzip_stream) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_gzip(&strm), Z_OK);
    EXPECT_EQ(PREFIX(deflateSetHeader)(&strm, NULL), Z_OK);
    PREFIX(gz_header) header;
    memset(&header, 0, sizeof(header));
    EXPECT_EQ(PREFIX(deflateSetHeader)(&strm, &header), Z_OK);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateSetHeader once deflate() has started writing the header:
 * - rejected with Z_STREAM_ERROR, because gzindex already indexes the extra,
 *   name and comment buffers of the header that is being written;
 * - the stream keeps the header it was given and still finishes cleanly. */
TEST(deflate_api_errors, deflate_set_header_after_header_started) {
    PREFIX3(stream) strm;
    memset(&strm, 0, sizeof(strm));
    /* memLevel 1 keeps the pending buffer small, so the extra field below
       cannot be staged in one call and deflate() returns inside the header. */
    ASSERT_EQ(PREFIX(deflateInit2)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS + 16, 1,
                                   Z_DEFAULT_STRATEGY), Z_OK);

    std::vector<uint8_t> extra(65535, 'E');
    PREFIX(gz_header) header;
    memset(&header, 0, sizeof(header));
    header.extra = extra.data();
    header.extra_len = (uint32_t)extra.size();
    ASSERT_EQ(PREFIX(deflateSetHeader)(&strm, &header), Z_OK);

    uint8_t output[32];
    strm.next_in = (z_const unsigned char *)"hello, world";
    strm.avail_in = 12;
    strm.next_out = output;
    strm.avail_out = (unsigned int)sizeof(output);
    ASSERT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_OK);
    ASSERT_EQ(strm.avail_out, 0u);

    std::vector<uint8_t> shorter(16, 'S');
    PREFIX(gz_header) replacement;
    memset(&replacement, 0, sizeof(replacement));
    replacement.extra = shorter.data();
    replacement.extra_len = (uint32_t)shorter.size();
    EXPECT_EQ(PREFIX(deflateSetHeader)(&strm, &replacement), Z_STREAM_ERROR);

    std::vector<uint8_t> rest(131072);
    int32_t err;
    do {
        strm.next_out = rest.data();
        strm.avail_out = (unsigned int)rest.size();
        err = PREFIX(deflate)(&strm, Z_FINISH);
    } while (err == Z_OK);
    EXPECT_EQ(err, Z_STREAM_END);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* ========================================================================== */
/* zng_deflateSetParams (native API only)                                     */
/* ========================================================================== */

#ifndef ZLIB_COMPAT

/* zng_deflateSetParams on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_set_params_null_stream) {
    int32_t value = 1;
    zng_deflate_param_value params[1];
    memset(params, 0, sizeof(params));
    params[0].param = Z_DEFLATE_LEVEL;
    params[0].buf = &value;
    params[0].size = sizeof(value);
    EXPECT_EQ(zng_deflateSetParams(NULL, params, 1), Z_STREAM_ERROR);
}

/* zng_deflateSetParams on a zeroed (uninitialized) stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_set_params_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    int32_t value = 1;
    zng_deflate_param_value params[1];
    memset(params, 0, sizeof(params));
    params[0].param = Z_DEFLATE_LEVEL;
    params[0].buf = &value;
    params[0].size = sizeof(value);
    EXPECT_EQ(zng_deflateSetParams(&strm, params, 1), Z_STREAM_ERROR);
}

/* zng_deflateSetParams with a NULL params array but count > 0:
 * - rejected with Z_BUF_ERROR (the documented buffer-problem code) instead
 *   of dereferencing the NULL array;
 * - a NULL array is accepted when the count is zero (Z_OK);
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_set_params_null_params) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    EXPECT_EQ(zng_deflateSetParams(&strm, NULL, 1), Z_BUF_ERROR);
    /* A NULL array is fine when there are no parameters to process. */
    EXPECT_EQ(zng_deflateSetParams(&strm, NULL, 0), Z_OK);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateSetParams with a value buffer too small for the parameter:
 * - the call reports Z_BUF_ERROR;
 * - the per-parameter status carries Z_BUF_ERROR as well. */
TEST(deflate_api_errors, deflate_set_params_buffer_too_small) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    int32_t value = 1;
    zng_deflate_param_value params[1];
    memset(params, 0, sizeof(params));
    params[0].param = Z_DEFLATE_LEVEL;
    params[0].buf = &value;
    params[0].size = 1; /* too small for an int */
    EXPECT_EQ(zng_deflateSetParams(&strm, params, 1), Z_BUF_ERROR);
    EXPECT_EQ(params[0].status, Z_BUF_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateSetParams with a NULL value buffer but an adequate size:
 * - reported as Z_BUF_ERROR, both as the return value and in the
 *   per-parameter status, instead of reading the requested value through NULL;
 * - nothing is applied: the level stays at what the stream was initialized
 *   with, which is verified by reading it back;
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_set_params_null_buf) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    zng_deflate_param_value params[1];
    memset(params, 0, sizeof(params));
    params[0].param = Z_DEFLATE_LEVEL;
    params[0].buf = NULL; /* adequate size, no buffer to read from */
    params[0].size = sizeof(int32_t);
    EXPECT_EQ(zng_deflateSetParams(&strm, params, 1), Z_BUF_ERROR);
    EXPECT_EQ(params[0].status, Z_BUF_ERROR);

    /* The rejected request must not have changed anything. */
    int32_t level = -1;
    zng_deflate_param_value readback[1];
    memset(readback, 0, sizeof(readback));
    readback[0].param = Z_DEFLATE_LEVEL;
    readback[0].buf = &level;
    readback[0].size = sizeof(level);
    ASSERT_EQ(zng_deflateGetParams(&strm, readback, 1), Z_OK);
    EXPECT_EQ(level, 6); /* Z_DEFAULT_COMPRESSION resolves to 6 */
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateSetParams with a NULL stream and a NULL parameter array:
 * - the buffer check runs before the stream check, so this combination reports
 *   Z_BUF_ERROR rather than Z_STREAM_ERROR; the same precedence applies to
 *   zng_deflateGetParams. Pinned here so that a future reordering of the two
 *   checks is visible as a test failure rather than a silent API change. */
TEST(deflate_api_errors, deflate_params_null_stream_and_array) {
    EXPECT_EQ(zng_deflateSetParams(NULL, NULL, 1), Z_BUF_ERROR);
    EXPECT_EQ(zng_deflateGetParams(NULL, NULL, 1), Z_BUF_ERROR);
    /* With a count of zero there is no buffer to complain about, so the
     * invalid stream is reported instead. */
    EXPECT_EQ(zng_deflateSetParams(NULL, NULL, 0), Z_STREAM_ERROR);
    EXPECT_EQ(zng_deflateGetParams(NULL, NULL, 0), Z_STREAM_ERROR);
}

/* zng_deflateSetParams with the same parameter listed twice:
 * - rejected with Z_BUF_ERROR. */
TEST(deflate_api_errors, deflate_set_params_duplicate_param) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    int32_t first = 1;
    int32_t second = 2;
    zng_deflate_param_value params[2];
    memset(params, 0, sizeof(params));
    params[0].param = Z_DEFLATE_LEVEL;
    params[0].buf = &first;
    params[0].size = sizeof(first);
    params[1].param = Z_DEFLATE_LEVEL;
    params[1].buf = &second;
    params[1].size = sizeof(second);
    EXPECT_EQ(zng_deflateSetParams(&strm, params, 2), Z_BUF_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateSetParams with an unknown parameter id:
 * - the call reports Z_VERSION_ERROR, the code the API uses for unsupported
 *   parameters;
 * - the per-parameter status carries Z_VERSION_ERROR as well. */
TEST(deflate_api_errors, deflate_set_params_unknown_param) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    int32_t value = 1;
    zng_deflate_param_value params[1];
    memset(params, 0, sizeof(params));
    params[0].param = (zng_deflate_param)(Z_DEFLATE_REPRODUCIBLE + 1);
    params[0].buf = &value;
    params[0].size = sizeof(value);
    EXPECT_EQ(zng_deflateSetParams(&strm, params, 1), Z_VERSION_ERROR);
    EXPECT_EQ(params[0].status, Z_VERSION_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateSetParams setting Z_DEFLATE_REPRODUCIBLE to the value it already has:
 * - accepted with Z_OK, both before and after data has been compressed;
 * - the stream remains usable and ends cleanly. */
TEST(deflate_api_errors, deflate_set_params_reproducible_unchanged) {
    for (int32_t value = 0; value <= 1; value++) {
        PREFIX3(stream) strm;
        uint8_t in[16] = {0};
        uint8_t out[128];
        ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
        zng_deflate_param_value params[1];
        memset(params, 0, sizeof(params));
        params[0].param = Z_DEFLATE_REPRODUCIBLE;
        params[0].buf = &value;
        params[0].size = sizeof(value);
        EXPECT_EQ(zng_deflateSetParams(&strm, params, 1), Z_OK);
        EXPECT_EQ(zng_deflateSetParams(&strm, params, 1), Z_OK);

        strm.next_in = in;
        strm.avail_in = sizeof(in);
        strm.next_out = out;
        strm.avail_out = sizeof(out);
        EXPECT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);
        EXPECT_EQ(zng_deflateSetParams(&strm, params, 1), Z_OK);
        EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
    }
}

#endif /* ZLIB_COMPAT */

/* ========================================================================== */
/* zng_deflateTune                                                            */
/* ========================================================================== */

/* zng_deflateTune on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_tune_null_stream) {
    EXPECT_EQ(PREFIX(deflateTune)(NULL, 4, 4, 8, 4), Z_STREAM_ERROR);
}

/* zng_deflateTune on a zeroed (uninitialized) stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_tune_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    EXPECT_EQ(PREFIX(deflateTune)(&strm, 4, 4, 8, 4), Z_STREAM_ERROR);
}

/* zng_deflateTune on an initialized stream:
 * - accepted with Z_OK; the tuning values themselves are not range-checked,
 *   as in upstream zlib;
 * - the stream ends cleanly. */
TEST(deflate_api_errors, deflate_tune_initialized_stream) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    EXPECT_EQ(PREFIX(deflateTune)(&strm, 4, 4, 8, 4), Z_OK);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* ========================================================================== */
/* zng_deflateUsed                                                            */
/* ========================================================================== */

/* zng_deflateUsed on a NULL stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_used_null_stream) {
    int32_t bits = 0;
    EXPECT_EQ(PREFIX(deflateUsed)(NULL, &bits), Z_STREAM_ERROR);
}

/* zng_deflateUsed on a zeroed (uninitialized) stream:
 * - rejected with Z_STREAM_ERROR. */
TEST(deflate_api_errors, deflate_used_uninitialized_stream) {
    PREFIX3(stream) strm = zeroed_stream();
    int32_t bits = 0;
    EXPECT_EQ(PREFIX(deflateUsed)(&strm, &bits), Z_STREAM_ERROR);
}

/* zng_deflateUsed with a NULL out-param on an initialized stream:
 * - the NULL variant is legal and returns Z_OK;
 * - the live-pointer variant also returns Z_OK;
 * - the stream ends cleanly. */
TEST(deflate_api_errors, deflate_used_null_out_param) {
    PREFIX3(stream) strm;
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    int32_t bits = 0;
    EXPECT_EQ(PREFIX(deflateUsed)(&strm, NULL), Z_OK);
    EXPECT_EQ(PREFIX(deflateUsed)(&strm, &bits), Z_OK);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* ========================================================================== */
/* Induced allocation failures (after test/infcover.c)                        */
/* ========================================================================== */

/* A memory zone that counts allocations and can be told to fail after a
 * number of successful ones. Allocations are filled with 0xa5 so the code is
 * not allowed to rely on zeroed memory, as in infcover. */
struct mem_zone {
    int allocs;      /* successful allocations so far */
    int frees;       /* frees so far */
    int fail_after;  /* fail once this many allocations have succeeded */
};

static void *zone_alloc(void *opaque, unsigned int count, unsigned int size) {
    mem_zone *zone = (mem_zone *)opaque;
    if (zone == NULL || zone->allocs >= zone->fail_after)
        return NULL;
    void *ptr = malloc((size_t)count * size);
    if (ptr == NULL)
        return NULL;
    memset(ptr, 0xa5, (size_t)count * size);
    zone->allocs++;
    return ptr;
}

static void zone_free(void *opaque, void *ptr) {
    mem_zone *zone = (mem_zone *)opaque;
    if (zone == NULL)
        return;
    /* Count real frees only; free(NULL) is a no-op. */
    zone->frees += (ptr != NULL);
    free(ptr);
}

/* Point the stream's allocator at the zone. */
static void install_zone(PREFIX3(stream) *strm, mem_zone *zone) {
    strm->zalloc = zone_alloc;
    strm->zfree = zone_free;
    strm->opaque = zone;
}

/* zng_deflateInit when the very first allocation fails:
 * - Z_MEM_ERROR is returned;
 * - nothing was allocated, so nothing can leak (0 allocs, 0 frees);
 * - no partial state exists (the stream's state pointer stays NULL). */
TEST(deflate_api_errors, deflate_init_alloc_failure) {
    PREFIX3(stream) strm;
    mem_zone zone;
    memset(&strm, 0, sizeof(strm));
    memset(&zone, 0, sizeof(zone));
    zone.fail_after = 0; /* fail the very first allocation */
    install_zone(&strm, &zone);

    EXPECT_EQ(PREFIX(deflateInit)(&strm, Z_DEFAULT_COMPRESSION), Z_MEM_ERROR);
    /* Nothing was allocated, so nothing may be leaked, and no state exists. */
    EXPECT_EQ(zone.allocs, 0);
    EXPECT_EQ(zone.frees, 0);
    EXPECT_TRUE(strm.state == nullptr);
}

/* zng_deflateInit after a failed initialization:
 * - the first init fails with Z_MEM_ERROR;
 * - the same stream and allocator initialize fine once allocation succeeds,
 *   using exactly one allocation;
 * - deflateEnd releases that single allocation. */
TEST(deflate_api_errors, deflate_init_recover_after_alloc_failure) {
    PREFIX3(stream) strm;
    mem_zone zone;
    memset(&strm, 0, sizeof(strm));
    memset(&zone, 0, sizeof(zone));
    zone.fail_after = 0;
    install_zone(&strm, &zone);

    ASSERT_EQ(PREFIX(deflateInit)(&strm, Z_DEFAULT_COMPRESSION), Z_MEM_ERROR);

    /* The same stream and allocator work once the allocation succeeds. */
    zone.fail_after = 16;
    ASSERT_EQ(PREFIX(deflateInit)(&strm, Z_DEFAULT_COMPRESSION), Z_OK);
    EXPECT_EQ(zone.allocs, 1);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
    EXPECT_EQ(zone.frees, 1);
}

/* zng_deflateCopy when the copy's allocation fails:
 * - Z_MEM_ERROR is returned and no extra allocation leaks (the source's
 *   init allocation is the only one);
 * - the destination is clobbered by the failed attempt: its fields, including
 *   a state pointer that aliases the source's, are copied over before the
 *   allocation is attempted;
 * - ending that failed destination is still rejected with Z_STREAM_ERROR, so
 *   the common "clean up after a failed copy" idiom cannot double-free the
 *   source's buffers;
 * - the source stream is unaffected: it still compresses, ends with
 *   Z_DATA_ERROR (mid-stream), and releases exactly one allocation. */
TEST(deflate_api_errors, deflate_copy_alloc_failure) {
    PREFIX3(stream) source;
    PREFIX3(stream) dest;
    mem_zone zone;
    memset(&source, 0, sizeof(source));
    memset(&dest, 0, sizeof(dest));
    memset(&zone, 0, sizeof(zone));
    zone.fail_after = 1; /* the init allocation succeeds, the copy's fails */
    install_zone(&source, &zone);

    ASSERT_EQ(PREFIX(deflateInit2)(&source, Z_DEFAULT_COMPRESSION, Z_DEFLATED, MAX_WBITS, MAX_MEM_LEVEL,
                                   Z_DEFAULT_STRATEGY),
              Z_OK);
    EXPECT_EQ(PREFIX(deflateCopy)(&dest, &source), Z_MEM_ERROR);
    /* The failed copy must not leak: only the one init allocation exists. */
    EXPECT_EQ(zone.allocs, 1);
    EXPECT_EQ(zone.frees, 0);
    /* dest was clobbered before the allocation failed and now aliases source's
     * state; ending it must be rejected so cleanup cannot double free. */
    EXPECT_EQ(PREFIX(deflateEnd)(&dest), Z_STREAM_ERROR);

    /* The source stream is unaffected and still works. */
    ASSERT_EQ(start_compression(&source), Z_OK);
    EXPECT_EQ(PREFIX(deflateEnd)(&source), Z_DATA_ERROR);
    EXPECT_EQ(zone.frees, 1);
}

/* Every deflate entry point on a stream whose initialization failed:
 * - zng_deflate, zng_deflateParams, zng_deflateReset and zng_deflateEnd all
 *   reject it with Z_STREAM_ERROR;
 * - zng_deflateBound falls back to the conservative value instead of
 *   crashing. */
TEST(deflate_api_errors, deflate_after_failed_init) {
    PREFIX3(stream) strm;
    mem_zone zone;
    uint8_t output[64];
    memset(&strm, 0, sizeof(strm));
    memset(&zone, 0, sizeof(zone));
    zone.fail_after = 0;
    install_zone(&strm, &zone);

    ASSERT_EQ(PREFIX(deflateInit)(&strm, Z_DEFAULT_COMPRESSION), Z_MEM_ERROR);

    strm.next_out = output;
    strm.avail_out = sizeof(output);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateParams)(&strm, Z_DEFAULT_COMPRESSION, Z_DEFAULT_STRATEGY), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateReset)(&strm), Z_STREAM_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_STREAM_ERROR);
    /* The bound falls back to the conservative value instead of crashing. */
    EXPECT_GE(PREFIX(deflateBound)(&strm, 1024), 1024UL);
}

/* ========================================================================== */
/* Stream state machine errors                                                */
/* ========================================================================== */

/* Repeating a flush without new input:
 * - the first Z_PARTIAL_FLUSH on an empty stream succeeds;
 * - repeating it with no new input is rejected with Z_BUF_ERROR;
 * - the half-flushed stream ends with Z_DATA_ERROR, as it never finished. */
TEST(deflate_api_errors, deflate_duplicate_flush_without_input) {
    PREFIX3(stream) strm;
    uint8_t output[256];
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    strm.next_out = output;
    strm.avail_out = sizeof(output);
    ASSERT_EQ(PREFIX(deflate)(&strm, Z_PARTIAL_FLUSH), Z_OK);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_PARTIAL_FLUSH), Z_BUF_ERROR);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_DATA_ERROR);
}

/* Stream state machine rules after the stream has been finished:
 * - the initial Z_FINISH completes the 128-byte input (Z_STREAM_END);
 * - any other flush is rejected with Z_STREAM_ERROR;
 * - supplying new input is rejected with Z_BUF_ERROR;
 * - repeated Z_FINISH calls keep returning Z_STREAM_END;
 * - the finished stream can still be ended normally. */
TEST(deflate_api_errors, deflate_finish_state_rules) {
    PREFIX3(stream) strm;
    uint8_t input[128];
    uint8_t output[512];
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    memset(input, 'a', sizeof(input));
    strm.next_in = input;
    strm.avail_in = sizeof(input);
    strm.next_out = output;
    strm.avail_out = sizeof(output);
    ASSERT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);

    EXPECT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_STREAM_ERROR);
    strm.avail_in = sizeof(input);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_BUF_ERROR);
    strm.avail_in = 0;
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);
    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
}

/* zng_deflateParams when the mandatory block flush cannot complete: 64 KiB
 * of incompressible data are fed through a 32-byte output buffer, so the
 * pending block cannot drain:
 * - the initial Z_NO_FLUSH consumes the input and returns Z_OK;
 * - the parameter change (strategy default -> filtered) is rejected with
 *   Z_BUF_ERROR; a strategy change forces the flush in every build
 *   configuration, unlike a level change whose compression function may not
 *   change;
 * - the stream is not corrupted: finishing with a big buffer succeeds
 *   (Z_STREAM_END) and the stream ends cleanly;
 * - the recovered data is intact: decompressing everything emitted yields
 *   exactly the original input (this catches truncation or corruption of the
 *   buffered data across the Z_BUF_ERROR interruption). */
TEST(deflate_api_errors, deflate_params_pending_data) {
    PREFIX3(stream) strm;
    /* Heap-allocated (std::vector): a 70 KiB stack frame would overflow the
     * default 64 KB wasm stack in the Emscripten build, and RAII keeps the
     * buffer freed on the assertion-failure return paths. */
    std::vector<uint8_t> output(65536 + 4096);
    uint8_t *input = gen_test_data(TEST_DATA_RANDOM, 65536);
    ASSERT_NE(input, nullptr);
    ASSERT_EQ(init_deflate(&strm, MAX_WBITS), Z_OK);
    strm.next_in = input;
    strm.avail_in = 65536;
    strm.next_out = output.data();
    strm.avail_out = 32; /* too small to drain the pending block */
    ASSERT_EQ(PREFIX(deflate)(&strm, Z_NO_FLUSH), Z_OK);

    EXPECT_EQ(PREFIX(deflateParams)(&strm, Z_DEFAULT_COMPRESSION, Z_FILTERED), Z_BUF_ERROR);

    if (strm.avail_out == 0)
        strm.next_out = output.data() + strm.total_out;
    strm.avail_out = (uint32_t)(output.size() - strm.total_out);
    EXPECT_EQ(PREFIX(deflate)(&strm, Z_FINISH), Z_STREAM_END);

    /* Decompress everything emitted and compare with the original input. */
    const uint32_t compressed_size = (uint32_t)strm.total_out;
    std::vector<uint8_t> recovered(compressed_size);
    /* The stream must be zeroed before inflateInit2: the allocator hooks are
     * read from it and an uninitialized stream would call through garbage. */
    PREFIX3(stream) inf = zeroed_stream();
    ASSERT_EQ(PREFIX(inflateInit2)(&inf, MAX_WBITS), Z_OK);
    inf.next_in = output.data();
    inf.avail_in = compressed_size;
    inf.next_out = recovered.data();
    inf.avail_out = compressed_size;
    EXPECT_EQ(PREFIX(inflate)(&inf, Z_FINISH), Z_STREAM_END);
    EXPECT_EQ(inf.total_in, compressed_size);
    EXPECT_EQ(inf.total_out, 65536u);
    EXPECT_EQ(memcmp(recovered.data(), input, 65536), 0);
    EXPECT_EQ(PREFIX(inflateEnd)(&inf), Z_OK);

    EXPECT_EQ(PREFIX(deflateEnd)(&strm), Z_OK);
    free(input);
}
