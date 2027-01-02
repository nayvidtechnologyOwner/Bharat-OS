# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.20)
project(bh_usb_cdc_ecm_tests LANGUAGES C)

enable_testing()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(BH_USB_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(BH_USB_ENABLE_SANITIZERS "Build with ASan/UBSan" OFF)

if(BH_USB_ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address,undefined)
endif()

get_filename_component(BH_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
add_subdirectory("${BH_REPO_ROOT}/core/drivers/bus/usb/cdc_ecm"
                 "${CMAKE_BINARY_DIR}/bh_usb_cdc_ecm")

add_library(bh_ecm_test_flags INTERFACE)
target_compile_options(bh_ecm_test_flags INTERFACE
    -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
)
if(BH_USB_WARNINGS_AS_ERRORS)
    target_compile_options(bh_ecm_test_flags INTERFACE -Werror)
endif()

set(BH_ECM_TEST_TARGETS
    test_cdc_ecm_basic
)

foreach(t IN LISTS BH_ECM_TEST_TARGETS)
    add_executable(${t} "${t}.c")
    target_link_libraries(${t} PRIVATE bh_usb_cdc_ecm bh_ecm_test_flags)
    add_test(NAME ${t} COMMAND ${t})
endforeach()
