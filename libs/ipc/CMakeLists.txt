# Standard C++20 only: the JSON-lines protocol, the server on an io::Reactor, the blocking client for command-line
# tools and the non-blocking AsyncClient for programs with an event loop (the agent window, on io::QtReactor).
updraft_add_library(ipc STATIC_TWIN
  SOURCES include/updraft/ipc/Incoming.h include/updraft/ipc/LineSplitter.h include/updraft/ipc/Protocol.h include/updraft/ipc/Reply.h include/updraft/ipc/Request.h src/LineSplitter.cpp src/Protocol.cpp src/Reply.cpp include/updraft/ipc/Client.h src/Client.cpp
          include/updraft/ipc/AsyncClient.h src/AsyncClient.cpp
          include/updraft/ipc/Peer.h src/Peer.cpp include/updraft/ipc/ServerCheck.h src/ServerCheck.cpp include/updraft/ipc/Server.h src/Server.cpp
  PUBLIC_LIBS Updraft::base Updraft::io
  PRIVATE_LIBS $<$<PLATFORM_ID:Windows>:advapi32>)
