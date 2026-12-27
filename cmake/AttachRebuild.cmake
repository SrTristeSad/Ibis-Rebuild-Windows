# SPDX-License-Identifier: GPL-3.0-only
# Attach external targets after Krita's libraries are declared, without editing
# its source. CMake exposes the original command as _add_subdirectory.
if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    return()
endif()
get_filename_component(REBUILD_PROJECT_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
macro(add_subdirectory)
    _add_subdirectory(${ARGV})
    if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR AND "${ARGV0}" STREQUAL "krita")
        _add_subdirectory("${REBUILD_PROJECT_ROOT}/app" "${CMAKE_BINARY_DIR}/rebuild-app")
    endif()
endmacro()
