/* benchmark_combine.cc -- benchmark adler32_combine() and crc32_combine()
 * Copyright (C) 2026 Nathan Moinvaziri
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include <benchmark/benchmark.h>
#include <random>
#include <vector>

extern "C" {
#  include "zbuild.h"
#  if defined(ZLIB_COMPAT)
#    include "zlib.h"
#  else
#    include "zlib-ng.h"
#  endif
}

// Enough random lengths that the branch predictor cannot learn them
#define NUM_LENGTHS 32768

#define CHECK1 0x12345678u
#define CHECK2 0x9abcdef0u

static std::vector<z_off_t> make_lengths(int64_t max_len, bool is_random) {
    std::vector<z_off_t> lengths(NUM_LENGTHS, (z_off_t)max_len);
    std::mt19937 rng;

    if (is_random) {
        for (z_off_t &len : lengths)
            len = (z_off_t)(1 + rng() % (uint32_t)max_len);
    }
    return lengths;
}

static void bench_adler32_combine(benchmark::State& state, bool is_random) {
    const std::vector<z_off_t> lengths = make_lengths(state.range(0), is_random);
    uint32_t check = CHECK1;
    size_t idx = 0;

    for (auto _ : state) {
        check = (uint32_t)PREFIX(adler32_combine)(check, CHECK2, lengths[idx++ % NUM_LENGTHS]);
        benchmark::DoNotOptimize(check);
    }
}

static void bench_crc32_combine(benchmark::State& state, bool is_random) {
    const std::vector<z_off_t> lengths = make_lengths(state.range(0), is_random);
    uint32_t check = CHECK1;
    size_t idx = 0;

    for (auto _ : state) {
        check = (uint32_t)PREFIX(crc32_combine)(check, CHECK2, lengths[idx++ % NUM_LENGTHS]);
        benchmark::DoNotOptimize(check);
    }
}

static void bench_crc32_combine_gen(benchmark::State& state, bool is_random) {
    const std::vector<z_off_t> lengths = make_lengths(state.range(0), is_random);
    size_t idx = 0;

    for (auto _ : state) {
        uint32_t op = (uint32_t)PREFIX(crc32_combine_gen)(lengths[idx++ % NUM_LENGTHS]);
        benchmark::DoNotOptimize(op);
    }
}

static void bench_crc32_combine_op(benchmark::State& state) {
    const uint32_t op = (uint32_t)PREFIX(crc32_combine_gen)((z_off_t)state.range(0));
    uint32_t check = CHECK1;

    for (auto _ : state) {
        check = (uint32_t)PREFIX(crc32_combine_op)(check, CHECK2, op);
        benchmark::DoNotOptimize(check);
    }
}

// The time of crc32_combine() depends on the bits set in the length, so use powers of two and other lengths
#define BENCHMARK_COMBINE(func, name) \
    BENCHMARK_CAPTURE(func, fixed, false)->Name(name "/fixed") \
        ->Arg(65535)->Arg(128<<10)->Arg(1000000)->Arg(1<<20)->Arg(1<<30); \
    BENCHMARK_CAPTURE(func, random, true)->Name(name "/random")->Arg(1<<20)

BENCHMARK_COMBINE(bench_adler32_combine, "adler32_combine");
BENCHMARK_COMBINE(bench_crc32_combine, "crc32_combine");
BENCHMARK_COMBINE(bench_crc32_combine_gen, "crc32_combine_gen");
BENCHMARK(bench_crc32_combine_op)->Name("crc32_combine_op")->Arg(128<<10);
