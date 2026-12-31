/* power_features.c - POWER feature check
 * Copyright (C) 2020 Matheus Castanho <msc@linux.ibm.com>, IBM
 * Copyright (C) 2021-2024 Mika T. Lindqvist <postmaster@raasu.org>
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#if defined(PPC_FEATURES) || defined(POWER_FEATURES)

#include "zbuild.h"
#include "power_features.h"

#ifdef HAVE_SYS_AUXV_H
#  include <sys/auxv.h>
#endif
#if !defined(AT_HWCAP2) && defined(HAVE_LINUX_AUXVEC_H)
#  include <linux/auxvec.h>
#endif
#ifdef __FreeBSD__
#  include <machine/cpu.h>
#endif

#ifndef AT_HWCAP2
#  define AT_HWCAP2 26
#endif
#ifndef PPC_FEATURE_HAS_ALTIVEC
#  define PPC_FEATURE_HAS_ALTIVEC 0x10000000
#endif
#ifndef PPC_FEATURE2_ARCH_2_07
#  define PPC_FEATURE2_ARCH_2_07 0x80000000
#endif
#ifndef PPC_FEATURE2_ARCH_3_00
#  define PPC_FEATURE2_ARCH_3_00 0x00800000
#endif

void Z_INTERNAL power_check_features(struct power_cpu_features *features) {
#ifdef HAVE_SYS_AUXV_H
    unsigned long hwcap = 0;
#if defined(__FreeBSD__) || defined(__OpenBSD__)
    if (elf_aux_info(AT_HWCAP, &hwcap, sizeof(hwcap)) != 0)
        hwcap = 0;
#else
    hwcap = getauxval(AT_HWCAP);
#endif

    if (hwcap & PPC_FEATURE_HAS_ALTIVEC)
        features->has_altivec = 1;

    unsigned long hwcap2 = 0;
#if defined(__FreeBSD__) || defined(__OpenBSD__)
    if (elf_aux_info(AT_HWCAP2, &hwcap2, sizeof(hwcap2)) != 0)
        hwcap2 = 0;
#else
    hwcap2 = getauxval(AT_HWCAP2);
#endif

    if (hwcap2 & PPC_FEATURE2_ARCH_2_07)
        features->has_arch_2_07 = 1;
    if (hwcap2 & PPC_FEATURE2_ARCH_3_00)
        features->has_arch_3_00 = 1;
#else
    Z_UNUSED(features);
#endif
}

#endif
