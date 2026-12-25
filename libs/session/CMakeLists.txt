# Both ends of a live session with one machine, up to what is said in it: who it is, the keys, the time limits, the end. Terminals and
# services and logs are built on it. Standard C++20; the agent links it.
updraft_add_library(session
  SOURCES include/updraft/session/HostLine.h include/updraft/session/ViewerLine.h src/HostLine.cpp src/ViewerLine.cpp
  PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::sealed)
