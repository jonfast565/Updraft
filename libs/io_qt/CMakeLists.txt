# The io::HttpClient backend on QNetworkAccessManager, for executables that run a Qt event loop.
updraft_add_library(io_qt STATIC_TWIN
  SOURCES src/QtHttpClient.cpp include/updraft/io/QtHttpClient.h src/QtScheduler.cpp include/updraft/io/QtScheduler.h
  PUBLIC_LIBS Updraft::io Updraft::core Qt6::Core Qt6::Network)
