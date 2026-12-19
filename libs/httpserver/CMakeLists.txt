# The small HTTP/1.1 server behind updraft-activation-server and updraft-fleet-server (one request per connection,
# optional TLS, bounded request size). Standard C++20: std sockets on io::EventLoop, HTTPS through libs/tls (OpenSSL 3).
# Requests are parsed by Boost.Beast (header-only).
updraft_add_library(httpserver
  SOURCES include/updraft/httpserver/HttpServer.h include/updraft/httpserver/Transport.h src/HttpServer.cpp
          src/Socket.h src/Socket.cpp src/StdTransport.h src/StdTransport.cpp
  PUBLIC_LIBS Updraft::base
  PRIVATE_LIBS Updraft::io Updraft::tls_openssl Updraft::boost_headers)
