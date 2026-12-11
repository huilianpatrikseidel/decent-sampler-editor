cmake_minimum_required(VERSION 3.24)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(DecentSamplerE2EStandalone LANGUAGES C CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    enable_testing()
    get_filename_component(DSE_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
else()
    set(DSE_REPO_ROOT "${CMAKE_SOURCE_DIR}")
endif()

file(TO_CMAKE_PATH "${DSE_REPO_ROOT}" DSE_REPO_ROOT)

# ---------------------------------------------------------------------------
# Graceful missing-target & zero-Qt guard (must run before FetchContent/add_executable)
# ---------------------------------------------------------------------------
set(_dse_e2e_required_targets
    dsCommon
    Vst3HostLib
    AudioEngineLib
    CoreLib
    TranspilersLib
    AppUiLib
    miniz
    guik::core
    guik::render_sdf
    guik::platform_extras
    guik::widgets_std
    guik::widgets_music
    guik::realtime_sync
)

set(_dse_e2e_missing_targets "")
if(TARGET Qt6::Core)
    list(APPEND _dse_e2e_missing_targets "Qt6::Core(must-be-absent)")
endif()

foreach(_tgt IN LISTS _dse_e2e_required_targets)
    if(NOT TARGET "${_tgt}")
        list(APPEND _dse_e2e_missing_targets "${_tgt}")
    endif()
endforeach()

if(_dse_e2e_missing_targets)
    list(JOIN _dse_e2e_missing_targets ", " _dse_e2e_missing_str)
    message(STATUS "[DecentSamplerE2E] Skipping DecentSamplerE2ETests (ineligible/missing C++20 targets: ${_dse_e2e_missing_str})")
    return()
endif()

# ---------------------------------------------------------------------------
# Catch2 v3.16.1 acquisition (always static so no test DLL ships in Deploy/)
# ---------------------------------------------------------------------------
if(NOT TARGET Catch2::Catch2WithMain)
    find_package(Catch2 3 QUIET)
endif()

if(NOT TARGET Catch2::Catch2WithMain)
    include(FetchContent)
    set(_dse_e2e_had_shared FALSE)
    set(_dse_e2e_had_shared_cache FALSE)
    if(DEFINED BUILD_SHARED_LIBS)
        set(_dse_e2e_had_shared TRUE)
        set(_dse_e2e_saved_shared "${BUILD_SHARED_LIBS}")
    endif()
    if(DEFINED CACHE{BUILD_SHARED_LIBS})
        set(_dse_e2e_had_shared_cache TRUE)
    endif()
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        Catch2
        URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.16.1.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(Catch2)
    if(_dse_e2e_had_shared)
        if(_dse_e2e_had_shared_cache)
            set(BUILD_SHARED_LIBS "${_dse_e2e_saved_shared}" CACHE BOOL "" FORCE)
        else()
            unset(BUILD_SHARED_LIBS CACHE)
            set(BUILD_SHARED_LIBS "${_dse_e2e_saved_shared}")
        endif()
    else()
        unset(BUILD_SHARED_LIBS CACHE)
    endif()
endif()

# ---------------------------------------------------------------------------
# Sources & executable target
# ---------------------------------------------------------------------------
file(GLOB DSE_E2E_TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/test_e2e_*.cpp"
)
list(SORT DSE_E2E_TEST_SOURCES)

add_executable(DecentSamplerE2ETests
    "${CMAKE_CURRENT_SOURCE_DIR}/e2e_harness.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/e2e_harness.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/e2e_main_smoke.cpp"
    ${DSE_E2E_TEST_SOURCES}
)

set_target_properties(DecentSamplerE2ETests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)

target_compile_features(DecentSamplerE2ETests PRIVATE cxx_std_20)

if(MSVC)
    target_compile_options(DecentSamplerE2ETests PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(DecentSamplerE2ETests PRIVATE -Wall -Wextra -Wpedantic -Wno-unused-parameter)
endif()

if(WIN32)
    target_compile_definitions(DecentSamplerE2ETests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

target_include_directories(DecentSamplerE2ETests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${DSE_REPO_ROOT}/src"
)

target_link_libraries(DecentSamplerE2ETests PRIVATE
    AppUiLib
    TranspilersLib
    CoreLib
    AudioEngineLib
    Vst3HostLib
    dsCommon
    miniz
    guik::widgets_music
    guik::widgets_std
    guik::platform_extras
    guik::render_sdf
    guik::core
    guik::realtime_sync
    Catch2::Catch2WithMain
)

# Conditional sqlite3 linkage (prefer target; fall back to bundled C amalgamation)
if(TARGET Sqlite3Lib)
    target_link_libraries(DecentSamplerE2ETests PRIVATE Sqlite3Lib)
elseif(TARGET sqlite3)
    target_link_libraries(DecentSamplerE2ETests PRIVATE sqlite3)
elseif(EXISTS "${DSE_REPO_ROOT}/src/thirdparty/sqlite3/sqlite3.c")
    add_library(dse_e2e_sqlite3 STATIC
        "${DSE_REPO_ROOT}/src/thirdparty/sqlite3/sqlite3.c"
    )
    target_include_directories(dse_e2e_sqlite3 PUBLIC
        "${DSE_REPO_ROOT}/src/thirdparty/sqlite3"
    )
    target_link_libraries(DecentSamplerE2ETests PRIVATE dse_e2e_sqlite3)
endif()

if(TARGET nlohmann_json::nlohmann_json)
    target_link_libraries(DecentSamplerE2ETests PRIVATE nlohmann_json::nlohmann_json)
endif()

if(TARGET MiniaudioLib)
    target_link_libraries(DecentSamplerE2ETests PRIVATE MiniaudioLib)
endif()

if(TARGET concurrentqueue)
    target_link_libraries(DecentSamplerE2ETests PRIVATE concurrentqueue)
endif()

# ---------------------------------------------------------------------------
# Compile definitions for fixture & bundled VST3 discovery
# ---------------------------------------------------------------------------
set(DSE_EXAMPLES_DIR "${DSE_REPO_ROOT}/../decentsampler-examples" CACHE PATH
    "Path to decentsampler-examples compatibility fixtures")
file(TO_CMAKE_PATH "${DSE_EXAMPLES_DIR}" _dse_examples_dir_fwd)

file(TO_CMAKE_PATH "${CMAKE_BINARY_DIR}/VST3" _dse_bundled_vst3_dir)

target_compile_definitions(DecentSamplerE2ETests PRIVATE
    DSE_EXAMPLES_DIR="${_dse_examples_dir_fwd}"
    DSE_BUNDLED_VST3_DIR="${_dse_bundled_vst3_dir}"
    DSE_REPO_ROOT_DIR="${DSE_REPO_ROOT}"
)

# Build-order dependencies on any bundled VST3 plugin targets
set(_dse_bundled_vst3_plugins
    Chorus
    Compressor
    Delay
    Equalizer
    Filter
    Gain
    Phaser
    PitchShifter
    Reverb
    StereoSimulator
    WaveFolder
    WaveShaper
    BitCrusher
)
foreach(_plugin IN LISTS _dse_bundled_vst3_plugins)
    if(TARGET "${_plugin}")
        add_dependencies(DecentSamplerE2ETests "${_plugin}")
    endif()
endforeach()

# Guarded runtime DLL staging on Windows/MinGW
if(WIN32)
    add_custom_command(TARGET DecentSamplerE2ETests POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E
            $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:DecentSamplerE2ETests>>,copy_if_different,true>
            $<TARGET_RUNTIME_DLLS:DecentSamplerE2ETests>
            "$<TARGET_FILE_DIR:DecentSamplerE2ETests>"
        COMMAND_EXPAND_LISTS
    )
endif()

# ---------------------------------------------------------------------------
# CTest Registrations (tag-filtered, no build-time test execution)
# ---------------------------------------------------------------------------
add_test(NAME DecentSamplerE2E_Tier1 COMMAND DecentSamplerE2ETests "[e2e][tier1]")
add_test(NAME DecentSamplerE2E_Tier2 COMMAND DecentSamplerE2ETests "[e2e][tier2]")
add_test(NAME DecentSamplerE2E_Tier3 COMMAND DecentSamplerE2ETests "[e2e][tier3]")
add_test(NAME DecentSamplerE2E_Tier4 COMMAND DecentSamplerE2ETests "[e2e][tier4]")
add_test(NAME DecentSamplerE2E_All   COMMAND DecentSamplerE2ETests "[e2e]")

set(_dse_e2e_test_names
    DecentSamplerE2E_Tier1
    DecentSamplerE2E_Tier2
    DecentSamplerE2E_Tier3
    DecentSamplerE2E_Tier4
    DecentSamplerE2E_All
)

set_tests_properties(${_dse_e2e_test_names} PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:DecentSamplerE2ETests>"
)

if(WIN32)
    get_filename_component(_dse_cxx_bin_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    file(TO_CMAKE_PATH "${_dse_cxx_bin_dir}" _dse_cxx_bin_dir)
    set_tests_properties(${_dse_e2e_test_names} PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:DecentSamplerE2ETests>;PATH=path_list_prepend:${_dse_cxx_bin_dir}"
    )
endif()
