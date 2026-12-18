updraft_add_library(transfer
  SOURCES include/updraft/transfer/DownloadManager.h src/DownloadManager.cpp
  PUBLIC_LIBS Updraft::core Updraft::state Qt6::Core Qt6::Network)
