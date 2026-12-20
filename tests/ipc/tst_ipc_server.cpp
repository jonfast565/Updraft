// ipc::Server on io::EventLoop, as updraftd runs it; the cases are IpcServerCases.h.
#include "IpcServerCases.h"

std::vector<std::string> Loops::names() { return {"eventloop"}; }
std::unique_ptr<Loop> Loops::make(const std::string &) { return std::make_unique<StdLoop>(); }

UPDRAFT_CASE(TstIpcServer, stdClientCalls)
UPDRAFT_CASE(TstIpcServer, stdClientWaitsForEvents)
UPDRAFT_CASE(TstIpcServer, authorizerSeesTheRealPeer)
UPDRAFT_CASE(TstIpcServer, socketHasItsModeFromTheStart)
UPDRAFT_CASE(TstIpcServer, staleSocketsAreReplacedOtherFilesAreNot)
UPDRAFT_CASE(TstIpcServer, malformedIsAnsweredOverlongIsDropped)
UPDRAFT_CASE(TstIpcServer, aPeerThatStopsReadingIsDropped)
UPDRAFT_CASE(TstIpcServer, stdClientSeesTheServerGo)
UPDRAFT_CASE(TstIpcServer, asyncClientCallsAndHearsEvents)
UPDRAFT_CASE(TstIpcServer, asyncClientSeesTheServerGoAndReconnects)
UPDRAFT_CASE(TstIpcServer, asyncClientDropsAnOverlongLine)
UPDRAFT_CASE(TstIpcServer, asyncClientMayBeDestroyedFromItsCallbacks)
