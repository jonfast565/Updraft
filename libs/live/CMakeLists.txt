# The live channel's client: one connection on which a server says what has news, by WebSocket, server-sent events or long
# polling, whichever works. The agent and the console both use it; libs/live_server is the other end. Standard C++20.
updraft_add_library(live
  SOURCES include/updraft/live/EventReader.h include/updraft/live/Hello.h include/updraft/live/News.h include/updraft/live/Transport.h include/updraft/live/Transports.h src/EventReader.cpp src/Fields.cpp src/Hello.cpp src/News.cpp src/Transports.cpp include/updraft/live/Parcel.h src/Parcel.cpp src/ParcelReader.cpp include/updraft/live/Line.h src/Line.cpp
  PUBLIC_LIBS Updraft::base Updraft::io
  PRIVATE_LIBS Updraft::ws_client)
