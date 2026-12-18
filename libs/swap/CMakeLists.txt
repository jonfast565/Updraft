updraft_add_library(swap STATIC_TWIN
  SOURCES include/updraft/swap/Swap.h src/Swap.cpp
  PUBLIC_LIBS Updraft::setup Updraft::uds_runtime Updraft::core Qt6::Core)
