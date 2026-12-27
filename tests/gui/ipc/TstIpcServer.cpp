// The Qt side of libs/ipc: ipc::Server and ipc::AsyncClient on io::QtReactor, as the tray app and the agent window run
// them (the cases are tests/ipc/IpcServerCases.h).
#include "../../ipc/TstIpcServer.h"

#include <QtCore>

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
