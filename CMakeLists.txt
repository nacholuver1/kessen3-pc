cmake_minimum_required(VERSION 3.24) # LINK_LIBRARY:WHOLE_ARCHIVE
# Kessen III PC (PS2 static recompilation), stage 1: the runtime layer. Adapted from Kessen I's and Kessen II's CMakeLists.txt.
# The exe links NO game code: it loads the recompiled game from <exe folder>/game/code/k3_game.dll (built by
# tools/build_game_clang.py with clang; exports k3RegisterResident). See docs/port-stage1.md for the exact commands.
#
# CMAKE_BUILD_TYPE stays empty (as in K2: with it set the runtime is built with /fp:fast and computes differently).
if(CMAKE_BUILD_TYPE)
    message(FATAL_ERROR "Leave CMAKE_BUILD_TYPE empty (configure with -U CMAKE_BUILD_TYPE); build with --config Release")
endif()
project(Kessen3PC VERSION 0.3.0 LANGUAGES C CXX)
if(MSVC)
    # /Brepro: the link time is not stamped into the exe (same source, same bytes); /OPT:NOICF as in the other projects (SOP section 6).
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /Brepro /OPT:NOICF")
    # Profiling only: a local PDB so the in-process sampler (PS2X_EE_SAMPLE) can name the exe's functions. /DEBUG would
    # turn /OPT:REF off, so it is set back; /PDBALTPATH keeps this PC's folder names out of the exe. Never packaged.
    option(K3_PDB "Link kessen3.exe with a PDB (profiling)" OFF)
    if(K3_PDB)
        set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /DEBUG /OPT:REF /PDBALTPATH:%_PDB%")
    endif()
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Scaffold check (docs/port-stage1.md): no other game's names or addresses in app/, and the override tables stay empty.
find_program(K3_PYTHON NAMES python python3 REQUIRED)
execute_process(COMMAND "${K3_PYTHON}" -I "${CMAKE_SOURCE_DIR}/tools/py/check_scaffold.py" RESULT_VARIABLE K3_SCAFFOLD_RC OUTPUT_VARIABLE K3_SCAFFOLD_OUT ERROR_VARIABLE K3_SCAFFOLD_OUT)
if(NOT K3_SCAFFOLD_RC EQUAL 0)
    message(FATAL_ERROR "tools/py/check_scaffold.py failed:\n${K3_SCAFFOLD_OUT}")
endif()
message(STATUS "scaffold check: ${K3_SCAFFOLD_OUT}")

# The toolkit: only the runtime (and IOP) is needed.
set(PS2X_BUILD_RECOMP OFF CACHE BOOL "" FORCE)
set(PS2X_BUILD_ANALYZER OFF CACHE BOOL "" FORCE)
set(PS2X_BUILD_TEST OFF CACHE BOOL "" FORCE)
set(PS2X_BUILD_STUDIO OFF CACHE BOOL "" FORCE)
set(PS2X_ENABLE_FUNCTION_LOG_TRACKER OFF CACHE BOOL "Log every guest function enter/exit (very slow)")
set(PS2X_ENABLE_AGRESSIVE_LOGS OFF CACHE BOOL "Very verbose runtime logs (slow)" FORCE)
add_subdirectory(external/PS2Recomp)

set(K3_VERSION_STRING "${PROJECT_VERSION}") # the updater compares it with the release tags: numbers only

# The exe's VERSIONINFO (SOP section 6: it changed Microsoft's machine-learning verdict on our unsigned exes in the other projects).
set(K3_RC "")
if(WIN32)
    string(REPLACE "." "," K3_VERSION_COMMAS "${PROJECT_VERSION}.0")
    configure_file("${CMAKE_SOURCE_DIR}/app/kessen3.rc.in" "${CMAKE_BINARY_DIR}/kessen3.rc" @ONLY)
    set(K3_RC "${CMAKE_BINARY_DIR}/kessen3.rc")
endif()

add_executable(kessen3
    app/main.cpp app/k3_overrides.cpp app/k3_symbols.cpp app/version.cpp
    app/screenshots.cpp app/probes.cpp app/input_script.cpp app/input_record.cpp app/mouse_pad.cpp
    app/selftest.cpp app/hle_audit.cpp
    app/vu1_microvu.cpp app/gs_pcsx2.cpp app/spu2_pcsx2.cpp
    app/perf_split.cpp app/fig_interp.cpp app/fig_helper.cpp app/fig_present.cpp app/fig_replay.cpp app/fig_engine2.cpp
    app/flip_counter.cpp app/timeline_log.cpp app/ee_sampler.cpp app/settings.cpp app/picture_fx.cpp app/player.cpp app/win_platform.cpp
    app/frame_stats.cpp app/early_env.cpp app/game_code.cpp app/sysinfo.cpp app/cpu_check.cpp app/wide2d.cpp
    app/disc_finder.cpp app/boot_elf.cpp app/first_start_build.cpp app/async_log.cpp
    app/hd_textures.cpp app/hd_textures_disc.cpp app/upscaler.cpp app/portable_fetch.cpp app/updater.cpp
    app/ai_movies.cpp app/ai_movies_play.cpp
    app/launcher.cpp app/launcher_step.cpp app/card_import.cpp
    ${K3_RC})
target_compile_definitions(kessen3 PRIVATE K2_GAME_DLL=1 K3_BUILD=1 K3_VERSION="${K3_VERSION_STRING}")
target_include_directories(kessen3 PRIVATE "${CMAKE_SOURCE_DIR}/app")

# Game DLLs: the clang-built k3_game.dll (and k3_audit.dll), staged to <exe folder>/game/code on every build (copy only when different).
set(K3_GAME_DLL_DIR "${CMAKE_SOURCE_DIR}/out/clang-game" CACHE PATH "folder with k3_game.dll / k3_audit.dll (tools/build_game_clang.py)")
foreach(dll k3_game.dll k3_audit.dll)
    if(EXISTS "${K3_GAME_DLL_DIR}/${dll}")
        add_custom_command(TARGET kessen3 POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:kessen3>/game/code"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${K3_GAME_DLL_DIR}/${dll}" "$<TARGET_FILE_DIR:kessen3>/game/code/${dll}"
            COMMENT "Staging ${dll}" VERBATIM)
    else()
        message(WARNING "${K3_GAME_DLL_DIR}/${dll} not found: the exe links, but cannot start the game (stage 2 builds it)")
    endif()
endforeach()

# RecompLauncher manifest: next to kessen3.exe.
add_custom_command(TARGET kessen3 POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_SOURCE_DIR}/recomplauncher.json" "$<TARGET_FILE_DIR:kessen3>/recomplauncher.json"
    COMMENT "Staging recomplauncher.json" VERBATIM)

target_link_libraries(kessen3 PRIVATE ps2_runtime)

# VU1 through PCSX2's microVU: kzvu (GPL-3.0+) compiles the VU sources of the PCSX2 tree (external/pcsx2).
set(KZVU_PCSX2_DIR "${CMAKE_SOURCE_DIR}/external/pcsx2" CACHE PATH "PCSX2 source tree for kzvu")
if(NOT EXISTS "${KZVU_PCSX2_DIR}/pcsx2/x86/microVU.cpp")
    message(FATAL_ERROR "PCSX2 source not found in ${KZVU_PCSX2_DIR}")
endif()
set(KZVU_BUILD_TEST OFF CACHE BOOL "" FORCE)
add_subdirectory(external/kzvu)
target_link_libraries(kessen3 PRIVATE kzvu)

# xxhash.h (BSD-2-Clause, from PCSX2's 3rdparty): the texture names of app/hd_textures_disc.cpp.
set_source_files_properties(app/hd_textures_disc.cpp PROPERTIES INCLUDE_DIRECTORIES "${KZVU_PCSX2_DIR}/3rdparty/include")

# PCSX2's hardware GS renderer: kzgs, with PCSX2's Windows dependency bundle (copied with the tree).
set(KZGS_PCSX2_DIR "${KZVU_PCSX2_DIR}" CACHE PATH "PCSX2 source tree for kzgs")
set(KZGS_DEPS_DIR "${CMAKE_SOURCE_DIR}/external/kzgs/deps/deps" CACHE PATH "PCSX2 Windows dependency bundle")
if(NOT EXISTS "${KZGS_DEPS_DIR}/include/zstd.h")
    message(FATAL_ERROR "PCSX2 dependency bundle not found in ${KZGS_DEPS_DIR}")
endif()
set(KZGS_BUILD_TEST OFF CACHE BOOL "" FORCE)
set(KZGS_BUILD_TOOLS OFF CACHE BOOL "Build kzgs debug tools (kzgs_replay)")
add_subdirectory(external/kzgs)
# raylib before kzgs (as K2): kzgs pulls in winmm.lib, whose PlaySound import would otherwise win over raylib's.
target_link_libraries(kessen3 PRIVATE raylib kzgs)
kzgs_stage_resources(kessen3)

# PCSX2's SPU2: kzspu2, from the same PCSX2 tree. Same /arch as kzgs.
set(KZSPU2_PCSX2_DIR "${KZVU_PCSX2_DIR}" CACHE PATH "PCSX2 source tree for kzspu2")
set(KZ_ARCH_FLAG "/arch:AVX2")
set(KZSPU2_BUILD_TEST OFF CACHE BOOL "" FORCE)
add_subdirectory(external/kzspu2)
target_link_libraries(kessen3 PRIVATE kzspu2 ps2_iop)

# FFmpeg runtime DLLs (movie playback) next to the exe, the same way the toolkit stages its runner.
ps2x_stage_ffmpeg_runtime_dlls(kessen3)
# ffmpeg.exe (the same LGPL build) makes the sharper movies (app/ai_movies.cpp).
add_custom_command(TARGET kessen3 POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PS2X_FFMPEG_BIN_DIR}/ffmpeg.exe" "$<TARGET_FILE_DIR:kessen3>/ffmpeg.exe"
    COMMENT "Staging ffmpeg.exe" VERBATIM)
target_link_libraries(kessen3 PRIVATE ffmpeg)
