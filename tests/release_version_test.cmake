cmake_minimum_required(VERSION 3.10)
include("${CMAKE_CURRENT_LIST_DIR}/../src/plugin_version.cmake")

if(NOT BP_PLUGIN_VERSION STREQUAL "${BP_UPSTREAM_VERSION}-wahltho.18")
    message(FATAL_ERROR "Fork identity or numeric upstream baseline lost")
endif()
if(NOT BP_UPSTREAM_VERSION STREQUAL "v1.17")
    message(FATAL_ERROR "Review the update regression cases for the new baseline")
endif()

file(READ "${CMAKE_CURRENT_LIST_DIR}/../src/cfg.cpp" CONFIG_SOURCE)
if(NOT CONFIG_SOURCE MATCHES
    "bp_release_version_is_newer\\(gitHubVersion.version, BP_UPSTREAM_VERSION\\)")
    message(FATAL_ERROR "Update check must use the reviewed upstream baseline")
endif()
file(READ "${CMAKE_CURRENT_LIST_DIR}/../build_release" RELEASE_SOURCE)
if(NOT RELEASE_SOURCE MATCHES "version=\\$\\(< VERSION\\)")
    message(FATAL_ERROR "Package naming must use the same VERSION as the binary")
endif()
file(WRITE "${TEST_WORK}/plugin_version_test.h"
    "#define BP_PLUGIN_VERSION \"${BP_PLUGIN_VERSION}\"\n"
    "#define BP_UPSTREAM_VERSION \"${BP_UPSTREAM_VERSION}\"\n")
