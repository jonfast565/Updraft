# Both ends of a live session with the files of one machine: the agent's, which answers and lets its queue work, and the console's,
# which keeps its own half of each transfer, so that one goes on where it stopped. Standard C++20, with threads; what is said is in libs/files.
updraft_add_library(file_session
  SOURCES include/updraft/file_session/HostSession.h include/updraft/file_session/MutexLatch.h include/updraft/file_session/Transfers.h include/updraft/file_session/ViewerSession.h src/HostSession.cpp src/Transfers.cpp src/ViewerSession.cpp
  PUBLIC_LIBS Updraft::base Updraft::files Updraft::fleet Updraft::session)
