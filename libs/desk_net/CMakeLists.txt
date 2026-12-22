# Both ends' connection to the relay: a sealed::Link over libs/ws_client.
updraft_add_library(desk_net
  SOURCES include/updraft/desk_net/RelayLink.h src/RelayLink.cpp
  PUBLIC_LIBS Updraft::sealed
  PRIVATE_LIBS Updraft::ws_client)
