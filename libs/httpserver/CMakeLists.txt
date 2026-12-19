# The small HTTP/1.1 server behind updraft-activation-server and updraft-fleet-server (one request per connection,
# optional TLS, bounded request size). Plain HTTP runs on std sockets and io::EventLoop; HTTPS still on QSslServer.
updraft_add_library(httpserver
  SOURCES include/updraft/httpserver/HttpServer.h src/HttpServer.cpp src/Transport.h
          src/Socket.h src/Socket.cpp src/StdTransport.cpp src/QtTransport.cpp
  PUBLIC_LIBS Updraft::base
  PRIVATE_LIBS Updraft::io Qt6::Core Qt6::Network)
