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
        # The fallback builds exactly the pinned source and only the plugins
        # required by the adapter smoke suite, rather than the editor executable.
        set(_rebuild_native_plugins kritalcmsengine krita_colorspaces_extensions
            kritadefaultpaintops kritacolorsmudgepaintop kritadeformpaintop kritacurvepaintop
            kritagridpaintop kritahairypaintop kritahatchingpaintop kritaparticlepaintop
            kritasketchpaintop kritaspraypaintop kritaroundmarkerpaintop kritaexperimentpaintop
            kritatangentnormalpaintop kritafilterop kritaexample kritacolorsfilters kritablurfilter
            kritaconvolutionfilters kritaunsharpfilter kritapixelizefilter
            kritaposterize kritathreshold)
        if(TARGET kritamypaintop)
            list(APPEND _rebuild_native_plugins kritamypaintop)
        endif()
        add_custom_target(rebuild-native-validation DEPENDS rebuild-engine-smoke rebuild-studio rebuild-ui-smoke ${_rebuild_native_plugins})
        set(_rebuild_plugin_manifest "")
        foreach(_plugin IN LISTS _rebuild_native_plugins)
            string(APPEND _rebuild_plugin_manifest "$<TARGET_FILE:${_plugin}>\n")
        endforeach()
        file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/rebuild-validation-plugins.txt"
            CONTENT "${_rebuild_plugin_manifest}")
    endif()
endmacro()
