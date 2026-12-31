# Services, processes and the system's log of one machine, live: what is asked and answered, and both ends of its encrypted session;
# and the processes of this computer, which the agent and the window of whoever sits there share.
# Standard C++20. How a system's services and log are asked is the agent's (manage::Machine).
# The system's own list of processes: a class for each, built where it belongs.
if(WIN32)
  set(_system src/system/WindowsProcesses.cpp src/WindowsProcess.cpp)
elseif(APPLE)
  set(_system src/system/PosixProcesses.cpp src/system/MacProcesses.cpp src/MacProcess.cpp)
elseif(HAIKU)
  set(_system src/system/PosixProcesses.cpp src/system/HaikuProcesses.h)
else()
  set(_system src/system/PosixProcesses.cpp src/system/LinuxProcesses.cpp)
endif()
updraft_add_library(manage
  SOURCES ${_system} src/system/ProcessSource.cpp
          include/updraft/manage/AtStart.h include/updraft/manage/Limits.h include/updraft/manage/LogFilter.h include/updraft/manage/LogLevel.h include/updraft/manage/LogLine.h include/updraft/manage/Process.h include/updraft/manage/Service.h include/updraft/manage/ServiceOp.h include/updraft/manage/ServiceState.h include/updraft/manage/Words.h include/updraft/manage/Machine.h include/updraft/manage/Messages.h include/updraft/manage/Wire.h include/updraft/manage/HostSession.h
          include/updraft/manage/ViewerSession.h src/Limits.cpp src/LogFilter.cpp src/Words.cpp src/Decode.cpp src/Encode.cpp src/Wire.cpp src/HostSession.cpp src/ViewerSession.cpp
          include/updraft/manage/ProcessTable.h src/Proc.cpp src/ProcessTable.cpp
  PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::session)
if(WIN32)
  target_link_libraries(updraft_manage PRIVATE advapi32 psapi user32)   # ProcessWindows.cpp
endif()
