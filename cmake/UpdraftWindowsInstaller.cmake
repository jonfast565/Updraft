# Windows installers for the agent, the fleet console and the fleet server: for each, a single-file .exe and an .msi,
# both made from one staged payload (bin/, and etc/ for the agent).
#   .exe  installer/<product>.uds.in packaged by `updraftctl package` and wrapped by `updraftctl sfx` around
#         updraft-setup-static (silent: /S); its uninstall entry runs the same stub with --uninstall
#   .msi  installer/<product>.wxs built by WiX 7 (`wix`, found on PATH or in %USERPROFILE%\.dotnet\tools; set
#         UPDRAFT_WIX to point at it); its licence must have been accepted once on the machine: `wix eula accept wix7`
#
#   product        targets                                                     files
#   agent          updraft_windows_installer, updraft_agent_msi                UpdraftSetup-*.exe, UpdraftAgent-*.msi
#   fleet console  updraft_fleet_installer, updraft_fleet_msi                  UpdraftFleetSetup-*.exe, UpdraftFleet-*.msi
#   fleet server   updraft_fleet_server_installer, updraft_fleet_server_msi    UpdraftFleetServerSetup-*.exe, UpdraftFleetServer-*.msi
#
# Only meaningful on Windows (it needs the Windows build of every binary), and only enabled when
#   -DUPDRAFT_WINDOWS_INSTALLER=ON  (which requires -DUPDRAFT_WINDOWS_SUPPORT=ON so the installer can really write
#   the registry, shortcuts and the service when it runs).
#
# Everything except the final run can be exercised anywhere: tests/installer/tst_installer.cpp compiles the scripts
# and runs the agent's against the sandboxed registry.

set(UPDRAFT_VERSION "${PROJECT_VERSION}")

# The platform the packages are for, from the target architecture: windows-arm64 or windows-x64.
if(VCPKG_TARGET_TRIPLET MATCHES "^arm64" OR (NOT VCPKG_TARGET_TRIPLET AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$"))   # x64 is also built on an Arm computer
  set(UPDRAFT_WINDOWS_PLATFORM windows-arm64)
  set(_wix_arch arm64)
else()
  set(UPDRAFT_WINDOWS_PLATFORM windows-x64)
  set(_wix_arch x64)
endif()

# windeployqt, or the WINDEPLOYQT the Qt install set (aqt's cross installs give a .cmd wrapper).
if(NOT UPDRAFT_WINDEPLOYQT AND DEFINED ENV{WINDEPLOYQT})
  set(UPDRAFT_WINDEPLOYQT "$ENV{WINDEPLOYQT}" CACHE FILEPATH "windeployqt, or a wrapper that runs it")
endif()
find_program(UPDRAFT_WINDEPLOYQT windeployqt HINTS "${Qt6_DIR}/../../../bin" "${QT6_INSTALL_PREFIX}/bin")
if(NOT UPDRAFT_WINDEPLOYQT)
  message(FATAL_ERROR "windeployqt not found: set UPDRAFT_WINDEPLOYQT (the agent and console installers need Qt's DLLs).")
endif()
# A .cmd wrapper runs in its own cmd: started bare inside the build step's command chain, a batch file never returns.
if(UPDRAFT_WINDEPLOYQT MATCHES "\\.(cmd|bat)$")
  set(_windeployqt cmd /c "${UPDRAFT_WINDEPLOYQT}")
else()
  set(_windeployqt "${UPDRAFT_WINDEPLOYQT}")
endif()

# Optional code signing, run after the package is appended, e.g.
#   -DUPDRAFT_SIGN_COMMAND="signtool sign /fd SHA256 /a /tr http://timestamp.digicert.com /td SHA256 {file}"
set(UPDRAFT_SIGN_COMMAND "" CACHE STRING "Command that signs the installers in place; {file} is the installer path")
set(_sign_args "")
if(UPDRAFT_SIGN_COMMAND)
  set(_sign_args --sign-cmd "${UPDRAFT_SIGN_COMMAND}")
endif()

find_program(UPDRAFT_WIX wix HINTS "$ENV{USERPROFILE}/.dotnet/tools")
if(NOT UPDRAFT_WIX)
  message(STATUS "WiX not found: no .msi targets (dotnet tool install --global wix --version 7.*)")
endif()

# updraft_windows_installers(<key> SCRIPT <uds.in> WXS <wxs> COMPONENT <install component> EXE_TARGET <t> MSI_TARGET <t>
#                            EXE_NAME <base> MSI_NAME <base> [QT_APP <exe in bin>] [SAMPLE] DEPENDS <targets...>)
function(updraft_windows_installers key)
  cmake_parse_arguments(A "SAMPLE" "SCRIPT;WXS;COMPONENT;EXE_TARGET;MSI_TARGET;EXE_NAME;MSI_NAME;QT_APP" "DEPENDS" ${ARGN})
  set(_dir "${CMAKE_BINARY_DIR}/installer/${key}")
  set(_stage "${_dir}/payload")
  set(_suffix "${PROJECT_VERSION}-${UPDRAFT_WINDOWS_PLATFORM}")
  configure_file("${PROJECT_SOURCE_DIR}/installer/${A_SCRIPT}" "${_dir}/${key}.uds" @ONLY)

  # The payload: the shared libraries, the MSVC runtime and the setup stub (the default component), the product's own
  # programs, then Qt's DLLs for its window when it has one.
  set(_steps
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${_stage}"
    COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}" --prefix "${_stage}" --config $<CONFIG> --component Unspecified
    COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}" --prefix "${_stage}" --config $<CONFIG> --component ${A_COMPONENT}
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/installer/licences" "${_stage}/bin/licences")
  if(A_SAMPLE)
    list(APPEND _steps
      COMMAND ${CMAKE_COMMAND} -E make_directory "${_stage}/etc"
      COMMAND ${CMAKE_COMMAND} -E copy "${PROJECT_SOURCE_DIR}/installer/payload-sample/etc/agent.json.sample" "${_stage}/etc/agent.json.sample")
  endif()
  if(A_QT_APP)
    list(APPEND _steps COMMAND ${CMAKE_COMMAND} "-DBIN=${_stage}/bin" "-DAPP=${A_QT_APP}" -P "${PROJECT_SOURCE_DIR}/cmake/DeployQt.cmake" --
                               ${_windeployqt} --release --no-translations --no-system-d3d-compiler --no-compiler-runtime)
  endif()
  add_custom_target(${key}_payload ${_steps}
    DEPENDS updraft-setup-static ${A_DEPENDS}
    COMMENT "Staging the ${key} installer payload in ${_stage}"
    VERBATIM)

  set(_exe "${CMAKE_BINARY_DIR}/${A_EXE_NAME}-${_suffix}.exe")
  add_custom_target(${A_EXE_TARGET}
    COMMAND updraftctl package "${_dir}/${key}.uds" --payload "${_stage}" --platform ${UPDRAFT_WINDOWS_PLATFORM} -o "${_dir}/${key}.upkg"
    COMMAND updraftctl sfx "${_dir}/${key}.upkg" --stub "$<TARGET_FILE:updraft-setup-static>" -o "${_exe}" ${_sign_args}
    DEPENDS ${key}_payload updraftctl
    COMMENT "Building ${_exe}"
    VERBATIM)

  if(NOT UPDRAFT_WIX)
    return()
  endif()
  set(_msi "${CMAKE_BINARY_DIR}/${A_MSI_NAME}-${_suffix}.msi")
  set(_msi_sign "")
  if(UPDRAFT_SIGN_COMMAND)
    string(REPLACE "{file}" "${_msi}" _line "${UPDRAFT_SIGN_COMMAND}")
    separate_arguments(_cmd WINDOWS_COMMAND "${_line}")
    set(_msi_sign COMMAND ${_cmd})
  endif()
  add_custom_target(${A_MSI_TARGET}
    COMMAND "${UPDRAFT_WIX}" build "${PROJECT_SOURCE_DIR}/installer/${A_WXS}" -arch ${_wix_arch}
            -d "Version=${PROJECT_VERSION}" -d "Payload=${_stage}" -o "${_msi}"
    ${_msi_sign}
    DEPENDS ${key}_payload "${PROJECT_SOURCE_DIR}/installer/${A_WXS}"
    COMMENT "Building ${_msi}"
    VERBATIM)
endfunction()

updraft_windows_installers(agent SCRIPT updraft.uds.in WXS updraft-agent.wxs COMPONENT agent SAMPLE QT_APP updraft.exe
  EXE_TARGET updraft_windows_installer MSI_TARGET updraft_agent_msi EXE_NAME UpdraftSetup MSI_NAME UpdraftAgent
  DEPENDS updraftd updraftctl updraft updraft-swap updraft-desk updraft-setup)
updraft_windows_installers(fleet SCRIPT updraft-fleet.uds.in WXS updraft-fleet.wxs COMPONENT console QT_APP updraft-fleet.exe
  EXE_TARGET updraft_fleet_installer MSI_TARGET updraft_fleet_msi EXE_NAME UpdraftFleetSetup MSI_NAME UpdraftFleet
  DEPENDS updraft-fleet updraft-packager updraft-ide updraftctl)
updraft_windows_installers(fleet_server SCRIPT updraft-fleet-server.uds.in WXS updraft-fleet-server.wxs COMPONENT server
  EXE_TARGET updraft_fleet_server_installer MSI_TARGET updraft_fleet_server_msi EXE_NAME UpdraftFleetServerSetup
  MSI_NAME UpdraftFleetServer DEPENDS updraft-fleet-server)
message(STATUS "Windows installer targets enabled for the agent, the fleet console and the fleet server (${UPDRAFT_WINDOWS_PLATFORM})")
