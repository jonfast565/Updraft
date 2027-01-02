# The clients for Windows 3.1 to 8.1 and their window, Updraft.exe (docs/old-systems.md):
#   updraft9x.exe      Windows 95, 98 and Me
#   updraft3.exe       Windows 3.1: a small 16-bit program that runs updraft9x.exe there (win16/); updrwin3.exe does so for Updraft.exe,
#                      uninst3.exe for the uninstaller, and setup31.exe is setup.exe with such a program in front of it
#   setup.exe          installs either; it holds no packages until tools/oldsystems/make-installer.sh puts them in, and without them it is
#                      the uninstaller
#   updinput.exe       for updraft3.exe: the mouse and the keys of a desktop session, which need a 16-bit program there
#   updkeep.exe        opens Updraft.exe again when it is gone; updkeep3.exe runs it on Windows 3.1
#   plain-setup.exe    not for Updraft at all: what the packager's plain installers begin with (plain/)
#   nt/updraftnt.exe   Windows NT 3.1 to 8.1: the same, and what only those have. Each such feature has an option below.
# A project of its own, because it needs its own compiler:
#   tools/win9x/build-toolchain.sh
#   cmake -S apps/updraft9x -B build/win9x -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/windows9x.cmake && cmake --build build/win9x
cmake_minimum_required(VERSION 3.24)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/UpdraftVersion.cmake")
project(Updraft9x VERSION ${UPDRAFT_RELEASE} LANGUAGES C CXX RC)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE MinSizeRel)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/LegacyCore.cmake")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
# The resource compiler does not say what it reads.
foreach(_m IN ITEMS src/client window/window setup/setup)
  get_filename_component(_name ${_m} NAME)
  configure_file(${_m}.manifest.in "${CMAKE_CURRENT_BINARY_DIR}/version/${_name}.manifest" @ONLY)
endforeach()
set(_made "${CMAKE_CURRENT_BINARY_DIR}/version")   # updraft_version.h and the manifests
set_source_files_properties(src/client.rc PROPERTIES OBJECT_DEPENDS "${_made}/updraft_version.h;${_made}/client.manifest;${CMAKE_CURRENT_SOURCE_DIR}/src/share.h")
set_source_files_properties(window/window.rc PROPERTIES OBJECT_DEPENDS "${_made}/updraft_version.h;${_made}/window.manifest;${CMAKE_CURRENT_SOURCE_DIR}/window/resource.h")

set_source_files_properties(setup/setup.rc PROPERTIES OBJECT_DEPENDS "${_made}/updraft_version.h;${_made}/setup.manifest;${CMAKE_CURRENT_SOURCE_DIR}/setup/resource.h")

option(UPDRAFT_WINDOWS31 "9x client: Windows 3.1" ON)
option(UPDRAFT_TEST_WIN31 "For tests: do on Windows 95 what is done on 3.1" OFF)
option(UPDRAFT_NT_SCRIPTS "NT client: .cmd scripts, with their exit code" ON)
option(UPDRAFT_NT_JOBS "NT client: a time limit ends all that an installer started (2000)" ON)
option(UPDRAFT_NT_PERMISSIONS "NT client: refuse a folder that others can change (2000)" ON)
option(UPDRAFT_NT_WEB "NT client: https and proxy scripts through WinHTTP (2000 SP3, XP SP1)" ON)
option(UPDRAFT_NT_SIGNERS "NT client: check who signed an installer (2000)" ON)
option(UPDRAFT_NT_SERVICE "NT client: can run as a service" ON)
option(UPDRAFT_NT_BALLOONS "NT client: messages beside the clock (2000)" ON)

function(updraft_old_windows client window nt)
  set(flags UPDRAFT_NT=${nt} $<$<BOOL:${UPDRAFT_TEST_WIN31}>:UPDRAFT_TEST_WIN31>)
  if(nt)
    foreach(_f IN ITEMS SCRIPTS JOBS PERMISSIONS WEB SIGNERS SERVICE BALLOONS)
      list(APPEND flags UPDRAFT_NT_${_f}=$<BOOL:${UPDRAFT_NT_${_f}}>)
    endforeach()
  else()
    list(APPEND flags UPDRAFT_WINDOWS31=$<BOOL:${UPDRAFT_WINDOWS31}>)
  endif()
  add_executable(${client} src/MainClient.cpp src/Asker.cpp src/Asker.h src/BusyMark.h src/WinDisks.cpp src/WinDisks.h src/WinFile.h src/AdminFolder.cpp src/AdminFolder.h src/Permissions.cpp src/Permissions.h src/main.cpp src/TimedBox.cpp src/WinRestarter.cpp src/WinRestarter.h src/NtRestarter.cpp src/NtRestarter.h src/Win.cpp src/Win9xHost.cpp src/Win9xHost.h src/BatchWrapper.cpp src/BatchWrapper.h src/PifFile.cpp src/PifFile.h src/NtFeatures.h src/NtJob.cpp src/NtSystem.cpp src/SystemDll.cpp src/NtJob.h src/NtSystem.h
    src/NtWeb.cpp src/Request.cpp src/WinHttp.cpp src/NtWeb.h src/Check.cpp src/NtSigner.cpp src/Trust.cpp src/NtSigner.h src/NtService.cpp src/Services.cpp src/NtService.h src/SystemDll.h src/SystemProxy.cpp src/SystemProxy.h src/CryptoApi.cpp src/SystemRandom.cpp src/SystemRandom.h
    src/Library.cpp src/Socket.cpp src/Winsock.cpp src/Winsock.h src/WinDatagrams.cpp src/WinDatagrams.h src/WinComputer.cpp src/WinComputer.h src/WinRegistry.h src/Api.cpp src/Key.cpp src/WinRegistry.cpp src/Open.cpp src/Restoring.cpp src/WinSystem.cpp src/WinSystemCalls.cpp src/WinSystem.h
    src/WinScreen.cpp src/WinScreen.h src/WinInput.cpp src/WinInput.h src/InputHelper.cpp src/InputHelper.h input16/input16.h src/ShareBanner.cpp src/ShareQuestion.cpp src/ShareBanner.h src/ShareQuestion.h src/share.h window/Look.h src/ClientLock.h src/OpenWindow.cpp src/OpenWindow.h src/Launch.cpp src/Launch.h src/TakeOver.cpp src/TakeOver.h src/Older.cpp src/client.rc)
  target_include_directories(${client} PRIVATE window)
  target_link_libraries(${client} PRIVATE updraft_legacy_core gdi32)
  target_compile_options(${client} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wno-cast-function-type>)
  add_executable(${window} WIN32 window/main.cpp window/Kept.cpp window/Kept.h src/KeeperHost.h src/Launch.cpp src/Launch.h window/MainWindow.cpp window/MainWindow.h window/ShelfView.cpp window/ShelfView.h window/AskDialog.cpp window/AskDialog.h window/HelpViewer.cpp window/HelpViewer.h window/ListLook.cpp window/ListLook.h window/PageRow.cpp window/PageRow.h window/RowList.cpp window/RowList.h window/SettingsDialog.cpp window/SettingsDialog.h window/SettingsPlaces.h window/Tray.cpp window/Tray.h
    window/ClientProcess.cpp window/ClientProcess.h window/Process.cpp window/WinPrograms.cpp window/WinPrograms.h window/Service.cpp window/WinServices.cpp window/WinServicesCalls.cpp window/WinServices.h window/resource.h window/Look.h window/window.rc src/NtJob.cpp src/NtSystem.cpp src/SystemDll.cpp src/NtJob.h src/NtSystem.h src/Older.cpp)
  set_target_properties(${window} PROPERTIES OUTPUT_NAME Updraft)
  target_compile_definitions(${window} PRIVATE UPDRAFT_VERSION="${PROJECT_VERSION}")
  target_include_directories(${window} PRIVATE window src)
  target_link_libraries(${window} PRIVATE updraft_legacy_core gdi32)
  target_compile_options(${window} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wno-cast-function-type>)
  target_compile_definitions(${client} PRIVATE ${flags})
  target_compile_definitions(${window} PRIVATE ${flags})
  if(nt)
    set_target_properties(${client} ${window} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/nt")
  endif()
  updraft_old_roots(${client} $<TARGET_FILE_DIR:${client}>)
  # Checked on every build: the client cannot make a key.
  add_custom_command(TARGET ${client} POST_BUILD VERBATIM
    COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_no_keys.py" ${CMAKE_NM} $<TARGET_FILE:${client}>
    COMMAND ${CMAKE_STRIP} $<TARGET_FILE:${client}>)
  add_custom_command(TARGET ${window} POST_BUILD VERBATIM COMMAND ${CMAKE_STRIP} $<TARGET_FILE:${window}>)
endfunction()
updraft_old_windows(updraft9x updraft-window 0)

# Opens the window again when it is gone, on Windows 3.1 to Me. On NT there is a service, which Windows itself starts again.
add_executable(updkeep WIN32 keeper/main.cpp keeper/KeeperWindow.cpp keeper/KeeperWindow.h keeper/Restarting.cpp keeper/Restarting.h keeper/keeper.rc src/KeeperHost.h src/Launch.cpp src/Launch.h src/NtSystem.cpp src/NtSystem.h src/SystemDll.cpp src/SystemDll.h src/Older.cpp)
set_source_files_properties(keeper/keeper.rc PROPERTIES OBJECT_DEPENDS "${_made}/updraft_version.h")
target_include_directories(updkeep PRIVATE keeper src)
target_link_libraries(updkeep PRIVATE updraft_legacy_core)
target_compile_definitions(updkeep PRIVATE UPDRAFT_NT=0 UPDRAFT_WINDOWS31=$<BOOL:${UPDRAFT_WINDOWS31}> $<$<BOOL:${UPDRAFT_TEST_WIN31}>:UPDRAFT_TEST_WIN31>)
target_compile_options(updkeep PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wno-cast-function-type>)
add_custom_command(TARGET updkeep POST_BUILD VERBATIM COMMAND ${CMAKE_STRIP} $<TARGET_FILE:updkeep>)
if(UPDRAFT_WINDOWS31)
  # What these take from Windows has to be in win16/flat, too.
  foreach(_t IN ITEMS updraft9x updraft-window updkeep)
    add_custom_command(TARGET ${_t} POST_BUILD VERBATIM
      COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/win9x/check_flat_names.py" "${CMAKE_CURRENT_SOURCE_DIR}/win16/flat" $<TARGET_FILE:${_t}>)
  endforeach()
endif()
if(UPDRAFT_WINDOWS31)
  # The 16-bit program that gives the console's mouse and keys to Windows 3.1. No linker here makes such programs any more.
  set(_input16 "${CMAKE_CURRENT_SOURCE_DIR}/input16")
  add_custom_command(OUTPUT updinput.exe VERBATIM DEPENDS "${_input16}/updinput.S" "${_input16}/input16.h" "${UPDRAFT_ROOT}/tools/win9x/make_ne.py"
    COMMAND ${CMAKE_C_COMPILER} -c "${_input16}/updinput.S" -o updinput.o
    COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/win9x/make_ne.py" updinput.o updinput.exe
    COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tests/legacy/make_ne_test.py" updinput.exe)
  add_executable(testinput test/testinput.c)   # tries it on Windows 95
  add_custom_target(input16 ALL DEPENDS updinput.exe)   # not "updinput": CMake would take the file for the target
endif()
updraft_old_windows(updraftnt updraft-window-nt 1)

# Not the vendors' kind: this one installs the client. One program for all of them, so what it does on NT is always in it.
add_executable(setup WIN32 setup/main.cpp src/AdminFolder.cpp src/Permissions.cpp src/AdminFolder.h setup/Backdrop.cpp setup/Backdrop.h setup/FileVersion.cpp setup/FileVersion.h setup/InstallWizard.cpp setup/InstallWizard.h setup/ProgramGroup.cpp setup/ProgramGroup.h
  setup/RemoveWizard.cpp setup/RemoveWizard.h setup/SetupHost.cpp setup/SetupHost.h setup/SetupSystem.cpp setup/SetupSystem.h setup/Uninstaller.cpp setup/Uninstaller.h setup/WizardWindow.cpp setup/WizardWindow.h setup/resource.h setup/setup.rc
  window/Look.h src/ClientLock.h src/OpenWindow.cpp src/OpenWindow.h src/Launch.cpp src/Launch.h src/NtService.cpp src/Services.cpp src/NtSystem.cpp src/SystemDll.cpp src/Win.cpp src/WinComputer.cpp src/WinRegistry.cpp src/Api.cpp src/Key.cpp src/Older.cpp)
target_include_directories(setup PRIVATE setup window src)
target_link_libraries(setup PRIVATE updraft_legacy_core gdi32)
target_compile_options(setup PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wno-cast-function-type>)
target_compile_definitions(setup PRIVATE UPDRAFT_NT=0 UPDRAFT_NT_SERVICE=1 UPDRAFT_WINDOWS31=$<BOOL:${UPDRAFT_WINDOWS31}> $<$<BOOL:${UPDRAFT_TEST_WIN31}>:UPDRAFT_TEST_WIN31>)
add_custom_command(TARGET setup POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_no_keys.py" ${CMAKE_NM} $<TARGET_FILE:setup>
  COMMAND ${CMAKE_STRIP} $<TARGET_FILE:setup>)

# What plain installers (.exe) begin with: one 32-bit program for Windows 95 to 11, with nothing of Updraft in its window.
file(WRITE "${_gen}/updraft/plain_setup/Export.h.in" "#pragma once\n#define UPDRAFT_PLAIN_SETUP_EXPORT\n#define UPDRAFT_PLAIN_SETUP_NO_EXPORT\n")
configure_file("${_gen}/updraft/plain_setup/Export.h.in" "${_gen}/updraft/plain_setup/Export.h" COPYONLY)
set(_plain "${CMAKE_CURRENT_SOURCE_DIR}/plain")
add_custom_command(OUTPUT plain/setup.ico VERBATIM DEPENDS plain/make_icon.py
  COMMAND ${CMAKE_COMMAND} -E make_directory plain COMMAND Python3::Interpreter "${_plain}/make_icon.py" plain/setup.ico)
set_source_files_properties(plain/setup.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/plain/setup.ico;${_plain}/setup.manifest;${_plain}/resource.h")
add_executable(plain-setup WIN32 plain/main.cpp plain/Arguments.cpp plain/Arguments.h plain/Calls.cpp plain/Calls.h plain/FolderChoice.cpp plain/FolderChoice.h plain/Job.cpp plain/Job.h
  plain/MenuEntry.cpp plain/MenuEntry.h plain/PlainWindow.cpp plain/PlainWindow.h plain/RegKey.cpp plain/RegKey.h plain/Remover.cpp plain/Remover.h plain/NewFile.cpp plain/Start.cpp plain/WinDisk.cpp plain/WinDisk.h plain/WinGround.cpp plain/WinGround.h
  plain/WinPlace.cpp plain/WinPlace.h plain/WinSource.cpp plain/WinSource.h plain/resource.h plain/setup.rc src/NtSystem.cpp src/Older.cpp src/SystemDll.cpp
  "${UPDRAFT_ROOT}/libs/plain_setup/src/FolderSwap.cpp" "${UPDRAFT_ROOT}/libs/plain_setup/src/SetupDisk.cpp" "${UPDRAFT_ROOT}/libs/plain_setup/src/SetupList.cpp"
  "${UPDRAFT_ROOT}/libs/plain_setup/src/SetupPayload.cpp" "${UPDRAFT_ROOT}/libs/plain_setup/src/SetupRun.cpp")
target_include_directories(plain-setup PRIVATE plain src "${UPDRAFT_ROOT}/libs/plain_setup/include" "${CMAKE_CURRENT_BINARY_DIR}/plain")
target_link_libraries(plain-setup PRIVATE updraft_legacy_core gdi32 advapi32 shell32 ole32 uuid -Wl,-e,_updraft_start)
target_compile_definitions(plain-setup PRIVATE UPDRAFT_NT=0 UPDRAFT_WINDOWS31=0)
target_compile_options(plain-setup PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wno-cast-function-type>)
add_custom_command(TARGET plain-setup POST_BUILD VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/oldsystems/check_no_keys.py" ${CMAKE_NM} $<TARGET_FILE:plain-setup>
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/win9x/check_imports.py" $<TARGET_FILE:plain-setup>
  COMMAND Python3::Interpreter "${_plain}/late_crtdll.py" $<TARGET_FILE:plain-setup> ${CMAKE_NM}
  COMMAND ${CMAKE_STRIP} $<TARGET_FILE:plain-setup>)

if(UPDRAFT_WINDOWS31)
  include("${UPDRAFT_ROOT}/cmake/Windows16.cmake")
  updraft_windows16(updraft3 "${CMAKE_CURRENT_SOURCE_DIR}/src/client.rc" UPDRAFT9.EXE)   # as DOS shortens updraft9x.exe
  updraft_windows16(updrwin3 "${CMAKE_CURRENT_SOURCE_DIR}/window/window.rc" UPDRAFT.EXE)
  updraft_windows16(updkeep3 "${CMAKE_CURRENT_SOURCE_DIR}/keeper/keeper.rc" UPDKEEP.EXE)
  updraft_windows16(uninst3 "${CMAKE_CURRENT_SOURCE_DIR}/setup/setup.rc" UNINST.EXE)
  updraft_windows16(setup31 "${CMAKE_CURRENT_SOURCE_DIR}/setup/setup.rc" setup)
  get_property(_all GLOBAL PROPERTY UPDRAFT_WINDOWS16)
  add_custom_target(windows16 ALL DEPENDS ${_all})
endif()

add_executable(testsetup test/testsetup.c)   # run by the tests on Windows 95 in place of a vendor's installer
add_executable(drive test/drive.c)           # presses keys in the window there and takes pictures
target_link_libraries(drive PRIVATE gdi32)

# Checked on every build, for the NT programs too: Windows 95 has every function they need. To let them use a new function,
# configure with -DUPDRAFT9X_DLLS="--dlls;<folder of Windows 95's system DLLs>", which updates the list.
set(_programs updraft9x updraft-window updraftnt updraft-window-nt setup plain-setup)
set(_files "")
foreach(_p IN LISTS _programs)
  list(APPEND _files $<TARGET_FILE:${_p}>)
endforeach()
add_custom_target(imports ALL DEPENDS ${_programs} VERBATIM
  COMMAND Python3::Interpreter "${UPDRAFT_ROOT}/tools/win9x/check_imports.py" ${UPDRAFT9X_DLLS} ${_files})
