/* test_crc32_copy.cc -- test for crc32 implementations while copying
 * Copyright (C) 2025 Hans Kristian Rosbach
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include <gtest/gtest.h>

extern "C" {
#  include "zbuild.h"
#  include "arch_functions.h"
#  include "test_cpu_features.h"
#  include "hash_test_strings_p.h"
}

class crc32_copy_variant : public ::testing::TestWithParam<hash_test> {
protected:
    uint8_t dstbuf[HASH_TEST_MAX_LENGTH];

public:
    /* Ensure that crc32 copy functions returns the correct crc and copies the data */
    void crc32_copy_test(crc32_copy_func copyfunc, hash_test params) {
        ASSERT_LE(params.len, HASH_TEST_MAX_LENGTH);

        uint32_t crc = copyfunc(params.initial_crc, dstbuf, params.buf, params.len);

        EXPECT_EQ(crc, params.expect_crc);
        EXPECT_EQ(0, memcmp(params.buf, dstbuf, params.len));
    }
};

INSTANTIATE_TEST_SUITE_P(crc32_copy, crc32_copy_variant, testing::ValuesIn(hash_tests));

#define TEST_CRC32_COPY(name, copyfunc, support_flag) \
    TEST_P(crc32_copy_variant, name) { \
        if (!(support_flag)) { \
            GTEST_SKIP(); \
            Z_UNREACHABLE(); \
            return; \
        } \
        crc32_copy_test(copyfunc, GetParam()); \
    }

// Base test
#ifdef CRC32_BRAID_FALLBACK
TEST_CRC32_COPY(braid, crc32_copy_braid, 1)
#endif
#ifdef CRC32_CHORBA_FALLBACK
TEST_CRC32_COPY(chorba, crc32_copy_chorba, 1)
#endif
#if defined(CRC32_CHORBA_VMX_FALLBACK) && !defined(DISABLE_RUNTIME_CPU_DETECTION)
TEST_CRC32_COPY(chorba_vmx, crc32_copy_chorba_vmx, test_cpu_features.power.has_altivec)

/* Exercise alignment peeling, the minimum fold length, and the 32 KiB window. */
TEST(crc32_copy, chorba_vmx_boundaries) {
    if (!test_cpu_features.power.has_altivec)
        GTEST_SKIP();

    ALIGNED_(16) uint8_t input[32769 + 15];
    uint8_t output[32769];
    uint32_t seed = 0x12345678;
    for (size_t idx = 0; idx < sizeof(input); idx++) {
        seed = seed * 1664525U + 1013904223U;
        input[idx] = (uint8_t)(seed >> 24);
    }

    for (size_t offset = 0; offset < 16; offset++) {
        const uint8_t *src = input + offset;
        size_t prefix = ALIGN_DIFF(src, 16);
        const size_t lengths[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
                                  607, 608, 609, 607 + prefix, 608 + prefix, 609 + prefix,
                                  8191, 8192, 8193, 8207 + prefix, 8208 + prefix,
                                  8209 + prefix, 32767, 32768, 32769};
        for (size_t len : lengths) {
            uint32_t expected = crc32_braid(seed, src, len);
            EXPECT_EQ(expected, crc32_chorba_vmx(seed, src, len));
            EXPECT_EQ(expected, crc32_copy_chorba_vmx(seed, output, src, len));
            EXPECT_EQ(0, memcmp(src, output, len));
        }
    }
}
#endif

#ifdef DISABLE_RUNTIME_CPU_DETECTION
    // Native test
    TEST_CRC32_COPY(native, native_crc32_copy, 1)
#else
    // Optimized functions
#  ifdef CRC32_CHORBA_SSE_FALLBACK
#    ifdef X86_SSE2
    TEST_CRC32_COPY(chorba_sse2, crc32_copy_chorba_sse2, test_cpu_features.x86.has_sse2)
#    endif
#    ifdef X86_SSE41
    TEST_CRC32_COPY(chorba_sse41, crc32_copy_chorba_sse41, test_cpu_features.x86.has_sse41)
#    endif
#  endif
#  ifdef ARM_CRC32
    TEST_CRC32_COPY(armv8, crc32_copy_armv8, test_cpu_features.arm.has_crc32)
#  endif
#  ifdef ARM_PMULL_EOR3
    TEST_CRC32_COPY(armv8_pmull_eor3, crc32_copy_armv8_pmull_eor3, test_cpu_features.arm.has_crc32 && test_cpu_features.arm.has_pmull && test_cpu_features.arm.has_eor3)
#  endif
#  ifdef LOONGARCH_CRC
    TEST_CRC32_COPY(loongarch, crc32_copy_loongarch64, test_cpu_features.loongarch.has_crc)
#  endif
#  ifdef RISCV_CRC32_ZBC
    TEST_CRC32_COPY(riscv, crc32_copy_riscv64_zbc, test_cpu_features.riscv.has_zbc)
#  endif
#  ifdef POWER8_VSX_CRC32
    TEST_CRC32_COPY(power8, crc32_copy_power8, test_cpu_features.power.has_arch_2_07)
#  endif
#  ifdef S390_VX
    TEST_CRC32_COPY(vx, crc32_copy_s390_vx, test_cpu_features.s390.has_vx)
#  endif
#  ifdef X86_PCLMULQDQ_CRC
    TEST_CRC32_COPY(pclmulqdq, crc32_copy_pclmulqdq, test_cpu_features.x86.has_pclmulqdq)
#  endif
#  ifdef X86_VPCLMULQDQ_AVX2
    TEST_CRC32_COPY(vpclmulqdq_avx2, crc32_copy_vpclmulqdq_avx2, (test_cpu_features.x86.has_pclmulqdq && test_cpu_features.x86.has_avx2 && test_cpu_features.x86.has_vpclmulqdq))
#  endif
#  ifdef X86_VPCLMULQDQ_AVX512
    TEST_CRC32_COPY(vpclmulqdq_avx512, crc32_copy_vpclmulqdq_avx512, (test_cpu_features.x86.has_pclmulqdq && test_cpu_features.x86.has_avx512_common && test_cpu_features.x86.has_vpclmulqdq))
#  endif

#endif
