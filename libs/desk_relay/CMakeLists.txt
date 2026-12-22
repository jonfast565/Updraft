# The relay between a console and a machine sharing its screen or a terminal: pairs two WebSockets by session and passes
# sealed messages on. It runs in updraft-fleet-server, on its port or on one of its own. Standard C++20.
updraft_add_library(desk_relay
  SOURCES include/updraft/desk_relay/RelayServer.h src/RelayServer.cpp
  PUBLIC_LIBS Updraft::base Updraft::httpserver
  PRIVATE_LIBS Updraft::fleet)
