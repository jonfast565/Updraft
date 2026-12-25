# Services, processes and the system's log of one machine, live: what is asked and answered, and both ends of its encrypted session;
# and the processes of this computer, which the agent and the window of whoever sits there share.
# Standard C++20. How a system's services and log are asked is the agent's (manage::Machine).
updraft_add_library(manage
  SOURCES include/updraft/manage/Items.h include/updraft/manage/Machine.h include/updraft/manage/Wire.h include/updraft/manage/HostSession.h
          include/updraft/manage/ViewerSession.h src/Items.cpp src/Wire.cpp src/HostSession.cpp src/ViewerSession.cpp
          include/updraft/manage/ProcessTable.h src/ProcessTable.cpp src/ProcessWindows.cpp
  PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::session)
if(WIN32)
  target_link_libraries(updraft_manage PRIVATE advapi32 psapi user32)   # ProcessWindows.cpp
endif()
