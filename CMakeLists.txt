cmake_minimum_required(VERSION 3.20)

# Use static CRT on MSVC so the DLL and tools have zero external runtime dependencies.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(LUAW_VERSION "2.0.0" CACHE STRING "Semantic version (X.Y.Z) embedded into Win32 VERSIONINFO")
project(luaw-mistral-voice VERSION "${LUAW_VERSION}" LANGUAGES CXX)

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
    src/core/steam_locator.cpp
    src/core/dll_inspector.cpp
    src/dll/pocket_voice.cpp
)

target_include_directories(luaw_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

target_link_libraries(luaw_core PUBLIC
    winhttp
    advapi32
    version
    bcrypt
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

# Companion App HTTP library (reusable in unit/integration tests)
add_library(luaw_companion_lib STATIC
    src/companion/api_routes.cpp
)

target_link_libraries(luaw_companion_lib PUBLIC
    luaw_core
    ws2_32
)

target_compile_definitions(luaw_companion_lib PUBLIC
    _WIN32_WINNT=0x0A00
)

# Suppress benign warnings from vendored third_party/httplib.h
if(MSVC)
    target_compile_options(luaw_companion_lib PRIVATE /external:I ${CMAKE_CURRENT_SOURCE_DIR}/third_party /external:W0)
endif()

# Embed web_assets/index.html into a generated header (byte array, avoids MSVC C2026 limit)
set(EMBEDDED_INDEX_HPP "${CMAKE_CURRENT_BINARY_DIR}/embedded_index.hpp")
add_custom_command(
    OUTPUT "${EMBEDDED_INDEX_HPP}"
    COMMAND ${CMAKE_COMMAND}
        -DINPUT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/src/companion/web_assets/index.html
        -DOUTPUT_FILE=${EMBEDDED_INDEX_HPP}
        -DSYMBOL_NAME=kEmbeddedIndexHtml
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_html.cmake
    DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/src/companion/web_assets/index.html
        ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_html.cmake
    COMMENT "Embedding Companion App web UI"
)

configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/companion/companion.rc.in
    ${CMAKE_CURRENT_BINARY_DIR}/companion.rc
    @ONLY
)

add_executable(luaw-mistral-voice WIN32
    src/companion/main.cpp
    ${EMBEDDED_INDEX_HPP}
    ${CMAKE_CURRENT_BINARY_DIR}/companion.rc
)

target_include_directories(luaw-mistral-voice PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}
)

target_link_libraries(luaw-mistral-voice PRIVATE
    luaw_companion_lib
    shell32
)

if(MSVC)
    target_link_options(luaw-mistral-voice PRIVATE /MANIFEST:NO)
elseif(MINGW)
    target_link_options(luaw-mistral-voice PRIVATE -static -static-libgcc -static-libstdc++ -municode)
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

    # Tiny dummy DLLs with real Win32 VERSIONINFO resources for DLL inspector tests
    add_library(fixture_original_v1 SHARED
        tests/fixtures/dummy_dll.cpp
        tests/fixtures/original_v1.rc
    )
    add_library(fixture_original_v2 SHARED
        tests/fixtures/dummy_dll.cpp
        tests/fixtures/original_v2.rc
    )
    add_library(fixture_mod_v200 SHARED
        tests/fixtures/dummy_dll.cpp
        tests/fixtures/mod_v200.rc
    )
    add_library(fixture_mod_v210 SHARED
        tests/fixtures/dummy_dll.cpp
        tests/fixtures/mod_v210.rc
    )

    add_executable(test_companion
        tests/test_companion.cpp
    )
    target_link_libraries(test_companion PRIVATE luaw_companion_lib)
    if(MSVC)
        target_compile_options(test_companion PRIVATE /external:I ${CMAKE_CURRENT_SOURCE_DIR}/third_party /external:W0)
    endif()
    if(MINGW)
        target_link_options(test_companion PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
    target_compile_definitions(test_companion PRIVATE
        FIXTURE_ORIGINAL_V1="$<TARGET_FILE:fixture_original_v1>"
        FIXTURE_ORIGINAL_V2="$<TARGET_FILE:fixture_original_v2>"
        FIXTURE_MOD_V200="$<TARGET_FILE:fixture_mod_v200>"
        FIXTURE_MOD_V210="$<TARGET_FILE:fixture_mod_v210>"
        COMPANION_INDEX_HTML_PATH="${CMAKE_CURRENT_SOURCE_DIR}/src/companion/web_assets/index.html"
    )
    add_dependencies(test_companion
        fixture_original_v1
        fixture_original_v2
        fixture_mod_v200
        fixture_mod_v210
    )
    add_test(NAME test_companion COMMAND test_companion)
endif()
