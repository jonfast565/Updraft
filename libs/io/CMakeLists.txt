# Standard C++20 (and the OS where a seam needs it: the system proxy settings): the I/O seams that backend code
# programs against. HTTP backends live in io_qt (QNetworkAccessManager) and io_curl.
# What the system is asked in its own way: classes of their own, built where they belong.
if(WIN32)
  set(_system src/system/SocketWaker.cpp src/system/WindowsMetered.cpp src/system/WindowsProxy.cpp)
elseif(APPLE)
  set(_system src/system/PipeWaker.cpp src/system/MacProxy.cpp include/updraft/io/MacProxy.h src/PathMonitor.cpp)
else()
  set(_system src/system/PipeWaker.cpp)
endif()
updraft_add_library(io STATIC_TWIN
  SOURCES ${_system} src/system/Waker.cpp src/HeaderList.cpp src/HttpClient.cpp src/HttpRequest.cpp src/HttpResponse.cpp include/updraft/io/HttpCall.h include/updraft/io/HttpClient.h include/updraft/io/HttpHeader.h include/updraft/io/HttpRequest.h include/updraft/io/HttpResponse.h include/updraft/io/Proxy.h src/EventLoop.cpp include/updraft/io/EventLoop.h
          src/Termination.cpp include/updraft/io/Termination.h
          include/updraft/io/Scheduler.h include/updraft/io/Reactor.h src/Timer.cpp include/updraft/io/Timer.h include/updraft/io/Task.h include/updraft/io/TaskPromise.h include/updraft/io/TaskPromiseBase.h src/Fetch.cpp src/Sleep.cpp include/updraft/io/Fetch.h include/updraft/io/FetchResult.h include/updraft/io/Sleep.h
          src/Detours.cpp include/updraft/io/Detours.h src/PublicAddress.cpp src/Range.cpp include/updraft/io/PublicAddress.h
          src/ScopedHttpClient.cpp src/ScopedScheduler.cpp include/updraft/io/ScopedHttpClient.h include/updraft/io/ScopedScheduler.h
          src/ProxyRules.cpp include/updraft/io/ProxyChoice.h include/updraft/io/ProxyRules.h include/updraft/io/ProxySettings.h src/SystemProxy.cpp include/updraft/io/SystemProxy.h
          src/Metered.cpp include/updraft/io/Metered.h
  PUBLIC_LIBS Updraft::base)
if(WIN32)
  # EventLoop: WSAPoll and the wake socket; SystemProxy: WinHTTP; Metered: the Network List Manager (COM)
  target_link_libraries(updraft_io PUBLIC ws2_32 winhttp ole32)
  target_link_libraries(updraft_io_static PUBLIC ws2_32 winhttp ole32)
elseif(APPLE)
  # SystemProxy: the network preferences and PAC; Metered: Network.framework's path monitor
  target_link_libraries(updraft_io PRIVATE "-framework CoreFoundation" "-framework CFNetwork" "-framework Network")
  target_link_libraries(updraft_io_static PUBLIC "-framework CoreFoundation" "-framework CFNetwork" "-framework Network")
else()
  # Metered: NetworkManager over D-Bus, when libsystemd (sd-bus) is there; without it the state is Unknown
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(SDBUS IMPORTED_TARGET libsystemd)
  endif()
  if(SDBUS_FOUND)
    target_sources(updraft_io PRIVATE src/system/BusMetered.cpp)   # the static one takes its objects
    foreach(t updraft_io updraft_io_static)
      target_link_libraries(${t} PRIVATE PkgConfig::SDBUS)
      target_compile_definitions(${t} PRIVATE UPDRAFT_HAVE_SDBUS)
    endforeach()
  endif()
endif()
