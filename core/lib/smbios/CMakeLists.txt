# SPDX-License-Identifier: MIT
#
# Standalone static library target for the portable SMBIOS parser.
# This file does not touch the global Bharat-OS build.

cmake_minimum_required(VERSION 3.20)

if(NOT TARGET bh_smbios)
    add_library(bh_smbios STATIC smbios.c)
    target_include_directories(bh_smbios PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(bh_smbios PUBLIC c_std_11)
    set_target_properties(bh_smbios PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(bh_smbios PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
        )
    endif()
endif()
