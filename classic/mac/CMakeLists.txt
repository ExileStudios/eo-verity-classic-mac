# EO Verity's client for the classic Macintosh: Verity's own game units (client/game, client/adapt) and platform
# layer (platform/, compat/core), unchanged, on a Toolbox backend (src/). Built with Retro68 for the 68000 and for
# PowerPC; configure it with a Retro68 toolchain file (build.sh does both):
#
#   cmake -S classic/mac -B build-68k -DCMAKE_TOOLCHAIN_FILE=<Retro68>/m68k-apple-macos/cmake/retro68.toolchain.cmake
#       -DVERITY_FORM_SOURCE=<TMainForm_dfm.cpp>
#
# What differs from Verity's own build, and why, is in docs/DEVIATIONS.md; nothing under client/, platform/ or
# compat/ is edited.
cmake_minimum_required(VERSION 3.13)
project(VerityClassic C CXX)

get_filename_component(VERITY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(CLASSIC_ROOT "${VERITY_ROOT}/classic")

# The form's components, made from client/game/TMainForm.dfm by Verity's own tool (verity-clientdev dfm2cpp), as
# client/CMakeLists.txt makes them; build.sh builds the tool and runs it first.
set(VERITY_FORM_SOURCE "" CACHE FILEPATH "TMainForm_dfm.cpp from verity-clientdev dfm2cpp client/game/TMainForm.dfm")
if(NOT VERITY_FORM_SOURCE)
    message(FATAL_ERROR "VERITY_FORM_SOURCE: the form's code from verity-clientdev dfm2cpp (build.sh makes it)")
endif()

# The compact build's storage layout is fixed. Colour targets select the low-resource loop at launch.
if(CMAKE_SYSTEM_NAME MATCHES Retro68)
    set(VERITY_CPU "68000" CACHE STRING "68000 or 68020")
endif()
if(VERITY_CPU STREQUAL "68000")
    set(_small_default ON)
else()
    set(_small_default OFF)
endif()
option(VERITY_SMALL_MEMORY "Fit a 4 MB Mac: the classic/patches and the small-memory backend" ${_small_default})

# The game units the build compiles: Verity's client/game and client/adapt, copied into the build folder; in the
# small-memory build, with classic/patches applied before the shared low-resource hooks. Each patch names its file
# (client-game-Mapprotection.h.patch) and listed in docs/DEVIATIONS.md. A patch that no longer applies exactly (an
# upstream sync changed its file) stops the configure: refresh it and its DEVIATIONS.md entry.
set(GAME_ROOT "${CMAKE_BINARY_DIR}/verity")
set(STAGE_ROOT "${CMAKE_BINARY_DIR}/verity-patched")
file(REMOVE_RECURSE "${STAGE_ROOT}")
set(PATCHED_FILES "")
file(GLOB RESOURCE_PATCHES "${CLASSIC_ROOT}/patches/low-resource/*.patch")
if(VERITY_SMALL_MEMORY)
    file(GLOB CLASSIC_PATCHES "${CLASSIC_ROOT}/patches/*.patch")
endif()
if(VERITY_SMALL_MEMORY OR CMAKE_SYSTEM_NAME STREQUAL RetroPPC)
    set(VERITY_MAC_AUDIO ON)
    file(GLOB AUDIO_PATCHES "${CLASSIC_ROOT}/patches/audio/*.patch")
    list(APPEND CLASSIC_PATCHES ${AUDIO_PATCHES})
    if(NOT VERITY_SMALL_MEMORY)
        file(GLOB PPC_AUDIO_PATCHES "${CLASSIC_ROOT}/patches/audio/ppc/*.patch")
        list(APPEND CLASSIC_PATCHES ${PPC_AUDIO_PATCHES})
    endif()
endif()
list(APPEND CLASSIC_PATCHES ${RESOURCE_PATCHES})
if(CLASSIC_PATCHES)
    foreach(patch_file ${CLASSIC_PATCHES})
        file(STRINGS "${patch_file}" targets REGEX "^\\+\\+\\+ b/")
        foreach(target ${targets})
            string(REGEX REPLACE "^\\+\\+\\+ b/([^\t]*).*$" "\\1" target "${target}")
            if(NOT EXISTS "${STAGE_ROOT}/${target}")
                configure_file("${VERITY_ROOT}/${target}" "${STAGE_ROOT}/${target}" COPYONLY)
                list(APPEND PATCHED_FILES "${target}")
            endif()
        endforeach()
        execute_process(COMMAND patch -p1 --fuzz=0 --forward --no-backup-if-mismatch -d "${STAGE_ROOT}"
                -i "${patch_file}" RESULT_VARIABLE patch_result OUTPUT_VARIABLE patch_output ERROR_VARIABLE patch_output)
        if(NOT patch_result EQUAL 0)
            message(FATAL_ERROR "${patch_file} no longer applies to Verity's code (an upstream change?). "
                "Refresh the patch and its entry in classic/docs/DEVIATIONS.md.\n${patch_output}")
        endif()
    endforeach()
endif()
file(GLOB_RECURSE VERITY_GAME_FILES RELATIVE "${VERITY_ROOT}"
    "${VERITY_ROOT}/client/game/*" "${VERITY_ROOT}/client/adapt/*")
foreach(file ${VERITY_GAME_FILES})
    # configure_file writes only what changed, so an unchanged unit is not rebuilt.
    if(file IN_LIST PATCHED_FILES)
        configure_file("${STAGE_ROOT}/${file}" "${GAME_ROOT}/${file}" COPYONLY)
    else()
        configure_file("${VERITY_ROOT}/${file}" "${GAME_ROOT}/${file}" COPYONLY)
    endif()
endforeach()
# A file upstream has removed since the last configure goes from the copy as well.
file(GLOB_RECURSE COPIED_GAME_FILES RELATIVE "${GAME_ROOT}" "${GAME_ROOT}/client/*")
foreach(file ${COPIED_GAME_FILES})
    if(NOT file IN_LIST VERITY_GAME_FILES)
        file(REMOVE "${GAME_ROOT}/${file}")
    endif()
endforeach()

# Every unit of client/game and client/adapt but MapPrefetch.cpp, the browser's prefetch (src/MapPrefetch.cpp).
file(GLOB GAME_SOURCES "${GAME_ROOT}/client/game/*.cpp" "${GAME_ROOT}/client/adapt/*.cpp")
list(REMOVE_ITEM GAME_SOURCES "${GAME_ROOT}/client/adapt/MapPrefetch.cpp")

# compat/core without Thread.cpp (no threads here: shim/compat/Thread.h) and Paths.cpp (src/MacFiles.cpp: HFS paths).
set(COMPAT_SOURCES
    AnsiString.cpp BorlandRandom.cpp Classes.cpp DateTime.cpp FileIO.cpp Stdio.cpp SysUtils.cpp TestHooks.cpp)
list(TRANSFORM COMPAT_SOURCES PREPEND "${VERITY_ROOT}/compat/core/src/")

# The platform layer, as platform/CMakeLists.txt lists it, less what this backend replaces: the SDL host
# (host/SdlHost, KeyMap, Steps), the program entry (legacy/Entry.cpp), and the TCP and WebSocket transports
# (src/LinkTransport.cpp is the Transport here).
# gfx/PixelBuffer.cpp and gfx/Blit.cpp are src/gfx's: the surfaces in the Mac's byte order, and the small build's
# mono surfaces (shim/verity/gfx/PixelBuffer.h; docs/DEVIATIONS.md, "Surfaces"). asset/Assets.cpp is src/asset's:
# graphics libraries a bitmap at a time from the disk (docs/DEVIATIONS.md, "Files"). text/FontLibrary.cpp is
# src/text's: each face read when the game first asks for it.
set(PLATFORM_SOURCES
    res/PeResources.cpp res/Dib.cpp
    gfx/Convert.cpp gfx/Shapes.cpp
    audio/Mixer.cpp audio/Music.cpp audio/SoundFontSynth.cpp audio/DlsSoundFont.cpp audio/GeneralUserVoicing.cpp
    net/ConnectionGuard.cpp net/Resume.cpp net/WebSocketUrl.cpp
    host/Host.cpp
    legacy/DirectMusic.cpp legacy/Forms.cpp legacy/Gdi.cpp legacy/Graphics.cpp legacy/Io.cpp legacy/KeyPacing.cpp
    legacy/RegistryClipboard.cpp legacy/Runtime.cpp legacy/ScktComp.cpp legacy/TDxDraw.cpp
    legacy/TDxSoundInput.cpp legacy/TypingHold.cpp legacy/Win32.cpp legacy/Heap.cpp)
list(TRANSFORM PLATFORM_SOURCES PREPEND "${VERITY_ROOT}/platform/src/")
# A patched platform file is built from its patched copy, its quoted includes still found beside the original.
foreach(file ${PATCHED_FILES})
    if(file MATCHES "^platform/src/.*\\.cpp$")
        configure_file("${STAGE_ROOT}/${file}" "${GAME_ROOT}/${file}" COPYONLY)
        list(TRANSFORM PLATFORM_SOURCES REPLACE "^${VERITY_ROOT}/${file}$" "${GAME_ROOT}/${file}")
        get_filename_component(original_folder "${VERITY_ROOT}/${file}" DIRECTORY)
        set_property(SOURCE "${GAME_ROOT}/${file}" APPEND PROPERTY INCLUDE_DIRECTORIES "${original_folder}")
    endif()
endforeach()

set(BACKEND_SOURCES
    src/MacEntry.cpp
    src/MacHost.cpp
    src/MacFiles.cpp
    src/MacSystem.cpp
    src/LinkTransport.cpp
    src/MacDns.c
    src/MacTcp.c
    src/Settings.cpp
    src/PosixStubs.c
    src/LibraryFixes.cpp
    src/MapPrefetch.cpp
    src/WorldLoad.cpp
    src/gfx/PixelBuffer.cpp
    src/gfx/RelocatableBytes.cpp
    src/gfx/Blit.cpp
    src/asset/Assets.cpp
    src/text/FontLibrary.cpp
    src/link/eo_link.c
    src/link/mac_serial.c)
if(VERITY_MAC_AUDIO)
    foreach(unit SoundFontSynth DlsSoundFont GeneralUserVoicing)
        list(REMOVE_ITEM PLATFORM_SOURCES "${VERITY_ROOT}/platform/src/audio/${unit}.cpp")
    endforeach()
    list(APPEND BACKEND_SOURCES src/audio/MacAudio.cpp src/audio/MidiSynth.cpp)
endif()
if(VERITY_SMALL_MEMORY)
    list(REMOVE_ITEM PLATFORM_SOURCES "${VERITY_ROOT}/platform/src/audio/Mixer.cpp")
    list(APPEND BACKEND_SOURCES src/gfx/MonoBitmap.cpp src/Segments.cpp src/audio/MonoMixer.cpp src/Menu.cpp)
    if(CMAKE_SYSTEM_NAME MATCHES Retro68)
        # GCC 16's m68k postreload pass crashes on a post-incrementing mixer store.
        set_property(SOURCE src/audio/MonoMixer.cpp APPEND PROPERTY COMPILE_OPTIONS -fno-auto-inc-dec)
    endif()
endif()
if(CMAKE_SYSTEM_NAME STREQUAL RetroPPC)
    set_property(SOURCE "${GAME_ROOT}/platform/src/legacy/Graphics.cpp" APPEND PROPERTY INCLUDE_DIRECTORIES
        "${CMAKE_CURRENT_SOURCE_DIR}/src")
    # libstdc++'s locale facet ids, as strong data (src/LibraryIds.c).
    list(APPEND BACKEND_SOURCES src/LibraryIds.c)
    set_source_files_properties(src/LibraryIds.c PROPERTIES COMPILE_OPTIONS "-fno-zero-initialized-in-bss")
endif()

# The resources (rsrc/verity.r) with this build's partition and settings. The faithful build's 16-bit surfaces alone
# are 6.4 MB (docs/DEVIATIONS.md, "Two builds"). The small-memory build's minimum: under MultiFinder on the emulated SE
# a 3,100 KB partition ran out of memory before the title screen and 3,200 KB reached it (docs/DEVIATIONS.md, "Memory").
if(VERITY_SMALL_MEMORY)
    set(VERITY_PARTITION_KB 3584 CACHE STRING "The SIZE resource's preferred partition, KB")
    set(VERITY_MINIMUM_KB 3328 CACHE STRING "The SIZE resource's minimum partition, KB")
else()
    # Logout creates the menu surfaces before freeing game graphics. Allow for their overlap and PPC audio.
    if(CMAKE_SYSTEM_NAME STREQUAL RetroPPC)
        set(_preferred_kb 32768)
    else()
        set(_preferred_kb 24576)
    endif()
    set(VERITY_PARTITION_KB ${_preferred_kb} CACHE STRING "The SIZE resource's preferred partition, KB")
    set(VERITY_MINIMUM_KB 16384 CACHE STRING "The SIZE resource's minimum partition, KB")
endif()
# Test runs: the settings resource's items (src/Settings.h), and the start-up trace on the screen.
set(VERITY_TEST_SETTINGS "" CACHE STRING
    "baud;data folder;exit after ms[;line[;modem init;dial]], for unattended test builds")
option(VERITY_TRACE "Draw the start-up steps and any uncaught exception on the screen (test runs)" OFF)
set(_resources "#define VERITY_PARTITION_KB ${VERITY_PARTITION_KB}\n#define VERITY_MINIMUM_KB ${VERITY_MINIMUM_KB}\n")
if(VERITY_TEST_SETTINGS)
    list(GET VERITY_TEST_SETTINGS 0 _baud)
    list(GET VERITY_TEST_SETTINGS 1 _folder)
    list(GET VERITY_TEST_SETTINGS 2 _exit_after)
    string(APPEND _resources "#define VERITY_BAUD \"${_baud}\"\n#define VERITY_DATA_FOLDER \"${_folder}\"\n"
        "#define VERITY_EXIT_AFTER_MS \"${_exit_after}\"\n")
    list(LENGTH VERITY_TEST_SETTINGS _count)
    if(_count GREATER 3)
        list(GET VERITY_TEST_SETTINGS 3 _line)
        string(APPEND _resources "#define VERITY_LINE \"${_line}\"\n")
    endif()
    if(_count GREATER 5)
        list(GET VERITY_TEST_SETTINGS 4 _modem_init)
        list(GET VERITY_TEST_SETTINGS 5 _dial)
        string(APPEND _resources "#define VERITY_MODEM_INIT \"${_modem_init}\"\n#define VERITY_DIAL \"${_dial}\"\n")
    endif()
endif()
string(APPEND _resources "#include \"${CMAKE_CURRENT_SOURCE_DIR}/rsrc/verity.r\"\n")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/verity_build.r.new" "${_resources}")
configure_file("${CMAKE_CURRENT_BINARY_DIR}/verity_build.r.new" "${CMAKE_CURRENT_BINARY_DIR}/verity_build.r" COPYONLY)

add_application(VerityClassic
    ${GAME_SOURCES} "${VERITY_FORM_SOURCE}"
    ${COMPAT_SOURCES}
    ${PLATFORM_SOURCES}
    ${BACKEND_SOURCES}
    "${CMAKE_CURRENT_BINARY_DIR}/verity_build.r"
    CREATOR "EOVC"
)

# Verity's own compile options (client/cmake/Toolchain.cmake): C++20, signed char, wrapping signed arithmetic. The
# shim folder comes first: it holds what Retro68's C++ library lacks (docs/DEVIATIONS.md, "The C++ library").
target_compile_options(VerityClassic PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-std=c++20 -fsigned-char -fwrapv -Os -include ${CMAKE_CURRENT_SOURCE_DIR}/shim/classic_prelude.h>
    $<$<COMPILE_LANGUAGE:C>:-std=gnu99 -Os>
    -Wno-multichar)
# Code size (docs/DEVIATIONS.md, "Code size"): every function and variable in a section of its own, and the linker
# drops what nothing reaches. Changes no behaviour: only unreferenced code goes.
option(VERITY_GC_SECTIONS "Link only the functions and data something refers to" ON)
if(VERITY_GC_SECTIONS)
    target_compile_options(VerityClassic PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(VerityClassic PRIVATE -Wl,--gc-sections)
endif()
# No run-time type information for Verity's classes: its code has no dynamic_cast or typeid. Exceptions keep the
# type information they need, and libstdc++ keeps its own.
option(VERITY_NO_RTTI "Build without run-time type information" ON)
if(VERITY_NO_RTTI)
    target_compile_options(VerityClassic PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>)
endif()
target_include_directories(VerityClassic BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/shim")
if(VERITY_MAC_AUDIO)
    target_compile_definitions(VerityClassic PRIVATE VERITY_MAC_AUDIO)
    target_include_directories(VerityClassic PRIVATE "${STAGE_ROOT}/platform/include")
endif()
set_property(SOURCE "${GAME_ROOT}/client/game/Configuration.cpp" APPEND PROPERTY INCLUDE_DIRECTORIES
    "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(VerityClassic PRIVATE
    "${GAME_ROOT}/client/game"
    "${GAME_ROOT}/client/adapt"
    "${VERITY_ROOT}/platform/include"
    "${VERITY_ROOT}/platform/legacy"
    "${VERITY_ROOT}/compat/core/vcl"
    "${VERITY_ROOT}/compat/core/vcl/posix"
    "${VERITY_ROOT}/compat/core/include")
set_source_files_properties(${VERITY_ROOT}/platform/src/audio/Mixer.cpp ${VERITY_ROOT}/platform/src/audio/Music.cpp
    ${VERITY_ROOT}/platform/src/audio/SoundFontSynth.cpp ${VERITY_ROOT}/platform/src/audio/DlsSoundFont.cpp
    ${VERITY_ROOT}/platform/src/audio/GeneralUserVoicing.cpp
    PROPERTIES INCLUDE_DIRECTORIES "${VERITY_ROOT}/platform/third_party/tinysoundfont")

# The game units (and the form) take Verity's legacy prelude and stdio, as client/CMakeLists.txt gives them.
set(LEGACY_UNITS ${GAME_SOURCES} "${VERITY_FORM_SOURCE}")
set_source_files_properties(${LEGACY_UNITS} PROPERTIES COMPILE_OPTIONS
    "-include;${VERITY_ROOT}/compat/core/vcl/legacy_prelude.h;-DVERITY_LEGACY_STDIO")
# Five game units take the address of a temporary (a BCB5 extension) that Verity's compilers accept as an extension
# and GCC only with -fpermissive (docs/DEVIATIONS.md, "Compilers").
foreach(unit Gfx_game Gfx_interface Gfx_menu Sys_players TMainForm)
    set_property(SOURCE "${GAME_ROOT}/client/game/${unit}.cpp" APPEND PROPERTY COMPILE_OPTIONS -fpermissive)
endforeach()
target_compile_definitions(VerityClassic PRIVATE "VERITY_CLIENT_VERSION=\"classic\"")
if(VERITY_SMALL_MEMORY)
    # The display's surfaces as 1-bit ink and opaque planes (shim/verity/gfx/PixelBuffer.h): every unit.
    target_compile_definitions(VerityClassic PRIVATE VERITY_MONO_SURFACES)
    # VERITY_UNLOAD_SEGMENTS (src/MacHost.cpp, src/Segments.cpp): the C++ library's streams and locales made
    # purgeable while the game runs (docs/DEVIATIONS.md, "Segments").
    option(VERITY_UNLOAD_SEGMENTS "Unload the C++ library's streams and locales while the game runs" OFF)
    if(VERITY_UNLOAD_SEGMENTS)
        set_property(SOURCE src/MacHost.cpp APPEND PROPERTY COMPILE_DEFINITIONS VERITY_UNLOAD_SEGMENTS)
    endif()
endif()
if(VERITY_TRACE)
    set_property(SOURCE src/MacHost.cpp src/MacEntry.cpp src/LinkTransport.cpp src/text/FontLibrary.cpp src/Segments.cpp
        src/gfx/Blit.cpp
        APPEND PROPERTY COMPILE_DEFINITIONS VERITY_TRACE)
    # The test scripts' look-up of npcs (src/ScriptGame.cpp) reads the game's state, so it is built as a game unit.
    target_sources(VerityClassic PRIVATE src/ScriptGame.cpp)
    set_source_files_properties(src/ScriptGame.cpp PROPERTIES COMPILE_OPTIONS
        "-include;${VERITY_ROOT}/compat/core/vcl/legacy_prelude.h;-DVERITY_LEGACY_STDIO")
endif()
# The compact Macs' layout (src/ScreenLayout.cpp) asks which of the game's screens is up (src/ScreenPhase.cpp), and the
# small-memory build lets the map's graphics go when the heap runs low (src/GameMemory.cpp): both game units. The
# map's ground is kept between passes on those screens (src/GroundCache.cpp).
target_sources(VerityClassic PRIVATE src/ScreenLayout.cpp src/ScreenPhase.cpp src/GameMemory.cpp src/GroundCache.cpp)
set_source_files_properties(src/ScreenPhase.cpp src/GameMemory.cpp src/Menu.cpp src/WorldLoad.cpp
    PROPERTIES COMPILE_OPTIONS
    "-include;${VERITY_ROOT}/compat/core/vcl/legacy_prelude.h;-DVERITY_LEGACY_STDIO")

# open, stat, fstat and unlink from src/MacFiles.cpp in place of Retro68's (open asks for write access to every file;
# stat, fstat and unlink always fail). The program links its own copy of Retro68's system calls (libretrocrt's
# syscalls.c.obj) with those four renamed out of the way. Being an object, not an archive member, it is always
# linked, and the toolchain's own copy never is. (The linker's --wrap does this on the
# 68000 but not on PowerPC, whose calls go to the code symbols, ._open_r and the rest.)
if(CMAKE_SYSTEM_NAME MATCHES Retro68 OR CMAKE_SYSTEM_NAME MATCHES RetroPPC)
    set(SYSCALLS_FOLDER "${CMAKE_CURRENT_BINARY_DIR}/retro68-syscalls")
    file(MAKE_DIRECTORY "${SYSCALLS_FOLDER}")
    execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-file-name=libretrocrt.a
        OUTPUT_VARIABLE RETROCRT OUTPUT_STRIP_TRAILING_WHITESPACE)
    string(REGEX REPLACE "gcc$" "" _tool_prefix "${CMAKE_C_COMPILER}")
    execute_process(COMMAND "${_tool_prefix}ar" x "${RETROCRT}" syscalls.c.obj
        WORKING_DIRECTORY "${SYSCALLS_FOLDER}" RESULT_VARIABLE ar_result)
    set(_renames "")
    foreach(call _open_r _stat_r _fstat_r _unlink_r)
        list(APPEND _renames --redefine-sym "${call}=_retro68${call}" --redefine-sym ".${call}=._retro68${call}")
    endforeach()
    execute_process(COMMAND "${_tool_prefix}objcopy" ${_renames} syscalls.c.obj syscalls-classic.obj
        WORKING_DIRECTORY "${SYSCALLS_FOLDER}" RESULT_VARIABLE objcopy_result)
    if(NOT ar_result EQUAL 0 OR NOT objcopy_result EQUAL 0)
        message(FATAL_ERROR "could not make the renamed copy of libretrocrt's syscalls.c.obj from ${RETROCRT}")
    endif()
    set_source_files_properties("${SYSCALLS_FOLDER}/syscalls-classic.obj" PROPERTIES EXTERNAL_OBJECT TRUE
        GENERATED TRUE)
    target_sources(VerityClassic PRIVATE "${SYSCALLS_FOLDER}/syscalls-classic.obj")
endif()

if(CMAKE_SYSTEM_NAME MATCHES Retro68)
    # A plain 68000 (the SE) unless the build asks for more (VERITY_CPU=68020: the SE/30, II family, 68040s).
    target_compile_options(VerityClassic PRIVATE -m${VERITY_CPU})
    target_link_options(VerityClassic PRIVATE -m${VERITY_CPU})
    if(VERITY_SMALL_MEMORY)
        # The segment map (segments.map): phase and dialog code in segments of its own, made purgeable when not
        # running (src/Segments.cpp), so what a run doesn't use leaves memory (docs/DEVIATIONS.md, "Segments").
        target_link_options(VerityClassic PRIVATE "-Wl,--mac-segments,${CMAKE_CURRENT_SOURCE_DIR}/segments.map")
        set_property(TARGET VerityClassic APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/segments.map")
        # Small blocks from pools, and the start-up reserve (src/MacMalloc.c), in place of Retro68's malloc
        # (docs/DEVIATIONS.md, "Memory").
        target_sources(VerityClassic PRIVATE src/MacMalloc.c)
        target_compile_definitions(VerityClassic PRIVATE VERITY_POOLED_MALLOC)
    endif()
    if(VERITY_TRACE)
        # Test runs: each calloc's size kept (src/MacEntry.cpp), for the out-of-memory line.
        target_link_options(VerityClassic PRIVATE "-Wl,--wrap=calloc")
        if(VERITY_SMALL_MEMORY)
            # Test runs: what code holds each large block (src/TraceNew.cpp), in the heap census.
            target_sources(VerityClassic PRIVATE src/TraceNew.cpp)
            target_link_options(VerityClassic PRIVATE "-Wl,--wrap=free")
            set_property(SOURCE src/MacHost.cpp src/MacEntry.cpp APPEND PROPERTY COMPILE_DEFINITIONS VERITY_TRACE_NEW)
        endif()
    endif()
endif()

# The 800K disk set's installer must not load code from disk 1 after ejecting it.
if(VERITY_SMALL_MEMORY AND CMAKE_SYSTEM_NAME MATCHES Retro68)
    add_application(VerityInstaller installer/Installer.c CREATOR "EOVI")
    target_compile_options(VerityInstaller PRIVATE -std=gnu99 -Os -Wall -Wno-multichar -ffunction-sections -fdata-sections
        -m${VERITY_CPU})
    target_link_options(VerityInstaller PRIVATE -Wl,--gc-sections,--mac-single -m${VERITY_CPU})
endif()
