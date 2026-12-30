cmake_minimum_required(VERSION 3.25.0)

project(pigeon_vst
    VERSION 1.0.0.1
    DESCRIPTION "Pigeon Input and Pigeon Output NDI VST3 Audio Plugins for Linux"
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Use system freetype rather than any bundled JDK freetype on PATH.
if(EXISTS "/usr/lib/x86_64-linux-gnu/libfreetype.so" AND NOT DEFINED FREETYPE_LIBRARY)
    set(FREETYPE_LIBRARY "/usr/lib/x86_64-linux-gnu/libfreetype.so" CACHE FILEPATH "" FORCE)
endif()
if(EXISTS "/usr/include/freetype2/ft2build.h" AND NOT DEFINED FREETYPE_INCLUDE_DIRS)
    set(FREETYPE_INCLUDE_DIRS "/usr/include/freetype2" CACHE PATH "" FORCE)
endif()

set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
option(SMTG_RUN_VST_VALIDATOR "Run VST validator on VST3 Plug-ins" ON)
set(SMTG_CREATE_MODULE_INFO ON CACHE BOOL "" FORCE)
set(SMTG_ADD_VST3_UTILITIES ON CACHE BOOL "" FORCE)

option(PIGEON_FETCH_VST3_SDK "Automatically fetch Steinberg VST3 SDK if VST3_SDK_ROOT is not set" ON)
set(VST3_SDK_ROOT "" CACHE PATH "Path to local Steinberg VST3 SDK root (skips auto-fetch when set)")

if(VST3_SDK_ROOT)
    if(NOT EXISTS "${VST3_SDK_ROOT}/CMakeLists.txt")
        message(FATAL_ERROR "Steinberg VST3 SDK not found at VST3_SDK_ROOT=${VST3_SDK_ROOT}")
    endif()
    add_subdirectory("${VST3_SDK_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/vst3sdk" EXCLUDE_FROM_ALL)
elseif(PIGEON_FETCH_VST3_SDK)
    include(FetchContent)
    message(STATUS "[Pigeon] Fetching Steinberg VST3 SDK (v3.8.1_build_84)...")
    FetchContent_Declare(
        vst3sdk
        GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
        GIT_TAG v3.8.1_build_84
        GIT_SHALLOW TRUE
        GIT_SUBMODULES "base;cmake;pluginterfaces;public.sdk;vstgui4"
    )
    FetchContent_MakeAvailable(vst3sdk)
    set(VST3_SDK_ROOT "${vst3sdk_SOURCE_DIR}")
else()
    message(FATAL_ERROR "Steinberg VST3 SDK not found. Pass -DVST3_SDK_ROOT=/path/to/vst3sdk or enable -DPIGEON_FETCH_VST3_SDK=ON")
endif()

smtg_enable_vst3_sdk()

# Build VSTGUI without VSTGUI_STANDALONE (which requires gtkmm-3.0).
set(SMTG_VSTGUI_SOURCE_DIR "${VST3_SDK_ROOT}/vstgui4")
set(VSTGUI_DISABLE_UNITTESTS 1)
set(VSTGUI_STANDALONE_EXAMPLES OFF)
set(VSTGUI_STANDALONE OFF)
set(VSTGUI_TOOLS OFF)
set(VSTGUI_ENABLE_DEPRECATED_METHODS OFF CACHE BOOL "" FORCE)
set(VSTGUI_ENABLE_WAYLAND_SUPPORT ${SMTG_ENABLE_WAYLAND_SUPPORT})
add_subdirectory("${SMTG_VSTGUI_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/VSTGUI.build" EXCLUDE_FROM_ALL)

add_library(vstgui_support STATIC
    "${SMTG_VSTGUI_SOURCE_DIR}/vstgui/plugin-bindings/vst3groupcontroller.cpp"
    "${SMTG_VSTGUI_SOURCE_DIR}/vstgui/plugin-bindings/vst3groupcontroller.h"
    "${SMTG_VSTGUI_SOURCE_DIR}/vstgui/plugin-bindings/vst3padcontroller.cpp"
    "${SMTG_VSTGUI_SOURCE_DIR}/vstgui/plugin-bindings/vst3padcontroller.h"
    "${SMTG_VSTGUI_SOURCE_DIR}/vstgui/plugin-bindings/vst3editor.cpp"
    "${SMTG_VSTGUI_SOURCE_DIR}/vstgui/plugin-bindings/vst3editor.h"
    "${public_sdk_SOURCE_DIR}/source/vst/vstguieditor.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/common/linux_runloop_support.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/common/linux_runloop_support.h"
    "${public_sdk_SOURCE_DIR}/source/vst/vstgui_linux_runloop_support.h"
)
target_link_libraries(vstgui_support
    PUBLIC
        base
        vstgui
        vstgui_uidescription
)
target_include_directories(vstgui_support
    PUBLIC
        "${SMTG_VSTGUI_SOURCE_DIR}"
        "${VST3_SDK_ROOT}"
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_definitions(vstgui_support
    PUBLIC
        VSTGUI_ENABLE_DEPRECATED_METHODS=0
        $<$<CONFIG:Debug>:VSTGUI_LIVE_EDITING>
)

set(NDI_SDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ndi/include" CACHE PATH "Path to NDI SDK headers")
if(NOT EXISTS "${NDI_SDK_INCLUDE_DIR}/Processing.NDI.Lib.h")
    message(FATAL_ERROR "NDI SDK headers not found at ${NDI_SDK_INCLUDE_DIR}")
endif()

add_library(ndi_cairo_xcb_cleanup OBJECT
    src/common/cairo_xcb_cleanup.cpp
)
target_compile_features(ndi_cairo_xcb_cleanup PUBLIC cxx_std_17)

add_library(ndi_vst_common STATIC
    src/common/channel_config.cpp
    src/common/channel_config.h
    src/common/ndi_editor.cpp
    src/common/ndi_editor.h
    src/common/ndi_finder.cpp
    src/common/ndi_finder.h
    src/common/ndi_loader.cpp
    src/common/ndi_loader.h
    src/common/ndi_output_manager.cpp
    src/common/ndi_output_manager.h
    src/common/ui_helpers.cpp
    src/common/ui_helpers.h
)

target_include_directories(ndi_vst_common
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${NDI_SDK_INCLUDE_DIR}"
)

target_link_libraries(ndi_vst_common
    PUBLIC
        sdk
        vstgui_support
        dl
        pthread
)

target_compile_features(ndi_vst_common PUBLIC cxx_std_17)

set(PIGEON_COMMON_PNG_RESOURCES
    resources/pigeon_vst_background.png
    resources/pigeon_vst_background_2x.png
    resources/pigeon_vst_background_3x.png
    resources/pigeon_combobox_background.png
    resources/pigeon_combobox_background_2x.png
    resources/pigeon_combobox_background_3x.png
    resources/pigeon_vst_help_icon.png
    resources/pigeon_vst_help_icon_2x.png
    resources/pigeon_vst_help_icon_3x.png
    resources/pigeon_textentry_background.png
    resources/pigeon_textentry_background_2x.png
    resources/pigeon_textentry_background_3x.png
)

# smtg_target_add_plugin_resources attaches MAIN_DEPENDENCY per input file, so
# sharing the same PNG list across two targets drops the second target's copy
# rules in Ninja/Makefiles. Copy shared PNGs per target via POST_BUILD instead.
function(pigeon_copy_plugin_png_resources target)
    get_target_property(plugin_package_path ${target} SMTG_PLUGIN_PACKAGE_PATH)
    get_target_property(plugin_package_resources ${target} SMTG_PLUGIN_PACKAGE_RESOURCES)
    set(dest_dir "${plugin_package_path}/${plugin_package_resources}")

    set(copy_cmds)
    foreach(res_file IN LISTS PIGEON_COMMON_PNG_RESOURCES)
        get_filename_component(abs_src "${res_file}" ABSOLUTE)
        get_filename_component(res_name "${res_file}" NAME)
        list(APPEND copy_cmds
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${abs_src}" "${dest_dir}/${res_name}"
        )
    endforeach()

    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${dest_dir}"
        ${copy_cmds}
        COMMENT "[Pigeon] Copying PNG resources into ${dest_dir}"
    )
endfunction()

# ---------------------------------------------------------------------------
# Pigeon Input VST3
# ---------------------------------------------------------------------------
set(pigeon_input_sources
    src/input/cids.h
    src/input/controller.cpp
    src/input/controller.h
    src/input/factory.cpp
    src/input/paramids.h
    src/input/processor.cpp
    src/input/processor.h
    src/input/version.h
    src/input/plug.uidesc
)

smtg_add_vst3plugin(pigeon_input
    PACKAGE_NAME "Pigeon Input"
    SOURCES_LIST ${pigeon_input_sources}
)
smtg_target_configure_version_file(pigeon_input)
target_link_libraries(pigeon_input
    PRIVATE
        ndi_cairo_xcb_cleanup
        ndi_vst_common
        sdk
        vstgui_support
)
target_link_options(pigeon_input
    PRIVATE
        -Wl,--wrap=cairo_xcb_surface_create
        -Wl,--wrap=xcb_disconnect
)
smtg_target_add_plugin_resources(pigeon_input
    RESOURCES
        src/input/plug.uidesc
)
pigeon_copy_plugin_png_resources(pigeon_input)

# ---------------------------------------------------------------------------
# Pigeon Output VST3
# ---------------------------------------------------------------------------
set(pigeon_output_sources
    src/output/cids.h
    src/output/controller.cpp
    src/output/controller.h
    src/output/factory.cpp
    src/output/paramids.h
    src/output/processor.cpp
    src/output/processor.h
    src/output/version.h
    src/output/plug.uidesc
)

smtg_add_vst3plugin(pigeon_output
    PACKAGE_NAME "Pigeon Output"
    SOURCES_LIST ${pigeon_output_sources}
)
smtg_target_configure_version_file(pigeon_output)
target_link_libraries(pigeon_output
    PRIVATE
        ndi_cairo_xcb_cleanup
        ndi_vst_common
        sdk
        vstgui_support
)
target_link_options(pigeon_output
    PRIVATE
        -Wl,--wrap=cairo_xcb_surface_create
        -Wl,--wrap=xcb_disconnect
)
smtg_target_add_plugin_resources(pigeon_output
    RESOURCES
        src/output/plug.uidesc
)
pigeon_copy_plugin_png_resources(pigeon_output)
