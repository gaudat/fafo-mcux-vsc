
# Copyright 2026 NXP
#
# SPDX-License-Identifier: BSD-3-Clause

cmake_minimum_required(VERSION 3.22.0)

cmake_path(APPEND conf_file_path ${CMAKE_CURRENT_LIST_DIR} ${board} prj.conf)
set(CONF_FILE ${conf_file_path} ${CONF_FILE})
include(${SdkRootDirPath}/cmake/extension/mcux.cmake)

project(iled_blinky LANGUAGES C CXX ASM PROJECT_BOARD_PORT_PATH ${board_root}/${board}/demo_apps/led_blinky)


include(${board}/board_files.cmake)
include(${SdkRootDirPath}/CMakeLists.txt)

mcux_add_configuration(
    CC "-DXIP_BOOT_HEADER_ENABLE=1"
    CX "-DXIP_BOOT_HEADER_ENABLE=1"
)

mcux_add_source(
    SOURCES led_blinky.c
    flexspi_nor_config.c
)

mcux_add_mdk_configuration(
    LD "--diag_suppress 6329"
)

mcux_convert_binary(BINARY ${APPLICATION_BINARY_DIR}/${MCUX_SDK_PROJECT_NAME}.bin)
mcux_add_config_mex_path( PATH ${board} )
mcux_add_include(INCLUDES .)
