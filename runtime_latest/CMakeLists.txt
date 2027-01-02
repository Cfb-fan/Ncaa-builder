# NCAA 14 recompiled runtime. What it builds contains the game's own code: not for redistribution.
#
# Windows (Visual Studio 2022 with the "C++ Clang tools for Windows" component):
#   cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_BUILD_TYPE=Release ^
#         -DXENONRECOMP_DIR=C:/path/to/XenonRecomp
#   cmake --build build
#   build\ncaa14.exe path\to\default.xex
#
# Linux: same, with clang / clang++.
#
# Cross-compiling a Windows .exe from Linux with llvm-mingw (https://github.com/mstorsjo/llvm-mingw):
#   cmake -S . -B build-win -G Ninja -DCMAKE_TOOLCHAIN_FILE=mingw-toolchain.cmake -DCMAKE_BUILD_TYPE=Release ^
#         -DLLVM_MINGW=/path/to/llvm-mingw -DXENONRECOMP_DIR=/path/to/XenonRecomp
#
# The recompiled code needs a CPU with AVX2 (x86-64-v3), like the upstream Unleashed Recompiled port.
cmake_minimum_required(VERSION 3.20)
project(ncaa14 C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(XENONRECOMP_DIR "" CACHE PATH "Checkout of hedge-dev/XenonRecomp with xenonrecomp-ncaa14.patch applied")
set(PPC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../recomp/ppc" CACHE PATH "XenonRecomp output folder (ppc_recomp.*.cpp)")
if (NOT EXISTS "${XENONRECOMP_DIR}/XenonUtils/CMakeLists.txt")
    message(FATAL_ERROR "Set XENONRECOMP_DIR to your XenonRecomp checkout")
endif()

set(BUILD_SHARED_LIBS OFF) # XenonRecomp's own top-level CMakeLists sets this; we include its subprojects directly

# XenonUtils (XEX loading/decryption) and its third-party dependencies
set(THIRDPARTY_ROOT "${XENONRECOMP_DIR}/thirdparty")
add_subdirectory("${THIRDPARTY_ROOT}" thirdparty EXCLUDE_FROM_ALL)
add_subdirectory("${XENONRECOMP_DIR}/XenonUtils" XenonUtils EXCLUDE_FROM_ALL)
if (TARGET fmt AND NOT MSVC)
    # the bundled fmt version uses malloc/free without including <cstdlib>; newer libc++ headers no longer pull it in
    target_compile_options(fmt PRIVATE -include cstdlib)
endif()
if (MINGW AND CMAKE_HOST_UNIX)
    # MinGW's header is windows.h; XenonUtils includes Windows.h (fine on Windows, not on a case-sensitive host)
    target_include_directories(XenonUtils BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/compat")
endif()

if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    set(PPC_FLAGS /clang:-march=x86-64-v3 /clang:-fno-strict-aliasing /clang:-Wno-everything /bigobj)
    set(HOST_FLAGS /clang:-march=x86-64-v3 /clang:-fno-strict-aliasing)
else()
    # -O1: the generated code is huge and straight-line; -O3 multiplies build time for little gain
    set(PPC_FLAGS -march=x86-64-v3 -fno-strict-aliasing -w -O1)
    set(HOST_FLAGS -march=x86-64-v3 -fno-strict-aliasing)
endif()

# The recompiled game code: ~800 generated files. Built as its own library so the runtime rebuilds quickly.
file(GLOB PPC_SOURCES CONFIGURE_DEPENDS "${PPC_DIR}/ppc_recomp.*.cpp" "${PPC_DIR}/ppc_func_mapping.cpp")
add_library(ncaa14_ppc STATIC ${PPC_SOURCES})
target_include_directories(ncaa14_ppc PUBLIC "${PPC_DIR}" "${THIRDPARTY_ROOT}/simde")
target_compile_options(ncaa14_ppc PRIVATE ${PPC_FLAGS})

# The host runtime
add_executable(ncaa14 main.cpp kernel.cpp threads.cpp fs.cpp net.cpp netreal.cpp rosters.cpp tunnel.cpp xam.cpp controls.cpp misc.cpp gpu.cpp xenos.cpp xenos_shader.cpp render.cpp audio.cpp hooks.cpp firstperson.cpp conferences.cpp playoff.cpp bracket.cpp portal.cpp fcs_season.cpp fcs_menu.cpp field.cpp fcs_career.cpp more_teams.cpp imports_stubs.cpp imports_table.cpp thunk_overrides.cpp ordinals.cpp)
target_link_libraries(ncaa14 PRIVATE ncaa14_ppc XenonUtils fmt::fmt)
target_include_directories(ncaa14 PRIVATE "${THIRDPARTY_ROOT}" "${XENONRECOMP_DIR}/XenonUtils")
target_compile_options(ncaa14 PRIVATE ${HOST_FLAGS})
target_compile_definitions(ncaa14 PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
if (WIN32)
    # game window (user32/gdi32), audio output (winmm), renderer (d3d11; d3dcompiler_47.dll is loaded at run time)
    target_link_libraries(ncaa14 PRIVATE user32 gdi32 winmm d3d11 ws2_32 bcrypt)
endif()
if (MINGW)
    # single self-contained .exe (no MinGW runtime DLLs next to it)
    target_link_options(ncaa14 PRIVATE -static)
elseif (UNIX)
    target_link_libraries(ncaa14 PRIVATE pthread)
endif()
