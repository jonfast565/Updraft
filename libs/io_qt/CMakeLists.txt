# The io::HttpClient and io::Scheduler backends on Qt (QNetworkAccessManager, the event loop), and QtNetwork that owns
# them, for code that runs under a Qt event loop.
updraft_add_library(io_qt STATIC_TWIN
  SOURCES src/Exchange.cpp src/QtHttpClient.cpp include/updraft/io/QtHttpClient.h src/QtScheduler.cpp include/updraft/io/QtScheduler.h
          src/QtNetwork.cpp include/updraft/io/QtNetwork.h src/QtReactor.cpp include/updraft/io/QtReactor.h
  PUBLIC_LIBS Updraft::io Qt6::Core Qt6::Network
  PRIVATE_LIBS $<$<PLATFORM_ID:Windows>:ws2_32>)
