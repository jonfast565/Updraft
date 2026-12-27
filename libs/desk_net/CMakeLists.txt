# Both ends' connection to the relay: a sealed::Link over a WebSocket (libs/ws_client), server-sent events or long polling.
updraft_add_library(desk_net
  SOURCES include/updraft/desk_net/RelayLink.h src/RelayLink.cpp src/Remembered.cpp src/RequestLink.h src/RequestLink.cpp
  PUBLIC_LIBS Updraft::sealed Updraft::live Updraft::io
  PRIVATE_LIBS Updraft::ws_client Updraft::io_curl)
