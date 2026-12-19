# Standard C++20 (and the OS where a seam needs it: the system proxy settings): the I/O seams that backend code
# programs against. HTTP backends live in io_qt (QNetworkAccessManager) and io_curl.
updraft_add_library(io STATIC_TWIN
  SOURCES src/Http.cpp include/updraft/io/Http.h src/EventLoop.cpp include/updraft/io/EventLoop.h
          src/Termination.cpp include/updraft/io/Termination.h
          include/updraft/io/Scheduler.h include/updraft/io/Reactor.h src/Timer.cpp include/updraft/io/Timer.h include/updraft/io/Task.h src/Await.cpp include/updraft/io/Await.h
          src/Scoped.cpp include/updraft/io/Scoped.h
          src/ProxyRules.cpp include/updraft/io/ProxyRules.h src/SystemProxy.cpp include/updraft/io/SystemProxy.h
  PUBLIC_LIBS Updraft::base)
if(WIN32)
  # EventLoop: WSAPoll and the wake socket; SystemProxy: WinHTTP
  target_link_libraries(updraft_io PUBLIC ws2_32 winhttp)
  target_link_libraries(updraft_io_static PUBLIC ws2_32 winhttp)
elseif(APPLE)
  # SystemProxy: the network preferences and PAC
  target_link_libraries(updraft_io PRIVATE "-framework CoreFoundation" "-framework CFNetwork")
  target_link_libraries(updraft_io_static PUBLIC "-framework CoreFoundation" "-framework CFNetwork")
endif()
