# The small HTTP/1.1 server behind updraft-activation-server and updraft-fleet-server (one request per connection,
# optional TLS, bounded request size). Standard C++20: Boost.Asio and Beast (header-only), HTTPS by OpenSSL 3.
# Answers may be streams (server-sent events) and requests may become WebSockets.
find_package(OpenSSL 3 REQUIRED)
updraft_add_library(httpserver
  SOURCES include/updraft/httpserver/HttpServer.h include/updraft/httpserver/Transport.h src/HttpServer.cpp
          src/Socket.h src/Socket.cpp src/AsioTransport.h src/AsioTransport.cpp
  PUBLIC_LIBS Updraft::base
  PRIVATE_LIBS Updraft::tls_openssl Updraft::boost_headers OpenSSL::SSL OpenSSL::Crypto $<$<PLATFORM_ID:Windows>:ws2_32> $<$<PLATFORM_ID:Windows>:crypt32>)
if(MSVC)
  target_compile_options(updraft_httpserver PRIVATE /bigobj)
endif()
