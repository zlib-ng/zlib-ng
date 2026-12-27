#ifndef INFTREES_H_
#define INFTREES_H_

/* inftrees.h -- header to use inftrees.c
 * Copyright (C) 1995-2026 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

/* WARNING: this file should *not* be used by applications. It is
   part of the implementation of the compression library and is
   subject to change. Applications should only use zlib.h.
 */

/* Structure for decoding tables.  Each entry provides either the
   information needed to do the operation requested by the code that
   indexed that table entry, or it provides a pointer to another
   table that indexes more bits of the code.  op indicates whether
   the entry is a pointer to another table, a literal, a length or
   distance, an end-of-block, or an invalid code.  For a table
   pointer, the low four bits of op is the number of index bits of
   that table.  For a length or distance, the low four bits of op
   is the number of extra bits to get after the code.  bits is
   the number of bits in this code or part of the code to drop off
   of the bit buffer.  val is the actual byte to output in the case
   of a literal, the base length or distance, or the offset from
   the current table to the next table.  Each entry is four bytes. */
typedef struct {
    unsigned char bits;       /* bits in this part of the code */
    unsigned char op;         /* operation, extra bits, table bits */
    uint16_t val;             /* offset in table or code value */
} code;

/* op values as set by inflate_table():
    00000000 - literal
    0000tttt - table link, tttt != 0 is the number of table index bits
    0001eeee - length or distance, eeee is the number of non-extra bits
    01100000 - end of block
    01000000 - invalid code
 */

/* Maximum size of the dynamic table.  The maximum number of code structures is
   2932, which is the sum of 2340 for literal/length codes and 592 for distance
   codes.  These values were found by exhaustive searches using the program
   examples/enough.c found in the zlib distributions.  The arguments to that
   program are the number of symbols, the initial root table size, and the
   maximum bit length of a code.  "enough 286 11 15" for literal/length codes
   returns 2340, and "enough 30 9 15" for distance codes returns 592.
   The initial root table size (11 or 9) is MAX_LEN_ROOT_BITS in zutil.h and the
   distbits assignment in inflate.c and infback.c.  If the root table size is
   changed, then these maximum sizes would be need to be recalculated and
   updated. */
#ifndef PKZIP_BUG_WORKAROUND
#  define ENOUGH_LENS 2340
#  define ENOUGH_DISTS 592
#else
/* That workaround permits 288 literal/length codes and 32 distance codes.
   "enough 288 11 15" returns 2342, and "enough 32 9 15" returns 594. */
#  define ENOUGH_LENS 2342
#  define ENOUGH_DISTS 594
#endif
#define ENOUGH (ENOUGH_LENS+ENOUGH_DISTS)

/* Type of code to build for inflate_table() */
typedef enum {
    CODES,
    LENS,
    DISTS
} codetype;

int Z_INTERNAL zng_inflate_table (codetype type, uint16_t *lens, unsigned codes,
                                  code * *table, unsigned *bits, uint16_t *work, uint16_t *revs);

/* The whole table takes 36 KB of each inflate stream. INFLATE_STRICT checks distances that it doesn't. */
#if !defined(NO_WHOLE_TABLE) && !defined(INFLATE_STRICT)
#  define WHOLE_TABLE
#endif

#ifdef WHOLE_TABLE
/* An entry that inflate_fast() writes without a branch on what it holds: one or two literals,
   or a match of up to WHOLE_LONGEST bytes whose distance is at least its length.

   Any other index has a split entry. One for a length code has total WHOLE_SPLIT + the bits of
   the code and its extra bits, and describes the length instead of the distance. The rest have
   total WHOLE_SPLIT, and their first four bytes are the root entry of lencode. */
typedef struct {
    uint16_t low;       /* the literals, or the inverted mask of the distance extra bits;
                           the mask of the length extra bits in a split entry */
    uint16_t base;      /* added to out for the copy source: minus the distance base, or count - WHOLE_AWAY
                           for literals; the length base in a split entry */
    uint8_t before;     /* bits ahead of the extra bits, 63 for literals */
    uint8_t total;      /* bits the entry takes */
    uint8_t count;      /* number of literals */
    uint8_t adv;        /* bytes the entry writes */
} whole_code;

#define WHOLE_BITS 12           /* index bits, more than the root of lencode to fit more matches */
#define WHOLE_LONGEST 32
#define WHOLE_FARTHEST 32768    /* longest distance of a whole entry */
#define WHOLE_NEAR 4096         /* output of a call before the table is used, when the window holds data */
#define WHOLE_MORE_HAVE 4       /* input bytes a whole entry before the full decode can use */
#define WHOLE_AWAY 128          /* literals copy from this far back, to bytes that later entries overwrite */
#define WHOLE_SPLIT 128
#define WHOLE_SPLIT_FLAG 64     /* marks a split entry in the total array */

/* The decode loop waits on each entry's total to find the next one, so the totals also have an array
   of their own, small enough to stay in the L1 cache. */
typedef struct {
    whole_code entry[1U << WHOLE_BITS];
    uint8_t total[1U << WHOLE_BITS];
} whole_table;

void Z_INTERNAL zng_inflate_whole(whole_table *whole, const uint16_t *lens, unsigned nlen, unsigned ndist,
                                  const code *lcode, unsigned lenbits, const uint16_t *sorted, const uint16_t *revs);
#endif

#endif /* INFTREES_H_ */
