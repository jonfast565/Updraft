# Sends and answers the questions of libs/discover over UDP on the local network. Standard C++20 on Boost.Asio. The old
# clients have their own sockets for it.
# The computer's networks: a class for each way, built where it belongs.
if(WIN32)
  set(_networks src/system/WindowsNetworks.cpp)
else()
  set(_networks src/system/PosixNetworks.cpp)
endif()
updraft_add_library(discover_net
  SOURCES include/updraft/discover_net/Network.h include/updraft/discover_net/AnswerDoor.h include/updraft/discover_net/Seeker.h ${_networks} src/AnswerDoor.cpp src/AnswerLimit.h src/AnswerLimit.cpp src/OwnSocket.h src/Search.cpp src/Seeker.cpp
  PUBLIC_LIBS Updraft::base Updraft::discover
  PRIVATE_LIBS Updraft::boost_headers $<$<PLATFORM_ID:Windows>:ws2_32> $<$<PLATFORM_ID:Windows>:iphlpapi>)
if(MSVC)
  target_compile_options(updraft_discover_net PRIVATE /bigobj)
endif()
