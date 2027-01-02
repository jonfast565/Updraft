# Updraft for Mac OS X on PowerPC and Intel (docs/old-systems.md): updraft-client, which does the work, and Updraft.app, its
# window. A project of its own, because most of it needs its own compiler and Apple's old SDK: build.sh builds what goes to an
# old Mac. Built without options it is for this Mac, to test it here (test/run.sh); that is not a build to give to anyone.
cmake_minimum_required(VERSION 3.24)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/UpdraftVersion.cmake")
project(UpdraftMacOSX VERSION ${UPDRAFT_RELEASE} LANGUAGES C CXX OBJCXX)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE MinSizeRel)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/LegacyCore.cmake")
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(_client src/std.cpp src/MacOSXDisks.cpp src/MacOSXDisks.h src/DiskFile.h src/MacOSXHost.cpp src/MacOSXHost.h src/MacOSXComputer.cpp src/MacOSXComputer.h src/MacSystem.cpp src/MacSystem.h src/Socket.cpp src/Tcp.cpp src/Tcp.h src/AppInstaller.cpp
               src/AppInstaller.h src/Answer.cpp src/SystemWeb.cpp src/SystemWeb.h src/OpenFile.cpp src/SitWriter.cpp src/SitWriter.h src/Tree.cpp src/Tree.h src/CodeSign.cpp src/CodeSign.h)
add_executable(updraft-client src/MacClient.cpp src/MacClient.h src/FolderLock.cpp src/FolderLock.h src/main.cpp ${_client})
target_link_libraries(updraft-client PRIVATE updraft_legacy_core "-framework SystemConfiguration" "-framework CoreServices" "-framework CoreFoundation")
target_compile_options(updraft-client PRIVATE -Wall -Wextra -Wno-deprecated-declarations)   # the calls of 10.4 are old by now
add_custom_command(TARGET updraft-client POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_no_keys.py" ${CMAKE_NM} $<TARGET_FILE:updraft-client>)
updraft_old_roots(updraft-client $<TARGET_FILE_DIR:updraft-client>)

set(_window window/MainMenu.mm window/main.mm window/Controller.mm window/Controller.h window/MainView.mm window/MainView.h window/ShelfView.mm window/ShelfView.h window/PackageCell.mm window/PackageGrid.mm window/PackageGrid.h
            window/ClientTask.mm window/ClientTask.h window/MacPrograms.mm window/MacPrograms.h window/Question.mm window/Question.h window/SettingsPanel.mm window/SettingsPanel.h window/HelpPanel.mm window/HelpPanel.h src/std.cpp)
add_executable(Updraft MACOSX_BUNDLE ${_window} window/Updraft.icns)
set_source_files_properties(window/Updraft.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
set_target_properties(Updraft PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_LIST_DIR}/window/Info.plist.in")
target_link_libraries(Updraft PRIVATE updraft_legacy_core "-framework Cocoa")
target_compile_options(Updraft PRIVATE -Wall -Wextra -Wno-deprecated-declarations)

if(NOT CMAKE_CROSSCOMPILING)
  add_executable(signer test/signer.cpp ${_client})   # the check of Windows programs that the client for Windows 95 has, for test/signer.py
  target_link_libraries(signer PRIVATE updraft_legacy_core "-framework SystemConfiguration" "-framework CoreServices" "-framework CoreFoundation")
  target_compile_options(signer PRIVATE -Wno-deprecated-declarations)
  list(REMOVE_ITEM _window window/MainMenu.mm window/main.mm)
  add_executable(snap MACOSX_BUNDLE test/Controller.mm test/MainView.mm test/ShelfView.mm test/Snap.mm test/SnapMain.mm ${_window} window/Updraft.icns)   # draws the window into a picture
  target_link_libraries(snap PRIVATE updraft_legacy_core "-framework Cocoa")
  target_compile_options(snap PRIVATE -Wno-deprecated-declarations)
endif()

if(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang" AND CMAKE_OSX_DEPLOYMENT_TARGET AND CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS 10.13)
  foreach(_t IN ITEMS updraft-client Updraft)
    add_custom_command(TARGET ${_t} POST_BUILD VERBATIM
      COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_mac_library.py" ${CMAKE_NM} $<TARGET_FILE:${_t}>)
  endforeach()
endif()
