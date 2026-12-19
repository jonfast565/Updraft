# Standard C++20 only: the I/O seams (HTTP for now) that backend code programs against. Backends live elsewhere
# (io_qt on QNetworkAccessManager; a curl backend for Qt-free executables later).
updraft_add_library(io STATIC_TWIN
  SOURCES src/Http.cpp include/updraft/io/Http.h src/EventLoop.cpp include/updraft/io/EventLoop.h
          src/Termination.cpp include/updraft/io/Termination.h
          include/updraft/io/Scheduler.h include/updraft/io/Reactor.h src/Timer.cpp include/updraft/io/Timer.h include/updraft/io/Task.h src/Await.cpp include/updraft/io/Await.h
          src/Scoped.cpp include/updraft/io/Scoped.h
  PUBLIC_LIBS Updraft::base)
if(WIN32)
  target_link_libraries(updraft_io PUBLIC ws2_32)          # EventLoop: WSAPoll and the wake socket
  target_link_libraries(updraft_io_static PUBLIC ws2_32)
endif()
