foreach(name anova anova_method coerce correlation correlation_method descriptive describe distance distance_method
        factor factor_method format mds mds_method regression regression_method reliability reliability_method sav transform messages)
  add_executable(test_${name} test_${name}.cpp)
  target_link_libraries(test_${name} PRIVATE sai_core)
  target_compile_definitions(test_${name} PRIVATE
    SAI_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
  add_test(NAME ${name} COMMAND test_${name})
endforeach()

# 実行ファイルの引数と終了コードの規約
set(cli_fixtures "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/cli")
add_test(NAME cli_describe COMMAND sai-engine
  "${cli_fixtures}/describe_basic.json" "${CMAKE_CURRENT_BINARY_DIR}/describe_basic.out.json")
add_test(NAME cli_unsupported_method COMMAND sai-engine
  "${cli_fixtures}/unsupported_method.json" "${CMAKE_CURRENT_BINARY_DIR}/unsupported.out.json")
set_tests_properties(cli_unsupported_method PROPERTIES WILL_FAIL TRUE)
