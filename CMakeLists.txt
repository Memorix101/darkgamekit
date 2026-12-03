cmake_minimum_required(VERSION 3.26)

project(DarkGameKit
    VERSION 0.2.0
    DESCRIPTION "Cross-platform reimplementation of DarkGDK on top of raylib"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(DGK_BUILD_EXAMPLES "Build the DarkGameKit examples" ON)

# ---------------------------------------------------------------------------
# raylib
# Uses an installed raylib if one is found, otherwise downloads the pinned
# release. Bump DGK_RAYLIB_VERSION to update raylib.
# ---------------------------------------------------------------------------
set(DGK_RAYLIB_VERSION "6.2" CACHE STRING "raylib release to download when none is installed")

find_package(raylib ${DGK_RAYLIB_VERSION} QUIET CONFIG)
if (NOT raylib_FOUND)
    include(FetchContent)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_GAMES    OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(raylib
        URL https://github.com/raysan5/raylib/archive/refs/tags/${DGK_RAYLIB_VERSION}.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(raylib)
    set_target_properties(raylib PROPERTIES FOLDER "Dependencies")
endif()

# ---------------------------------------------------------------------------
# DarkGameKit library
# ---------------------------------------------------------------------------
add_library(DarkGameKit STATIC
    DarkGameKit_Lib/DGKBase.cpp
    DarkGameKit_Lib/DGKCore.cpp
    DarkGameKit_Lib/DGKDisplay.cpp
    DarkGameKit_Lib/DGKImage.cpp
    DarkGameKit_Lib/DGKInput.cpp
    DarkGameKit_Lib/DGKMusic.cpp
    DarkGameKit_Lib/DGKSound.cpp
    DarkGameKit_Lib/DGKSprite.cpp
    DarkGameKit_Lib/DGKText.cpp
)
target_include_directories(DarkGameKit PUBLIC DarkGameKit_Lib)
target_link_libraries(DarkGameKit PUBLIC raylib)
if (MSVC)
    target_compile_definitions(DarkGameKit PUBLIC _CRT_SECURE_NO_WARNINGS)
    target_compile_options(DarkGameKit PRIVATE /W3 /utf-8)
else()
    target_compile_options(DarkGameKit PRIVATE -Wall)
endif()
set_target_properties(DarkGameKit PROPERTIES FOLDER "DarkGameKit")

# ---------------------------------------------------------------------------
# Programs
# dgk_add_program(<target> SOURCES <files...> MEDIA <files or folders...>)
# MEDIA is copied next to the executable after each build, and the program
# runs from there, so relative paths like "Assets\\ship.png" resolve.
# ---------------------------------------------------------------------------
function(dgk_add_program target)
    cmake_parse_arguments(ARG "" "" "SOURCES;MEDIA" ${ARGN})
    add_executable(${target} ${ARG_SOURCES})
    target_link_libraries(${target} PRIVATE DarkGameKit)
    if (WIN32)
        target_sources(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/assets/dgk.rc")
    endif()
    if (MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
    set_target_properties(${target} PROPERTIES
        FOLDER "Examples"
        VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:${target}>")

    foreach(item IN LISTS ARG_MEDIA)
        cmake_path(GET item FILENAME name)
        if (IS_DIRECTORY "${item}")
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${item}" "$<TARGET_FILE_DIR:${target}>/${name}"
                VERBATIM)
        else()
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${item}" "$<TARGET_FILE_DIR:${target}>"
                VERBATIM)
        endif()
    endforeach()
endfunction()

set(GETTING_STARTED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/examples/Getting Started")
set(DARK_INVADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/examples/Dark Invaders")

dgk_add_program(DarkGameKit_Test
    SOURCES DarkGameKit/main.cpp
    MEDIA "${GETTING_STARTED_DIR}/hellosprite.png" "${GETTING_STARTED_DIR}/animatedsprite.png")
set_target_properties(DarkGameKit_Test PROPERTIES FOLDER "DarkGameKit")
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT DarkGameKit_Test)

if (DGK_BUILD_EXAMPLES)
    dgk_add_program(GettingStarted
        SOURCES "${GETTING_STARTED_DIR}/Main.cpp"
        MEDIA "${GETTING_STARTED_DIR}/animatedsprite.png")

    dgk_add_program(DarkInvaders
        MEDIA "${DARK_INVADERS_DIR}/Assets"
        SOURCES
            "examples/Dark Invaders/Dark Invaders.cpp"
            "examples/Dark Invaders/Enemies.cpp"
            "examples/Dark Invaders/Input.cpp"
            "examples/Dark Invaders/Invader Text.cpp"
            "examples/Dark Invaders/Player.cpp"
            "examples/Dark Invaders/Sound.cpp"
            "examples/Dark Invaders/backdrop.cpp")
endif()
