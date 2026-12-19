updraft_add_library(setup STATIC_TWIN
  SOURCES include/updraft/setup/SetupOptions.h include/updraft/setup/SetupSession.h include/updraft/setup/Elevation.h
          include/updraft/setup/ActivationClient.h
          src/SetupOptions.cpp src/SetupSession.cpp src/Elevation.cpp src/ActivationClient.cpp
  PUBLIC_LIBS Updraft::uds_runtime Updraft::uds_lang Updraft::package Updraft::core Updraft::io Qt6::Core Qt6::Network
  PRIVATE_LIBS Updraft::io_curl)
if(UPDRAFT_WINDOWS_SUPPORT AND WIN32)
  foreach(t updraft_setup updraft_setup_static)
    target_compile_definitions(${t} PRIVATE UPDRAFT_WINDOWS_SUPPORT)
    target_link_libraries(${t} PRIVATE shell32)
  endforeach()
endif()
if(UPDRAFT_SETUP_PUBLIC_KEY)
  if(NOT UPDRAFT_SETUP_PUBLIC_KEY MATCHES "^[A-Za-z0-9+/]+=*$")
    message(FATAL_ERROR "UPDRAFT_SETUP_PUBLIC_KEY must be the base64 text of an Ed25519 public key (the .pub file)")
  endif()
  foreach(t updraft_setup updraft_setup_static)
    target_compile_definitions(${t} PRIVATE UPDRAFT_SETUP_PUBLIC_KEY="${UPDRAFT_SETUP_PUBLIC_KEY}")
  endforeach()
endif()
