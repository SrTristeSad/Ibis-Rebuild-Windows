# SPDX-License-Identifier: GPL-3.0-only
add_library(rebuild_adapter STATIC src/CatalogFilter.cpp src/Document.cpp src/ProjectFormat.cpp src/ImageFormat.cpp)
target_compile_features(rebuild_adapter PUBLIC cxx_std_17)
# Reuse the unmodified native brush-mask compositor as a private rendering
# component. It lives under libs/ui, but has no window/tool dependencies.
set(_mask_src "${CMAKE_SOURCE_DIR}/libs/ui/tool/strokes")
target_sources(rebuild_adapter PRIVATE
    "${_mask_src}/KisMaskingBrushRenderer.cpp"
    "${_mask_src}/KisMaskingBrushCompositeOpFactory.cpp")
target_include_directories(rebuild_adapter PRIVATE "${_mask_src}" "${CMAKE_BINARY_DIR}/libs/ui")
target_compile_definitions(rebuild_adapter PRIVATE KRITAUI_STATIC_DEFINE)
if(OpenEXR_FOUND)
    target_link_libraries(rebuild_adapter PRIVATE ${LINK_OPENEXR_LIB})
endif()
target_include_directories(rebuild_adapter PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
# Native internal headers are private. Use the same source and generated
# include directories as Krita's image library; no QtWidgets UI types exposed.
target_include_directories(rebuild_adapter PRIVATE
    "${CMAKE_SOURCE_DIR}/libs/image"
    "${CMAKE_BINARY_DIR}/libs/image"
    $<TARGET_PROPERTY:kritaimage,INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:kritapigment,INCLUDE_DIRECTORIES>
)
# Krita internal libraries intentionally use the same ABI/compiler as this target.
foreach(lib image pigment global command resources metadata widgets widgetutils psdutils koplugin store multiarch brush flake)
    target_include_directories(rebuild_adapter PRIVATE "${CMAKE_SOURCE_DIR}/libs/${lib}" "${CMAKE_BINARY_DIR}/libs/${lib}")
endforeach()
# The normal distribution links the source-built native libraries.
# The Windows validation path links the exact-version MSYS2 DLLs instead,
# avoiding unrelated compilation of Krita's editor UI.
option(REBUILD_VALIDATE_INSTALLED "Validate against the pinned installed MSYS2 engine" OFF)
if(REBUILD_VALIDATE_INSTALLED)
    if(NOT WIN32 OR NOT MINGW)
        message(FATAL_ERROR "Installed engine validation requires Windows MinGW")
    endif()
    foreach(lib kritaimage kritapigment kritalibbrush kritaflake kritacommand kritapsdutils
                kritaresources kritaglobal)
        if(NOT TARGET ${lib})
            continue()
        endif()
        find_library(REBUILD_IMPORT_${lib} NAMES ${lib} PATHS "${CMAKE_INSTALL_PREFIX}/lib" NO_DEFAULT_PATH)
        if(NOT REBUILD_IMPORT_${lib})
            # MinGW's linker supports linking directly to a PE DLL.
            find_file(REBUILD_DLL_${lib} NAMES "lib${lib}.dll" "${lib}.dll"
                      PATHS "${CMAKE_INSTALL_PREFIX}/bin" NO_DEFAULT_PATH REQUIRED)
            set(REBUILD_IMPORT_${lib} "${REBUILD_DLL_${lib}}")
        endif()
        target_link_libraries(rebuild_adapter PRIVATE "${REBUILD_IMPORT_${lib}}")
        target_include_directories(rebuild_adapter PRIVATE $<TARGET_PROPERTY:${lib},INCLUDE_DIRECTORIES>)
    endforeach()
    target_include_directories(rebuild_adapter PRIVATE
        "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}"
        "${CMAKE_SOURCE_DIR}/libs/flake/text" "${CMAKE_BINARY_DIR}/libs/flake/text")
    foreach(dep Qt6::Widgets Qt6::Xml Qt6::Svg Qt6::Concurrent Qt6::Network Qt6::Sql Qt6::Core5Compat
                KF6::I18n KF6::ConfigCore KF6::CoreAddons KF6::WidgetsAddons
                Eigen3::Eigen Boost::boost Freetype::Freetype HarfBuzz::HarfBuzz)
        if(TARGET ${dep})
            target_link_libraries(rebuild_adapter PRIVATE ${dep})
        endif()
    endforeach()
else()
    target_link_libraries(rebuild_adapter PRIVATE kritaimage kritapigment kritalibbrush kritaflake kritacommand kritapsdutils kritaresources kritaglobal)
endif()
target_link_libraries(rebuild_adapter PUBLIC Qt6::Core Qt6::Gui PRIVATE ZLIB::ZLIB WebP::webp)
