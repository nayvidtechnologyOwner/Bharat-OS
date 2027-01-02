# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.20)

get_filename_component(BH_USB_DESC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../descriptor" ABSOLUTE)
get_filename_component(BH_USB_ENUM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../enumeration" ABSOLUTE)
get_filename_component(BH_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../.." ABSOLUTE)

if(NOT TARGET bh_usb_descriptor)
    add_subdirectory("${BH_USB_DESC_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/bh_usb_descriptor")
endif()

if(NOT TARGET bh_usb_cdc_ecm)
    add_library(bh_usb_cdc_ecm STATIC
        usb_cdc_ecm.c
        usb_cdc_ecm_virtual.c
        usb_cdc_ecm_netdev.c
    )
    target_include_directories(bh_usb_cdc_ecm PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${BH_USB_DESC_DIR}"
        "${BH_USB_ENUM_DIR}"
        "${BH_REPO_ROOT}/interface/include"
        "${BH_REPO_ROOT}/core/stacks/include"
        "${BH_REPO_ROOT}/core/kernel/include"
    )
    target_link_libraries(bh_usb_cdc_ecm PUBLIC bh_usb_descriptor)
    target_compile_features(bh_usb_cdc_ecm PUBLIC c_std_11)
    set_target_properties(bh_usb_cdc_ecm PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(bh_usb_cdc_ecm PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
        )
    endif()
endif()
