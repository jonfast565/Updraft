// GUI end-to-end (offscreen): a real AgentService + fake GitHub drive the actual MainWindow through the actual
// AgentClient: offline banner -> connect -> products -> update with live progress -> rollback via the picker.
#include "../support/GuiTestNetwork.h"
#include "../../agent/AgentFixture.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtTime.h"
#include "../support/Snap.h"
#include "updraft/ui/MainWindow.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui/SingleInstance.h"

#include <QLabel>
#include <QPushButton>
#include <QTabBar>
#include <QTabWidget>
#include <QProcess>
#include <QDeadlineTimer>
#include <QAction>
#include <QRegularExpression>
#include <QTextBrowser>
#include <QProgressBar>
#include <QSignalSpy>
#include <QJsonArray>
#include <QJsonDocument>
#include "Test.h"
#include <QTest>

using namespace updraft;

// The running install's job number, as the window's client last heard it.
struct WorkPanelTest {
    static int job(const ui::QtAgentClient &agent)
    {
        for (const auto &w : agent.work()) if (w.toObject().value("job").toInt(-1) > 0) return w.toObject().value("job").toInt();
        return -1;
    }
};

QPalette darkPalette()
{
    QPalette p;
    p.setColor(QPalette::Window, QColor(0x1e, 0x1e, 0x1e));
    p.setColor(QPalette::WindowText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Base, QColor(0x19, 0x19, 0x19));
    p.setColor(QPalette::AlternateBase, QColor(0x22, 0x22, 0x22));
    p.setColor(QPalette::Text, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Button, QColor(0x2a, 0x2a, 0x2a));
    p.setColor(QPalette::ButtonText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Highlight, QColor(0x33, 0x8c, 0xed));
    p.setColor(QPalette::PlaceholderText, QColor(0x9c, 0x9c, 0x9c));
    return p;
}

class TstUi : public QObject {
public:
    void theAgentTabSaysHowLongThePolicyIsValid()
    {
        Fixture f;
        std::string why, err;
        REQUIRE(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.topExtra = "\"expires\":\"" + base::Time::toIso(base::Time::now() + std::chrono::hours(24 * 30)) + "\",";
        f.setPolicy(7, "1.0.0");
        const AgentConfig cfg = f.config();
        agentclientTestService = std::make_unique<TestService>(cfg);
        REQUIRE_MESSAGE(agentclientTestService->start(&err), err);
        ui::QtAgentClient agent({QString::fromStdString(cfg.ipcName)});
        ui::MainWindow win(&agent);
        win.resize(900, 640);
        win.show();
        agent.start();
        UPDRAFT_TRY(agent.connected(), 5000);
        agent.checkNow();
        const auto validity = [&win] {
            for (QLabel *l : win.findChildren<QLabel *>()) if (l->text().startsWith("7, valid until ")) return l;
            return static_cast<QLabel *>(nullptr);
        };
        UPDRAFT_TRY(validity() != nullptr, 20000);
        QTabWidget *tabs = win.findChild<QTabWidget *>();
        REQUIRE(!tabs->tabBar()->drawBase());   // a grey band in the macOS style, which offscreen pictures do not show
        for (int i = 0; i < tabs->count(); ++i) if (tabs->widget(i)->isAncestorOf(validity())) tabs->setCurrentIndex(i);
        REQUIRE(validity()->isVisible());
        REQUIRE(validity()->width() >= validity()->sizeHint().width());   // no text cut off
        updraft::test::snap(&win, "9-policy-validity");
        const QPalette before = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::Wait::wait(60);
        updraft::test::snap(&win, "9-policy-validity-dark");
        qApp->setPalette(before);
        UPDRAFT_TRY(!agentclientTestService->engine().busy(), 30000);
        agentclientTestService.reset();
    }

    void iconsAreDistinctPerState()
    {
        QSet<qint64> keys;
        for (auto s : {client::TrayState::Idle, client::TrayState::Working, client::TrayState::Paused, client::TrayState::Error, client::TrayState::Offline, client::TrayState::UpdateAvailable}) {
            const QIcon i = ui::iconFor(s, false);
            REQUIRE(!i.isNull());
            keys.insert(i.pixmap(64).toImage().cacheKey());
        }
        UPDRAFT_COMPARE(keys.size(), 6);
        REQUIRE(ui::iconFor(client::TrayState::Idle, true).isMask());
        // a template icon only has shape: the glyph must be cut out of the disc, or it cannot be seen
        UPDRAFT_COMPARE(qAlpha(ui::iconFor(client::TrayState::Idle, true).pixmap(64).toImage().pixel(32, 32)), 0);
        REQUIRE(qAlpha(ui::iconFor(client::TrayState::Idle, true).pixmap(64).toImage().pixel(12, 32)) > 0);
    }

    void trayIconShowsAProgressRing()
    {
        const QImage busy = ui::iconFor(client::TrayState::Working, false).pixmap(64).toImage();
        const QImage quarter = ui::iconFor(client::TrayState::Working, false, 0.25).pixmap(64).toImage();
        const QImage most = ui::iconFor(client::TrayState::Working, false, 0.9).pixmap(64).toImage();
        REQUIRE((busy != quarter && quarter != most));
        // the ring runs clockwise from 12 o'clock: at 25% the 3 o'clock point is reached, 9 o'clock is not
        const auto bright = [](const QImage &i, int x, int y) { return qGray(i.pixel(x, y)) > 200; };
        REQUIRE((bright(quarter, 32, 17) && !bright(quarter, 17, 32)));
        REQUIRE(bright(most, 17, 32));
        UPDRAFT_COMPARE(qAlpha(ui::iconFor(client::TrayState::Working, true, 0.5).pixmap(64).toImage().pixel(47, 32)), 0);
    }

    void windowDrivesTheAgentEndToEnd()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}, {"big.bin", std::string(48 << 20, 'u')}}, &why);   // a step with bytes to show
        REQUIRE_MESSAGE((!v1.pkg.empty() && !v2.pkg.empty()), why.c_str());
        f.allowDowngrade = true;                 // step 5 rolls back to it by hand
        f.publish("1.0.0", v1);
        f.allowDowngrade = false;
        f.publish("2.0.0", v2);
        f.setPolicy(1, "1.0.0");
        const AgentConfig cfg = f.config();

        ui::QtAgentClient agent({QString::fromStdString(cfg.ipcName)});
        agent.setRetryMs(50);
        ui::MainWindow win(&agent);
        ui::TrayController tray(&agent);
        win.show();
        agent.start();

        // 1. no agent yet: banner says so, actions are disabled
        REQUIRE(win.banner()->isVisible());
        REQUIRE(win.banner()->text().contains("not running"));
        updraft::test::snap(&win, "1-agent-not-running");
        UPDRAFT_COMPARE(tray.statusAction()->text(), QStringLiteral("Updraft — update agent not running"));

        // 2. the agent comes up: the client reconnects on its own
        agentclientTestService = std::make_unique<TestService>(cfg);
        std::string err;
        REQUIRE_MESSAGE(agentclientTestService->start(&err), err.c_str());
        UPDRAFT_TRY(agent.connected(), 5000);
        UPDRAFT_TRY_COMPARE(win.productsTable()->rowCount(), 1, 5000);
        UPDRAFT_COMPARE(win.productsTable()->item(0, 0)->text(), QStringLiteral("acme-app"));
        REQUIRE(!win.banner()->isVisible());
        updraft::test::snap(&win, "2-agent-connected");

        // 3. Check now -> installs 1.0.0, showing live progress
        QStringList labels;
        double maxBar = 0;
        connect(&agent, &ui::QtAgentClient::progressChanged, this, [&] {
            if (win.progressBar()->isVisible()) { labels << win.progressLabel()->text(); maxBar = std::max<double>(maxBar, win.progressBar()->value()); }
        });
        QPushButton *check = nullptr;
        for (auto *b : win.findChildren<QPushButton *>()) if (b->text() == u"Check now") check = b;
        REQUIRE(check);
        UPDRAFT_TRY(check->isEnabled(), 2000);
        QSignalSpy done(&agent, &ui::QtAgentClient::jobFinished);
        QTest::mouseClick(check, Qt::LeftButton);
        UPDRAFT_TRY_COMPARE(done.size(), 1, 30000);
        REQUIRE(done.first().first().toJsonObject().value("ok").toBool());
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 1)->text(), QStringLiteral("1.0.0"), 5000);
        REQUIRE_MESSAGE(!labels.isEmpty(), "progress events must reach the window");
        REQUIRE_MESSAGE(labels.join("\n").contains("acme-app"), qPrintable(labels.join("\n")));
        REQUIRE(maxBar > 0);
        updraft::test::snap(&win, "3-installed-1.0.0");
        UPDRAFT_TRY(!win.progressBar()->isVisible(), 3000);
        UPDRAFT_TRY(win.historyTable()->rowCount() > 0, 3000);

        // 4. publish 2.0.0 in the policy: the table shows the update, then Update now applies it. While it installs,
        //    the product's row has a bar, the phase bar says what it is doing, the time line runs, the tray has a ring.
        bool sawInstall = false, rowBar = false, phaseBar = false, timeLine = false, trayTime = false, snapped = false;
        bool sawPrepare = false, sawOps = false, prepareFirst = false;
        connect(&agent, &ui::QtAgentClient::progressChanged, this, [&] {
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
        UPDRAFT_TRY_COMPARE(done.size(), 2, 30000);
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 1)->text(), QStringLiteral("2.0.0"), 5000);
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("two"));
        UPDRAFT_TRY(!win.productsTable()->item(0, 6)->text().contains("Update available"), 3000);   // not for what is installed
        REQUIRE((sawInstall && rowBar && phaseBar && timeLine && trayTime));
        REQUIRE_MESSAGE((sawPrepare && prepareFirst), "preparing the package shows progress before the script runs");
        REQUIRE_MESSAGE(!win.productsTable()->cellWidget(0, 5), "the row bar goes away when the job is done");
        REQUIRE(!win.phaseBar()->isVisibleTo(&win));
        updraft::test::snap(&win, "4-updated-2.0.0");
        // the Activity tab lists both jobs with how long they took, newest first
        UPDRAFT_TRY_COMPARE(win.jobsTable()->rowCount(), 2, 3000);
        for (int r = 0; r < 2; ++r) {
            UPDRAFT_COMPARE(win.jobsTable()->item(r, 4)->text(), QStringLiteral("Succeeded"));
            REQUIRE_MESSAGE(QRegularExpression("^\\d+:\\d\\d$").match(win.jobsTable()->item(r, 5)->text()).hasMatch(), qPrintable(win.jobsTable()->item(r, 5)->text()));
            UPDRAFT_COMPARE(qobject_cast<QProgressBar *>(win.jobsTable()->cellWidget(r, 6))->value(), 1000);
        }
        REQUIRE(win.jobsTable()->item(0, 3)->text().contains("2.0.0"));
        if (auto *tabs = win.findChild<QTabWidget *>()) {
            tabs->setCurrentIndex(2);
            updraft::test::snap(&win, "4b-activity");
            tabs->setCurrentIndex(0);
        }
        REQUIRE(win.historyTable()->rowCount() > 0);
        bool durationInHistory = false;
        for (int r = 0; r < win.historyTable()->rowCount(); ++r) durationInHistory |= win.historyTable()->item(r, 3)->text().contains(QRegularExpression("succeeded in \\d+:\\d\\d"));
        REQUIRE(durationInHistory);

        // 5. Roll back… offers the previous version and installs it
        win.productsTable()->selectRow(0);
        QString offered;
        win.pickVersion = [&](const QString &, const QString &, const QStringList &items, const QString &cur) { offered = items.value(0); return cur; };
        QPushButton *rb = nullptr;
        for (auto *b : win.findChildren<QPushButton *>()) if (b->text().startsWith("Roll back")) rb = b;
        REQUIRE(rb);
        UPDRAFT_TRY(rb->isEnabled(), 2000);
        QTest::mouseClick(rb, Qt::LeftButton);
        UPDRAFT_COMPARE(offered, QStringLiteral("1.0.0"));
        UPDRAFT_TRY_COMPARE(done.size(), 3, 30000);
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 1)->text(), QStringLiteral("1.0.0"), 5000);
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));
        updraft::test::snap(&win, "5-rolled-back-1.0.0");

        // 6. pause toggles through to the agent
        QPushButton *pause = nullptr;
        for (auto *b : win.findChildren<QPushButton *>()) if (b->text().contains("updates")) pause = b;
        REQUIRE(pause);
        QTest::mouseClick(pause, Qt::LeftButton);
        UPDRAFT_TRY(agentclientTestService->engine().paused(), 3000);
        UPDRAFT_TRY_COMPARE(pause->text(), QStringLiteral("Resume updates"), 3000);
        UPDRAFT_TRY(tray.statusAction()->text().contains("paused"), 3000);

        // 7. the agent goes away: banner returns, tray says offline, nothing crashes
        agentclientTestService.reset();
        UPDRAFT_TRY(!agent.connected(), 5000);
        UPDRAFT_TRY(win.banner()->isVisible(), 2000);
        REQUIRE(tray.statusAction()->text().contains("not running"));
    }

    // Repair for what is installed; Change only when its setup kept a package of that very version.
    void theTrayChangesAndRepairs()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.sectionExtra = "  AddUninstallEntry \"acme-app\" \"Acme\" \"1.0.0\" \"Acme\" \"$INSTDIR/uninstall\" /modify \"$INSTDIR/setup --modify $INSTDIR\"\n";
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        REQUIRE_MESSAGE(!v1.pkg.empty(), why.c_str());
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        const AgentConfig cfg = f.config();
        TestService service(cfg);
        std::string err;
        REQUIRE_MESSAGE(service.start(&err), err.c_str());
        ui::QtAgentClient agent({QString::fromStdString(cfg.ipcName)});
        agent.setRetryMs(50);
        ui::TrayController tray(&agent);
        const QString asked = QString::fromStdString(f.root + "/asked"), setup = QString::fromStdString(f.root + "/fake-setup");
        REQUIRE(writeFile(setup.toStdString(), "#!/bin/sh\necho \"$@\" > '" + asked.toStdString() + ".tmp' && mv '" + asked.toStdString() + ".tmp' '" + asked.toStdString() + "'\n"));
        QFile::setPermissions(setup, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        tray.setSetupProgram(setup);
        QSignalSpy done(&agent, &ui::QtAgentClient::jobFinished);
        agent.start();
        UPDRAFT_TRY(agent.connected() && !agent.products().isEmpty(), 5000);
        REQUIRE(!tray.maintenanceMenu()->menuAction()->isVisible());   // nothing is installed
        agent.checkNow();
        UPDRAFT_TRY_COMPARE(done.size(), 1, 30000);
        const auto product = [&] { return tray.maintenanceMenu()->actions().value(0) ? tray.maintenanceMenu()->actions().value(0)->menu() : nullptr; };
        UPDRAFT_TRY(product() && product()->actions().size() == 2, 5000);
        REQUIRE(tray.maintenanceMenu()->menuAction()->isVisible());
        UPDRAFT_COMPARE(product()->title(), QStringLiteral("acme-app 1.0.0"));
        updraft::test::snap(&tray.menu(), "tray-menu");
        updraft::test::snap(product(), "tray-menu-product");

        REQUIRE(writeFile(f.instDir() + "/bin/app.txt", "damaged"));
        UPDRAFT_COMPARE(product()->actions().at(1)->text(), QStringLiteral("Repair"));
        product()->actions().at(1)->trigger();
        UPDRAFT_TRY_COMPARE(done.size(), 2, 30000);
        REQUIRE(done.at(1).first().toJsonObject().value("ok").toBool());
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));
#ifndef Q_OS_WIN
        UPDRAFT_TRY(product() && product()->actions().size() == 2, 5000);
        product()->actions().at(0)->trigger();
        UPDRAFT_TRY(QFile::exists(asked), 5000);
        UPDRAFT_COMPARE(readAll(asked.toStdString()), "--modify " + f.instDir() + "\n");
#endif
        // a kept package of another version would put that one back: no Change
        REQUIRE(writeFile(f.instDir() + "/.updraft/state.json", R"({"version":"0.9.0"})"));
        agent.refresh();
        UPDRAFT_TRY(product() && product()->actions().size() == 1, 5000);
        UPDRAFT_COMPARE(product()->actions().at(0)->text(), QStringLiteral("Repair"));
    }

    void ctlWaitFollowsTheJobAndListsJobs()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}, {"big.bin", std::string(32 << 20, 'b')}}, &why);
        REQUIRE_MESSAGE(!v1.pkg.empty(), why.c_str());
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        const AgentConfig cfg = f.config();              // the agent only checks when asked: just the install below
        agentclientTestService = std::make_unique<TestService>(cfg);
        { std::string e; REQUIRE_MESSAGE(agentclientTestService->start(&e), e.c_str()); }

        // the agent's fake GitHub lives in this process: run updraftctl without blocking the event loop
        const auto ctl = [&](const QStringList &args, QString *outText, QString *errText) {
            QProcess p;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert("UPDRAFT_PROGRESS", "lines");     // no terminal here: ask for the line form of the bar
            p.setProcessEnvironment(env);
            p.start(UPDRAFTCTL_EXE, QStringList{"agent"} + args + QStringList{"--socket", QString::fromStdString(cfg.ipcName)});
            if (!p.waitForStarted(5000)) return -1;
            QDeadlineTimer limit(60000);
            while (p.state() != QProcess::NotRunning && !limit.hasExpired()) ::updraft::test::Wait::wait(20);
            if (p.state() != QProcess::NotRunning) { p.kill(); p.waitForFinished(); return -2; }
            *outText = QString::fromUtf8(p.readAllStandardOutput());
            *errText = QString::fromUtf8(p.readAllStandardError());
            return p.exitCode();
        };
        QString o, e;
        UPDRAFT_COMPARE(ctl({"install", "acme-app", "1.0.0", "--wait"}, &o, &e), 0);
        REQUIRE_MESSAGE(QRegularExpression("install acme-app 1.0.0: done in \\d+:\\d\\d").match(o).hasMatch(), qPrintable(o + e));
        REQUIRE_MESSAGE((e.contains("100%") && e.contains("elapsed")), qPrintable(e));     // the bar, line by line
        REQUIRE_MESSAGE(e.split('\n', Qt::SkipEmptyParts).size() >= 3, qPrintable(e));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));

        UPDRAFT_COMPARE(ctl({"jobs"}, &o, &e), 0);
        REQUIRE_MESSAGE(QRegularExpression("#\\d+  \\S+ \\S+  acme-app  install 1.0.0  succeeded\\s+\\d+:\\d\\d  \\[#{20}\\] 100%").match(o).hasMatch(), qPrintable(o));

        // a failing job: --wait says why and exits 1
        REQUIRE(ctl({"install", "acme-app", "9.9.9", "--wait"}, &o, &e) != 0);
        REQUIRE_MESSAGE(e.contains("error: resolve:"), qPrintable(e));             // the job ran and failed (not a refused call)
        agentclientTestService.reset();
    }

    // install_mode "ask": the window shows what is new from the release notes; Install now goes through IPC
    void whatsNewAsksBeforeInstalling()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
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
        agentclientTestService = std::make_unique<TestService>(cfg);
        { std::string e; REQUIRE_MESSAGE(agentclientTestService->start(&e), e.c_str()); }
        agentclientTestService->engine().setClock([] { return updraft::QtTime::toStd(QDateTime(QDate(2026, 12, 16), QTime(12, 0))); });   // outside the window
        std::string err;
        REQUIRE(agentclientTestService->engine().install("acme-app", "1.0.0", &err));   // the first version, by hand
        UPDRAFT_TRY(!agentclientTestService->engine().busy(), 30000);

        ui::QtAgentClient agent({QString::fromStdString(cfg.ipcName)});
        agent.setRetryMs(50);
        ui::MainWindow win(&agent);
        QList<QUrl> opened;
        win.openLink = [&](const QUrl &u) { opened << u; };
        ui::TrayController tray(&agent);
        QSignalSpy approval(&agent, &ui::QtAgentClient::approvalNeeded);
        win.resize(900, 640);
        win.show();
        agent.start();
        UPDRAFT_TRY(agent.connected(), 5000);
        REQUIRE(!win.whatsNewCard()->isVisible());

        f.setPolicy(2, "2.0.0");
        agent.checkNow();
        UPDRAFT_TRY_COMPARE(approval.size(), 1, 30000);
        UPDRAFT_TRY(win.whatsNewCard()->isVisible(), 5000);
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));   // nothing installed yet
        REQUIRE(win.notesView()->toPlainText().contains("Offline mode"));
        REQUIRE(win.tonightButton()->isVisible());
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 6)->text(), QStringLiteral("Ready to install"), 5000);
        // only web links are followed; remote images are not fetched (the view has no network access)
        win.notesView()->anchorClicked(QUrl("file:///etc/passwd"));
        win.notesView()->anchorClicked(QUrl("https://example.com/changes"));
        UPDRAFT_COMPARE(opened, QList<QUrl>{QUrl("https://example.com/changes")});
        UPDRAFT_COMPARE(f.gh.requestsMatching("pixel.png").size(), 0);
        updraft::test::snap(&win, "6-whats-new");

        // an application that is open keeps its update waiting; the window names it
        const PendingRelease asked = PendingRelease::load(agentclientTestService->engine().db(), "acme-app");
        PendingRelease open = asked;
        open.set("reason", "in-use").set("app", "/Applications/Acme Notes.app");
        PendingRelease::save(agentclientTestService->engine().db(), "acme-app", open);
        agentclientTestService->engine().setPaused(true);   // tells the window, and keeps the agent from looking for itself
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 6)->text(), QStringLiteral("Close Acme Notes"), 5000);
        REQUIRE((win.installNowButton()->isEnabled() && !win.installAtButton()->isVisible() && !win.tonightButton()->isVisible()));
        updraft::test::snap(&win, "6-close-to-install");
        PendingRelease::save(agentclientTestService->engine().db(), "acme-app", asked);
        agentclientTestService->engine().setPaused(false);
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 6)->text(), QStringLiteral("Ready to install"), 5000);

        // "Install at…": the user picks a time; the update waits for it and says so
        REQUIRE(win.installAtButton()->isEnabled());
        // two days from the real clock (always after the agent's pinned one), at 02:00 so the row reads "Installs <day> 02:00"
        const QDateTime chosen(QDateTime::currentDateTime().date().addDays(2), QTime(2, 0));
        win.pickTime = [chosen](const QString &, const QDateTime &) { return chosen; };
        QTest::mouseClick(win.installAtButton(), Qt::LeftButton);
        UPDRAFT_TRY(win.productsTable()->item(0, 6)->text().startsWith("Installs "), 5000);
        REQUIRE_MESSAGE(win.productsTable()->item(0, 6)->text().contains(QLocale().toString(chosen, "ddd HH:mm")), qPrintable(win.productsTable()->item(0, 6)->text()));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));
        REQUIRE((win.installNowButton()->isEnabled() && win.installAtButton()->isEnabled()));   // it can still be sped up or moved
        updraft::test::snap(&win, "7-install-at");

        QSignalSpy done(&agent, &ui::QtAgentClient::jobFinished);
        QTest::mouseClick(win.installNowButton(), Qt::LeftButton);
        UPDRAFT_TRY(!done.isEmpty() && done.last().first().toJsonObject().value("state").toString() == "succeeded", 30000);
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("two"));
        UPDRAFT_TRY(!win.whatsNewCard()->isVisible(), 5000);
        agentclientTestService.reset();
    }

    // Work under way: the window offers only what the agent says it would do, sends it, and shows the answer, a
    // refusal included. Paused from the progress card, the update holds; resumed and stopped from the Activity
    // tab, it rolls back.
    void windowStopsPausesAndResumesWorkUnderWay()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        f.sectionExtra = "  Sleep 300\n  Sleep 300\n  Sleep 300\n  Sleep 300\n  Sleep 300\n  Sleep 300\n  Sleep 300\n  Sleep 300\n";
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}, {"new.txt", "added in v2"}}, &why);
        REQUIRE_MESSAGE((!v1.pkg.empty() && !v2.pkg.empty()), why.c_str());
        f.publish("1.0.0", v1);
        f.publish("2.0.0", v2);
        f.setPolicy(1, "1.0.0");
        const AgentConfig cfg = f.config();
        agentclientTestService = std::make_unique<TestService>(cfg);
        { std::string e; REQUIRE_MESSAGE(agentclientTestService->start(&e), e.c_str()); }
        AgentEngine &engine = agentclientTestService->engine();
        std::string err;
        REQUIRE(engine.install("acme-app", "1.0.0", &err));
        UPDRAFT_TRY(!engine.busy(), 30000);

        ui::QtAgentClient agent({QString::fromStdString(cfg.ipcName)});
        agent.setRetryMs(50);
        ui::MainWindow win(&agent);
        win.resize(900, 640);
        win.show();
        agent.start();
        UPDRAFT_TRY(agent.connected(), 5000);
        ui::WorkPanel *panel = win.workPanel();
        REQUIRE(!panel->isVisibleTo(&win));   // nothing under way
        for (auto *b : {panel->stopButton(), panel->pauseButton(), panel->resumeButton(), win.pauseWorkButton(), win.resumeWorkButton()})
            REQUIRE_MESSAGE(!b->accessibleName().isEmpty(), qPrintable(b->text()));
        REQUIRE(!panel->table()->accessibleName().isEmpty());

        QSignalSpy done(&agent, &ui::QtAgentClient::jobFinished);
        REQUIRE(engine.install("acme-app", "2.0.0", &err));
        UPDRAFT_TRY(agent.progress().value("phase").toString() == "install" && win.pauseWorkButton()->isEnabled(), 20000);   // a download can be paused too, but has nothing to roll back
        UPDRAFT_TRY_COMPARE(panel->table()->rowCount(), 1, 5000);
        REQUIRE(panel->table()->item(0, 0)->text().contains("acme-app 2.0.0"));
        UPDRAFT_COMPARE(panel->table()->item(0, 2)->text(), QStringLiteral("This machine"));
        REQUIRE((panel->stopButton()->isEnabled() && panel->pauseButton()->isEnabled() && !panel->resumeButton()->isEnabled()));
        REQUIRE(win.cancelButton()->isEnabled());   // Cancel follows the agent's `can` too

        QTest::mouseClick(win.pauseWorkButton(), Qt::LeftButton);
        UPDRAFT_TRY(win.banner()->isVisible() && win.banner()->text().startsWith("Paus"), 5000);   // "Pausing…", or already "Paused."
        UPDRAFT_TRY(panel->table()->item(0, 1) && panel->table()->item(0, 1)->text() == "Paused", 10000);
        UPDRAFT_TRY(win.resumeWorkButton()->isVisibleTo(&win) && win.resumeWorkButton()->isEnabled(), 5000);
        REQUIRE(!win.pauseWorkButton()->isVisibleTo(&win));
        REQUIRE((panel->resumeButton()->isEnabled() && !panel->pauseButton()->isEnabled() && panel->stopButton()->isEnabled()));
        UPDRAFT_TRY_COMPARE(win.banner()->text(), QStringLiteral("Paused."), 5000);   // once it really holds
        UPDRAFT_TRY(win.timeLabel()->text().startsWith("Paused"), 3000);
        UPDRAFT_TRY(win.jobsTable()->item(0, 4)->text() == "Paused", 3000);   // the history agrees
        updraft::test::Wait::wait(800);
        UPDRAFT_COMPARE(done.size(), 0);   // it holds
        updraft::test::snap(&win, "agent-work-paused-software-light");
        auto *tabs = win.findChild<QTabWidget *>();
        tabs->setCurrentIndex(2);
        updraft::test::snap(&win, "agent-work-paused-activity-light");
        const QPalette light = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&win, "agent-work-paused-activity-dark");
        tabs->setCurrentIndex(0);
        updraft::test::snap(&win, "agent-work-paused-software-dark");
        qApp->setPalette(light);
        tabs->setCurrentIndex(2);

        // a refusal is shown as the agent's answer, in words
        const int job = WorkPanelTest::job(agent);
        agent.controlWork("pause", job);
        UPDRAFT_TRY(win.banner()->text().contains("did not pause it: it is already paused"), 5000);
        UPDRAFT_COMPARE(panel->note()->text(), win.banner()->text());

        QTest::mouseClick(panel->resumeButton(), Qt::LeftButton);
        UPDRAFT_TRY(panel->table()->item(0, 1) && panel->table()->item(0, 1)->text().startsWith("Running"), 10000);
        UPDRAFT_TRY(panel->stopButton()->isEnabled(), 5000);
        QTest::mouseClick(panel->stopButton(), Qt::LeftButton);
        UPDRAFT_TRY(win.banner()->text().startsWith("Stopping"), 5000);
        UPDRAFT_TRY_COMPARE(done.size(), 1, 30000);
        const QJsonObject over = done.first().first().toJsonObject();
        REQUIRE_MESSAGE(over.value("state").toString() == "rolledback", QJsonDocument(over).toJson().toStdString());
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));
        UPDRAFT_TRY(!panel->isVisibleTo(&win), 5000);
        UPDRAFT_TRY(!win.banner()->isVisible(), 5000);   // nothing under way: the answer goes with it
        agentclientTestService.reset();
    }

    void workWordsFollowTheAgentsAnswer()
    {
        using ui::WorkPanel;
        for (const char *e : {"cancelled", "download: cancelled", "resolve: cancelled"}) REQUIRE(WorkPanel::stopped(QJsonObject{{"state", "failed"}, {"error", e}}));
        for (const char *e : {"", "download: HTTP 404", "install: cancelled by the vendor"}) REQUIRE(!WorkPanel::stopped(QJsonObject{{"error", e}}));
        const QJsonObject running{{"job", 4}, {"kind", "install"}, {"action", "update"}, {"product", "acme-app"}, {"version", "2.0.0"},
                                  {"state", "running"}, {"phase", "install"}, {"can", QJsonArray{"stop", "pause"}}};
        REQUIRE(WorkPanel::allows(running, "pause"));
        REQUIRE(!WorkPanel::allows(running, "resume"));
        REQUIRE(!WorkPanel::allows({}, "stop"));
        UPDRAFT_COMPARE(WorkPanel::describe(running), QStringLiteral("Update acme-app 2.0.0"));
        UPDRAFT_COMPARE(WorkPanel::describe(QJsonObject{{"kind", "script"}}), QStringLiteral("Script from the fleet"));
        UPDRAFT_COMPARE(WorkPanel::stateText(running), QStringLiteral("Running · install"));
        UPDRAFT_COMPARE(WorkPanel::forJob(QJsonArray{QJsonObject{{"command", "cmd-1"}}, running}, 4), running);
        REQUIRE(WorkPanel::forJob(QJsonArray{running}, -1).isEmpty());
        REQUIRE(WorkPanel::answerText("stop", "not-stoppable", false).contains("cannot be cut short"));
        UPDRAFT_COMPARE(WorkPanel::answerText("stop", "weird-new-code", false), QStringLiteral("The agent did not stop it: weird-new-code."));
        REQUIRE(WorkPanel::answerText("stop", {}, true).startsWith("Stopping"));
        UPDRAFT_COMPARE(WorkPanel::answerText("pause", {}, false), QStringLiteral("Paused."));
    }

private:
    std::unique_ptr<AgentService> agentclientTestService;

public:
    // A second tray app asks the first to show its window instead of adding a tray icon of its own.
    void aSecondInstanceAsksTheFirstToShow()
    {
        const QString name = "updraft-test-ui-" + QString::number(QCoreApplication::applicationPid());
        ui::SingleInstance first(name), second(name);
        QSignalSpy shown(&first, &ui::SingleInstance::showRequested);
        REQUIRE(first.claim());
        REQUIRE(!second.claim());
        REQUIRE(shown.wait(5000));
        UPDRAFT_COMPARE(shown.count(), 1);
    }
};

UPDRAFT_CASE(TstUi, iconsAreDistinctPerState)
UPDRAFT_CASE(TstUi, aSecondInstanceAsksTheFirstToShow)
UPDRAFT_CASE(TstUi, trayIconShowsAProgressRing)
UPDRAFT_CASE(TstUi, windowDrivesTheAgentEndToEnd)
UPDRAFT_CASE(TstUi, theTrayChangesAndRepairs)
UPDRAFT_CASE(TstUi, ctlWaitFollowsTheJobAndListsJobs)
UPDRAFT_CASE(TstUi, whatsNewAsksBeforeInstalling)
UPDRAFT_CASE(TstUi, windowStopsPausesAndResumesWorkUnderWay)
UPDRAFT_CASE(TstUi, workWordsFollowTheAgentsAnswer)
UPDRAFT_CASE(TstUi, theAgentTabSaysHowLongThePolicyIsValid)
