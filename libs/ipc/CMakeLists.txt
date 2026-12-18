updraft_add_library(ipc
  SOURCES include/updraft/ipc/Ipc.h src/Ipc.cpp
  PUBLIC_LIBS Qt6::Network Qt6::Core
  PRIVATE_LIBS $<$<PLATFORM_ID:Windows>:advapi32>)
