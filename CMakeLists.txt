cmake_minimum_required(VERSION 3.30)

# Toolchain selection, before project() decides
# Named modules are a hard requirement and Apple clang has none (verified on
# clang 21: it rejects both `import` and `export module`). Homebrew's llvm
# formula is upstream LLVM, so on macOS the build prefers it over whatever the
# IDE picked by default. This has to run before project(), because that is where
# the compiler is chosen; CMakePresets.json spells the same preference out for
# command-line and CI use.
option(CONFIGURATION_PREFER_LLVM
        "Use Homebrew LLVM instead of Apple clang on macOS" ON)

if(CONFIGURATION_PREFER_LLVM AND CMAKE_HOST_APPLE AND NOT CMAKE_CROSSCOMPILING)
    set(_llvm_prefixes "/opt/homebrew/opt/llvm" "/usr/local/opt/llvm")

    set(_llvm_root "")
    foreach(_prefix IN LISTS _llvm_prefixes)
        if(EXISTS "${_prefix}/bin/clang++")
            set(_llvm_root "${_prefix}")
            break()
        endif()
    endforeach()

    # Only step on an Apple toolchain or an unset compiler. A compiler named on
    # the command line or in a cache — including a Homebrew or Xcode clang the
    # user chose deliberately — is left alone. The pattern covers /usr/bin, the
    # Command Line Tools, and an Xcode toolchain path at any depth.
    set(_apple_pattern "^/usr/bin/|Xcode.*usr/bin/|CommandLineTools")

    foreach(_var IN ITEMS CMAKE_C_COMPILER CMAKE_CXX_COMPILER)
        set(_current "${${_var}}")
        if(_current STREQUAL "" OR _current MATCHES "${_apple_pattern}")
            if(_var STREQUAL "CMAKE_C_COMPILER")
                set(_replacement "${_llvm_root}/bin/clang")
                set(_doc "C compiler")
            else()
                set(_replacement "${_llvm_root}/bin/clang++")
                set(_doc "C++ compiler")
            endif()

            if(_llvm_root AND NOT _current STREQUAL _replacement)
                set(${_var} "${_replacement}" CACHE FILEPATH "${_doc}" FORCE)
                if(_current STREQUAL "")
                    message(STATUS "${_var}: using upstream LLVM at ${_llvm_root} "
                            "(Apple clang has no named modules)")
                else()
                    message(STATUS "${_var}: ${_current} has no named modules; "
                            "using upstream LLVM at ${_llvm_root}")
                endif()
            endif()
        endif()
    endforeach()
endif()

project(configuration VERSION 2.0.2 LANGUAGES CXX)

# If no upstream LLVM was found above, stop here with the fix spelled out
# rather than letting the compiler fail later on a module syntax error.
if(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
    message(FATAL_ERROR
        "Apple clang does not support named modules, and this library needs them.\n"
        "Install upstream LLVM and configure with it:\n"
        "  brew install llvm\n"
        "  cmake --preset debug             # from CMakePresets.json\n"
        "or\n"
        "  cmake -B build -DCMAKE_CXX_COMPILER=/opt/homebrew/opt/llvm/bin/clang++\n"
        "A build directory already configured with Apple clang is reselected "
        "automatically, because the switch above runs before project(). If "
        "Apple clang is what you really want, this library cannot build with it.")
endif()

set(CMAKE_PROJECT_HOMEPAGE_URL "https://github.com/AbstractSoft/configuration")
set(CMAKE_PROJECT_DESCRIPTION "JSON based configuration library")
set(CMAKE_PROJECT_COPYRIGHT "Copyright (C) 2026 Eduard Ghergu, PhD <eduard.ghergu@professional-programmer.com>")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Dependencies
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
    # -fno-sanitize-recover=all makes UndefinedBehaviorSanitizer abort instead
    # of printing and carrying on, so a test that trips UB fails loudly rather
    # than passing with a note in its stderr.
    set(SANITIZER_FLAGS "-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${SANITIZER_FLAGS}")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${SANITIZER_FLAGS}")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${SANITIZER_FLAGS}")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} ${SANITIZER_FLAGS}")
    set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -O0 -g")
    set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -O0 -g")
endif()

# Output directory: <repo>/out/<Debug|Release>/, anchored to the source dir so
# it stays put however deep the build directory is nested (a preset uses
# build/<presetName>, one level below the plain build/ CLion creates).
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
set(OUTPUT_DIR "${PROJECT_SOURCE_DIR}/out/${BUILD_TYPE}")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${OUTPUT_DIR}")

# Ensure output directory exists before linking
add_custom_target(create_output_dir ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory "${OUTPUT_DIR}"
)

# The library
# Shared on purpose: the JSON implementation is compiled once into this library
# and never into a consumer. The module interface unit goes in through the
# CXX_MODULES file set, not through add_library(): listing it in both places
# makes CMake warn that the source already belongs to the file set.
add_library(configuration SHARED
        src/configuration_impl.cpp
)
add_dependencies(configuration create_output_dir)
add_library(${PROJECT_NAME}::${PROJECT_NAME} ALIAS ${PROJECT_NAME})

# One partition file per type. The primary interface unit re-exports them all,
# so consumers still write a single import configuration;.
target_sources(configuration PUBLIC FILE_SET CXX_MODULES FILES
        src/configuration.cppm
        src/configuration_error.cppm
        src/configuration_field.cppm
        src/configuration_json.cppm
        src/configuration_bind.cppm
        src/configuration_document.cppm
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

# Tests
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

    # GoogleTest 1.14 trips clang 23's -Wcharacter-conversion inside its own
    # header (gtest-printers.h:502 converts char8_t to char32_t), which shows up
    # in the IDE log on every clean build. The diagnostic belongs to the
    # dependency, so it is silenced there and only there: the library, the tests
    # and the smoke target keep the full -Wall -Wextra -Wpedantic set. Remove
    # this block when GoogleTest is bumped past 1.14, once the dependency is
    # clean under clang 23 on its own.
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        foreach(_gtest_target IN ITEMS gtest gtest_main gmock gmock_main)
            if(TARGET ${_gtest_target})
                target_compile_options(${_gtest_target} PRIVATE -Wno-character-conversion)
            endif()
        endforeach()
    endif()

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

    # The fuzz target. EXCLUDE_FROM_ALL, so it is never built by
    # `cmake --build --preset debug`, never runs under ctest, and the matrix
    # stays two presets and 54 tests. It is a target rather than a hand-written
    # clang command line because a hand-written one is invisible to
    # compile_commands.json, so clang-tidy never reads it and it can rot
    # unnoticed. Build it on demand:
    #
    #   cmake --build build/debug --target fuzz_configuration
    #
    # libFuzzer ships with clang only, so the target does not exist under GCC.
    # Build it in a sanitizer directory (-DENABLE_SANITIZERS=ON) to instrument
    # the library as well: the harness alone leaves the parser, which lives in
    # the shared library, unsanitized.
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        add_executable(fuzz_configuration EXCLUDE_FROM_ALL
                tests/fuzz_configuration.cpp
        )
        target_link_libraries(fuzz_configuration PRIVATE configuration)
        add_dependencies(fuzz_configuration create_output_dir)

        # -O1 overrides the -O0 of a Debug build on purpose: a fuzzer spends its
        # time in the code it is feeding, and -O0 costs roughly an order of
        # magnitude of executions per second.
        target_compile_options(fuzz_configuration PRIVATE
                -O1
                -g
                -fsanitize=fuzzer,address,undefined
                -fno-omit-frame-pointer
                -fno-sanitize-recover=all
                -Wall -Wextra -Wpedantic
        )
        target_link_options(fuzz_configuration PRIVATE
                -fsanitize=fuzzer,address,undefined
                -fno-omit-frame-pointer
        )
    endif()
endif()
