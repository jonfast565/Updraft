// GUI end-to-end (offscreen): a real AgentService + fake GitHub drive the actual MainWindow through the actual
// AgentClient: offline banner -> connect -> products -> update with live progress -> rollback via the picker.
#include "../support/GuiTestNetwork.h"
#include "../../agent/AgentFixture.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtTime.h"
#include "../support/Look.h"
#include "updraft/ui/AboutComputer.h"
#include "updraft/ui/AppLife.h"
#include "updraft/ui/MainWindow.h"
#include "updraft/ui/UpdateForms.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui/SingleInstance.h"

#include "updraft/ipc/Server.h"

#include <QLabel>
#include <QPushButton>
#include <QProcess>
#include <QDeadlineTimer>
#include <QAction>
#include <QRegularExpression>
#include <QComboBox>
#include <QDateTimeEdit>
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

class TstUi : public QObject {
public:
    void aboutSaysHowLongThePolicyIsValid()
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
        ui::AboutComputer about(&agent, &win);   // open while the check runs: it follows
        about.show();
        UPDRAFT_TRY(about.policy()->text().startsWith("7, valid until "), 20000);
        REQUIRE(about.policy()->width() >= about.policy()->sizeHint().width());   // no text cut off
        UPDRAFT_COMPARE(updraft::test::Look::unnamed(&about), QString());
        updraft::test::Look::snapBoth(&about, "about-this-computer");
        about.close();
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
        UPDRAFT_COMPARE(win.badge()->text(), QStringLiteral("Agent not running"));
        REQUIRE((!win.checkButton()->isEnabled() && !win.pauseButton()->isEnabled() && !win.updateButton()->isVisible()));
        REQUIRE((!tray.checkAction()->isEnabled() && !tray.pauseAction()->isEnabled()));
        updraft::test::Look::snapBoth(&win, "1-agent-not-running");
        UPDRAFT_COMPARE(tray.statusAction()->text(), QStringLiteral("Updraft — update agent not running"));

        // 2. the agent comes up: the client reconnects on its own
        agentclientTestService = std::make_unique<TestService>(cfg);
        std::string err;
        REQUIRE_MESSAGE(agentclientTestService->start(&err), err.c_str());
        UPDRAFT_TRY(agent.connected(), 5000);
        UPDRAFT_TRY_COMPARE(win.productsTable()->rowCount(), 1, 5000);
        UPDRAFT_COMPARE(win.productsTable()->item(0, 0)->text(), QStringLiteral("acme-app"));
        REQUIRE(!win.banner()->isVisible());
        UPDRAFT_COMPARE(win.badge()->text(), QStringLiteral("Not checked yet"));   // nothing is known: not "up to date"
        UPDRAFT_COMPARE(win.productsTable()->item(0, 3)->text(), QStringLiteral("Not checked yet"));
        REQUIRE((win.updateButton()->isVisible() && !win.updateButton()->isEnabled()));
        REQUIRE(win.hint()->text().contains("Check for updates first."));
        REQUIRE((!win.rollBackButton()->isEnabled() && win.hint()->text().contains("acme-app is not installed.")));
        updraft::test::Look::snapBoth(&win, "2-agent-connected");

        // 3. Check for updates -> installs 1.0.0, showing live progress
        QStringList labels;
        double maxBar = 0;
        connect(&agent, &ui::QtAgentClient::progressChanged, this, [&] {
            if (win.workPanel()->isVisible()) { labels << win.workPanel()->title()->text(); maxBar = std::max<double>(maxBar, win.workPanel()->bar()->value()); }
        });
        QPushButton *check = win.checkButton();
        UPDRAFT_TRY(check->isEnabled(), 2000);
        QSignalSpy done(&agent, &ui::QtAgentClient::jobFinished);
        QTest::mouseClick(check, Qt::LeftButton);
        UPDRAFT_TRY_COMPARE(done.size(), 1, 30000);
        REQUIRE(done.first().first().toJsonObject().value("ok").toBool());
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 1)->text(), QStringLiteral("1.0.0"), 5000);
        REQUIRE_MESSAGE(!labels.isEmpty(), "progress events must reach the window");
        REQUIRE_MESSAGE(labels.join("\n").contains("acme-app"), qPrintable(labels.join("\n")));
        REQUIRE(maxBar > 0);
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 3)->text(), QStringLiteral("Up to date"), 5000);
        REQUIRE((!win.updateButton()->isEnabled() && win.hint()->text().contains("acme-app is up to date.")));   // nothing to update
        updraft::test::Look::snapBoth(&win, "3-installed-1.0.0");
        UPDRAFT_TRY(!win.workPanel()->isVisible(), 3000);
        UPDRAFT_TRY(win.history()->table()->rowCount() > 0, 3000);

        // 4. publish 2.0.0 in the policy: the next check applies it. While it installs, the product's status says how far
        //    it is, the one progress area has the bar and what it is doing, the tray has a ring.
        bool sawInstall = false, rowSays = false, bar = false, line = false, trayTime = false, snapped = false;
        bool sawPrepare = false, sawOps = false, prepareFirst = false;
        connect(&agent, &ui::QtAgentClient::progressChanged, this, [&] {
            const QJsonObject p = agent.progress();
            if (p.value("phase").toString() != u"install" || p.value("version").toString() != u"2.0.0") return;
            sawInstall = true;
            if (p.contains("stage")) { sawPrepare = true; prepareFirst |= !sawOps; }   // copying/checking/unpacking the package
            if (p.contains("opIndex")) sawOps = true;
            if (!snapped && p.value("phaseProgress").toDouble() >= 0.3) { snapped = true; updraft::test::snap(&win, "4a-updating", false); }
            rowSays |= win.productsTable()->item(0, 3)->text().startsWith("Installing ");
            bar |= win.workPanel()->bar()->isVisibleTo(&win) && !win.workPanel()->table()->isVisibleTo(&win);   // one piece of work: no list
            line |= win.workPanel()->line()->text().contains(QRegularExpression("^Installing · .*\\d+%"));
            REQUIRE((!win.updateButton()->isEnabled() && !win.rollBackButton()->isEnabled()));   // not twice
            trayTime |= tray.timeAction()->text().contains("elapsed");
        });
        f.setPolicy(2, "2.0.0");
        QTest::mouseClick(check, Qt::LeftButton);
        UPDRAFT_TRY_COMPARE(done.size(), 2, 30000);
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 1)->text(), QStringLiteral("2.0.0"), 5000);
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("two"));
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 3)->text(), QStringLiteral("Up to date"), 3000);
        UPDRAFT_COMPARE(win.productsTable()->item(0, 2)->text(), QStringLiteral("—"));   // what is installed is not on offer
        REQUIRE((sawInstall && rowSays && bar && line && trayTime));
        REQUIRE_MESSAGE((sawPrepare && prepareFirst), "preparing the package shows progress before the script runs");
        REQUIRE(!win.workPanel()->isVisibleTo(&win));
        REQUIRE((win.log()->isVisibleTo(&win) && !win.log()->view()->isVisibleTo(&win)));   // the steps are there for who asks
        win.log()->toggle()->click();
        REQUIRE((win.log()->view()->isVisibleTo(&win) && !win.log()->view()->toPlainText().isEmpty()));
        updraft::test::Look::snapBoth(&win, "4-updated-2.0.0-details");
        win.log()->toggle()->click();
        // History lists both installs with how long they took, newest first, and what the agent noted
        win.views()->show(1);
        QTableWidget *history = win.history()->table();
        UPDRAFT_TRY_COMPARE(history->rowCount(), 2, 3000);
        for (int r = 0; r < 2; ++r) {
            UPDRAFT_COMPARE(history->item(r, 1)->text(), QStringLiteral("Succeeded"));
            REQUIRE_MESSAGE(QRegularExpression("^\\d+:\\d\\d$").match(history->item(r, 4)->text()).hasMatch(), qPrintable(history->item(r, 4)->text()));
        }
        REQUIRE(history->item(0, 3)->text().contains("1.0.0 → 2.0.0"));
        win.history()->filter()->setCurrentIndex(2);
        REQUIRE(history->rowCount() > 2);
        history->selectRow(0);
        REQUIRE((win.history()->details()->isVisible() && !win.history()->details()->text().isEmpty()));
        UPDRAFT_COMPARE(updraft::test::Look::unnamed(&win), QString());
        updraft::test::Look::snapBoth(&win, "4b-history");
        win.views()->show(0);

        // 5. Roll back… says what to, asks, and installs it
        win.productsTable()->selectRow(0);
        QString question;
        bool yes = false;
        win.confirm = [&](const QString &q, const QString &, const QString &verb) { question = q + '/' + verb; return yes; };
        UPDRAFT_TRY(win.rollBackButton()->isEnabled(), 2000);
        QTest::mouseClick(win.rollBackButton(), Qt::LeftButton);
        UPDRAFT_COMPARE(question, QStringLiteral("Roll acme-app back to 1.0.0?/Roll back"));
        REQUIRE(win.rollBackButton()->isEnabled());   // answered with no: nothing was sent
        yes = true;
        QTest::mouseClick(win.rollBackButton(), Qt::LeftButton);
        REQUIRE(!win.rollBackButton()->isEnabled());  // until the agent answers
        UPDRAFT_TRY_COMPARE(done.size(), 3, 30000);
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 1)->text(), QStringLiteral("1.0.0"), 5000);
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 3)->text(), QStringLiteral("Update available"), 5000);
        UPDRAFT_COMPARE(win.updateButton()->text(), QStringLiteral("Update acme-app"));
        REQUIRE((win.updateButton()->isEnabled() && !win.rollBackButton()->isEnabled()));   // the version before it is the newer one
        updraft::test::Look::snapBoth(&win, "5-rolled-back-1.0.0");

        // 6. pause toggles through to the agent; the tray's mark follows the setting, also while the last check failed
        QTest::mouseClick(win.pauseButton(), Qt::LeftButton);
        UPDRAFT_TRY(agentclientTestService->engine().paused(), 3000);
        UPDRAFT_TRY_COMPARE(win.pauseButton()->text(), QStringLiteral("Resume updates"), 3000);
        UPDRAFT_TRY(tray.statusAction()->text().contains("paused") && tray.pauseAction()->isChecked(), 3000);

        // a refusal is a sentence, and the next refresh leaves it on show
        emit agent.requestFailed("setChannel", "channel is required");
        UPDRAFT_COMPARE(win.banner()->text(), QStringLiteral("The channel was not changed: channel is required"));
        agent.refresh();
        updraft::test::Wait::wait(200);
        UPDRAFT_COMPARE(win.banner()->text(), QStringLiteral("The channel was not changed: channel is required"));

        // 7. the agent goes away: banner returns, tray says offline, nothing crashes
        agentclientTestService.reset();
        UPDRAFT_TRY(!agent.connected(), 5000);
        UPDRAFT_TRY(win.banner()->text().contains("not running"), 2000);
        UPDRAFT_COMPARE(win.productsTable()->rowCount(), 0);   // what it said before is no longer known
        REQUIRE(tray.maintenanceMenu()->isEmpty());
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
        win.whatsNew()->openLink = [&](const QUrl &u) { opened << u; };
        ui::TrayController tray(&agent);
        QSignalSpy approval(&agent, &ui::QtAgentClient::approvalNeeded);
        win.resize(900, 640);
        win.show();
        agent.start();
        UPDRAFT_TRY(agent.connected(), 5000);
        REQUIRE(!win.whatsNew()->isVisible());

        f.setPolicy(2, "2.0.0");
        agent.checkNow();
        UPDRAFT_TRY_COMPARE(approval.size(), 1, 30000);
        UPDRAFT_TRY(win.whatsNew()->isVisible(), 5000);
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));   // nothing installed yet
        REQUIRE(win.whatsNew()->notes()->toPlainText().contains("Offline mode"));
        REQUIRE((win.whatsNew()->laterButton()->menu() && win.whatsNew()->laterButton()->menu()->actions().contains(win.whatsNew()->windowAction())));   // there is a maintenance window
        REQUIRE(!win.updateButton()->isVisible());   // one main button at a time
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 3)->text(), QStringLiteral("Ready to install"), 5000);
        // only web links are followed; remote images are not fetched (the view has no network access)
        win.whatsNew()->notes()->anchorClicked(QUrl("file:///etc/passwd"));
        win.whatsNew()->notes()->anchorClicked(QUrl("https://example.com/changes"));
        UPDRAFT_COMPARE(opened, QList<QUrl>{QUrl("https://example.com/changes")});
        UPDRAFT_COMPARE(f.gh.requestsMatching("pixel.png").size(), 0);
        UPDRAFT_COMPARE(updraft::test::Look::unnamed(&win), QString());
        updraft::test::Look::snapBoth(&win, "6-whats-new");

        // an application that is open keeps its update waiting; the window names it
        const PendingRelease asked = PendingRelease::load(agentclientTestService->engine().db(), "acme-app");
        PendingRelease open = asked;
        open.set("reason", "in-use").set("app", "/Applications/Acme Notes.app");
        PendingRelease::save(agentclientTestService->engine().db(), "acme-app", open);
        agentclientTestService->engine().setPaused(true);   // tells the window, and keeps the agent from looking for itself
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 3)->text(), QStringLiteral("Close Acme Notes"), 5000);
        REQUIRE((win.whatsNew()->nowButton()->isEnabled() && !win.whatsNew()->laterButton()->isVisible()));
        updraft::test::snap(&win, "6-close-to-install");
        PendingRelease::save(agentclientTestService->engine().db(), "acme-app", asked);
        agentclientTestService->engine().setPaused(false);
        UPDRAFT_TRY_COMPARE(win.productsTable()->item(0, 3)->text(), QStringLiteral("Ready to install"), 5000);

        // "Pick a time…": the user picks a time; the update waits for it and says so
        REQUIRE(win.whatsNew()->laterButton()->isEnabled());
        // two days from the real clock (always after the agent's pinned one), at 02:00 so the row reads "Installs <day> 02:00"
        const QDateTime chosen(QDateTime::currentDateTime().date().addDays(2), QTime(2, 0));
        win.pickTime = [chosen](const QString &, const QDateTime &) { return chosen; };
        win.whatsNew()->timeAction()->trigger();
        REQUIRE((!win.whatsNew()->nowButton()->isEnabled() && !win.whatsNew()->skipButton()->isEnabled()));   // until the agent answers
        UPDRAFT_TRY(win.productsTable()->item(0, 3)->text().startsWith("Installs "), 5000);
        REQUIRE_MESSAGE(win.productsTable()->item(0, 3)->text().contains(QLocale().toString(chosen, "ddd HH:mm")), qPrintable(win.productsTable()->item(0, 3)->text()));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));
        REQUIRE((win.whatsNew()->nowButton()->isEnabled() && win.whatsNew()->laterButton()->isEnabled()));   // it can still be sped up or moved
        updraft::test::Look::snapBoth(&win, "7-install-at");

        QSignalSpy done(&agent, &ui::QtAgentClient::jobFinished);
        QTest::mouseClick(win.whatsNew()->nowButton(), Qt::LeftButton);
        UPDRAFT_TRY(!done.isEmpty() && done.last().first().toJsonObject().value("state").toString() == "succeeded", 30000);
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("two"));
        UPDRAFT_TRY(!win.whatsNew()->isVisible(), 5000);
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
        QStringList asked;
        bool yes = false;
        panel->confirm = [&](const QString &q, const QString &c, const QString &) { asked << q + ' ' + c; return yes; };

        QSignalSpy done(&agent, &ui::QtAgentClient::jobFinished);
        REQUIRE(engine.install("acme-app", "2.0.0", &err));
        UPDRAFT_TRY(agent.progress().value("phase").toString() == "install" && panel->pauseButton()->isEnabled(), 20000);   // a download can be paused too, but has nothing to roll back
        REQUIRE(panel->title()->text().contains("acme-app 2.0.0"));
        REQUIRE((panel->stopButton()->isEnabled() && !panel->resumeButton()->isVisibleTo(&win)));
        UPDRAFT_COMPARE(updraft::test::Look::unnamed(&win), QString());

        QTest::mouseClick(panel->pauseButton(), Qt::LeftButton);
        UPDRAFT_TRY(panel->resumeButton()->isVisibleTo(&win) && panel->resumeButton()->isEnabled(), 10000);
        REQUIRE((!panel->pauseButton()->isVisibleTo(&win) && panel->stopButton()->isEnabled()));
        UPDRAFT_TRY(!win.banner()->isVisible(), 5000);   // "Pausing" went once it holds: the panel says so
        UPDRAFT_TRY(panel->line()->text().startsWith("Paused"), 3000);
        UPDRAFT_COMPARE(win.badge()->text(), QStringLiteral("Install paused"));   // not "Installing"
        UPDRAFT_COMPARE(win.productsTable()->item(0, 3)->text(), QStringLiteral("Install paused"));
        UPDRAFT_TRY(win.history()->table()->item(0, 1)->text() == "Paused", 3000);   // the history agrees
        updraft::test::Wait::wait(800);
        UPDRAFT_COMPARE(done.size(), 0);   // it holds
        updraft::test::Look::snapBoth(&win, "agent-work-paused");

        // a refusal is shown as the agent's answer, in words
        agent.controlWork("pause", WorkPanelTest::job(agent));
        UPDRAFT_TRY(win.banner()->text().contains("did not pause it: it is already paused"), 5000);

        // Stop… asks first and says what becomes of the changes
        QTest::mouseClick(panel->stopButton(), Qt::LeftButton);
        UPDRAFT_COMPARE(asked, QStringList{"Stop \"Update acme-app 2.0.0\"? What it has changed so far is rolled back."});
        updraft::test::Wait::wait(200);
        UPDRAFT_COMPARE(done.size(), 0);
        QTest::mouseClick(panel->resumeButton(), Qt::LeftButton);
        UPDRAFT_TRY(panel->line()->text().startsWith("Installing") && panel->stopButton()->isEnabled(), 10000);
        yes = true;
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
        UPDRAFT_COMPARE(WorkPanel::stateText(running), QStringLiteral("Running · Installing"));
        UPDRAFT_COMPARE(WorkPanel::forJob(QJsonArray{QJsonObject{{"command", "cmd-1"}}, running}, 4), running);
        REQUIRE(WorkPanel::forJob(QJsonArray{running}, -1).isEmpty());
        // the running install is one of the pieces before the agent's list has it, and only once
        const QJsonObject progress{{"job", 4}, {"kind", "update"}, {"product", "acme-app"}, {"version", "2.0.0"}, {"phase", "install"}, {"progress", 0.4},
                                   {"opIndex", 1}, {"opCount", 5}, {"remaining", 41.0}};
        UPDRAFT_COMPARE(WorkPanel::pieces({}, progress).size(), 1);
        UPDRAFT_COMPARE(WorkPanel::describe(WorkPanel::pieces({}, progress).first().toObject()), QStringLiteral("Update acme-app 2.0.0"));
        UPDRAFT_COMPARE(WorkPanel::pieces(QJsonArray{running}, progress).size(), 1);
        UPDRAFT_COMPARE(WorkPanel::progressLine(progress), QStringLiteral("Installing · step 2 of 5 · 40% · about 0:41 left"));
        REQUIRE(WorkPanel::stopConsequence(running).contains("rolled back"));
        REQUIRE(WorkPanel::stopConsequence(QJsonObject{{"kind", "script"}, {"state", "running"}}).contains("stays as it is"));
        REQUIRE(WorkPanel::answerText("stop", "not-stoppable", false).contains("cannot be cut short"));
        UPDRAFT_COMPARE(WorkPanel::answerText("stop", "weird-new-code", false), QStringLiteral("The agent did not stop it: weird-new-code."));
        REQUIRE(WorkPanel::answerText("stop", {}, true).startsWith("Stopping"));
        UPDRAFT_COMPARE(WorkPanel::answerText("pause", {}, false), QStringLiteral("Paused."));
    }

    // What the window says about a product: "Up to date" only when the agent compared the versions, and never a button
    // for what the agent would refuse.
    void productWords()
    {
        using ui::ProductView;
        const auto view = [](std::initializer_list<std::pair<QString, QJsonValue>> more) {
            QJsonObject o{{"name", "acme"}, {"installed", "2.0.0"}, {"previous", "1.0.0"}, {"channel", "stable"}};
            for (const auto &[k, v] : more) o.insert(k, v);
            return ProductView(o);
        };
        UPDRAFT_COMPARE(view({}).status().text, QStringLiteral("Not checked yet"));
        UPDRAFT_COMPARE(view({{"action", "none"}, {"target", "2.0.0"}}).status().text, QStringLiteral("Up to date"));
        const ProductView lost = view({{"action", "none"}, {"reason", "channel 'stable' not defined"}});
        UPDRAFT_COMPARE(lost.status().text, QStringLiteral("Nothing offered"));
        REQUIRE((lost.status().tone == ui_style::Tone::Warning && lost.updateHeld().contains("no channel \"stable\"")));
        UPDRAFT_COMPARE(view({{"action", "none"}, {"reason", "outside staged rollout (bucket 60 >= 25%)"}}).status().text, QStringLiteral("Not its turn yet"));
        UPDRAFT_COMPARE(view({{"action", "blocked"}, {"reason", "x; target recalled"}}).status().text, QStringLiteral("Recalled"));

        const ProductView newer = view({{"action", "upgrade"}, {"target", "3.0.0"}});
        REQUIRE((newer.updateHeld().isEmpty() && newer.available() == "3.0.0"));
        UPDRAFT_COMPARE(view({{"action", "upgrade"}, {"target", "3.0.0"}, {"skipped", "3.0.0"}}).status().text, QStringLiteral("Skipped 3.0.0"));
        UPDRAFT_COMPARE(view({{"action", "upgrade"}, {"target", "3.1.0"}, {"skipped", "3.0.0"}}).status().text, QStringLiteral("Update available"));
        REQUIRE(!view({{"action", "downgrade"}, {"target", "1.0.0"}}).updateHeld().isEmpty());

        const QJsonObject waits{{"version", "3.0.0"}, {"reason", "approval"}}, early{{"version", "3.0.0"}, {"reason", "rollout"}};
        REQUIRE((view({{"pending", waits}}).asks() && view({{"pending", waits}}).status().text == "Ready to install"));
        REQUIRE((!view({{"pending", early}, {"action", "none"}, {"target", "2.0.0"}}).asks()));   // fetched ahead: not this machine's yet

        REQUIRE(view({}).rollBackHeld().isEmpty());
        REQUIRE(!view({{"previous", ""}}).rollBackHeld().isEmpty());
        REQUIRE(!view({{"previous", "2.1.0"}}).rollBackHeld().isEmpty());   // the agent takes only an older one
        REQUIRE(!view({{"installed", ""}}).rollBackHeld().isEmpty());
        REQUIRE((!ProductView().rollBackHeld().isEmpty() && !ProductView().updateHeld().isEmpty()));
    }

    // What's new and the buttons belong to the selected product, also when another one waits for an answer.
    void theCardBelongsToTheSelectedProduct()
    {
        const std::string name = "updraft-tst-ui-" + std::to_string(QCoreApplication::applicationPid());
        const base::Json products = *base::Json::parse(R"({"products":[
            {"name":"alpha","installed":"1.0.0","channel":"stable","action":"upgrade","target":"1.1.0"},
            {"name":"beta","installed":"1.0.0","channel":"stable","action":"upgrade","target":"2.0.0","pending":{"version":"2.0.0","reason":"approval","notes":"New in beta"}}]})");
        std::vector<std::string> calls;
        io::QtReactor reactor;
        ipc::Server server(reactor, [&](const std::string &m, const base::Json &p) {
            if (m == "status") return ipc::Reply::ok(*base::Json::parse(R"({"state":"idle","lastCheck":"2026-12-20T10:00:00Z"})"));
            if (m == "listProducts") return ipc::Reply::ok(products);
            if (m == "skip" || m == "install" || m == "setChannel") calls.push_back(m + " " + p["product"].asString() + " " + p["version"].asString() + p["channel"].asString());
            return ipc::Reply::ok();
        });
        std::string err;
        REQUIRE_MESSAGE(server.listen(name, false, &err), err);
        ui::QtAgentClient agent({QString::fromStdString(name)});
        ui::MainWindow win(&agent);
        win.resize(860, 620);
        win.show();
        agent.start();
        UPDRAFT_TRY(win.productsTable()->rowCount() == 2, 5000);
        REQUIRE((win.whatsNew()->isVisible() && win.whatsNew()->title().contains("beta 2.0.0")));   // it starts at the one that waits
        updraft::test::Look::snapBoth(&win, "8-two-products");
        win.productsTable()->selectRow(0);
        REQUIRE(!win.whatsNew()->isVisible());
        UPDRAFT_COMPARE(win.updateButton()->text(), QStringLiteral("Update alpha"));
        updraft::test::Look::snapBoth(&win, "8-two-products-other");
        agent.refresh();
        updraft::test::Wait::wait(200);
        UPDRAFT_COMPARE(win.updateButton()->text(), QStringLiteral("Update alpha"));   // a refresh keeps the selection

        win.pickChannel = [](const QString &, const QString &now) { return now == "stable" ? "beta" : ""; };
        win.channelButton()->click();
        win.productsTable()->selectRow(1);
        bool yes = false;
        win.confirm = [&](const QString &q, const QString &, const QString &) { REQUIRE(q == "Skip beta 2.0.0?"); return yes; };
        win.whatsNew()->skipButton()->click();
        yes = true;
        win.whatsNew()->skipButton()->click();
        UPDRAFT_TRY(calls.size() == 2, 5000);
        UPDRAFT_COMPARE(calls[0], std::string("setChannel alpha beta"));
        UPDRAFT_COMPARE(calls[1], std::string("skip beta 2.0.0"));   // once: the first click was answered with no
    }

    void historyPutsInstallsAndNotesTogether()
    {
        using ui::HistoryView;
        const QJsonArray jobs{QJsonObject{{"job", 2}, {"product", "acme"}, {"kind", "update"}, {"from", "1.0.0"}, {"version", "2.0.0"}, {"state", "rolledback"},
                                          {"error", "health check failed"}, {"started", "2026-12-20T10:00:00.000Z"}, {"seconds", 65.0}},
                              QJsonObject{{"job", 1}, {"product", "acme"}, {"kind", "install"}, {"version", "1.0.0"}, {"state", "succeeded"}, {"started", "2026-12-18T10:00:00.000Z"}},
                              QJsonObject{{"job", 3}, {"product", "acme"}, {"kind", "update"}, {"version", "2.0.0"}, {"state", "failed"}, {"error", "cancelled"}, {"started", "2026-12-17T10:00:00.000Z"}}};
        const QJsonArray events{QJsonObject{{"ts", "2026-12-19T10:00:00Z"}, {"level", "warn"}, {"message", "no network"}},
                                QJsonObject{{"ts", "2026-12-16T10:00:00Z"}, {"level", "info"}, {"message", "started"}}};
        const auto all = HistoryView::merged(jobs, events, {}, HistoryView::Show::All);
        QStringList order;
        for (const auto &e : all) order << e.result;
        UPDRAFT_COMPARE(order, QStringList({"Rolled back", "Warning", "Succeeded", "Stopped", "Note"}));
        UPDRAFT_COMPARE(all[0].what, QStringLiteral("Update 1.0.0 → 2.0.0"));
        REQUIRE((all[0].more.contains("health check failed") && all[0].took == "1:05"));
        UPDRAFT_COMPARE(HistoryView::merged(jobs, events, {}, HistoryView::Show::Installs).size(), 3);
        UPDRAFT_COMPARE(HistoryView::merged(jobs, events, {}, HistoryView::Show::Problems).size(), 2);   // stopped by somebody is none
        const QJsonArray held{QJsonObject{{"job", 1}, {"state", "paused"}}};
        UPDRAFT_COMPARE(HistoryView::install(jobs[1].toObject(), held).result, QStringLiteral("Paused"));
    }

    void formsCheckWhileTheyAreFilledIn()
    {
        ui::ChannelForm channel("acme", "stable");
        channel.show();
        REQUIRE(!channel.acceptButton()->isEnabled());   // it is that one already
        REQUIRE(!channel.other()->isVisible());
        channel.list()->setCurrentText("beta");
        REQUIRE((channel.acceptButton()->isEnabled() && channel.channel() == "beta"));
        channel.list()->setCurrentIndex(channel.list()->count() - 1);
        REQUIRE((channel.other()->isVisible() && !channel.acceptButton()->isEnabled()));
        channel.other()->setText(" nightly ");
        REQUIRE((channel.acceptButton()->isEnabled() && channel.channel() == "nightly"));
        channel.other()->setText("stable");
        REQUIRE(!channel.acceptButton()->isEnabled());
        updraft::test::Look::snapBoth(&channel, "form-channel");

        ui::InstallTimeForm time("acme 2.0.0", QDateTime::currentDateTime().addSecs(3600));
        time.show();
        REQUIRE(time.acceptButton()->isEnabled());
        time.edit()->setDateTime(QDateTime::currentDateTime().addDays(-1));
        REQUIRE(!time.acceptButton()->isEnabled());
        updraft::test::Look::snapBoth(&time, "form-install-time");
        time.edit()->setDateTime(QDateTime::currentDateTime().addYears(2));
        REQUIRE(!time.acceptButton()->isEnabled());   // the agent would refuse it
        for (QWidget *w : std::initializer_list<QWidget *>{&channel, &time}) UPDRAFT_COMPARE(updraft::test::Look::unnamed(w), QString());
    }

    // Without a tray icon the app ends with its window, but not under an install or a shared screen.
    void theAppEndsWithItsWindowWhenThereIsNoTray()
    {
        bool reachable = true, needed = true;
        ui::AppLife life({[&] { return reachable; }, [&] { return needed; }}, 20);
        QSignalSpy quit(&life, &ui::AppLife::quit);
        QWidget window;
        window.show();
        life.check();
        reachable = needed = false;
        updraft::test::Wait::wait(100);
        UPDRAFT_COMPARE(quit.size(), 0);   // its window is open
        reachable = true;
        window.hide();
        updraft::test::Wait::wait(100);
        UPDRAFT_COMPARE(quit.size(), 0);   // in the tray, or that may still come
        reachable = false;
        needed = true;
        updraft::test::Wait::wait(100);
        UPDRAFT_COMPARE(quit.size(), 0);
        needed = false;
        UPDRAFT_TRY(quit.size() == 1, 2000);
        updraft::test::Wait::wait(100);
        UPDRAFT_COMPARE(quit.size(), 1);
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
UPDRAFT_CASE(TstUi, aboutSaysHowLongThePolicyIsValid)
UPDRAFT_CASE(TstUi, productWords)
UPDRAFT_CASE(TstUi, theCardBelongsToTheSelectedProduct)
UPDRAFT_CASE(TstUi, historyPutsInstallsAndNotesTogether)
UPDRAFT_CASE(TstUi, formsCheckWhileTheyAreFilledIn)
UPDRAFT_CASE(TstUi, theAppEndsWithItsWindowWhenThereIsNoTray)
