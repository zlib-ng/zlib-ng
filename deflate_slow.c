/* deflate_slow.c -- compress data using the slow strategy of deflation algorithm
 *
 * Copyright (C) 1995-2024 Jean-loup Gailly and Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include "zbuild.h"
#include "deflate.h"
#include "deflate_p.h"
#include "insert_string_p.h"

/* ===========================================================================
 * Find the match at the start of or inside a run of one byte. A literal and a match at distance one
 * cover a whole run, so search only for a match longer than that.
 */
static Z_NOINLINE uint32_t run_match(deflate_state *s, longest_match_func longest_match, uint32_t hash_head,
                                     uint32_t match_discard) {
    const unsigned char *scan = s->window + s->strstart;
    uint32_t run_len = FUNCTABLE_CALL(compare256)(scan + 2, scan + 1) + 2;
    uint32_t prev_length = s->prev_length;
    run_len = MIN(run_len, s->lookahead);

    if (run_len < (uint32_t)s->nice_match) {
        s->prev_length = MAX(prev_length, run_len);
        uint32_t match_len = longest_match(s, hash_head);
        s->prev_length = prev_length;
        if (match_len > MAX(match_discard, run_len))
            return match_len;
    }
    if (run_len <= match_discard || scan[-1] != scan[0])
        return STD_MIN_MATCH - 1;
    s->match_start = s->strstart - 1;
    return run_len;
}

/* ===========================================================================
 * Same as deflate_medium, but achieves better compression. We use a lazy
 * evaluation for matches: a match is finally adopted only if there is
 * no better match at the next window position.
 */
Z_INTERNAL block_state deflate_slow(deflate_state *s, int flush) {
    longest_match_func longest_match = s->longest_match;
    insert_batch_func insert_batch = s->insert_batch;
    unsigned char *window = s->window;
    int bflush;              /* set if current block must be flushed */
    int level = s->level;

    /* Matches this long or shorter are discarded. Z_FILTERED ignores lengths up to 5, other
     * strategies discard nothing. */
    const uint32_t match_discard = (s->strategy == Z_FILTERED) ? 5 : 0;
    /* Same floor for longest_match, kept below good_match. */
    const uint32_t match_floor = MIN(match_discard, s->good_match - 1);

    /* Process the input block. */
    for (;;) {
        /* Make sure that we always have enough lookahead, except
         * at the end of the input file. We need STD_MAX_MATCH bytes
         * for the next match, plus WANT_MIN_MATCH bytes to insert the
         * string following the next match.
         */
        if (UNLIKELY(s->lookahead < MIN_LOOKAHEAD)) {
            PREFIX(fill_window)(s);
            if (UNLIKELY(s->lookahead < MIN_LOOKAHEAD && flush == Z_NO_FLUSH)) {
                return need_more;
            }
            if (UNLIKELY(s->lookahead == 0))
                break; /* flush the current block */
        }

        /* Insert the string window[strstart .. strstart+2] in the
         * dictionary, and set hash_head to the head of the hash chain:
         */
        uint32_t hash_head = 0;
        if (LIKELY(s->lookahead >= WANT_MIN_MATCH)) {
            if (level >= MIN_ROLL_LEVEL)
                hash_head = insert_roll(s, window, s->strstart);
            else
                hash_head = insert_knuth(s, window, s->strstart);
        }

        /* Find the longest match, discarding those <= prev_length.
         */
        s->prev_match = s->match_start;
        uint32_t prev_length = s->prev_length;
        uint32_t match_len = STD_MIN_MATCH - 1;
        uint32_t dist = s->strstart - hash_head;

        /* dist - 1 wraps when dist is zero or hash_head is past strstart. */
        if (dist - 1 < MAX_DIST(s) && prev_length < s->max_lazy_match && hash_head != 0) {
            /* To simplify the code, we prevent matches with the string
             * of window index 0 (in particular we have to avoid a match
             * of the string with itself at the start of the input file).
             */

            uint32_t val = zng_memread_4(window + s->strstart);
            if (UNLIKELY(val == ((val << 8) | (val >> 24)))) {
                match_len = run_match(s, longest_match, hash_head, match_discard);
            } else {
                /* longest_match only looks for matches longer than s->prev_length. */
                s->prev_length = MAX(prev_length, match_floor);
                match_len = longest_match(s, hash_head);
                /* Restore the real previous length, the lazy evaluation below relies on it. */
                s->prev_length = prev_length;
                /* longest_match() sets match_start */

                if (UNLIKELY(match_len <= match_discard)) {
                    /* Match not long enough, treat it as no match found, which makes a garbage
                     * match_start that is harmless. */
                    match_len = STD_MIN_MATCH - 1;
                }
            }
        }
        /* If there was a match at the previous step and the current
         * match is not better, output the previous match:
         */
        if (s->prev_length >= STD_MIN_MATCH && match_len <= s->prev_length) {
            unsigned int max_insert = s->strstart + s->lookahead - STD_MIN_MATCH;
            /* Do not insert strings in hash table beyond this. */

            Assert((s->strstart-1) <= UINT16_MAX, "strstart-1 should fit in uint16_t");
            check_match(s, s->strstart - 1, s->prev_match, s->prev_length);

            bflush = zng_tr_tally_dist(s, s->strstart -1 - s->prev_match, s->prev_length - STD_MIN_MATCH);

            /* Insert in hash table all strings up to the end of the match.
             * strstart-1 and strstart are already inserted. If there is not
             * enough lookahead, the last two strings are not inserted in
             * the hash table.
             */
            s->prev_length -= 1;
            s->lookahead -= s->prev_length;

            unsigned int mov_fwd = s->prev_length - 1;
            if (max_insert > s->strstart) {
                unsigned int insert_cnt = mov_fwd;
                if (UNLIKELY(insert_cnt > max_insert - s->strstart))
                    insert_cnt = max_insert - s->strstart;
                /* A match longer than its distance repeats a pattern, so its
                 * interior strings duplicate ones one period earlier in the same
                 * hash chains. Insert only the tail, which spans at least one
                 * period so every phase of the pattern keeps a recent entry.
                 */
                uint32_t match_dist = s->strstart - 1 - s->prev_match;
                /* A tail of 64 strings keeps matches that begin near the end of the pattern. */
                uint32_t tail_cnt = MAX(match_dist + 2, 64);
                if (LIKELY(tail_cnt >= insert_cnt))
                    insert_batch(s, window, s->strstart + 1, insert_cnt);
                else if (level >= MIN_ROLL_LEVEL)
                    insert_roll_batch_tail_static(s, window, s->strstart + 1, insert_cnt, tail_cnt);
                else
                    insert_knuth_batch_tail_static(s, window, s->strstart + 1, insert_cnt, tail_cnt);
            }
            s->prev_length = 0;
            s->match_available = 0;
            s->strstart += mov_fwd + 1;

            if (UNLIKELY(bflush))
                FLUSH_BLOCK(s, window, 0);

        } else if (s->match_available) {
            /* If there was no match at the previous position, output a
             * single literal. If there was a match but the current match
             * is longer, truncate the previous match to a single literal.
             */
            bflush = zng_tr_tally_lit(s, window[s->strstart-1]);
            if (UNLIKELY(bflush))
                FLUSH_BLOCK_ONLY(s, window, 0);
            s->prev_length = match_len;
            s->strstart++;
            s->lookahead--;
            if (UNLIKELY(s->strm->avail_out == 0))
                return need_more;
        } else {
            /* There is no previous match to compare with, wait for
             * the next step to decide.
             */
            s->prev_length = match_len;
            s->match_available = 1;
            s->strstart++;
            s->lookahead--;
        }
    }
    Assert(flush != Z_NO_FLUSH, "no flush?");
    if (UNLIKELY(s->match_available)) {
        Z_UNUSED(zng_tr_tally_lit(s, window[s->strstart-1]));
        s->match_available = 0;
    }
    s->insert = s->strstart < (STD_MIN_MATCH - 1) ? s->strstart : (STD_MIN_MATCH - 1);
    if (UNLIKELY(flush == Z_FINISH)) {
        FLUSH_BLOCK(s, window, 1);
        return finish_done;
    }
    if (UNLIKELY(s->sym_next))
        FLUSH_BLOCK(s, window, 0);
    return block_done;
}
