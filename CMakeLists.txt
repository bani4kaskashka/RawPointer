cmake_minimum_required(VERSION 3.21)
project(RawPointer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

set(RED4EXT_HEADER_ONLY ON CACHE BOOL "" FORCE)
add_subdirectory(deps/RED4ext.SDK)

add_library(RawPointer SHARED src/main.cpp)
target_link_libraries(RawPointer PRIVATE RED4ext::SDK)
target_compile_definitions(RawPointer PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
