# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.22)

# The version comes from version.txt. Release builds set ROUTER_VERSION instead.
if(DEFINED ENV{ROUTER_VERSION} AND NOT "$ENV{ROUTER_VERSION}" STREQUAL "")
    set(PROJECT_VER "$ENV{ROUTER_VERSION}")
else()
    file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/version.txt" PROJECT_VER LIMIT_COUNT 1)
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp-thread-router)
