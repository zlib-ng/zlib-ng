#include "zbuild.h"
#include "arch_functions.h"

#if defined(CRC32_CHORBA_FALLBACK) || defined(CRC32_CHORBA_SSE_FALLBACK)

#if defined(__EMSCRIPTEN__)
#  include "zutil_p.h"
#endif
#include "zmemory.h"
#include "crc32_chorba_p.h"
#include "crc32_p.h"

/* Implement Chorba algorithm from https://arxiv.org/abs/2412.16398 */
#define bitbuffer_size_bytes (16 * 1024 * sizeof(chorba_word_t))
#define bitbuffer_size_zwords (bitbuffer_size_bytes / sizeof(chorba_word_t))

#if defined(HAVE_MAY_ALIAS)
    typedef chorba_word_t __attribute__ ((__may_alias__)) chorba_worda_t;
#else
    typedef chorba_word_t chorba_worda_t;
#endif

#define NEXT_ROUND(invec, a, b, c, d) \
    do { \
        a = ((invec) << 17) ^ ((invec) << 55); \
        b = ((invec) >> 47) ^ ((invec) >> 9) ^ ((invec) << 19); \
        c = ((invec) >> 45) ^ ((invec) << 44); \
        d = (invec) >> 20; \
    } while (0)

#define ACCUM_ROUND(n1, n2, n3, n4, n5) \
    do { \
        n1 = n5 ^ (a3 ^ b2 ^ c1); \
        n2 = a4 ^ b3 ^ c2 ^ d1; \
        n3 = b4 ^ c3 ^ d2; \
        n4 = c4 ^ d3; \
        n5 = d4; \
    } while (0)

/* NEXT_ROUND for 32-bit builds. The XORs land at the same bit offsets, but on 32-bit words they
 * spread over six words instead of four: x1 to x7 go 4 to 10 words ahead, and none go 8 ahead. */
#define NEXT_ROUND_32(invec, x1, x2, x3, x4, x6, x7) \
    do { \
        x1 = ((invec) << 17); \
        x2 = ((invec) >> 15) ^ ((invec) << 23); \
        x3 = ((invec) >> 9) ^ ((invec) << 19); \
        x4 = ((invec) >> 13); \
        x6 = ((invec) << 12); \
        x7 = ((invec) >> 20); \
    } while (0)

/* Input word k of the current round */
#define CHORBA_IN(k) round_in[k]

/* XORs bitbuffer word k into an input word when src is BUF, and expands to nothing when NONE */
#define CHORBA_XOR(src, k) CHORBA_XOR_##src(k)
#define CHORBA_XOR_NONE(k)
#define CHORBA_XOR_BUF(k) ^ ring_in[k]

/* A round's word k needs the word 22 back, which ring_out1[k] holds. x86 has too few registers to
 * keep 22 words, so it reads that word back from the bitbuffer, and the carries hold only the words
 * 7 and 11 back. Elsewhere it stays in a register, since on AArch64 the reads cost more. */
#ifdef ARCH_X86
#  define CHORBA_BACK(k, w) ^ ring_out1[k]
#  define CHORBA_CARRY(w, rest) rest
#else
#  define CHORBA_BACK(k, w) ^ (w)
#  define CHORBA_CARRY(w, rest) (w) ^ rest
#endif

/* Processes one 32-word round. lo and hi pick the bitbuffer source for words 0-21 and 22-31.
 * Each four words are stored once computed, so a word is dead 22 words after it. */
#define CHORBA_ROUND(lo, hi) \
    do { \
        chorba_word_t in1, in2, in3, in4, in5, in6, in7, in8; \
        chorba_word_t in9, in10, in11, in12, in13, in14, in15, in16; \
        chorba_word_t in17, in18, in19, in20, in21, in22, in23, in24; \
        chorba_word_t in25, in26, in27, in28, in29, in30, in31, in32; \
        const chorba_worda_t *round_in = input + i / sizeof(chorba_word_t); \
        chorba_worda_t *ring_out1 = bitbuffer + ((i / sizeof(chorba_word_t)) + 14848) % bitbuffer_size_zwords; \
        chorba_worda_t *ring_out2 = bitbuffer + ((i / sizeof(chorba_word_t)) + 14880) % bitbuffer_size_zwords; \
        \
        in1 = CHORBA_IN(0) CHORBA_BACK(0, 0) ^ next1 CHORBA_XOR(lo, 0); \
        in2 = CHORBA_IN(1) CHORBA_BACK(1, 0) ^ next2 CHORBA_XOR(lo, 1); \
        in3 = CHORBA_IN(2) CHORBA_BACK(2, 0) ^ next3 CHORBA_XOR(lo, 2); \
        in4 = CHORBA_IN(3) CHORBA_BACK(3, 0) ^ next4 CHORBA_XOR(lo, 3); \
        ring_out1[22] = in1; \
        ring_out1[23] = in2; \
        ring_out1[24] = in3; \
        ring_out1[25] = in4; \
        in5 = CHORBA_IN(4) CHORBA_BACK(4, 0) ^ next5 CHORBA_XOR(lo, 4); \
        in6 = CHORBA_IN(5) CHORBA_BACK(5, 0) ^ next6 CHORBA_XOR(lo, 5); \
        in7 = CHORBA_IN(6) CHORBA_BACK(6, 0) ^ next7 CHORBA_XOR(lo, 6); \
        in8 = CHORBA_IN(7) CHORBA_BACK(7, 0) ^ next8 ^ in1 CHORBA_XOR(lo, 7); \
        ring_out1[26] = in5; \
        ring_out1[27] = in6; \
        ring_out1[28] = in7; \
        ring_out1[29] = in8; \
        in9 = CHORBA_IN(8) CHORBA_BACK(8, 0) ^ next9 ^ in2 CHORBA_XOR(lo, 8); \
        in10 = CHORBA_IN(9) CHORBA_BACK(9, 0) ^ next10 ^ in3 CHORBA_XOR(lo, 9); \
        in11 = CHORBA_IN(10) CHORBA_BACK(10, 0) ^ next11 ^ in4 CHORBA_XOR(lo, 10); \
        in12 = CHORBA_IN(11) CHORBA_BACK(11, next12) ^ in1 ^ in5 CHORBA_XOR(lo, 11); \
        ring_out1[30] = in9; \
        ring_out1[31] = in10; \
        ring_out2[0] = in11; \
        ring_out2[1] = in12; \
        in13 = CHORBA_IN(12) CHORBA_BACK(12, next13) ^ in2 ^ in6 CHORBA_XOR(lo, 12); \
        in14 = CHORBA_IN(13) CHORBA_BACK(13, next14) ^ in3 ^ in7 CHORBA_XOR(lo, 13); \
        in15 = CHORBA_IN(14) CHORBA_BACK(14, next15) ^ in4 ^ in8 CHORBA_XOR(lo, 14); \
        in16 = CHORBA_IN(15) CHORBA_BACK(15, next16) ^ in5 ^ in9 CHORBA_XOR(lo, 15); \
        ring_out2[2] = in13; \
        ring_out2[3] = in14; \
        ring_out2[4] = in15; \
        ring_out2[5] = in16; \
        in17 = CHORBA_IN(16) CHORBA_BACK(16, next17) ^ in6 ^ in10 CHORBA_XOR(lo, 16); \
        in18 = CHORBA_IN(17) CHORBA_BACK(17, next18) ^ in7 ^ in11 CHORBA_XOR(lo, 17); \
        in19 = CHORBA_IN(18) CHORBA_BACK(18, next19) ^ in8 ^ in12 CHORBA_XOR(lo, 18); \
        in20 = CHORBA_IN(19) CHORBA_BACK(19, next20) ^ in9 ^ in13 CHORBA_XOR(lo, 19); \
        ring_out2[6] = in17; \
        ring_out2[7] = in18; \
        ring_out2[8] = in19; \
        ring_out2[9] = in20; \
        in21 = CHORBA_IN(20) CHORBA_BACK(20, next21) ^ in10 ^ in14 CHORBA_XOR(lo, 20); \
        in22 = CHORBA_IN(21) CHORBA_BACK(21, next22) ^ in11 ^ in15 CHORBA_XOR(lo, 21); \
        in23 = CHORBA_IN(22) CHORBA_BACK(22, in1) ^ in12 ^ in16 CHORBA_XOR(hi, 22); \
        in24 = CHORBA_IN(23) CHORBA_BACK(23, in2) ^ in13 ^ in17 CHORBA_XOR(hi, 23); \
        ring_out2[10] = in21; \
        ring_out2[11] = in22; \
        ring_out2[12] = in23; \
        ring_out2[13] = in24; \
        in25 = CHORBA_IN(24) CHORBA_BACK(24, in3) ^ in14 ^ in18 CHORBA_XOR(hi, 24); \
        in26 = CHORBA_IN(25) CHORBA_BACK(25, in4) ^ in15 ^ in19 CHORBA_XOR(hi, 25); \
        in27 = CHORBA_IN(26) CHORBA_BACK(26, in5) ^ in16 ^ in20 CHORBA_XOR(hi, 26); \
        in28 = CHORBA_IN(27) CHORBA_BACK(27, in6) ^ in17 ^ in21 CHORBA_XOR(hi, 27); \
        ring_out2[14] = in25; \
        ring_out2[15] = in26; \
        ring_out2[16] = in27; \
        ring_out2[17] = in28; \
        in29 = CHORBA_IN(28) CHORBA_BACK(28, in7) ^ in18 ^ in22 CHORBA_XOR(hi, 28); \
        in30 = CHORBA_IN(29) CHORBA_BACK(29, in8) ^ in19 ^ in23 CHORBA_XOR(hi, 29); \
        in31 = CHORBA_IN(30) CHORBA_BACK(30, in9) ^ in20 ^ in24 CHORBA_XOR(hi, 30); \
        in32 = CHORBA_IN(31) CHORBA_BACK(31, in10) ^ in21 ^ in25 CHORBA_XOR(hi, 31); \
        ring_out2[18] = in29; \
        ring_out2[19] = in30; \
        ring_out2[20] = in31; \
        ring_out2[21] = in32; \
        \
        next1 = CHORBA_CARRY(in11, in22 ^ in26); \
        next2 = CHORBA_CARRY(in12, in23 ^ in27); \
        next3 = CHORBA_CARRY(in13, in24 ^ in28); \
        next4 = CHORBA_CARRY(in14, in25 ^ in29); \
        next5 = CHORBA_CARRY(in15, in26 ^ in30); \
        next6 = CHORBA_CARRY(in16, in27 ^ in31); \
        next7 = CHORBA_CARRY(in17, in28 ^ in32); \
        next8 = CHORBA_CARRY(in18, in29); \
        next9 = CHORBA_CARRY(in19, in30); \
        next10 = CHORBA_CARRY(in20, in31); \
        next11 = CHORBA_CARRY(in21, in32); \
        next12 = CHORBA_CARRY(in22, 0); \
        next13 = CHORBA_CARRY(in23, 0); \
        next14 = CHORBA_CARRY(in24, 0); \
        next15 = CHORBA_CARRY(in25, 0); \
        next16 = CHORBA_CARRY(in26, 0); \
        next17 = CHORBA_CARRY(in27, 0); \
        next18 = CHORBA_CARRY(in28, 0); \
        next19 = CHORBA_CARRY(in29, 0); \
        next20 = CHORBA_CARRY(in30, 0); \
        next21 = CHORBA_CARRY(in31, 0); \
        next22 = CHORBA_CARRY(in32, 0); \
    } while (0)

/* Word k of the stream at byte i, with its pending XORs applied */
#define CHORBA_TAIL_WORD(k) \
    CHORBA_WORD_FROM_LE(input[i / sizeof(chorba_word_t) + (k)] ^ pending[(i / sizeof(chorba_word_t) + (k)) & mask])

/* One word through the fold, the carries shifting down behind it */
#if CHORBA_W == 8
#  define CHORBA_TAIL_FOLD(in1) do { \
        uint64_t a1, a2, a3, a4; \
        NEXT_ROUND(in1, a1, a2, a3, a4); \
        next1 = next2; \
        next2 = next3 ^ a1; \
        next3 = next4 ^ a2; \
        next4 = next5 ^ a3; \
        next5 = a4; \
    } while (0)
#else
#  define CHORBA_TAIL_FOLD(in1) do { \
        uint32_t x1, x2, x3, x4, x6, x7; \
        NEXT_ROUND_32(in1, x1, x2, x3, x4, x6, x7); \
        next1 = next2; \
        next2 = next3; \
        next3 = next4; \
        next4 = next5 ^ x1; \
        next5 = next6 ^ x2; \
        next6 = next7 ^ x3; \
        next7 = next8 ^ x4; \
        next8 = next9; \
        next9 = next10 ^ x6; \
        next10 = x7; \
    } while (0)
#endif

/* Folds the stream from byte i down to its carry words and finishes it with the byte table */
Z_INTERNAL Z_NOINLINE uint32_t chorba_small_tail(const uint8_t *buf, size_t i, size_t len, const chorba_word_t *pending_buf,
                                                 size_t mask, CHORBA_CARRY_PARAMS) {
    /* The calling function ensured that this is aligned correctly */
    const chorba_worda_t *input = (const chorba_worda_t*)buf;
    const chorba_worda_t *pending = (const chorba_worda_t*)pending_buf;
    static const chorba_word_t nothing_pending = 0;
    chorba_word_t final[CHORBA_CARRY_WORDS + 1] = {0};

    if (pending == NULL) {
        pending = &nothing_pending;
        mask = 0;
    }

#if CHORBA_W == 8
    /* Four-word rounds while more than 72 bytes remain */
    for (; i + 72 < len; i += 32) {
        uint64_t in1, in2, in3, in4;
        uint64_t a1, a2, a3, a4;
        uint64_t b1, b2, b3, b4;
        uint64_t c1, c2, c3, c4;
        uint64_t d1, d2, d3, d4;

        in1 = CHORBA_TAIL_WORD(0) ^ next1;
        in2 = CHORBA_TAIL_WORD(1) ^ next2;
        NEXT_ROUND(in1, a1, a2, a3, a4);
        NEXT_ROUND(in2, b1, b2, b3, b4);
        in3 = CHORBA_TAIL_WORD(2) ^ next3 ^ a1;
        in4 = CHORBA_TAIL_WORD(3) ^ next4 ^ a2 ^ b1;
        NEXT_ROUND(in3, c1, c2, c3, c4);
        NEXT_ROUND(in4, d1, d2, d3, d4);
        ACCUM_ROUND(next1, next2, next3, next4, next5);
    }
#endif
    /* One word at a time while more than the carry words would remain */
    for (; i + sizeof(final) <= len; i += sizeof(chorba_word_t)) {
        chorba_word_t in1 = CHORBA_TAIL_WORD(0) ^ next1;
        CHORBA_TAIL_FOLD(in1);
    }

    memcpy(final, input + (i / sizeof(chorba_word_t)), len - i);
    /* XORs still pending for the last words */
    for (size_t j = 0; j < (len - i + sizeof(chorba_word_t) - 1) / sizeof(chorba_word_t); j++)
        final[j] ^= pending[(i / sizeof(chorba_word_t) + j) & mask];
    /* The low 32 bits of the first carry are the starting CRC, the rest go into the first word */
    final[0] ^= CHORBA_WORD_TO_LE(next1 & ~(chorba_word_t)UINT32_MAX);
    final[1] ^= CHORBA_WORD_TO_LE(next2);
    final[2] ^= CHORBA_WORD_TO_LE(next3);
    final[3] ^= CHORBA_WORD_TO_LE(next4);
    final[4] ^= CHORBA_WORD_TO_LE(next5);
#if CHORBA_W == 4
    final[5] ^= Z_U32_TO_LE(next6);
    final[6] ^= Z_U32_TO_LE(next7);
    final[7] ^= Z_U32_TO_LE(next8);
    final[8] ^= Z_U32_TO_LE(next9);
    final[9] ^= Z_U32_TO_LE(next10);
#endif

    /* Fewer bytes than final holds */
    return ~crc32_copy_small((uint32_t)next1, NULL, (uint8_t*)final, len - i, sizeof(final) - 1, 0);
}

/* Word k past byte i of the stream. BUF applies its pending XORs, offset by skew */
#define CHORBA_SMALL_IN(src, k) Z_U64_FROM_LE(input[i / sizeof(uint64_t) + (k)] CHORBA_SMALL_XOR_##src(k))
#define CHORBA_SMALL_XOR_NONE(k)
#define CHORBA_SMALL_XOR_BUF(k) ^ pending[i / sizeof(uint64_t) + (k) + skew]

/* Forty words of the small variant: eight folded forward, then eight four-word rounds.
 * Advances i by 288 bytes, the caller's loop adds the last 32. */
#define CHORBA_SMALL_ROUNDS(src) \
    do { \
        uint64_t in1; \
        uint64_t in2; \
        uint64_t in3; \
        uint64_t in4; \
        uint64_t a1, a2, a3, a4; \
        uint64_t b1, b2, b3, b4; \
        uint64_t c1, c2, c3, c4; \
        uint64_t d1, d2, d3, d4; \
        \
        uint64_t chorba1 = CHORBA_SMALL_IN(src, 0) ^ next1; \
        uint64_t chorba2 = CHORBA_SMALL_IN(src, 1) ^ next2; \
        uint64_t chorba3 = CHORBA_SMALL_IN(src, 2) ^ next3; \
        uint64_t chorba4 = CHORBA_SMALL_IN(src, 3) ^ next4; \
        uint64_t chorba5 = CHORBA_SMALL_IN(src, 4) ^ next5; \
        uint64_t chorba6 = CHORBA_SMALL_IN(src, 5); \
        uint64_t chorba7 = CHORBA_SMALL_IN(src, 6) ^ chorba1; \
        uint64_t chorba8 = CHORBA_SMALL_IN(src, 7) ^ chorba2; \
        \
        i += 8 * 8; \
        \
        /* 0-3 */ \
        in1 = CHORBA_SMALL_IN(src, 0) ^ chorba3; \
        in2 = CHORBA_SMALL_IN(src, 1) ^ chorba4 ^ chorba1; \
        \
        NEXT_ROUND(in1, a1, a2, a3, a4); \
        NEXT_ROUND(in2, b1, b2, b3, b4); \
        \
        in3 = CHORBA_SMALL_IN(src, 2) ^ a1 ^ chorba5 ^ chorba2 ^ chorba1; \
        in4 = CHORBA_SMALL_IN(src, 3) ^ a2 ^ b1 ^ chorba6 ^ chorba3 ^ chorba2; \
        \
        NEXT_ROUND(in3, c1, c2, c3, c4); \
        NEXT_ROUND(in4, d1, d2, d3, d4); \
        \
        /* chorba5 already consumed next5, clear it so ACCUM_ROUND \
           does not xor the stale value into next1 */ \
        next5 = 0; \
        ACCUM_ROUND(next1, next2, next3, next4, next5); \
        \
        i += 32; \
        \
        /* 4-7 */ \
        in1 = CHORBA_SMALL_IN(src, 0) ^ next1 ^ chorba7 ^ chorba4 ^ chorba3; \
        in2 = CHORBA_SMALL_IN(src, 1) ^ next2 ^ chorba8 ^ chorba5 ^ chorba4; \
        \
        NEXT_ROUND(in1, a1, a2, a3, a4); \
        NEXT_ROUND(in2, b1, b2, b3, b4); \
        \
        in3 = CHORBA_SMALL_IN(src, 2) ^ next3 ^ a1 ^ chorba6 ^ chorba5; \
        in4 = CHORBA_SMALL_IN(src, 3) ^ next4 ^ a2 ^ b1 ^ chorba7 ^ chorba6; \
        \
        NEXT_ROUND(in3, c1, c2, c3, c4); \
        NEXT_ROUND(in4, d1, d2, d3, d4); \
        \
        ACCUM_ROUND(next1, next2, next3, next4, next5); \
        \
        i += 32; \
        \
        /* 8-11 */ \
        in1 = CHORBA_SMALL_IN(src, 0) ^ next1 ^ chorba8 ^ chorba7 ^ chorba1; \
        in2 = CHORBA_SMALL_IN(src, 1) ^ next2 ^ chorba8 ^ chorba2; \
        \
        NEXT_ROUND(in1, a1, a2, a3, a4); \
        NEXT_ROUND(in2, b1, b2, b3, b4); \
        \
        in3 = CHORBA_SMALL_IN(src, 2) ^ next3 ^ a1 ^ chorba3; \
        in4 = CHORBA_SMALL_IN(src, 3) ^ next4 ^ a2 ^ b1 ^ chorba4; \
        \
        NEXT_ROUND(in3, c1, c2, c3, c4); \
        NEXT_ROUND(in4, d1, d2, d3, d4); \
        \
        ACCUM_ROUND(next1, next2, next3, next4, next5); \
        \
        i += 32; \
        \
        /* 12-15 */ \
        in1 = CHORBA_SMALL_IN(src, 0) ^ next1 ^ chorba5 ^ chorba1; \
        in2 = CHORBA_SMALL_IN(src, 1) ^ next2 ^ chorba6 ^ chorba2 ^ chorba1; \
        \
        NEXT_ROUND(in1, a1, a2, a3, a4); \
        NEXT_ROUND(in2, b1, b2, b3, b4); \
        \
        in3 = CHORBA_SMALL_IN(src, 2) ^ next3 ^ a1 ^ chorba7 ^ chorba3 ^ chorba2 ^ chorba1; \
        in4 = CHORBA_SMALL_IN(src, 3) ^ next4 ^ a2 ^ b1 ^ chorba8 ^ chorba4 ^ chorba3 ^ chorba2; \
        \
        NEXT_ROUND(in3, c1, c2, c3, c4); \
        NEXT_ROUND(in4, d1, d2, d3, d4); \
        \
        ACCUM_ROUND(next1, next2, next3, next4, next5); \
        \
        i += 32; \
        \
        /* 16-19 */ \
        in1 = CHORBA_SMALL_IN(src, 0) ^ next1 ^ chorba5 ^ chorba4 ^ chorba3 ^ chorba1; \
        in2 = CHORBA_SMALL_IN(src, 1) ^ next2 ^ chorba6 ^ chorba5 ^ chorba4 ^ chorba1 ^ chorba2; \
        \
        NEXT_ROUND(in1, a1, a2, a3, a4); \
        NEXT_ROUND(in2, b1, b2, b3, b4); \
        \
        in3 = CHORBA_SMALL_IN(src, 2) ^ next3 ^ a1 ^ chorba7 ^ chorba6 ^ chorba5 ^ chorba2 ^ chorba3; \
        in4 = CHORBA_SMALL_IN(src, 3) ^ next4 ^ a2 ^ b1 ^ chorba8 ^ chorba7 ^ chorba6 ^ chorba3 ^ chorba4 ^ chorba1; \
        \
        NEXT_ROUND(in3, c1, c2, c3, c4); \
        NEXT_ROUND(in4, d1, d2, d3, d4); \
        \
        ACCUM_ROUND(next1, next2, next3, next4, next5); \
        \
        i += 32; \
        \
        /* 20-23 */ \
        in1 = CHORBA_SMALL_IN(src, 0) ^ next1 ^ chorba8 ^ chorba7 ^ chorba4 ^ chorba5 ^ chorba2 ^ chorba1; \
        in2 = CHORBA_SMALL_IN(src, 1) ^ next2 ^ chorba8 ^ chorba5 ^ chorba6 ^ chorba3 ^ chorba2; \
        \
        NEXT_ROUND(in1, a1, a2, a3, a4); \
        NEXT_ROUND(in2, b1, b2, b3, b4); \
        \
        in3 = CHORBA_SMALL_IN(src, 2) ^ next3 ^ a1 ^ chorba7 ^ chorba6 ^ chorba4 ^ chorba3 ^ chorba1; \
        in4 = CHORBA_SMALL_IN(src, 3) ^ next4 ^ a2 ^ b1 ^ chorba8 ^ chorba7 ^ chorba5 ^ chorba4 ^ chorba2 ^ chorba1; \
        \
        NEXT_ROUND(in3, c1, c2, c3, c4); \
        NEXT_ROUND(in4, d1, d2, d3, d4); \
        \
        ACCUM_ROUND(next1, next2, next3, next4, next5); \
        \
        i += 32; \
        \
        /* 24-27 */ \
        in1 = CHORBA_SMALL_IN(src, 0) ^ next1 ^ chorba8 ^ chorba6 ^ chorba5 ^ chorba3 ^ chorba2 ^ chorba1; \
        in2 = CHORBA_SMALL_IN(src, 1) ^ next2 ^ chorba7 ^ chorba6 ^ chorba4 ^ chorba3 ^ chorba2; \
        \
        NEXT_ROUND(in1, a1, a2, a3, a4); \
        NEXT_ROUND(in2, b1, b2, b3, b4); \
        \
        in3 = CHORBA_SMALL_IN(src, 2) ^ next3 ^ a1 ^ chorba8 ^ chorba7 ^ chorba5 ^ chorba4 ^ chorba3; \
        in4 = CHORBA_SMALL_IN(src, 3) ^ next4 ^ a2 ^ b1 ^ chorba8 ^ chorba6 ^ chorba5 ^ chorba4; \
        \
        NEXT_ROUND(in3, c1, c2, c3, c4); \
        NEXT_ROUND(in4, d1, d2, d3, d4); \
        \
        ACCUM_ROUND(next1, next2, next3, next4, next5); \
        \
        i += 32; \
        \
        /* 28-31 */ \
        in1 = CHORBA_SMALL_IN(src, 0) ^ next1 ^ chorba7 ^ chorba6 ^ chorba5; \
        in2 = CHORBA_SMALL_IN(src, 1) ^ next2 ^ chorba8 ^ chorba7 ^ chorba6; \
        \
        NEXT_ROUND(in1, a1, a2, a3, a4); \
        NEXT_ROUND(in2, b1, b2, b3, b4); \
        \
        in3 = CHORBA_SMALL_IN(src, 2) ^ next3 ^ a1 ^ chorba8 ^ chorba7; \
        in4 = CHORBA_SMALL_IN(src, 3) ^ next4 ^ a2 ^ b1 ^ chorba8; \
        \
        NEXT_ROUND(in3, c1, c2, c3, c4); \
        NEXT_ROUND(in4, d1, d2, d3, d4); \
        \
        ACCUM_ROUND(next1, next2, next3, next4, next5); \
    } while (0)

#if CHORBA_W == 8
/* Finishes a buffered variant. Forty-word rounds run while the buffer goes on without wrapping,
 * single words carry the stream up to a wrap, and the tail folds what is left. */
Z_INTERNAL Z_NOINLINE uint32_t chorba_buffered_tail(const uint8_t *buf, size_t i, size_t len,
                                                    const chorba_word_t *pending_buf, size_t mask) {
    /* The calling function ensured that this is aligned correctly */
    const chorba_worda_t *input = (const chorba_worda_t*)buf;
    const chorba_worda_t *pending = (const chorba_worda_t*)pending_buf;
    uint64_t next1 = 0;
    uint64_t next2 = 0;
    uint64_t next3 = 0;
    uint64_t next4 = 0;
    uint64_t next5 = 0;

    for (;;) {
        for (; (i + 256 + 40 + 32 + 32) < len && mask - ((i / sizeof(uint64_t)) & mask) >= 39; i += 32) {
            /* From a stream word's index to its place in the buffer, constant until the wrap */
            size_t skew = ((i / sizeof(uint64_t)) & mask) - (i / sizeof(uint64_t));
            CHORBA_SMALL_ROUNDS(BUF);
        }
        if ((i + 256 + 40 + 32 + 32) >= len)
            break;
        /* Fewer than forty words before the buffer wraps */
        do {
            uint64_t in1 = CHORBA_TAIL_WORD(0) ^ next1;
            CHORBA_TAIL_FOLD(in1);
            i += sizeof(uint64_t);
        } while (((i / sizeof(uint64_t)) & mask) != 0);
    }

    return chorba_small_tail(buf, i, len, pending_buf, mask, next1, next2, next3, next4, next5);
}
#endif

#endif /* CRC32_CHORBA_FALLBACK || CRC32_CHORBA_SSE_FALLBACK */

#ifdef CRC32_CHORBA_FALLBACK

#if defined(ARCH_X86) && defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 12
/* GCC's analyzer follows one round of the first pass and loses the words its later rounds store, so
 * it takes the words read back after the first pass for uninitialized */
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Wanalyzer-use-of-uninitialized-value"
#endif
/**
 * Implements the Chorba algorithm for CRC32 computation (https://arxiv.org/abs/2412.16398).
 *
 * This implementation processes data in three phases:
 * 1. Initial pass: Zeros out bitbuffer
 * 2. Intermediate pass: Processes half the values
 * 3. Main pass: Processes remaining data
 *
 * @param crc Initial CRC value
 * @param input Input data buffer
 * @param len Length of input data
 * @return Computed CRC32 value
 *
 * @note Requires minimum input size of 29750 words, 238000 bytes on 64-bit builds
 * @note Uses 128KB temporary buffer
 */
Z_INTERNAL uint32_t crc32_chorba_118960_nondestructive(uint32_t crc, const uint8_t *buf, size_t len) {
#if defined(__EMSCRIPTEN__)
    chorba_worda_t *bitbuffer = (chorba_worda_t*)zng_alloc(bitbuffer_size_bytes);
#else
    ALIGNED_(16) chorba_worda_t bitbuffer[bitbuffer_size_zwords];
#endif
    /* The calling function ensured that this is aligned correctly */
    const chorba_worda_t* input = (const chorba_worda_t*)buf;

    size_t i = 0;

    chorba_word_t next1 = CHORBA_WORD_FROM_LE(~crc);

    chorba_word_t next2 = 0;
    chorba_word_t next3 = 0;
    chorba_word_t next4 = 0;
    chorba_word_t next5 = 0;
    chorba_word_t next6 = 0;
    chorba_word_t next7 = 0;
    chorba_word_t next8 = 0;
    chorba_word_t next9 = 0;
    chorba_word_t next10 = 0;
    chorba_word_t next11 = 0;
    chorba_word_t next12 = 0;
    chorba_word_t next13 = 0;
    chorba_word_t next14 = 0;
    chorba_word_t next15 = 0;
    chorba_word_t next16 = 0;
    chorba_word_t next17 = 0;
    chorba_word_t next18 = 0;
    chorba_word_t next19 = 0;
    chorba_word_t next20 = 0;
    chorba_word_t next21 = 0;
    chorba_word_t next22 = 0;

#ifdef ARCH_X86
    /* The first round reads back the 22 words before the stream, which are zero */
    memset(bitbuffer + 14848, 0, 22 * sizeof(chorba_word_t));
#endif

    // do a first pass to zero out bitbuffer
    for (; i < (14848 * sizeof(chorba_word_t)); i += (32 * sizeof(chorba_word_t))) {
        CHORBA_ROUND(NONE, NONE);
    }

    // one intermediate pass where we pull half the values
    for (; i < (14880 * sizeof(chorba_word_t)); i += (32 * sizeof(chorba_word_t))) {
        const chorba_worda_t *ring_in = bitbuffer + (i / sizeof(chorba_word_t)) % bitbuffer_size_zwords;
        CHORBA_ROUND(NONE, BUF);
    }

    for (; (i + (14870 + 64) * sizeof(chorba_word_t)) < len; i += (32 * sizeof(chorba_word_t))) {
        const chorba_worda_t *ring_in = bitbuffer + (i / sizeof(chorba_word_t)) % bitbuffer_size_zwords;
        CHORBA_ROUND(BUF, BUF);
    }

#ifdef ARCH_X86
    /* XORs from the last 22 words for the next 22, still in the bitbuffer where they were stored */
    for (int j = 0; j < 22; j++) {
        bitbuffer[(j + (i / sizeof(chorba_word_t))) % bitbuffer_size_zwords] ^=
            bitbuffer[(j + 14848 + (i / sizeof(chorba_word_t))) % bitbuffer_size_zwords];
    }
#endif
    bitbuffer[(i / sizeof(chorba_word_t) + 0) % bitbuffer_size_zwords] ^= next1;
    bitbuffer[(i / sizeof(chorba_word_t) + 1) % bitbuffer_size_zwords] ^= next2;
    bitbuffer[(i / sizeof(chorba_word_t) + 2) % bitbuffer_size_zwords] ^= next3;
    bitbuffer[(i / sizeof(chorba_word_t) + 3) % bitbuffer_size_zwords] ^= next4;
    bitbuffer[(i / sizeof(chorba_word_t) + 4) % bitbuffer_size_zwords] ^= next5;
    bitbuffer[(i / sizeof(chorba_word_t) + 5) % bitbuffer_size_zwords] ^= next6;
    bitbuffer[(i / sizeof(chorba_word_t) + 6) % bitbuffer_size_zwords] ^= next7;
    bitbuffer[(i / sizeof(chorba_word_t) + 7) % bitbuffer_size_zwords] ^= next8;
    bitbuffer[(i / sizeof(chorba_word_t) + 8) % bitbuffer_size_zwords] ^= next9;
    bitbuffer[(i / sizeof(chorba_word_t) + 9) % bitbuffer_size_zwords] ^= next10;
    bitbuffer[(i / sizeof(chorba_word_t) + 10) % bitbuffer_size_zwords] ^= next11;
    bitbuffer[(i / sizeof(chorba_word_t) + 11) % bitbuffer_size_zwords] ^= next12;
    bitbuffer[(i / sizeof(chorba_word_t) + 12) % bitbuffer_size_zwords] ^= next13;
    bitbuffer[(i / sizeof(chorba_word_t) + 13) % bitbuffer_size_zwords] ^= next14;
    bitbuffer[(i / sizeof(chorba_word_t) + 14) % bitbuffer_size_zwords] ^= next15;
    bitbuffer[(i / sizeof(chorba_word_t) + 15) % bitbuffer_size_zwords] ^= next16;
    bitbuffer[(i / sizeof(chorba_word_t) + 16) % bitbuffer_size_zwords] ^= next17;
    bitbuffer[(i / sizeof(chorba_word_t) + 17) % bitbuffer_size_zwords] ^= next18;
    bitbuffer[(i / sizeof(chorba_word_t) + 18) % bitbuffer_size_zwords] ^= next19;
    bitbuffer[(i / sizeof(chorba_word_t) + 19) % bitbuffer_size_zwords] ^= next20;
    bitbuffer[(i / sizeof(chorba_word_t) + 20) % bitbuffer_size_zwords] ^= next21;
    bitbuffer[(i / sizeof(chorba_word_t) + 21) % bitbuffer_size_zwords] ^= next22;

    for (int j = 14870; j < 14870 + 64; j++) {
        bitbuffer[(j + (i / sizeof(chorba_word_t))) % bitbuffer_size_zwords] = 0;
    }

    crc = chorba_buffered_tail(buf, i, len, (const chorba_word_t*)bitbuffer, bitbuffer_size_zwords - 1);

#if defined(__EMSCRIPTEN__)
    zng_free(bitbuffer);
#endif
    return crc;
}

#if defined(ARCH_X86) && defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 12
#  pragma GCC diagnostic pop
#endif

#  if CHORBA_W == 8
/* Implement Chorba algorithm from https://arxiv.org/abs/2412.16398 */
Z_INTERNAL uint32_t crc32_chorba_32768_nondestructive(uint32_t crc, const uint8_t *buf, size_t len) {
    /* The calling function ensured that this is aligned correctly */
    const uint64_t* input = (const uint64_t*)buf;
    uint64_t bitbuffer[32768 / sizeof(uint64_t)];
    memset(bitbuffer, 0, 32768);
    bitbuffer[0] = Z_U64_TO_LE(~crc);

    size_t i = 0;

    for(; i + 300*8+64 < len; i += 64) {
        uint64_t in1, in2, in3, in4;
        uint64_t in5, in6, in7, in8;
        size_t in_offset = (i/8);

        in1 = input[i / sizeof(uint64_t) + 0] ^ bitbuffer[in_offset + 0];
        in2 = input[i / sizeof(uint64_t) + 1] ^ bitbuffer[in_offset + 1];
        in3 = input[i / sizeof(uint64_t) + 2] ^ bitbuffer[in_offset + 2];
        in4 = input[i / sizeof(uint64_t) + 3] ^ bitbuffer[in_offset + 3];
        in5 = input[i / sizeof(uint64_t) + 4] ^ bitbuffer[in_offset + 4];
        in6 = input[i / sizeof(uint64_t) + 5] ^ bitbuffer[in_offset + 5];
        in7 = input[i / sizeof(uint64_t) + 6] ^ bitbuffer[in_offset + 6];
        in8 = input[i / sizeof(uint64_t) + 7] ^ bitbuffer[in_offset + 7];

        // [0, 145, 183, 211]

        bitbuffer[(i/8 + 0 + 145)] ^= in1;
        bitbuffer[(i/8 + 1 + 145)] ^= in2;
        bitbuffer[(i/8 + 2 + 145)] ^= in3;
        bitbuffer[(i/8 + 3 + 145)] ^= in4;
        bitbuffer[(i/8 + 4 + 145)] ^= in5;
        bitbuffer[(i/8 + 5 + 145)] ^= in6;
        bitbuffer[(i/8 + 6 + 145)] ^= in7;
        bitbuffer[(i/8 + 7 + 145)] ^= in8;

        bitbuffer[(i/8 + 0 + 183)] ^= in1;
        bitbuffer[(i/8 + 1 + 183)] ^= in2;
        bitbuffer[(i/8 + 2 + 183)] ^= in3;
        bitbuffer[(i/8 + 3 + 183)] ^= in4;
        bitbuffer[(i/8 + 4 + 183)] ^= in5;
        bitbuffer[(i/8 + 5 + 183)] ^= in6;
        bitbuffer[(i/8 + 6 + 183)] ^= in7;
        bitbuffer[(i/8 + 7 + 183)] ^= in8;

        bitbuffer[(i/8 + 0 + 211)] ^= in1;
        bitbuffer[(i/8 + 1 + 211)] ^= in2;
        bitbuffer[(i/8 + 2 + 211)] ^= in3;
        bitbuffer[(i/8 + 3 + 211)] ^= in4;
        bitbuffer[(i/8 + 4 + 211)] ^= in5;
        bitbuffer[(i/8 + 5 + 211)] ^= in6;
        bitbuffer[(i/8 + 6 + 211)] ^= in7;
        bitbuffer[(i/8 + 7 + 211)] ^= in8;

        bitbuffer[(i/8 + 0 + 300)] = in1;
        bitbuffer[(i/8 + 1 + 300)] = in2;
        bitbuffer[(i/8 + 2 + 300)] = in3;
        bitbuffer[(i/8 + 3 + 300)] = in4;
        bitbuffer[(i/8 + 4 + 300)] = in5;
        bitbuffer[(i/8 + 5 + 300)] = in6;
        bitbuffer[(i/8 + 6 + 300)] = in7;
        bitbuffer[(i/8 + 7 + 300)] = in8;
    }

    return chorba_buffered_tail(buf, i, len, bitbuffer, SIZE_MAX);
}

/* Implement Chorba algorithm from https://arxiv.org/abs/2412.16398 */
Z_INTERNAL uint32_t crc32_chorba_small_nondestructive(uint32_t crc, const uint8_t *buf, size_t len) {
    /* The calling function ensured that this is aligned correctly */
    const uint64_t* input = (const uint64_t*)buf;
    uint64_t next1 = ~crc;
    uint64_t next2 = 0;
    uint64_t next3 = 0;
    uint64_t next4 = 0;
    uint64_t next5 = 0;

    size_t i = 0;

    /* This is weird, doing for vs while drops 10% off the exec time */
    for (; (i + 256 + 40 + 32 + 32) < len; i += 32) {
        CHORBA_SMALL_ROUNDS(NONE);
    }

    return chorba_small_tail(buf, i, len, NULL, 0, next1, next2, next3, next4, next5);
}

#else // CHORBA_W == 8

Z_INTERNAL uint32_t crc32_chorba_small_nondestructive_32bit(uint32_t crc, const uint8_t *buf, size_t len) {
    /* The calling function ensured that this is aligned correctly */
    const uint32_t* input = (const uint32_t*)buf;
    uint32_t next1 = ~crc;
    uint32_t next2 = 0;
    uint32_t next3 = 0;
    uint32_t next4 = 0;
    uint32_t next5 = 0;
    uint32_t next6 = 0;
    uint32_t next7 = 0;
    uint32_t next8 = 0;
    uint32_t next9 = 0;
    uint32_t next10 = 0;

    size_t i = 0;
    for (; i + 80 < len; i += 40) {
        uint32_t in1;
        uint32_t in2;
        uint32_t in3;
        uint32_t in4;
        uint32_t in5;
        uint32_t in6;
        uint32_t in7;
        uint32_t in8;
        uint32_t in9;
        uint32_t in10;

        uint32_t a1, a2, a3, a4, a6, a7;
        uint32_t b1, b2, b3, b4, b6, b7;
        uint32_t c1, c2, c3, c4, c6, c7;
        uint32_t d1, d2, d3, d4, d6, d7;
        uint32_t e1, e2, e3, e4, e6, e7;
        uint32_t f1, f2, f3, f4, f6, f7;
        uint32_t g1, g2, g3, g4, g6, g7;
        uint32_t h1, h2, h3, h4, h6, h7;
        uint32_t i1, i2, i3, i4, i6, i7;
        uint32_t j1, j2, j3, j4, j6, j7;

        uint32_t out1;
        uint32_t out2;
        uint32_t out3;
        uint32_t out4;
        uint32_t out5;
        uint32_t out6;
        uint32_t out7;
        uint32_t out8;
        uint32_t out9;
        uint32_t out10;

        in1 = Z_U32_FROM_LE(input[i/sizeof(uint32_t) + 0]) ^ next1;
        in2 = Z_U32_FROM_LE(input[i/sizeof(uint32_t) + 1]) ^ next2;
        in3 = Z_U32_FROM_LE(input[i/sizeof(uint32_t) + 2]) ^ next3;
        in4 = Z_U32_FROM_LE(input[i/sizeof(uint32_t) + 3]) ^ next4;

        NEXT_ROUND_32(in1, a1, a2, a3, a4, a6, a7);
        NEXT_ROUND_32(in2, b1, b2, b3, b4, b6, b7);
        NEXT_ROUND_32(in3, c1, c2, c3, c4, c6, c7);
        NEXT_ROUND_32(in4, d1, d2, d3, d4, d6, d7);

        in5 = Z_U32_FROM_LE(input[i/sizeof(uint32_t) + 4]) ^ next5 ^ a1;
        in6 = Z_U32_FROM_LE(input[i/sizeof(uint32_t) + 5]) ^ next6 ^ a2 ^ b1;
        in7 = Z_U32_FROM_LE(input[i/sizeof(uint32_t) + 6]) ^ next7 ^ a3 ^ b2 ^ c1;
        in8 = Z_U32_FROM_LE(input[i/sizeof(uint32_t) + 7]) ^ next8 ^ a4 ^ b3 ^ c2 ^ d1;

        NEXT_ROUND_32(in5, e1, e2, e3, e4, e6, e7);
        NEXT_ROUND_32(in6, f1, f2, f3, f4, f6, f7);
        NEXT_ROUND_32(in7, g1, g2, g3, g4, g6, g7);
        NEXT_ROUND_32(in8, h1, h2, h3, h4, h6, h7);

        in9 = Z_U32_FROM_LE(input[i/sizeof(uint32_t) + 8]) ^ next9 ^ b4 ^ c3 ^ d2 ^ e1;
        in10 = Z_U32_FROM_LE(input[i/sizeof(uint32_t) + 9]) ^ next10 ^ a6 ^ c4 ^ d3 ^ e2 ^ f1;

        NEXT_ROUND_32(in9, i1, i2, i3, i4, i6, i7);
        NEXT_ROUND_32(in10, j1, j2, j3, j4, j6, j7);

        out1 = a7 ^ b6 ^ d4 ^ e3 ^ f2 ^ g1;
        out2 = b7 ^ c6 ^ e4 ^ f3 ^ g2 ^ h1;
        out3 = c7 ^ d6 ^ f4 ^ g3 ^ h2 ^ i1;
        out4 = d7 ^ e6 ^ g4 ^ h3 ^ i2 ^ j1;
        out5 = e7 ^ f6 ^ h4 ^ i3 ^ j2;
        out6 = f7 ^ g6 ^ i4 ^ j3;
        out7 = g7 ^ h6 ^ j4;
        out8 = h7 ^ i6;
        out9 = i7 ^ j6;
        out10 = j7;

        next1 = out1;
        next2 = out2;
        next3 = out3;
        next4 = out4;
        next5 = out5;
        next6 = out6;
        next7 = out7;
        next8 = out8;
        next9 = out9;
        next10 = out10;

    }

    return chorba_small_tail(buf, i, len, NULL, 0, next1, next2, next3, next4, next5, next6, next7, next8, next9, next10);
}
#endif // CHORBA_W == 8

Z_INTERNAL uint32_t crc32_chorba(uint32_t crc, const uint8_t *buf, size_t len) {
    uintptr_t align_diff = ALIGN_DIFF(buf, 8);
    /* At most 54 bytes on 64-bit builds and 50 on 32-bit ones, the tail folds anything longer */
    if (len <= align_diff + CHORBA_SMALL_THRESHOLD)
        return ~crc32_copy_small(~crc, NULL, buf, len, 7 + CHORBA_SMALL_THRESHOLD, 0);

    if (align_diff) {
        /* At most 7 bytes */
        crc = ~crc32_copy_small(~crc, NULL, buf, align_diff, 7, 0);
        len -= align_diff;
        buf += align_diff;
    }
    if (len > CHORBA_LARGE_THRESHOLD)
        return crc32_chorba_118960_nondestructive(crc, buf, len);
#if CHORBA_W == 8
    if (len > CHORBA_MEDIUM_LOWER_THRESHOLD && len <= CHORBA_MEDIUM_UPPER_THRESHOLD)
        return crc32_chorba_32768_nondestructive(crc, buf, len);
    return crc32_chorba_small_nondestructive(crc, buf, len);
#else
    return crc32_chorba_small_nondestructive_32bit(crc, buf, len);
#endif
}

Z_INTERNAL uint32_t crc32_copy_chorba(uint32_t crc, uint8_t *dst, const uint8_t *src, size_t len) {
    crc = crc32_chorba(crc, src, len);
    memcpy(dst, src, len);
    return crc;
}

#endif /* CRC32_CHORBA_FALLBACK */
