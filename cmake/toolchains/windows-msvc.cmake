# Linux -> Windows x86-64, using Clang's Microsoft ABI and xwin's default layout.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)
# The default xwin splat includes release CRT libraries, not the debug CRT.
set(CMAKE_TRY_COMPILE_CONFIGURATION Release)

set(CMAKE_CXX_COMPILER clang-cl CACHE FILEPATH "Microsoft ABI C++ compiler")
set(CMAKE_CXX_COMPILER_TARGET x86_64-pc-windows-msvc)
set(CMAKE_LINKER lld-link CACHE FILEPATH "Microsoft-compatible linker")
set(CMAKE_AR llvm-lib CACHE FILEPATH "Microsoft-compatible librarian")
set(CMAKE_RC_COMPILER llvm-rc CACHE FILEPATH "Windows resource compiler")
set(CMAKE_MT llvm-mt CACHE FILEPATH "Windows manifest tool")

set(XWIN_ROOT "" CACHE PATH "Absolute path to the xwin splat")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES XWIN_ROOT)

if(NOT IS_ABSOLUTE "${XWIN_ROOT}" OR NOT EXISTS "${XWIN_ROOT}/crt/include")
    message(FATAL_ERROR "Set XWIN_ROOT to the absolute path of an xwin splat; see README.md.")
endif()

set(_xwin_include_dirs
    "${XWIN_ROOT}/crt/include"
    "${XWIN_ROOT}/sdk/include/ucrt"
    "${XWIN_ROOT}/sdk/include/shared"
    "${XWIN_ROOT}/sdk/include/um"
    "${XWIN_ROOT}/sdk/include/winrt"
    "${XWIN_ROOT}/sdk/include/cppwinrt"
)

set(_xwin_compile_flags "")
foreach(_directory IN LISTS _xwin_include_dirs)
    if(NOT IS_DIRECTORY "${_directory}")
        message(FATAL_ERROR "Missing xwin include directory: ${_directory}")
    endif()
    string(APPEND _xwin_compile_flags " /imsvc \"${_directory}\"")
endforeach()
set(CMAKE_CXX_FLAGS_INIT "${_xwin_compile_flags}")

set(_xwin_library_dirs
    "${XWIN_ROOT}/crt/lib/x86_64"
    "${XWIN_ROOT}/sdk/lib/ucrt/x86_64"
    "${XWIN_ROOT}/sdk/lib/um/x86_64"
)

set(_xwin_link_flags "")
foreach(_directory IN LISTS _xwin_library_dirs)
    if(NOT IS_DIRECTORY "${_directory}")
        message(FATAL_ERROR "Missing xwin library directory: ${_directory}")
    endif()
    string(APPEND _xwin_link_flags " /libpath:\"${_directory}\"")
endforeach()
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_xwin_link_flags}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_xwin_link_flags}")
