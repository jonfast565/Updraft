# A WebSocket client on Boost.Beast, with TLS by OpenSSL checked against the system's own trusted certificates: the live
# channel (libs/live) and both ends of a screen or terminal session (libs/desk_net) connect with it. Standard C++20.
find_package(OpenSSL 3 REQUIRED)
if(WIN32)
  set(_trust src/system/WindowsTrust.cpp)
elseif(APPLE)
  set(_trust src/system/MacTrust.cpp)
else()
  set(_trust src/system/FileTrust.cpp)
endif()
updraft_add_library(ws_client
  SOURCES include/updraft/ws_client/Client.h src/Client.cpp src/PinnedKey.h src/PinnedKey.cpp src/Target.cpp src/SystemTrust.h src/SystemTrust.cpp ${_trust}
  PUBLIC_LIBS Updraft::base
  PRIVATE_LIBS Updraft::io Updraft::boost_headers OpenSSL::SSL OpenSSL::Crypto $<$<PLATFORM_ID:Windows>:ws2_32> $<$<PLATFORM_ID:Windows>:crypt32>)
if(APPLE)
  target_link_libraries(updraft_ws_client PRIVATE "-framework Security" "-framework CoreFoundation")
elseif(MSVC)
  target_compile_options(updraft_ws_client PRIVATE /bigobj)
endif()
