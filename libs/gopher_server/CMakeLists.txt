# Hands out files over gopher (RFC 1436), which computers too old for today's HTTPS still speak: no menus, no searches, only
# files. updraft-fleet-server serves the update folder with it. Standard C++20 and Boost.Asio.
updraft_add_library(gopher_server
  SOURCES include/updraft/gopher_server/GopherServer.h src/GopherServer.cpp
  PRIVATE_LIBS Updraft::base Updraft::boost_headers $<$<PLATFORM_ID:Windows>:ws2_32>)
