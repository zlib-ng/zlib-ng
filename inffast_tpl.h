/* inffast.c -- fast decoding
 * Copyright (C) 1995-2017 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include "zbuild.h"
#include "zutil.h"
#include "inftrees.h"
#include "inflate.h"
#include "inflate_p.h"
#include "functable.h"

/*
   Decode literal, length, and distance codes and write out the resulting
   literal and match bytes until either not enough input or output is
   available, an end-of-block is encountered, or a data error is encountered.
   When large enough input and output buffers are supplied to inflate(), for
   example, a 16K input buffer and a 64K output buffer, more than 95% of the
   inflate execution time is spent in this routine.

   Entry assumptions:

        state->mode == LEN
        strm->avail_in >= INFLATE_FAST_MIN_HAVE
        strm->avail_out >= INFLATE_FAST_MIN_LEFT
        start >= strm->avail_out
        state->bits <= 32

   On return, state->mode is one of:

        LEN -- ran out of enough output space or enough available input
        TYPE -- reached end of block code, inflate() to interpret next block
        BAD -- error in block data

   Notes:

    - The maximum input bits used by a length/distance pair is 15 bits for the
      length code, 5 bits for the length extra, 15 bits for the distance code,
      and 13 bits for the distance extra.  This totals 48 bits, or six bytes.
      Therefore if strm->avail_in >= 6, then there is enough input to avoid
      checking for available input while decoding.

    - On some architectures, it can be significantly faster (e.g. up to 1.2x
      faster on x86_64) to load from strm->next_in 64 bits, or 8 bytes, at a
      time, so INFLATE_FAST_MIN_HAVE == 8.

    - The maximum bytes that a single length/distance pair can output is 258
      bytes, which is the maximum length that can be coded.  inflate_fast()
      requires strm->avail_out >= 258 for each loop to avoid checking for
      output space.
 */

#if defined(WHOLE_TABLE) && !defined(USE_SAFE_MODE) && !defined(USE_WHOLE)
/* inflate_fast_whole() is a function of its own, so its variables take no registers from inflate_fast() */
#  ifdef USE_NARROW_COPY
#    define NARROW 1
#    define INFLATE_FAST_WHOLE inflate_fast_whole_narrow
#  else
#    define NARROW 0
#    define INFLATE_FAST_WHOLE inflate_fast_whole
#  endif
#  define USE_WHOLE
#  include "inffast_tpl.h"
#  undef USE_WHOLE
#  define CALL_WHOLE
#endif

#if defined(USE_WHOLE) && !defined(WHOLE_INDEX)
/* The index of the next whole entry. With BMI2 it takes one instruction when the bit count is in a register. */
#if defined(__BMI2__) && defined(__x86_64__)
#  define WHOLE_INDEX_SETUP() uint64_t wbits = WHOLE_BITS; Z_TOUCH(wbits)
#  define WHOLE_INDEX(h) ((size_t)__builtin_ia32_bzhi_di((h), wbits))
#else
#  define WHOLE_INDEX_SETUP() do {} while (0)
#  define WHOLE_INDEX(h) ((size_t)((h) & ((1U << WHOLE_BITS) - 1)))
#endif

/* The total array is too far from the start of the table for one load to reach, except on x86 */
#ifdef ARCH_X86
#  define WHOLE_TOTAL_SETUP() do {} while (0)
#  define WHOLE_TOTAL(at) wcode->total[at]
#else
#  define WHOLE_TOTAL_SETUP() const uint8_t *wtotal = wcode->total; Z_TOUCH(wtotal)
#  define WHOLE_TOTAL(at) wtotal[at]
#endif

/* Copy 32 bytes, loading all of them before storing any, so a source that overlaps the
   destination still gives the bytes ahead of it. The literals at out2 go in between, so a match's
   own loads don't wait on them; the copy overwrites what the 8-byte write puts past them. */
static inline void wholecopy(uint8_t *out, const uint8_t *from, uint8_t *out2, uint64_t lits) {
    chunk_t c0, c1, c2, c3;
    Assert(CHUNKSIZE() == 8 || CHUNKSIZE() == 16 || CHUNKSIZE() == 32, "chunk size");
    loadchunk(from, &c0);
    if (CHUNKSIZE() < 32)
        loadchunk(from + sizeof(chunk_t), &c1);
    if (CHUNKSIZE() < 16) {
        loadchunk(from + 16, &c2);
        loadchunk(from + 24, &c3);
    }
#if BYTE_ORDER == BIG_ENDIAN
    lits <<= 48;        /* the literals are the low two bytes, which go first */
#endif
    zng_memwrite_8(out2, lits);
    storechunk(out, &c0);
    if (CHUNKSIZE() < 32)
        storechunk(out + sizeof(chunk_t), &c1);
    if (CHUNKSIZE() < 16) {
        storechunk(out + 16, &c2);
        storechunk(out + 24, &c3);
    }
}

/* Copy a match of up to 32 bytes from at least its length back, for CPUs where unaligned chunks are slow.
   Z_TOUCH() stops the compiler from joining two loads. */
static inline void wholecopy_narrow(uint8_t *out, const uint8_t *from, size_t len) {
    uint64_t c0 = zng_memread_8(from), c1 = zng_memread_8(from + 8);
    Z_TOUCH(c0);
    Z_TOUCH(c1);
    zng_memwrite_8(out, c0);
    zng_memwrite_8(out + 8, c1);
    if (UNLIKELY(len > 16)) {
        c0 = zng_memread_8(from + 16);
        c1 = zng_memread_8(from + 24);
        Z_TOUCH(c0);
        Z_TOUCH(c1);
        zng_memwrite_8(out + 16, c0);
        zng_memwrite_8(out + 24, c1);
    }
}

/* Where a whole entry may copy from: anywhere without a check, this call's output, or that and the window */
#define WHOLE_ANY 0
#define WHOLE_OUTPUT 1
#define WHOLE_WINDOW 2

/* Write one whole entry and drop its bits, or return 0 and change nothing when the entry needs the
   full decode or copies from elsewhere than where allows. */
static Z_FORCEINLINE int whole_entry(const whole_code *w, size_t total, unsigned char **out,
                                     const unsigned char *beg, uint64_t *hold, bits_t *bits, int where,
                                     uintptr_t oldest, uintptr_t shift, int narrow) {
    /* Read every field before the copy, whose stores the compiler can't tell apart from the table */
    size_t count = w->count, adv = w->adv;
    intptr_t low = (int16_t)w->low;    /* sign-extended, so ~low is the mask */
    if (narrow && count != 0) {        /* literals need no copy */
        zng_memwrite_2(*out, (uint16_t)low);
        *out += count;
        *hold >>= total;
        *bits -= (bits_t)total;
        return 1;
    }
    if (LIKELY((total & WHOLE_SPLIT_FLAG) == 0)) {
        /* Doesn't wrap, since inflate_fast() calls inflate_fast_whole() only when beg is above any distance */
        uintptr_t from = (uintptr_t)*out + (uintptr_t)(intptr_t)(int16_t)w->base - ((size_t)(*hold >> w->before) & ~(size_t)low);
        /* A source before beg has to be in the newer part of the window, and not run on into the output */
        int fits = where == WHOLE_ANY || (where == WHOLE_OUTPUT ? from >= (uintptr_t)beg :
            (from >= oldest) & ((uintptr_t)beg - 1 - from >= adv - 1));
        if (LIKELY(fits)) {
            if (where == WHOLE_WINDOW)
                from += from < (uintptr_t)beg ? shift : 0;
            if (narrow)
                wholecopy_narrow(*out, (const uint8_t *)from, adv);
            else
                wholecopy(*out + count, (const uint8_t *)from, *out, (uint64_t)low);
            *out += adv;
            *hold >>= total;
            *bits -= (bits_t)total;
            return 1;
        }
    }
    return 0;
}

#endif

#ifdef USE_WHOLE
static Z_NOINLINE void INFLATE_FAST_WHOLE(PREFIX3(stream) *strm, uint32_t start) {
#else
void Z_INTERNAL INFLATE_FAST(PREFIX3(stream) *strm, uint32_t start) {
#endif
    /* start: inflate()'s starting value for strm->avail_out */
    struct inflate_state *state;
    z_const unsigned char *in;  /* local strm->next_in */
    const unsigned char *last;  /* have enough input while in < last */
    unsigned char *out;         /* local strm->next_out */
    unsigned char *beg;         /* inflate()'s initial strm->next_out */
    unsigned char *end;         /* while out < end, enough space available */
    unsigned char *safe;        /* can use chunkcopy provided out < safe */
    unsigned char *window;      /* allocated sliding window, if wsize != 0 */
    unsigned wsize;             /* window size or zero if not using window */
    unsigned whave;             /* valid bytes in the window */
    unsigned wnext;             /* window write index */

    /* hold is a local copy of strm->hold. By default, hold satisfies the same
       invariants that strm->hold does, namely that (hold >> bits) == 0. This
       invariant is kept by loading bits into hold one byte at a time, like:

       hold |= next_byte_of_input << bits; in++; bits += 8;

       If we need to ensure that bits >= 15 then this code snippet is simply
       repeated. Over one iteration of the outermost do/while loop, this
       happens up to six times (48 bits of input), as described in the NOTES
       above.

       However, on some little endian architectures, it can be significantly
       faster to load 64 bits once instead of 8 bits six times:

       if (bits <= 16) {
         hold |= next_8_bytes_of_input << bits; in += 6; bits += 48;
       }

       Unlike the simpler one byte load, shifting the next_8_bytes_of_input
       by bits will overflow and lose those high bits, up to 2 bytes' worth.
       The conservative estimate is therefore that we have read only 6 bytes
       (48 bits). Again, as per the NOTES above, 48 bits is sufficient for the
       rest of the iteration, and we will not need to load another 8 bytes.

       Inside this function, we no longer satisfy (hold >> bits) == 0, but
       this is not problematic, even if that overflow does not land on an 8 bit
       byte boundary. Those excess bits will eventually shift down lower as the
       Huffman decoder consumes input, and when new input bits need to be loaded
       into the bits variable, the same input bits will be or'ed over those
       existing bits. A bitwise or is idempotent: (a | b | b) equals (a | b).
       Note that we therefore write that load operation as "hold |= etc" and not
       "hold += etc".

       Outside that loop, at the end of the function, hold is bitwise and'ed
       with (1<<bits)-1 to drop those excess bits so that, on function exit, we
       keep the invariant that (state->hold >> state->bits) == 0.
    */
    bits_t bits;                /* local strm->bits */
    uint64_t hold;              /* local strm->hold */
    unsigned lmask;             /* mask for first level of length codes */
    unsigned dmask;             /* mask for first level of distance codes */
    code const *lcode;          /* local strm->lencode */
    code const *dcode;          /* local strm->distcode */
    code here;                  /* retrieved table entry */
#ifdef USE_WHOLE
    whole_table const *wcode;   /* local &state->whole */
    uintptr_t in_cap, out_cap;  /* the bounds of a pass count, rounded up to whole passes */
    uintptr_t far;              /* past this, no whole entry reaches back before beg */
    size_t newer;               /* bytes in the newer part of the window, which starts at window */
    uintptr_t oldest;           /* where that part would start if it ended at beg */
    uintptr_t shift;            /* from there to window */
    const whole_code *w;        /* retrieved whole entry */
#endif
    unsigned op;                /* code bits, operation, extra bits, or */
                                /*  window position, window bytes to copy */
    unsigned len;               /* match length, unused bytes */
    unsigned char *from;        /* where to copy match from */
    unsigned dist;              /* match distance */
    uint64_t old;               /* look-behind buffer for extra bits */

    /* copy state to local variables */
    state = (struct inflate_state *)strm->state;
    in = strm->next_in;
    last = in + (strm->avail_in - (INFLATE_FAST_MIN_HAVE - 1));
    out = strm->next_out;
    beg = out - (start - strm->avail_out);
    safe = out + strm->avail_out;
#ifdef USE_SAFE_MODE
    end = safe - INFLATE_FAST_MIN_SAFE + 1;
#else
    end = safe - INFLATE_FAST_MIN_LEFT + 1;
#endif
#ifdef CALL_WHOLE
    /* There is input and output for one more whole entry than inflate_fast() needs, and beg is above any distance */
    if (state->whole_on && strm->avail_in >= INFLATE_FAST_MIN_HAVE + WHOLE_MORE_HAVE &&
        strm->avail_out >= INFLATE_FAST_MIN_LEFT + WHOLE_LONGEST && (uintptr_t)beg > WHOLE_FARTHEST) {
        INFLATE_FAST_WHOLE(strm, start);
        return;
    }
#endif
    wsize = state->wsize;
    whave = state->whave;
    wnext = state->wnext;
    window = state->window;
    hold = state->hold;
    bits = (bits_t)state->bits;
    lcode = state->lencode;
    dcode = state->distcode;
#ifdef USE_WHOLE
    wcode = &state->whole;
    Z_TOUCH(wcode);     /* keep the table pointer in a register, not rebuilt from state each lookup */
    /* one more whole entry before the full decode, and the refill after it */
    last -= WHOLE_MORE_HAVE;
    end -= WHOLE_LONGEST;
    in_cap = (uintptr_t)last + 7;
    out_cap = (uintptr_t)end + 2 * WHOLE_LONGEST - 1;
    far = (uintptr_t)beg + WHOLE_FARTHEST;
    newer = wnext == 0 ? whave : wnext;
    oldest = (uintptr_t)beg - newer;
    shift = (uintptr_t)window - oldest;
#endif
    lmask = (1U << state->lenbits) - 1;
    dmask = (1U << state->distbits) - 1;

    /* Ensure enough bits for the first length table lookup. Every refill after
       this one is issued behind a table lookup that only needs bits already in
       hold, so the refill's load latency overlaps with the table load instead
       of feeding it. */
    REFILL();

#if defined(USE_SAFE_MODE) && !defined(HAVE_MASKED_READWRITE)
    /* inflateBack() keeps its window right after out, so only inflate() may write past a match */
    unsigned char *room = beg == window || safe - out < 32 ? NULL : safe - 31;
#  define COPY_SAFE(from, n) (out = LIKELY((n) <= 32 && out < room && (uintptr_t)out - (uintptr_t)(from) >= 32) \
        ? (memcpy(out, (from), 32), out + (n)) : chunkcopy_safe(out, (from), (n), safe))
#endif

    /* decode literals and length/distances until end-of-block or not enough
       input data or output space */
    do {
        /* The lookups here need the next WHOLE_BITS input bits in hold, or MAX_LEN_ROOT_BITS
           without whole entries. A refill puts 64 input bits in hold and leaves bits from 56 to
           63, so hold always has more input bits than bits counts. From a refill, the
           literal-only paths loop after consuming at most 2*MAX_LEN_ROOT_BITS + MAX_BITS bits,
           and two whole entries consume at most 2*(WHOLE_BITS + MAX_DIST_EXTRA_BITS). The
           distance path refills to at least MAX_BITS + MAX_DIST_EXTRA_BITS + MAX_LEN_ROOT_BITS
           before consuming at most MAX_BITS + MAX_DIST_EXTRA_BITS. */
#ifdef USE_WHOLE
#define WHOLE_LOOP(where) \
        WHOLE_INDEX_SETUP(); \
        WHOLE_TOTAL_SETUP(); \
        for (;;) { \
            /* a pass reads at most 7 input bytes and writes at most 2 * WHOLE_LONGEST */ \
            size_t passes = MIN((in_cap - (uintptr_t)in) / 8, (out_cap - (uintptr_t)out) / (2 * WHOLE_LONGEST)); \
            do { \
                size_t at = WHOLE_INDEX(hold); \
                REFILL(); \
                w = &wcode->entry[at]; \
                if (UNLIKELY(!whole_entry(w, WHOLE_TOTAL(at), &out, beg, &hold, &bits, where, oldest, shift, NARROW))) \
                    goto whole_done_##where; \
                at = WHOLE_INDEX(hold); \
                w = &wcode->entry[at]; \
                if (UNLIKELY(!whole_entry(w, WHOLE_TOTAL(at), &out, beg, &hold, &bits, where, oldest, shift, NARROW))) { \
                    REFILL();       /* the full decode then always starts from a refill */ \
                    goto whole_done_##where; \
                } \
            } while ((ptrdiff_t)--passes > 0);      /* 0 when the first refill used up the input: one pass */ \
            if (UNLIKELY(in >= last || out >= end)) \
                goto leave; \
        } \
        whole_done_##where:
        /* No whole entry reaches back further than WHOLE_FARTHEST */
        if ((uintptr_t)out >= far) {
            WHOLE_LOOP(WHOLE_ANY);
        } else if (whave == 0) {
            WHOLE_LOOP(WHOLE_OUTPUT);
        } else {
            WHOLE_LOOP(WHOLE_WINDOW);
        }
#undef WHOLE_LOOP
        if (w->total < WHOLE_SPLIT) {       /* reaches back past the newer part of the window */
            intptr_t low = (int16_t)w->low;
            size_t back = oldest - ((uintptr_t)out + (uintptr_t)(intptr_t)(int16_t)w->base -
                                    ((size_t)(hold >> w->before) & ~(size_t)low));
            if (LIKELY(back >= w->adv && back <= whave - newer)) {
                op = w->total;
                wholecopy(out + w->count, window + wsize - back, out, (uint64_t)low);
                out += w->adv;
                hold >>= op;
                bits -= (bits_t)op;
                continue;
            }
        }
        if (w->total > WHOLE_SPLIT) {       /* a length code: its distance takes the full decode */
            len = w->base + (unsigned)((hold >> w->before) & w->low);
            TRACE_LENGTH(len);
            op = w->total - WHOLE_SPLIT;
            hold >>= op;
            bits -= (bits_t)op;
            here = dcode[hold & dmask];
            Z_TOUCH(here);
            if (UNLIKELY(bits < MAX_BITS + MAX_DIST_EXTRA_BITS + MAX_LEN_ROOT_BITS))
                REFILL();
            goto dodist;
        }
        memcpy(&here, w->total == WHOLE_SPLIT ? (const void *)w : (const void *)&lcode[hold & lmask], sizeof(here));
        Z_TOUCH(here);
#else
        here = lcode[hold & lmask];
        Z_TOUCH(here);
        /* No-op on the first iteration: the pre-loop refill already filled hold
           and the lookup above consumes nothing, so bits is still >= 56. Tops
           hold back up on every later iteration. */
        REFILL();
#endif
        old = hold;
        DROPBITS(here.bits);
        if (LIKELY(here.op == 0)) {
            TRACE_LITERAL(here.val);
            *out++ = (unsigned char)(here.val);
            here = lcode[hold & lmask];
            Z_TOUCH(here);
            old = hold;
            DROPBITS(here.bits);
            if (LIKELY(here.op == 0)) {
                TRACE_LITERAL(here.val);
                *out++ = (unsigned char)(here.val);
                here = lcode[hold & lmask];
                Z_TOUCH(here);
            dolen:
                old = hold;
                DROPBITS(here.bits);
                if (LIKELY(here.op == 0)) {
                    TRACE_LITERAL(here.val);
                    *out++ = (unsigned char)(here.val);
                    continue;
                }
            }
        }
        op = here.op;
        if (LIKELY(op & 16)) {                  /* length base */
            len = here.val + EXTRA_BITS(old, here, op);
            TRACE_LENGTH(len);
            here = dcode[hold & dmask];
            Z_TOUCH(here);
            /* Reserve bits for the distance code and its extra bits, plus the
               next iteration's length table lookup, which happens before the
               next refill. */
            if (UNLIKELY(bits < MAX_BITS + MAX_DIST_EXTRA_BITS + MAX_LEN_ROOT_BITS)) {
                REFILL();
            }
          dodist:
            old = hold;
            DROPBITS(here.bits);
            op = here.op;
            if (LIKELY(op & 16)) {              /* distance base */
                dist = here.val + EXTRA_BITS(old, here, op);
#ifdef INFLATE_STRICT
                if (UNLIKELY(dist > state->dmax)) {
                    SET_BAD("invalid distance too far back");
                    break;
                }
#endif
                TRACE_DISTANCE(dist);

#ifdef USE_SAFE_MODE
                /* If there isn't enough output space for the full copy, bail to the
                   slow path's MATCH state which handles partial copies. */
                if (UNLIKELY(len > (unsigned)(safe - out))) {
                    state->mode = MATCH;
                    state->length = len;
                    state->was = len;
                    state->offset = dist;
                    break;
                }
#endif

                op = (unsigned)(out - beg);     /* max distance in output */
                if (UNLIKELY(dist > op)) {      /* see if copy from window */
                    op = dist - op;             /* distance back in window */
                    if (UNLIKELY(op > whave)) {
#ifdef INFLATE_ALLOW_INVALID_DISTANCE_TOOFAR_ARRR
                        if (LIKELY(state->sane)) {
                            SET_BAD("invalid distance too far back");
                            break;
                        }
                        unsigned gap = op - whave;
                        unsigned zeros = MIN(len, gap);
                        memset(out, 0, zeros);  /* fill missing bytes with zeros */
                        out += zeros;
                        len -= zeros;
                        if (UNLIKELY(len == 0))
                            continue;
                        op = whave;
                        if (UNLIKELY(op == 0)) {/* copy from already-decoded output */
                            out = chunkcopy_safe(out, out - dist, len, safe);
                            continue;
                        }
#else
                        SET_BAD("invalid distance too far back");
                        break;
#endif
                    }
                    from = window;
                    if (LIKELY(wnext == 0)) {           /* very common case */
                        from += wsize - op;
                    } else if (LIKELY(wnext >= op)) {   /* contiguous in window */
                        from += wnext - op;
                    } else {                            /* wrap around window */
                        op -= wnext;
                        from += wsize - op;
                        if (UNLIKELY(op < len)) {       /* some from end of window */
                            len -= op;
                            out = CHUNKCOPY_SAFE(out, from, op, safe);
                            from = window;              /* more from start of window */
                            op = wnext;
                            /* This (rare) case can create a situation where
                               the first chunkcopy below must be checked.
                             */
                        }
                    }
                    if (UNLIKELY(op < len)) {           /* still need some from output */
                        len -= op;
#ifndef USE_SAFE_MODE
                        /* Window reads stay inside the window plus its chunk
                           padding and the writes have the fast-loop reserve,
                           so no bounds checks are needed here. */
                        out = CHUNKCOPY(out, from, op);
                        out = CHUNKUNROLL(out, &dist, &len);
                        out = CHUNKCOPY(out, out - dist, len);
#elif defined(HAVE_MASKED_READWRITE)
                        out = CHUNKCOPY_SAFE(out, from, op, safe);
                        out = CHUNKCOPY_SAFE(out, out - dist, len, safe);
#else
                        COPY_SAFE(from, op);
                        COPY_SAFE(out - dist, len);
#endif
                    } else {
#ifndef USE_SAFE_MODE
                        /* Whole match from the window, same padding and
                           reserve argument as above. */
                        out = CHUNKCOPY(out, from, len);
#elif defined(HAVE_MASKED_READWRITE)
                        out = CHUNKCOPY_SAFE(out, from, len, safe);
#else
                        COPY_SAFE(from, len);
#endif
                    }
                } else {
#ifndef USE_SAFE_MODE
                    /* Whole reference is in range of current output.  No range checks are
                       necessary because we start with room for at least 258 bytes of output,
                       so unroll and roundoff operations can write beyond `out+len` so long
                       as they stay within 258 bytes of `out`.
                    */
#ifdef USE_NARROW_COPY
                    if (LIKELY(dist >= len || dist > CHUNKSIZE()))
                        out = CHUNKCOPY(out, out - dist, len);
#else
                    if (LIKELY(dist >= len || dist >= 2 * CHUNKSIZE()))
                        out = DOUBLECHUNKCOPY(out, out - dist, len);
#endif
                    else
                        out = CHUNKMEMSET(out, out - dist, len);
#elif defined(HAVE_MASKED_READWRITE)
                    out = CHUNKCOPY_SAFE(out, out - dist, len, safe);
#else
                    COPY_SAFE(out - dist, len);
#endif
                }
            } else if (UNLIKELY((op & 64) == 0)) {          /* 2nd level distance code */
                here = dcode[here.val + BITS(op)];
                Z_TOUCH(here);
                goto dodist;
            } else {
                SET_BAD("invalid distance code");
                break;
            }
        } else if (UNLIKELY((op & 64) == 0)) {              /* 2nd level length code */
            here = lcode[here.val + BITS(op)];
            Z_TOUCH(here);
            goto dolen;
        } else if (UNLIKELY(op & 32)) {                     /* end-of-block */
            TRACE_END_OF_BLOCK();
            state->mode = TYPE;
            break;
        } else {
            SET_BAD("invalid literal/length code");
            break;
        }
    } while (in < last && out < end);
#ifdef USE_WHOLE
leave:
#endif

    /* return unused bytes, but no more than this call loaded from next_in */
    len = MIN((unsigned)(bits >> 3), (unsigned)(in - strm->next_in));
    in -= len;
    bits -= (bits_t)(len << 3);
    hold &= (UINT64_C(1) << bits) - 1;

    /* update state and return */
    strm->avail_in -= (unsigned)(in - strm->next_in);
    strm->next_in = in;
    strm->next_out = out;
    strm->avail_out = (unsigned)(safe - out);

    Assert(bits <= 32, "Remaining bits greater than 32");
    state->hold = (uint32_t)hold;
    state->bits = bits;
    return;
}

/*
   inflate_fast() speedups that turned out slower (on a PowerPC G3 750CXe):
   - Using bit fields for code structure
   - Different op definition to avoid & for extra bits (do & for table bits)
   - Three separate decoding do-loops for direct, window, and wnext == 0
   - Special case for distance > 1 copies to do overlapped load and store copy
   - Explicit branch predictions (based on measured branch probabilities)
   - Deferring match copy and interspersed it with decoding subsequent codes
   - Swapping literal/length else
   - Swapping window/direct else
   - Larger unrolled copy loops (three is about right)
   - Moving len -= 3 statement into middle of loop
 */

 // Cleanup
#ifndef USE_WHOLE
#  undef INFLATE_FAST
#  undef INFLATE_FAST_WHOLE
#  undef NARROW
#  undef USE_NARROW_COPY
#  undef CALL_WHOLE
#endif
#undef COPY_SAFE

/* The chunkset macros are shared by every instantiation, so they can only be
   released once the safe one, which is emitted last, has been emitted. */
#ifdef USE_SAFE_MODE
#  undef CHUNKCOPY
#  undef CHUNKMEMSET
#  undef CHUNKMEMSET_SAFE
#  undef CHUNKSIZE
#  undef CHUNKUNROLL
#  undef HAVE_CHUNKCOPY
#  undef HAVE_CHUNKMEMSET_2
#  undef HAVE_CHUNKMEMSET_4
#  undef HAVE_CHUNKMEMSET_8
#  undef HAVE_CHUNKMEMSET_16
#  undef HAVE_CHUNK_MAG
#  undef HAVE_HALFCHUNKCOPY
#  undef HAVE_HALF_CHUNK
#  undef HAVE_MASKED_READWRITE
#  undef USE_SAFE_MODE
#endif
