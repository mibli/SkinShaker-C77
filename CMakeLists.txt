cmake_minimum_required(VERSION 3.25)
project(SkinShaker LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SKIN_SHAKER_BUILD_PLUGIN "Build the Windows RED4ext plugin" ON)

function(skinshaker_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
endfunction()

add_subdirectory(native/ironfixer)

if(SKIN_SHAKER_BUILD_PLUGIN)
    if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR
            "SkinShaker requires a 64-bit Windows target with the Microsoft C++ ABI. "
            "Use cmake/toolchains/windows-msvc.cmake on Linux.")
    endif()

    include(FetchContent)
    # Pin RED4ext.SDK 1.1.0; only its public loader API is used in this checkpoint.
    set(RED4EXT_HEADER_ONLY ON CACHE BOOL "Use RED4ext.SDK headers")
    set(RED4EXT_INSTALL OFF CACHE BOOL "Do not install RED4ext.SDK")
    FetchContent_Declare(
        red4ext_sdk
        GIT_REPOSITORY https://github.com/WopsS/RED4ext.SDK.git
        GIT_TAG 73092eaace95f65a5859eaadef1da5bc4682f23e
        SYSTEM
    )
    FetchContent_MakeAvailable(red4ext_sdk)

    # Private static spdlog 1.17.0, including its bundled fmt.
    set(SPDLOG_BUILD_SHARED OFF CACHE BOOL "Build spdlog statically")
    set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "Do not build spdlog examples")
    set(SPDLOG_INSTALL OFF CACHE BOOL "Do not install spdlog targets")
    set(SPDLOG_WCHAR_FILENAMES ON CACHE BOOL "Support native Windows log paths")
    set(SPDLOG_DISABLE_DEFAULT_LOGGER ON CACHE BOOL "Use explicit named loggers")
    FetchContent_Declare(
        spdlog
        GIT_REPOSITORY https://github.com/gabime/spdlog.git
        GIT_TAG 79524ddd08a4ec981b7fea76afd08ee05f83755d
        SYSTEM
    )
    FetchContent_MakeAvailable(spdlog)

    add_subdirectory(native/skinshaker)
endif()
