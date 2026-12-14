cmake_minimum_required(VERSION 3.15)

project(SamplerEditorPlugins VERSION 1.0.0)

# Disable the automatic symlink creation which requires Admin rights on Windows
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "Disable plugin symlink" FORCE)

# Shared Gauderio UI Kit (guik) VST3 Plugin View Adapter — 100% VSTGUI-Free!
add_library(SamplerPluginUi STATIC
    common/GuikVst3PlugView.h
    common/GuikVst3PlugView.cpp
    common/GuikEqualizerView.h
    common/GuikEqualizerView.cpp
)
target_include_directories(SamplerPluginUi PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/common"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src"
)
target_link_libraries(SamplerPluginUi PUBLIC
    sdk
    sdk_common
    base
    guik::widgets_music
    guik::platform_extras
    guik::render_sdf
)
set_target_properties(SamplerPluginUi PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)
if(MSVC)
    target_compile_options(SamplerPluginUi PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(SamplerPluginUi PRIVATE -Wall -Wextra -Wpedantic -Wno-unused-parameter)
endif()

function(add_sampler_plugin PLUGIN_NAME SOURCE_FILES)
    set(SMTG_CREATE_PLUGIN_LINK OFF)
    # Emit clean bundle structure directly into ${CMAKE_BINARY_DIR}/VST3/<Plugin>.vst3
    # and handle moduleinfo generation explicitly below once final output paths are set.
    set(SMTG_CREATE_MODULE_INFO OFF)

    smtg_add_vst3plugin(${PLUGIN_NAME}
        ${SOURCE_FILES}
    )

    set_target_properties(${PLUGIN_NAME} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )

    target_link_libraries(${PLUGIN_NAME} PRIVATE
        SamplerPluginUi
        sdk
        sdk_common
        base
    )

    if(WIN32)
        set_target_properties(${PLUGIN_NAME} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/VST3"
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/VST3"
            WINDOWS_EXPORT_ALL_SYMBOLS ON
        )
        target_link_libraries(${PLUGIN_NAME} PRIVATE shlwapi)
        # MinGW linker drops dllmain.cpp from libsdk.a unless linked directly into the plugin target.
        target_sources(${PLUGIN_NAME} PRIVATE
            "${VST3_SDK_ROOT}/public.sdk/source/main/dllmain.cpp"
        )
        if(COMMAND guik_add_win32_version_resource)
            guik_add_win32_version_resource(${PLUGIN_NAME}
                PRODUCT_NAME "Decent Sampler Editor"
                DESCRIPTION "Decent Sampler Editor - ${PLUGIN_NAME} VST3 Effect Plugin"
                ORIGINAL_FILENAME "${PLUGIN_NAME}.vst3"
                INTERNAL_NAME "${PLUGIN_NAME}.vst3"
                VERSION_BUILD "${BUILD_NUMBER}"
            )
        endif()
        install(TARGETS ${PLUGIN_NAME}
            RUNTIME DESTINATION "VST3"
            LIBRARY DESTINATION "VST3"
        )
    elseif(APPLE)
        set(_plugin_bundle_dir "${CMAKE_BINARY_DIR}/VST3/${PLUGIN_NAME}.vst3")
        set_target_properties(${PLUGIN_NAME} PROPERTIES
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/VST3"
            SMTG_PLUGIN_PACKAGE_PATH "${_plugin_bundle_dir}"
            BUILD_RPATH "@loader_path/../../../.."
            INSTALL_RPATH "@loader_path/../../../.."
            BUILD_WITH_INSTALL_RPATH OFF
        )
        # Archive linkers drop macmain.cpp from libsdk.a unless linked directly into each plugin target.
        target_sources(${PLUGIN_NAME} PRIVATE
            "${VST3_SDK_ROOT}/public.sdk/source/main/macmain.cpp"
        )
        if(TARGET moduleinfotool)
            add_dependencies(${PLUGIN_NAME} moduleinfotool)
            add_custom_command(TARGET ${PLUGIN_NAME} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${_plugin_bundle_dir}/Contents/Resources"
                COMMAND $<TARGET_FILE:moduleinfotool> -create -version "${PROJECT_VERSION}"
                    -path "${_plugin_bundle_dir}"
                    -output "${_plugin_bundle_dir}/Contents/Resources/moduleinfo.json"
                COMMAND codesign --force --sign - "${_plugin_bundle_dir}"
            )
        endif()
        install(DIRECTORY "${_plugin_bundle_dir}" DESTINATION "VST3" USE_SOURCE_PERMISSIONS)
    else()
        smtg_get_linux_architecture_name()
        set(_plugin_bundle_dir "${CMAKE_BINARY_DIR}/VST3/${PLUGIN_NAME}.vst3")
        set(_plugin_so_dir "${_plugin_bundle_dir}/Contents/${LINUX_ARCHITECTURE_NAME}")
        set_target_properties(${PLUGIN_NAME} PROPERTIES
            PREFIX ""
            LIBRARY_OUTPUT_DIRECTORY "${_plugin_so_dir}"
            SMTG_PLUGIN_PACKAGE_PATH "${_plugin_bundle_dir}"
            BUILD_RPATH "$ORIGIN:$ORIGIN/../../../.."
            INSTALL_RPATH "$ORIGIN:$ORIGIN/../../../.."
        )
        # ELF linker drops linuxmain.cpp from libsdk.a unless linked directly into each plugin target.
        target_sources(${PLUGIN_NAME} PRIVATE
            "${VST3_SDK_ROOT}/public.sdk/source/main/linuxmain.cpp"
        )
        if(TARGET moduleinfotool)
            add_dependencies(${PLUGIN_NAME} moduleinfotool)
            add_custom_command(TARGET ${PLUGIN_NAME} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${_plugin_bundle_dir}/Contents/Resources"
                COMMAND $<TARGET_FILE:moduleinfotool> -create -version "${PROJECT_VERSION}"
                    -path "${_plugin_bundle_dir}"
                    -output "${_plugin_bundle_dir}/Contents/Resources/moduleinfo.json"
            )
        endif()
        install(DIRECTORY "${_plugin_bundle_dir}" DESTINATION "VST3" USE_SOURCE_PERMISSIONS)
    endif()
endfunction()

add_subdirectory(src/Chorus)
add_subdirectory(src/Compressor)
add_subdirectory(src/Delay)
add_subdirectory(src/Equalizer)
add_subdirectory(src/Filter)
add_subdirectory(src/Reverb)
add_subdirectory(src/WaveShaper)
add_subdirectory(src/Gain)
add_subdirectory(src/Phaser)
add_subdirectory(src/PitchShifter)
add_subdirectory(src/WaveFolder)
add_subdirectory(src/StereoSimulator)
add_subdirectory(src/BitCrusher)
