# detect-hwcap.cmake -- Detect whether the headers have the hwcap defines for run-time CPU detection
# Licensed under the Zlib license, see LICENSE.md for details

# The *_features.c files add the defines that are missing, so these checks only report them.

macro(check_hwcap_define DEFINE VARIABLE)
    set(HWCAP_HEADERS sys/auxv.h)
    if(HAVE_ASM_HWCAP_H)
        list(APPEND HWCAP_HEADERS asm/hwcap.h)
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
        list(APPEND HWCAP_HEADERS machine/cpu.h)
    endif()
    check_symbol_exists(${DEFINE} "${HWCAP_HEADERS}" ${VARIABLE})
    if(NOT ${VARIABLE} AND WITH_RUNTIME_CPU_DETECTION)
        if(HAVE_SYS_AUXV_H)
            message(WARNING "${DEFINE} not present in sys/auxv.h; defining it as a fallback for runtime detection.")
        else()
            message(STATUS "${DEFINE} not present in sys/auxv.h; cannot detect support at runtime.")
        endif()
    endif()
endmacro()

macro(check_arm_hwcap)
    if(HAVE_SYS_AUXV_H)
        if(ARCH_64BIT)
            foreach(NAME PMULL CRC32 CPUID SHA3 ASIMDDP)
                check_hwcap_define(HWCAP_${NAME} HAVE_HWCAP_${NAME})
            endforeach()
        else()
            check_hwcap_define(HWCAP2_CRC32 HAVE_HWCAP2_CRC32)
        endif()
    endif()
endmacro()

macro(check_ppc_hwcap)
    check_hwcap_define(PPC_FEATURE_HAS_ALTIVEC HAVE_PPC_HWCAP)
endmacro()

macro(check_power8_hwcap)
    check_hwcap_define(PPC_FEATURE2_ARCH_2_07 HAVE_POWER8_HWCAP)
endmacro()

macro(check_power9_hwcap)
    check_hwcap_define(PPC_FEATURE2_ARCH_3_00 HAVE_POWER9_HWCAP)
endmacro()

macro(check_s390_hwcap)
    check_hwcap_define(HWCAP_S390_VXRS HAVE_S390_HWCAP)
endmacro()
