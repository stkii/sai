cmake_minimum_required(VERSION 3.20)
project(sai_engine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# SPSS ファイルの読込 (ReadStat、MIT)。zlib は使わないため、.zsav は読めない。
add_library(readstat STATIC
  external/readstat/CKHashTable.c
  external/readstat/readstat_bits.c
  external/readstat/readstat_convert.c
  external/readstat/readstat_error.c
  external/readstat/readstat_io_unistd.c
  external/readstat/readstat_malloc.c
  external/readstat/readstat_metadata.c
  external/readstat/readstat_parser.c
  external/readstat/readstat_value.c
  external/readstat/readstat_variable.c
  external/readstat/readstat_writer.c
  external/readstat/spss/readstat_sav.c
  external/readstat/spss/readstat_sav_compress.c
  external/readstat/spss/readstat_sav_parse.c
  external/readstat/spss/readstat_sav_parse_timestamp.c
  external/readstat/spss/readstat_sav_read.c
  external/readstat/spss/readstat_spss.c
  external/readstat/spss/readstat_spss_parse.c
)
target_include_directories(readstat SYSTEM PUBLIC external/readstat)
target_compile_definitions(readstat PRIVATE HAVE_ZLIB=0)
if(WIN32)
  # Windows には iconv がない。公開ドメインの win_iconv を同梱する。
  target_sources(readstat PRIVATE external/win_iconv/win_iconv.c)
  target_include_directories(readstat SYSTEM PUBLIC external/win_iconv)
  target_compile_definitions(readstat PRIVATE ICONV_CONST=const _CRT_SECURE_NO_WARNINGS)
else()
  find_package(Iconv REQUIRED)
  target_link_libraries(readstat PUBLIC Iconv::Iconv)
endif()

add_library(sai_core STATIC
  src/common/format.cpp
  src/common/report.cpp
  src/common/table.cpp
  src/engine.cpp
  src/io/sav.cpp
  src/methods/anova.cpp
  src/methods/correlation.cpp
  src/methods/describe.cpp
  src/methods/distance.cpp
  src/methods/factor.cpp
  src/methods/mds.cpp
  src/methods/proximity.cpp
  src/methods/regression.cpp
  src/methods/reliability.cpp
  src/stats/anova_between.cpp
  src/stats/anova_within.cpp
  src/stats/correlation.cpp
  src/stats/descriptive.cpp
  src/stats/distance.cpp
  src/stats/distribution.cpp
  src/stats/factor_extraction.cpp
  src/stats/factor_rotation.cpp
  src/stats/matrix.cpp
  src/stats/mds.cpp
  src/stats/regression.cpp
  src/stats/reliability.cpp
  src/transform/reverse.cpp
)
target_include_directories(sai_core PUBLIC include)
target_include_directories(sai_core SYSTEM PUBLIC external)
target_link_libraries(sai_core PUBLIC readstat)

# 積和演算の融合は CPU によって結果の末尾の桁を変えるため無効にする
if(MSVC)
  target_compile_options(sai_core PUBLIC /utf-8 /fp:precise /W4)
else()
  target_compile_options(sai_core PUBLIC -ffp-contract=off -Wall -Wextra -Wpedantic)
endif()

add_executable(sai-engine src/main.cpp)
target_link_libraries(sai-engine PRIVATE sai_core)
install(TARGETS sai-engine RUNTIME DESTINATION bin)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
