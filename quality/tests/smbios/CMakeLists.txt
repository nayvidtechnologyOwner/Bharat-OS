# SPDX-License-Identifier: MIT
#
# Standalone host test build for the portable SMBIOS parser.
# It does not use or modify the global Bharat-OS CMake tree.
#
# Example:
#   cmake -S quality/tests/smbios -B build/smbios-tests
#   cmake --build build/smbios-tests
#   ctest --test-dir build/smbios-tests --output-on-failure

cmake_minimum_required(VERSION 3.20)
project(bh_smbios_tests LANGUAGES C)

enable_testing()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(BH_SMBIOS_ENABLE_ASAN "Build with AddressSanitizer" OFF)
option(BH_SMBIOS_ENABLE_UBSAN "Build with UndefinedBehaviorSanitizer" OFF)
option(BH_SMBIOS_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

if(BH_SMBIOS_ENABLE_ASAN)
    add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address)
endif()

if(BH_SMBIOS_ENABLE_UBSAN)
    add_compile_options(-fsanitize=undefined -fno-sanitize-recover=all)
    add_link_options(-fsanitize=undefined)
endif()

set(BH_SMBIOS_DIR
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../core/lib/smbios)

add_subdirectory(${BH_SMBIOS_DIR} ${CMAKE_BINARY_DIR}/bh_smbios)

add_library(bh_smbios_test_flags INTERFACE)
target_compile_options(bh_smbios_test_flags INTERFACE
    -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
)
if(BH_SMBIOS_WARNINGS_AS_ERRORS)
    target_compile_options(bh_smbios_test_flags INTERFACE -Werror)
endif()
target_compile_definitions(bh_smbios_test_flags INTERFACE
    SMBIOS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
)

function(bh_add_smbios_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE bh_smbios bh_smbios_test_flags)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME ${name} COMMAND ${name})
endfunction()

bh_add_smbios_test(test_smbios test_smbios.c)
bh_add_smbios_test(demo_smbios demo_smbios.c)

# Deterministic fuzz/stress driver
add_executable(fuzz_smbios fuzz_smbios.c)
target_link_libraries(fuzz_smbios PRIVATE bh_smbios bh_smbios_test_flags)
target_include_directories(fuzz_smbios PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME fuzz_smbios_deterministic COMMAND fuzz_smbios)
