cmake_minimum_required(VERSION 3.24)

project(DecentSamplerEditor VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(DSE_BUILD_SHARED "Build domain libraries and guik as shared libraries / DLLs" ON)
option(DSE_BUILD_BUNDLED_PLUGINS "Build the 13 bundled VST3 DSP plugins" ON)
option(DSE_BUILD_TESTS "Build DecentSamplerEditorTests (Catch2 v3 + Audio + Core + Transpiler + UI WCAG)" ON)

# Configurable path to Gauderio UI Kit (defaults to sibling ../gauderio-ui-kit)
set(DSE_GUIK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../gauderio-ui-kit" CACHE PATH
    "Path to local gauderio-ui-kit repository")

if(NOT EXISTS "${DSE_GUIK_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "Gauderio UI Kit not found at DSE_GUIK_DIR='${DSE_GUIK_DIR}'.\n"
        "Set -DDSE_GUIK_DIR=/path/to/gauderio-ui-kit when configuring CMake.")
endif()

# Place all EXEs and DLLs together in CMAKE_BINARY_DIR
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

if(DSE_BUILD_SHARED)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
    set(DSE_LIB_TYPE SHARED)
    if(WIN32)
        set(CMAKE_SHARED_LIBRARY_PREFIX "")
    endif()
else()
    set(DSE_LIB_TYPE STATIC)
endif()

# ---------------------------------------------------------------------------
# Gauderio UI Kit (Selective link: widgets_std + widgets_music + realtime_sync + platform_extras)
# ---------------------------------------------------------------------------
set(GUIK_BUILD_SHARED ${DSE_BUILD_SHARED} CACHE BOOL "" FORCE)
set(GUIK_BUILD_MUSIC_WIDGETS ON CACHE BOOL "" FORCE)
set(GUIK_BUILD_SHOWCASE OFF CACHE BOOL "" FORCE)
set(GUIK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${DSE_GUIK_DIR}" "${CMAKE_BINARY_DIR}/_deps/guik" EXCLUDE_FROM_ALL)

include("${DSE_GUIK_DIR}/cmake/GuikBuildNumber.cmake")
guik_setup_app_build_number(
    TARGET dse_version
    NAMESPACE ds
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}"
    PROJECT_VERSION "${PROJECT_VERSION}"
)

# Helper for clean MinGW/MSVC DLL exports + strict warning policy
function(dse_configure_library target_name)
    if(DSE_BUILD_SHARED AND WIN32 AND MINGW)
        target_link_options(${target_name} PRIVATE
            -Wl,--export-all-symbols
            -Wl,--enable-auto-import
            $<$<CONFIG:Release>:-Wl,--gc-sections -s>
        )
    elseif(WIN32 AND MINGW)
        target_link_options(${target_name} PRIVATE $<$<CONFIG:Release>:-Wl,--gc-sections -s>)
    endif()
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target_name} PRIVATE
            -Wall -Wextra -Wpedantic -Wno-unused-parameter
            $<$<CONFIG:Release>:-ffunction-sections -fdata-sections>
        )
    endif()
    if(NOT DSE_BUILD_SHARED)
        target_compile_definitions(${target_name} PUBLIC DSE_STATIC)
    endif()
endfunction()

# ---------------------------------------------------------------------------
# Third-Party Dependencies (Reusing local cache in build/_deps when available!)
# ---------------------------------------------------------------------------
include(FetchContent)

function(dse_reuse_cached_dep var_suffix dep_dir)
    if(DEFINED FETCHCONTENT_SOURCE_DIR_${var_suffix} AND NOT "${FETCHCONTENT_SOURCE_DIR_${var_suffix}}" STREQUAL "")
        return()
    endif()
    set(_dse_dep_candidates
        "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${dep_dir}"
        "${CMAKE_CURRENT_SOURCE_DIR}/build/_deps/${dep_dir}"
    )
    if(DEFINED GUIK_DEPS_DIR AND NOT "${GUIK_DEPS_DIR}" STREQUAL "")
        list(APPEND _dse_dep_candidates "${GUIK_DEPS_DIR}/${dep_dir}")
    endif()
    list(APPEND _dse_dep_candidates "${CMAKE_CURRENT_SOURCE_DIR}/../.guik-deps/${dep_dir}")
    if(DEFINED FETCHCONTENT_BASE_DIR AND NOT "${FETCHCONTENT_BASE_DIR}" STREQUAL "")
        list(APPEND _dse_dep_candidates "${FETCHCONTENT_BASE_DIR}/${dep_dir}")
    endif()
    if(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
        list(APPEND _dse_dep_candidates "$ENV{HOME}/.local/guik-deps/${dep_dir}")
    endif()
    if(DEFINED ENV{USERPROFILE} AND NOT "$ENV{USERPROFILE}" STREQUAL "")
        list(APPEND _dse_dep_candidates "$ENV{USERPROFILE}/.local/guik-deps/${dep_dir}")
    endif()
    foreach(_cand IN LISTS _dse_dep_candidates)
        if(EXISTS "${_cand}/CMakeLists.txt")
            set(FETCHCONTENT_SOURCE_DIR_${var_suffix} "${_cand}" CACHE PATH "" FORCE)
            return()
        endif()
    endforeach()
endfunction()

dse_reuse_cached_dep(RTMIDI rtmidi-src)
dse_reuse_cached_dep(CONCURRENTQUEUE concurrentqueue-src)
dse_reuse_cached_dep(VST3SDK vst3sdk-src)
dse_reuse_cached_dep(MINIZ miniz-src)

FetchContent_Declare(
    RtMidi
    GIT_REPOSITORY https://github.com/thestk/rtmidi.git
    GIT_TAG master
)
set(_dse_saved_req_link_opts "${CMAKE_REQUIRED_LINK_OPTIONS}")
if(WIN32)
    set(RTMIDI_API_WINMM ON CACHE BOOL "Enable WINMM API for RtMidi" FORCE)
elseif(APPLE)
    set(RTMIDI_API_CORE ON CACHE BOOL "Enable CoreMIDI API for RtMidi" FORCE)
elseif(UNIX)
    find_package(ALSA QUIET)
    if(ALSA_FOUND)
        set(RTMIDI_API_ALSA ON CACHE BOOL "Enable ALSA API for RtMidi" FORCE)
    endif()
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(jack QUIET jack)
        if(jack_FOUND)
            if(jack_LIBRARY_DIRS)
                list(APPEND CMAKE_LIBRARY_PATH ${jack_LIBRARY_DIRS})
                link_directories(${jack_LIBRARY_DIRS})
                foreach(_pw_jack_dir IN LISTS jack_LIBRARY_DIRS)
                    list(APPEND CMAKE_REQUIRED_LINK_OPTIONS "-L${_pw_jack_dir}")
                endforeach()
            endif()
            find_library(JACK_LIB jack HINTS ${jack_LIBRARY_DIRS})
            set(HAVE_JACK TRUE CACHE BOOL "Enable JACK availability for RtMidi" FORCE)
            set(RTMIDI_API_JACK ON CACHE BOOL "Enable JACK API for RtMidi" FORCE)
        endif()
        pkg_check_modules(PIPEWIRE QUIET IMPORTED_TARGET libpipewire-0.3)
    endif()
endif()
set(RTMIDI_BUILD_SHARED_LIBS ${DSE_BUILD_SHARED} CACHE BOOL "Build rtmidi as shared library" FORCE)
set(RTMIDI_BUILD_TESTING OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(RtMidi)
set(CMAKE_REQUIRED_LINK_OPTIONS "${_dse_saved_req_link_opts}")
if(UNIX AND NOT APPLE AND jack_FOUND AND jack_LIBRARY_DIRS AND TARGET rtmidi)
    target_link_directories(rtmidi PRIVATE ${jack_LIBRARY_DIRS})
    set_property(TARGET rtmidi APPEND PROPERTY BUILD_RPATH "${jack_LIBRARY_DIRS}")
    set_property(TARGET rtmidi APPEND PROPERTY INSTALL_RPATH "${jack_LIBRARY_DIRS}")
endif()

FetchContent_Declare(
    concurrentqueue
    GIT_REPOSITORY https://github.com/cameron314/concurrentqueue.git
    GIT_TAG master
)
FetchContent_MakeAvailable(concurrentqueue)

FetchContent_Declare(
    miniz
    GIT_REPOSITORY https://github.com/richgel999/miniz.git
    GIT_TAG master
)
set(_saved_miniz_shared ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS ${DSE_BUILD_SHARED} CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(miniz)
set(BUILD_SHARED_LIBS ${_saved_miniz_shared} CACHE BOOL "" FORCE)
set_target_properties(miniz PROPERTIES PREFIX "" OUTPUT_NAME "miniz")
if(DSE_BUILD_SHARED AND WIN32 AND MINGW)
    target_link_options(miniz PRIVATE -Wl,--export-all-symbols -Wl,--enable-auto-import)
endif()

# Vendored SQLite 3.49.1 amalgamation (src/thirdparty/sqlite3/sqlite3.c)
add_library(Sqlite3Lib STATIC
    src/thirdparty/sqlite3/sqlite3.c
    src/thirdparty/sqlite3/sqlite3.h
)
target_include_directories(Sqlite3Lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/thirdparty/sqlite3")
target_compile_definitions(Sqlite3Lib PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION=1)
set_target_properties(Sqlite3Lib PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(NOT MSVC)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -include exception")
endif()

# VST3 SDK
FetchContent_Declare(
    vst3sdk
    GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
    GIT_TAG        v3.7.12_build_20
    GIT_SHALLOW    ON
    GIT_PROGRESS   ON
    GIT_SUBMODULES_RECURSE ON
)
FetchContent_GetProperties(vst3sdk)
if(NOT vst3sdk_POPULATED)
    FetchContent_Populate(vst3sdk)
    if(WIN32 AND MINGW AND EXISTS "${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/utility/alignedalloc.h")
        file(READ "${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/utility/alignedalloc.h" _dse_aligned_alloc_h)
        if(NOT _dse_aligned_alloc_h MATCHES "defined\\(_WIN32\\)")
            string(REPLACE "#ifdef _MSC_VER" "#if defined(_MSC_VER) || defined(_WIN32)" _dse_aligned_alloc_h "${_dse_aligned_alloc_h}")
            string(REPLACE "#elif defined(_MSC_VER)" "#elif defined(_MSC_VER) || defined(_WIN32)" _dse_aligned_alloc_h "${_dse_aligned_alloc_h}")
            string(REPLACE "#if defined(_MSC_VER)" "#if defined(_MSC_VER) || defined(_WIN32)" _dse_aligned_alloc_h "${_dse_aligned_alloc_h}")
            file(WRITE "${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/utility/alignedalloc.h" "${_dse_aligned_alloc_h}")
        endif()
    endif()
    set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "Build Examples" FORCE)
    set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "Build VST3 Examples" FORCE)
    set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "Add VSTGUI" FORCE)
    set(SMTG_BUILD_TESTS OFF CACHE BOOL "Build Tests" FORCE)
    set(SMTG_BUILD_VST3_TESTS OFF CACHE BOOL "Build VST3 Tests" FORCE)
    set(SMTG_ADD_VST3_HOSTING_SAMPLES OFF CACHE BOOL "" FORCE)
    set(SMTG_ADD_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)
    set(SMTG_CREATE_BUNDLE_FOR_WINDOWS OFF CACHE BOOL "" FORCE)
    set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
    set(SMTG_CREATE_MODULE_INFO OFF CACHE BOOL "Handled per bundled plugin" FORCE)

    add_subdirectory(${vst3sdk_SOURCE_DIR} ${vst3sdk_BINARY_DIR} EXCLUDE_FROM_ALL)
endif()

set(VST3_SDK_ROOT ${vst3sdk_SOURCE_DIR})

if(WIN32)
    set(VST3_HOSTING_PLATFORM
        ${VST3_SDK_ROOT}/public.sdk/source/vst/hosting/module_win32.cpp
        ${VST3_SDK_ROOT}/public.sdk/source/common/threadchecker_win32.cpp)
elseif(APPLE)
    enable_language(OBJCXX)
    set(VST3_HOSTING_PLATFORM
        ${VST3_SDK_ROOT}/public.sdk/source/vst/hosting/module_mac.mm
        ${VST3_SDK_ROOT}/public.sdk/source/common/threadchecker_mac.mm
        src/audio/vst3_host_mac.mm)
    set_source_files_properties(${VST3_HOSTING_PLATFORM} PROPERTIES
        COMPILE_OPTIONS "-fobjc-arc"
    )
else()
    set(VST3_HOSTING_PLATFORM
        ${VST3_SDK_ROOT}/public.sdk/source/vst/hosting/module_linux.cpp
        ${VST3_SDK_ROOT}/public.sdk/source/common/threadchecker_linux.cpp)
endif()

# ---------------------------------------------------------------------------
# Embedded Locales (en-US.json + pt-BR.json -> compiled into dsCommon)
# ---------------------------------------------------------------------------
set(DSE_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")
set(DSE_EMBEDDED_LOC_HPP "${DSE_GENERATED_DIR}/dse_embedded_locales.hpp")
set(DSE_EMBEDDED_LOC_CPP "${DSE_GENERATED_DIR}/dse_embedded_locales.cpp")
add_custom_command(
    OUTPUT "${DSE_EMBEDDED_LOC_HPP}" "${DSE_EMBEDDED_LOC_CPP}"
    COMMAND "${CMAKE_COMMAND}"
        "-DLOCALES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/assets/locales"
        "-DOUT_DIR=${DSE_GENERATED_DIR}"
        "-DOUT_HPP=${DSE_EMBEDDED_LOC_HPP}"
        "-DOUT_CPP=${DSE_EMBEDDED_LOC_CPP}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_assets.cmake"
    DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/locales/en-US.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/locales/pt-BR.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_assets.cmake"
    COMMENT "Embedding en-US and pt-BR locale JSONs into dsCommon"
    VERBATIM
)

# ---------------------------------------------------------------------------
# Layer 0: dsCommon (Static helper lib: Uuid, Signal, Utf8, PlatformPaths, UndoStack, I18n, Md5)
# ---------------------------------------------------------------------------
add_library(dsCommon STATIC
    src/common/Uuid.h
    src/common/Uuid.cpp
    src/common/Signal.h
    src/common/Utf8.h
    src/common/Utf8.cpp
    src/common/PlatformPaths.h
    src/common/PlatformPaths.cpp
    src/common/UiDispatcher.h
    src/common/UndoStack.h
    src/common/UndoStack.cpp
    src/common/I18n.h
    src/common/I18n.cpp
    src/common/FxFaceplate.h
    src/common/DsColor.h
    src/common/Md5.h
    "${DSE_EMBEDDED_LOC_CPP}"
    "${DSE_EMBEDDED_LOC_HPP}"
)
target_include_directories(dsCommon PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${DSE_GENERATED_DIR}"
)
target_link_libraries(dsCommon PUBLIC nlohmann_json::nlohmann_json)
set_target_properties(dsCommon PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(WIN32)
    target_link_libraries(dsCommon PUBLIC shell32 ole32 advapi32)
endif()
if(NOT MSVC)
    target_compile_options(dsCommon PRIVATE -Wall -Wextra -Wpedantic -Wno-unused-parameter)
endif()

# ---------------------------------------------------------------------------
# Layer 1A: MiniaudioLib & FFTConvolverLib
# ---------------------------------------------------------------------------
add_library(MiniaudioLib ${DSE_LIB_TYPE}
    src/thirdparty/miniaudio/miniaudio.cpp
    src/thirdparty/miniaudio/miniaudio.h
)
target_include_directories(MiniaudioLib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/thirdparty/miniaudio")
if(DSE_BUILD_SHARED AND WIN32 AND MINGW)
    target_link_options(MiniaudioLib PRIVATE -Wl,--export-all-symbols -Wl,--enable-auto-import)
endif()

add_library(FFTConvolverLib ${DSE_LIB_TYPE}
    src/thirdparty/FFTConvolver/FFTConvolver.cpp
    src/thirdparty/FFTConvolver/TwoStageFFTConvolver.cpp
    src/thirdparty/FFTConvolver/Utilities.cpp
    src/thirdparty/FFTConvolver/AudioFFT.cpp
)
target_include_directories(FFTConvolverLib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/thirdparty/FFTConvolver")
if(DSE_BUILD_SHARED AND WIN32 AND MINGW)
    target_link_options(FFTConvolverLib PRIVATE -Wl,--export-all-symbols -Wl,--enable-auto-import)
endif()

# ---------------------------------------------------------------------------
# Layer 1B: Vst3HostLib (100% Qt-Free C++20 VST3 Hosting)
# ---------------------------------------------------------------------------
add_library(Vst3HostLib ${DSE_LIB_TYPE}
    src/audio/Vst3HostExport.h
    src/audio/Vst3Host.h
    src/audio/Vst3Host.cpp
    ${VST3_SDK_ROOT}/public.sdk/source/vst/hosting/module.cpp
    ${VST3_HOSTING_PLATFORM}
    ${VST3_SDK_ROOT}/public.sdk/source/vst/hosting/hostclasses.cpp
    ${VST3_SDK_ROOT}/public.sdk/source/vst/hosting/plugprovider.cpp
    ${VST3_SDK_ROOT}/public.sdk/source/vst/hosting/pluginterfacesupport.cpp
    ${VST3_SDK_ROOT}/public.sdk/source/vst/hosting/connectionproxy.cpp
    ${VST3_SDK_ROOT}/pluginterfaces/base/funknown.cpp
    ${VST3_SDK_ROOT}/pluginterfaces/base/ustring.cpp
    ${VST3_SDK_ROOT}/pluginterfaces/base/coreiids.cpp
    ${VST3_SDK_ROOT}/base/source/baseiids.cpp
    ${VST3_SDK_ROOT}/base/source/fstring.cpp
    ${VST3_SDK_ROOT}/base/source/fobject.cpp
    ${VST3_SDK_ROOT}/base/thread/source/flock.cpp
    ${VST3_SDK_ROOT}/base/source/updatehandler.cpp
    ${VST3_SDK_ROOT}/public.sdk/source/vst/utility/stringconvert.cpp
    ${VST3_SDK_ROOT}/public.sdk/source/common/commonstringconvert.cpp
    ${VST3_SDK_ROOT}/public.sdk/source/vst/vstinitiids.cpp
    ${VST3_SDK_ROOT}/public.sdk/source/common/commoniids.cpp
)
target_include_directories(Vst3HostLib PUBLIC "${VST3_SDK_ROOT}")
target_compile_definitions(Vst3HostLib PRIVATE RELEASE NDEBUG VST3HOST_BUILD)
target_link_libraries(Vst3HostLib PUBLIC dsCommon)
target_link_libraries(Vst3HostLib PRIVATE pluginterfaces base ${CMAKE_DL_LIBS})
if(APPLE)
    target_link_libraries(Vst3HostLib PRIVATE "-framework Cocoa" "-framework CoreFoundation" "-framework Foundation")
elseif(UNIX)
    find_package(X11 QUIET)
    if(X11_FOUND)
        target_compile_definitions(Vst3HostLib PRIVATE DSE_HAS_X11=1)
        target_link_libraries(Vst3HostLib PRIVATE X11::X11)
    endif()
endif()
if(DSE_BUILD_SHARED AND WIN32 AND MINGW)
    target_link_options(Vst3HostLib PRIVATE -Wl,--export-all-symbols -Wl,--enable-auto-import)
endif()
if(NOT MSVC)
    target_compile_options(Vst3HostLib PRIVATE -Wno-pragma-pack)
endif()

# ---------------------------------------------------------------------------
# Layer 1C: AudioEngineLib (Real-Time Audio & MIDI + Lock-Free guik::realtime_sync)
# ---------------------------------------------------------------------------
add_library(AudioEngineLib ${DSE_LIB_TYPE}
    src/audio/AudioEngineExport.h
    src/audio/AudioMessage.h
    src/audio/AudioState.h
    src/audio/AudioEngine.h
    src/audio/AudioEngine.cpp
    src/audio/MidiEngine.h
    src/audio/MidiEngine.cpp
    src/audio/dsp/AdsrEnvelope.h
    src/audio/dsp/AdsrEnvelope.cpp
    src/audio/dsp/LfoOscillator.h
    src/audio/dsp/LfoOscillator.cpp
    src/audio/dsp/Oscillator.h
    src/audio/dsp/Oscillator.cpp
    src/audio/dsp/StateVariableFilter.h
    src/audio/dsp/StateVariableFilter.cpp
    src/audio/dsp/VoiceProcessor.h
    src/audio/dsp/VoiceProcessor.cpp
)
target_compile_definitions(AudioEngineLib PRIVATE AUDIOENGINE_BUILD)
target_include_directories(AudioEngineLib PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${concurrentqueue_SOURCE_DIR}"
)
target_link_libraries(AudioEngineLib PUBLIC
    dsCommon
    MiniaudioLib
    FFTConvolverLib
    rtmidi
    concurrentqueue
    Vst3HostLib
    guik::realtime_sync
)
if(WIN32)
    target_link_libraries(AudioEngineLib PUBLIC winmm)
elseif(UNIX AND NOT APPLE AND PIPEWIRE_FOUND)
    target_sources(AudioEngineLib PRIVATE
        src/audio/PipeWireMidiBackend.h
        src/audio/PipeWireMidiBackend.cpp
    )
    target_compile_definitions(AudioEngineLib PRIVATE DSE_HAS_PIPEWIRE=1)
    target_link_libraries(AudioEngineLib PRIVATE PkgConfig::PIPEWIRE)
endif()
dse_configure_library(AudioEngineLib)

# ---------------------------------------------------------------------------
# Layer 2: CoreLib (Domain Models, Serializers, SQLite3, Undo Commands, Controllers)
# ---------------------------------------------------------------------------
add_library(CoreLib ${DSE_LIB_TYPE}
    src/core/CoreLibExport.h
    src/core/models/SequenceStructures.h
    src/core/models/GraphStructures.h
    src/core/models/UiComponents.h
    src/core/models/ProjectStates.h
    src/core/models/ProjectStates.cpp
    src/core/models/AudioNodes.h
    src/core/models/nodes/AudioNodeBase.h
    src/core/models/nodes/Modulators.h
    src/core/models/nodes/ZoneNode.h
    src/core/models/nodes/BusNode.h
    src/core/models/nodes/FxNodes.h
    src/core/models/nodes/SampleGroupNode.h
    src/core/models/nodes/MasterOutputNode.h
    src/core/models/nodes/SubgraphNode.h
    src/core/models/nodes/ModulatorNodes.h
    src/core/GraphCompiler.h
    src/core/GraphCompiler.cpp
    src/core/ProjectManager.h
    src/core/ProjectManager.cpp
    src/core/ProjectSerializer.h
    src/core/ProjectSerializer.cpp
    src/core/serializers/AudioStateSerializer.h
    src/core/serializers/AudioStateSerializer.cpp
    src/core/serializers/UiStateSerializer.h
    src/core/serializers/UiStateSerializer.cpp
    src/core/serializers/GraphSerializer.h
    src/core/serializers/GraphSerializer.cpp
    src/core/AppSettings.h
    src/core/AppSettings.cpp
    src/core/PresetManager.h
    src/core/PresetManager.cpp
    src/core/factories/NodeFactory.h
    src/core/factories/NodeFactory.cpp
    src/core/factories/UiComponentFactory.h
    src/core/factories/UiComponentFactory.cpp
    src/core/AutoMapper.h
    src/core/AutoMapper.cpp
    src/core/DsDom.h
    src/core/DsDom.cpp
    src/core/MixerTopology.h
    src/core/MixerTopology.cpp
    src/core/AudioGraphBuilder.h
    src/core/AudioGraphBuilder.cpp
    src/core/VstPluginManager.h
    src/core/VstPluginManager.cpp
    src/core/DatabaseManager.h
    src/core/DatabaseManager.cpp
    src/core/AudioAnalyzer.h
    src/core/AudioAnalyzer.cpp
    src/core/PlaybackSequencer.h
    src/core/PlaybackSequencer.cpp
    src/core/LivePreviewEngine.h
    src/core/LivePreviewEngine.cpp
    src/core/ApplicationController.h
    src/core/ApplicationController.cpp
    src/core/InitWorker.h
    src/core/InitWorker.cpp
    src/commands/AddNodeCommand.h
    src/commands/AddNodeCommand.cpp
    src/commands/MoveNodeCommand.h
    src/commands/MoveNodeCommand.cpp
    src/commands/ModifyPropertyCommand.h
    src/commands/ModifyPropertyCommand.cpp
    src/commands/ModifyZonePropertyCommand.h
    src/commands/RemoveNodeCommand.h
    src/commands/RemoveNodeCommand.cpp
    src/commands/ConnectionCommands.h
    src/commands/ConnectionCommands.cpp
    src/commands/UiCommands.h
    src/commands/UiCommands.cpp
    src/commands/ZoneCommands.h
    src/commands/ZoneCommands.cpp
)
target_compile_definitions(CoreLib PRIVATE CORELIB_BUILD)
target_include_directories(CoreLib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(CoreLib PUBLIC
    dsCommon
    AudioEngineLib
    Sqlite3Lib
)
dse_configure_library(CoreLib)

# ---------------------------------------------------------------------------
# Layer 3: TranspilersLib (.dspreset XML, .sfz, FLAC Encoder, .dslibrary/.dsbundle Exporter)
# ---------------------------------------------------------------------------
add_library(TranspilersLib ${DSE_LIB_TYPE}
    src/transpilers/TranspilersLibExport.h
    src/transpilers/ITranspiler.h
    src/transpilers/DecentSamplerTranspiler.h
    src/transpilers/DecentSamplerTranspiler.cpp
    src/transpilers/ds/DsGroupBuilder.h
    src/transpilers/ds/DsGroupBuilder.cpp
    src/transpilers/ds/DsEffectBuilder.h
    src/transpilers/ds/DsEffectBuilder.cpp
    src/transpilers/ds/DsUiBuilder.h
    src/transpilers/ds/DsUiBuilder.cpp
    src/transpilers/SfzTranspiler.h
    src/transpilers/SfzTranspiler.cpp
    src/importers/DsPresetImporter.h
    src/importers/DsPresetImporter.cpp
    src/export/FlacEncoder.h
    src/export/FlacEncoder.cpp
    src/export/BundleExporter.h
    src/export/BundleExporter.cpp
    src/export/ExportWorker.h
    src/export/ExportWorker.cpp
)
target_compile_definitions(TranspilersLib PRIVATE TRANSPILERSLIB_BUILD)
target_include_directories(TranspilersLib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(TranspilersLib PUBLIC
    CoreLib
    MiniaudioLib
    miniz
)
dse_configure_library(TranspilersLib)

# ---------------------------------------------------------------------------
# Layer 4: AppUiLib (100% Pure Gauderio UI Kit Composition — Zero Hardcoded Colors!)
# ---------------------------------------------------------------------------
add_library(AppUiLib ${DSE_LIB_TYPE}
    src/ui/AppUiLibExport.h
    src/ui/GuikUiDispatcher.h
    src/ui/SelectionState.h
    src/ui/MainWindow.h
    src/ui/MainWindow.cpp
    src/ui/views/LibraryWorkspaceView.h
    src/ui/views/LibraryWorkspaceView.cpp
    src/ui/views/SamplingWorkspaceView.h
    src/ui/views/SamplingWorkspaceView.cpp
    src/ui/views/SampleEditorPanelView.h
    src/ui/views/SampleEditorPanelView.cpp
    src/ui/views/GroupSettingsPanelView.h
    src/ui/views/GroupSettingsPanelView.cpp
    src/ui/views/MixerPanelView.h
    src/ui/views/MixerPanelView.cpp
    src/ui/views/ModulatorsPanelView.h
    src/ui/views/ModulatorsPanelView.cpp
    src/ui/views/NodeMapWorkspaceView.h
    src/ui/views/NodeMapWorkspaceView.cpp
    src/ui/ds_designer/DsNativeCanvas.h
    src/ui/ds_designer/DsNativeCanvas.cpp
    src/ui/views/UiDesignerWorkspaceView.h
    src/ui/views/UiDesignerWorkspaceView.cpp
    src/ui/views/CodeWorkspaceView.h
    src/ui/views/CodeWorkspaceView.cpp
    src/ui/views/PropertiesInspectorView.h
    src/ui/views/PropertiesInspectorView.cpp
    src/ui/views/DialogsView.h
    src/ui/views/DialogsView.cpp
)
set(DSE_GITHUB_OWNER "huilianpatrikseidel")
set(DSE_GITHUB_REPO  "decent-sampler-editor")
set(DSE_APP_ID       "io.github.huilianpatrikseidel.DecentSamplerEditor")
set(DSE_UPDATE_MANIFEST_URL "https://github.com/${DSE_GITHUB_OWNER}/${DSE_GITHUB_REPO}/releases/latest/download/latest.json")

target_compile_definitions(AppUiLib PRIVATE
    APPUILIB_BUILD
    DSE_APP_ID="${DSE_APP_ID}"
    DSE_UPDATE_MANIFEST_URL="${DSE_UPDATE_MANIFEST_URL}"
)
target_include_directories(AppUiLib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(AppUiLib PUBLIC
    CoreLib
    TranspilersLib
    MiniaudioLib
    guik::widgets_std
    guik::widgets_music
    guik::platform_extras
    guik::render_sdf
)
target_link_libraries(AppUiLib PRIVATE dse_version)
dse_configure_library(AppUiLib)

# ---------------------------------------------------------------------------
# Layer 5: DecentSamplerEditor Executable
# ---------------------------------------------------------------------------
set(DSE_EXE_SOURCES src/main.cpp)
add_executable(DecentSamplerEditor ${DSE_EXE_SOURCES})
guik_add_win32_version_resource(DecentSamplerEditor
    PRODUCT_NAME "Decent Sampler Editor"
    DESCRIPTION "Decent Sampler Editor"
    ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/app-icon.ico"
    VERSION_BUILD "AUTO"
)
target_link_libraries(DecentSamplerEditor PRIVATE AppUiLib)
if(WIN32)
    target_link_libraries(DecentSamplerEditor PRIVATE shell32)
    if(MSVC)
        target_link_options(DecentSamplerEditor PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
    else()
        target_link_options(DecentSamplerEditor PRIVATE -mwindows $<$<CONFIG:Release>:-Wl,--gc-sections -s>)
    endif()
endif()

# ---------------------------------------------------------------------------
# Bundled VST3 Plugins (13 plugins — Windows, Linux & macOS)
# ---------------------------------------------------------------------------
if(DSE_BUILD_BUNDLED_PLUGINS)
    add_subdirectory(plugins)
endif()

# ---------------------------------------------------------------------------
# Clean DLL output naming (Miniaudio, FFTConvolver, Vst3Host, dsAudioEngine, dsCore, dsTranspilers, dsAppUi)
# ---------------------------------------------------------------------------
set_target_properties(MiniaudioLib PROPERTIES PREFIX "" OUTPUT_NAME "Miniaudio")
set_target_properties(FFTConvolverLib PROPERTIES PREFIX "" OUTPUT_NAME "FFTConvolver")
set_target_properties(Vst3HostLib PROPERTIES PREFIX "" OUTPUT_NAME "Vst3Host")
set_target_properties(AudioEngineLib PROPERTIES PREFIX "" OUTPUT_NAME "dsAudioEngine")
set_target_properties(CoreLib PROPERTIES PREFIX "" OUTPUT_NAME "dsCore")
set_target_properties(TranspilersLib PROPERTIES PREFIX "" OUTPUT_NAME "dsTranspilers")
set_target_properties(AppUiLib PROPERTIES PREFIX "" OUTPUT_NAME "dsAppUi")

guik_add_win32_version_resource(MiniaudioLib
    PRODUCT_NAME "Miniaudio"
    DESCRIPTION "Cross-Platform Audio Playback & Capture Library"
    COMPANY "David Reid"
    COPYRIGHT "Copyright (C) David Reid"
    COMMENTS "Licensed under MIT-0 / Public Domain"
)
guik_add_win32_version_resource(FFTConvolverLib
    PRODUCT_NAME "FFTConvolver"
    DESCRIPTION "Partitioned Convolution DSP Library"
    COMPANY "HiFi-LoFi"
    COPYRIGHT "Copyright (C) 2017 HiFi-LoFi"
    COMMENTS "Licensed under MIT"
)
guik_add_win32_version_resource(Vst3HostLib
    PRODUCT_NAME "Decent Sampler Editor"
    DESCRIPTION "VST3 Plugin Host"
    VERSION_BUILD "AUTO"
)
guik_add_win32_version_resource(AudioEngineLib
    PRODUCT_NAME "Decent Sampler Editor"
    DESCRIPTION "Real-Time Audio & MIDI Engine"
    VERSION_BUILD "AUTO"
)
guik_add_win32_version_resource(CoreLib
    PRODUCT_NAME "Decent Sampler Editor"
    DESCRIPTION "Core Instrument Model"
    VERSION_BUILD "AUTO"
)
guik_add_win32_version_resource(TranspilersLib
    PRODUCT_NAME "Decent Sampler Editor"
    DESCRIPTION "Preset & SFZ Transpilers"
    VERSION_BUILD "AUTO"
)
guik_add_win32_version_resource(AppUiLib
    PRODUCT_NAME "Decent Sampler Editor"
    DESCRIPTION "Application Views & UI Designer"
    VERSION_BUILD "AUTO"
)

# ---------------------------------------------------------------------------
# Install / Release Bundle Staging (Windows Deploy/ + Linux FHS/Flatpak + macOS)
# ---------------------------------------------------------------------------
if(UNIX AND NOT APPLE)
    include(GNUInstallDirs)
    set(DSE_INSTALL_BIN_DIR "${CMAKE_INSTALL_BINDIR}")
    set(DSE_INSTALL_LIB_DIR "${CMAKE_INSTALL_LIBDIR}")
    set_target_properties(DecentSamplerEditor PROPERTIES
        INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}"
    )
else()
    set(CMAKE_INSTALL_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/Deploy" CACHE PATH "Install prefix" FORCE)
    set(DSE_INSTALL_BIN_DIR ".")
    set(DSE_INSTALL_LIB_DIR ".")
endif()

install(TARGETS DecentSamplerEditor RUNTIME DESTINATION "${DSE_INSTALL_BIN_DIR}")
if(DSE_BUILD_SHARED)
    foreach(_dse_lib IN ITEMS MiniaudioLib FFTConvolverLib Vst3HostLib AudioEngineLib CoreLib TranspilersLib AppUiLib)
        if(UNIX AND NOT APPLE)
            set_target_properties(${_dse_lib} PROPERTIES INSTALL_RPATH "$ORIGIN")
        endif()
    endforeach()
    install(TARGETS
        MiniaudioLib
        FFTConvolverLib
        Vst3HostLib
        AudioEngineLib
        CoreLib
        TranspilersLib
        AppUiLib
        RUNTIME DESTINATION "${DSE_INSTALL_BIN_DIR}"
        LIBRARY DESTINATION "${DSE_INSTALL_LIB_DIR}"
    )
    if(TARGET miniz)
        install(FILES "$<TARGET_FILE:miniz>" DESTINATION "${DSE_INSTALL_LIB_DIR}")
    endif()
    if(TARGET rtmidi)
        install(FILES "$<TARGET_FILE:rtmidi>" DESTINATION "${DSE_INSTALL_LIB_DIR}")
    endif()
    install(TARGETS
        guik_core
        guik_render_sdf
        guik_platform_extras
        guik_widgets_std
        guik_widgets_music
        RUNTIME DESTINATION "${DSE_INSTALL_BIN_DIR}"
        LIBRARY DESTINATION "${DSE_INSTALL_LIB_DIR}"
    )
    if(TARGET guik_yoga)
        install(TARGETS guik_yoga RUNTIME DESTINATION "${DSE_INSTALL_BIN_DIR}" LIBRARY DESTINATION "${DSE_INSTALL_LIB_DIR}")
    endif()
    if(TARGET SDL3-shared)
        install(TARGETS SDL3-shared RUNTIME DESTINATION "${DSE_INSTALL_BIN_DIR}" LIBRARY DESTINATION "${DSE_INSTALL_LIB_DIR}")
    endif()
    if(TARGET freetype)
        install(TARGETS freetype RUNTIME DESTINATION "${DSE_INSTALL_BIN_DIR}" LIBRARY DESTINATION "${DSE_INSTALL_LIB_DIR}")
    endif()
    if(TARGET harfbuzz)
        install(TARGETS harfbuzz RUNTIME DESTINATION "${DSE_INSTALL_BIN_DIR}" LIBRARY DESTINATION "${DSE_INSTALL_LIB_DIR}")
    endif()
    if(WIN32 AND MINGW)
        get_filename_component(DSE_COMPILER_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
        foreach(rt_dll IN ITEMS libc++.dll libunwind.dll libwinpthread-1.dll)
            if(EXISTS "${DSE_COMPILER_BIN_DIR}/${rt_dll}")
                install(FILES "${DSE_COMPILER_BIN_DIR}/${rt_dll}" DESTINATION ".")
            endif()
        endforeach()
    endif()
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
    if(UNIX AND NOT APPLE)
        install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" DESTINATION "${CMAKE_INSTALL_DOCDIR}")
    else()
        install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" DESTINATION ".")
    endif()
endif()
if(UNIX AND NOT APPLE)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/flatpak/io.github.huilianpatrikseidel.DecentSamplerEditor.desktop"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/applications")
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/flatpak/io.github.huilianpatrikseidel.DecentSamplerEditor.metainfo.xml"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/metainfo")
endif()

# ---------------------------------------------------------------------------
# Tests (Catch2 v3)
# ---------------------------------------------------------------------------
if(DSE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
