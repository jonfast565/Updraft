add_executable(updraftd Daemon.cpp main.cpp GitHubSetupCommand.cpp GitHubSetupCommand.h KeepUpdatedCommand.cpp KeepUpdatedCommand.h ProxmoxSetupCommand.cpp ProxmoxSetupCommand.h ProtectDnsmasqCommand.cpp ProtectDnsmasqCommand.h
  HeldPackages.cpp HeldPackages.h ProcessHost.cpp ProcessHost.h ServiceSetup.cpp ServiceSetup.h)
updraft_program_version(updraftd "Updraft agent")
# Standard C++20 only: the agent links no Qt (tests/no_qt_links.cmake checks it).
target_link_libraries(updraftd PRIVATE Updraft::agent Updraft::io_curl Updraft::desk_net)
# How the system keeps the agent as a service (ServiceSetup) and what it does with the process (ProcessHost).
if(WIN32)
  target_sources(updraftd PRIVATE ServiceWin.cpp ServiceWin.h ScmProcessHost.cpp ScmProcessHost.h ScmServiceSetup.cpp ScmServiceSetup.h)
  target_link_libraries(updraftd PRIVATE advapi32 ole32 shell32 uuid)
else()
  target_sources(updraftd PRIVATE PosixProcessHost.cpp PosixProcessHost.h FileServiceSetup.cpp FileServiceSetup.h)
endif()
install(TARGETS updraftd RUNTIME DESTINATION bin COMPONENT agent)
if(MSVC)
  # A fresh Windows has no MSVC runtime: ship it beside the agent (app-local), or the loader's error waits unseen in a
  # first-logon command. The Universal CRT is part of Windows 10 and later.
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
  set(CMAKE_INSTALL_UCRT_LIBRARIES FALSE)
  include(InstallRequiredSystemLibraries)
  if(NOT CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
    message(FATAL_ERROR "updraftd: the MSVC runtime DLLs were not found (is the Visual Studio redistributable installed?)")
  endif()
  add_custom_command(TARGET updraftd POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} $<TARGET_FILE_DIR:updraftd>)
  install(PROGRAMS ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} DESTINATION bin)
endif()
