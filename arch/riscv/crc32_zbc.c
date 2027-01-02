/* crc32_zbc.c - RISCV Zbc version of crc32
 * Copyright (C) 2025 ByteDance. All rights reserved.
 * Contributed by Yin Tong <yintong.ustc@bytedance.com>
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#ifdef RISCV_CRC32_ZBC

#include "zbuild.h"
#include "arch_functions.h"
#include "crc32_p.h"

#define CLMUL_MIN_LEN 16   // Minimum size of buffer for _crc32_clmul
#define CLMUL_CHUNK_LEN 16 // Length of chunk for clmul

#define CONSTANT_R3 0x1751997d0ULL
#define CONSTANT_R4 0x0ccaa009eULL
#define CONSTANT_R5 0x163cd6124ULL
#define MASK32 0xFFFFFFFF
#define CRCPOLY_TRUE_LE_FULL 0x1DB710641ULL
#define CONSTANT_RU 0x1F7011641ULL

static inline uint64_t clmul(uint64_t a, uint64_t b) {
    uint64_t res;
    __asm__ volatile("clmul %0, %1, %2" : "=r"(res) : "r"(a), "r"(b));
    return res;
}

static inline uint64_t clmulh(uint64_t a, uint64_t b) {
    uint64_t res;
    __asm__ volatile("clmulh %0, %1, %2" : "=r"(res) : "r"(a), "r"(b));
    return res;
}

Z_FORCEINLINE static uint32_t crc32_clmul_impl(uint64_t crc, const unsigned char *buf, uint64_t len) {
    const uint64_t *buf64 = (const uint64_t *)buf;
    uint64_t low = buf64[0] ^ crc;
    uint64_t high = buf64[1];
    uint64_t fold_t3, fold_t2, combined, reduced_low, barrett, final;

    if (len < 16)
        goto finish_fold;
    len -= 16;
    buf64 += 2;

    // process each 16-byte block
    while (len >= 16) {
        uint64_t t2 = clmul(CONSTANT_R4, high);
        uint64_t t3 = clmulh(CONSTANT_R4, high);

        uint64_t t0_new = clmul(CONSTANT_R3, low);
        uint64_t t1_new = clmulh(CONSTANT_R3, low);

        // Combine the results and XOR with new data
        low = t0_new ^ t2;
        high = t1_new ^ t3;
        low ^= buf64[0];
        high ^= buf64[1];

        buf64 += 2;
        len -= 16;
    }

finish_fold:
    // Fold the 128-bit result into 64 bits
    fold_t3 = clmulh(low, CONSTANT_R4);
    fold_t2 = clmul(low, CONSTANT_R4);
    low = high ^ fold_t2;
    high = fold_t3;

    // Combine the low and high parts and perform polynomial reduction
    combined = (low >> 32) | ((high & MASK32) << 32);
    reduced_low = clmul(low & MASK32, CONSTANT_R5) ^ combined;

    // Barrett reduction step
    barrett = clmul(reduced_low & MASK32, CONSTANT_RU) & MASK32;
    barrett = clmul(barrett, CRCPOLY_TRUE_LE_FULL);
    final = barrett ^ reduced_low;

    // Return the high 32 bits as the final CRC
    return (uint32_t)(final >> 32);
}

Z_INTERNAL uint32_t crc32_riscv64_zbc(uint32_t crc, const uint8_t *buf, size_t len) {
    /* Align buf to an 8-byte boundary before entering 64-bit clmul loads. */
    uintptr_t align_diff = ALIGN_DIFF(buf, 8);
    if (len < align_diff + CLMUL_MIN_LEN) {
        return ~crc32_copy_small(~crc, NULL, buf, len, 7 + CLMUL_MIN_LEN - 1, 0);
    }

    if (align_diff) {
        /* At most 7 bytes */
        crc = ~crc32_copy_small(~crc, NULL, buf, align_diff, 7, 0);
        buf += align_diff;
        len -= align_diff;
    }

    size_t tail_len = len % CLMUL_CHUNK_LEN;
    size_t clmul_len = len - tail_len;
    crc = crc32_clmul_impl(~crc, buf, clmul_len);
    if (tail_len) {
        /* At most 15 bytes */
        crc = crc32_copy_small(crc, NULL, buf + clmul_len, tail_len, CLMUL_CHUNK_LEN - 1, 0);
    }

    return ~crc;
}

Z_INTERNAL uint32_t crc32_copy_riscv64_zbc(uint32_t crc, uint8_t *dst, const uint8_t *src, size_t len) {
    crc = crc32_riscv64_zbc(crc, src, len);
    memcpy(dst, src, len);
    return crc;
}
#endif
