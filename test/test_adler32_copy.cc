/* test_adler32_copy.cc -- test for adler32 implementations while copying
 * Copyright (C) 2025 Hans Kristian Rosbach
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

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

/* Bytewise reference that reduces after every byte; ground truth for the peel
 * test below (the copy of this helper in test_adler32.cc is not visible here). */
static uint32_t adler32_ref(uint32_t adler, const uint8_t *buf, size_t len) {
    uint32_t sum2 = (adler >> 16) & 0xffff;
    adler &= 0xffff;
    while (len--) {
        adler = (adler + *buf++) % BASE;
        sum2 = (sum2 + adler) % BASE;
    }
    return adler | (sum2 << 16);
}

/* The copying path peels to align the destination once len >= 4 KiB and, like
 * the hash path, leaves the carried sums unreduced across the peel, so the
 * deferred-seed u32 bound is tightest just after it. Exercise that with the
 * worst-case seed, all-0xff data, and every destination misalignment, checking
 * both the checksum and that the source was copied verbatim. */
static void adler32_copy_peel(adler32_copy_func copyfunc) {
    ALIGNED_(64) static uint8_t src[16 * 1024];
    ALIGNED_(64) static uint8_t dst[16 * 1024 + 64];
    memset(src, 0xff, sizeof(src));
    /* At the peel threshold, one past it, and a full chunk beyond it. */
    static const size_t lens[] = { 4096, 4097, 4096 + 5504 };
    for (size_t li = 0; li < sizeof(lens) / sizeof(lens[0]); ++li) {
        size_t len = lens[li];
        uint32_t expect = adler32_ref(0xffffffff, src, len);
        for (size_t offset = 0; offset < 32; ++offset) {
            memset(dst, 0, sizeof(dst));
            EXPECT_EQ(copyfunc(0xffffffff, dst + offset, src, len), expect)
                << "dst offset " << offset << " len " << len;
            EXPECT_EQ(0, memcmp(src, dst + offset, len))
                << "copy mismatch dst offset " << offset << " len " << len;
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
#ifdef ARM_SVE2
/* The kernel requires a 16-byte vector length; adler32_sve_vl_supported() lets
 * the functable (and these tests) fall back on other SVE2 vector lengths. */
TEST_ADLER32_COPY(sve, adler32_copy_sve,
                  test_cpu_features.arm.has_sve && test_cpu_features.arm.has_sve2 && adler32_sve_vl_supported())

/* The gated copy peel (len >= 4 KiB, destination alignment) is not reached by
 * the hash_tests strings, so cover it directly. */
TEST(adler32_copy_peel, sve) {
    if (!(test_cpu_features.arm.has_sve && test_cpu_features.arm.has_sve2 && adler32_sve_vl_supported())) {
        GTEST_SKIP();
        Z_UNREACHABLE();
        return;
    }
    adler32_copy_peel(adler32_copy_sve);
}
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

#endif
