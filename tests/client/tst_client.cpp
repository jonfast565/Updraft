#include "updraft/client/AgentClient.h"
#include "updraft/core/QtText.h"

#include <QJsonArray>
#include <QSignalSpy>
#include "Test.h"
#include <QtCore>

using namespace updraft::client;

class TstClient : public QObject {
public:
    void trayStateTable()
    {
        const QJsonArray none;
        UPDRAFT_COMPARE(trayStateFor(false, {}, none), TrayState::Offline);
        UPDRAFT_COMPARE(trayStateFor(true, {{"state", "idle"}}, none), TrayState::Idle);
        UPDRAFT_COMPARE(trayStateFor(true, {{"state", "working"}}, none), TrayState::Working);
        UPDRAFT_COMPARE(trayStateFor(true, {{"state", "checking"}, {"checking", true}}, none), TrayState::Checking);
        UPDRAFT_COMPARE(trayStateFor(true, {{"state", "idle"}, {"paused", true}}, none), TrayState::Paused);
        UPDRAFT_COMPARE(trayStateFor(true, {{"state", "idle"}, {"lastCheckError", "boom"}}, none), TrayState::Error);
        UPDRAFT_COMPARE(trayStateFor(true, {{"state", "idle"}}, QJsonArray{QJsonObject{{"action", "upgrade"}}}), TrayState::UpdateAvailable);
        UPDRAFT_COMPARE(trayStateFor(true, {{"state", "idle"}}, QJsonArray{QJsonObject{{"action", "none"}}}), TrayState::Idle);
        // an active job outranks "update available"
        UPDRAFT_COMPARE(trayStateFor(true, {{"state", "working"}}, QJsonArray{QJsonObject{{"action", "upgrade"}}}), TrayState::Working);
    }

    void formatting()
    {
        UPDRAFT_COMPARE(updraft::QtText::bytesIec(0), QStringLiteral("0 B"));
        UPDRAFT_COMPARE(updraft::QtText::bytesIec(1536), QStringLiteral("1.50 KiB"));
        UPDRAFT_COMPARE(updraft::QtText::bytesIec(5.0 * 1024 * 1024), QStringLiteral("5.00 MiB"));
        UPDRAFT_COMPARE(updraft::QtText::bytesIec(250.0 * 1024 * 1024 * 1024), QStringLiteral("250.0 GiB"));
        UPDRAFT_COMPARE(humanEta(-1), QStringLiteral("--"));
        UPDRAFT_COMPARE(humanEta(42.2), QStringLiteral("43 s"));
        UPDRAFT_COMPARE(humanEta(125), QStringLiteral("2 min 5 s"));
        UPDRAFT_COMPARE(humanEta(7260), QStringLiteral("2 h 1 min"));
    }

    void tooltipShowsRateAndEta()
    {
        const QString t = trayTooltip(TrayState::Working, {}, {{"kind", "update"}, {"product", "acme"}, {"version", "2.0.0"}, {"progress", 0.25}, {"phase", "download"}, {"rate", 1048576.0}, {"eta", 30.0}});
        UPDRAFT_COMPARE(t, QStringLiteral("Updraft — update acme 2.0.0 (25%) · 1.00 MiB/s · download ETA 30 s"));   // no whole-job estimate yet
        const QJsonObject withTime{{"kind", "update"}, {"product", "acme"}, {"version", "2.0.0"}, {"progress", 0.5}, {"phase", "install"}, {"elapsed", 14.0}, {"remaining", 75.0}};
        UPDRAFT_COMPARE(trayTooltip(TrayState::Working, {}, withTime), QStringLiteral("Updraft — update acme 2.0.0 (50%) · about 1:15 left"));
        UPDRAFT_COMPARE(progressTimeText(withTime), QStringLiteral("0:14 elapsed · about 1:15 left"));
        UPDRAFT_COMPARE(progressTimeText({{"elapsed", 3.0}, {"remaining", -1.0}}), QStringLiteral("0:03 elapsed"));
        UPDRAFT_COMPARE(progressTimeText({}), QString());
        UPDRAFT_COMPARE(progressTimeText({{"elapsed", 3.0}, {"remaining", 0.4}, {"progress", 0.6}}), QStringLiteral("0:03 elapsed"));
        UPDRAFT_COMPARE(progressTimeText({{"elapsed", 3.0}, {"remaining", 0.4}, {"progress", 0.95}}), QStringLiteral("0:03 elapsed · almost done"));
        REQUIRE(trayTooltip(TrayState::Offline, {}, {}).contains("not running"));
    }

    void offlineClientReportsFailuresInsteadOfCrashing()
    {
        AgentClient c({"updraft-no-such-socket"});
        c.setRetryMs(50);
        QSignalSpy failed(&c, &AgentClient::requestFailed);
        c.start();
        c.checkNow();
        UPDRAFT_COMPARE(failed.size(), 1);
        REQUIRE(!c.connected());
        UPDRAFT_COMPARE(c.trayState(), TrayState::Offline);
        ::updraft::test::Wait::wait(200);   // retries must not crash or connect
        REQUIRE(!c.connected());
    }
};

UPDRAFT_CASE(TstClient, trayStateTable)
UPDRAFT_CASE(TstClient, formatting)
UPDRAFT_CASE(TstClient, tooltipShowsRateAndEta)
UPDRAFT_CASE(TstClient, offlineClientReportsFailuresInsteadOfCrashing)
