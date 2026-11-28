cmake_minimum_required(VERSION 3.15)

project(NESolume
    VERSION 1.1.2
    LANGUAGES CXX
)

# ---------------------------------------------------------------------------
# Universal build by default so the plugin loads in both native Apple Silicon
# and Intel builds of Resolume. Override with -DCMAKE_OSX_ARCHITECTURES=arm64
# for a faster single-arch dev build.
#
# This must stay immediately after project() and before any target is defined.
# CMake latches the architecture list when the first target is created, and
# setting it later is silently ignored -- you get an arm64-only binary that
# the build log calls a success. Verify with `lipo`, never with the log.
# ---------------------------------------------------------------------------
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Apple deprecated the whole OpenGL API in 10.14 and Resolume's plugin interface
# is still OpenGL, so every SDK call warns. Silencing it is not ignoring a
# problem -- there is no alternative API to move to here.
if(APPLE)
    add_compile_definitions(GL_SILENCE_DEPRECATION)
endif()

option(NESOLUME_BUILD_TOOLS "Build the offline render harness" ON)

# The FFGL plugin, the FFGL SDK submodule and GLEW are one dependency group,
# and the OpenFX plugin belongs to none of it. Turning this OFF builds the OFX
# plugin alone, with no GL loader anywhere in the configure -- which is what
# the Linux job does, because the FFGL SDK has no Linux path, and GLEW would
# otherwise have to be installed to build something that never calls it.
option(NESOLUME_BUILD_FFGL "Build the FFGL plugin (needs the FFGL SDK and, off macOS, GLEW)" ON)

if(NESOLUME_BUILD_FFGL)
# ---------------------------------------------------------------------------
# The Resolume FFGL SDK, as a git submodule under external/.
# ---------------------------------------------------------------------------
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/ffgl/CMakeLists.txt")
    message(FATAL_ERROR
        "FFGL SDK not found. Run: git submodule update --init --recursive")
endif()

set(FFGL_BUILD_EXAMPLE_PLUGINS OFF CACHE BOOL "" FORCE)
add_subdirectory(external/ffgl EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------------------
# Everything the plugin is, as an OBJECT library so both the bundle and the
# offline harness are built from exactly the same code.
#
# OBJECT and not STATIC on purpose. CFFGLPluginInfo registers itself from a
# file-scope constructor in NESolume.cpp and nothing ever references that
# object by name, so in an archive the linker is entitled to drop the whole
# translation unit -- and the result is a bundle that loads, exports plugMain,
# and reports that it contains no plugins.
# ---------------------------------------------------------------------------
add_library(nesolume_core OBJECT
    source/Diag.h
    source/Diag.cpp
    source/PassBuffer.h
    source/PassBuffer.cpp
    source/Consoles.h
    source/Consoles.cpp
    source/Amiga.h
    source/Amiga.cpp
    source/Shaders.h
    source/shaders/Vertex.cpp
    source/shaders/Downres.cpp
    source/shaders/Tile.cpp
    source/shaders/Quantize.cpp
    source/shaders/Display.cpp
    source/NESolume.h
    source/NESolume.cpp
    source/ArenaPresets.h
    source/ArenaPresets.cpp
)

target_include_directories(nesolume_core PUBLIC source)
target_link_libraries(nesolume_core PUBLIC ffgl::sdk)

# The Amiga's CPU half must give the same answer on every build. Apple clang
# contracts a*b+c into a fused multiply-add on arm64 by default and x86_64 and
# MSVC do not, so the k-means (luma ties, centroid sums) could order equal-luma
# registers differently on the two slices of one universal bundle -- found by
# the demo's port check against Amiga.cpp. Only this file: the console code
# above is v1.0.7's, byte for byte, and tools/compat.py keeps it that way.
if(MSVC)
    set_source_files_properties(source/Amiga.cpp PROPERTIES COMPILE_OPTIONS "/fp:precise")
else()
    set_source_files_properties(source/Amiga.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
endif()
target_compile_definitions(nesolume_core PUBLIC NESOLUME_VERSION="${PROJECT_VERSION}")
set_target_properties(nesolume_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Arena-native presets: presets/arena/ is compiled in, and the plugin writes it
# into Resolume's Presets folder on first load. See source/ArenaPresets.h.
include(cmake/ArenaPresets.cmake)
arena_presets_embed(nesolume_core "${CMAKE_CURRENT_SOURCE_DIR}/presets/arena" NE01)

# On Windows/Linux the SDK headers we include pull in <GL/glew.h>. The SDK links
# GLEW privately, so consumers need it too for the include path (and for the
# GLEW_STATIC define the static vcpkg triplet propagates). macOS uses the system
# OpenGL framework and needs none of this.
if(NOT APPLE)
    find_package(GLEW REQUIRED)
    target_link_libraries(nesolume_core PUBLIC GLEW::GLEW)
endif()

# ---------------------------------------------------------------------------
# The plugin itself: a loadable macOS .bundle (MODULE library).
# ---------------------------------------------------------------------------
add_library(NESolume MODULE source/PluginEntry.cpp)
target_link_libraries(NESolume PRIVATE nesolume_core)

if(APPLE)
    set_target_properties(NESolume PROPERTIES
        BUNDLE TRUE
        BUNDLE_EXTENSION "bundle"
        OUTPUT_NAME "NESolume"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "NESolume"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.stoatworks.ffgl.nesolume"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    )
    # FFGL hosts resolve plugMain by symbol name, so keep default visibility.
    target_link_libraries(NESolume PRIVATE
        "-framework OpenGL"
        "-framework Carbon"
        "-framework AppKit"
    )
endif()

# ---------------------------------------------------------------------------
# Offline harness. Renders the same chain into a PNG through a headless GL
# context, which is the only way to actually look at the output on a machine
# that cannot drive Resolume.
# ---------------------------------------------------------------------------
if(NESOLUME_BUILD_TOOLS AND APPLE)
    add_executable(netest tools/netest/main.cpp tools/netest/amiga_checks.cpp)
    # zlib ships with the OS, which is why the PNG writer is fifty lines here
    # rather than a vendored dependency.
    target_link_libraries(netest PRIVATE nesolume_core z
        "-framework OpenGL"
        "-framework AppKit"
    )

    # The --compat negative control: the same harness over a core whose
    # console table has the Amiga INSERTED mid-list. Never shipped;
    # tools/compat.py must fail against it. Its own object files, because the
    # table is compiled in.
    add_library(nesolume_core_insert OBJECT EXCLUDE_FROM_ALL $<TARGET_PROPERTY:nesolume_core,SOURCES>)
    target_include_directories(nesolume_core_insert PUBLIC source)
    target_link_libraries(nesolume_core_insert PUBLIC ffgl::sdk)
    target_compile_definitions(nesolume_core_insert PUBLIC
        NESOLUME_VERSION="${PROJECT_VERSION}" NESOLUME_COMPAT_NEGATIVE_INSERT=1)
    add_executable(netest_insert EXCLUDE_FROM_ALL tools/netest/main.cpp tools/netest/amiga_checks.cpp)
    target_link_libraries(netest_insert PRIVATE nesolume_core_insert z
        "-framework OpenGL"
        "-framework AppKit"
    )
endif()

# ---------------------------------------------------------------------------
# `cmake --install` drops the bundle straight into the user's Resolume plugin
# folder. Override with -DCMAKE_INSTALL_PREFIX=...
# ---------------------------------------------------------------------------
if(APPLE AND NOT CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    # honour an explicit prefix
elseif(APPLE)
    set(CMAKE_INSTALL_PREFIX "$ENV{HOME}/Documents/Resolume Arena/Extra Effects"
        CACHE PATH "" FORCE)
endif()

endif()  # NESOLUME_BUILD_FFGL

# ---------------------------------------------------------------------------
# The OpenFX build of the same effect, for Resolve/Vegas/Nuke/Natron. CPU
# render against the vendored OFX SDK subset under external/openfx (C headers
# + the official C++ Support library, BSD-3). Consoles.cpp is linked straight
# from source; the four GPU stages are mirrored in NESolumeOFX.cpp.
# ---------------------------------------------------------------------------
option(BUILD_OFX "Build the OpenFX plugin" ON)

if(BUILD_OFX)
    set(OFX_SDK "${CMAKE_CURRENT_SOURCE_DIR}/external/openfx")

    add_library(NESolumeOFX MODULE
        source/ofx/NESolumeOFX.cpp
        source/Consoles.cpp
        ${OFX_SDK}/Support/Library/ofxsCore.cpp
        ${OFX_SDK}/Support/Library/ofxsImageEffect.cpp
        ${OFX_SDK}/Support/Library/ofxsInteract.cpp
        ${OFX_SDK}/Support/Library/ofxsLog.cpp
        ${OFX_SDK}/Support/Library/ofxsMultiThread.cpp
        ${OFX_SDK}/Support/Library/ofxsParams.cpp
        ${OFX_SDK}/Support/Library/ofxsProperty.cpp
        ${OFX_SDK}/Support/Library/ofxsPropertyValidation.cpp
    )
    target_include_directories(NESolumeOFX PRIVATE
        source
        "${OFX_SDK}/include"
        "${OFX_SDK}/Support/include"
    )
    target_compile_definitions(NESolumeOFX PRIVATE
        PLUGIN_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
        PLUGIN_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    )

    # Threads, explicitly. The OFX Support library's multi-thread suite calls
    # pthread_create, and on Rocky 8 -- glibc 2.28, the floor Resolve supports
    # -- that still lives in libpthread; libpthread was only folded into libc in
    # glibc 2.34. Leave it out and the plugin compiles, links, passes a symbol
    # check and a glibc-version check, and then fails at dlopen with "undefined
    # symbol: pthread_create". macOS and Windows never show it.
    find_package(Threads REQUIRED)
    target_link_libraries(NESolumeOFX PRIVATE Threads::Threads)

    set(OFX_BUNDLE_DIR "${CMAKE_BINARY_DIR}/NESolume.ofx.bundle")
    set_target_properties(NESolumeOFX PROPERTIES
        PREFIX ""
        SUFFIX ".ofx"
        OUTPUT_NAME "NESolume"
        LIBRARY_OUTPUT_DIRECTORY "${OFX_BUNDLE_DIR}/Contents/MacOS"
    )
    if(APPLE)
        configure_file(cmake/InfoOFX.plist.in
            "${OFX_BUNDLE_DIR}/Contents/Info.plist" @ONLY)
    elseif(WIN32)
        set_target_properties(NESolumeOFX PROPERTIES
            LIBRARY_OUTPUT_DIRECTORY "${OFX_BUNDLE_DIR}/Contents/Win64"
            RUNTIME_OUTPUT_DIRECTORY "${OFX_BUNDLE_DIR}/Contents/Win64"
            LIBRARY_OUTPUT_DIRECTORY_RELEASE "${OFX_BUNDLE_DIR}/Contents/Win64"
            RUNTIME_OUTPUT_DIRECTORY_RELEASE "${OFX_BUNDLE_DIR}/Contents/Win64"
            # MSVC's .exp/.lib for this target; the default directory collides
            # with the FFGL target's, which shares the output base name.
            ARCHIVE_OUTPUT_DIRECTORY "${OFX_BUNDLE_DIR}/importlib"
            ARCHIVE_OUTPUT_DIRECTORY_RELEASE "${OFX_BUNDLE_DIR}/importlib")
    else()
        set_target_properties(NESolumeOFX PROPERTIES
            LIBRARY_OUTPUT_DIRECTORY "${OFX_BUNDLE_DIR}/Contents/Linux-x86-64")
    endif()
endif()

if(NESOLUME_BUILD_FFGL)
install(TARGETS NESolume
    LIBRARY DESTINATION "."
    BUNDLE  DESTINATION "."
)
endif()  # NESOLUME_BUILD_FFGL
