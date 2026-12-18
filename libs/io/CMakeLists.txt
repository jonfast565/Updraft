# Standard C++20 only: the I/O seams (HTTP for now) that backend code programs against. Backends live elsewhere
# (io_qt on QNetworkAccessManager; a curl backend for Qt-free executables later).
updraft_add_library(io STATIC_TWIN
  SOURCES src/Http.cpp include/updraft/io/Http.h
  PUBLIC_LIBS Updraft::base)
