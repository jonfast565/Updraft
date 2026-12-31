// The agent's window end to end (offscreen): a real AgentService and a fake GitHub drive it through the actual client,
// and what a person would click is clicked: nothing running, connect, install with progress, history, roll back, pause.
#include "../../agent/Fixture.h"
#include "../../agent/TestService.h"
#include "../support/GuiTestNetwork.h"
#include "../support/QuickLook.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/ipc/Server.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtTime.h"
#include "updraft/quick_style/Engine.h"
#include "updraft/quick_style/PaneSizes.h"
#include "updraft/quick_style/ReleaseNotes.h"
#include "updraft/ui/AgentWindow.h"
#include "updraft/ui/AppLife.h"
#include "updraft/ui/MakesRoom.h"
#include "updraft/ui/Moments.h"
#include "updraft/ui/Setup.h"
#include "updraft/ui/SingleInstance.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui/WorkWords.h"

#include <QAction>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

using namespace updraft;
using quick_style::PaneSizes;
using updraft::test::QuickLook;

class TstUi : public QObject
{
public:
    // The window with its tray, on an agent that need not be there yet.
    struct Desk
    {
        explicit Desk(const std::string& socket)
            : agent({ QString::fromStdString(socket) }),
              settings(m_dir.filePath("tray.ini"), QSettings::IniFormat),
              tray(&agent, &settings),
              win(&agent, tray.notifier()),
              desk(win.desk()),
              page(desk->page()),
              updates(desk->updates()),
              w(win.window())
        {
            agent.setRetryMs(50);
            win.show();
        }

        QString text(const char* name) const { return QuickLook::text(w, name); }

        bool shown(const char* name) const { return QuickLook::item(w, name); }

        bool enabled(const char* name) const { return QuickLook::enabled(w, name); }

        bool click(const char* name) const { return QuickLook::click(w, name); }

        // A menu item of the "more" menu, clicked.
        bool more(const char* name) const
        {
            if (!click("more"))
            {
                return false;
            }

            test::Wait::wait(50);
            return click(name);
        }

        // A button of the sheet that is open: yes or no.
        bool answer(bool yes) const
        {
            test::Wait::wait(300);

            const bool ok = click(yes ? "yes" : "no");

            test::Wait::wait(300);
            return ok;
        }

        QString line(int row = 0) const
        {
            return updates->data(updates->index(row), ui::UpdatesModel::LineRole).toString();
        }

        QString version() const { return page->from(); }

    private:
        QTemporaryDir m_dir;

    public:
        ui::QtAgentClient agent;
        QSettings settings;
        ui::TrayController tray;
        ui::AgentWindow win;
        ui::AgentDesk* desk;
        ui::ProductPage* page;
        ui::UpdatesModel* updates;
        QQuickWindow* w;
    };

    void aboutSaysHowLongThePolicyIsValid()
    {
        Fixture fixture;
        std::string why;
        std::string err;

        REQUIRE(fixture.init());
        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.topExtra =
            "\"expires\":\"" + base::Time::toIso(base::Time::now() + std::chrono::hours(24 * 30)) + "\",";
        fixture.setPolicy(7, "1.0.0");

        const AgentConfig cfg = fixture.config();
        TestService service(cfg);

        REQUIRE_MESSAGE(service.start(&err), err);

        Desk desk(cfg.ipcName);

        desk.agent.start();
        UPDRAFT_TRY(desk.agent.connected(), 5000);
        REQUIRE(desk.click("place2")); // open while the check runs: it follows
        desk.agent.checkNow();

        const auto policy = [&desk]
        {
            for (const QVariant& v : desk.desk->facts())
            {
                if (v.toMap().value("label") == "Update policy")
                {
                    return v.toMap().value("value").toString();
                }
            }

            return QString();
        };

        UPDRAFT_TRY(policy().startsWith("7, valid until "), 20000);
        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());
        QuickLook::snapBoth(desk.w, "9-this-computer");

        // notifications are set here, and the tray's own item leads here
        REQUIRE(!desk.desk->muted());
        REQUIRE(desk.click("mute"));
        REQUIRE((desk.desk->muted() && desk.tray.notifier()->muted() && !desk.enabled("notify:restart")));
        REQUIRE(desk.click("mute"));
        REQUIRE((!desk.desk->muted() && desk.enabled("notify:restart")));
        desk.desk->setPlace(ui::AgentDesk::Updates);
        desk.win.showNotifications();
        UPDRAFT_COMPARE(desk.desk->place(), int(ui::AgentDesk::Computer));
        UPDRAFT_TRY(!service.engine().busy(), 30000);
    }

    void iconsAreDistinctPerState()
    {
        QSet<qint64> keys;

        for (auto s :
        {
            client::TrayState::Idle, client::TrayState::Working, client::TrayState::Paused, client::TrayState::Error,
            client::TrayState::Offline, client::TrayState::UpdateAvailable
        })
        {
            const QIcon icon = ui::iconFor(s, false);

            REQUIRE(!icon.isNull());
            keys.insert(icon.pixmap(64).toImage().cacheKey());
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
        const auto bright = [](const QImage& i, int x, int y)
        {
            return qGray(i.pixel(x, y)) > 200;
        };

        REQUIRE((bright(quarter, 32, 17) && !bright(quarter, 17, 32)));
        REQUIRE(bright(most, 17, 32));
        UPDRAFT_COMPARE(qAlpha(ui::iconFor(client::TrayState::Working, true, 0.5).pixmap(64).toImage().pixel(47, 32)),
                        0);
    }

    void windowDrivesTheAgentEndToEnd()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);
        const auto v2 =
            fixture.makePackage("2.0.0", { { "app.txt", "two" }, { "big.bin", std::string(48 << 20, 'u') } },
                                &why); // a step with bytes to show

        REQUIRE_MESSAGE((!v1.pkg.empty() && !v2.pkg.empty()), why.c_str());
        fixture.allowDowngrade = true; // step 5 rolls back to it by hand
        fixture.publish("1.0.0", v1);
        fixture.allowDowngrade = false;
        fixture.publish("2.0.0", v2);
        fixture.setPolicy(1, "1.0.0");

        const AgentConfig cfg = fixture.config();
        Desk desk(cfg.ipcName);

        desk.agent.start();

        // 1. no agent yet: the window says so, and nothing can be asked of it
        REQUIRE(desk.shown("nothing"));
        UPDRAFT_COMPARE(desk.text("state"), QStringLiteral("Updater not running"));
        REQUIRE((!desk.enabled("check") && !desk.enabled("pause") && !desk.shown("install")));
        REQUIRE((!desk.tray.checkAction()->isEnabled() && !desk.tray.pauseAction()->isEnabled()));
        QuickLook::snapBoth(desk.w, "1-not-running");
        UPDRAFT_COMPARE(desk.tray.statusAction()->text(), QStringLiteral("Updraft: update agent not running"));

        // 2. the agent comes up: the client connects on its own
        auto service = std::make_unique<TestService>(cfg);
        std::string err;

        REQUIRE_MESSAGE(service->start(&err), err.c_str());
        UPDRAFT_TRY(desk.agent.connected(), 5000);
        UPDRAFT_TRY_COMPARE(desk.updates->rowCount(), 1, 5000);
        test::Wait::wait(50);
        UPDRAFT_COMPARE(desk.text("name"), QStringLiteral("acme-app"));
        UPDRAFT_COMPARE(desk.text("state"), QStringLiteral("Not checked yet")); // nothing is known: not "up to date"
        UPDRAFT_COMPARE(desk.text("badge"), QStringLiteral("Not checked yet"));
        REQUIRE(!desk.shown("install"));
        REQUIRE(desk.page->rollBackHeld().contains("acme-app is not installed."));
        QuickLook::snapBoth(desk.w, "2-connected");

        // 3. Check for updates installs 1.0.0, showing how far it is
        double most = 0;
        bool working = false;

        const auto onProgressChanged = [&]
        {
            working |= desk.page->working();
            most = std::max(most, desk.page->progress());
        };

        connect(&desk.agent, &ui::QtAgentClient::progressChanged, this, onProgressChanged);

        QSignalSpy done(&desk.agent, &ui::QtAgentClient::jobFinished);

        UPDRAFT_TRY(desk.enabled("check"), 2000);
        REQUIRE(desk.click("check"));
        UPDRAFT_TRY_COMPARE(done.size(), 1, 30000);
        REQUIRE(done.first().first().toJsonObject().value("ok").toBool());
        UPDRAFT_TRY_COMPARE(desk.version(), QStringLiteral("1.0.0"), 5000);
        REQUIRE((working && most > 0));
        UPDRAFT_TRY_COMPARE(desk.text("badge"), QStringLiteral("Up to date"), 5000);
        REQUIRE(
            (!desk.shown("install") && desk.text("info").contains("Nothing newer is offered on the stable channel.")));
        UPDRAFT_TRY(!desk.shown("line"), 3000);

        // 4. 2.0.0 is in the policy: the next check applies it. While it installs, the row and the page say how far it
        // is.
        bool row = false;
        bool line = false;
        bool trayTime = false;
        bool prepared = false;
        bool steps = false;
        bool prepareFirst = false;
        bool snapped = false;

        const auto goOn = [&]
        {
            const QJsonObject progress = desk.agent.progress();

            if (progress.value("phase").toString() != u"install" || progress.value("version").toString() != u"2.0.0")
            {
                return;
            }

            if (progress.contains("stage"))
            {
                prepared = true;
                prepareFirst |= !steps;
            } // copying, checking, unpacking the package

            steps |= progress.contains("opIndex");
            row |= desk.line() == "Installing" &&
                   desk.updates->data(desk.updates->index(0), ui::UpdatesModel::VersionRole).toString().endsWith('%');
            line |= desk.page->line().startsWith("Installing");
            REQUIRE((!desk.page->open() && !desk.page->rollBackHeld().isEmpty())); // not twice
            trayTime |= desk.tray.timeAction()->text().contains("elapsed");

            if (!snapped && progress.value("phaseProgress").toDouble() >= 0.3)
            {
                snapped = true;
                QuickLook::settle();
                REQUIRE((desk.shown("line") && desk.shown("stop") && !desk.shown("more")));
            }
        };

        connect(&desk.agent, &ui::QtAgentClient::progressChanged, this, goOn);
        fixture.setPolicy(2, "2.0.0");
        REQUIRE(desk.click("check"));
        UPDRAFT_TRY_COMPARE(done.size(), 2, 30000);
        UPDRAFT_TRY_COMPARE(desk.version(), QStringLiteral("2.0.0"), 5000);
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("two"));
        UPDRAFT_TRY_COMPARE(desk.text("badge"), QStringLiteral("Up to date"), 3000);
        UPDRAFT_COMPARE(desk.page->to(), QString()); // what is installed is not on offer
        REQUIRE((row && line && trayTime));
        REQUIRE_MESSAGE((prepared && prepareFirst), "preparing the package shows progress before the script runs");
        UPDRAFT_TRY(desk.shown("steps") && !desk.shown("log"), 3000); // the steps are there for who asks
        REQUIRE(desk.click("steps"));
        test::Wait::wait(50);
        REQUIRE(!desk.text("log").isEmpty());
        QuickLook::snapBoth(desk.w, "4-updated-steps");

        // History lists both installs, newest first, and what the agent noted
        REQUIRE(desk.click("place1"));

        ui::HistoryModel* history = desk.desk->history();

        UPDRAFT_TRY_COMPARE(history->rowCount(), 2, 3000);
        UPDRAFT_COMPARE(history->title(), QStringLiteral("Update acme-app 1.0.0 to 2.0.0"));
        UPDRAFT_COMPARE(history->result(), QStringLiteral("Succeeded"));
        REQUIRE_MESSAGE(QRegularExpression(", took \\d+:\\d\\d$").match(history->about()).hasMatch(),
                        qPrintable(history->about()));
        history->setShow(ui::HistoryModel::All);
        REQUIRE(history->rowCount() > 2);
        history->select(history->data(history->index(history->rowCount() - 1), ui::HistoryModel::KeyRole).toString());
        test::Wait::wait(50);
        REQUIRE(!desk.text("entryTitle").isEmpty());
        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());
        QuickLook::snapBoth(desk.w, "5-history");
        REQUIRE(desk.click("place0"));

        // 5. Roll back… says what to, asks, and installs it
        test::Wait::wait(50);
        REQUIRE(desk.more("rollBack"));
        UPDRAFT_COMPARE(desk.page->question() + '/' + desk.page->verb(),
                        QStringLiteral("Roll acme-app back to 1.0.0?/Roll back"));
        test::Wait::wait(300);
        QuickLook::snapBoth(desk.w, "6-ask-roll-back");
        REQUIRE(desk.answer(false));
        REQUIRE((desk.page->rollBackHeld().isEmpty() && done.size() == 2)); // answered with no: nothing was sent
        REQUIRE(desk.more("rollBack"));
        REQUIRE(desk.answer(true));
        UPDRAFT_TRY_COMPARE(done.size(), 3, 30000);
        UPDRAFT_TRY_COMPARE(desk.version(), QStringLiteral("1.0.0"), 5000);
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));
        UPDRAFT_TRY_COMPARE(desk.text("badge"), QStringLiteral("Update available"), 5000);
        UPDRAFT_TRY((desk.shown("install") && desk.enabled("install")), 3000);
        REQUIRE(!desk.page->rollBackHeld().isEmpty()); // the version before it is the newer one
        QuickLook::snapBoth(desk.w, "7-rolled-back");
        UPDRAFT_COMPARE(desk.tray.readyActions().size(), 1); // the tray leads to it
        UPDRAFT_COMPARE(desk.tray.readyActions().first()->text(), QStringLiteral("acme-app 2.0.0 is ready…"));

        QSignalSpy asked(&desk.tray, &ui::TrayController::productRequested);

        desk.tray.readyActions().first()->trigger();
        UPDRAFT_COMPARE(asked.size(), 1);
        desk.desk->setPlace(ui::AgentDesk::History);
        desk.win.showProduct(asked.at(0).at(0).toString());
        UPDRAFT_COMPARE(desk.desk->place(), int(ui::AgentDesk::Updates));
        UPDRAFT_COMPARE(desk.updates->current(), ui::UpdatesModel::productKey("acme-app"));
        UPDRAFT_COMPARE(desk.page->name(), QStringLiteral("acme-app"));

        // 6. pause goes through to the agent; the tray's mark follows the setting, also while the last check failed
        REQUIRE(desk.click("pause"));
        UPDRAFT_TRY(service->engine().paused(), 3000);
        UPDRAFT_TRY_COMPARE(desk.text("pause"), QStringLiteral("Resume updates"), 3000);
        UPDRAFT_TRY(desk.tray.statusAction()->text().contains("paused") && desk.tray.pauseAction()->isChecked(), 3000);

        // a refusal is a sentence, the next refresh leaves it on show, and it can be put away
        emit desk.agent.requestFailed("setChannel", "channel is required");
        desk.agent.refresh();
        test::Wait::wait(200);
        UPDRAFT_COMPARE(desk.desk->message(), QStringLiteral("The channel was not changed: channel is required"));
        REQUIRE(desk.shown("message"));
        QuickLook::snapBoth(desk.w, "8-message");
        desk.desk->dismiss();
        test::Wait::wait(50);
        REQUIRE(!desk.shown("message"));

        // 7. the agent goes away: what it said is no longer known, and nothing crashes
        service.reset();
        UPDRAFT_TRY(!desk.agent.connected(), 5000);
        UPDRAFT_TRY_COMPARE(desk.updates->rowCount(), 0, 2000);
        test::Wait::wait(50);
        REQUIRE(desk.shown("nothing"));
        REQUIRE(desk.tray.maintenanceMenu()->isEmpty());
        REQUIRE(desk.tray.statusAction()->text().contains("not running"));
    }

    // Repair for what is installed; Change only when its setup kept a package of that very version.
    void theTrayChangesAndRepairs()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.sectionExtra =
            "  AddUninstallEntry \"acme-app\" \"Acme\" \"1.0.0\" \"Acme\" \"$INSTDIR/uninstall\" /modify \"$INSTDIR/setup --modify $INSTDIR\"\n";

        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);

        REQUIRE_MESSAGE(!v1.pkg.empty(), why.c_str());
        fixture.publish("1.0.0", v1);
        fixture.setPolicy(1, "1.0.0");

        const AgentConfig cfg = fixture.config();
        TestService service(cfg);
        std::string err;

        REQUIRE_MESSAGE(service.start(&err), err.c_str());

        ui::QtAgentClient agent({ QString::fromStdString(cfg.ipcName) });

        agent.setRetryMs(50);

        ui::TrayController tray(&agent);
        const QString asked = QString::fromStdString(fixture.root + "/asked");
        const QString setup = QString::fromStdString(fixture.root + "/fake-setup");

        REQUIRE(writeFile(setup.toStdString(), "#!/bin/sh\necho \"$@\" > '" + asked.toStdString() + ".tmp' && mv '" +
                                                   asked.toStdString() + ".tmp' '" + asked.toStdString() + "'\n"));
        QFile::setPermissions(setup, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        ui::Setup::use(setup);

        QSignalSpy done(&agent, &ui::QtAgentClient::jobFinished);

        agent.start();
        UPDRAFT_TRY(agent.connected() && !agent.products().isEmpty(), 5000);
        REQUIRE(!tray.maintenanceMenu()->menuAction()->isVisible()); // nothing is installed
        agent.checkNow();
        UPDRAFT_TRY_COMPARE(done.size(), 1, 30000);

        const auto product = [&]
        {
            return tray.maintenanceMenu()->actions().value(0) ? tray.maintenanceMenu()->actions().value(0)->menu()
                                                              : nullptr;
        };

        UPDRAFT_TRY(product() && product()->actions().size() == 2, 5000);
        REQUIRE(tray.maintenanceMenu()->menuAction()->isVisible());
        UPDRAFT_COMPARE(product()->title(), QStringLiteral("acme-app 1.0.0"));
        updraft::test::snap(&tray.menu(), "tray-menu");
        updraft::test::snap(product(), "tray-menu-product");

        REQUIRE(writeFile(fixture.instDir() + "/bin/app.txt", "damaged"));
        UPDRAFT_COMPARE(product()->actions().at(1)->text(), QStringLiteral("Repair"));
        product()->actions().at(1)->trigger();
        UPDRAFT_TRY_COMPARE(done.size(), 2, 30000);
        REQUIRE(done.at(1).first().toJsonObject().value("ok").toBool());
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));
#ifndef Q_OS_WIN
        UPDRAFT_TRY(product() && product()->actions().size() == 2, 5000);
        product()->actions().at(0)->trigger();
        UPDRAFT_TRY(QFile::exists(asked), 5000);
        UPDRAFT_COMPARE(readAll(asked.toStdString()), "--modify " + fixture.instDir() + "\n");
#endif

        // a kept package of another version would put that one back: no Change
        REQUIRE(writeFile(fixture.instDir() + "/.updraft/state.json", R"({"version":"0.9.0"})"));
        agent.refresh();
        UPDRAFT_TRY(product() && product()->actions().size() == 1, 5000);
        UPDRAFT_COMPARE(product()->actions().at(0)->text(), QStringLiteral("Repair"));
        ui::Setup::use({});
    }

    void ctlWaitFollowsTheJobAndListsJobs()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 =
            fixture.makePackage("1.0.0", { { "app.txt", "one" }, { "big.bin", std::string(32 << 20, 'b') } }, &why);

        REQUIRE_MESSAGE(!v1.pkg.empty(), why.c_str());
        fixture.publish("1.0.0", v1);
        fixture.setPolicy(1, "1.0.0");

        const AgentConfig cfg = fixture.config(); // the agent only checks when asked: just the install below

        TestService service(cfg);
        {
            std::string text;

            REQUIRE_MESSAGE(service.start(&text), text.c_str());
        }

        // the agent's fake GitHub lives in this process: run updraftctl without blocking the event loop
        const auto ctl = [&](const QStringList& args, QString* outText, QString* errText)
        {
            QProcess process;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();

            env.insert("UPDRAFT_PROGRESS", "lines"); // no terminal here: ask for the line form of the bar
            process.setProcessEnvironment(env);
            process.start(UPDRAFTCTL_EXE, QStringList{ "agent" } + args +
                                              QStringList{ "--socket", QString::fromStdString(cfg.ipcName) });

            if (!process.waitForStarted(5000))
            {
                return -1;
            }

            QDeadlineTimer limit(60000);
            while (process.state() != QProcess::NotRunning && !limit.hasExpired())
            {
                ::updraft::test::Wait::wait(20);
            }

            if (process.state() != QProcess::NotRunning)
            {
                process.kill();
                process.waitForFinished();
                return -2;
            }

            *outText = QString::fromUtf8(process.readAllStandardOutput());
            *errText = QString::fromUtf8(process.readAllStandardError());

            return process.exitCode();
        };

        QString text;
        QString otherText;

        UPDRAFT_COMPARE(ctl({ "install", "acme-app", "1.0.0", "--wait" }, &text, &otherText), 0);
        REQUIRE_MESSAGE(QRegularExpression("install acme-app 1.0.0: done in \\d+:\\d\\d").match(text).hasMatch(),
                        qPrintable(text + otherText));
        REQUIRE_MESSAGE((otherText.contains("100%") && otherText.contains("elapsed")),
                        qPrintable(otherText)); // the bar, line by line
        REQUIRE_MESSAGE(otherText.split('\n', Qt::SkipEmptyParts).size() >= 3, qPrintable(otherText));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));

        UPDRAFT_COMPARE(ctl({ "jobs" }, &text, &otherText), 0);
        REQUIRE_MESSAGE(
            QRegularExpression("#\\d+  \\S+ \\S+  acme-app  install 1.0.0  succeeded\\s+\\d+:\\d\\d  \\[#{20}\\] 100%")
                .match(text)
                .hasMatch(),
            qPrintable(text));

        // a failing job: --wait says why and exits 1
        REQUIRE(ctl({ "install", "acme-app", "9.9.9", "--wait" }, &text, &otherText) != 0);
        REQUIRE_MESSAGE(otherText.contains("error: resolve:"),
                        qPrintable(otherText)); // the job ran and failed (not a refused call)
    }

    // install_mode "ask": the window shows what is new from the release notes; Install now goes through IPC
    void whatsNewAsksBeforeInstalling()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string err;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why);

        fixture.publish("1.0.0", v1);
        fixture.notes = "## Acme 2.0\n\n- **Offline mode**: keep working without a network\n- Sync is twice as fast\n\n"
                        "![tracking](https://example.com/pixel.png)\n\n[Full changelog](https://example.com/changes)";
        fixture.publish("2.0.0", v2);
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.installMode = "ask";
        cfg.maintenanceWindow = *MaintenanceWindow::fromJson(
            QtJson::fromQt(QJsonObject{ { "start", "02:00" }, { "end", "05:00" } }), nullptr);
        TestService service(cfg);

        REQUIRE_MESSAGE(service.start(&err), err.c_str());

        AgentEngine& engine = service.engine();

        const auto clock = []
        {
            return updraft::QtTime::toStd(QDateTime(QDate(2026, 12, 16), QTime(12, 0)));
        };

        engine.setClock(clock);                             // outside the window
        REQUIRE(engine.install("acme-app", "1.0.0", &err)); // the first version, by hand
        UPDRAFT_TRY(!engine.busy(), 30000);

        Desk desk(cfg.ipcName);
        QSignalSpy approval(&desk.agent, &ui::QtAgentClient::approvalNeeded);

        desk.agent.start();
        UPDRAFT_TRY(desk.agent.connected(), 5000);
        REQUIRE(!desk.page->asks());
        fixture.setPolicy(2, "2.0.0");
        desk.agent.checkNow();
        UPDRAFT_TRY_COMPARE(approval.size(), 1, 30000);
        UPDRAFT_TRY(desk.shown("notes") && desk.enabled("install"), 5000);
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one")); // nothing installed yet
        REQUIRE(desk.text("notes").contains("Offline mode"));
        REQUIRE(desk.page->offersWindow()); // there is a maintenance window
        UPDRAFT_TRY_COMPARE(desk.line(), QStringLiteral("Ready to install"), 5000);
        UPDRAFT_COMPARE(fixture.gh.requestsMatching("pixel.png").size(), 0);
        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());
        QuickLook::snapBoth(desk.w, "10-whats-new");

        // an application that is open keeps its update waiting; the window names it
        const PendingRelease asked = PendingRelease::load(engine.db(), "acme-app");
        PendingRelease open = asked;

        open.set("reason", "in-use").set("app", "/Applications/Acme Notes.app");
        PendingRelease::save(engine.db(), "acme-app", open);
        engine.setPaused(true); // tells the window, and keeps the agent from looking for itself
        UPDRAFT_TRY_COMPARE(desk.line(), QStringLiteral("Close Acme Notes"), 5000);
        test::Wait::wait(50);
        REQUIRE((desk.enabled("install") && !desk.shown("later")));
        PendingRelease::save(engine.db(), "acme-app", asked);
        engine.setPaused(false);
        UPDRAFT_TRY_COMPARE(desk.line(), QStringLiteral("Ready to install"), 5000);

        // Later, "Pick a time…": what is typed is checked, and the update waits for it and says so
        test::Wait::wait(50);
        REQUIRE(desk.click("later"));
        test::Wait::wait(200);
        REQUIRE(desk.shown("inWindow"));
        QuickLook::snapBoth(desk.w, "11-later-menu");
        REQUIRE(desk.click("atTime"));
        test::Wait::wait(300);
        REQUIRE(desk.enabled("yes"));

        QQuickItem* day = QuickLook::item(desk.w, "day");
        QQuickItem* time = QuickLook::item(desk.w, "time");

        REQUIRE((day && time));
        time->setProperty("text", "25:00");
        REQUIRE(!desk.enabled("yes"));
        QuickLook::snapBoth(desk.w, "12-pick-a-time");
        day->setProperty("currentIndex", 0);
        time->setProperty("text", "0:00");
        REQUIRE(!desk.enabled("yes")); // it is past

        // two days from the real clock (always after the agent's pinned one), at 02:00
        const QDateTime chosen(QDate::currentDate().addDays(2), QTime(2, 0));

        day->setProperty("currentIndex", 2);
        time->setProperty("text", "2:00");

        bool held = false;

        const auto onChanged = [&]
        {
            held |= !desk.page->open();
        };

        const auto watch = connect(desk.page, &ui::ProductPage::changed, this, onChanged);

        REQUIRE(desk.click("yes"));
        disconnect(watch);
        REQUIRE(held); // until the agent answers
        UPDRAFT_TRY(desk.line().startsWith("Installs "), 5000);
        REQUIRE_MESSAGE((desk.line().contains(QLocale().toString(chosen, "ddd")) &&
                         desk.line().contains(QLocale().toString(chosen.time(), QLocale::ShortFormat))),
                        qPrintable(desk.line()));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));
        test::Wait::wait(300);
        REQUIRE((desk.enabled("install") && desk.enabled("later"))); // it can still be sped up or moved
        QuickLook::snapBoth(desk.w, "13-waits");

        QSignalSpy done(&desk.agent, &ui::QtAgentClient::jobFinished);

        REQUIRE(desk.click("install"));
        UPDRAFT_TRY(!done.isEmpty() && done.last().first().toJsonObject().value("state").toString() == "succeeded",
                    30000);
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("two"));
        UPDRAFT_TRY(!desk.page->asks(), 5000);
    }

    // Release notes come from outside: no HTML, no pictures, and only web and mail links are followed.
    void releaseNotesAreOnlyText()
    {
        using quick_style::ReleaseNotes;
        const QString html = ReleaseNotes::html(
            "Hi <img src='https://x/a.png'> <script>x</script> ![pic](https://x/b.png) ![ref][r]\n\n[r]: https://x/c.png\n\n**bold**",
            Qt::blue);

        REQUIRE(!html.contains("<img", Qt::CaseInsensitive));
        REQUIRE(!html.contains("<script", Qt::CaseInsensitive));
        REQUIRE((html.contains("bold") && html.contains("pic")));

        QList<QUrl> opened;

        const auto body = [&opened](const QUrl& u)
        {
            opened << u;
        };

        const auto before = std::exchange(ReleaseNotes::opener(), body);

        for (const char* u :
        {
            "file:///etc/passwd", "javascript:alert(1)", "smb://host/x", "changes.html",
            "https://example.com/changes"
        })
        {
            ReleaseNotes::open(QUrl(u));
        }

        ReleaseNotes::opener() = before;
        UPDRAFT_COMPARE(opened, QList<QUrl>{ QUrl("https://example.com/changes") });

        for (const char* u : { "https://example.com/a.qml", "file:///tmp/a.png", "http://127.0.0.1/a" })
        {
            REQUIRE(!quick_style::Engine::compiledIn(QUrl(u)));
        }

        REQUIRE(quick_style::Engine::compiledIn(QUrl("qrc:/qt/qml/Updraft/Style/UText.qml")));
    }

    // Work under way: the window offers only what the agent says it would do, sends it, and shows the answer, a refusal
    // included. Paused, the update holds; resumed and stopped, it rolls back.
    void windowStopsPausesAndResumesWorkUnderWay()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string err;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);

        fixture.sectionExtra =
            "  Sleep 300\n  Sleep 300\n  Sleep 300\n  Sleep 300\n  Sleep 300\n  Sleep 300\n  Sleep 300\n  Sleep 300\n";

        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" }, { "new.txt", "added in v2" } }, &why);

        REQUIRE_MESSAGE((!v1.pkg.empty() && !v2.pkg.empty()), why.c_str());
        fixture.publish("1.0.0", v1);
        fixture.publish("2.0.0", v2);
        fixture.setPolicy(1, "1.0.0");

        const AgentConfig cfg = fixture.config();
        TestService service(cfg);

        REQUIRE_MESSAGE(service.start(&err), err.c_str());

        AgentEngine& engine = service.engine();

        REQUIRE(engine.install("acme-app", "1.0.0", &err));
        UPDRAFT_TRY(!engine.busy(), 30000);

        Desk desk(cfg.ipcName);

        desk.agent.start();
        UPDRAFT_TRY(desk.agent.connected() && desk.updates->rowCount() == 1, 5000);
        REQUIRE(!desk.page->working()); // nothing under way

        QSignalSpy done(&desk.agent, &ui::QtAgentClient::jobFinished);

        REQUIRE(engine.install("acme-app", "2.0.0", &err));
        UPDRAFT_TRY(desk.agent.progress().value("phase").toString() == "install" && desk.enabled("hold"),
                    20000); // a download can be paused too, but has nothing to roll back
        UPDRAFT_COMPARE(desk.page->to(), QStringLiteral("2.0.0"));
        REQUIRE((desk.enabled("stop") && !desk.shown("resume")));
        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());

        QQuickItem* work = QuickLook::item(desk.w, "work");

        work->setProperty("still", 1e9); // the second half of a double click on "Install now" does nothing
        REQUIRE((desk.click("hold") && desk.click("stop")));
        test::Wait::wait(300);
        REQUIRE((desk.enabled("hold") && !desk.shown("resume") && !desk.shown("yes")));
        work->setProperty("still", 0);
        REQUIRE(desk.click("hold"));
        UPDRAFT_TRY(desk.enabled("resume"), 10000);
        REQUIRE((!desk.shown("hold") && desk.enabled("stop")));
        UPDRAFT_TRY(desk.desk->message().isEmpty(), 5000); // "Pausing" went once it holds: the page says so
        UPDRAFT_TRY(desk.text("line").startsWith("Paused"), 3000);
        UPDRAFT_COMPARE(desk.text("state"), QStringLiteral("Install paused")); // not "Installing"
        UPDRAFT_COMPARE(desk.line(), QStringLiteral("Paused"));
        UPDRAFT_TRY(desk.desk->history()->result() == "Paused", 3000); // the history agrees
        test::Wait::wait(800);
        UPDRAFT_COMPARE(done.size(), 0); // it holds
        QuickLook::snapBoth(desk.w, "14-paused");

        // a refusal is shown as the agent's answer, in words
        desk.agent.controlWork("pause", desk.updates->work().value("job").toInt());
        UPDRAFT_TRY(desk.desk->message().contains("did not pause it: it is already paused"), 5000);

        // Stop… asks first and says what becomes of the changes
        REQUIRE(desk.click("stop"));
        UPDRAFT_COMPARE(desk.page->question() + ' ' + desk.page->consequence(),
                        QStringLiteral("Stop \"Update acme-app 2.0.0\"? What it has changed so far is rolled back."));
        REQUIRE(desk.answer(false));
        UPDRAFT_COMPARE(done.size(), 0);
        REQUIRE(desk.click("resume"));
        UPDRAFT_TRY(desk.text("line").startsWith("Installing") && desk.enabled("stop"), 10000);
        REQUIRE(desk.click("stop"));
        REQUIRE(desk.answer(true));
        UPDRAFT_TRY_COMPARE(done.size(), 1, 30000);

        const QJsonObject over = done.first().first().toJsonObject();

        REQUIRE_MESSAGE(over.value("state").toString() == "rolledback", QJsonDocument(over).toJson().toStdString());
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));
        UPDRAFT_TRY(!desk.page->working(), 5000);
        UPDRAFT_TRY(!desk.desk->message().startsWith("Stopping"), 5000); // nothing under way: the answer goes with it
    }

    void workWordsFollowTheAgentsAnswer()
    {
        using ui::WorkWords;

        for (const char* e : { "cancelled", "download: cancelled", "resolve: cancelled" })
        {
            REQUIRE(WorkWords::stopped(QJsonObject{ { "state", "failed" }, { "error", e } }));
        }

        for (const char* e : { "", "download: HTTP 404", "install: cancelled by the vendor" })
        {
            REQUIRE(!WorkWords::stopped(QJsonObject{ { "error", e } }));
        }

        const QJsonObject running
        {
            {
                "job",
                4
            },
            {
                "kind",
                "install"
            },
            {
                "action",
                "update"
            },
            {
                "product",
                "acme-app"
            },
            {
                "version",
                "2.0.0"
            },
            {
                "state",
                "running"
            },
            {
                "phase",
                "install"
            },
            {
                "can",
                QJsonArray{ "stop", "pause" }
            }
        };

        REQUIRE(WorkWords::allows(running, "pause"));
        REQUIRE(!WorkWords::allows(running, "resume"));
        REQUIRE(!WorkWords::allows({}, "stop"));
        UPDRAFT_COMPARE(WorkWords::describe(running), QStringLiteral("Update acme-app 2.0.0"));
        UPDRAFT_COMPARE(WorkWords::describe(QJsonObject{ { "kind", "script" } }),
                        QStringLiteral("Script from the fleet"));
        UPDRAFT_COMPARE(WorkWords::stateText(running), QStringLiteral("Running, Installing"));
        UPDRAFT_COMPARE(WorkWords::forJob(QJsonArray{ QJsonObject{ { "command", "cmd-1" } }, running }, 4), running);
        REQUIRE(WorkWords::forJob(QJsonArray{ running }, -1).isEmpty());

        // the running install is one of the pieces before the agent's list has it, and only once
        const QJsonObject progress
        {
            {
                "job",
                4
            },
            {
                "kind",
                "update"
            },
            {
                "product",
                "acme-app"
            },
            {
                "version",
                "2.0.0"
            },
            {
                "phase",
                "install"
            },
            {
                "progress",
                0.4
            },
            {
                "opIndex",
                1
            },
            {
                "opCount",
                5
            },
            {
                "remaining",
                41.0
            }
        };

        UPDRAFT_COMPARE(WorkWords::pieces({}, progress).size(), 1);
        UPDRAFT_COMPARE(WorkWords::describe(WorkWords::pieces({}, progress).first().toObject()),
                        QStringLiteral("Update acme-app 2.0.0"));
        UPDRAFT_COMPARE(WorkWords::pieces(QJsonArray{ running }, progress).size(), 1);
        UPDRAFT_COMPARE(WorkWords::progressLine(progress), QStringLiteral("Installing, step 2 of 5, about 0:41 left"));
        REQUIRE((WorkWords::overall(progress) < 0 && WorkWords::overallLine(progress).isEmpty())); // the only one

        QJsonObject second = progress;

        second.insert("number", 2);
        second.insert("of", 5);
        UPDRAFT_COMPARE(qRound(100 * WorkWords::overall(second)), 28);
        UPDRAFT_COMPARE(WorkWords::overallLine(second), QStringLiteral("All packages: 2 of 5"));
        second.insert("number", 6);
        REQUIRE(WorkWords::overall(second) < 0);
        REQUIRE(WorkWords::stopConsequence(running).contains("rolled back"));
        REQUIRE(WorkWords::stopConsequence(QJsonObject{ { "kind", "script" }, { "state", "running" } })
                    .contains("stays as it is"));
        REQUIRE(WorkWords::answerText("stop", "not-stoppable", false).contains("can't be stopped safely"));
        UPDRAFT_COMPARE(WorkWords::answerText("stop", "weird-new-code", false),
                        QStringLiteral("The agent did not stop it: weird-new-code."));
        REQUIRE(WorkWords::answerText("stop", {}, true).startsWith("It stops at its next safe point"));
        UPDRAFT_COMPARE(WorkWords::answerText("pause", {}, false), QStringLiteral("Paused."));
    }

    // What the window says about a product: "Up to date" only when the agent compared the versions, and never a button
    // for what the agent would refuse.
    void productWords()
    {
        using ui::ProductView;

        const auto view = [](std::initializer_list<std::pair<QString, QJsonValue>> more)
        {
            QJsonObject object
            {
                {
                    "name",
                    "acme"
                },
                {
                    "installed",
                    "2.0.0"
                },
                {
                    "previous",
                    "1.0.0"
                },
                {
                    "channel",
                    "stable"
                }
            };

            for (const auto& [k, v] : more)
            {
                object.insert(k, v);
            }

            return ProductView(object);
        };

        UPDRAFT_COMPARE(view({}).status().text, QStringLiteral("Not checked yet"));
        UPDRAFT_COMPARE(view({ { "action", "none" }, { "target", "2.0.0" } }).status().text,
                        QStringLiteral("Up to date"));

        const ProductView lost = view({ { "action", "none" }, { "reason", "channel 'stable' not defined" } });

        UPDRAFT_COMPARE(lost.status().text, QStringLiteral("Nothing offered"));
        REQUIRE((lost.status().tone == ui_style::Tone::Warning && lost.updateHeld().contains("no channel \"stable\"")));
        UPDRAFT_COMPARE(
            view({ { "action", "none" }, { "reason", "outside staged rollout (bucket 60 >= 25%)" } }).status().text,
            QStringLiteral("Not its turn yet"));
        UPDRAFT_COMPARE(view({ { "action", "blocked" }, { "reason", "x; target recalled" } }).status().text,
                        QStringLiteral("Recalled"));

        const ProductView newer = view({ { "action", "upgrade" }, { "target", "3.0.0" } });

        REQUIRE((newer.updateHeld().isEmpty() && newer.available() == "3.0.0"));
        UPDRAFT_COMPARE(view({ { "action", "upgrade" }, { "target", "3.0.0" }, { "skipped", "3.0.0" } }).status().text,
                        QStringLiteral("Skipped 3.0.0"));
        UPDRAFT_COMPARE(view({ { "action", "upgrade" }, { "target", "3.1.0" }, { "skipped", "3.0.0" } }).status().text,
                        QStringLiteral("Update available"));
        REQUIRE(!view({ { "action", "downgrade" }, { "target", "1.0.0" } }).updateHeld().isEmpty());

        const QJsonObject waits
        {
            {
                "version",
                "3.0.0"
            },
            {
                "reason",
                "approval"
            }
        };

        const QJsonObject early
        {
            {
                "version",
                "3.0.0"
            },
            {
                "reason",
                "rollout"
            }
        };

        REQUIRE((view({ { "pending", waits } }).asks() &&
                 view({ { "pending", waits } }).status().text == "Ready to install"));
        REQUIRE((!view({ { "pending", early }, { "action", "none" }, { "target", "2.0.0" } })
                      .asks())); // fetched ahead: not this machine's yet

        REQUIRE(view({}).rollBackHeld().isEmpty());
        REQUIRE(!view({ { "previous", "" } }).rollBackHeld().isEmpty());
        REQUIRE(!view({ { "previous", "2.1.0" } }).rollBackHeld().isEmpty()); // the agent takes only an older one
        REQUIRE(!view({ { "installed", "" } }).rollBackHeld().isEmpty());
        REQUIRE((!ProductView().rollBackHeld().isEmpty() && !ProductView().updateHeld().isEmpty()));
    }

    // What's new and the buttons belong to the selected product, also when another one waits for an answer, and a
    // question stays about the product it was asked for.
    void thePageBelongsToTheSelectedProduct()
    {
        const std::string name = "updraft-tst-ui-" + std::to_string(QCoreApplication::applicationPid());
        const base::Json products = *base::Json::parse(R"({"products":[
            {"name":"alpha","installed":"1.0.0","channel":"stable","action":"upgrade","target":"1.1.0"},
            {"name":"beta","installed":"1.0.0","channel":"stable","action":"upgrade","target":"2.0.0","pending":{"version":"2.0.0","reason":"approval","notes":"New in beta"}}]})");
        std::vector<std::string> calls;
        io::QtReactor reactor;

        const auto handler = [&](const std::string& m, const base::Json& p)
        {
            if (m == "status")
            {
                return ipc::Reply::ok(*base::Json::parse(R"({"state":"idle","lastCheck":"2026-12-20T10:00:00Z"})"));
            }

            if (m == "listProducts")
            {
                return ipc::Reply::ok(products);
            }

            if (m == "skip" || m == "install" || m == "setChannel")
            {
                calls.push_back(m + " " + p["product"].asString() + " " + p["version"].asString() +
                                p["channel"].asString());
            }

            return ipc::Reply::ok();
        };

        ipc::Server server(reactor, handler);
        std::string err;

        REQUIRE_MESSAGE(server.listen(name, false, &err), err);

        Desk desk(name);

        desk.agent.start();
        UPDRAFT_TRY(desk.updates->rowCount() == 2, 5000);
        test::Wait::wait(50);
        UPDRAFT_COMPARE(desk.text("name"), QStringLiteral("beta")); // it starts at the one that waits
        REQUIRE(desk.shown("notes"));

        // by keyboard alone: into the list with Tab, where it shows, and to the other row
        QQuickItem* rows = QuickLook::item(desk.w, "products");

        REQUIRE((rows->hasActiveFocus() && !rows->property("keyed").toBool()));
        QTest::keyClick(desk.w, Qt::Key_Tab);
        test::Wait::wait(50);
        REQUIRE(!rows->hasActiveFocus());
        QTest::keyClick(desk.w, Qt::Key_Tab, Qt::ShiftModifier);
        test::Wait::wait(50);
        REQUIRE((rows->hasActiveFocus() && rows->property("keyed").toBool()));
        QTest::keyClick(desk.w, Qt::Key_Down);
        test::Wait::wait(50);
        UPDRAFT_COMPARE(desk.text("name"), QStringLiteral("alpha"));
        REQUIRE((!desk.shown("notes") && desk.enabled("install")));
        desk.agent.refresh();
        test::Wait::wait(200);
        UPDRAFT_COMPARE(desk.page->name(), QStringLiteral("alpha")); // a refresh keeps the selection

        // the channel is checked while it is filled in
        REQUIRE(desk.more("channel"));
        test::Wait::wait(300);
        REQUIRE(!desk.enabled("yes")); // it is that one already

        QQuickItem* list = QuickLook::item(desk.w, "channelList");

        REQUIRE(list);
        list->setProperty("currentIndex", 2); // another one
        test::Wait::wait(50);
        REQUIRE((desk.shown("channelName") && !desk.enabled("yes")));
        QuickLook::item(desk.w, "channelName")->setProperty("text", "stable");
        REQUIRE(!desk.enabled("yes"));
        QuickLook::snapBoth(desk.w, "15-channel");
        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());
        QuickLook::item(desk.w, "channelName")->setProperty("text", " nightly ");
        desk.updates->select(ui::UpdatesModel::productKey("beta")); // the question stays alpha's
        REQUIRE(desk.answer(true));
        UPDRAFT_TRY(calls.size() == 1, 5000);
        UPDRAFT_COMPARE(calls[0], std::string("setChannel alpha nightly"));

        desk.agent.refresh();
        UPDRAFT_TRY(desk.enabled("skip"), 5000);
        REQUIRE(desk.click("skip"));
        UPDRAFT_COMPARE(desk.page->question(), QStringLiteral("Skip beta 2.0.0?"));
        REQUIRE(desk.answer(false));
        REQUIRE(desk.click("skip"));
        test::Wait::wait(300);
        QTest::keyClick(desk.w, Qt::Key_Escape); // Esc is no, too
        test::Wait::wait(300);
        REQUIRE(desk.click("skip"));
        REQUIRE(desk.answer(true));
        UPDRAFT_TRY(calls.size() == 2, 5000);
        test::Wait::wait(100);
        UPDRAFT_COMPARE(calls.size(), std::size_t(2)); // once
        UPDRAFT_COMPARE(calls[1], std::string("skip beta 2.0.0"));
    }

    // Every text can be read on what it stands on, in light and dark.
    void coloursCanBeRead()
    {
        const auto light = [](const QColor& color)
        {
            const auto part = [](double value)
            {
                return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
            };

            return 0.2126 * part(color.redF()) + 0.7152 * part(color.greenF()) + 0.0722 * part(color.blueF());
        };

        const auto ratio = [&](const QColor& a, const QColor& b)
        {
            const double x = light(a);
            const double y = light(b);

            return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
        };

        quick_style::Theme* theme = quick_style::Theme::instance();

        for (const bool dark : { true, false })
        {
            theme->force(dark);

            for (const QColor& under :
                 { theme->page(), theme->panel(), theme->ground(), theme->raised(), theme->selected() })
            {
                for (const QColor& word : { theme->ink(), theme->muted(), theme->accent() })
                {
                    REQUIRE_MESSAGE(ratio(word, under) >= 4.5, qPrintable(word.name() + " on " + under.name()));
                }

                const bool isGround = under == theme->ground(); // no tones on it
                for (int i = 1; i < theme->tones().size(); ++i)
                {
                    REQUIRE_MESSAGE((isGround || ratio(theme->tones()[i], under) >= 4.5),
                                    qPrintable(theme->tones()[i].name() + " on " + under.name()));
                }

                if (under != theme->selected())
                {
                    REQUIRE_MESSAGE(ratio(theme->edge(), under) >= 3, qPrintable("edge on " + under.name()));
                }
            }

            for (int i = 1; i < theme->tones().size(); ++i)
            {
                REQUIRE_MESSAGE(ratio(theme->tones()[i], theme->tints()[i]) >= 4.5,
                                qPrintable(theme->tones()[i].name()));
            }

            for (const QColor& hue : theme->hues())
            {
                REQUIRE_MESSAGE(ratio(hue, theme->page()) >= 4.5, qPrintable(hue.name()));
            }

            REQUIRE(
                (ratio(theme->onAccent(), theme->accent()) >= 4.5 && ratio(theme->page(), theme->tones()[5]) >= 4.5));
        }

        REQUIRE((ratio(Qt::white, QColor("#b42318")) >= 4.5 &&
                 ratio(QColor("#7a1a12"), Qt::white) >= 4.5)); // the sharing banner
        theme->force({});
    }

    // The edges between the panes are pulled, moved with the arrow keys and put back; the sidebar folds.
    void panesTakeTheSizeAPersonGivesThem()
    {
        PaneSizes* sizes = PaneSizes::instance();

        sizes->keepIn(nullptr);

        Desk desk("updraft-none-panes");

        QuickLook::pull(desk.w, "sidebarEdge", { 30, 0 });
        UPDRAFT_COMPARE(sizes->sizes().value("sidebar").toInt(), 194);
        QuickLook::pull(desk.w, "sidebarEdge", { 300, 0 });
        UPDRAFT_COMPARE(sizes->sizes().value("sidebar").toInt(), 224); // the page needs the rest
        QuickLook::snapBoth(desk.w, "16-wide-sidebar");
        QuickLook::pull(desk.w, "listEdge", { 40, 0 });
        UPDRAFT_COMPARE(sizes->sizes().value("list").toInt(), 276);

        REQUIRE(desk.click("foldSidebar"));
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::version(desk.w), quick_style::Theme::version());
        QuickLook::snapBoth(desk.w, "16-folded");
        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());
        REQUIRE(desk.click("foldSidebar"));
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::version(desk.w), "Updraft " + quick_style::Theme::version());
        UPDRAFT_COMPARE(sizes->sizes().value("sidebar").toInt(), 224); // as before

        QuickLook::pull(desk.w, "sidebarEdge", { -180, 0 });
        UPDRAFT_COMPARE(sizes->folded(), QStringList{ "sidebar" });
        QuickLook::item(desk.w, "sidebarEdge")->forceActiveFocus();
        QTest::keyClick(desk.w, Qt::Key_Right);
        UPDRAFT_COMPARE(sizes->folded(), QStringList());
        QTest::keyClick(desk.w, Qt::Key_Left);
        UPDRAFT_COMPARE(sizes->sizes().value("sidebar").toInt(), 208);

        const QQuickItem* edge = QuickLook::item(desk.w, "sidebarEdge");

        QTest::mouseDClick(desk.w, Qt::LeftButton, {}, edge->mapToScene(QPointF(3, 200)).toPoint());
        REQUIRE(!sizes->sizes().contains("sidebar"));
        sizes->keepIn(nullptr);
    }

    void paneSizesAreKept()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("look.ini");

        const auto open = [&]
        {
            return std::make_unique<QSettings>(file, QSettings::IniFormat);
        };

        PaneSizes* sizes = PaneSizes::instance();

        sizes->keepIn(open());
        sizes->set("list", 301.6);
        sizes->set("detail", 5);
        sizes->fold("sidebar", true);
        sizes->save();
        sizes->keepIn(nullptr);
        REQUIRE((sizes->sizes().isEmpty() && sizes->folded().isEmpty()));

        const auto stored = open();

        stored->setValue("panes/" + QCoreApplication::applicationName() + "/size/runs", "wide");
        stored->sync();
        sizes->keepIn(open());
        UPDRAFT_COMPARE(sizes->sizes(), QVariantMap({ { "list", 302 }, { "detail", PaneSizes::kLeast } }));
        UPDRAFT_COMPARE(sizes->folded(), QStringList{ "sidebar" });
        sizes->keepIn(nullptr);
    }

    // Nothing is cut off or unreachable at the smallest size, where the sidebar shows only its icons.
    void theSmallestWindowHasEverything()
    {
        Desk desk("updraft-none-small");

        UPDRAFT_COMPARE(QuickLook::version(desk.w), "Updraft " + quick_style::Theme::version());
        desk.w->resize(desk.w->minimumSize());
        test::Wait::wait(100);
        UPDRAFT_COMPARE(QuickLook::version(desk.w), quick_style::Theme::version());
        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());

        for (const char* place : { "place1", "place2", "place0" })
        {
            REQUIRE(desk.click(place));
        }

        QuickLook::snapBoth(desk.w, "16-smallest");
    }

    // Updates and history: what a person types narrows the list down, and what is hidden can't be acted on by mistake.
    void lookingForAnUpdate()
    {
        const std::string name = "updraft-tst-find-" + std::to_string(QCoreApplication::applicationPid());
        io::QtReactor reactor;

        const auto handler = [&](const std::string& m, const base::Json&)
        {
            if (m == "status")
            {
                return ipc::Reply::ok(*base::Json::parse(R"({"state":"idle","lastCheck":"2026-12-20T10:00:00Z"})"));
            }

            if (m == "listProducts")
            {
                return ipc::Reply::ok(*base::Json::parse(R"({"products":[
                {"name":"Paint Shop","installed":"1.0.0","channel":"stable","action":"upgrade","target":"1.1.0"},
                {"name":"Fonts","installed":"1.0.0","channel":"stable","action":"upgrade","target":"2.0.0"},
                {"name":"Paint Tools","installed":"3.0.0","channel":"stable","action":"none"}]})"));
            }

            if (m == "jobs")
            {
                return ipc::Reply::ok(*base::Json::parse(R"({"jobs":[
                {"job":2,"product":"Fonts","kind":"update","from":"0.9.0","version":"1.0.0","state":"failed","error":"The disk is full","started":"2026-12-20T10:00:00.000Z"},
                {"job":1,"product":"Paint Shop","kind":"install","version":"1.0.0","state":"succeeded","started":"2026-12-18T10:00:00.000Z"}]})"));
            }

            return ipc::Reply::ok();
        };

        ipc::Server server(reactor, handler);
        std::string err;

        REQUIRE_MESSAGE(server.listen(name, false, &err), err);

        Desk desk(name);

        desk.agent.start();
        UPDRAFT_TRY(desk.updates->rowCount() == 3, 5000);

        const auto type = [&](const char* text)
        {
            for (const char* c = text; *c; ++c)
            {
                QTest::keyClick(desk.w, *c);
            }

            test::Wait::wait(50);
        };

        const auto press = [&](Qt::Key key)
        {
            QTest::keyClick(desk.w, key);
            test::Wait::wait(50);
        };

        const auto find = [&]
        {
            QTest::keySequence(desk.w, QKeySequence::Find);
            test::Wait::wait(50);
        };

        find();
        REQUIRE(QuickLook::item(desk.w, "updatesSearch")->hasActiveFocus());
        type("tools PAINT");
        UPDRAFT_COMPARE(desk.updates->rowCount(), 1);
        UPDRAFT_COMPARE(desk.text("name"), QStringLiteral("Paint Tools"));
        UPDRAFT_COMPARE(desk.updates->ready(), 2); // the number beside "Updates" stays
        desk.agent.refresh();
        test::Wait::wait(200);
        UPDRAFT_COMPARE(desk.updates->rowCount(), 1); // through a refresh, too
        QuickLook::snapBoth(desk.w, "16-find-update");
        press(Qt::Key_Down);
        REQUIRE(QuickLook::item(desk.w, "products")->hasActiveFocus());
        find();
        type("zzz"); // in place of what was there
        UPDRAFT_COMPARE(desk.updates->search(), QStringLiteral("zzz"));
        REQUIRE((desk.shown("noUpdateFound") && !desk.shown("install") && !desk.shown("nothing") &&
                 desk.updates->product().empty()));
        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());
        QuickLook::snapBoth(desk.w, "17-no-update-found");
        REQUIRE(desk.click("allUpdates"));
        UPDRAFT_COMPARE(desk.updates->rowCount(), 3);
        UPDRAFT_COMPARE(QuickLook::item(desk.w, "updatesSearch")->property("text").toString(), QString());
        find();
        type("fonts");
        desk.updates->select(ui::UpdatesModel::productKey("Paint Shop")); // as the tray does
        REQUIRE((desk.updates->search().isEmpty() && desk.text("name") == "Paint Shop"));
        find();
        type("fonts");
        press(Qt::Key_Escape);
        UPDRAFT_COMPARE(desk.updates->rowCount(), 3);

        desk.desk->setPlace(ui::AgentDesk::History);

        ui::HistoryModel* history = desk.desk->history();

        UPDRAFT_TRY(history->rowCount() == 2, 5000);
        find();
        type("disk full"); // why it failed counts as well
        UPDRAFT_COMPARE(history->rowCount(), 1);
        REQUIRE(history->title().contains("Fonts"));
        QuickLook::snapBoth(desk.w, "18-find-history");
        find();
        type("zzz");
        REQUIRE((history->rowCount() == 0 && !history->chosen()));
        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());
        REQUIRE(desk.click("allHistory"));
        REQUIRE((history->rowCount() == 2 && history->search().isEmpty() && history->show() == ui::HistoryModel::All));

        desk.desk->setPlace(ui::AgentDesk::Computer);
        find(); // no software is offered: nothing happens
        UPDRAFT_COMPARE(desk.desk->place(), int(ui::AgentDesk::Computer));
    }

    void historyPutsInstallsAndNotesTogether()
    {
        using ui::HistoryModel;

        const QJsonArray jobs
        {
            QJsonObject
            {
                { "job", 2 },
                { "product", "acme" },
                { "kind", "update" },
                { "from", "1.0.0" },
                { "version", "2.0.0" },
                { "state", "rolledback" },
                { "error", "health check failed" },
                { "started", "2026-12-20T10:00:00.000Z" },
                { "seconds", 65.0 }
            },
            QJsonObject
            {
                { "job", 1 },
                { "product", "acme" },
                { "kind", "install" },
                { "version", "1.0.0" },
                { "state", "succeeded" },
                { "started", "2026-12-18T10:00:00.000Z" }
            },
            QJsonObject
            {
                { "job", 3 },
                { "product", "acme" },
                { "kind", "update" },
                { "version", "2.0.0" },
                { "state", "failed" },
                { "error", "cancelled" },
                { "started", "2026-12-17T10:00:00.000Z" }
            }
        };

        const QJsonArray events
        {
            QJsonObject{ { "ts", "2026-12-19T10:00:00Z" }, { "level", "warn" }, { "message", "no network" } },
            QJsonObject{ { "ts", "2026-12-16T10:00:00Z" }, { "level", "info" }, { "message", "started" } }
        };

        const auto all = HistoryModel::merged(jobs, events, {}, HistoryModel::All);
        QStringList order;

        for (const auto& e : all)
        {
            order << e.result;
        }

        UPDRAFT_COMPARE(order, QStringList({ "Rolled back", "Warning", "Succeeded", "Stopped", "Note" }));
        UPDRAFT_COMPARE(all[0].title, QStringLiteral("Update acme 1.0.0 to 2.0.0"));
        REQUIRE((all[0].text.contains("health check failed") && all[0].took == "1:05"));
        UPDRAFT_COMPARE(HistoryModel::merged(jobs, events, {}, HistoryModel::Installs).size(), 3);

        const QJsonArray waits
        {
            QJsonObject
            {
                { "job", 9 },
                { "product", "acme-app" },
                { "version", "2.0.0" },
                { "kind", "install" },
                { "state", "awaiting-approval" },
                { "started", "2026-12-20T10:00:00" }
            }
        };

        REQUIRE(HistoryModel::merged(waits, {}, {}, HistoryModel::Installs).isEmpty()); // nothing was installed
        UPDRAFT_COMPARE(HistoryModel::merged(waits, {}, {}, HistoryModel::All).value(0).result,
                        QStringLiteral("Downloaded, waiting for approval"));
        UPDRAFT_COMPARE(HistoryModel::merged(jobs, events, {}, HistoryModel::Problems).size(),
                        2); // stopped by somebody is none

        const QJsonArray held
        {
            QJsonObject{ { "job", 1 }, { "state", "paused" } }
        };

        UPDRAFT_COMPARE(HistoryModel::install(jobs[1].toObject(), held).result, QStringLiteral("Paused"));
    }

    void timesAreChecked()
    {
        using ui::Moments;
        const QDateTime now(QDate(2026, 12, 23), QTime(14, 0));

        UPDRAFT_COMPARE(Moments::problem(now.addSecs(60), now), QString());
        REQUIRE(!Moments::problem(now, now).isEmpty());
        REQUIRE(!Moments::problem({}, now).isEmpty());
        UPDRAFT_COMPARE(Moments::time(" 7:05 "), QTime(7, 5));

        for (const char* t : { "", "25:00", "noon", "12:60" })
        {
            REQUIRE(!Moments::time(t).isValid());
        }

        UPDRAFT_COMPARE(Moments::daysAhead(QDate::currentDate()).size(), Moments::kDays);
        UPDRAFT_COMPARE(Moments::daysAhead(QDate::currentDate()).first(), QStringLiteral("Today"));
    }

    // Without a tray icon the app ends with its window, but not under an install or a shared screen.
    void theAppEndsWithItsWindowWhenThereIsNoTray()
    {
        bool reachable = true;
        bool needed = true;

        const auto isReachable = [&]
        {
            return reachable;
        };

        const auto isNeeded = [&]
        {
            return needed;
        };

        ui::AppLife life({ isReachable, isNeeded }, 20);
        QSignalSpy quit(&life, &ui::AppLife::quit);
        QQuickWindow window;

        window.show();
        life.check();
        reachable = needed = false;
        updraft::test::Wait::wait(100);
        UPDRAFT_COMPARE(quit.size(), 0); // its window is open
        reachable = true;
        window.hide();
        updraft::test::Wait::wait(100);
        UPDRAFT_COMPARE(quit.size(), 0); // in the tray, or that may still come
        reachable = false;
        needed = true;
        updraft::test::Wait::wait(100);
        UPDRAFT_COMPARE(quit.size(), 0);
        needed = false;
        UPDRAFT_TRY(quit.size() == 1, 2000);
        updraft::test::Wait::wait(100);
        UPDRAFT_COMPARE(quit.size(), 1);
    }

    // Only its own update, and only when it is really this program that is in the way.
    void theAppMakesRoomForItsUpdate()
    {
        const updraft::test::TempDir dir;
        const QString folder = QString::fromStdString(dir.path());
        const QString program = folder + "/bin/updraft";

        REQUIRE(QDir().mkpath(folder + "/bin"));

        {
            QFile file(program);

            REQUIRE(file.open(QIODevice::WriteOnly));
        }

        const auto waiting = [](const QString& name, const QString& reason, const QString& app)
        {
            return QJsonArray
            {
                QJsonObject
                {
                    { "name", name },
                    { "pending", QJsonObject{ { "reason", reason }, { "app", app } } }
                }
            };
        };

        REQUIRE(ui::MakesRoom::waitsFor(waiting("updraft-window", "in-use", folder), program));
        REQUIRE(ui::MakesRoom::waitsFor(waiting("updraft", "in-use", program), program)); // an .msi names the program
        REQUIRE(!ui::MakesRoom::waitsFor(waiting("updraft", "in-use", folder + "/updraft-fleet.exe"), program));
        REQUIRE(!ui::MakesRoom::waitsFor(waiting("updraft-window", "window", folder), program));
        REQUIRE(!ui::MakesRoom::waitsFor(waiting("updraft-fleet", "in-use", folder), program));
        REQUIRE(!ui::MakesRoom::waitsFor(waiting("updraft-window", "in-use", folder + "/bi"), program));
        REQUIRE(!ui::MakesRoom::waitsFor(waiting("updraft-window", "in-use", QString()), program));
        REQUIRE(!ui::MakesRoom::waitsFor({}, program));
    }

    // A second tray app asks the first to show its window instead of adding a tray icon of its own.
    void aSecondInstanceAsksTheFirstToShow()
    {
        const QString name = "updraft-test-ui-" + QString::number(QCoreApplication::applicationPid());
        ui::SingleInstance first(name);
        ui::SingleInstance second(name);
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
UPDRAFT_CASE(TstUi, releaseNotesAreOnlyText)
UPDRAFT_CASE(TstUi, windowStopsPausesAndResumesWorkUnderWay)
UPDRAFT_CASE(TstUi, workWordsFollowTheAgentsAnswer)
UPDRAFT_CASE(TstUi, aboutSaysHowLongThePolicyIsValid)
UPDRAFT_CASE(TstUi, productWords)
UPDRAFT_CASE(TstUi, thePageBelongsToTheSelectedProduct)
UPDRAFT_CASE(TstUi, coloursCanBeRead)
UPDRAFT_CASE(TstUi, theSmallestWindowHasEverything)
UPDRAFT_CASE(TstUi, panesTakeTheSizeAPersonGivesThem)
UPDRAFT_CASE(TstUi, paneSizesAreKept)
UPDRAFT_CASE(TstUi, lookingForAnUpdate)
UPDRAFT_CASE(TstUi, historyPutsInstallsAndNotesTogether)
UPDRAFT_CASE(TstUi, timesAreChecked)
UPDRAFT_CASE(TstUi, theAppEndsWithItsWindowWhenThereIsNoTray)
UPDRAFT_CASE(TstUi, theAppMakesRoomForItsUpdate)
