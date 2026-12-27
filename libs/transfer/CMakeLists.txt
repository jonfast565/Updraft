updraft_add_library(transfer
  SOURCES include/updraft/transfer/DownloadManager.h include/updraft/transfer/DownloadProgress.h include/updraft/transfer/DownloadRequest.h src/DownloadManager.cpp src/Http206.cpp
  PUBLIC_LIBS Updraft::base Updraft::state Updraft::io)
