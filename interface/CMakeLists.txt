# SPDX-License-Identifier: GPL-3.0-only
add_library(rebuild_interface STATIC EditorWindow.cpp CanvasView.cpp EditorDialogs.cpp GalleryPage.cpp LayerList.cpp)
target_include_directories(rebuild_interface PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(rebuild_interface PUBLIC cxx_std_17)
target_link_libraries(rebuild_interface PUBLIC rebuild_adapter Qt6::Widgets)
