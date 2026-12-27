# SPDX-License-Identifier: GPL-3.0-only
add_library(rebuild_adapter STATIC src/Document.cpp src/ProjectFormat.cpp src/ImageFormat.cpp)
target_compile_features(rebuild_adapter PUBLIC cxx_std_17)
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
target_link_libraries(rebuild_adapter PUBLIC Qt6::Core Qt6::Gui PRIVATE kritaimage kritapigment kritalibbrush kritaflake kritacommand kritapsdutils ZLIB::ZLIB WebP::webp)
