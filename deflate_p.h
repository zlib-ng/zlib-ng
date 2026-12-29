/* deflate_p.h -- Private inline functions and macros shared with more than
 *                one deflate method
 *
 * Copyright (C) 1995-2024 Jean-loup Gailly and Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 *
 */

#ifndef DEFLATE_P_H
#define DEFLATE_P_H

#include "functable.h"
#include "fallback_builtins.h"
#include "zmemory.h"

/* Forward declare common non-inlined functions declared in deflate.c */

#ifdef ZLIB_DEBUG
/* ===========================================================================
 * Check that the match at match_start is indeed a match.
 */
static inline void check_match(deflate_state *s, uint32_t start, uint32_t match, uint32_t length) {
    /* check that the match length is valid*/
    if (length < STD_MIN_MATCH || length > STD_MAX_MATCH) {
        fprintf(stderr, " start %u, match %u, length %u\n", start, match, length);
        z_error("invalid match length");
    }
    /* check that the match isn't at the same position as the start string */
    if (match == start) {
        fprintf(stderr, " start %u, match %u, length %u\n", start, match, length);
        z_error("invalid match position");
    }
    /* check that the match is indeed a match */
    if (memcmp(s->window + match, s->window + start, length) != 0) {
        int32_t i = 0;
        fprintf(stderr, " start %u, match %u, length %u\n", start, match, length);
        do {
            fprintf(stderr, "  %03d: match [%02x] start [%02x]\n", i++,
                s->window[match++], s->window[start++]);
        } while (--length != 0);
        z_error("invalid match");
    }
    if (z_verbose > 1) {
        fprintf(stderr, "\\[%u,%u]", start-match, length);
        do {
            putc(s->window[start++], stderr);
        } while (--length != 0);
    }
}
#else
#define check_match(s, start, match, length)
#endif

Z_INTERNAL void PREFIX(flush_pending)(PREFIX3(stream) *strm);

/* ===========================================================================
 * Save the match info and tally the frequency counts. Return true if
 * the current block must be flushed.
 */

extern Z_INTERNAL const unsigned char zng_length_code[];
extern Z_INTERNAL const unsigned char zng_dist_code[];

/* Write a symbol to the symbol buffer. dist is 0 when lc is a literal. */
static inline void put_symbol(unsigned char *sym, uint32_t dist, uint32_t lc) {
#if OPTIMAL_CMP >= 32
    zng_memwrite_4(sym, Z_U32_TO_LE(dist | (lc << 16)));
#else
    sym[0] = (uint8_t)(dist);
    sym[1] = (uint8_t)(dist >> 8);
    sym[2] = (uint8_t)lc;
#endif
}

static inline int zng_tr_tally_lit(deflate_state *s, unsigned char c) {
    /* c is the unmatched char */
    unsigned int sym_next = s->sym_next;
    put_symbol(&s->sym_buf[sym_next], 0, c);
    s->sym_next = sym_next + 3;
    s->dyn_ltree[c].Freq++;
    Tracevv((stderr, "%c", c));
#ifdef ZLIB_DEBUG
    uint32_t _c = c;
    Assert(_c <= (STD_MAX_MATCH-STD_MIN_MATCH), "zng_tr_tally: bad literal");
#endif
    return (s->sym_next == s->sym_end);
}

/* Tally up to len literals and return how many fit in the symbol buffer. */
static inline unsigned int zng_tr_tally_lits(deflate_state *s, const unsigned char *lits, unsigned int len) {
    unsigned int count = MIN(len, (s->sym_end - s->sym_next) / 3);
    unsigned char *sym = s->sym_buf + s->sym_next;

    for (unsigned int i = 0; i < count; i++) {
        unsigned char c = lits[i];
        put_symbol(&sym[i * 3], 0, c);
        s->dyn_ltree[c].Freq++;
        Tracevv((stderr, "%c", c));
    }
    s->sym_next += count * 3;
    return count;
}

static inline int zng_tr_tally_dist(deflate_state* s, uint32_t dist, uint32_t len) {
    /* dist: distance of matched string */
    /* len: match length-STD_MIN_MATCH */
    unsigned int sym_next = s->sym_next;
    put_symbol(&s->sym_buf[sym_next], dist, len);
    s->sym_next = sym_next + 3;
    dist--;
    Assert(dist < MAX_DIST(s) && (uint16_t)d_code(dist) < (uint16_t)D_CODES,
        "zng_tr_tally: bad match");

    s->dyn_ltree[zng_length_code[len] + LITERALS + 1].Freq++;
    s->dyn_dtree[d_code(dist)].Freq++;
    return (s->sym_next == s->sym_end);
}

/* =========================================================================
 * Flush as much pending output as possible. All deflate() output, except for some
 * deflate_stored() output, goes through this function so some applications may wish to
 * modify it to avoid allocating a large strm->next_out buffer and copying into it.
 * See also read_buf().
 */
Z_FORCEINLINE static void flush_pending_inline(PREFIX3(stream) *strm) {
    uint32_t len;
    deflate_state *s = strm->state;

    zng_tr_flush_bits(s);
    len = MIN(s->pending, strm->avail_out);
    if (len == 0)
        return;

    Tracev((stderr, "[FLUSH]"));
    memcpy(strm->next_out, s->pending_out, len);
    strm->next_out  += len;
    s->pending_out  += len;
    strm->total_out += len;
    strm->avail_out -= len;
    s->pending      -= len;
    if (s->pending == 0)
        s->pending_out = s->pending_buf;
}

/* ===========================================================================
 * Reverse the first len bits of a code using bit manipulation
 */
Z_FORCEINLINE static uint16_t bi_reverse(uint16_t code, int len) {
    /* code: the value to invert */
    /* len: its bit length */
    Assert(len >= 1 && len <= 15, "code length must be 1-15");
    return zng_bitreverse16(code) >> (16 - len);
}

/* ===========================================================================
 * Read a new buffer from the current input stream, update the adler32 and total number of
 * bytes read.  All deflate() input goes through this function so some applications may wish
 * to modify it to avoid allocating a large strm->next_in buffer and copying from it.
 * See also flush_pending_inline().
 */
Z_FORCEINLINE static unsigned read_buf(PREFIX3(stream) *strm, unsigned char *buf, unsigned size) {
    deflate_state *s = strm->state;
    uint32_t len = MIN(strm->avail_in, size);

    if (len == 0)
        return 0;

    if (!DEFLATE_NEED_CHECKSUM(strm)) {
        memcpy(buf, strm->next_in, len);
#ifdef GZIP
    } else if (s->wrap == 2) {
        strm->adler = FUNCTABLE_CALL(crc32_copy)(strm->adler, buf, strm->next_in, len);
#endif
    } else if (s->wrap == 1) {
        strm->adler = FUNCTABLE_CALL(adler32_copy)(strm->adler, buf, strm->next_in, len);
    } else {
        memcpy(buf, strm->next_in, len);
    }

    strm->avail_in -= len;
    strm->next_in  += len;
    strm->total_in += len;
    return len;
}

/* ===========================================================================
 * Check whether a max-length match just emitted continues at s->strstart.
 * Minimum length 8 is chosen to avoid compression losses from skipping the search for a better match elsewhere.
 * The caller must ensure s->lookahead >= MIN_LOOKAHEAD and that s->strstart + STD_MAX_MATCH fits in the window.
 * Returns 0 for no match, or a match length between 8-258.
 */
Z_FORCEINLINE static uint32_t max_match_continues(const unsigned char *window, unsigned int strstart, uint32_t dist) {
    const uint8_t *scan = (const uint8_t *)window + strstart;

    if (LIKELY(zng_memread_8(scan) != zng_memread_8(scan - dist)))
        return 0;

    return FUNCTABLE_CALL(compare256)(scan + 2, scan - dist + 2) + 2;
}

/* ===========================================================================
 * Flush the current block, with given end-of-file flag.
 * IN assertion: strstart is set to the end of the current match.
 */
#define FLUSH_BLOCK_ONLY(s, window, last) { \
    int block_start = s->block_start; \
    zng_tr_flush_block(s, (block_start >= 0 ? \
                   &window[(unsigned)block_start] : \
                   NULL), \
                   (uint32_t)((int)s->strstart - block_start), \
                   (last)); \
    s->block_start = (int)s->strstart; \
    PREFIX(flush_pending)(s->strm); \
}

/* Same but force premature exit if necessary. A full output buffer after the last block of a raw
 * stream with nothing pending is not a premature exit, the stream is complete and the caller returns
 * finish_done.
 */
#define FLUSH_BLOCK(s, window, last) { \
    FLUSH_BLOCK_ONLY(s, window, last); \
    if (s->strm->avail_out == 0) { \
        if (!(last)) return need_more; \
        if (s->pending != 0 || s->wrap != 0) return finish_started; \
    } \
}

/* Maximum stored block length in deflate format (not including header). */
#define MAX_STORED 65535

/* Compression function. Returns the block state after the call. */
typedef block_state (*compress_func) (deflate_state *s, int flush);

#endif
