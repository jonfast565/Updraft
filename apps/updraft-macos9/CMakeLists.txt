# Updraft for System 6 to Mac OS 9: one windowed application, built once for PowerPC and once for 68K (docs/old-systems.md). A project of its own, because it needs its
# own compiler, Retro68:
#   tools/macos9/build-toolchain.sh
#   cmake -S apps/updraft-macos9 -B build/macos9 -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/macos9.cmake
#   cmake --build build/macos9
#   cmake -S apps/updraft-macos9 -B build/macos68k -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/macos68k.cmake
cmake_minimum_required(VERSION 3.24)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/UpdraftVersion.cmake")
project(UpdraftMacOS9 VERSION ${UPDRAFT_RELEASE} LANGUAGES C CXX)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE MinSizeRel)
endif()
# -Os lets a class's constructors share one body, which GCC 16.1 calls but does not write out for this system.
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fno-declone-ctor-dtor>)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/LegacyCore.cmake")

option(UPDRAFT_APPEARANCE "The look of Mac OS 8 and 9 where it is there (PowerPC)" ON)
option(UPDRAFT_TEST_SYSTEM6 "For tests: do on a newer Mac what is done on System 6" OFF)
set(_resources src/updraft.r)
set(_platform macos9-ppc)
set(_symbols "$<TARGET_FILE:Updraft>")
if(NOT CMAKE_SYSTEM_NAME STREQUAL "RetroPPC")
  set(UPDRAFT_APPEARANCE OFF)
  set(_resources src/updraft68k.r)
  set(_platform macos9-m68k)
  set(_symbols "$<TARGET_FILE:Updraft>.gdb")
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
list(APPEND REZ_INCLUDE_PATH "${CMAKE_CURRENT_BINARY_DIR}/version")   # for updraft.r
add_application(Updraft CREATOR "UpDr" FILES
  src/Application.cpp src/KeeperApp.cpp src/KeeperApp.h src/Mac9Disks.cpp src/Mac9Disks.h src/WrappedFile.cpp src/WrappedFile.h src/main.cpp src/MainWindow.cpp src/MainWindow.h src/Mac9Files.cpp src/Mac9Files.h src/Mac9Host.cpp src/Mac9Host.h src/FileDialog.cpp src/FileDialog.h src/PopUp.cpp src/PopUp.h src/Mac9Computer.cpp src/Mac9Computer.h src/MacFile.cpp src/MacFile.h
  src/ShelfPane.cpp src/ShelfPane.h src/IconPane.cpp src/IconPane.h src/IconPainter.cpp src/IconPainter.h src/Ink.cpp src/Ink.h src/Controls.cpp src/Controls.h
  src/ListPane.cpp src/ListPane.h src/NotesPane.cpp src/WhitePaper.cpp src/NotesPane.h src/ScrollBar.cpp src/ScrollBar.h src/Appearance.cpp src/Platinum.cpp src/AlertButtons.h src/ButtonLook.h src/FontStyle.h src/Platinum.h src/TabInfo.h src/Classic.cpp src/Port.cpp src/Classic.h src/Hfs.cpp src/MacSystem.cpp src/Hfs.h src/MacSystem.h src/Mixed.h src/Forward.cpp src/MacApplication.cpp src/MacApplication.h src/MacArchive.cpp src/MacFolder.cpp src/Writer.cpp src/MacArchive.h src/MacFolder.h src/AppleScript.cpp src/MacScript.cpp src/ScriptError.cpp src/MacScript.h
  src/MacPrograms.cpp src/MacPrograms.h src/InFront.cpp src/InFront.h src/Mac9Screen.cpp src/Mac9Screen.h src/MacRestarter.cpp src/MacRestarter.h src/MacInput.cpp src/Queue.cpp src/MacInput.h src/ShareBanner.cpp src/ShareBanner.h src/MacTcp.cpp src/MacDatagrams.cpp src/MacDatagrams.h src/UdpBlock.h src/Resolver.cpp src/Socket.cpp src/MacTcp.h src/InternetConfig.cpp src/InternetSettings.cpp src/InternetSettings.h src/SharedLibrary.h src/LineDialog.cpp src/Question.cpp src/Question.h src/LinePane.cpp src/LinePane.h src/SettingsWindow.cpp src/SettingsWindow.h src/HelpWindow.cpp src/HelpWindow.h ${_resources} src/icons.r)
# What a resource file includes, which Retro68's rule does not see: with the version left out, an old build folder would keep the old one.
function(updraft_resource_needs resource)
  get_filename_component(_name "${resource}" NAME)
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${_name}.rsrc.bin" APPEND DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/version/updraft_version.h" ${ARGN})
endfunction()
updraft_resource_needs(${_resources} "${CMAKE_CURRENT_LIST_DIR}/src/updraft.r")
target_link_libraries(Updraft PRIVATE updraft_legacy_core)
target_compile_definitions(Updraft PRIVATE UPDRAFT_VERSION="${PROJECT_VERSION}" UPDRAFT_PLATFORM="${_platform}"
  UPDRAFT_APPEARANCE=$<BOOL:${UPDRAFT_APPEARANCE}> $<$<BOOL:${UPDRAFT_TEST_SYSTEM6}>:UPDRAFT_TEST_SYSTEM6>)
target_compile_options(Updraft PRIVATE -Wall -Wno-multichar -ffunction-sections -fdata-sections)
# The system's variables are at the very beginning of the memory, which the compiler takes for a mistake.
set_source_files_properties(src/MacInput.cpp src/Queue.cpp src/Mac9Screen.cpp PROPERTIES COMPILE_OPTIONS "--param=min-pagesize=0")
add_custom_command(TARGET Updraft POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_no_keys.py" ${CMAKE_NM} "${_symbols}"
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_storage.py" ${CMAKE_NM} "${_symbols}")
if(UPDRAFT_M68K)
  add_custom_command(TARGET Updraft POST_BUILD VERBATIM
    COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tests/legacy/m68k/check_arithmetic.py" "${CMAKE_C_COMPILER}" "$<TARGET_FILE:legacy_sodium>" "${sodium_SOURCE_DIR}/src/libsodium/include")
endif()
updraft_old_roots(Updraft "${CMAKE_CURRENT_BINARY_DIR}")
# The Finder only looks for an application's icon when its file says it has one.
add_custom_command(TARGET Updraft_APPL POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/set_bundle_flag.py" "${CMAKE_CURRENT_BINARY_DIR}/Updraft.bin")

# Updraft Keeper, which opens the client again when it is gone: no window, nothing but the file and process calls.
set(_keeper keeper/keeper.r)
set(_keeper_symbols "$<TARGET_FILE:UpdraftKeeper>")
if(NOT CMAKE_SYSTEM_NAME STREQUAL "RetroPPC")
  set(_keeper keeper/keeper68k.r)
  set(_keeper_symbols "$<TARGET_FILE:UpdraftKeeper>.gdb")
endif()
add_application(UpdraftKeeper CREATOR "UpKp" FILES
  keeper/KeeperLoop.cpp keeper/main.cpp keeper/KeeperHost.h src/KeeperApp.cpp src/KeeperApp.h
  src/Mac9Files.cpp src/Mac9Computer.cpp src/MacFile.cpp src/MacFolder.cpp src/MacSystem.cpp src/MacApplication.cpp src/MacPrograms.cpp src/Writer.cpp src/Hfs.cpp src/Forward.cpp
  ${_keeper} src/icons.r)
updraft_resource_needs(${_keeper} "${CMAKE_CURRENT_LIST_DIR}/keeper/keeper.r")
target_include_directories(UpdraftKeeper PRIVATE src)
target_link_libraries(UpdraftKeeper PRIVATE updraft_legacy_core)
target_compile_definitions(UpdraftKeeper PRIVATE UPDRAFT_PLATFORM="${_platform}" $<$<BOOL:${UPDRAFT_TEST_SYSTEM6}>:UPDRAFT_TEST_SYSTEM6>)
target_compile_options(UpdraftKeeper PRIVATE -Wall -Wno-multichar -ffunction-sections -fdata-sections)
add_custom_command(TARGET UpdraftKeeper POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_no_keys.py" ${CMAKE_NM} "${_keeper_symbols}"
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_storage.py" ${CMAKE_NM} "${_keeper_symbols}")
add_custom_command(TARGET UpdraftKeeper_APPL POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/set_bundle_flag.py" "${CMAKE_CURRENT_BINARY_DIR}/UpdraftKeeper.bin"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_BINARY_DIR}/UpdraftKeeper.bin" "${CMAKE_CURRENT_BINARY_DIR}/Updraft Keeper.bin")

# Updraft Installer without its package: tools/oldsystems/make-installer.sh adds that. It shares the client's controls and files.
set(_installer setup/installer.r)
set(_installer_symbols "$<TARGET_FILE:UpdraftInstaller>")
if(NOT CMAKE_SYSTEM_NAME STREQUAL "RetroPPC")
  set(_installer setup/installer68k.r)
  set(_installer_symbols "$<TARGET_FILE:UpdraftInstaller>.gdb")
endif()
add_application(UpdraftInstaller CREATOR "UpIn" FILES
  setup/main.cpp setup/InstallerProgram.cpp setup/InstallerProgram.h setup/InstallerWindow.cpp setup/InstallerWindow.h setup/SetupHost.h
  setup/SetupSystem.cpp setup/SetupSystem.h src/KeeperApp.cpp src/KeeperApp.h setup/FileVersion.cpp setup/FileVersion.h
  src/Mac9Files.cpp src/Mac9Computer.cpp src/MacFile.cpp src/MacFolder.cpp src/MacSystem.cpp src/MacApplication.cpp src/MacPrograms.cpp src/Writer.cpp src/Hfs.cpp
  src/Forward.cpp src/FileDialog.cpp src/PopUp.cpp src/Ink.cpp src/Controls.cpp src/Appearance.cpp src/Platinum.cpp src/Classic.cpp src/Port.cpp
  src/NotesPane.cpp src/NotesPane.h src/ScrollBar.cpp src/ScrollBar.h src/WhitePaper.cpp src/WhitePaper.h
  ${_installer} src/icons.r)
updraft_resource_needs(${_installer} "${CMAKE_CURRENT_LIST_DIR}/setup/installer.r")
target_include_directories(UpdraftInstaller PRIVATE src)
target_link_libraries(UpdraftInstaller PRIVATE updraft_legacy_core)
target_compile_definitions(UpdraftInstaller PRIVATE UPDRAFT_VERSION="${PROJECT_VERSION}" UPDRAFT_PLATFORM="${_platform}"
  UPDRAFT_APPEARANCE=$<BOOL:${UPDRAFT_APPEARANCE}> $<$<BOOL:${UPDRAFT_TEST_SYSTEM6}>:UPDRAFT_TEST_SYSTEM6>)
target_compile_options(UpdraftInstaller PRIVATE -Wall -Wno-multichar -ffunction-sections -fdata-sections)
add_custom_command(TARGET UpdraftInstaller POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_no_keys.py" ${CMAKE_NM} "${_installer_symbols}"
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_storage.py" ${CMAKE_NM} "${_installer_symbols}")
add_custom_command(TARGET UpdraftInstaller_APPL POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/set_bundle_flag.py" "${CMAKE_CURRENT_BINARY_DIR}/UpdraftInstaller.bin")

add_application(TestSetup CREATOR "UpTs" test/testsetup.c)   # opened by the tests on Mac OS 9 in place of a vendor's installer
