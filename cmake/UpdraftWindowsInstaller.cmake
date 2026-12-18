# Builds "UpdraftSetup-<version>.exe": a single-file installer for Updraft itself, made with Updraft's own tooling
# (the UDS script installer/updraft.uds.in packaged by `updraftctl package` and wrapped by `updraftctl sfx`).
#
# Only meaningful on Windows (it needs the Windows build of every binary), and only enabled when
#   -DUPDRAFT_WINDOWS_INSTALLER=ON  (which requires -DUPDRAFT_WINDOWS_SUPPORT=ON so the installer can really write
#   the registry, shortcuts and the service when it runs).
#
# Everything except the final run can be exercised anywhere: tests/installer/tst_installer.cpp compiles the same
# script for windows-x64 and runs it against the sandboxed registry.

set(UPDRAFT_VERSION "${PROJECT_VERSION}")
configure_file("${PROJECT_SOURCE_DIR}/installer/updraft.uds.in" "${CMAKE_BINARY_DIR}/installer/updraft.uds" @ONLY)

set(_stage "${CMAKE_BINARY_DIR}/installer/payload")
set(_installer "${CMAKE_BINARY_DIR}/UpdraftSetup-${PROJECT_VERSION}.exe")

# 1. Stage bin/ with `cmake --install` (executables + shared libraries), then let windeployqt add Qt's DLLs/plugins.
find_program(UPDRAFT_WINDEPLOYQT windeployqt HINTS "${Qt6_DIR}/../../../bin" "${QT6_INSTALL_PREFIX}/bin")
if(NOT UPDRAFT_WINDEPLOYQT)
  message(FATAL_ERROR "windeployqt not found: set UPDRAFT_WINDEPLOYQT (the installer payload needs Qt's DLLs).")
endif()

# Optional code signing, run after the package is appended, e.g.
#   -DUPDRAFT_SIGN_COMMAND="signtool sign /fd SHA256 /a /tr http://timestamp.digicert.com /td SHA256 {file}"
set(UPDRAFT_SIGN_COMMAND "" CACHE STRING "Command that signs the installer in place; {file} is the installer path")
set(_sign_args "")
if(UPDRAFT_SIGN_COMMAND)
  set(_sign_args --sign-cmd "${UPDRAFT_SIGN_COMMAND}")
endif()

add_custom_target(updraft_windows_installer
  COMMAND ${CMAKE_COMMAND} -E rm -rf "${_stage}"
  COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}" --prefix "${_stage}" --config $<CONFIG>
  COMMAND ${CMAKE_COMMAND} -E make_directory "${_stage}/etc"
  COMMAND ${CMAKE_COMMAND} -E copy "${PROJECT_SOURCE_DIR}/installer/payload-sample/etc/agent.json.sample" "${_stage}/etc/agent.json.sample"
  COMMAND "$<$<BOOL:${UPDRAFT_WINDEPLOYQT}>:${UPDRAFT_WINDEPLOYQT}>" --no-translations --no-system-d3d-compiler --dir "${_stage}/bin" "${_stage}/bin/updraft.exe"
  COMMAND updraftctl package "${CMAKE_BINARY_DIR}/installer/updraft.uds" --payload "${_stage}" --platform windows-x64
          -o "${CMAKE_BINARY_DIR}/installer/updraft.upkg"
  COMMAND updraftctl sfx "${CMAKE_BINARY_DIR}/installer/updraft.upkg" --stub "$<TARGET_FILE:updraft-setup>" -o "${_installer}" ${_sign_args}
  DEPENDS updraftctl updraft-setup updraft updraftd
  COMMENT "Building ${_installer}"
  VERBATIM)

message(STATUS "Windows installer target enabled: ${_installer}")
