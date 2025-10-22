add_library(dr0trace_core STATIC
  common/util.cpp
  core/logger.cpp
  core/veh.cpp
  core/breakpoints.cpp
)
target_include_directories(dr0trace_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../include)
target_link_libraries(dr0trace_core PUBLIC Dbghelp)

add_library(dr0trace SHARED dll/trace_dll.cpp)
target_include_directories(dr0trace PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../include)
target_link_libraries(dr0trace PRIVATE dr0trace_core Dbghelp)

add_executable(dr0trace-cli cli/dr0trace_cli.cpp)
target_include_directories(dr0trace-cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../include)
target_link_libraries(dr0trace-cli PRIVATE dr0trace_core dr0trace)

install(TARGETS dr0trace dr0trace-cli RUNTIME DESTINATION bin LIBRARY DESTINATION bin ARCHIVE DESTINATION lib)
