// The Qt side of libs/ipc: ipc::Server and ipc::AsyncClient on io::QtReactor, as the tray app and the agent window run
// them (the cases are tests/ipc/IpcServerCases.h).
#include "../../ipc/IpcServerCases.h"
#include "updraft/io/QtReactor.h"

#include <QtCore>

namespace updraft::test::ipc_cases
{

class QtLoop final : public Loop
{
public:
    io::Reactor& reactor() override { return m_reactor; }

    void runUntil(const std::function<bool()>& done, int ms) override
    {
        QElapsedTimer t;
        t.start();

        while (!done() && t.elapsed() < ms)
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
    }

private:
    io::QtReactor m_reactor;
};

} // namespace updraft::test::ipc_cases

std::vector<std::string> Loops::names()
{
    return { "qt" };
}

std::unique_ptr<Loop> Loops::make(const std::string&)
{
    return std::make_unique<QtLoop>();
}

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
