cmake_minimum_required(VERSION 3.26)

project(DarkGameKit
    VERSION 0.2.0
    DESCRIPTION "Cross-platform reimplementation of DarkGDK on top of raylib"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
# the checkout, also when another project adds it with add_subdirectory (dgkc does)
set(DGK_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}" CACHE INTERNAL "DarkGameKit checkout")

option(DGK_BUILD_EXAMPLES "Build the DarkGameKit examples" ON)
option(DGK_BASIC "Build DarkBASIC programs with the dgkc compiler (needs the .NET SDK)" OFF)
option(DGK_HLSL "Run HLSL effects (translated to GLSL with glslang and SPIRV-Cross)" ON)

# ---------------------------------------------------------------------------
# Web (Emscripten): configure with the "web" preset, or with emcmake.
# Programs become <name>.html + .js + .wasm + .data (their media) and run on
# WebGL 2. See "Web" in README.md.
# ---------------------------------------------------------------------------
if (EMSCRIPTEN)
    option(DGK_WEB_JSPI "Use JavaScript Promise Integration instead of Asyncify (smaller and faster; needs a recent browser)" OFF)
    set(DGK_WEB_SOUNDFONT "" CACHE FILEPATH "SoundFont (.sf2) packed with every web program, for MIDI music")
    set(DGK_WEB_FONTS "" CACHE STRING "Font files (.ttf) packed with every web program: a browser has none, and programs ask for them by name (arial, verdana)")
    set(DGK_WEB_SHELL "${CMAKE_CURRENT_SOURCE_DIR}/assets/web/shell.html" CACHE FILEPATH "HTML page the web programs are put into")
    set(PLATFORM "Web" CACHE STRING "" FORCE)
    set(GRAPHICS "GRAPHICS_API_OPENGL_ES3" CACHE STRING "" FORCE) # WebGL 2
endif()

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
    # DarkBASIC loads BMP, JPG, TGA, DDS and PNG; raylib leaves JPG and TGA out by default
    target_compile_definitions(raylib PRIVATE SUPPORT_FILEFORMAT_JPG=1 SUPPORT_FILEFORMAT_TGA=1)
endif()

# ---------------------------------------------------------------------------
# glslang and SPIRV-Cross
# DarkBASIC effects are Direct3D 9 HLSL (.fx). glslang compiles their shaders
# to SPIR-V and SPIRV-Cross turns that into GLSL 330 for raylib's OpenGL.
# ---------------------------------------------------------------------------
if (DGK_HLSL)
    include(FetchContent)
    set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
    set(ENABLE_HLSL ON CACHE BOOL "" FORCE)
    set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
    set(ENABLE_SPVREMAPPER OFF CACHE BOOL "" FORCE)
    set(ENABLE_CTEST OFF CACHE BOOL "" FORCE)
    set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
    set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(glslang
        URL https://github.com/KhronosGroup/glslang/archive/refs/tags/16.7.0.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    set(SPIRV_CROSS_CLI OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_HLSL OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_MSL OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_CPP OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_REFLECT OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_C_API OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_UTIL OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_SKIP_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_Declare(spirv_cross
        URL https://github.com/KhronosGroup/SPIRV-Cross/archive/refs/tags/vulkan-sdk-1.4.363.0.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(glslang spirv_cross)
    foreach(dep glslang glslang-default-resource-limits spirv-cross-core spirv-cross-glsl)
        if (TARGET ${dep})
            set_target_properties(${dep} PROPERTIES FOLDER "Dependencies")
        endif()
    endforeach()
endif()

# ---------------------------------------------------------------------------
# pl_mpeg: MPEG-1 video for the Animation commands (a single header)
# ---------------------------------------------------------------------------
include(FetchContent)
FetchContent_Declare(pl_mpeg
    URL https://github.com/phoboslab/pl_mpeg/archive/c871f2be022ece7ef4f64230b4fb8e1fb9eb6023.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(pl_mpeg) # no CMakeLists.txt: only downloads it

# ---------------------------------------------------------------------------
# TinySoundFont: MIDI music, played with a SoundFont (two single headers)
# ---------------------------------------------------------------------------
FetchContent_Declare(tinysoundfont
    URL https://github.com/schellingb/TinySoundFont/archive/a3621a19c6504885cd9583e6e26c35bc954fc8ec.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(tinysoundfont) # no CMakeLists.txt: only downloads it

# ---------------------------------------------------------------------------
# Bullet Physics: DBPro's physics commands (ODE_* and BPhys_*, see DGKBullet.cpp)
# Only the release archive is downloaded; DarkGameKit compiles the three core
# libraries itself instead of running Bullet's own build (demos, tests, Python).
# A local copy can be used with -DFETCHCONTENT_SOURCE_DIR_BULLET3=<path>.
# ---------------------------------------------------------------------------
option(DGK_BULLET "Build the physics commands on Bullet Physics" ON)
if (DGK_BULLET)
    FetchContent_Declare(bullet3
        URL https://github.com/bulletphysics/bullet3/archive/refs/tags/3.25.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR dgk-download-only) # no CMakeLists.txt there: MakeAvailable only downloads
    FetchContent_MakeAvailable(bullet3)
    file(GLOB_RECURSE DGK_BULLET_SOURCES CONFIGURE_DEPENDS
        "${bullet3_SOURCE_DIR}/src/LinearMath/*.cpp"
        "${bullet3_SOURCE_DIR}/src/BulletCollision/*.cpp"
        "${bullet3_SOURCE_DIR}/src/BulletDynamics/*.cpp")
    add_library(DGKBulletPhysics STATIC ${DGK_BULLET_SOURCES})
    target_include_directories(DGKBulletPhysics PUBLIC "${bullet3_SOURCE_DIR}/src")
    if (MSVC)
        target_compile_options(DGKBulletPhysics PRIVATE /W0 /MP)
    else()
        target_compile_options(DGKBulletPhysics PRIVATE -w)
    endif()
    set_target_properties(DGKBulletPhysics PROPERTIES FOLDER "Dependencies" POSITION_INDEPENDENT_CODE ON)
endif()

# ---------------------------------------------------------------------------
# DarkGameKit library
# ---------------------------------------------------------------------------
add_library(DarkGameKit STATIC
    DarkGameKit_Lib/DGK3DCore.cpp
    DarkGameKit_Lib/DGK3DExtras.cpp
    DarkGameKit_Lib/DGKAnimation.cpp
    DarkGameKit_Lib/DGKBase.cpp
    DarkGameKit_Lib/DGKBasic2D.cpp
    DarkGameKit_Lib/DGKBitmap.cpp
    DarkGameKit_Lib/DGKBullet.cpp
    DarkGameKit_Lib/DGKBulletCharacter.cpp
    DarkGameKit_Lib/DGKBulletRagdoll.cpp
    DarkGameKit_Lib/DGKCamera.cpp
    DarkGameKit_Lib/DGKCore.cpp
    DarkGameKit_Lib/DGKDisplay.cpp
    DarkGameKit_Lib/DGKEffectFX.cpp
    DarkGameKit_Lib/DGKEffectHLSL.cpp
    DarkGameKit_Lib/DGKFTP.cpp
    DarkGameKit_Lib/DGKFile.cpp
    DarkGameKit_Lib/DGKImage.cpp
    DarkGameKit_Lib/DGKInput.cpp
    DarkGameKit_Lib/DGKLight.cpp
    DarkGameKit_Lib/DGKLoad3DS.cpp
    DarkGameKit_Lib/DGKLoadDBO.cpp
    DarkGameKit_Lib/DGKLoadX.cpp
    DarkGameKit_Lib/DGKMatrix.cpp
    DarkGameKit_Lib/DGKMidi.cpp
    DarkGameKit_Lib/DGKMemblock.cpp
    DarkGameKit_Lib/DGKMultiplayer.cpp
    DarkGameKit_Lib/DGKMusic.cpp
    DarkGameKit_Lib/DGKObject.cpp
    DarkGameKit_Lib/DGKObjectCollision.cpp
    DarkGameKit_Lib/DGKObjectLook.cpp
    DarkGameKit_Lib/DGKParticles.cpp
    DarkGameKit_Lib/DGKPlatformPosix.cpp
    DarkGameKit_Lib/DGKPlatformWeb.cpp
    DarkGameKit_Lib/DGKPlatformWin.cpp
    DarkGameKit_Lib/DGKRender.cpp
    DarkGameKit_Lib/DGKRender3D.cpp
    DarkGameKit_Lib/DGKShaderData.cpp
    DarkGameKit_Lib/DGKSocket.cpp
    DarkGameKit_Lib/DGKSound.cpp
    DarkGameKit_Lib/DGKSoundRecord.cpp
    DarkGameKit_Lib/DGKSprite.cpp
    DarkGameKit_Lib/DGKStencil.cpp
    DarkGameKit_Lib/DGKSystem.cpp
    DarkGameKit_Lib/DGKTerrain.cpp
    DarkGameKit_Lib/DGKText.cpp
    DarkGameKit_Lib/DGKVector.cpp
    DarkGameKit_Lib/DGKVideo.cpp
    DarkGameKit_Lib/DGKVideoAVI.cpp
    DarkGameKit_Lib/DGKVideoSystem.cpp
)
target_include_directories(DarkGameKit PUBLIC DarkGameKit_Lib)
target_include_directories(DarkGameKit PRIVATE ${pl_mpeg_SOURCE_DIR} ${tinysoundfont_SOURCE_DIR})
target_link_libraries(DarkGameKit PUBLIC raylib)
find_package(Threads REQUIRED)
target_link_libraries(DarkGameKit PUBLIC Threads::Threads) # the multiplayer network thread
if (WIN32)
    # Media Foundation: the system's video decoders (WMV, MP4, ...)
    target_link_libraries(DarkGameKit PRIVATE mfplat mfreadwrite mfuuid ole32 propsys)
    target_link_libraries(DarkGameKit PUBLIC ws2_32) # multiplayer and FTP sockets
endif()
if (DGK_HLSL)
    target_link_libraries(DarkGameKit PRIVATE glslang glslang-default-resource-limits spirv-cross-glsl)
    target_compile_definitions(DarkGameKit PRIVATE DGK_HLSL=1 ENABLE_HLSL)
endif()
if (DGK_BULLET)
    target_link_libraries(DarkGameKit PUBLIC DGKBulletPhysics)
    target_compile_definitions(DarkGameKit PRIVATE DGK_BULLET=1)
endif()
if (UNIX)
    target_link_libraries(DarkGameKit PUBLIC ${CMAKE_DL_LIBS})
endif()
if (EMSCRIPTEN)
    # DarkGDK and DarkBASIC programs own their main loop, so they have to be able to pause in
    # the middle of it to let the browser show the frame: Asyncify (or JSPI) does that.
    if (DGK_WEB_JSPI)
        target_link_options(DarkGameKit PUBLIC -sJSPI=1)
    else()
        target_link_options(DarkGameKit PUBLIC -sASYNCIFY=1 -sASYNCIFY_STACK_SIZE=1048576)
    endif()
    target_link_options(DarkGameKit PUBLIC
        -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=134217728 -sSTACK_SIZE=4194304
        -sFORCE_FILESYSTEM=1 -sCASE_INSENSITIVE_FS=1 # media names as on Windows
        -sEXIT_RUNTIME=1)
endif()
if (MSVC)
    target_compile_definitions(DarkGameKit PUBLIC _CRT_SECURE_NO_WARNINGS)
    target_compile_options(DarkGameKit PRIVATE /W3 /utf-8)
else()
    target_compile_options(DarkGameKit PRIVATE -Wall)
endif()
set_target_properties(DarkGameKit PROPERTIES FOLDER "DarkGameKit")

# ---------------------------------------------------------------------------
# Programs
# dgk_add_program(<target> SOURCES <files...> MEDIA <files or folders...> ICON <file.ico>)
# MEDIA is copied next to the executable after each build, and the program
# runs from there, so relative paths like "Assets\\ship.png" resolve.
# ICON replaces the DarkGameKit icon on Windows (the executable's and the window's).
# ---------------------------------------------------------------------------
function(dgk_add_program target)
    cmake_parse_arguments(ARG "" "ICON" "SOURCES;MEDIA" ${ARGN})
    add_executable(${target} ${ARG_SOURCES})
    target_link_libraries(${target} PRIVATE DarkGameKit)
    if (EMSCRIPTEN)
        # the media is packed into <target>.data and appears in /game, where the program runs
        set_target_properties(${target} PROPERTIES SUFFIX ".html" FOLDER "Examples" LINK_DEPENDS "${DGK_WEB_SHELL}")
        target_link_options(${target} PRIVATE "SHELL:--shell-file \"${DGK_WEB_SHELL}\"")
        set(media ${ARG_MEDIA})
        if (DGK_WEB_SOUNDFONT)
            target_link_options(${target} PRIVATE "SHELL:--preload-file \"${DGK_WEB_SOUNDFONT}@/game/soundfont.sf2\"")
        endif()
        foreach(font IN LISTS DGK_WEB_FONTS)
            cmake_path(GET font FILENAME name)
            string(TOLOWER "${name}" name)
            target_link_options(${target} PRIVATE "SHELL:--preload-file \"${font}@/game/${name}\"")
        endforeach()
        foreach(item IN LISTS media)
            cmake_path(ABSOLUTE_PATH item NORMALIZE)
            cmake_path(GET item FILENAME name)
            target_link_options(${target} PRIVATE "SHELL:--preload-file \"${item}@/game/${name}\"")
            if (NOT IS_DIRECTORY "${item}")
                set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${item}")
            endif()
        endforeach()
        return()
    endif()
    if (WIN32 AND ARG_ICON)
        # GLFW_ICON is the icon GLFW gives the window; the program then keeps it (DGKBase.cpp)
        cmake_path(ABSOLUTE_PATH ARG_ICON NORMALIZE OUTPUT_VARIABLE icon)
        set(rc "${CMAKE_CURRENT_BINARY_DIR}/${target}_icon.rc")
        file(CONFIGURE OUTPUT "${rc}" CONTENT "GLFW_ICON ICON \"@icon@\"\n" @ONLY)
        set_source_files_properties("${rc}" PROPERTIES OBJECT_DEPENDS "${icon}")
        target_sources(${target} PRIVATE "${rc}")
    elseif (WIN32)
        target_sources(${target} PRIVATE "${DGK_ROOT_DIR}/assets/dgk.rc")
    endif()
    if (MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
    if (CMAKE_GENERATOR MATCHES "Visual Studio")
        # link again when DarkGameKit changed: MSBuild does not notice (cmake/dgk_relink.cmake)
        set(libraries "$<TARGET_FILE:DarkGameKit>")
        if (TARGET DGKBulletPhysics)
            string(APPEND libraries "|$<TARGET_FILE:DGKBulletPhysics>")
        endif()
        add_custom_command(TARGET ${target} PRE_BUILD
            COMMAND ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:${target}>" "-DLIBRARIES=${libraries}"
                -P "${DGK_ROOT_DIR}/cmake/dgk_relink.cmake"
            VERBATIM)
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

# ---------------------------------------------------------------------------
# DarkBASIC programs (DGK_BASIC)
# dgk_add_basic_program(<target> SOURCE <program.dba or .dbpro> MEDIA <...>)
# dgkc (compiler/DarkBasicCompiler) is built with the .NET SDK and translates
# the program to C++ at build time; the result is an ordinary program target.
# ---------------------------------------------------------------------------
if (DGK_BASIC)
    find_program(DGK_DOTNET dotnet REQUIRED)
    set(DGKC_DIR "${CMAKE_BINARY_DIR}/dgkc")
    file(GLOB DGKC_SOURCES CONFIGURE_DEPENDS "${DGK_ROOT_DIR}/compiler/DarkBasicCompiler/*.cs")
    add_custom_command(
        OUTPUT "${DGKC_DIR}/dgkc.dll"
        COMMAND "${DGK_DOTNET}" build "${DGK_ROOT_DIR}/compiler/DarkBasicCompiler/DarkBasicCompiler.csproj"
                -c Release -o "${DGKC_DIR}" --nologo -v quiet
        DEPENDS ${DGKC_SOURCES}
                "${DGK_ROOT_DIR}/compiler/DarkBasicCompiler/DarkBasicCompiler.csproj"
                "${DGK_ROOT_DIR}/compiler/runtime/DBProRuntime.h"
                "${DGK_ROOT_DIR}/tools/commands/commands.json"
        COMMENT "Building dgkc"
        VERBATIM)
    add_custom_target(dgkc DEPENDS "${DGKC_DIR}/dgkc.dll")
    set_target_properties(dgkc PROPERTIES FOLDER "DarkGameKit")
endif()

function(dgk_add_basic_program target)
    if (NOT DGK_BASIC)
        message(FATAL_ERROR "dgk_add_basic_program needs -DDGK_BASIC=ON")
    endif()
    cmake_parse_arguments(ARG "" "SOURCE" "MEDIA" ${ARGN})
    cmake_path(ABSOLUTE_PATH ARG_SOURCE BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" OUTPUT_VARIABLE source)
    cmake_path(GET source PARENT_PATH source_dir)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/basic/${target}")
    file(GLOB basic_files "${source_dir}/*.dba" "${source_dir}/*.DBA" "${source_dir}/*.dbpro" "${source_dir}/*.DBPRO")
    add_custom_command(
        OUTPUT "${out}/${target}.cpp" "${out}/DBProRuntime.h"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${out}"
        COMMAND "${DGK_DOTNET}" "${DGKC_DIR}/dgkc.dll" "${source}" -o "${out}/${target}.cpp" --dgk "${DGK_ROOT_DIR}"
        DEPENDS "${source}" ${basic_files} dgkc "${DGKC_DIR}/dgkc.dll"
        COMMENT "dgkc ${ARG_SOURCE}"
        VERBATIM)
    dgk_add_program(${target} SOURCES "${out}/${target}.cpp" MEDIA ${ARG_MEDIA})
    target_include_directories(${target} PRIVATE "${out}")
    set_target_properties(${target} PROPERTIES FOLDER "DarkBASIC")
endfunction()

set(GETTING_STARTED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/examples/Getting Started")
set(DARK_INVADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/examples/Dark Invaders")
set(MEDIA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/examples/Media")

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

    dgk_add_program(SpriteShowcase
        SOURCES "examples/Sprite Showcase/Main.cpp"
        MEDIA "${MEDIA_DIR}/animspr.bmp" "${MEDIA_DIR}/ship.bmp" "${MEDIA_DIR}/backdrop.jpg")

    dgk_add_program(ImageShowcase
        SOURCES "examples/Image Showcase/Main.cpp"
        MEDIA "${MEDIA_DIR}/image.bmp")

    file(GLOB OBJECTS_MEDIA
        "examples/3D Objects/*.X" "examples/3D Objects/*.x"
        "examples/3D Objects/*.dds" "examples/3D Objects/*.TGA")
    dgk_add_program(Objects3D
        SOURCES "examples/3D Objects/Main.cpp"
        MEDIA ${OBJECTS_MEDIA})

    dgk_add_program(GameLevel
        SOURCES "examples/Game Level/Main.cpp"
        MEDIA "${CMAKE_CURRENT_SOURCE_DIR}/examples/Game Level/media")

    file(GLOB TERRAIN_MEDIA
        "examples/Terrain/*.jpg" "examples/Terrain/*.bmp" "examples/Terrain/*.x")
    dgk_add_program(ShadersBeginner
        SOURCES "examples/Shaders - Beginner/Main.cpp"
        MEDIA "${CMAKE_CURRENT_SOURCE_DIR}/examples/Shaders - Beginner/DetailMapping.dbs"
              "${CMAKE_CURRENT_SOURCE_DIR}/examples/Shaders - Beginner/door1.jpg"
              "${CMAKE_CURRENT_SOURCE_DIR}/examples/Shaders - Beginner/ground.jpg")

    dgk_add_program(ShadersAdvanced
        SOURCES "examples/Shaders - Advanced/Main.cpp"
        MEDIA "${CMAKE_CURRENT_SOURCE_DIR}/examples/Shaders - Advanced/Bloom.dbs"
              "${CMAKE_CURRENT_SOURCE_DIR}/examples/Shaders - Advanced/Quad.fx"
              "${CMAKE_CURRENT_SOURCE_DIR}/examples/Shaders - Advanced/detail.jpg")

    dgk_add_program(Terrain
        SOURCES "examples/Terrain/Main.cpp"
        MEDIA ${TERRAIN_MEDIA})

    dgk_add_program(AnimationShowcase
        SOURCES "examples/Animation Showcase/Main.cpp"
        MEDIA "${MEDIA_DIR}/avi")
    # media of DBPro's Basic3D showcase, from its help files in docs/
    set(BASIC3D_DIR "${CMAKE_CURRENT_SOURCE_DIR}/docs/DBPro/examples/basic3d")
    dgk_add_program(ShadingShowcase
        SOURCES "examples/Shading Showcase/Main.cpp"
        MEDIA "${BASIC3D_DIR}/microid.bmp" "${BASIC3D_DIR}/a.bmp" "${BASIC3D_DIR}/b.bmp" "${BASIC3D_DIR}/c.bmp"
              "${BASIC3D_DIR}/e.bmp" "${BASIC3D_DIR}/bump.bmp" "${BASIC3D_DIR}/shade.bmp" "${BASIC3D_DIR}/edge.bmp"
              "${BASIC3D_DIR}/rainbow.TGA" "${BASIC3D_DIR}/space.wav" "${BASIC3D_DIR}/models" "${BASIC3D_DIR}/sky")
endif()

# ---------------------------------------------------------------------------
# The web build's programs: DBPro's demo projects (with DGK_BASIC) and the C++
# examples, with index.html to start them from. build/web is the folder to serve.
# ---------------------------------------------------------------------------
if (EMSCRIPTEN)
    set(DGK_WEB_INDEX "")
    function(dgk_web_program target title about source)
        if (TARGET ${target})
            set(DGK_WEB_INDEX "${DGK_WEB_INDEX}\t\t[\"${target}\", \"${title}\", \"${about}\", \"${source}\"],\n" PARENT_SCOPE)
        endif()
    endfunction()

    # a DarkBASIC project with everything in its folder that is not a source or a document
    function(dgk_add_basic_project target source)
        cmake_path(ABSOLUTE_PATH source BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/examples/Projects")
        cmake_path(GET source PARENT_PATH dir)
        file(GLOB items "${dir}/*")
        set(media "")
        foreach(item IN LISTS items)
            cmake_path(GET item EXTENSION LAST_ONLY extension)
            string(TOLOWER "${extension}" extension)
            if (IS_DIRECTORY "${item}" OR NOT extension MATCHES "^\\.(dba|dbpro|bak|doc|pdf|zip|txt|exe)$")
                list(APPEND media "${item}")
            endif()
        endforeach()
        dgk_add_basic_program(${target} SOURCE "${source}" MEDIA ${media})
    endfunction()

    if (DGK_BASIC AND DGK_BUILD_EXAMPLES)
        dgk_add_basic_project(LimitRush "Limit Rush/lesson_27.dba")
        dgk_add_basic_project(RoomDemo "RoomDemo/RoomDemo.dbpro")
        dgk_add_basic_project(LTypeDemo "LTypeDemo/LTypeDemo.dbpro")
        dgk_add_basic_project(RoadTerrain "RoadTerrain/RoadTerrain.dbpro")
        dgk_add_basic_project(FaceDemo "FaceDemo/FaceDemo.dbpro")
        dgk_add_basic_project(SphereMapping "SphereMapping/SphereMapping.dbpro")
        dgk_add_basic_project(PlanetPotter "Planet Potter/Planet Potter.dbpro")
    endif()

    dgk_web_program(LimitRush "Limit Rush" "Hovercraft racing in an arena, from the DBPro tutorial" "DarkBASIC: examples/Projects/Limit Rush")
    dgk_web_program(RoomDemo "Room Demo" "A lit room to walk through" "DarkBASIC: examples/Projects/RoomDemo")
    dgk_web_program(LTypeDemo "L-Type Demo" "Side-scrolling shooter" "DarkBASIC: examples/Projects/LTypeDemo")
    dgk_web_program(RoadTerrain "Road Terrain" "A road over a matrix landscape" "DarkBASIC: examples/Projects/RoadTerrain")
    dgk_web_program(FaceDemo "Face Demo" "An animated head" "DarkBASIC: examples/Projects/FaceDemo")
    dgk_web_program(SphereMapping "Sphere Mapping" "Sphere mapped reflections" "DarkBASIC: examples/Projects/SphereMapping")
    dgk_web_program(PlanetPotter "Planet Potter" "A planet to shape" "DarkBASIC: examples/Projects/Planet Potter")
    dgk_web_program(DarkInvaders "Dark Invaders" "The DarkGDK sample game" "C++: examples/Dark Invaders")
    dgk_web_program(GameLevel "Game Level" "A level to walk through, with collision" "C++: examples/Game Level")
    dgk_web_program(Terrain "Terrain" "Advanced terrain with a sky" "C++: examples/Terrain")
    dgk_web_program(Objects3D "3D Objects" "Animated .x models" "C++: examples/3D Objects")
    dgk_web_program(ShadingShowcase "Shading Showcase" "Cartoon, rainbow, bump and reflection shading" "C++: examples/Shading Showcase")
    dgk_web_program(ShadersAdvanced "Shaders - Advanced" "A Dark Shader bloom effect (HLSL)" "C++: examples/Shaders - Advanced")
    dgk_web_program(SpriteShowcase "Sprite Showcase" "Animated and scaled sprites" "C++: examples/Sprite Showcase")
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/assets/web/index.html.in" "${CMAKE_BINARY_DIR}/index.html" @ONLY)
endif()

# the compiler's test programs (compiler/tests/run_tests.py builds and runs them)
if (DGK_BASIC)
    file(GLOB DGK_BASIC_TESTS "${CMAKE_CURRENT_SOURCE_DIR}/compiler/tests/*.dba")
    foreach(test IN LISTS DGK_BASIC_TESTS)
        cmake_path(GET test STEM name)
        dgk_add_basic_program(dgkc_test_${name} SOURCE "${test}")
        set_target_properties(dgkc_test_${name} PROPERTIES FOLDER "DarkBASIC/Tests")
    endforeach()
endif()
