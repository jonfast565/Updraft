#include "updraft/client/AgentClient.h"
#include "updraft/core/QtText.h"

#include <QJsonArray>
#include <QSignalSpy>
#include <QTest>

using namespace updraft::client;

class TstClient : public QObject {
    Q_OBJECT
private slots:
    void trayStateTable()
    {
        const QJsonArray none;
        QCOMPARE(trayStateFor(false, {}, none), TrayState::Offline);
        QCOMPARE(trayStateFor(true, {{"state", "idle"}}, none), TrayState::Idle);
        QCOMPARE(trayStateFor(true, {{"state", "working"}}, none), TrayState::Working);
        QCOMPARE(trayStateFor(true, {{"state", "checking"}, {"checking", true}}, none), TrayState::Checking);
        QCOMPARE(trayStateFor(true, {{"state", "idle"}, {"paused", true}}, none), TrayState::Paused);
        QCOMPARE(trayStateFor(true, {{"state", "idle"}, {"lastCheckError", "boom"}}, none), TrayState::Error);
        QCOMPARE(trayStateFor(true, {{"state", "idle"}}, QJsonArray{QJsonObject{{"action", "upgrade"}}}), TrayState::UpdateAvailable);
        QCOMPARE(trayStateFor(true, {{"state", "idle"}}, QJsonArray{QJsonObject{{"action", "none"}}}), TrayState::Idle);
        // an active job outranks "update available"
        QCOMPARE(trayStateFor(true, {{"state", "working"}}, QJsonArray{QJsonObject{{"action", "upgrade"}}}), TrayState::Working);
    }

    void formatting()
    {
        QCOMPARE(updraft::QtText::bytesIec(0), QStringLiteral("0 B"));
        QCOMPARE(updraft::QtText::bytesIec(1536), QStringLiteral("1.50 KiB"));
        QCOMPARE(updraft::QtText::bytesIec(5.0 * 1024 * 1024), QStringLiteral("5.00 MiB"));
        QCOMPARE(updraft::QtText::bytesIec(250.0 * 1024 * 1024 * 1024), QStringLiteral("250.0 GiB"));
        QCOMPARE(humanEta(-1), QStringLiteral("--"));
        QCOMPARE(humanEta(42.2), QStringLiteral("43 s"));
        QCOMPARE(humanEta(125), QStringLiteral("2 min 5 s"));
        QCOMPARE(humanEta(7260), QStringLiteral("2 h 1 min"));
    }

    void tooltipShowsRateAndEta()
    {
        const QString t = trayTooltip(TrayState::Working, {}, {{"kind", "update"}, {"product", "acme"}, {"version", "2.0.0"}, {"progress", 0.25}, {"phase", "download"}, {"rate", 1048576.0}, {"eta", 30.0}});
        QCOMPARE(t, QStringLiteral("Updraft — update acme 2.0.0 (25%) · 1.00 MiB/s · download ETA 30 s"));   // no whole-job estimate yet
        const QJsonObject withTime{{"kind", "update"}, {"product", "acme"}, {"version", "2.0.0"}, {"progress", 0.5}, {"phase", "install"}, {"elapsed", 14.0}, {"remaining", 75.0}};
        QCOMPARE(trayTooltip(TrayState::Working, {}, withTime), QStringLiteral("Updraft — update acme 2.0.0 (50%) · about 1:15 left"));
        QCOMPARE(progressTimeText(withTime), QStringLiteral("0:14 elapsed · about 1:15 left"));
        QCOMPARE(progressTimeText({{"elapsed", 3.0}, {"remaining", -1.0}}), QStringLiteral("0:03 elapsed"));
        QCOMPARE(progressTimeText({}), QString());
        QCOMPARE(progressTimeText({{"elapsed", 3.0}, {"remaining", 0.4}, {"progress", 0.6}}), QStringLiteral("0:03 elapsed"));
        QCOMPARE(progressTimeText({{"elapsed", 3.0}, {"remaining", 0.4}, {"progress", 0.95}}), QStringLiteral("0:03 elapsed · almost done"));
        QVERIFY(trayTooltip(TrayState::Offline, {}, {}).contains("not running"));
    }

    void offlineClientReportsFailuresInsteadOfCrashing()
    {
        AgentClient c({"updraft-no-such-socket"});
        c.setRetryMs(50);
        QSignalSpy failed(&c, &AgentClient::requestFailed);
        c.start();
        c.checkNow();
        QCOMPARE(failed.size(), 1);
        QVERIFY(!c.connected());
        QCOMPARE(c.trayState(), TrayState::Offline);
        QTest::qWait(200);   // retries must not crash or connect
        QVERIFY(!c.connected());
    }
};

QTEST_GUILESS_MAIN(TstClient)
#include "tst_client.moc"
