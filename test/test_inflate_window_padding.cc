/* test_inflate_window_padding.cc - Test that the window's read-ahead padding is readable
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include "zbuild.h"
#ifdef ZLIB_COMPAT
#  include "zlib.h"
#else
#  include "zlib-ng.h"
#endif

#include <stdint.h>
#include <string.h>

#include "zsanitizer.h"
#include "inftrees.h"
#include "inflate.h"

#include <gtest/gtest.h>

/* When the chunked copies read the last bytes of the window they load whole vector
   registers, so the read runs up to 64 bytes past the window contents. alloc_inflate()
   keeps that read-ahead padding at the end of the window buffer and tells the memory
   sanitizer that those bytes may be read uninitialized. Check that the padding lives
   inside the window buffer and that reading it passes the sanitizer. */
TEST(inflate, window_read_ahead_padding) {
    PREFIX3(stream) strm;
    const uint32_t window_bytes = 1U << MAX_WBITS;
    int err;

    memset(&strm, 0, sizeof(strm));

    err = PREFIX(inflateInit2)(&strm, MAX_WBITS);
    ASSERT_EQ(err, Z_OK);

    struct inflate_state *state = (struct inflate_state *)strm.state;
    ASSERT_NE(state->window, nullptr);

    EXPECT_GE(state->wbufsize, window_bytes + 64);

    /* Reports a use of uninitialized memory if the padding was left poisoned */
    __msan_check_mem_is_initialized(state->window + window_bytes, 64);

    err = PREFIX(inflateEnd)(&strm);
    EXPECT_EQ(err, Z_OK);
}
