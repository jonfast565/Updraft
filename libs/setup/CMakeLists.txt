updraft_add_library(setup STATIC_TWIN
  SOURCES include/updraft/setup/PageAnswer.h include/updraft/setup/LoadedPackage.h include/updraft/setup/SetupOptions.h include/updraft/setup/LoggingHost.h include/updraft/setup/SetupSession.h include/updraft/setup/Elevation.h include/updraft/setup/ElevatedInstall.h
          include/updraft/setup/ActivationClient.h include/updraft/setup/ActivationOutcome.h
          src/SetupOptions.cpp src/LoggingHost.cpp src/RecordFile.cpp src/SetupSession.cpp src/InstallRecord.cpp src/PackageLoad.cpp src/PageAnswers.cpp src/Elevation.cpp src/ElevatedInstall.cpp src/ActivationClient.cpp
  PUBLIC_LIBS Updraft::uds_runtime Updraft::uds_lang Updraft::package Updraft::model Updraft::io
  PRIVATE_LIBS Updraft::io_curl)
if(UPDRAFT_WINDOWS_SUPPORT AND WIN32)
  foreach(t updraft_setup updraft_setup_static)
    target_compile_definitions(${t} PRIVATE UPDRAFT_WINDOWS_SUPPORT)
    target_link_libraries(${t} PRIVATE shell32)
  endforeach()
endif()
if(UPDRAFT_SETUP_ROOT)
  file(READ "${UPDRAFT_SETUP_ROOT}" _root)
  if(NOT _root MATCHES "-----BEGIN CERTIFICATE-----([A-Za-z0-9+/= \r\n]+)-----END CERTIFICATE-----")
    message(FATAL_ERROR "UPDRAFT_SETUP_ROOT must be the fleet's root certificate (root.pem of `updraftctl cert root`)")
  endif()
  string(REGEX REPLACE "[ \r\n]" "" _root "${CMAKE_MATCH_1}")
  foreach(t updraft_setup updraft_setup_static)
    target_compile_definitions(${t} PRIVATE UPDRAFT_SETUP_ROOT="${_root}")
  endforeach()
endif()
