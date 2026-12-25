# Services, processes and the system's log of one machine, live: what is asked and answered, and both ends of its encrypted session.
# Standard C++20. How a system is asked is the agent's (manage::Machine).
updraft_add_library(manage
  SOURCES include/updraft/manage/Items.h include/updraft/manage/Machine.h include/updraft/manage/Wire.h include/updraft/manage/HostSession.h
          include/updraft/manage/ViewerSession.h src/Items.cpp src/Wire.cpp src/HostSession.cpp src/ViewerSession.cpp
  PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::session)
