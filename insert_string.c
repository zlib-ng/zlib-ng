/* insert_string.c -- make insert_string functions from static inlined functions
 *
 * Copyright (C) 1995-2024 Jean-loup Gailly and Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 *
 */

#include "zbuild.h"
#include "deflate.h"
#include "insert_string_p.h"

Z_INTERNAL void insert_knuth_batch(deflate_state *const s, unsigned char *window, uint32_t str, uint32_t count) {
    insert_knuth_batch_static(s, window, str, count);
}

Z_INTERNAL void insert_knuth_stepped(deflate_state *const s, unsigned char *window, uint32_t str, uint32_t count, uint32_t step) {
    insert_knuth_stepped_static(s, window, str, count, step);
}

Z_INTERNAL void insert_roll_batch(deflate_state *const s, unsigned char *window, uint32_t str, uint32_t count) {
    insert_roll_batch_static(s, window, str, count);
}

Z_INTERNAL void insert_knuth_batch_head(deflate_state *const s, unsigned char *window, uint32_t str, uint32_t count) {
    insert_knuth_batch_head_static(s, window, str, count);
}

/* ===========================================================================
 * Insert only the last tail strings of a match that repeats every dist strings and end the chains of
 * the rest.
 * IN  assertions: tail < count and tail >= dist + 2.
 */
void Z_INTERNAL insert_roll_batch_tail(deflate_state *const s, unsigned char *window, uint32_t str, uint32_t count,
                                       uint32_t tail, uint32_t dist) {
    uint32_t skip = count - tail;

    insert_skip(s, str, skip);
    str += skip;
#if HAVE_ROLL_PREV2
    /* The last two strings reach past the match, so they don't repeat. */
    uint32_t repeat = tail - dist - 2;

    insert_roll_batch_static(s, window, str, dist);
    str += dist;
    insert_roll_batch_links(s, window, str, repeat, 0);
    /* When a string's previous copy is dist back, its second link is the first link found there. Every
     * period links the same way, so checking one is enough. */
    uint32_t period = MIN(dist, repeat), same = 0;
    while (same < period && s->prev[(str + same) & W_MASK(s)] == (Pos)(str + same - dist))
        same++;
    if (UNLIKELY(same < period)) {
        for (; repeat; repeat--, str++)
            ROLL_PREV2(s)[str & W_MASK(s)] = s->prev[s->prev[str & W_MASK(s)] & W_MASK(s)];
    }
    while (repeat) {
        uint32_t to = str & W_MASK(s);
        uint32_t from = (str - dist) & W_MASK(s);
        uint32_t n = MIN(repeat, s->w_size - MAX(to, from));

        memcpy(&ROLL_PREV2(s)[to], &s->prev[from], n * sizeof(Pos));
        str += n;
        repeat -= n;
    }
    tail = 2;
#else
    Z_UNUSED(dist);
#endif
    insert_roll_batch_static(s, window, str, tail);
}
