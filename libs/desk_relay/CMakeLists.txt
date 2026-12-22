# The relay between a console and a machine sharing its screen or a terminal: pairs two clients by session and passes
# sealed messages on, over WebSockets, server-sent events or long polling. It runs in updraft-fleet-server, on its port or on one of its own. Standard C++20.
updraft_add_library(desk_relay
  SOURCES include/updraft/desk_relay/RelayServer.h src/RelayServer.cpp src/Side.h src/Side.cpp
  PUBLIC_LIBS Updraft::live Updraft::base Updraft::httpserver
  PRIVATE_LIBS Updraft::fleet)
