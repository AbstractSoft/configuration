cmake_minimum_required(VERSION 3.30)
project(configuration VERSION 2.0.0 LANGUAGES CXX)

# Named modules are the whole point of this build, and not every compiler on
# macOS has them. Apple clang has no named-module support as of clang 21
# (verified: it rejects both `import` and `export module`), so it is refused
# here with the fix spelled out rather than failing later in the compile.
if(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
    message(FATAL_ERROR
        "Apple clang does not support named modules. Configure with LLVM/Clang, for example:\n"
        "  cmake -B build -DCMAKE_CXX_COMPILER=/opt/homebrew/opt/llvm/bin/clang++")
endif()

set(CMAKE_PROJECT_HOMEPAGE_URL "https://github.com/AbstractSoft/configuration")
set(CMAKE_PROJECT_DESCRIPTION "JSON based configuration library")
set(CMAKE_PROJECT_COPYRIGHT "Copyright (C) 2026 Eduard Ghergu, PhD <eduard.ghergu@professional-programmer.com>")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# SHARED is the default so the JSON implementation stays inside one dynamic
# library. Set STATIC to link the same code into a single binary.
set(CONFIGURATION_LIBRARY_TYPE "SHARED" CACHE STRING
        "Kind of library target to build: SHARED, STATIC or OBJECT")
set_property(CACHE CONFIGURATION_LIBRARY_TYPE PROPERTY STRINGS SHARED STATIC OBJECT)

# ── Dependencies ───────────────────────────────────────────────────────────
# The JSON library is a private dependency: it is compiled into the library and
# its headers are not part of a consumer's include path.
include(FetchContent)

FetchContent_Declare(
        nlohmann_json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG v3.11.3
)
FetchContent_MakeAvailable(nlohmann_json)

# Sanitizer support
option(ENABLE_SANITIZERS "Enable sanitizers for Debug builds" OFF)

if(ENABLE_SANITIZERS AND CMAKE_BUILD_TYPE STREQUAL "Debug")
    message(STATUS "Enabling sanitizers for Debug build")
    set(SANITIZER_FLAGS "-fsanitize=address,undefined -fno-omit-frame-pointer")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${SANITIZER_FLAGS}")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${SANITIZER_FLAGS}")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${SANITIZER_FLAGS}")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} ${SANITIZER_FLAGS}")
    set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -O0 -g")
    set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -O0 -g")
endif()

# Output directory: out/<Debug|Release>/
set(BUILD_TYPE "${CMAKE_BUILD_TYPE}")
if(CMAKE_CONFIGURATION_TYPES)
    if("${CMAKE_CFG_INTDIR}" STREQUAL ".")
        set(BUILD_TYPE "${CMAKE_BUILD_TYPE}")
    else()
        set(BUILD_TYPE "${CMAKE_CFG_INTDIR}")
    endif()
else()
    if("${BUILD_TYPE}" STREQUAL "")
        set(BUILD_TYPE "Debug")
    endif()
endif()
set(OUTPUT_DIR "${CMAKE_BINARY_DIR}/../out/${BUILD_TYPE}")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${OUTPUT_DIR}")

# Ensure output directory exists before linking
add_custom_target(create_output_dir ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory "${OUTPUT_DIR}"
)

# ── The library ────────────────────────────────────────────────────────────
# The module interface unit goes in through the CXX_MODULES file set, not
# through add_library(): listing it in both places makes CMake warn that the
# source already belongs to the file set.
add_library(configuration ${CONFIGURATION_LIBRARY_TYPE}
        src/configuration_impl.cpp
)
add_dependencies(configuration create_output_dir)
add_library(${PROJECT_NAME}::${PROJECT_NAME} ALIAS ${PROJECT_NAME})

target_sources(configuration PUBLIC FILE_SET CXX_MODULES FILES
        src/configuration.cppm
)

# The JSON library is a private dependency on purpose: json.hpp is included by
# exactly one translation unit here, so a consumer's include path never grows a
# nlohmann directory and no JSON template is instantiated in a consumer.
target_link_libraries(configuration
        PRIVATE nlohmann_json::nlohmann_json
)

set_target_properties(configuration PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        CXX_STANDARD 23
        CXX_STANDARD_REQUIRED ON
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR}
)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # GCC still gates modules behind this flag. Not verified in this
    # environment: no GCC toolchain is installed on this machine.
    target_compile_options(configuration PRIVATE -fmodules-ts)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(configuration PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ── Tests ──────────────────────────────────────────────────────────────────

option(BUILD_TESTS "Build unit tests" ON)

if(BUILD_TESTS)
    enable_testing()

    FetchContent_Declare(
            googletest
            GIT_REPOSITORY https://github.com/google/googletest.git
            GIT_TAG v1.14.0
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    add_executable(configuration_tests
            tests/configuration_test.cpp
    )

    # The tests build JSON fixtures with nlohmann directly. That is a test-only
    # convenience: the library itself does not offer those headers to consumers,
    # so this target asks for them explicitly.
    target_link_libraries(configuration_tests PRIVATE
            configuration
            nlohmann_json::nlohmann_json
            GTest::gtest_main
            GTest::gmock_main
    )

    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(configuration_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    include(GoogleTest)
    gtest_discover_tests(configuration_tests)

    # The firewall check. This target sees nothing but the module: no nlohmann
    # include path, no header. If the JSON types ever leak back into the module
    # interface, this is the target that stops building.
    add_executable(configuration_consumer_smoke
            tests/consumer_smoke.cpp
    )
    target_link_libraries(configuration_consumer_smoke PRIVATE
            configuration
    )
    add_dependencies(configuration_consumer_smoke create_output_dir)

    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(configuration_consumer_smoke PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    add_test(NAME encapsulation COMMAND configuration_consumer_smoke)
endif()
