cmake_minimum_required(VERSION 3.14...4.2.1)

include(FetchContent)

if(NOT DEFINED CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 11)
endif()
if(NOT DEFINED CMAKE_CXX_STANDARD_REQUIRED)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
endif()
if(NOT DEFINED CMAKE_CXX_EXTENSIONS)
    set(CMAKE_CXX_EXTENSIONS ON)
endif()

# Search for Google benchmark package
find_package(benchmark 1.9.4 QUIET)
if(NOT benchmark_FOUND)
    # Fetch google benchmark source code from official repository
    set(BENCHMARK_ENABLE_TESTING OFF)

    # Allow specifying alternative Google benchmark repository
    if(NOT DEFINED GBENCHMARK_REPOSITORY)
        set(GBENCHMARK_REPOSITORY https://github.com/google/benchmark.git)
    endif()
    if(NOT DEFINED GBENCHMARK_TAG)
        set(GBENCHMARK_TAG v1.9.5)
    endif()

    FetchContent_Declare(benchmark
        GIT_REPOSITORY ${GBENCHMARK_REPOSITORY}
        GIT_TAG ${GBENCHMARK_TAG}
        ${ZNG_FetchContent_Declare_EXCLUDE_FROM_ALL})

    ZNG_FetchContent_MakeAvailable(benchmark)

    # GCC 13+ false positive in std_function.h (google/benchmark#1973)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU")
        target_compile_options(benchmark PRIVATE -Wno-maybe-uninitialized)
    endif()

    # LCC: Suppress warnings in Google Benchmark
    if(CMAKE_CXX_COMPILER_ID MATCHES "LCC")
        target_compile_options(benchmark PRIVATE -Wno-invalid-offsetof -Wno-unused-function -Wno-conversion -Wno-error)
    endif()
endif()

# Public API benchmarks
set(BENCH_PUBLIC_SRCS
    benchmark_compress.cc
    benchmark_corpora.cc
    benchmark_data_types.cc
    benchmark_inflate.cc
    benchmark_inflate_chunked.cc
    benchmark_uncompress.cc
    benchmark_main.cc
    )

# Internal benchmarks
set(BENCH_INTERNAL_SRCS
    benchmark_adler32.cc
    benchmark_adler32_copy.cc
    benchmark_chunkmemset.cc
    benchmark_combine.cc
    benchmark_compare256.cc
    benchmark_compare256_rle.cc
    benchmark_crc32.cc
    benchmark_crc32_copy.cc
    benchmark_deflate.cc
    benchmark_insert_string.cc
    benchmark_longest_match.cc
    benchmark_slidehash.cc
    )

add_executable(benchmark_zlib ${BENCH_PUBLIC_SRCS})

target_compile_definitions(benchmark_zlib PRIVATE
    -DBENCHMARK_STATIC_DEFINE
    -DTEST_DATA_DIR="${PROJECT_SOURCE_DIR}/test/data")

if(MINGW)
    target_compile_definitions(benchmark_zlib PRIVATE -D_WIN32_WINNT=_WIN32_WINNT_WIN10)
endif()

target_include_directories(benchmark_zlib PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_BINARY_DIR}
    ${benchmark_SOURCE_DIR}/benchmark/include)

target_link_libraries(benchmark_zlib benchmark::benchmark)
if(ZLIB_LIBRARY)
    target_link_libraries(benchmark_zlib ${ZLIB_LIBRARY})
else()
    target_sources(benchmark_zlib PRIVATE ${BENCH_INTERNAL_SRCS})
    target_link_libraries(benchmark_zlib zlib-ng-static)
endif()

if(WIN32)
    target_link_libraries(benchmark_zlib shlwapi)
endif()

add_test(NAME benchmark_zlib
    COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR} $<TARGET_FILE:benchmark_zlib> "--benchmark_min_time=0")

if(WITH_BENCHMARK_APPS)
    option(BUILD_ALT_BENCH "Link against alternative zlib implementation" OFF)

    if(ZLIB_COMPAT AND NOT ZLIB_LIBRARY)
        # Have libpng find the zlib-ng being built, so it needs no installed zlib
        set(ZLIB_ROOT ${PROJECT_BINARY_DIR})
        set(ZLIB_LIBRARY zlib-ng-static)
        if(NOT TARGET ZLIB::ZLIB)
            add_library(ZLIB::ZLIB INTERFACE IMPORTED)
            target_link_libraries(ZLIB::ZLIB INTERFACE zlib-ng-static)
        endif()
    endif()

    # Search for libpng package
    find_package(PNG QUIET)

    if(NOT PNG_FOUND)
        # Keep libpng's own tests out of CTest, their programs are not built
        set(PNG_TESTS OFF)

        FetchContent_Declare(PNG
            GIT_REPOSITORY https://github.com/glennrp/libpng.git
            ${ZNG_FetchContent_Declare_EXCLUDE_FROM_ALL})

        ZNG_FetchContent_MakeAvailable(PNG)
        set(PNG_INCLUDE_DIRS ${png_SOURCE_DIR} ${png_BINARY_DIR})
        set(PNG_STATIC_LIBRARY png_static)
    else()
        set(PNG_STATIC_LIBRARY libpng.a)
    endif()

    set(BENCH_APP_SRCS
        benchmark_data_types.cc
        benchmark_png_encode.cc
        benchmark_png_decode.cc
        benchmark_png_decode_small.cc
        benchmark_main.cc
    )

    add_executable(benchmark_zlib_apps ${BENCH_APP_SRCS})

    if(BUILD_ALT_BENCH)
        set(ZLIB_ALT_LIB "libz.a" CACHE FILEPATH "Optional alternative zlib implementation (defaults to stock zlib)")
        add_executable(benchmark_zlib_apps_alt ${BENCH_APP_SRCS})
        target_link_libraries(benchmark_zlib_apps_alt ${PNG_STATIC_LIBRARY} ${ZLIB_ALT_LIB} benchmark::benchmark)
        target_compile_definitions(benchmark_zlib_apps_alt PRIVATE BUILD_ALT=1)
        target_include_directories(benchmark_zlib_apps_alt PRIVATE
            ${PROJECT_SOURCE_DIR}
            ${PROJECT_BINARY_DIR}
            ${PNG_INCLUDE_DIRS}
            ${benchmark_SOURCE_DIR}/benchmark/include)
    endif()

    target_include_directories(benchmark_zlib_apps PRIVATE
        ${PROJECT_SOURCE_DIR}
        ${PROJECT_BINARY_DIR}
        ${PNG_INCLUDE_DIRS}
        ${benchmark_SOURCE_DIR}/benchmark/include)

    # We need the static png library if we're statically linking to zlib,
    # otherwise it will resolve these things in the system provided dynamic
    # libraries (likely linked to stock zlib)
    target_link_libraries(benchmark_zlib_apps ${PNG_STATIC_LIBRARY} zlib-ng-static benchmark::benchmark)

    add_test(NAME benchmark_zlib_apps
        COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR} $<TARGET_FILE:benchmark_zlib_apps> "--benchmark_min_time=0")
endif()
