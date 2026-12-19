# Standard C++20 only: the JSON-lines protocol and the blocking client for command-line tools. The Qt server and
# event-driven client live in libs/ipc_qt.
updraft_add_library(ipc
  SOURCES include/updraft/ipc/Protocol.h src/Protocol.cpp include/updraft/ipc/Client.h src/Client.cpp
  PUBLIC_LIBS Updraft::base)
