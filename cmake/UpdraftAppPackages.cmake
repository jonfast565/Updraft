# Updraft's other programs as packages, by which agents keep them up to date (agent::OwnParts, docs/self-update.md). On Windows the installers
# make theirs (UpdraftWindowsInstaller.cmake). Everything this system can build at once: cmake --build BUILD --target updraft_release_packages
#   target                          on a Mac                                      on Linux
#   updraft_window_package          updraft-window-<version>-<platform>.dmg       .upkg
#   updraft_fleet_package           updraft-fleet-<version>-<platform>.dmg        .upkg    the console, updraftctl and the server it sets up
#   updraft_fleet_server_package    -                                             .upkg    the server for a whole computer
# A Mac's apps are disk images because a package holds no links, and Qt's frameworks are made of them.
get_target_property(_qmake Qt6::qmake IMPORTED_LOCATION)
get_filename_component(_qt_bin "${_qmake}" DIRECTORY)
get_filename_component(_qt "${_qt_bin}" DIRECTORY)
set(_out "${CMAKE_BINARY_DIR}/app-packages")
set(_packages updraft_agent_package)

function(updraft_library_folders out)
  set(folders "")
  foreach(target IN LISTS ARGN)
    set(own "")
    updraft_own_libraries(${target} own)
    foreach(library IN LISTS own)
      list(APPEND folders "$<TARGET_FILE_DIR:${library}>")
    endforeach()
  endforeach()
  list(REMOVE_DUPLICATES folders)
  set(${out} "${folders}" PARENT_SCOPE)
endfunction()

# A program with every library it needs beside it: <dir>/bin, <dir>/lib and a file `version`. The console carries the fleet server like this.
updraft_library_folders(_server_folders updraft-fleet-server)
set(_carried "${_out}/fleet-server")
set(_carry COMMAND ${CMAKE_COMMAND} "-DPROGRAMS=$<TARGET_FILE:updraft-fleet-server>" "-DOUT=${_carried}" "-DVERSION=${PROJECT_VERSION}"
                                    "-DLIBRARIES=${_server_folders}" "-DIDENTITY=${UPDRAFT_CODESIGN_IDENTITY}" -P "${PROJECT_SOURCE_DIR}/cmake/PackageProgram.cmake")

if(APPLE)
  find_program(UPDRAFT_MACDEPLOYQT macdeployqt HINTS "${_qt_bin}" NO_DEFAULT_PATH)
  if(NOT UPDRAFT_MACDEPLOYQT)
    message(STATUS "No packages of the window and the console: macdeployqt is not in ${_qt_bin}")
    return()
  endif()
  function(updraft_mac_package target app name)
    cmake_parse_arguments(A "" "CARRY" "PROGRAMS;BEFORE" ${ARGN})
    updraft_library_folders(folders ${app} ${A_PROGRAMS})
    set(programs "")
    foreach(program IN LISTS A_PROGRAMS)
      list(APPEND programs "$<TARGET_FILE:${program}>")
    endforeach()
    add_custom_target(${target} ${A_BEFORE}
      COMMAND ${CMAKE_COMMAND} "-DAPP=$<TARGET_BUNDLE_DIR:${app}>" "-DNAME=$<TARGET_BUNDLE_DIR_NAME:${app}>" "-DWORK=${_out}/${name}" "-DIMAGE=${CMAKE_BINARY_DIR}/${name}-${PROJECT_VERSION}-${_platform}.dmg"
              "-DDEPLOY=${UPDRAFT_MACDEPLOYQT}" "-DIDENTITY=${UPDRAFT_CODESIGN_IDENTITY}" "-DPROGRAMS=${programs}" "-DLIBRARIES=${folders}" "-DCARRY=${A_CARRY}"
              -P "${PROJECT_SOURCE_DIR}/cmake/PackageMacApp.cmake"
      DEPENDS ${app} ${A_PROGRAMS}
      COMMENT "Building ${name} as a disk image"
      VERBATIM)
  endfunction()
  updraft_mac_package(updraft_window_package updraft updraft-window)
  updraft_mac_package(updraft_fleet_package updraft-fleet updraft-fleet PROGRAMS updraftctl CARRY "${_carried}" BEFORE ${_carry})
  add_dependencies(updraft_fleet_package updraft-fleet-server)
  list(APPEND _packages updraft_window_package updraft_fleet_package)
else()
  # <name>: installer/<name>.uds.in; the programs with what they need, as the server above.
  function(updraft_linux_package target name)
    cmake_parse_arguments(A "QT" "CARRY" "PROGRAMS;BEFORE" ${ARGN})
    set(dir "${_out}/${name}")
    set(programs "")
    foreach(program IN LISTS A_PROGRAMS)
      list(APPEND programs "$<TARGET_FILE:${program}>")
    endforeach()
    updraft_library_folders(folders ${A_PROGRAMS})
    set(qt "")
    if(A_QT)
      set(qt "-DQT=${_qt}")
    endif()
    configure_file("${PROJECT_SOURCE_DIR}/installer/${name}-linux.uds.in" "${dir}.uds" @ONLY)
    add_custom_target(${target} ${A_BEFORE}
      COMMAND ${CMAKE_COMMAND} "-DPROGRAMS=${programs}" "-DOUT=${dir}" "-DVERSION=${PROJECT_VERSION}" "-DLIBRARIES=${folders}" ${qt} "-DCARRY=${A_CARRY}" -P "${PROJECT_SOURCE_DIR}/cmake/PackageProgram.cmake"
      COMMAND updraftctl package "${dir}.uds" --payload "${dir}" --platform ${_platform} -o "${CMAKE_BINARY_DIR}/${name}-${PROJECT_VERSION}-${_platform}.upkg"
      DEPENDS updraftctl ${A_PROGRAMS}
      COMMENT "Building ${name} as a package"
      VERBATIM)
  endfunction()
  updraft_linux_package(updraft_window_package updraft-window PROGRAMS updraft QT)
  updraft_linux_package(updraft_fleet_package updraft-fleet PROGRAMS updraft-fleet updraftctl QT CARRY "${_carried}" BEFORE ${_carry})
  add_dependencies(updraft_fleet_package updraft-fleet-server)
  updraft_linux_package(updraft_fleet_server_package updraft-fleet-server PROGRAMS updraft-fleet-server)
  list(APPEND _packages updraft_window_package updraft_fleet_package updraft_fleet_server_package)
endif()
add_custom_target(updraft_release_packages DEPENDS ${_packages})
