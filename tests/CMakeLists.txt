include(FetchContent)

# Catch2 is test-only: always build statically so no test DLL ships in Deploy/
set(_saved_shared ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    Catch2
    URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.16.1.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(Catch2)
set(BUILD_SHARED_LIBS ${_saved_shared} CACHE BOOL "" FORCE)

add_executable(DecentSamplerEditorTests
    main_test.cpp
    node_graph_tests.cpp
)

set_target_properties(DecentSamplerEditorTests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

target_link_libraries(DecentSamplerEditorTests PRIVATE
    AppUiLib
    TranspilersLib
    CoreLib
    AudioEngineLib
    Vst3HostLib
    dsCommon
    Catch2::Catch2WithMain
)

if(NOT MSVC)
    target_compile_options(DecentSamplerEditorTests PRIVATE -Wall -Wextra -Wpedantic -Wno-unused-parameter)
endif()
target_compile_definitions(DecentSamplerEditorTests PRIVATE DSE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

add_test(NAME DecentSamplerEditorTests COMMAND DecentSamplerEditorTests)
add_test(NAME DecentSamplerEditorTests_UI_WCAG COMMAND DecentSamplerEditorTests "[ui]")

add_subdirectory(e2e)
