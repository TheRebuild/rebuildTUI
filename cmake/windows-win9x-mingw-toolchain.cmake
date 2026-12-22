set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR i686)

if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../mingw")
    set(TOOLCHAIN_ROOT "${CMAKE_CURRENT_LIST_DIR}/../mingw")
elseif(EXISTS "${CMAKE_SOURCE_DIR}/mingw")
    set(TOOLCHAIN_ROOT "${CMAKE_SOURCE_DIR}/mingw")
else()
    message(FATAL_ERROR "Could not find 'mingw' directory! Run setup_mingw32.sh first.")
endif()

file(GLOB _GCC_VER_DIRS LIST_DIRECTORIES true "${TOOLCHAIN_ROOT}/lib/gcc/i686-w64-mingw32/*")
set(_GCC_VER "")
foreach(_dir ${_GCC_VER_DIRS})
    if(IS_DIRECTORY "${_dir}")
        get_filename_component(_GCC_VER "${_dir}" NAME)
        break()
    endif()
endforeach()
if(NOT _GCC_VER)
    message(FATAL_ERROR "Could not detect GCC version under ${TOOLCHAIN_ROOT}/lib/gcc/i686-w64-mingw32")
endif()

set(CMAKE_C_COMPILER "${TOOLCHAIN_ROOT}/bin/i686-w64-mingw32-gcc-wrapper")
set(CMAKE_CXX_COMPILER "${TOOLCHAIN_ROOT}/bin/i686-w64-mingw32-g++-wrapper")
set(CMAKE_RC_COMPILER "${TOOLCHAIN_ROOT}/bin/i686-w64-mingw32-windres-wrapper")

set(CMAKE_C_IMPLICIT_INCLUDE_DIRECTORIES
    "${TOOLCHAIN_ROOT}/include"
    "${TOOLCHAIN_ROOT}/lib/gcc/i686-w64-mingw32/${_GCC_VER}/include"
    "${TOOLCHAIN_ROOT}/lib/gcc/i686-w64-mingw32/${_GCC_VER}/include-fixed"
)

set(CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES
    "${TOOLCHAIN_ROOT}/include/c++/${_GCC_VER}"
    "${TOOLCHAIN_ROOT}/include/c++/${_GCC_VER}/i686-w64-mingw32"
    "${TOOLCHAIN_ROOT}/include"
    "${TOOLCHAIN_ROOT}/lib/gcc/i686-w64-mingw32/${_GCC_VER}/include"
    "${TOOLCHAIN_ROOT}/lib/gcc/i686-w64-mingw32/${_GCC_VER}/include-fixed"
)

set(CMAKE_C_IMPLICIT_LINK_DIRECTORIES
    "${TOOLCHAIN_ROOT}/lib"
    "${TOOLCHAIN_ROOT}/lib/gcc/i686-w64-mingw32/${_GCC_VER}"
)

set(CMAKE_CXX_IMPLICIT_LINK_DIRECTORIES
    "${TOOLCHAIN_ROOT}/lib"
    "${TOOLCHAIN_ROOT}/lib/gcc/i686-w64-mingw32/${_GCC_VER}"
)

set(CMAKE_C_FLAGS_INIT "-march=pentium2 -mno-sse -mno-sse2 -mfpmath=387 -Os -D_WIN32_WINNT=0x0500 -DWINVER=0x0500 -static-libgcc")
set(CMAKE_CXX_FLAGS_INIT "-march=pentium2 -mno-sse -mno-sse2 -mfpmath=387 -Os -D_WIN32_WINNT=0x0500 -DWINVER=0x0500 -static-libgcc -static-libstdc++")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-Wl,--major-os-version,5 -Wl,--minor-os-version,0 -Wl,--major-subsystem-version,5 -Wl,--minor-subsystem-version,0 -static")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-Wl,--major-os-version,5 -Wl,--minor-os-version,0 -Wl,--major-subsystem-version,5 -Wl,--minor-subsystem-version,0 -static")

set(CMAKE_FIND_ROOT_PATH "${TOOLCHAIN_ROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
