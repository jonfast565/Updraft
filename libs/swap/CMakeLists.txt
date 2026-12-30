updraft_add_library(swap STATIC_TWIN
  SOURCES include/updraft/swap/FileJournalSink.h include/updraft/swap/Phase.h include/updraft/swap/Phases.h include/updraft/swap/SwapDir.h include/updraft/swap/SwapFaults.h include/updraft/swap/SwapPlan.h include/updraft/swap/SwapRunner.h include/updraft/swap/SwapState.h src/FileJournalSink.cpp src/PackageRun.cpp src/PackageRun.h src/MsiRun.cpp src/MsiRun.h src/DebRun.cpp src/DebRun.h src/Phases.cpp src/Read.cpp src/SwapDir.cpp src/SwapPlan.cpp src/SwapRunner.cpp src/SwapState.cpp
  PUBLIC_LIBS Updraft::setup Updraft::uds_runtime)
