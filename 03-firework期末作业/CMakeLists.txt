cmake_minimum_required(VERSION 3.20)

project(Fireworks LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Static CRT: the release folder only needs fireworks.exe.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_executable(fireworks WIN32 code/main.cpp code/audio.cpp code/smoke.cpp)

target_include_directories(fireworks PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glad/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glfw/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glm")

target_link_directories(fireworks PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glfw/lib")
target_link_libraries(fireworks PRIVATE glfw3 opengl32 winmm gdi32 user32 shell32)

if(MSVC)
    target_compile_options(fireworks PRIVATE /utf-8 /W3 /permissive-)
    # WIN32 executable with a normal main() entry point.
    target_link_options(fireworks PRIVATE /ENTRY:mainCRTStartup)
endif()

# Release executable goes straight into release/.
set_target_properties(fireworks PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY_DEBUG          "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE        "${CMAKE_CURRENT_SOURCE_DIR}/release"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_CURRENT_SOURCE_DIR}/release"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL     "${CMAKE_CURRENT_SOURCE_DIR}/release")

install(TARGETS fireworks RUNTIME DESTINATION .)
