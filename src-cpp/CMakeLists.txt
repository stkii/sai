cmake_minimum_required(VERSION 3.20)
project(sai_engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(sai_core STATIC
  src/common/format.cpp
  src/common/report.cpp
  src/common/table.cpp
  src/engine.cpp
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
)
target_include_directories(sai_core PUBLIC include)
target_include_directories(sai_core SYSTEM PUBLIC external)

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
