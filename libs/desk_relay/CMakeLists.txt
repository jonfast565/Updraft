# The relay between a console and a machine sharing its screen: pairs two WebSockets by session and passes sealed
# messages on. It runs in updraft-fleet-server. Standard C++20 on Boost.Beast and OpenSSL.
find_package(OpenSSL 3 REQUIRED)
updraft_add_library(desk_relay
  SOURCES include/updraft/desk_relay/RelayServer.h src/RelayServer.cpp
  PUBLIC_LIBS Updraft::base
  PRIVATE_LIBS Updraft::fleet Updraft::boost_headers OpenSSL::SSL OpenSSL::Crypto $<$<PLATFORM_ID:Windows>:ws2_32> $<$<PLATFORM_ID:Windows>:crypt32>)
if(MSVC)
  target_compile_options(updraft_desk_relay PRIVATE /bigobj)
endif()
