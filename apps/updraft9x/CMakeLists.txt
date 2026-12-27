# updraft9x.exe, the client for Windows 95 to 7, and Updraft.exe, its window (docs/old-systems.md). A project of its own, because it needs its own
# compiler:
#   tools/win9x/build-toolchain.sh
#   cmake -S apps/updraft9x -B build/win9x -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/windows9x.cmake && cmake --build build/win9x
cmake_minimum_required(VERSION 3.24)
project(Updraft9x VERSION 0.1.0 LANGUAGES C CXX RC)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE MinSizeRel)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/LiteCore.cmake")
find_package(Python3 REQUIRED COMPONENTS Interpreter)

add_executable(updraft9x src/main.cpp src/Win9xHost.cpp src/Win9xHost.h src/BatchWrapper.cpp src/BatchWrapper.h src/NtSystem.cpp src/NtSystem.h
  src/Winsock.cpp src/Winsock.h
  src/client.rc)
target_link_libraries(updraft9x PRIVATE updraft_lite_core)
option(UPDRAFT_NT_FEATURES "Use what Windows NT to 7 have and 95 does not, where the program finds it" ON)
add_compile_definitions(UPDRAFT_NT_FEATURES=$<BOOL:${UPDRAFT_NT_FEATURES}>)
target_compile_options(updraft9x PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wno-cast-function-type>)
add_executable(testsetup test/testsetup.c)   # run by the tests on Windows 95 in place of a vendor's installer
add_executable(drive test/drive.c)           # presses keys in the window there and takes pictures
target_link_libraries(drive PRIVATE gdi32)

add_executable(updraft-window WIN32 window/main.cpp window/MainWindow.cpp window/MainWindow.h window/ClientProcess.cpp window/ClientProcess.h window/resource.h window/window.rc)
set_target_properties(updraft-window PROPERTIES OUTPUT_NAME Updraft)
target_compile_definitions(updraft-window PRIVATE UPDRAFT_VERSION="${PROJECT_VERSION}")
target_include_directories(updraft-window PRIVATE window src)
target_link_libraries(updraft-window PRIVATE updraft_lite_core comctl32)
target_compile_options(updraft-window PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra>)

# Checked on every build: the client cannot make a key, and Windows 95 has every function the two programs need. To let them use a
# new function, configure with -DUPDRAFT9X_DLLS="--dlls;<folder of Windows 95's system DLLs>", which updates the list.
add_custom_command(TARGET updraft9x POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_no_keys.py" ${CMAKE_NM} $<TARGET_FILE:updraft9x>
  COMMAND ${CMAKE_STRIP} $<TARGET_FILE:updraft9x>)
add_custom_command(TARGET updraft-window POST_BUILD VERBATIM COMMAND ${CMAKE_STRIP} $<TARGET_FILE:updraft-window>)
add_custom_target(imports ALL DEPENDS updraft9x updraft-window VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/win9x/check_imports.py" ${UPDRAFT9X_DLLS} $<TARGET_FILE:updraft9x> $<TARGET_FILE:updraft-window>)
