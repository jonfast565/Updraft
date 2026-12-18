updraft_add_library(transfer
  SOURCES include/updraft/transfer/DownloadManager.h src/DownloadManager.cpp
  PUBLIC_LIBS Updraft::core Updraft::state Updraft::io Qt6::Core Qt6::Network
  PRIVATE_LIBS Updraft::io_qt)
