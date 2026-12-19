updraft_add_library(transfer
  SOURCES include/updraft/transfer/DownloadManager.h src/DownloadManager.cpp
  PUBLIC_LIBS Updraft::base Updraft::state Updraft::io)
