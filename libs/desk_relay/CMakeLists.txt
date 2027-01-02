# The relay between a console and a machine sharing its screen or a terminal: pairs two clients by session and passes
# sealed messages on, over WebSockets, server-sent events or long polling. It runs in updraft-fleet-server, on its port or on one of its own. Standard C++20.
updraft_add_library(desk_relay
  SOURCES include/updraft/desk_relay/Relay.h include/updraft/desk_relay/RelayPath.h include/updraft/desk_relay/RelayServer.h src/Relay.cpp src/RelayPath.cpp src/RelayServer.cpp src/HttpSide.h src/Side.h src/SocketSide.h src/HttpSide.cpp
  PUBLIC_LIBS Updraft::live Updraft::base Updraft::httpserver Updraft::model
  PRIVATE_LIBS Updraft::fleet)
