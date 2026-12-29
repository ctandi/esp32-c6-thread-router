# SPDX-License-Identifier: MPL-2.0
# USB mode: the board is only a Thread radio for Home Assistant. See docs/PLAN-usb.md.
cmake_minimum_required(VERSION 3.22)

# One version number for both firmwares. Release builds set ROUTER_VERSION instead.
if(DEFINED ENV{ROUTER_VERSION} AND NOT "$ENV{ROUTER_VERSION}" STREQUAL "")
    set(PROJECT_VER "$ENV{ROUTER_VERSION}")
else()
    file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/../firmware/version.txt" PROJECT_VER LIMIT_COUNT 1)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                 "${CMAKE_CURRENT_LIST_DIR}/../firmware/version.txt")
endif()

# Home Assistant reads the radio's version text, so it starts with our name and version.
# The settings are made from the files each time, so that a new version takes effect.
file(WRITE "${CMAKE_BINARY_DIR}/sdkconfig.version" "CONFIG_OPENTHREAD_PACKAGE_NAME=\"etr-radio-${PROJECT_VER}\"\n")
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults;${CMAKE_BINARY_DIR}/sdkconfig.version")
set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
file(REMOVE "${SDKCONFIG}")

# Pins, antenna switch, light and board file are the same as in Wi-Fi mode.
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../firmware/components/board")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(esp-thread-radio)
