add_executable(tests tests/test_runner.cpp)
target_link_libraries(tests PRIVATE dr0trace_core)
add_test(NAME dr0trace_selfcheck COMMAND dr0trace-cli self-check)
