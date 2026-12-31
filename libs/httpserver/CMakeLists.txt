# The small HTTP/1.1 server behind updraft-activation-server and updraft-fleet-server (one request per connection,
# optional TLS, bounded request size). Standard C++20: Boost.Asio and Beast (header-only), HTTPS by OpenSSL 3.
# Answers may be streams (server-sent events) and requests may become WebSockets.
find_package(OpenSSL 3 REQUIRED)
# The socket calls that differ: a class for each way, built where it belongs (src/system/SocketCalls.h).
if(WIN32)
  set(_sockets src/system/WindowsSockets.cpp)
else()
  set(_sockets src/system/PosixSockets.cpp)
endif()
updraft_add_library(httpserver
  SOURCES include/updraft/httpserver/ByteRange.h include/updraft/httpserver/HttpServer.h include/updraft/httpserver/Peer.h include/updraft/httpserver/Query.h include/updraft/httpserver/Request.h include/updraft/httpserver/RequestParser.h include/updraft/httpserver/Responder.h include/updraft/httpserver/Stream.h include/updraft/httpserver/TrustedProxies.h include/updraft/httpserver/WebSocket.h include/updraft/httpserver/Intake.h include/updraft/httpserver/Transport.h src/BeastRequest.cpp src/ByteRange.cpp src/HttpServer.cpp src/Intake.cpp src/Peer.cpp src/Query.cpp src/Request.cpp src/RequestParser.cpp src/Responder.cpp src/TrustedProxies.cpp
          ${_sockets} src/system/SocketCalls.cpp src/Socket.h src/Socket.cpp src/AsioTransport.h src/Answering.cpp src/AsioServer.cpp src/AsioTransport.cpp src/Handle.cpp
  PUBLIC_LIBS Updraft::base
  PRIVATE_LIBS Updraft::tls_openssl Updraft::boost_headers OpenSSL::SSL OpenSSL::Crypto $<$<PLATFORM_ID:Windows>:ws2_32> $<$<PLATFORM_ID:Windows>:crypt32>)
if(MSVC)
  target_compile_options(updraft_httpserver PRIVATE /bigobj)
endif()
