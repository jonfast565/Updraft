# Updraft for Mac OS 9 (PowerPC): one windowed application (docs/old-systems.md). A project of its own, because it needs its
# own compiler, Retro68:
#   cmake -S apps/updraft-macos9 -B build/macos9 -DCMAKE_TOOLCHAIN_FILE=<Retro68>/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   cmake --build build/macos9
cmake_minimum_required(VERSION 3.24)
project(UpdraftMacOS9 VERSION 0.1.0 LANGUAGES C CXX)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE MinSizeRel)
endif()
# -Os lets a class's constructors share one body, which GCC 16.1 calls but does not write out for this system.
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fno-declone-ctor-dtor>)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/LiteCore.cmake")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_application(Updraft CREATOR "UpDr" FILES
  src/main.cpp src/MainWindow.cpp src/MainWindow.h src/Mac9Host.cpp src/Mac9Host.h src/Mac9Computer.cpp src/Mac9Computer.h src/MacFile.cpp src/MacFile.h
  src/ListPane.cpp src/ListPane.h src/NotesPane.cpp src/NotesPane.h src/ScrollBar.cpp src/ScrollBar.h src/Platinum.h src/MacApplication.cpp src/MacApplication.h src/MacArchive.cpp src/MacArchive.h src/MacScript.cpp src/MacScript.h
  src/MacTcp.cpp src/MacTcp.h src/InternetSettings.cpp src/InternetSettings.h src/SharedLibrary.h src/Question.cpp src/Question.h src/updraft.r src/icons.r)
target_link_libraries(Updraft PRIVATE updraft_lite_core AppearanceLib)
target_compile_definitions(Updraft PRIVATE UPDRAFT_VERSION="${UPDRAFT_CLIENT_VERSION}")
target_compile_options(Updraft PRIVATE -Wall -Wno-multichar -ffunction-sections -fdata-sections)
add_custom_command(TARGET Updraft POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_no_keys.py" ${CMAKE_NM} $<TARGET_FILE:Updraft>
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_storage.py" ${CMAKE_NM} $<TARGET_FILE:Updraft>)
updraft_old_roots(Updraft "${CMAKE_CURRENT_BINARY_DIR}")
# The Finder only looks for an application's icon when its file says it has one.
add_custom_command(TARGET Updraft_APPL POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/set_bundle_flag.py" "${CMAKE_CURRENT_BINARY_DIR}/Updraft.bin")

add_application(TestSetup CREATOR "UpTs" test/testsetup.c)   # opened by the tests on Mac OS 9 in place of a vendor's installer
