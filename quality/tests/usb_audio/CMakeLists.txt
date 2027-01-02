# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.20)
project(bh_usb_audio_tests LANGUAGES C)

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
add_subdirectory("${BH_REPO_ROOT}/core/drivers/bus/usb/audio"
                 "${CMAKE_BINARY_DIR}/bh_usb_audio")

add_library(bh_audio_test_flags INTERFACE)
target_compile_options(bh_audio_test_flags INTERFACE
    -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
)
if(BH_USB_WARNINGS_AS_ERRORS)
    target_compile_options(bh_audio_test_flags INTERFACE -Werror)
endif()

# Need audio stacks library? We'll compile audio source files directly.
set(AUDIO_SRC
    ${BH_REPO_ROOT}/core/stacks/media/audio/bh_audio_sink.c
    ${BH_REPO_ROOT}/core/stacks/media/audio/bh_pcm.c
    ${BH_REPO_ROOT}/core/stacks/media/audio/bh_audio_playback.c
    ${BH_REPO_ROOT}/core/stacks/media/audio/bh_wav.c
)
add_library(bh_audio_stack STATIC ${AUDIO_SRC})
target_include_directories(bh_audio_stack PUBLIC
    ${BH_REPO_ROOT}/core/stacks/include
)
target_compile_features(bh_audio_stack PUBLIC c_std_11)

set(BH_AUDIO_TEST_TARGETS
    test_usb_audio_basic
)

foreach(t IN LISTS BH_AUDIO_TEST_TARGETS)
    add_executable(${t} "${t}.c")
    target_link_libraries(${t} PRIVATE bh_usb_audio bh_audio_stack bh_audio_test_flags)
    add_test(NAME ${t} COMMAND ${t})
endforeach()
