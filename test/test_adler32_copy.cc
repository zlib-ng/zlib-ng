/* test_adler32_copy.cc -- test for adler32 implementations while copying
 * Copyright (C) 2025 Hans Kristian Rosbach
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include <vector>

#include <gtest/gtest.h>

extern "C" {
#  include "zbuild.h"
#  include "arch_functions.h"
#  include "adler32_p.h"
#  include "test_cpu_features.h"
#  include "hash_test_strings_p.h"
}

class adler32_copy_variant : public ::testing::TestWithParam<hash_test> {
protected:
    uint8_t dstbuf[HASH_TEST_MAX_LENGTH];

public:
    /* Ensure that adler32 copy functions returns the correct adler and copies the data */
    void adler32_copy_test(adler32_copy_func copyfunc, hash_test params) {
        ASSERT_LE(params.len, HASH_TEST_MAX_LENGTH);

        uint32_t adler = copyfunc(params.initial_adler, dstbuf, params.buf, params.len);

        EXPECT_EQ(adler, params.expect_adler);
        EXPECT_EQ(0, memcmp(params.buf, dstbuf, params.len));
    }
};

INSTANTIATE_TEST_SUITE_P(adler32_copy, adler32_copy_variant, testing::ValuesIn(hash_tests));

/* Bytewise reference that reduces after every byte */
static uint32_t adler32_ref(uint32_t adler, const uint8_t *buf, size_t len) {
    uint32_t sum2 = (adler >> 16) & 0xffff;
    adler &= 0xffff;
    while (len--) {
        adler = (adler + *buf++) % 65521U;
        sum2 = (sum2 + adler) % 65521U;
    }
    return adler | (sum2 << 16);
}

/* Every short length at every source alignment. Guard bytes around the destination catch a
 * store outside it. */
static void adler32_copy_lengths(adler32_copy_func copyfunc) {
    static uint8_t dstbuf[64 + 16 + 320 + 64];
    for (size_t offset = 0; offset < 32; offset++) {
        for (size_t len = 0; len <= 320; len++) {
            /* Allocated to size so that sanitizers see a read outside the data */
            size_t size = offset + len;
            std::vector<uint8_t> mem(size ? size : 1);
            uint8_t *src = mem.data() + offset;
            uint32_t x = (uint32_t)(offset * 321 + len);
            for (size_t i = 0; i < len; i++) {
                x = x * 1664525 + 1013904223;
                src[i] = (uint8_t)(x >> 24);
            }
            uint8_t *dst = dstbuf + 64 + ((offset * 7 + len) & 15);
            memset(dstbuf, 0xa5, sizeof(dstbuf));

            uint32_t adler = copyfunc(0x12345678, dst, src, len);

            EXPECT_EQ(adler, adler32_ref(0x12345678, src, len)) << "offset " << offset << " len " << len;
            EXPECT_EQ(0, memcmp(dst, src, len)) << "offset " << offset << " len " << len;
            size_t stray = 0;
            for (uint8_t *p = dstbuf; p < dstbuf + sizeof(dstbuf); p++) {
                if ((p < dst || p >= dst + len) && *p != 0xa5) {
                    stray++;
                }
            }
            EXPECT_EQ(stray, (size_t)0) << "offset " << offset << " len " << len;
        }
    }
}

/* Lengths around one and two NMAX blocks, with the data and starting sums that grow the sums fastest */
static void adler32_copy_blocks(adler32_copy_func copyfunc) {
    std::vector<uint8_t> src(2 * NMAX + 32 + 32, 0xff);
    std::vector<uint8_t> dst(2 * NMAX + 32);
    for (size_t base = NMAX; base <= 2 * NMAX; base += NMAX) {
        for (size_t len = base - 64; len <= base + 32; len++) {
            uint32_t expect = adler32_ref(0xfff0fff0, src.data(), len);
            for (size_t offset = 0; offset < 32; offset++) {
                EXPECT_EQ(copyfunc(0xfff0fff0, dst.data(), src.data() + offset, len), expect)
                    << "offset " << offset << " len " << len;
            }
        }
    }
}

#define TEST_ADLER32_COPY(name, copyfunc, support_flag) \
    TEST_P(adler32_copy_variant, name) { \
        if (!(support_flag)) { \
            GTEST_SKIP(); \
            Z_UNREACHABLE(); \
            return; \
        } \
        adler32_copy_test(copyfunc, GetParam()); \
    } \
    TEST(adler32_copy_lengths, name) { \
        if (!(support_flag)) { \
            GTEST_SKIP(); \
            Z_UNREACHABLE(); \
            return; \
        } \
        adler32_copy_lengths(copyfunc); \
    } \
    TEST(adler32_copy_blocks, name) { \
        if (!(support_flag)) { \
            GTEST_SKIP(); \
            Z_UNREACHABLE(); \
            return; \
        } \
        adler32_copy_blocks(copyfunc); \
    }

// Base test
#ifdef ADLER32_FALLBACK
TEST_ADLER32_COPY(c, adler32_copy_c, 1)
#endif

#ifdef DISABLE_RUNTIME_CPU_DETECTION
    // Native test
    TEST_ADLER32_COPY(native, native_adler32_copy, 1)
#else

#ifdef ARM_NEON
TEST_ADLER32_COPY(neon, adler32_copy_neon, test_cpu_features.arm.has_neon)
#endif
#ifdef ARM_NEON_DOTPROD
TEST_ADLER32_COPY(neon_dotprod, adler32_copy_neon_dotprod, test_cpu_features.arm.has_neon && test_cpu_features.arm.has_dotprod)
#endif
#if defined(POWER8_VSX)
TEST_ADLER32_COPY(power8, adler32_copy_power8, test_cpu_features.power.has_arch_2_07)
#elif defined(PPC_VMX)
TEST_ADLER32_COPY(vmx, adler32_copy_vmx, test_cpu_features.power.has_altivec)
#elif defined(RISCV_RVV)
TEST_ADLER32_COPY(rvv, adler32_copy_rvv, test_cpu_features.riscv.has_rvv)
#endif

#ifdef X86_SSSE3
TEST_ADLER32_COPY(ssse3, adler32_copy_ssse3, test_cpu_features.x86.has_ssse3)
#endif
#ifdef X86_SSE42
TEST_ADLER32_COPY(sse42, adler32_copy_sse42, test_cpu_features.x86.has_sse42)
#endif
#ifdef X86_AVX2
TEST_ADLER32_COPY(avx2, adler32_copy_avx2, test_cpu_features.x86.has_avx2)
#endif
#ifdef X86_AVX512
TEST_ADLER32_COPY(avx512, adler32_copy_avx512, test_cpu_features.x86.has_avx512_common)
#endif
#ifdef X86_AVX512VNNI
TEST_ADLER32_COPY(avx512_vnni, adler32_copy_avx512_vnni, test_cpu_features.x86.has_avx512vnni)
#endif

#ifdef LOONGARCH_LSX
TEST_ADLER32_COPY(lsx, adler32_copy_lsx, test_cpu_features.loongarch.has_lsx)
#endif
#ifdef LOONGARCH_LASX
TEST_ADLER32_COPY(lasx, adler32_copy_lasx, test_cpu_features.loongarch.has_lasx)
#endif

#ifdef MIPS_MSA
TEST_ADLER32_COPY(msa, adler32_copy_msa, test_cpu_features.mips.has_msa)
#endif

#endif
