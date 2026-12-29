# SPDX-License-Identifier: GPL-3.0-only
# Read the exact original interface without modifying its checkout.
find_package(Git REQUIRED)
find_package(Qt6 6.5 REQUIRED COMPONENTS Multimedia Svg)
set(paint_revision 26329570502573e13b12ad184d9a24fdaae4513f)
set(paint_source "${CMAKE_CURRENT_BINARY_DIR}/paint-${paint_revision}")
if(NOT EXISTS "${paint_source}/.git")
    execute_process(COMMAND "${GIT_EXECUTABLE}" clone --no-checkout
        https://github.com/SrTristeSad/interface.git "${paint_source}"
        COMMAND_ERROR_IS_FATAL ANY)
endif()
execute_process(COMMAND "${GIT_EXECUTABLE}" -c core.autocrlf=false checkout --detach "${paint_revision}"
    WORKING_DIRECTORY "${paint_source}" COMMAND_ERROR_IS_FATAL ANY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/native.patch")
configure_file("${paint_source}/src/main.cpp" "${CMAKE_CURRENT_BINARY_DIR}/PaintMain.cpp" COPYONLY)
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${CMAKE_BINARY_DIR}" "${GIT_EXECUTABLE}" apply --ignore-space-change
    "${CMAKE_CURRENT_LIST_DIR}/native.patch" WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    COMMAND_ERROR_IS_FATAL ANY)
file(STRINGS "${CMAKE_CURRENT_BINARY_DIR}/PaintMain.cpp" native_entry REGEX "bool nativeSmoke")
if(NOT native_entry)
    message(FATAL_ERROR "Paint integration patch missing")
endif()
target_sources(rebuild-studio PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/PaintMain.cpp")
target_include_directories(rebuild-studio PRIVATE "${paint_source}/src" "${CMAKE_CURRENT_LIST_DIR}")
target_link_libraries(rebuild-studio PRIVATE Qt6::Svg Qt6::Multimedia)
file(GLOB paint_icons "${paint_source}/assets/icons/svg/*.svg")
if(NOT paint_icons)
    message(FATAL_ERROR "Missing Paint Interface icons")
endif()
qt_add_resources(rebuild-studio "paint_icons" PREFIX "/" BASE "${paint_source}" FILES ${paint_icons})
