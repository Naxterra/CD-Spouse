cmake_minimum_required(VERSION 3.24)
cmake_policy(SET CMP0091 NEW)
project(NaxSpouseJobs LANGUAGES CXX ASM_MASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT MSVC)
    message(FATAL_ERROR "NaxSpouseJobs targets Windows x64 with MSVC.")
endif()

add_compile_options(
    $<$<COMPILE_LANGUAGE:CXX>:/W4>
    $<$<COMPILE_LANGUAGE:CXX>:/utf-8>
    $<$<COMPILE_LANGUAGE:CXX>:/permissive->
    $<$<COMPILE_LANGUAGE:CXX>:/EHsc>
)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)

# Lightweight System32 winmm.dll proxy + ASI loader
add_library(winmm SHARED
    src/loader/winmm_proxy.cpp
    src/loader/winmm_stubs.asm
    src/loader/winmm.def
)
target_link_options(winmm PRIVATE $<$<CONFIG:Release>:/DEBUG:NONE /OPT:REF /OPT:ICF>)

# Pure logic library shared between NaxSpouseJobs.asi and native unit tests
add_library(nax_spousejobs_core STATIC
    src/common/aob_scanner.cpp
    src/common/logger.cpp
    src/common/ui_sound.cpp
    src/spousejobs/sj_aura.cpp
    src/spousejobs/sj_banter.cpp
    src/spousejobs/sj_config.cpp
    src/spousejobs/sj_icon_loader.cpp
    src/spousejobs/sj_kiss.cpp
    src/spousejobs/sj_lang.cpp
    src/spousejobs/sj_loadout.cpp
    src/spousejobs/sj_mind.cpp
    src/spousejobs/sj_model.cpp
    src/spousejobs/sj_voice_player.cpp
    src/spousejobs/sj_wardrobe.cpp
)
target_include_directories(nax_spousejobs_core PUBLIC src/spousejobs src/common)

# Standalone ASI plugin: NaxSpouseJobs.asi
add_library(NaxSpouseJobs SHARED
    src/spousejobs/sj_game_api.cpp
    src/spousejobs/sj_subtitle_overlay.cpp
    src/spousejobs/sj_wardrobe_overlay.cpp
    src/spousejobs/sj_dllmain.cpp
)
target_link_libraries(NaxSpouseJobs PRIVATE nax_spousejobs_core user32 gdi32 msimg32 d2d1 dwrite)
target_include_directories(NaxSpouseJobs PRIVATE src/spousejobs src/common)
set_target_properties(NaxSpouseJobs PROPERTIES
    OUTPUT_NAME "NaxSpouseJobs"
    SUFFIX ".asi"
)
target_link_options(NaxSpouseJobs PRIVATE $<$<CONFIG:Release>:/DEBUG:NONE /OPT:REF /OPT:ICF>)

# Native C++ unit test executable (Nax-SpouseJobs)
add_executable(nax_spousejobs_tests
    tests/test_spousejobs.cpp
)
target_link_libraries(nax_spousejobs_tests PRIVATE nax_spousejobs_core)
target_include_directories(nax_spousejobs_tests PRIVATE src/spousejobs src/common)
