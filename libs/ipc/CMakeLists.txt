# Standard C++20 only: the JSON-lines protocol, the server on an io::Reactor, and the blocking client for command-line
# tools. The Qt event-driven client (and the Qt server, until its users move) live in libs/ipc_qt.
updraft_add_library(ipc
  SOURCES include/updraft/ipc/Protocol.h src/Protocol.cpp include/updraft/ipc/Client.h src/Client.cpp
          include/updraft/ipc/Peer.h src/Peer.cpp include/updraft/ipc/Server.h src/Server.cpp
  PUBLIC_LIBS Updraft::base Updraft::io
  PRIVATE_LIBS $<$<PLATFORM_ID:Windows>:advapi32>)
