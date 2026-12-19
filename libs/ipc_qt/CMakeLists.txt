# The IPC server (updraftd) and the event-driven client (the agent window) on QLocalServer / QLocalSocket, speaking
# libs/ipc's protocol.
updraft_add_library(ipc_qt
  SOURCES include/updraft/ipc_qt/QtIpc.h src/QtIpc.cpp
  PUBLIC_LIBS Updraft::ipc Updraft::core Qt6::Network Qt6::Core
  PRIVATE_LIBS $<$<PLATFORM_ID:Windows>:advapi32>)
