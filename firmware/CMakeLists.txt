# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.22)

# The version comes from version.txt. Release builds set ROUTER_VERSION instead.
if(DEFINED ENV{ROUTER_VERSION} AND NOT "$ENV{ROUTER_VERSION}" STREQUAL "")
    set(PROJECT_VER "$ENV{ROUTER_VERSION}")
else()
    file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/version.txt" PROJECT_VER LIMIT_COUNT 1)
    # Set up the build again when the file changes, or the old number stays.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/version.txt")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp-thread-router)

# The JSON parser calls itself once per level of nesting and by default allows 1000 levels, which
# overflows the web server's stack. Nothing we exchange is nested deeper than a few levels.
idf_component_get_property(json_library json COMPONENT_LIB)
target_compile_definitions(${json_library} PUBLIC CJSON_NESTING_LIMIT=16)
