cmake_minimum_required(VERSION 3.20)
# The release number lives in facts/release.json only; C++ reads it from the header cmake/facts.cmake writes.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/facts/release.json" ampify_release_json)
string(JSON ampify_release_version GET "${ampify_release_json}" version)
project(Ampify VERSION ${ampify_release_version} LANGUAGES C CXX)
include(cmake/facts.cmake)
include(cmake/layouts.cmake)
include(cmake/release_notes.cmake)

# Properties > Details of the files people download: product, publisher, description and version. MSVC builds only,
# the ones the release is made from.
if(MSVC)
    enable_language(RC)
endif()
# `file` names the binary in facts/release.json (launcher, kernel, setup, cli), which gives its file name.
function(ampify_version_resource target file description)
    get_filename_component(ampify_rc_name "${AMPIFY_FILE_${file}}" NAME_WE)
    set_target_properties(${target} PROPERTIES OUTPUT_NAME "${ampify_rc_name}")
    if(NOT MSVC)
        return()
    endif()
    get_target_property(ampify_rc_type ${target} TYPE)
    if(ampify_rc_type STREQUAL "EXECUTABLE")
        set(AMPIFY_RC_FILETYPE VFT_APP)
        set(AMPIFY_RC_FILE "${ampify_rc_name}.exe")
    else()
        set(AMPIFY_RC_FILETYPE VFT_DLL)
        set(AMPIFY_RC_FILE "${ampify_rc_name}.dll")
    endif()
    set(AMPIFY_RC_ICON "${CMAKE_CURRENT_SOURCE_DIR}/src/resources/ampify.ico")
    set(AMPIFY_RC_NAME "${ampify_rc_name}")
    set(AMPIFY_RC_DESCRIPTION "${description}")
    # A bench build says so inside the file, so scripts/package.sh refuses it wherever it sits.
    if(AMPIFY_BENCH)
        set(AMPIFY_RC_FLAGS VS_FF_SPECIALBUILD)
        set(AMPIFY_RC_SPECIAL "            VALUE \"SpecialBuild\", \"Bench build, never ship\"")
    else()
        set(AMPIFY_RC_FLAGS 0)
        set(AMPIFY_RC_SPECIAL "")
    endif()
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc" @ONLY)
    target_sources(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc")
endfunction()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(AMPIFY_BUILD_TESTS "Build the portable unit tests" ON)

# Bench build, used only by the Windows test bench (bench/windows). It accepts any
# installed Apple Music build, so the bench can check the injection on the version the runner has. Never ship it.
option(AMPIFY_BENCH "Bench build: accepts any Apple Music build. Never distribute." OFF)
if(AMPIFY_BENCH)
    message(WARNING "AMPIFY_BENCH=ON: bench build, any Apple Music version is accepted. Do not distribute.")
    add_compile_definitions(AMPIFY_BENCH_ANY_VERSION)
    set(AMPIFY_BUILD_TESTS OFF)  # the unit tests check the shipping version policy, which the bench build relaxes
endif()

set(AMPIFY_WARNINGS $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>)

# The sources are UTF-8 without BOM. MSVC reads them in the system code page unless told otherwise, which turns the
# non-ASCII wide-string literals of the XAML interface (L"…") into mojibake. GCC already assumes UTF-8.
add_compile_options($<$<C_COMPILER_ID:MSVC>:/utf-8> $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
# A .pdb beside each binary, so the offset of a crash in the Windows event log leads to a function. The package takes
# the binaries by name and never ships it; only its file name is written into the binary. /Z7 keeps ccache working.
if(MSVC)
    add_compile_options(/Z7)
    add_link_options(/DEBUG /OPT:REF /OPT:ICF /PDBALTPATH:%_PDB%)
endif()
# Visual Studio builds the files of one project one after the other unless told otherwise: /MP compiles them on every
# core (the five XAML files of the kernel took most of the 14 minutes of the MSVC build in CI).
if(MSVC AND CMAKE_GENERATOR MATCHES "Visual Studio")
    add_compile_options(/MP)
endif()

# Source lists: each package lists its files in cmake/sources/<package>.cmake, all included here before any target.
# Those files only append, with list(APPEND AMPIFY_<TARGET>_SOURCES file...), never set(). A new package adds its own
# file rather than editing another's, so parallel work does not touch the same lines.
file(GLOB AMPIFY_SOURCE_LISTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/sources/*.cmake")
list(SORT AMPIFY_SOURCE_LISTS)
foreach(source_list IN LISTS AMPIFY_SOURCE_LISTS)
    include("${source_list}")
endforeach()

# quickjs-ng 0.18.0, vendored unchanged (MIT, see vendor/quickjs/LICENSE and vendor/quickjs/UPSTREAM.txt). Compiled as
# C11 with its own warnings silenced: those files are upstream code, and we only change them by replacing the release.
# The sources, defines and MSVC flags mirror the qjs library target of upstream's CMakeLists.txt.
add_library(ampify_quickjs STATIC ${AMPIFY_QUICKJS_SOURCES})
set_target_properties(ampify_quickjs PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS ON)
target_include_directories(ampify_quickjs SYSTEM PUBLIC vendor/quickjs)
if(WIN32)
    # Upstream's Windows defines: quickjs-ng uses Win32 threads, critical sections and condition variables there.
    target_compile_definitions(ampify_quickjs PRIVATE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601)
else()
    target_compile_definitions(ampify_quickjs PRIVATE _GNU_SOURCE)
    find_package(Threads REQUIRED)
    target_link_libraries(ampify_quickjs PUBLIC Threads::Threads m ${CMAKE_DL_LIBS})
endif()
if(MSVC)
    # MSVC accepts <stdatomic.h>, which quickjs.c uses for Atomics, only in C11 mode with this flag.
    target_compile_options(ampify_quickjs PRIVATE /W0 /experimental:c11atomics)
else()
    target_compile_options(ampify_quickjs PRIVATE -w -funsigned-char)
endif()

# Monocypher 4.0.2, vendored unchanged (see vendor/monocypher/UPSTREAM.txt): the AirPlay pairing's crypto.
add_library(ampify_monocypher STATIC vendor/monocypher/monocypher.c vendor/monocypher/optional/monocypher-ed25519.c)
set_target_properties(ampify_monocypher PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
target_include_directories(ampify_monocypher SYSTEM PUBLIC vendor/monocypher)
if(MSVC)
    target_compile_options(ampify_monocypher PRIVATE /W0)
else()
    target_compile_options(ampify_monocypher PRIVATE -w)
endif()

# libwebp 1.6.0's encoder, vendored unchanged (see vendor/libwebp/UPSTREAM.txt): the animated covers, on Windows only.
if(WIN32)
    add_library(ampify_webp STATIC ${AMPIFY_WEBP_SOURCES})
    target_include_directories(ampify_webp SYSTEM PRIVATE vendor/libwebp PUBLIC vendor/libwebp/src)
    target_compile_options(ampify_webp PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/W0,-w>)
endif()

add_library(ampify_core STATIC ${AMPIFY_CORE_SOURCES})
target_include_directories(ampify_core PUBLIC "${AMPIFY_FACTS_INCLUDE}")
target_compile_options(ampify_core PRIVATE ${AMPIFY_WARNINGS})
target_link_libraries(ampify_core PUBLIC ampify_quickjs ampify_monocypher)
# BCrypt decrypts Apple Music's library file (src/core/library/musicdb.cpp).
if(WIN32)
    target_link_libraries(ampify_core PUBLIC bcrypt)
endif()

# Pure C++ over the TreeBackend interface, so it builds and tests on any host; the Windows backend implements it.
add_library(ampify_theme STATIC ${AMPIFY_THEME_SOURCES})
target_link_libraries(ampify_theme PUBLIC ampify_core)
target_include_directories(ampify_theme PRIVATE "${AMPIFY_LAYOUTS_INCLUDE}")
target_compile_options(ampify_theme PRIVATE ${AMPIFY_WARNINGS})

# Its files include the tree from src/ ("core/audio/...").
add_library(atmos_leveler STATIC ${AMPIFY_ATMOS_SOURCES})
target_include_directories(atmos_leveler PUBLIC extensions src)
target_link_libraries(atmos_leveler PUBLIC ampify_core)
target_compile_options(atmos_leveler PRIVATE ${AMPIFY_WARNINGS})

# Off by default: the XAML backend needs the C++/WinRT projection of WinUI, which scripts/build-msvc.ps1
# generates.
option(AMPIFY_XAML "Build the XAML theme backend and native interface in the kernel (needs the Windows App SDK C++/WinRT headers)" OFF)
set(AMPIFY_WINAPPSDK_INCLUDE "" CACHE PATH "Folder that holds winrt/Microsoft.UI.Xaml.h, from the Windows App SDK NuGet package")

# Every executable is static, so it runs without any DLL beside it.
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    add_library(ampify_win STATIC ${AMPIFY_WIN_SOURCES})
    target_compile_options(ampify_win PRIVATE ${AMPIFY_WARNINGS})
    target_compile_definitions(ampify_win PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
    # mfuuid only holds Media Foundation's GUIDs: its DLLs are loaded when a video is read (src/win/artwork/video_loop.cpp).
    # dxgi: whether an NVIDIA card is there for Sing's engines (src/win/audio/nvidia_card.cpp).
    target_link_libraries(ampify_win PUBLIC ole32 shell32 user32 comctl32 advapi32 psapi winhttp ws2_32 dnsapi winmm windowscodecs winsqlite3
                          mfuuid dxgi ampify_core)
    target_link_libraries(ampify_win PRIVATE ampify_webp)

    add_library(atmos_leveler_win STATIC ${AMPIFY_ATMOS_WIN_SOURCES})
    target_link_libraries(atmos_leveler_win PUBLIC atmos_leveler ampify_win)
    target_compile_options(atmos_leveler_win PRIVATE ${AMPIFY_WARNINGS})

    # Loaded into AppleMusic.exe and AMPLibraryAgent.exe by the launcher.
    add_library(ampify_kernel MODULE ${AMPIFY_KERNEL_SOURCES})
    target_link_libraries(ampify_kernel PRIVATE ampify_core ampify_win atmos_leveler_win)
    target_compile_options(ampify_kernel PRIVATE ${AMPIFY_WARNINGS})
    ampify_version_resource(ampify_kernel kernel "Ampify kernel, loaded into Apple Music")


    if(AMPIFY_XAML)
        target_sources(ampify_kernel PRIVATE ${AMPIFY_XAML_SOURCES})
        target_compile_definitions(ampify_kernel PRIVATE AMPIFY_WITH_XAML=1)
        if(AMPIFY_WINAPPSDK_INCLUDE)
            target_include_directories(ampify_kernel PRIVATE "${AMPIFY_WINAPPSDK_INCLUDE}")
        endif()
        # C++/WinRT calls RoGetActivationFactory and RoOriginateLanguageException, exported by runtimeobject.lib.
        # dwmapi: the visible frame of a window, to lay Apple's player over the main window (src/win/player/apple_player.cpp).
        # d3d11: the frames of the animated covers, copied into ordinary images (src/win/artwork/video_frames.cpp).
        target_link_libraries(ampify_kernel PRIVATE ampify_theme runtimeobject dwmapi d3d11)
        # The shaders of `content: fluid`, turned into headers by the Windows SDK's compiler (on the path with cl.exe).
        find_program(AMPIFY_FXC fxc REQUIRED)
        set(ampify_shaders "${CMAKE_CURRENT_BINARY_DIR}/shaders")
        file(MAKE_DIRECTORY "${ampify_shaders}")
        set(ampify_fluid "${CMAKE_CURRENT_SOURCE_DIR}/src/win/artwork/fluid.hlsl")
        add_custom_command(OUTPUT "${ampify_shaders}/fluid_cover.h" "${ampify_shaders}/fluid_folds.h" "${ampify_shaders}/fluid_blur.h"
            COMMAND "${AMPIFY_FXC}" /nologo /T vs_4_0 /E Cover /O3 /WX /Vn kFluidCover /Fh "${ampify_shaders}/fluid_cover.h" "${ampify_fluid}"
            COMMAND "${AMPIFY_FXC}" /nologo /T ps_4_0 /E Folds /O3 /WX /Vn kFluidFolds /Fh "${ampify_shaders}/fluid_folds.h" "${ampify_fluid}"
            COMMAND "${AMPIFY_FXC}" /nologo /T ps_4_0 /E Blur /O3 /WX /Vn kFluidBlur /Fh "${ampify_shaders}/fluid_blur.h" "${ampify_fluid}"
            DEPENDS "${ampify_fluid}" VERBATIM)
        target_sources(ampify_kernel PRIVATE "${ampify_shaders}/fluid_cover.h" "${ampify_shaders}/fluid_folds.h" "${ampify_shaders}/fluid_blur.h")
        target_include_directories(ampify_kernel PRIVATE "${ampify_shaders}")
        # The WinUI projection gives objects with more sections than the default COFF limit.
        target_compile_options(ampify_kernel PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/bigobj>)
        if(MSVC)
            # The projection headers are parsed once, for the XAML files only; the other kernel files skip the PCH.
            # A compiler cache (CI: ccache) cannot cache a file built on a precompiled header, so the kernel compiles
            # without it: parsing the projection again in each XAML file took far longer than the cache saved.
            set_target_properties(ampify_kernel PROPERTIES C_COMPILER_LAUNCHER "" CXX_COMPILER_LAUNCHER "")
            target_precompile_headers(ampify_kernel PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/src/win/xaml/xaml_pch.hpp>")
            set_source_files_properties(${AMPIFY_KERNEL_SOURCES} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
        endif()
    endif()

    add_executable(ampify_launcher WIN32 ${AMPIFY_LAUNCHER_SOURCES})
    target_link_libraries(ampify_launcher PRIVATE ampify_core ampify_win)
    target_compile_options(ampify_launcher PRIVATE ${AMPIFY_WARNINGS})
    ampify_version_resource(ampify_launcher launcher "Ampify launcher")

    add_executable(ampify_setup WIN32 ${AMPIFY_SETUP_SOURCES})
    # Direct2D, DirectWrite, DWM and Active Accessibility, all part of Windows, draw its window (setup_window.cpp).
    target_link_libraries(ampify_setup PRIVATE ampify_core ampify_win d2d1 dwrite dwmapi oleacc)
    target_compile_options(ampify_setup PRIVATE ${AMPIFY_WARNINGS})
    ampify_version_resource(ampify_setup setup "Ampify setup and uninstaller")
endif()

add_library(ampify_cli_portable STATIC ${AMPIFY_CLI_PORTABLE_SOURCES})
target_link_libraries(ampify_cli_portable PUBLIC ampify_theme ampify_core)
target_compile_options(ampify_cli_portable PRIVATE ${AMPIFY_WARNINGS})

add_library(ampify_cli STATIC ${AMPIFY_CLI_SOURCES})
target_link_libraries(ampify_cli PUBLIC ampify_cli_portable ampify_theme ampify_core)
target_compile_options(ampify_cli PRIVATE ${AMPIFY_WARNINGS})
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    # For `ampify report`. wevtapi: the crashes. pdh: Apple Music's graphics memory.
    target_link_libraries(ampify_cli PUBLIC shell32 wevtapi pdh ampify_win)
endif()

add_executable(ampify src/cli/ampify.cpp)
target_link_libraries(ampify PRIVATE ampify_cli)
target_compile_options(ampify PRIVATE ${AMPIFY_WARNINGS})
ampify_version_resource(ampify cli "Ampify command line")

if(AMPIFY_BUILD_TESTS)
    enable_testing()
    add_executable(ampify_tests ${AMPIFY_TESTS_SOURCES})
    target_link_libraries(ampify_tests PRIVATE ampify_cli atmos_leveler)
    target_compile_options(ampify_tests PRIVATE ${AMPIFY_WARNINGS})
    if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
        target_sources(ampify_tests PRIVATE ${AMPIFY_TESTS_WIN_SOURCES})
        target_link_libraries(ampify_tests PRIVATE ampify_win)
    endif()
    target_compile_definitions(ampify_tests PRIVATE AMPIFY_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME ampify_tests COMMAND ampify_tests)

    # Python tests of the validator, the packer and the command line (tools/test_cli.py runs the ampify binary).
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME ampify_tools COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${CMAKE_SOURCE_DIR}/tools -v)
        set_tests_properties(ampify_tools PROPERTIES ENVIRONMENT "AMPIFY_BIN=$<TARGET_FILE:ampify>")
    endif()
endif()
