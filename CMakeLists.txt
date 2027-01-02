cmake_minimum_required(VERSION 3.25)
project(SkinShaker LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SKIN_SHAKER_BUILD_PLUGIN "Build the Windows RED4ext plugin" ON)
option(SKIN_SHAKER_BUILD_TESTS "Build SDK-independent native unit tests" OFF)

if(SKIN_SHAKER_BUILD_TESTS)
    if(CMAKE_CROSSCOMPILING)
        message(FATAL_ERROR "Run native tests in a host build, not a cross-compiled plugin build.")
    endif()
    enable_testing()

    find_package(GTest CONFIG QUIET)
    if(NOT GTest_FOUND)
        include(FetchContent)
        set(INSTALL_GTEST OFF CACHE BOOL "Do not install GoogleTest" FORCE)
        set(BUILD_GMOCK OFF CACHE BOOL "Do not build GoogleMock" FORCE)
        FetchContent_Declare(
            googletest
            GIT_REPOSITORY https://github.com/google/googletest.git
            GIT_TAG b514bdc898e2951020cbdca1304b75f5950d1f59 # v1.15.2
            SYSTEM
        )
        FetchContent_MakeAvailable(googletest)
    endif()
endif()

function(skinshaker_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
endfunction()

if(SKIN_SHAKER_BUILD_PLUGIN)
    if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR
            "SkinShaker requires a 64-bit Windows target with the Microsoft C++ ABI. "
            "Use cmake/toolchains/windows-msvc.cmake on Linux.")
    endif()

    include(FetchContent)
    # Pin upstream RED4ext.SDK with game 2.51 support (after 1.1.0).
    set(RED4EXT_HEADER_ONLY ON CACHE BOOL "Use RED4ext.SDK headers")
    set(RED4EXT_INSTALL OFF CACHE BOOL "Do not install RED4ext.SDK")
    FetchContent_Declare(
        red4ext_sdk
        GIT_REPOSITORY https://github.com/WopsS/RED4ext.SDK.git
        GIT_TAG f9b8e142ef2c151025190fa0ab8210f3d94429bc
        SYSTEM
    )
    FetchContent_MakeAvailable(red4ext_sdk)

    # The upstream headers use lowercase rtti includes for the uppercase RTTI
    # directory. Supply the spelling on case-sensitive cross-build hosts only.
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux"
       AND NOT EXISTS "${red4ext_sdk_SOURCE_DIR}/include/RED4ext/rtti")
        set(_sdk_case_include "${CMAKE_CURRENT_BINARY_DIR}/sdk-case-include")
        file(MAKE_DIRECTORY "${_sdk_case_include}/RED4ext")
        file(CREATE_LINK "${red4ext_sdk_SOURCE_DIR}/include/RED4ext/RTTI"
            "${_sdk_case_include}/RED4ext/rtti" SYMBOLIC)
        target_include_directories(RED4ext.SDK SYSTEM INTERFACE "${_sdk_case_include}")
    endif()

    # Required by RedLib
    add_compile_definitions(NOMINMAX)

    # Pin psiberx RedLib by master commit
    FetchContent_Declare(
        RedLib
        GIT_REPOSITORY https://github.com/psiberx/cp2077-red-lib.git
        GIT_TAG 6c624c9e04bc952bf3ab5d3f35a98a7643bc03a7
        SYSTEM
    )
    FetchContent_MakeAvailable(RedLib)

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
endif()

add_subdirectory(native/ironfixer)

if(SKIN_SHAKER_BUILD_PLUGIN OR SKIN_SHAKER_BUILD_TESTS)
    add_subdirectory(native/skinshaker)
endif()
