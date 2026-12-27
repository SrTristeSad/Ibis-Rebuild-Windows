# SPDX-License-Identifier: GPL-3.0-only
# Inject only our targets into the native top-level build, without editing Krita.
# The upstream project relies on CMAKE_SOURCE_DIR being its own directory.
if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    return()
endif()
get_filename_component(_rebuild_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
cmake_language(EVAL CODE "cmake_language(DEFER CALL add_subdirectory [[${_rebuild_root}/app]] [[${CMAKE_BINARY_DIR}/rebuild-app]])")
