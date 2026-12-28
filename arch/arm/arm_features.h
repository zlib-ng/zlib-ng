/* arm_features.h -- check for ARM features.
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#ifndef ARM_FEATURES_H_
#define ARM_FEATURES_H_

struct arm_cpu_features {
    int has_simd;
    int has_neon;
    int has_crc32;
    int has_dotprod;
    int has_pmull;
    int has_eor3;
    int has_fast_pmull;
    int has_sve;
    int has_sve2;
};

void Z_INTERNAL arm_check_features(struct arm_cpu_features *features);

#endif /* ARM_FEATURES_H_ */
