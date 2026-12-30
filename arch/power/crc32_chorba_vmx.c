/* Chorba CRC32 for PowerPC with AltiVec.
 * Copyright (C) 2026 Adam Stylinski
 * For conditions of distribution and use, see copyright notice in zlib.h
 */
#include "zbuild.h"
#include "arch_functions.h"

#define MIN_VMX_LEN 608

#ifdef CRC32_CHORBA_VMX_FALLBACK
#include "crc32_chorba_p.h"
#include <altivec.h>

/* Take the last n bytes of prev and the first 16-n bytes of cur in memory order. */
#if BYTE_ORDER == BIG_ENDIAN
#  define JOIN(prev, cur, n) vec_sld(prev, cur, 16 - (n))
#else
#  define JOIN(prev, cur, n) vec_sld(cur, prev, n)
#endif

/* IN: base and byte offset are multiples of 16.
 * GCC 12 and 13 can schedule vec_ld too early and spill live vectors in
 * the G5 loop. Make the load depend on the state two and three slots back
 * to limit how far GCC can move it. These operands emit no instructions.
 * Describe the input through the loaded vector relative to base so the
 * compiler need not compute a separate address for the memory operand. */
Z_FORCEINLINE static vector unsigned int vmx_load_aligned(const uint8_t *base, int offset,
                                                         vector unsigned int prev2, vector unsigned int prev3) {
#if defined(HAVE_VMX_INLINE_ASM) && \
    (!defined(__GNUC__) || defined(__clang__) || __GNUC__ < 15)
    vector unsigned int value;
    __asm__("lvx %0,%1,%2" : "=v"(value)
            : "b"(base), "r"(offset), "v"(prev2), "v"(prev3), "m"(*(const uint8_t (*)[offset + 16])base));
    return value;
#else
    Z_UNUSED(prev2);
    Z_UNUSED(prev3);
    return (vector unsigned int)vec_ld(offset, base);
#endif
}

/* The scalar 32 KiB fold uses distances 145, 183, 211 and 300 in
 * eight-byte words. The same distances work in bytes. Squaring the byte
 * relation three times over GF(2) gives the eight-byte relation.
 * The resulting 300-byte delay fits in 19 VMX registers. For example,
 * 145 bytes is nine vectors plus one byte. JOIN inserts the last byte
 * of the preceding vector before the first 15 bytes of the current one. */
#define XOR_INPUT(idx) do { \
    vector unsigned int input = vmx_load_aligned(buf, 16 * (idx), state[((idx) + 19 - 2) % 19], \
                                                                  state[((idx) + 19 - 3) % 19]); \
    state[(idx) % 19] = vec_xor(state[(idx) % 19], input); \
} while (0)
#define SLOT(pos, distance) state[((pos) + (distance) / 16) % 19]
#define TAP(pos, distance, prev, cur) \
    SLOT(pos, distance) = vec_xor(SLOT(pos, distance), JOIN(prev, cur, (distance) % 16))

/* Load input as soon as its first tap arrives. The next nine inputs
 * are ready at the top of the loop, so their shifts can overlap loads. */
#define ROUND(pos) do { \
    vector unsigned int current = state[pos]; \
    state[pos] = zero; \
    TAP(pos, 145, previous, current); \
    TAP(pos, 183, previous, current); \
    TAP(pos, 211, previous, current); \
    TAP(pos, 300, previous, current); \
    XOR_INPUT((pos) + (145 / 16)); \
    previous = current; \
} while (0)

#define STORE(idx) vec_st((vector unsigned char)state[idx], 16 * (idx), tail)
#define FINISH(idx) do { XOR_INPUT(idx); STORE(idx); } while (0)

/* IN: buf is 16-byte aligned and len >= 608. Leave at least one block
 * to absorb all pending XORs before finishing with scalar Chorba. */
static uint32_t chorba_fold_vmx(uint32_t crc, const uint8_t *buf, size_t len) {
    const vector unsigned int zero = {0};
    vector unsigned int previous = zero;
    vector unsigned int state[19] = {{Z_U32_TO_LE(~crc)}};
    ALIGNED_(16) uint8_t tail[2 * sizeof(state)];

#if !defined(HAVE_VMX_INLINE_ASM) || \
    (defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 15)
    /* The caller aligned buf. Let GCC hoist the vec_ld offsets out of the loop. */
    buf = (const uint8_t *)HINT_ALIGNED(buf, 16);
#endif

    /* Prime the nine inputs that precede the first tap. */
    XOR_INPUT(0); XOR_INPUT(1); XOR_INPUT(2);
    XOR_INPUT(3); XOR_INPUT(4); XOR_INPUT(5);
    XOR_INPUT(6); XOR_INPUT(7); XOR_INPUT(8);

    /* Constant indices let the compiler keep the circular buffer in registers. */
    do {
        ROUND(0);  ROUND(1);  ROUND(2);
        ROUND(3);  ROUND(4);  ROUND(5);
        ROUND(6);  ROUND(7);  ROUND(8);
        ROUND(9);  ROUND(10); ROUND(11);
        ROUND(12); ROUND(13); ROUND(14);
        ROUND(15); ROUND(16); ROUND(17);
        ROUND(18);
        buf += sizeof(state);
        len -= sizeof(state);
    } while (len >= 2 * sizeof(state));

    /* Flush the bytes that straddle the last vector boundary. */
    TAP(0, 145, previous, zero);
    TAP(0, 183, previous, zero);
    TAP(0, 211, previous, zero);
    TAP(0, 300, previous, zero);

    /* The first nine slots already include the input from the lookahead. */
    STORE(0);   STORE(1);   STORE(2);
    STORE(3);   STORE(4);   STORE(5);
    STORE(6);   STORE(7);   STORE(8);
    FINISH(9);  FINISH(10); FINISH(11);
    FINISH(12); FINISH(13); FINISH(14);
    FINISH(15); FINISH(16); FINISH(17);
    FINISH(18);

    /* Append the residual bytes so scalar Chorba runs its byte loop only once. */
    memcpy(tail + sizeof(state), buf + sizeof(state), len - sizeof(state));
    return crc32_chorba(UINT32_MAX, tail, len);
}

/* Peel the prefix so every VMX load is 16-byte aligned. */
Z_INTERNAL uint32_t crc32_chorba_vmx(uint32_t crc, const uint8_t *buf, size_t len) {
    size_t prefix = ALIGN_DIFF(buf, 16);
    if (len < prefix || len - prefix < MIN_VMX_LEN)
        return crc32_chorba(crc, buf, len);
    if (prefix)
        crc = crc32_chorba(crc, buf, prefix);
    return chorba_fold_vmx(crc, buf + prefix, len - prefix);
}

/* Match the scalar Chorba copy contract. */
Z_INTERNAL uint32_t crc32_copy_chorba_vmx(uint32_t crc, uint8_t *dst, const uint8_t *src, size_t len) {
    crc = crc32_chorba_vmx(crc, src, len);
    memcpy(dst, src, len);
    return crc;
}
#endif
