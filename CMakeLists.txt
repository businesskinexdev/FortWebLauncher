cmake_minimum_required(VERSION 3.20)
project(FortWebLauncher LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# download Microsoft.Web.WebView2 NuGet package directly (used only by --client and --sync)
set(WEBVIEW2_VERSION "1.0.4443.33")
set(WEBVIEW2_DIR "${CMAKE_BINARY_DIR}/webview2")
set(WEBVIEW2_NUPKG "${WEBVIEW2_DIR}/webview2.nupkg")

if(NOT EXISTS "${WEBVIEW2_DIR}/build/native/include/WebView2.h")
    file(MAKE_DIRECTORY "${WEBVIEW2_DIR}")
    message(STATUS "Downloading Microsoft.Web.WebView2 ${WEBVIEW2_VERSION}...")
    file(DOWNLOAD
        "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/${WEBVIEW2_VERSION}"
        "${WEBVIEW2_NUPKG}"
        STATUS DOWNLOAD_STATUS
        SHOW_PROGRESS
    )
    list(GET DOWNLOAD_STATUS 0 STATUS_CODE)
    if(NOT STATUS_CODE EQUAL 0)
        message(FATAL_ERROR "Failed to download WebView2 NuGet package: ${DOWNLOAD_STATUS}")
    endif()
    file(ARCHIVE_EXTRACT INPUT "${WEBVIEW2_NUPKG}" DESTINATION "${WEBVIEW2_DIR}")
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(WV2_ARCH "x64")
else()
    set(WV2_ARCH "x86")
endif()

set(WV2_INCLUDE "${WEBVIEW2_DIR}/build/native/include")
set(WV2_LIB "${WEBVIEW2_DIR}/build/native/${WV2_ARCH}/WebView2LoaderStatic.lib")

# host tool that packs assets/ into an obfuscated RCDATA blob
add_executable(asset_packer tools/asset_packer.cpp)
if(MSVC)
    target_compile_options(asset_packer PRIVATE /utf-8)
endif()

set(GEN_DIR "${CMAKE_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${GEN_DIR}")
set(PAK_FILE "${GEN_DIR}/assets.pak")
set(RC_FILE "${GEN_DIR}/app_resources.rc")

if(NOT EXISTS "${PAK_FILE}")
    file(WRITE "${PAK_FILE}" "")
endif()

set(RC_CONTENT "201 RCDATA \"assets.pak\"\n")
if(EXISTS "${CMAKE_SOURCE_DIR}/assets/app.ico")
    file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}/assets/app.ico" APP_ICO_PATH)
    string(APPEND RC_CONTENT "101 ICON \"${APP_ICO_PATH}\"\n")
endif()
file(WRITE "${RC_FILE}" "${RC_CONTENT}")

set_source_files_properties("${RC_FILE}" PROPERTIES OBJECT_DEPENDS "${PAK_FILE}")

add_custom_target(pack_assets
    COMMAND $<TARGET_FILE:asset_packer>
        "${CMAKE_SOURCE_DIR}/assets"
        "${PAK_FILE}"
        "${RC_FILE}"
    DEPENDS asset_packer
    COMMENT "Packing assets/ into assets.pak..."
)

add_executable(FortWebLauncher WIN32
    src/main.cpp
    src/launcher_mode.cpp
    src/client_mode.cpp
    src/sync_mode.cpp
    src/common.h
    src/mini_json.h
    src/pak_reader.h
    src/ui_strings.h
    src/modes.h
    src/music_player.h
    src/updater.h
    src/version.h
    "${RC_FILE}"
)
add_dependencies(FortWebLauncher pack_assets)

target_include_directories(FortWebLauncher PRIVATE "${WV2_INCLUDE}" src "${GEN_DIR}")
if(MSVC)
    target_compile_options(FortWebLauncher PRIVATE /utf-8)
endif()

target_link_libraries(FortWebLauncher PRIVATE
    "${WV2_LIB}"
    d2d1
    dwrite
    windowscodecs
    ole32
    oleaut32
    shell32
    shlwapi
    propsys
    advapi32
    user32
    gdi32
    dwmapi
    winhttp
    winmm
    mfplat
    mfreadwrite
    mfuuid
    version
)
target_compile_definitions(FortWebLauncher PRIVATE UNICODE _UNICODE NOMINMAX _CRT_SECURE_NO_WARNINGS)
