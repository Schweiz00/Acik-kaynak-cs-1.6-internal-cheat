cmake_minimum_required(VERSION 3.21)
project(cs16-internal LANGUAGES C CXX)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "CS 1.6 32 bittir. Yapılandırma: cmake --preset win32")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/W3 /MP /utf-8 $<$<COMPILE_LANGUAGE:CXX>:/GR-> $<$<COMPILE_LANGUAGE:CXX>:/EHsc>)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN NOMINMAX)
    add_link_options(/PDBALTPATH:%_PDB%)
endif()

add_subdirectory(third_party)

# İstemci DLL'i
file(GLOB_RECURSE CLIENT_SOURCES CONFIGURE_DEPENDS src/*.cpp src/*.h)
add_library(cs16 SHARED ${CLIENT_SOURCES})
target_include_directories(cs16 PRIVATE src)
target_link_libraries(cs16 PRIVATE minhook imgui opengl32)

# Sunucu tarafı saçılma yaması
add_library(nospread SHARED server/nospread_server.cpp)

# DLL yükleyici
add_executable(inject injector/main.cpp)
