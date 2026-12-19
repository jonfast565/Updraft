# The small HTTP/1.1 server behind updraft-activation-server and updraft-fleet-server (one request per connection,
# optional TLS, bounded request size).
updraft_add_library(httpserver
  SOURCES include/updraft/httpserver/HttpServer.h src/HttpServer.cpp
  PUBLIC_LIBS Updraft::base
  PRIVATE_LIBS Qt6::Core Qt6::Network)
