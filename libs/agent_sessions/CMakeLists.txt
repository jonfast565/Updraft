# The session at the machine's own screen: a class for each system, built where it belongs.
if(WIN32)
  set(_system src/system/WindowsScreen.cpp)
elseif(APPLE)
  set(_system src/system/MacScreen.cpp)
elseif(HAIKU)
  set(_system src/system/HaikuScreen.h)
else()
  set(_system src/system/LinuxScreen.cpp)
endif()
updraft_add_library(agent_sessions
  SOURCES ${_system} src/system/ScreenSession.cpp
         
 src/LiveSessions.cpp include/updraft/agent_sessions/LiveSessions.h




          src/DeskBroker.cpp include/updraft/agent_sessions/DeskBroker.h src/ConsoleUser.cpp include/updraft/agent_sessions/ConsoleUser.h src/SessionApp.cpp include/updraft/agent_sessions/SessionApp.h src/SessionHelper.cpp include/updraft/agent_sessions/SessionHelper.h
          src/SessionBroker.cpp include/updraft/agent_sessions/SessionAccess.h include/updraft/agent_sessions/SessionBroker.h src/TerminalBroker.cpp include/updraft/agent_sessions/TerminalBroker.h src/SessionEnding.cpp include/updraft/agent_sessions/SessionEnding.h
          src/ManageBroker.cpp include/updraft/agent_sessions/ManageBroker.h
          src/FilesBroker.cpp include/updraft/agent_sessions/FilesBroker.h
  PUBLIC_LIBS Updraft::base Updraft::file_session Updraft::agent_run Updraft::machine_care Updraft::agent_config Updraft::fleet Updraft::sealed
              Updraft::ipc Updraft::io Updraft::terminal Updraft::manage Updraft::mac_apps)
if(WIN32)
  target_link_libraries(updraft_agent_sessions PRIVATE advapi32 wtsapi32 userenv)
endif()
