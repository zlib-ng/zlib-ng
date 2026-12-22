/* inftrees.c -- generate Huffman trees for efficient decoding
 * Copyright (C) 1995-2026 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include "zbuild.h"
#include "zmemory.h"
#include "zutil.h"
#include "inftrees.h"
#include "inflate_p.h"
#include "fallback_builtins.h"

#if defined(__SSE2__)
#  include "arch/x86/x86_intrins.h"
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
#  include "arch/arm/neon_intrins.h"
#elif defined(__ALTIVEC__)
#  include "arch/power/power_intrins.h"
#endif

Z_INTERNAL const char PREFIX(inflate_copyright)[] = " inflate 1.3.2 Copyright 1995-2026 Mark Adler ";
/*
  If you use the zlib library in a product, an acknowledgment is welcome
  in the documentation of your product. If for some reason you cannot
  include such an acknowledgment, I would appreciate that you keep this
  copyright string in the executable of your product.
 */

/* Share of the 2^MAX_BITS code space that must sit above MAX_LEN_ROOT_BITS-1 bits before the
   larger literal/length root table is worth building. */
#define ROOT_GROW_MIN_SPACE ((1U << MAX_BITS) / 256)

/* Count number of codes for each code length. */
static inline void count_lengths(uint16_t *lens, int codes, uint16_t *count) {
    /* IBM...made some weird choices for VSX/VMX. Basically vec_ld has an inherent
     * endianness but we don't want to force VSX to be needed */
    static const ALIGNED_(16) uint8_t one[256] = {
        1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1
    };

#if defined(__ALTIVEC__)
    vector unsigned char s1 = vec_splat_u8(0);
    vector unsigned char s2 = vec_splat_u8(0);

    if (codes & 1) {
        s1 = vec_ld(16 * lens[0], one);
        --codes;
        ++lens;
    }

    while (codes) {
        s1 = vec_add(s1, vec_ld(16 * lens[0], one));
        s2 = vec_add(s2, vec_ld(16 * lens[1], one));
        codes -= 2;
        lens += 2;
    }

    vector unsigned short sum_lo = vec_add(vec_unpackh(s1), vec_unpackh(s2));
    vector unsigned short sum_hi = vec_add(vec_unpackl(s1), vec_unpackl(s2));

    vec_st(sum_lo, 0, &count[0]);
    vec_st(sum_hi, 0, &count[8]);

#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
    int sym;
    uint8x16_t s1 = vdupq_n_u8(0);
    uint8x16_t s2 = vdupq_n_u8(0);

    if (codes & 1) {
        s1 = vld1q_u8(&one[16 * lens[0]]);
    }
    for (sym = codes & 1; sym < codes; sym += 2) {
        s1 = vaddq_u8(s1, vld1q_u8(&one[16 * lens[sym]]));
        s2 = vaddq_u8(s2, vld1q_u8(&one[16 * lens[sym+1]]));
    }

    vst1q_u16(&count[0], vaddl_u8(vget_low_u8(s1), vget_low_u8(s2)));
    vst1q_u16(&count[8], vaddl_u8(vget_high_u8(s1), vget_high_u8(s2)));

#elif defined(__SSE2__)
    int sym;
    __m128i s1 = _mm_setzero_si128();
    __m128i s2 = _mm_setzero_si128();

    if (codes & 1) {
        s1 = _mm_load_si128((const __m128i*)&one[16 * lens[0]]);
    }
    for (sym = codes & 1; sym < codes; sym += 2) {
        s1 = _mm_add_epi8(s1, _mm_load_si128((const __m128i*)&one[16 * lens[sym]]));  // vaddq_u8
        s2 = _mm_add_epi8(s2, _mm_load_si128((const __m128i*)&one[16 * lens[sym+1]]));
    }

#  if defined(__AVX2__)
    __m256i w1 = _mm256_cvtepu8_epi16(s1);
    __m256i w2 = _mm256_cvtepu8_epi16(s2);
    __m256i sum = _mm256_add_epi16(w1, w2);

    _mm256_storeu_si256((__m256i*)&count[0], sum);
#  else
    __m128i zero = _mm_setzero_si128();

    __m128i s1_lo = _mm_unpacklo_epi8(s1, zero);
    __m128i s2_lo = _mm_unpacklo_epi8(s2, zero);
    __m128i sum_lo = _mm_add_epi16(s1_lo, s2_lo);
    _mm_storeu_si128((__m128i*)&count[0], sum_lo);

    __m128i s1_hi = _mm_unpackhi_epi8(s1, zero);
    __m128i s2_hi = _mm_unpackhi_epi8(s2, zero);
    __m128i sum_hi = _mm_add_epi16(s1_hi, s2_hi);
    _mm_storeu_si128((__m128i*)&count[8], sum_hi);
#  endif
#else
    int len, sym;
    for (len = 0; len <= MAX_BITS; len++)
        count[len] = 0;
    for (sym = 0; sym < codes; sym++)
        count[lens[sym]]++;
    Z_UNUSED(one);
#endif
}

/* The table entry of each symbol without its code length, which code_entry() adds. The code length
   symbols use the first 19 literal entries. */
#define LIT4(n)  {0, 0, (n)}, {0, 0, (n) + 1}, {0, 0, (n) + 2}, {0, 0, (n) + 3}
#define LIT16(n) LIT4(n), LIT4((n) + 4), LIT4((n) + 8), LIT4((n) + 12)
#define LIT64(n) LIT16(n), LIT16((n) + 16), LIT16((n) + 32), LIT16((n) + 48)

static const code lens_tmpl[288] = {
    LIT64(0), LIT64(64), LIT64(128), LIT64(192),
    {0, 32 + 64, 0},                                            /* end of block */
    {0, 16, 3},   {0, 16, 4},   {0, 16, 5},   {0, 16, 6},       /* extra bits, op, base length */
    {0, 16, 7},   {0, 16, 8},   {0, 16, 9},   {0, 16, 10},
    {1, 16, 11},  {1, 16, 13},  {1, 16, 15},  {1, 16, 17},
    {2, 16, 19},  {2, 16, 23},  {2, 16, 27},  {2, 16, 31},
    {3, 16, 35},  {3, 16, 43},  {3, 16, 51},  {3, 16, 59},
    {4, 16, 67},  {4, 16, 83},  {4, 16, 99},  {4, 16, 115},
    {5, 16, 131}, {5, 16, 163}, {5, 16, 195}, {5, 16, 227},
    {0, 16, 258}, {0, 199, 0},  {0, 75, 0}              /* the last two are invalid */
};
static const code dists_tmpl[32] = {
    {0, 16, 1},     {0, 16, 2},     {0, 16, 3},      {0, 16, 4},    /* extra bits, op, base distance */
    {1, 16, 5},     {1, 16, 7},     {2, 16, 9},      {2, 16, 13},
    {3, 16, 17},    {3, 16, 25},    {4, 16, 33},     {4, 16, 49},
    {5, 16, 65},    {5, 16, 97},    {6, 16, 129},    {6, 16, 193},
    {7, 16, 257},   {7, 16, 385},   {8, 16, 513},    {8, 16, 769},
    {9, 16, 1025},  {9, 16, 1537},  {10, 16, 2049},  {10, 16, 3073},
    {11, 16, 4097}, {11, 16, 6145}, {12, 16, 8193},  {12, 16, 12289},
    {13, 16, 16385}, {13, 16, 24577}, {0, 64, 0},    {0, 64, 0}
};

#if BYTE_ORDER == LITTLE_ENDIAN
#  define CODE_BITS_ONE 0x1U
#  define CODE_OP_ONE   0x100U
#else
#  define CODE_BITS_ONE 0x1000000U
#  define CODE_OP_ONE   0x10000U
#endif

/* The packed table entry of a symbol whose code has len bits in this table. A length or distance, which has
   bit 4 set in op, also gets len in the low bits of op. */
static inline uint32_t code_entry(const code *tmpl, unsigned len) {
    uint32_t entry = zng_memread_4(tmpl);
    return entry + len * (CODE_BITS_ONE | ((entry >> 4) & CODE_OP_ONE));
}

/*
   Build a set of tables to decode the provided canonical Huffman code.
   The code lengths are lens[0..codes-1].  The result starts at *table,
   whose indices are 0..2^bits-1.  work is a writable array of at least
   lens shorts, which is used as a work area.  type is the type of code
   to be generated, CODES, LENS, or DISTS.  On return, zero is success,
   -1 is an invalid code, and +1 means that ENOUGH isn't enough.  table
   on return points to the next available entry's address.  bits is the
   requested root table index bits, and on return it is the actual root
   table index bits.  It will differ if the request is greater than the
   longest code or if it is less than the shortest code.  work returns the
   symbols sorted by code length, and revs their reversed codes.
 */
int Z_INTERNAL zng_inflate_table(codetype type, uint16_t *lens, unsigned codes,
                                 code * *table, unsigned *bits, uint16_t *work, uint16_t *revs) {
    unsigned len;                 /* a code's length in bits */
    unsigned sym;                 /* index of code symbols */
    unsigned min, max;            /* minimum and maximum code lengths */
    unsigned root;                /* number of index bits for root table */
    unsigned curr;                /* number of index bits for current table */
    int left;                     /* number of prefix codes available */
    unsigned used;                /* code entries in table used */
    uint16_t rhuff;               /* Reversed huffman code */
    unsigned huff;                /* Huffman code */
    unsigned incr;                /* for incrementing code, index */
    unsigned fill;                /* index for replicating entries */
    unsigned low;                 /* low bits for current root entry */
    unsigned mask;                /* mask for low root bits */
    code here;                    /* table entry for an incomplete code */
    code *next;                   /* next available space in table */
    const code *tmpl;             /* entries of the symbols, without their code lengths */
    uint16_t ALIGNED_(16) count[MAX_BITS+1]; /* number of codes of each length */
    uint16_t offs[MAX_BITS+1];    /* offsets in table for each length */

    /*
       Process a set of code lengths to create a canonical Huffman code.  The
       code lengths are lens[0..codes-1].  Each length corresponds to the
       symbols 0..codes-1.  The Huffman code is generated by first sorting the
       symbols by length from short to long, and retaining the symbol order
       for codes with equal lengths.  Then the code starts with all zero bits
       for the first code of the shortest length, and the codes are integer
       increments for the same length, and zeros are appended as the length
       increases.  For the deflate format, these bits are stored backwards
       from their more natural integer increment ordering, and so when the
       decoding tables are built in the large loop below, the integer codes
       are incremented backwards.

       This routine assumes, but does not check, that all of the entries in
       lens[] are in the range 0..MAXBITS.  The caller must assure this.
       1..MAXBITS is interpreted as that code length.  zero means that that
       symbol does not occur in this code.

       The codes are sorted by computing a count of codes for each length,
       creating from that a table of starting indices for each length in the
       sorted table, and then entering the symbols in order in the sorted
       table.  The sorted table is work[], with that space being provided by
       the caller.

       The length counts are used for other purposes as well, i.e. finding
       the minimum and maximum length codes, determining if there are any
       codes at all, checking for a valid set of lengths, and looking ahead
       at length counts to determine sub-table sizes when building the
       decoding tables.
     */

    /* accumulate lengths for codes (assumes lens[] all in 0..MAXBITS) */
    count_lengths(lens, codes, count);

    /* bound code lengths, force root to be within code lengths */
    root = *bits;
    for (max = MAX_BITS; max >= 1; max--)
        if (count[max] != 0) break;
    root = MIN(root, max);
    if (UNLIKELY(max == 0)) {           /* no symbols to code at all */
        here.op = (unsigned char)64;    /* invalid code marker */
        here.bits = (unsigned char)1;
        here.val = (uint16_t)0;
        *(*table)++ = here;             /* make a table to force an error */
        *(*table)++ = here;
        *bits = 1;
        return 0;     /* no symbols, but wait for decoding to report error */
    }
    for (min = 1; min < max; min++)
        if (count[min] != 0) break;
    root = MAX(root, min);

    /* Growing root doubles the table build and its footprint, a cost paid once per block, but it
       only pays off on the symbols that exceed the smaller root. Weighting count[] by the code
       space each length occupies estimates how often that happens, without decoding the block. */
    if (type == LENS && root == MAX_LEN_ROOT_BITS) {
        unsigned space = 0;
        for (len = root; len <= MAX_BITS; len++)
            space += (unsigned)count[len] << (MAX_BITS - len);
        if (space < ROOT_GROW_MIN_SPACE)
            root--;
    }

    /* check for an over-subscribed or incomplete set of lengths */
    left = 1;
    for (len = 1; len <= MAX_BITS; len++) {
        left <<= 1;
        left -= count[len];
        if (left < 0) return -1;        /* over-subscribed */
    }
    if (left > 0 && (type == CODES || max != 1))
        return -1;                      /* incomplete set */

    /* generate offsets into symbol table for each length for sorting */
    offs[1] = 0;
    for (len = 1; len < MAX_BITS; len++)
        offs[len + 1] = offs[len] + count[len];

    /* sort symbols by length, by symbol order within each length */
    for (sym = 0; sym < codes; sym++)
        if (lens[sym] != 0) work[offs[lens[sym]]++] = (uint16_t)sym;

    /*
       Create and fill in decoding tables.  The code being used is huff with
       length len, and the table being filled is at next and has curr index
       bits.

       root is the number of index bits for the root table.  Codes of up to
       root bits go in the root table, with huff as their index.  When len
       exceeds root, sub-tables are created pointed to by the root entry with
       an index of the low root bits of huff.  This is saved in low to check
       for when a new sub-table should be started.  The index in a sub-table is
       huff without its low root bits.  For codes where len is less than
       root + curr, those top root + curr - len bits are incremented through
       all values to fill the sub-table with replicated entries.

       When a new sub-table is needed, it is necessary to look ahead in the
       code lengths to determine what size sub-table is needed.  The length
       counts are used for this, and so count[] is decremented as codes are
       entered in the sub-tables.

       used keeps track of how many table entries have been allocated from the
       provided *table space.  It is checked for LENS and DIST tables against
       the constants ENOUGH_LENS and ENOUGH_DISTS to guard against changes in
       the initial root table size constants.  See the comments in inftrees.h
       for more information.

       sym increments through all symbols, and the loops terminate when all
       codes of length max, i.e. all codes, have been processed.  This routine
       permits incomplete codes, so the code after the loops fills in the rest
       of the decoding tables with invalid code markers.
     */

    /* code_entry() and the fill below handle each entry as a single uint32_t. */
    Assert(sizeof(code) == 4, "code entry must be exactly 4 bytes");

    /* set up for code type */
    tmpl = type == DISTS ? dists_tmpl : lens_tmpl;

    /* initialize state for loop */
    rhuff = 0;                  /* starting code, reversed */
    huff = 0;                   /* starting code */
    sym = 0;                    /* starting code symbol */
    len = min;                  /* starting code length */
    next = *table;              /* current table to fill in */
    curr = root;                /* current table index bits */
    low = (unsigned)(-1);       /* trigger new sub-table when len > root */
    used = 1U << root;          /* use root table entries */
    mask = used - 1;            /* mask for comparing low */

    /* check available table space */
    if ((type == LENS && used > ENOUGH_LENS) ||
        (type == DISTS && used > ENOUGH_DISTS))
        return 1;

    /* Codes of up to root bits go in the root table once each. Copying the table so far to its upper half
       after each length repeats those entries for the next one. */
    for (; len <= root; len++) {
        for (unsigned n = count[len]; n > 0; n--) {
            zng_memwrite_4(&next[huff], code_entry(&tmpl[work[sym]], len));
            revs[sym++] = (uint16_t)huff;
            /* backwards increment the len-bit code huff */
            rhuff = (uint16_t)(rhuff + (0x8000u >> (len - 1)));
            huff = zng_bitreverse16(rhuff);
        }
        if (len < root)
            memcpy(next + ((size_t)1 << len), next, sizeof(code) << len);
    }

    /* Longer codes go in sub-tables */
    for (; len <= max; len++) {
        for (; count[len] > 0; count[len]--) {
            /* create new sub-table if needed */
            if ((huff & mask) != low) {
                /* increment past last table */
                next += (size_t)1 << curr;

                /* determine length of next table */
                curr = len - root;
                left = (int)(1 << curr);
                while (curr + root < max) {
                    left -= count[curr + root];
                    if (left <= 0)
                        break;
                    curr++;
                    left <<= 1;
                }

                /* check for enough space */
                used += 1U << curr;
                if ((type == LENS && used > ENOUGH_LENS) || (type == DISTS && used > ENOUGH_DISTS))
                    return 1;

                /* point entry in root table to sub-table */
                low = huff & mask;
                (*table)[low].op = (unsigned char)curr;
                (*table)[low].bits = (unsigned char)root;
                (*table)[low].val = (uint16_t)(next - *table);
            }

            /* replicate for those indices with low len bits equal to huff */
            uint32_t entry = code_entry(&tmpl[work[sym]], len - root);
            revs[sym++] = (uint16_t)huff;
            code *base_ptr = next + (huff >> root);
            unsigned step4;
            incr = 1U << (len - root);
            fill = 1U << curr;
            step4 = incr << 2;
            /* Unroll by four so the slot addresses are independent. */
            while (fill >= step4) {
                zng_memwrite_4(&base_ptr[fill - 1 * incr], entry);
                zng_memwrite_4(&base_ptr[fill - 2 * incr], entry);
                zng_memwrite_4(&base_ptr[fill - 3 * incr], entry);
                zng_memwrite_4(&base_ptr[fill - 4 * incr], entry);
                fill -= step4;
            }
            while (fill != 0) {
                fill -= incr;
                zng_memwrite_4(&base_ptr[fill], entry);
            }

            /* backwards increment the len-bit code huff */
            rhuff = (uint16_t)(rhuff + (0x8000u >> (len - 1)));
            huff = zng_bitreverse16(rhuff);
        }
    }

    /* fill in remaining table entry if code is incomplete (guaranteed to have
       at most one remaining entry, since if the code is incomplete, the
       maximum code length that was allowed to get this far is one bit) */
    if (UNLIKELY(huff != 0)) {
        here.op = (unsigned char)64;            /* invalid code marker */
        here.bits = (unsigned char)max;
        here.val = (uint16_t)0;
        next[huff] = here;
    }

    /* set return parameters */
    *table += used;
    *bits = root;
    return 0;
}

#ifdef WHOLE_TABLE
/* Bit positions of the whole_code fields in an entry stored as one uint64_t */
#if BYTE_ORDER == LITTLE_ENDIAN
#  define WHOLE_AT(little, big) (little)
#else
#  define WHOLE_AT(little, big) (big)
#endif
#define WHOLE_CODE   WHOLE_AT(0, 32)
#define WHOLE_LIT1   WHOLE_AT(0, 56)
#define WHOLE_LIT2   WHOLE_AT(8, 48)
#define WHOLE_LOW    WHOLE_AT(0, 48)
#define WHOLE_BASE   WHOLE_AT(16, 32)
#define WHOLE_BEFORE WHOLE_AT(32, 24)
#define WHOLE_TOTAL  WHOLE_AT(40, 16)
#define WHOLE_COUNT  WHOLE_AT(48, 8)
#define WHOLE_ADV    WHOLE_AT(56, 0)

/* A length code together with one value of its extra bits */
typedef struct {
    uint16_t rev;       /* the reversed code and the extra bits */
    uint8_t bits;
    uint8_t length;
    uint64_t part;      /* what it adds to an entry */
} whole_length;

/* A distance code */
typedef struct {
    uint16_t rev;       /* the reversed code */
    uint16_t most;      /* longest match it allows in a whole entry */
    uint64_t part;      /* what it adds to an entry */
} whole_distance;

static inline uint64_t whole_split(const code *here) {
    return (uint64_t)zng_memread_4(here) << WHOLE_CODE | (uint64_t)WHOLE_SPLIT << WHOLE_TOTAL;
}

/* The entry of n literals that take bits bits, without the literals */
static inline uint64_t whole_literals(unsigned n, unsigned bits) {
    return (uint64_t)(uint16_t)(n - WHOLE_AWAY) << WHOLE_BASE | (uint64_t)63 << WHOLE_BEFORE |
           (uint64_t)bits << WHOLE_TOTAL | (uint64_t)n << WHOLE_COUNT | (uint64_t)n << WHOLE_ADV;
}

static inline void whole_put(whole_code *Z_RESTRICT entries, uint8_t *Z_RESTRICT totals, unsigned index,
                             uint64_t entry, unsigned total) {
    zng_memwrite_8(&entries[index], entry);
    totals[index] = (uint8_t)(total >= WHOLE_SPLIT ? WHOLE_SPLIT_FLAG : total);
}

/*
   Build whole from the code lengths of the literal/length code, lens[0..nlen-1],
   and of the distance code, lens[nlen..nlen+ndist-1].  lcode, lenbits, sorted
   and revs are what zng_inflate_table() returned for the literal/length code.

   Each index gets two literals or one when their codes fit in WHOLE_BITS bits,
   or a match when its length code, length extra bits and distance code fit, it
   has at most WHOLE_LONGEST bytes, and no distance of its distance code is
   shorter than that.  Every other index gets a split entry.

   Entries go in by the number of index bits they use.  Before those of len bits,
   the table so far is copied to its upper half, which repeats every shorter
   entry for all values of the bits after it.
 */
void Z_INTERNAL zng_inflate_whole(whole_table *whole, const uint16_t *lens, unsigned nlen, unsigned ndist,
                                  const code *lcode, unsigned lenbits, const uint16_t *sorted, const uint16_t *revs) {
    uint16_t ALIGNED_(16) count[MAX_BITS + 1];      /* number of codes of each length */
    uint16_t ALIGNED_(16) lits[MAX_BITS + 1];       /* number of those that are literals */
    /* For each number of bits, where these start in sorted, others, lengths and dists */
    uint16_t sorted_at[MAX_BITS + 2], other_at[MAX_BITS + 2], length_at[MAX_BITS + 2], dist_at[MAX_BITS + 2];
    uint16_t put[MAX_BITS + 2];                     /* where the next one goes */
    uint16_t others[32];                            /* reversed codes of the symbols that aren't literals */
    uint64_t other_entry[32];                       /* their split entries */
    whole_length lengths[WHOLE_LONGEST], found[WHOLE_LONGEST];
    whole_distance dists[30];
    uint16_t dcount[MAX_BITS + 1] = {0};            /* number of distance codes of each length */
    uint16_t dcode[MAX_BITS + 1];                   /* next distance code of each length */
    const uint16_t *dlens = lens + nlen;
    whole_code *Z_RESTRICT entries = whole->entry;
    uint8_t *Z_RESTRICT totals = whole->total;
    unsigned size = 1U << WHOLE_BITS, lmask = (1U << lenbits) - 1;
    unsigned nlengths = 0, len, sym, i, j;
    int left = 1;

    count_lengths((uint16_t *)lens, 256, lits);
    count_lengths((uint16_t *)lens + 256, (int)nlen - 256, count);
    sorted_at[1] = other_at[1] = 0;
    for (len = 1; len <= MAX_BITS; len++) {
        other_at[len + 1] = (uint16_t)(other_at[len] + (len <= WHOLE_BITS ? count[len] : 0));
        count[len] = (uint16_t)(count[len] + lits[len]);
        sorted_at[len + 1] = (uint16_t)(sorted_at[len] + count[len]);
        left = (left << 1) - count[len];
    }

    /* an incomplete code leaves indexes without a symbol */
    if (UNLIKELY(left != 0)) {
        for (i = 0; i < size; i++)
            whole_put(entries, totals, i, whole_split(&lcode[i & lmask]), WHOLE_SPLIT);
    }

    /* In sorted, the literals of each code length come first and the other symbols follow in order, so
       lengths ends up in order of match length for each number of bits */
    memcpy(put, other_at, sizeof(put));
    memset(length_at, 0, sizeof(length_at));
    for (sym = 256; sym < nlen; sym++) {
        len = lens[sym];
        if (len == 0 || len > WHOLE_BITS)
            continue;
        i = put[len]++;
        unsigned rev = revs[sorted_at[len] + lits[len] + i - other_at[len]];
        others[i] = (uint16_t)rev;
        if (sym == 256 || sym > 285) {
            other_entry[i] = whole_split(&lcode[rev & lmask]);
            continue;
        }
        unsigned extra = lens_tmpl[sym].bits, base = lens_tmpl[sym].val, bits = len + extra;
        other_entry[i] = (uint64_t)((1U << extra) - 1) << WHOLE_LOW | (uint64_t)base << WHOLE_BASE |
                         (uint64_t)len << WHOLE_BEFORE | (uint64_t)(WHOLE_SPLIT + bits) << WHOLE_TOTAL;
        for (j = 0; j < 1U << extra && base + j <= WHOLE_LONGEST && bits < WHOLE_BITS; j++) {
            whole_length *l = &found[nlengths++];
            l->rev = (uint16_t)(rev | j << len);
            l->bits = (uint8_t)bits;
            l->length = (uint8_t)(base + j);
            l->part = (uint64_t)bits << WHOLE_BEFORE | (uint64_t)bits << WHOLE_TOTAL | (uint64_t)(base + j) << WHOLE_ADV;
            length_at[bits + 1]++;
        }
    }
    for (len = 1; len <= MAX_BITS; len++)
        length_at[len + 1] = (uint16_t)(length_at[len + 1] + length_at[len]);
    memcpy(put, length_at, sizeof(put));
    for (i = 0; i < nlengths; i++)
        lengths[put[found[i].bits]++] = found[i];

    memset(dist_at, 0, sizeof(dist_at));
    for (sym = 0; sym < ndist; sym++) {
        len = dlens[sym];
        dcount[len]++;
        if (sym < 30 && len != 0 && len < WHOLE_BITS)
            dist_at[len + 1]++;
    }
    dcode[0] = dcount[0] = 0;
    for (len = 1; len <= MAX_BITS; len++) {
        dcode[len] = (uint16_t)((dcode[len - 1] + dcount[len - 1]) << 1);
        dist_at[len + 1] = (uint16_t)(dist_at[len + 1] + dist_at[len]);
    }
    memcpy(put, dist_at, sizeof(put));
    for (sym = 0; sym < ndist; sym++) {
        len = dlens[sym];
        if (len == 0)
            continue;
        unsigned rev = zng_bitreverse16(dcode[len]++) >> (16 - len);
        if (sym >= 30 || len >= WHOLE_BITS)
            continue;
        unsigned extra = dists_tmpl[sym].bits, base = dists_tmpl[sym].val;
        whole_distance *d = &dists[put[len]++];
        d->rev = (uint16_t)rev;
        d->most = (uint16_t)MIN(base, WHOLE_LONGEST);
        d->part = (uint64_t)(uint16_t)~((1U << extra) - 1) << WHOLE_LOW | (uint64_t)(uint16_t)(0U - base) << WHOLE_BASE |
                  (uint64_t)len << WHOLE_BEFORE | (uint64_t)(len + extra) << WHOLE_TOTAL;
    }

    for (len = 1; len <= WHOLE_BITS; len++) {
        if (len > 1) {
            unsigned half = 1U << (len - 1);
            memcpy(entries + half, entries, sizeof(whole_code) * half);
            memcpy(totals + half, totals, half);
        }

        /* one literal */
        uint64_t entry = whole_literals(1, len);
        for (i = sorted_at[len]; i < sorted_at[len] + (unsigned)lits[len]; i++)
            whole_put(entries, totals, revs[i], entry | (uint64_t)sorted[i] << WHOLE_LIT1, len);

        /* two literals, the first with a code of first bits */
        entry = whole_literals(2, len);
        for (unsigned first = 1; first < len; first++) {
            unsigned second = len - first;
            if (lits[first] == 0)
                continue;
            for (j = sorted_at[second]; j < sorted_at[second] + (unsigned)lits[second]; j++) {
                uint64_t both = entry | (uint64_t)sorted[j] << WHOLE_LIT2;
                unsigned high = (unsigned)revs[j] << first;
                for (i = sorted_at[first]; i < sorted_at[first] + (unsigned)lits[first]; i++)
                    whole_put(entries, totals, high | revs[i], both | (uint64_t)sorted[i] << WHOLE_LIT1, len);
            }
        }

        /* the end of block and the length codes, until a whole match replaces them */
        for (i = other_at[len]; i < other_at[len + 1]; i++)
            whole_put(entries, totals, others[i], other_entry[i], WHOLE_SPLIT);

        /* matches, the length with first bits */
        for (unsigned first = 1; first < len; first++) {
            unsigned second = len - first;
            if (length_at[first] == length_at[first + 1])
                continue;
            for (j = dist_at[second]; j < dist_at[second + 1]; j++) {
                const whole_distance *d = &dists[j];
                unsigned high = (unsigned)d->rev << first, total = first + (uint8_t)(d->part >> WHOLE_TOTAL);
                for (i = length_at[first]; i < length_at[first + 1] && lengths[i].length <= d->most; i++)
                    whole_put(entries, totals, high | lengths[i].rev, d->part + lengths[i].part, total);
            }
        }
    }

    /* codes that don't fit in the index */
    for (i = sorted_at[WHOLE_BITS + 1]; i < sorted_at[MAX_BITS + 1]; i++) {
        unsigned index = revs[i] & (size - 1);
        whole_put(entries, totals, index, whole_split(&lcode[index & lmask]), WHOLE_SPLIT);
    }
}
#endif
