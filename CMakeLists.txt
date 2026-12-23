cmake_minimum_required(VERSION 3.20)

# Use static CRT on MSVC so the DLL and tools have zero external runtime dependencies.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(luaw-mistral-voice VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)

add_library(luaw_core STATIC
    src/core/config.cpp
    src/core/credentials.cpp
    src/core/voice_router.cpp
    src/core/text_pipeline.cpp
    src/core/disk_cache.cpp
    src/core/tts_transport.cpp
    src/dll/pocket_voice.cpp
)

target_include_directories(luaw_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

target_link_libraries(luaw_core PUBLIC
    winhttp
    advapi32
)

if(MSVC)
    target_compile_options(luaw_core PUBLIC /W4 /utf-8 /EHsc)
else()
    target_compile_options(luaw_core PUBLIC -Wall -Wextra)
endif()

configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dll/luaw_voice.rc.in
    ${CMAKE_CURRENT_BINARY_DIR}/luaw_voice.rc
    @ONLY
)

add_library(luaw_voice SHARED
    src/dll/gdextension_entry.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/luaw_voice.rc
)

target_link_libraries(luaw_voice PRIVATE luaw_core)

set_target_properties(luaw_voice PROPERTIES
    PREFIX ""
    OUTPUT_NAME "libluawvoice.windows.template_release.x86_64"
)

if(MINGW)
    target_link_options(luaw_voice PRIVATE -static -static-libgcc -static-libstdc++)
endif()

if(BUILD_TESTING)
    add_executable(test_pocket_voice
        tests/test_pocket_voice.cpp
    )
    target_link_libraries(test_pocket_voice PRIVATE luaw_core)
    if(MINGW)
        target_link_options(test_pocket_voice PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
    add_test(NAME test_pocket_voice COMMAND test_pocket_voice)
endif()
