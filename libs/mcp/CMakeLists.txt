# The Model Context Protocol for a server that offers tools: messages, versions and what a tool takes. It knows nothing of fleets and opens
# no connection. Standard C++20.
updraft_add_library(mcp
  SOURCES include/updraft/mcp/Schema.h src/Schema.cpp include/updraft/mcp/Outcome.h include/updraft/mcp/Tool.h src/Tool.cpp include/updraft/mcp/Protocol.h src/Protocol.cpp
  PUBLIC_LIBS Updraft::base)
