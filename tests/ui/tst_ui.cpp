// GUI end-to-end (offscreen): a real AgentService + fake GitHub drive the actual MainWindow through the actual
// AgentClient: offline banner -> connect -> products -> update with live progress -> rollback via the picker.
#include "../agent/AgentFixture.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtTime.h"
#include "../support/Snap.h"
#include "updraft/ui/MainWindow.h"
#include "updraft/ui/TrayController.h"

#include <QPushButton>
#include <QTabWidget>
#include <QProcess>
#include <QDeadlineTimer>
#include <QAction>
#include <QRegularExpression>
#include <QTextBrowser>
#include <QProgressBar>
#include <QSignalSpy>
#include <QTest>

using namespace updraft;

class TstUi : public QObject {
    Q_OBJECT
private slots:
    void iconsAreDistinctPerState()
    {
        QSet<qint64> keys;
        for (auto s : {client::TrayState::Idle, client::TrayState::Working, client::TrayState::Paused, client::TrayState::Error, client::TrayState::Offline, client::TrayState::UpdateAvailable}) {
            const QIcon i = ui::iconFor(s, false);
            QVERIFY(!i.isNull());
            keys.insert(i.pixmap(64).toImage().cacheKey());
        }
        QCOMPARE(keys.size(), 6);
        QVERIFY(ui::iconFor(client::TrayState::Idle, true).isMask());
        // a template icon only has shape: the glyph must be cut out of the disc, or it cannot be seen
        QCOMPARE(qAlpha(ui::iconFor(client::TrayState::Idle, true).pixmap(64).toImage().pixel(32, 32)), 0);
        QVERIFY(qAlpha(ui::iconFor(client::TrayState::Idle, true).pixmap(64).toImage().pixel(12, 32)) > 0);
    }

    void trayIconShowsAProgressRing()
    {
        const QImage busy = ui::iconFor(client::TrayState::Working, false).pixmap(64).toImage();
        const QImage quarter = ui::iconFor(client::TrayState::Working, false, 0.25).pixmap(64).toImage();
        const QImage most = ui::iconFor(client::TrayState::Working, false, 0.9).pixmap(64).toImage();
        QVERIFY(busy != quarter && quarter != most);
        // the ring runs clockwise from 12 o'clock: at 25% the 3 o'clock point is reached, 9 o'clock is not
        const auto bright = [](const QImage &i, int x, int y) { return qGray(i.pixel(x, y)) > 200; };
        QVERIFY(bright(quarter, 32, 17) && !bright(quarter, 17, 32));
        QVERIFY(bright(most, 17, 32));
        QCOMPARE(qAlpha(ui::iconFor(client::TrayState::Working, true, 0.5).pixmap(64).toImage().pixel(47, 32)), 0);
    }

    void windowDrivesTheAgentEndToEnd()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}, {"big.bin", QByteArray(48 << 20, 'u')}}, &why);   // a step with bytes to show
        QVERIFY2(!v1.pkg.isEmpty() && !v2.pkg.isEmpty(), qPrintable(why));
        f.allowDowngrade = true;                 // step 5 rolls back to it by hand
        f.publish("1.0.0", v1);
        f.allowDowngrade = false;
        f.publish("2.0.0", v2);
        f.setPolicy(1, "1.0.0");
        const AgentConfig cfg = f.config();

        client::AgentClient agent({QString::fromStdString(cfg.ipcName)});
        agent.setRetryMs(50);
        ui::MainWindow win(&agent);
        ui::TrayController tray(&agent);
        win.show();
        agent.start();

        // 1. no agent yet: banner says so, actions are disabled
        QVERIFY(win.banner()->isVisible());
        QVERIFY(win.banner()->text().contains("not running"));
        updraft::test::snap(&win, "1-agent-not-running");
        QCOMPARE(tray.statusAction()->text(), QStringLiteral("Updraft — update agent not running"));

        // 2. the agent comes up: the client reconnects on its own
        agentclientTestService = std::make_unique<AgentService>(cfg);
        std::string err;
        QVERIFY2(agentclientTestService->start(&err), err.c_str());
        QTRY_VERIFY_WITH_TIMEOUT(agent.connected(), 5000);
        QTRY_COMPARE_WITH_TIMEOUT(win.productsTable()->rowCount(), 1, 5000);
        QCOMPARE(win.productsTable()->item(0, 0)->text(), QStringLiteral("acme-app"));
        QVERIFY(!win.banner()->isVisible());
        updraft::test::snap(&win, "2-agent-connected");

        // 3. Check now -> installs 1.0.0, showing live progress
        QStringList labels;
        double maxBar = 0;
        connect(&agent, &client::AgentClient::progressChanged, this, [&] {
            if (win.progressBar()->isVisible()) { labels << win.progressLabel()->text(); maxBar = std::max<double>(maxBar, win.progressBar()->value()); }
        });
        auto *check = win.findChildren<QPushButton *>().at(3);
        QCOMPARE(check->text(), QStringLiteral("Check now"));
        QTRY_VERIFY_WITH_TIMEOUT(check->isEnabled(), 2000);
        QSignalSpy done(&agent, &client::AgentClient::jobFinished);
        QTest::mouseClick(check, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 30000);
        QVERIFY(done.first().first().toJsonObject().value("ok").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(win.productsTable()->item(0, 1)->text(), QStringLiteral("1.0.0"), 5000);
        QVERIFY2(!labels.isEmpty(), "progress events must reach the window");
        QVERIFY2(labels.join("\n").contains("acme-app"), qPrintable(labels.join("\n")));
        QVERIFY(maxBar > 0);
        updraft::test::snap(&win, "3-installed-1.0.0");
        QTRY_VERIFY_WITH_TIMEOUT(!win.progressBar()->isVisible(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(win.historyTable()->rowCount() > 0, 3000);

        // 4. publish 2.0.0 in the policy: the table shows the update, then Update now applies it. While it installs,
        //    the product's row has a bar, the phase bar says what it is doing, the time line runs, the tray has a ring.
        bool sawInstall = false, rowBar = false, phaseBar = false, timeLine = false, trayTime = false, snapped = false;
        bool sawPrepare = false, sawOps = false, prepareFirst = false;
        connect(&agent, &client::AgentClient::progressChanged, this, [&] {
            const QJsonObject p = agent.progress();
            if (p.value("phase").toString() != u"install" || p.value("version").toString() != u"2.0.0") return;
            sawInstall = true;
            if (p.contains("stage")) { sawPrepare = true; prepareFirst |= !sawOps; }   // copying/checking/unpacking the package
            if (p.contains("opIndex")) sawOps = true;
            if (!snapped && p.value("phaseProgress").toDouble() >= 0.3) { snapped = true; updraft::test::snap(&win, "4a-updating", false); }
            auto *b = qobject_cast<QProgressBar *>(win.productsTable()->cellWidget(0, 5));
            rowBar |= b && b->isVisibleTo(&win) && b->text().startsWith("Installing");
            phaseBar |= win.phaseBar()->isVisibleTo(&win) && win.phaseBar()->text().startsWith("Installing");
            timeLine |= win.timeLabel()->text().contains("elapsed");
            trayTime |= tray.timeAction()->text().contains("elapsed");
        });
        f.setPolicy(2, "2.0.0");
        QTest::mouseClick(check, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 30000);
        QTRY_COMPARE_WITH_TIMEOUT(win.productsTable()->item(0, 1)->text(), QStringLiteral("2.0.0"), 5000);
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("two"));
        QTRY_VERIFY_WITH_TIMEOUT(!win.productsTable()->item(0, 6)->text().contains("Update available"), 3000);   // not for what is installed
        QVERIFY(sawInstall && rowBar && phaseBar && timeLine && trayTime);
        QVERIFY2(sawPrepare && prepareFirst, "preparing the package shows progress before the script runs");
        QVERIFY2(!win.productsTable()->cellWidget(0, 5), "the row bar goes away when the job is done");
        QVERIFY(!win.phaseBar()->isVisibleTo(&win));
        updraft::test::snap(&win, "4-updated-2.0.0");
        // the Activity tab lists both jobs with how long they took, newest first
        QTRY_COMPARE_WITH_TIMEOUT(win.jobsTable()->rowCount(), 2, 3000);
        for (int r = 0; r < 2; ++r) {
            QCOMPARE(win.jobsTable()->item(r, 4)->text(), QStringLiteral("Succeeded"));
            QVERIFY2(QRegularExpression("^\\d+:\\d\\d$").match(win.jobsTable()->item(r, 5)->text()).hasMatch(), qPrintable(win.jobsTable()->item(r, 5)->text()));
            QCOMPARE(qobject_cast<QProgressBar *>(win.jobsTable()->cellWidget(r, 6))->value(), 1000);
        }
        QVERIFY(win.jobsTable()->item(0, 3)->text().contains("2.0.0"));
        if (auto *tabs = win.findChild<QTabWidget *>()) {
            tabs->setCurrentIndex(2);
            updraft::test::snap(&win, "4b-activity");
            tabs->setCurrentIndex(0);
        }
        QVERIFY(win.historyTable()->rowCount() > 0);
        bool durationInHistory = false;
        for (int r = 0; r < win.historyTable()->rowCount(); ++r) durationInHistory |= win.historyTable()->item(r, 3)->text().contains(QRegularExpression("succeeded in \\d+:\\d\\d"));
        QVERIFY(durationInHistory);

        // 5. Roll back… offers the previous version and installs it
        win.productsTable()->selectRow(0);
        QString offered;
        win.pickVersion = [&](const QString &, const QString &, const QStringList &items, const QString &cur) { offered = items.value(0); return cur; };
        QPushButton *rb = nullptr;
        for (auto *b : win.findChildren<QPushButton *>()) if (b->text().startsWith("Roll back")) rb = b;
        QVERIFY(rb);
        QTRY_VERIFY_WITH_TIMEOUT(rb->isEnabled(), 2000);
        QTest::mouseClick(rb, Qt::LeftButton);
        QCOMPARE(offered, QStringLiteral("1.0.0"));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 3, 30000);
        QTRY_COMPARE_WITH_TIMEOUT(win.productsTable()->item(0, 1)->text(), QStringLiteral("1.0.0"), 5000);
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("one"));
        updraft::test::snap(&win, "5-rolled-back-1.0.0");

        // 6. pause toggles through to the agent
        QPushButton *pause = nullptr;
        for (auto *b : win.findChildren<QPushButton *>()) if (b->text().contains("updates")) pause = b;
        QVERIFY(pause);
        QTest::mouseClick(pause, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(agentclientTestService->engine().paused(), 3000);
        QTRY_COMPARE_WITH_TIMEOUT(pause->text(), QStringLiteral("Resume updates"), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(tray.statusAction()->text().contains("paused"), 3000);

        // 7. the agent goes away: banner returns, tray says offline, nothing crashes
        agentclientTestService.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!agent.connected(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(win.banner()->isVisible(), 2000);
        QVERIFY(tray.statusAction()->text().contains("not running"));
    }

    void ctlWaitFollowsTheJobAndListsJobs()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}, {"big.bin", QByteArray(32 << 20, 'b')}}, &why);
        QVERIFY2(!v1.pkg.isEmpty(), qPrintable(why));
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        const AgentConfig cfg = f.config();              // the agent only checks when asked: just the install below
        agentclientTestService = std::make_unique<AgentService>(cfg);
        { std::string e; QVERIFY2(agentclientTestService->start(&e), e.c_str()); }

        // the agent's fake GitHub lives in this process: run updraftctl without blocking the event loop
        const auto ctl = [&](const QStringList &args, QString *outText, QString *errText) {
            QProcess p;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert("UPDRAFT_PROGRESS", "lines");     // no terminal here: ask for the line form of the bar
            p.setProcessEnvironment(env);
            p.start(UPDRAFTCTL_EXE, QStringList{"agent"} + args + QStringList{"--socket", QString::fromStdString(cfg.ipcName)});
            if (!p.waitForStarted(5000)) return -1;
            QDeadlineTimer limit(60000);
            while (p.state() != QProcess::NotRunning && !limit.hasExpired()) QTest::qWait(20);
            if (p.state() != QProcess::NotRunning) { p.kill(); p.waitForFinished(); return -2; }
            *outText = QString::fromUtf8(p.readAllStandardOutput());
            *errText = QString::fromUtf8(p.readAllStandardError());
            return p.exitCode();
        };
        QString o, e;
        QCOMPARE(ctl({"install", "acme-app", "1.0.0", "--wait"}, &o, &e), 0);
        QVERIFY2(QRegularExpression("install acme-app 1.0.0: done in \\d+:\\d\\d").match(o).hasMatch(), qPrintable(o + e));
        QVERIFY2(e.contains("100%") && e.contains("elapsed"), qPrintable(e));     // the bar, line by line
        QVERIFY2(e.split('\n', Qt::SkipEmptyParts).size() >= 3, qPrintable(e));
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("one"));

        QCOMPARE(ctl({"jobs"}, &o, &e), 0);
        QVERIFY2(QRegularExpression("#\\d+  \\S+ \\S+  acme-app  install 1.0.0  succeeded\\s+\\d+:\\d\\d  \\[#{20}\\] 100%").match(o).hasMatch(), qPrintable(o));

        // a failing job: --wait says why and exits 1
        QVERIFY(ctl({"install", "acme-app", "9.9.9", "--wait"}, &o, &e) != 0);
        QVERIFY2(e.contains("error: resolve:"), qPrintable(e));             // the job ran and failed (not a refused call)
        agentclientTestService.reset();
    }

    // install_mode "ask": the window shows what is new from the release notes; Install now goes through IPC
    void whatsNewAsksBeforeInstalling()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}}, &why);
        f.publish("1.0.0", v1);
        f.notes = "## Acme 2.0\n\n- **Offline mode**: keep working without a network\n- Sync is twice as fast\n- Fixed a crash when a project name had an emoji\n\n"
                  "![tracking](https://example.com/pixel.png)\n\n[Full changelog](https://example.com/changes) · [run me](file:///etc/passwd)";
        f.publish("2.0.0", v2);
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.installMode = "ask";
        cfg.maintenanceWindow = *MaintenanceWindow::fromJson(QtJson::fromQt(QJsonObject{{"start", "02:00"}, {"end", "05:00"}}), nullptr);
        agentclientTestService = std::make_unique<AgentService>(cfg);
        { std::string e; QVERIFY2(agentclientTestService->start(&e), e.c_str()); }
        agentclientTestService->engine().setClock([] { return updraft::QtTime::toStd(QDateTime(QDate(2026, 12, 16), QTime(12, 0))); });   // outside the window
        std::string err;
        QVERIFY(agentclientTestService->engine().install("acme-app", "1.0.0", &err));   // the first version, by hand
        QTRY_VERIFY_WITH_TIMEOUT(!agentclientTestService->engine().busy(), 30000);

        client::AgentClient agent({QString::fromStdString(cfg.ipcName)});
        agent.setRetryMs(50);
        ui::MainWindow win(&agent);
        QList<QUrl> opened;
        win.openLink = [&](const QUrl &u) { opened << u; };
        ui::TrayController tray(&agent);
        QSignalSpy approval(&agent, &client::AgentClient::approvalNeeded);
        win.resize(900, 640);
        win.show();
        agent.start();
        QTRY_VERIFY_WITH_TIMEOUT(agent.connected(), 5000);
        QVERIFY(!win.whatsNewCard()->isVisible());

        f.setPolicy(2, "2.0.0");
        agent.checkNow();
        QTRY_COMPARE_WITH_TIMEOUT(approval.size(), 1, 30000);
        QTRY_VERIFY_WITH_TIMEOUT(win.whatsNewCard()->isVisible(), 5000);
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("one"));   // nothing installed yet
        QVERIFY(win.notesView()->toPlainText().contains("Offline mode"));
        QVERIFY(win.tonightButton()->isVisible());
        QTRY_COMPARE_WITH_TIMEOUT(win.productsTable()->item(0, 6)->text(), QStringLiteral("Ready to install"), 5000);
        // only web links are followed; remote images are not fetched (the view has no network access)
        win.notesView()->anchorClicked(QUrl("file:///etc/passwd"));
        win.notesView()->anchorClicked(QUrl("https://example.com/changes"));
        QCOMPARE(opened, QList<QUrl>{QUrl("https://example.com/changes")});
        QCOMPARE(f.gh.requestsMatching("pixel.png").size(), 0);
        updraft::test::snap(&win, "6-whats-new");

        // "Install at…": the user picks a time; the update waits for it and says so
        QVERIFY(win.installAtButton()->isEnabled());
        // two days from the real clock (always after the agent's pinned one), at 02:00 so the row reads "Installs <day> 02:00"
        const QDateTime chosen(QDateTime::currentDateTime().date().addDays(2), QTime(2, 0));
        win.pickTime = [chosen](const QString &, const QDateTime &) { return chosen; };
        QTest::mouseClick(win.installAtButton(), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(win.productsTable()->item(0, 6)->text().startsWith("Installs "), 5000);
        QVERIFY2(win.productsTable()->item(0, 6)->text().contains(QLocale().toString(chosen, "ddd HH:mm")), qPrintable(win.productsTable()->item(0, 6)->text()));
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("one"));
        QVERIFY(win.installNowButton()->isEnabled() && win.installAtButton()->isEnabled());   // it can still be sped up or moved
        updraft::test::snap(&win, "7-install-at");

        QSignalSpy done(&agent, &client::AgentClient::jobFinished);
        QTest::mouseClick(win.installNowButton(), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(!done.isEmpty() && done.last().first().toJsonObject().value("state").toString() == "succeeded", 30000);
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("two"));
        QTRY_VERIFY_WITH_TIMEOUT(!win.whatsNewCard()->isVisible(), 5000);
        agentclientTestService.reset();
    }

private:
    std::unique_ptr<AgentService> agentclientTestService;
};

QTEST_MAIN(TstUi)
#include "tst_ui.moc"
