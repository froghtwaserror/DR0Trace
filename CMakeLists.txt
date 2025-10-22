cmake_minimum_required(VERSION 3.20)
project(DR0Trace LANGUAGES CXX)

option(ENABLE_SSE42 "Enable SSE4.2" ON)
option(ENABLE_AVX2 "Enable AVX2" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
add_compile_options(/W4 /permissive- /EHsc)
# Treat warnings as errors in CI; locally you can disable if you like.
if (DEFINED ENV{CI})
  add_compile_options(/WX)
endif()

add_subdirectory(src)
add_subdirectory(examples)
add_subdirectory(tests)

install(FILES schema/event.schema.json DESTINATION share/dr0trace)
