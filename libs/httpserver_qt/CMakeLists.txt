# The Qt adapter for libs/httpserver (QTcpServer / QSslServer), for Qt applications that want it.
updraft_add_library(httpserver_qt
  SOURCES include/updraft/httpserver_qt/QtTransport.h src/QtTransport.cpp
  PUBLIC_LIBS Updraft::httpserver
  PRIVATE_LIBS Qt6::Core Qt6::Network)
