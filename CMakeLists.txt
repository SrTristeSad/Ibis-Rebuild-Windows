# SPDX-License-Identifier: GPL-3.0-only
cmake_minimum_required(VERSION 3.25)
project(RebuildStudioSuperbuild LANGUAGES NONE)
include(ExternalProject)
set(REBUILD_KRITA_CMAKE_ARGS "" CACHE STRING "Extra native Krita CMake arguments (semicolon-separated)")
ExternalProject_Add(rebuild_native
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/upstream/krita"
    BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/native"
    INSTALL_DIR "${CMAKE_INSTALL_PREFIX}"
    CMAKE_ARGS
        "-DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>"
        "-DCMAKE_PROJECT_krita_INCLUDE=${CMAKE_CURRENT_SOURCE_DIR}/cmake/AttachRebuild.cmake"
        -DBUILD_WITH_QT6=ON -DALLOW_UNSTABLE=QT6 -DBUILD_TESTING=OFF
        ${REBUILD_KRITA_CMAKE_ARGS}
    BUILD_ALWAYS TRUE
)
