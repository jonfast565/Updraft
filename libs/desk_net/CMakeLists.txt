# Both ends' connection to the relay: a WebSocket desk::Link on Boost.Beast, with TLS by OpenSSL checked against the
# system's own trusted certificates.
find_package(OpenSSL 3 REQUIRED)
updraft_add_library(desk_net
  SOURCES include/updraft/desk_net/RelayLink.h src/RelayLink.cpp src/SystemTrust.h src/SystemTrust.cpp
  PUBLIC_LIBS Updraft::sealed
  PRIVATE_LIBS Updraft::boost_headers OpenSSL::SSL OpenSSL::Crypto $<$<PLATFORM_ID:Windows>:ws2_32> $<$<PLATFORM_ID:Windows>:crypt32>)
if(APPLE)
  target_link_libraries(updraft_desk_net PRIVATE "-framework Security" "-framework CoreFoundation")
elseif(MSVC)
  target_compile_options(updraft_desk_net PRIVATE /bigobj)
endif()
