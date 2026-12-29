# Windows installers, and the packages that Updraft updates itself with. Both are made from one staged payload for each
# program (bin/, and etc/ for the agent), built/installer/<program>/payload.
#
#   target                       files
#   updraft_msi                  Updraft-*.msi: the agent with its window, and Updraft Fleet as a feature to tick (installer/updraft.wxs)
#   updraft_fleet_server_msi     UpdraftFleetServer-*.msi (installer/updraft-fleet-server.wxs)
#   updraft_old_msi              Updraft-*-windows-2000-to-8.1.msi: the client for old Windows (installer/updraft-old.wxs). Its programs come from a
#                                compiler of their own: -DUPDRAFT_OLD_WINDOWS_CLIENT=<nt folder of a build of apps/updraft9x>
#   updraft_windows_packages     installer/<program>/<program>.upkg, for programs that did not come by an .msi (installer/<product>.uds.in)
#
# The .msi files are built by WiX 5 with its UI extension (`wix`, found on PATH or in %USERPROFILE%\.dotnet\tools; set
# UPDRAFT_WIX to point at it). Later versions of WiX have a licence to accept or to pay for.
#
# Only meaningful on Windows (it needs the Windows build of every binary), and only enabled when
#   -DUPDRAFT_WINDOWS_INSTALLER=ON  (which requires -DUPDRAFT_WINDOWS_SUPPORT=ON so the installer can really write
#   the registry, shortcuts and the service when it runs).
#
# Everything except the final run can be exercised anywhere: tests/installer/TstInstaller.cpp compiles the scripts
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

# The help for Windows' own viewer, beside each program with a window. chmcmd makes it on the Mac (UpdraftHelpBook.cmake); without it the
# programs show the help in a window of their own.
set(UPDRAFT_HELP_CHM "" CACHE FILEPATH "Updraft.chm, made on a Mac by the target updraft_help_chm")

# Optional code signing, e.g.
#   -DUPDRAFT_SIGN_COMMAND="signtool sign /fd SHA256 /a /tr http://timestamp.digicert.com /td SHA256 {file}"
set(UPDRAFT_SIGN_COMMAND "" CACHE STRING "Command that signs the installers in place; {file} is the installer path")

find_program(UPDRAFT_WIX wix HINTS "$ENV{USERPROFILE}/.dotnet/tools")
if(NOT UPDRAFT_WIX)
  message(STATUS "WiX not found: no .msi targets (dotnet tool install --global wix --version 5.0.2)")
endif()

# updraft_windows_payload(<key> SCRIPT <uds.in> COMPONENT <install component> [QT_APP <exe in bin>] [SAMPLE] DEPENDS <targets...>)
# Targets <key>_payload and <key>_package.
function(updraft_windows_payload key)
  cmake_parse_arguments(A "SAMPLE" "SCRIPT;COMPONENT;QT_APP" "DEPENDS" ${ARGN})
  set(_dir "${CMAKE_BINARY_DIR}/installer/${key}")
  set(_stage "${_dir}/payload")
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
  if(A_QT_APP AND UPDRAFT_HELP_CHM)
    list(APPEND _steps COMMAND ${CMAKE_COMMAND} -E copy "${UPDRAFT_HELP_CHM}" "${_stage}/bin/Updraft.chm")
  endif()
  if(A_QT_APP)
    list(APPEND _steps COMMAND ${CMAKE_COMMAND} "-DBIN=${_stage}/bin" "-DAPP=${A_QT_APP}" -P "${PROJECT_SOURCE_DIR}/cmake/DeployQt.cmake" --
                               ${_windeployqt} --release --no-translations --no-system-d3d-compiler --no-compiler-runtime)
  endif()
  add_custom_target(${key}_payload ${_steps}
    DEPENDS updraft-setup-static ${A_DEPENDS}
    COMMENT "Staging the ${key} installer payload in ${_stage}"
    VERBATIM)

  add_custom_target(${key}_package
    COMMAND updraftctl package "${_dir}/${key}.uds" --payload "${_stage}" --platform ${UPDRAFT_WINDOWS_PLATFORM} -o "${_dir}/${key}.upkg"
    DEPENDS ${key}_payload updraftctl
    COMMENT "Building ${_dir}/${key}.upkg"
    VERBATIM)
endfunction()

# updraft_windows_msi(<target> <wxs> <file's base name> <payload keys...>): the first one is Payload to WiX, a second one Fleet.
function(updraft_windows_msi target wxs base)
  if(NOT UPDRAFT_WIX)
    return()
  endif()
  set(_msi "${CMAKE_BINARY_DIR}/${base}-${PROJECT_VERSION}-${UPDRAFT_WINDOWS_PLATFORM}.msi")
  set(_names Payload Fleet)
  set(_defines "")
  set(_payloads "")
  foreach(key IN LISTS ARGN)
    list(POP_FRONT _names _name)
    list(APPEND _defines -d "${_name}=${CMAKE_BINARY_DIR}/installer/${key}/payload")
    list(APPEND _payloads ${key}_payload)
  endforeach()
  set(_sign "")
  if(UPDRAFT_SIGN_COMMAND)
    string(REPLACE "{file}" "${_msi}" _line "${UPDRAFT_SIGN_COMMAND}")
    separate_arguments(_cmd WINDOWS_COMMAND "${_line}")
    set(_sign COMMAND ${_cmd})
  endif()
  add_custom_target(${target}
    COMMAND "${UPDRAFT_WIX}" build "${PROJECT_SOURCE_DIR}/installer/${wxs}" -ext WixToolset.UI.wixext -arch ${_wix_arch}
            -d "Version=${PROJECT_VERSION}" ${_defines} -o "${_msi}"
    ${_sign}
    DEPENDS ${_payloads} "${PROJECT_SOURCE_DIR}/installer/${wxs}"
    COMMENT "Building ${_msi}"
    VERBATIM)
endfunction()

updraft_windows_payload(agent SCRIPT updraft.uds.in COMPONENT agent SAMPLE QT_APP updraft.exe
  DEPENDS updraftd updraftctl updraft updraft-swap updraft-desk updraft-setup)
updraft_windows_payload(fleet SCRIPT updraft-fleet.uds.in COMPONENT console QT_APP updraft-fleet.exe
  DEPENDS updraft-fleet updraft-packager updraft-ide updraftctl)
updraft_windows_payload(fleet_server SCRIPT updraft-fleet-server.uds.in COMPONENT server DEPENDS updraft-fleet-server)
add_custom_target(updraft_windows_packages DEPENDS agent_package fleet_package fleet_server_package)
updraft_windows_msi(updraft_msi updraft.wxs Updraft agent fleet)
updraft_windows_msi(updraft_fleet_server_msi updraft-fleet-server.wxs UpdraftFleetServer fleet_server)
set(UPDRAFT_OLD_WINDOWS_CLIENT "" CACHE PATH "Folder with updraftnt.exe, Updraft.exe, its help and roots.pem, for updraft_old_msi")
if(UPDRAFT_WIX AND UPDRAFT_OLD_WINDOWS_CLIENT)
  set(_old "${CMAKE_BINARY_DIR}/Updraft-${PROJECT_VERSION}-windows-2000-to-8.1.msi")
  add_custom_target(updraft_old_msi
    COMMAND "${UPDRAFT_WIX}" build "${PROJECT_SOURCE_DIR}/installer/updraft-old.wxs" -ext WixToolset.UI.wixext -arch x86
            -d "Version=${PROJECT_VERSION}" -d "Client=${UPDRAFT_OLD_WINDOWS_CLIENT}"
            -d "Licences=${PROJECT_SOURCE_DIR}/installer/licences/THIRD-PARTY.txt" -o "${_old}"
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${PROJECT_SOURCE_DIR}/installer/check-old-msi.ps1" "${_old}"
    DEPENDS "${PROJECT_SOURCE_DIR}/installer/updraft-old.wxs" "${PROJECT_SOURCE_DIR}/installer/check-old-msi.ps1"
    COMMENT "Building ${_old}"
    VERBATIM)
endif()
message(STATUS "Windows installer targets enabled (${UPDRAFT_WINDOWS_PLATFORM})")
