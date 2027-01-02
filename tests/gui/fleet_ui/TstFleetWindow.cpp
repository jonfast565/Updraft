// The console's Qt Quick window (offscreen), against a real in-process fleet server with accounts: used as a person
// would, with clicks and keys. UPDRAFT_SCREENSHOTS=<dir> saves it in light and dark mode.
#include "../../accounts/AccountsServer.h"
#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "FleetWindowWorld.h"
#include "support/MailSink.h"
#include "updraft/base/Time.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/fleet_forms/BootProfilesForm.h"
#include "updraft/fleet_forms/MessageForm.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_forms/VmListForm.h"
#include "updraft/fleet_ui/FleetTray.h"
#include "updraft/fleet_ui/LocalAccountForm.h"
#include "updraft/help/HelpPages.h"
#include "updraft/quick_style/HelpDoor.h"
#include "updraft/quick_style/PaneSizes.h"
#include "updraft/session_ui/MachineLimits.h"
#include "updraft/session_ui/TerminalDesk.h"
#include "updraft/ui_style/Icons.h"

#include <QApplication>
#include <QFile>
#include <QGuiApplication>
#include <QPoint>
#include <QTemporaryDir>
#include <QTimer>
#include <QWindow>

using namespace updraft;
using namespace updraft::fleet_ui;
using test::AccountsServer;
using test::QuickLook;

class TstFleetWindow : public QObject
{
public:
    void signingInAndOut()
    {
        FleetWindowWorld world;
        QQuickWindow* window = world.w();

        UPDRAFT_COMPARE(QuickLook::text(window, "connection"), QString("Not connected"));
        world.look("console-0-signed-out");

        QSet<QString> words; // each page says what is to be seen there

        for (const int place :
        {
            ConsoleDesk::Overview, ConsoleDesk::Machines, ConsoleDesk::Software, ConsoleDesk::Rollouts,
            ConsoleDesk::Scripts, ConsoleDesk::Compliance
        })
        {
            world.desk()->setPlace(place);
            words << world.desk()->signInWords();
        }

        UPDRAFT_COMPARE(int(words.size()), 6);
        world.look("console-0-signed-out-rules");
        world.desk()->setPlace(ConsoleDesk::Overview);
        world.signIn("alice", "not this");
        UPDRAFT_TRY(QuickLook::item(window, "signInProblem"), 10000); // it stays, and says why
        world.look("console-1-sign-in");
        REQUIRE(!world.client.connected());
        world.type("password", AccountsServer::kPassword);
        QTest::keyClick(window, Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.machines()->total(), 3, 10000);
        UPDRAFT_TRY_COMPARE(QuickLook::text(window, "connection"), QString("Connected"), 5000);
        REQUIRE(world.desk()->account().startsWith("alice"));
        REQUIRE(QuickLook::item(window, "place8")); // Accounts, for an admin

        world.machines()->list()->choose(FleetWindowWorld::kLow);
        world.desk()->signOut();
        UPDRAFT_TRY_COMPARE(world.machines()->total(), 0, 5000); // nothing of it stays
        UPDRAFT_COMPARE(world.machines()->chosen(), 0);
        UPDRAFT_COMPARE(world.machines()->detail()->machine(), QString());
        UPDRAFT_COMPARE(world.desk()->overview()->total(), 0);
        REQUIRE(!QuickLook::item(window, "place8"));
    }

    void aViewerLooksAtRolloutsOnly()
    {
        FleetWindowWorld world;

        world.enter("vera");
        world.desk()->setPlace(ConsoleDesk::Rollouts);
        UPDRAFT_TRY(QuickLook::item(world.w(), "newRollout"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "newRollout"));
        REQUIRE(!world.desk()->rollouts()->staged()->whyNot().isEmpty());
        REQUIRE(!world.desk()->rollouts()->commands()->whyNot().isEmpty());
        REQUIRE(!world.desk()->rollouts()->review()->whyNotDeny().isEmpty());
        REQUIRE(!QuickLook::item(world.w(), "emptyAction")); // nothing is offered that would be refused
        world.enter("oscar");
        UPDRAFT_TRY(QuickLook::enabled(world.w(), "newRollout"), 5000);
        UPDRAFT_COMPARE(world.desk()->rollouts()->commands()->whyNot(), QString());
    }

    // What the server raised is on the first page: seen, silenced, and gone when it is over.
    void openAlertsAreSeenAndSilenced()
    {
        FleetWindowWorld world;
        const std::string alice = world.s.token("alice");

        const auto saved = [&](const char* path, const char* body)
        {
            return test::Fetch::run("PUT", world.s.base() + path, alice, body).status;
        };

        UPDRAFT_COMPARE(
            saved("/admin/rules",
                  R"({"rules":[{"id":"disk","title":"Room on the disk","fact":"disk.free_gb","op":"ge","value":10}]})"),
            200);
        UPDRAFT_COMPARE(saved("/admin/alerts/settings", R"({"rules":[{"rule":"disk","minutes":0}]})"), 200);

        const auto look = [&]
        {
            const auto tickAlerts = [&]
            {
                world.s.server().alerts().tick(base::Time::now());
            };

            world.s.server().exclusively(tickAlerts);
        };

        look();
        world.enter("vera");

        QQuickWindow* window = world.w();
        AlertsDesk* desk = world.desk()->alerts();

        UPDRAFT_TRY_COMPARE(desk->rows()->count(), 1, 10000);

        const QString key = desk->rows()->rows()[0].value("key").toString();

        REQUIRE(desk->rows()->rows()[0].value("text").toString().startsWith("Build Mac: Room on the disk"));
        UPDRAFT_TRY(QuickLook::item(window, "acknowledge-" + key), 5000);
        REQUIRE(!QuickLook::enabled(window, "acknowledge-" + key)); // a viewer only sees
        world.report(FleetWindowWorld::kRoomy, "Front desk", R"({"disk.free_gb":2})");
        look();
        UPDRAFT_TRY_COMPARE(desk->rows()->count(), 2, 10000); // the server says so, nobody asked
        world.enter("oscar");
        UPDRAFT_TRY(QuickLook::enabled(window, "acknowledge-" + key), 5000);
        world.look("overview-alerts");
        REQUIRE(QuickLook::click(window, "acknowledge-" + key));
        UPDRAFT_TRY_COMPARE(desk->fresh(), 1, 5000);
        REQUIRE(desk->rows()->rows()[1].value("line").toString().contains("Seen by oscar"));
        REQUIRE(QuickLook::click(window, "silence-" + key));
        UPDRAFT_TRY(QuickLook::item(window, "silenceFor"), 5000);
        UPDRAFT_COMPARE(desk->whom().first(), QString("Only Build Mac"));
        world.look("overview-alerts-silence");
        REQUIRE(QuickLook::click(window, "yes"));
        UPDRAFT_TRY_COMPARE(desk->silences()->count(), 1, 5000);
        REQUIRE(desk->rows()->rows()[1].value("line").toString().contains("Silenced"));
        world.look("overview-alerts-silenced");
        REQUIRE(QuickLook::click(window, "tellAgain-machine:" + FleetWindowWorld::kLow));
        UPDRAFT_TRY_COMPARE(desk->silences()->count(), 0, 5000);

        for (const QString& id : { FleetWindowWorld::kLow, FleetWindowWorld::kRoomy })
        {
            world.report(id, "x", R"({"disk.free_gb":200})");
        }

        look();
        UPDRAFT_TRY(!desk->shown(), 10000);
        REQUIRE(!QuickLook::item(window, "openAlerts"));
    }

    void theServerIsToldWhomToTell()
    {
        test::MailSink sink;
        FleetWindowWorld world;

        world.enter("alice");

        fleet_ui::SettingsDesk* settings = world.desk()->settings();

        world.desk()->openSettings("alerts");

        AlertsForm* form = settings->alerts();

        UPDRAFT_TRY_MESSAGE(form->ready(), qPrintable(form->words()), 5000);
        world.core.saveRules(QJsonArray
        {
            QJsonObject
            {
                { "id", "disk" },
                { "title", "Room on the disk" },
                { "fact", "disk.free_gb" },
                { "op", "ge" },
                { "value", 10 }
            }
        });
        UPDRAFT_TRY_COMPARE(form->rules()->count(), 1, 5000);
        world.look("settings-alerts-off");
        REQUIRE(QuickLook::click(world.w(), "alertsContact"));
        world.type("alerts" + QString::number(AlertsForm::ContactMinutes), "2");
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "alertsWhy"), QString("After minutes: From 5 minutes to 7 days"));
        REQUIRE(!QuickLook::enabled(world.w(), "alertsSave"));
        world.type("alerts" + QString::number(AlertsForm::ContactMinutes), "15");
        REQUIRE(QuickLook::click(world.w(), "alertsRule-disk"));
        world.type("alertsAfter-disk", "20");
        REQUIRE(QuickLook::click(world.w(), "alertsHelp"));
        REQUIRE(form->help());
        REQUIRE((QuickLook::click(world.w(), "alertsRights") && form->rights()));
        REQUIRE(QuickLook::click(world.w(), "alertsMail"));

        const auto field = [](AlertsForm::Field x)
        {
            return "alerts" + QString::number(x);
        };

        world.type(field(AlertsForm::MailTo), "ann@example.com, bo");
        UPDRAFT_COMPARE(form->problems()[AlertsForm::MailTo], QString("Not an address: bo"));
        world.type(field(AlertsForm::MailTo), "ann@example.com, bo@example.com");
        world.type(field(AlertsForm::MailFrom), "updraft@example.com");
        world.type(field(AlertsForm::MailServer), "127.0.0.1");
        form->setSecurity(1);
        UPDRAFT_COMPARE(form->texts()[AlertsForm::MailPort], QString("465")); // the usual one comes along
        form->setSecurity(2);
        world.type(field(AlertsForm::MailPort), QString::number(sink.port()));
        form->setSecurity(0);
        UPDRAFT_COMPARE(form->texts()[AlertsForm::MailPort], QString::number(sink.port())); // one that was typed stays
        form->setSecurity(2);
        REQUIRE(!QuickLook::item(world.w(), "alertsWhy"));
        QuickLook::item(world.w(), "alertsTestMail")->forceActiveFocus(); // brings it into view
        QuickLook::settle();
        REQUIRE(QuickLook::click(world.w(), "alertsTestMail"));
        UPDRAFT_TRY(!form->busy(), 10000);
        REQUIRE_MESSAGE(form->saidTone() == int(ui_style::Tone::Success), qPrintable(form->said()));
        UPDRAFT_COMPARE(sink.mails().size(), std::size_t(1)); // what was typed, before it is saved
        UPDRAFT_COMPARE(sink.mails()[0].to.size(), std::size_t(2));
        world.look("settings-alerts-mail");

        world.type(field(AlertsForm::MailUser), "ann");
        REQUIRE((!QuickLook::enabled(world.w(), "alertsSave") &&
                 QuickLook::text(world.w(), "alertsWhy").startsWith("Password: ")));

        QQuickItem* box = QuickLook::item(world.w(), "alertsPassword");

        REQUIRE(box);
        box->setProperty("text", "SECRET-ONE");
        QuickLook::settle();
        REQUIRE(QuickLook::enabled(world.w(), "alertsSave"));
        form->save(box->property("text").toString(), {});
        UPDRAFT_TRY(!form->busy(), 10000);
        REQUIRE_MESSAGE(form->said() == "Saved.", qPrintable(form->said()));
        REQUIRE((!form->edited() && form->passwordSet() && box->property("text").toString().isEmpty()));
        REQUIRE(!form->texts().join(u' ').contains("SECRET"));
        UPDRAFT_COMPARE(settings->sections()->rows()[4].value("line").toString(), QString("On"));
        world.type(field(AlertsForm::MailServer), "localhost"); // another server does not get the password of this one
        REQUIRE((!form->passwordSet() && !QuickLook::enabled(world.w(), "alertsSave")));
        world.look("settings-alerts-other-server");
        form->undo();
        REQUIRE((!form->edited() && form->passwordSet() && form->texts()[AlertsForm::MailServer] == "127.0.0.1"));
        emit world.core.session()->forgotten();
        REQUIRE((!form->ready() && form->texts()[AlertsForm::MailServer].isEmpty()));
    }

    void whatHappenedHereAndOnTheServer()
    {
        FleetWindowWorld world;

        world.enter("alice");

        QQuickWindow* window = world.w();
        ActivityDesk* desk = world.desk()->activity();

        world.core.showNotice("Saved <b>it</b>.", ui_style::Tone::Success);
        world.core.showNotice("The server said no.", ui_style::Tone::Danger);
        world.desk()->setPlace(ConsoleDesk::Activity);
        UPDRAFT_COMPARE(desk->rows()->rows()[0].value("text").toString(),
                        QString("The server said no.")); // newest first
        UPDRAFT_COMPARE(desk->rows()->rows()[0].value("result").toString(), QString("Problem"));
        world.look("activity-1-session");

        const int all = desk->rows()->count();

        world.desk()->dismiss(); // it floats over the switch
        QuickLook::settle();
        REQUIRE(QuickLook::click(window, "problemsOnly"));
        REQUIRE((desk->rows()->count() > 0 && desk->rows()->count() < all));
        world.type("activitySearch", "nothing like it");
        UPDRAFT_COMPARE(desk->state(), int(ActivityDesk::NoMatch));
        REQUIRE(QuickLook::click(window, "emptyAction"));
        UPDRAFT_COMPARE(desk->rows()->count(), all);

        REQUIRE(QuickLook::click(window, "choice1"));
        UPDRAFT_TRY(desk->state() == ActivityDesk::Shown, 10000); // at least that alice signed in
        REQUIRE(QuickLook::item(window, "source"));
        REQUIRE(desk->rows()->rows()[0].value("details").toString().contains("alice"));
        world.look("activity-2-record");
        world.desk()->signOut();
        UPDRAFT_TRY_COMPARE(desk->rows()->count(), 0, 5000); // nothing of it stays for the next person

        for (int i = 0; i < ActivityDesk::kMaxSession + 5; ++i)
        {
            desk->add("again", ui_style::Tone::Neutral);
        }

        desk->setView(ActivityDesk::Session);
        UPDRAFT_COMPARE(desk->rows()->count(), ActivityDesk::kMaxSession);
    }

    void theOverviewLeadsToTheMachines()
    {
        FleetWindowWorld world;

        world.enter("alice");

        QQuickWindow* window = world.w();

        UPDRAFT_TRY_COMPARE(world.desk()->overview()->total(), 3, 5000);
        world.lastSeenDaysAgo(FleetWindowWorld::kSilent, 30);
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(world.desk()->overview()->online(), 2, 10000);
        UPDRAFT_COMPARE(world.desk()->overview()->needing(), 1);
        UPDRAFT_COMPARE(world.desk()->overview()->compliance(), QString("No rules"));

        OverviewModel judged;

        judged.put(
        {
            QJsonObject{ { "id", "a" }, { "compliance", QJsonObject{ { "rate", 0 }, { "fail", 1 } } } },
            QJsonObject{ { "id", "b" } }
        },
                   {}, {});
        UPDRAFT_COMPARE(judged.compliance(), QString("0 of 2"));
        world.look("console-2-overview");
        REQUIRE(QuickLook::click(window, "online"));
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Machines));
        UPDRAFT_COMPARE(world.machines()->list()->count(), 2);
        REQUIRE(QuickLook::item(window, "chip-status")); // it says that it is filtered

        world.desk()->setPlace(ConsoleDesk::Overview);
        REQUIRE(QuickLook::click(window, "needing"));
        UPDRAFT_COMPARE(world.machines()->list()->count(), 1);

        // A machine opened from the list of those is shown although a filter hides it.
        world.machines()->setSearch("Build");
        UPDRAFT_COMPARE(world.machines()->list()->count(), 0);
        REQUIRE(QuickLook::item(window, "noMatch"));
        world.look("console-3-no-match");
        world.desk()->openMachine(FleetWindowWorld::kSilent);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ FleetWindowWorld::kSilent });
        UPDRAFT_COMPARE(world.machines()->search(), QString());
    }

    void severalAreChosenAndStayChosen()
    {
        FleetWindowWorld world;

        world.enter("oscar");

        QQuickWindow* window = world.w();

        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.look("console-4-machines");
        world.clickRow(FleetWindowWorld::kLow);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ FleetWindowWorld::kLow });
        UPDRAFT_COMPARE(QuickLook::text(window, "machineName"), QString("Build Mac"));
        UPDRAFT_TRY(world.machines()->detail()->known(), 5000);
        world.look("console-5-machine");

        const auto width = [&]
        {
            return QuickLook::item(window, "tabs")->width();
        };

        const qreal usual = width();

        QuickLook::pull(window, "detailEdge", { -60, 0 }); // to the left: the details get wider
        UPDRAFT_COMPARE(qRound(width() - usual), 60);
        quick_style::PaneSizes::instance()->reset("detail");
        QuickLook::settle();
        UPDRAFT_COMPARE(qRound(width() - usual), 0);
        world.clickRow(FleetWindowWorld::kSilent, Qt::ShiftModifier);
        UPDRAFT_COMPARE(world.machines()->chosen(), 3);
        world.clickRow(FleetWindowWorld::kRoomy, Qt::ControlModifier);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(),
                        (QStringList{ FleetWindowWorld::kLow, FleetWindowWorld::kSilent }));
        UPDRAFT_COMPARE(world.machines()->detail()->machine(), QString()); // nobody's details with two
        REQUIRE(QuickLook::enabled(window, "terminal"));                   // a window for each
        REQUIRE(QuickLook::enabled(window, "runScript"));

        // the same pages, with a row for each that is open
        MachineDetails* details = world.machines()->details();

        REQUIRE(QuickLook::item(window, "tabs"));
        UPDRAFT_COMPARE(details->rows()->rowCount(), 2);
        REQUIRE(QuickLook::item(window, QString("machine-%1").arg(FleetWindowWorld::kLow)));
        UPDRAFT_TRY(details->take(FleetWindowWorld::kLow)->known(), 5000);
        details->release(FleetWindowWorld::kLow);
        world.look("console-6-several");

        for (const int tab :
        {
            MachineDetail::Software, MachineDetail::Compliance, MachineDetail::Accounts, MachineDetail::History,
            MachineDetail::Vms, MachineDetail::Transfers
        })
        {
            details->setTab(tab);
            QuickLook::settle();
            UPDRAFT_COMPARE(details->tab(), tab);
            world.look(qPrintable(QString("console-6-several-%1").arg(tab)));
        }

        details->setTab(MachineDetail::Summary);
        REQUIRE(QuickLook::click(window, "foldAll"));
        REQUIRE(details->allClosed());
        world.look("console-6-several-closed");
        REQUIRE(QuickLook::click(window, "foldAll"));
        REQUIRE(!details->allClosed());
        world.machines()->files();

        for (const QString& id : world.machines()->list()->chosen())
        {
            QQuickWindow* its = world.desk()->sessions()->window(fleet::CommandAction::Files, id);

            REQUIRE(its);
            its->close();
        }

        world.desk()->showPastScripts();
        UPDRAFT_COMPARE(world.desk()->scripts()->machines()[world.desk()->scripts()->machine()], QString("2 machines"));
        world.desk()->scripts()->setMachine(0);
        UPDRAFT_COMPARE(world.desk()->scripts()->machine(), 0);
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        QuickLook::item(window, "machines")->forceActiveFocus();

        // a refresh changes what is shown, not what is chosen, nor where the keyboard is
        QQuickItem* list = QuickLook::item(window, "machines");

        REQUIRE(list->hasActiveFocus());
        world.report(FleetWindowWorld::kRoomy, "Front desk", R"({"disk.free_gb":2})");
        world.client.refresh();
        UPDRAFT_TRY(world.client.updated().isValid(), 5000);
        test::Wait::wait(300);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(),
                        (QStringList{ FleetWindowWorld::kLow, FleetWindowWorld::kSilent }));
        REQUIRE(list->hasActiveFocus());

        // what a filter hides is no longer chosen
        world.machines()->setSearch("Lobby");
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ FleetWindowWorld::kSilent });
        world.machines()->clearFilters();
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ FleetWindowWorld::kSilent });
    }

    // It floats in the top right corner: nothing moves under the pointer, and no row is under it.
    void aMessageFloatsAtTheTop()
    {
        FleetWindowWorld world;

        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(FleetWindowWorld::kLow);

        const auto place = [&world](const char* name)
        {
            const QQuickItem* item = QuickLook::item(world.w(), name);

            REQUIRE(item);

            return item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
        };

        const QRectF search = place("search");
        const QRectF list = place("machines");

        world.core.showNotice("Something happened.", ui_style::Tone::Success);
        QuickLook::settle();

        const QRectF said = place("message");

        REQUIRE((place("search") == search && place("machines") == list));
        REQUIRE((said.height() > 0 && said.bottom() <= list.top()));
        REQUIRE((said.right() < world.w()->width() && said.right() > world.w()->width() - 20));
        QuickLook::snapBoth(world.w(), "message-floats");
    }

    void goodNewsGoesAndBadNewsStays()
    {
        FleetWindowWorld world;

        world.enter("oscar");
        world.core.showNotice("Something happened.", ui_style::Tone::Success);
        QuickLook::settle();

        QQuickItem* said = QuickLook::item(world.w(), "message");

        REQUIRE((said && said->property("lasts").toInt() >= 10000)); // long enough to read

        const QPoint on = said->mapToScene(QPointF(said->width() / 2, said->height() / 2)).toPoint();

        QTest::mouseMove(world.w(), on);
        QuickLook::settle();
        said->setProperty("lasts", 1);
        test::Wait::wait(200);
        REQUIRE(!world.desk()->message().isEmpty()); // somebody reads it
        QTest::mouseMove(world.w(), QPoint(20, on.y() + 300));
        UPDRAFT_TRY(world.desk()->message().isEmpty(), 5000);
        world.core.showNotice("The server said no.", ui_style::Tone::Danger);
        test::Wait::wait(200);
        REQUIRE(!world.desk()->message().isEmpty());
    }

    void aNewFleetSaysWhatToDoFirst()
    {
        FleetWindowWorld world(false);

        world.enter("oscar", 0);
        UPDRAFT_TRY(QuickLook::item(world.w(), "step-machine"), 5000);
        UPDRAFT_COMPARE(world.desk()->steps()->rows()->count(), 3);
        QuickLook::snapBoth(world.w(), "first-steps");
        REQUIRE(QuickLook::click(world.w(), "step-keys"));
        REQUIRE((world.desk()->place() == ConsoleDesk::Keys && world.desk()->keys()->chosen() == u"mine"));
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        REQUIRE(QuickLook::click(world.w(), "emptyAction"));
        UPDRAFT_COMPARE(world.desk()->machinesView(), int(ConsoleDesk::JoiningMachines));
        world.report(FleetWindowWorld::kLow, "Build Mac", "{}");
        world.client.refresh();
        UPDRAFT_TRY(!world.desk()->steps()->shown(), 5000);
    }

    // An admin's list stays while something is left, until it is hidden, and its articles open beside it.
    void anAdminSeesWhatIsLeft()
    {
        QStringList asked;

        quick_style::HelpDoor::opener() = [&asked](const QString& where)
        {
            asked << where;
        };

        FleetWindowWorld world;

        world.enter("alice");
        world.desk()->setPlace(ConsoleDesk::Overview);
        UPDRAFT_TRY(QuickLook::item(world.w(), "step-factor"), 5000);
        world.look("steps-with-machines");
        REQUIRE(QuickLook::click(world.w(), "stepHelp-factor"));
        UPDRAFT_COMPARE(asked, QStringList{ "second-factor" });
        REQUIRE(QuickLook::click(world.w(), "hideSteps"));
        CHECK(!QuickLook::item(world.w(), "step-factor"));
        REQUIRE(world.desk()->steps()->hidden());

        QSettings kept(world.dir.filePath("view.ini"), QSettings::IniFormat);

        world.desk()->saveView(kept);
        world.desk()->hideSteps(false);
        CHECK(QuickLook::item(world.w(), "step-factor"));
        world.desk()->restoreView(kept);
        world.desk()->setPlace(ConsoleDesk::Machines);
        CHECK(world.desk()->steps()->hidden());
        quick_style::HelpDoor::opener() = nullptr;
    }

    // Every page, and every view of one, has its article.
    void helpKnowsEveryPage()
    {
        QStringList asked;

        quick_style::HelpDoor::opener() = [&asked](const QString& where)
        {
            asked << where;
        };

        FleetWindowWorld world;
        ConsoleDesk* desk = world.desk();

        CHECK(desk->helpPage() == u"console.begin");
        world.enter("alice");

        QStringList pages;

        for (int place = 0; place < ConsoleDesk::PlaceCount; ++place)
        {
            desk->setPlace(place);

            for (int view = 0; view < 4; ++view)
            {
                desk->setMachinesView(qMin(view, 2));
                desk->software()->setView(view);
                desk->rollouts()->setView(view);
                pages << desk->helpPage();
            }
        }

        desk->setPlace(ConsoleDesk::Settings);

        for (const QVariantMap& section : desk->settings()->sections()->rows())
        {
            desk->settings()->choose(section.value("key").toString());
            pages << desk->helpPage();
        }

        desk->setPlace(ConsoleDesk::Keys);

        for (const char* key : { "main", "mine", "fleet", "programs", "github", "machines", "lost" })
        {
            desk->keys()->choose(key);
            pages << desk->helpPage();
        }

        pages.removeDuplicates();
        CHECK(pages.size() >= 25);

        for (const QString& page : std::as_const(pages))
        {
            CHECK_MESSAGE(help::HelpPages::known(page.toStdString()), page.toStdString());
        }

        UPDRAFT_TRY(world.w()->isActive(), 5000);
        QTest::keyClick(world.w(), Qt::Key_F1);
        UPDRAFT_COMPARE(asked.size(), qsizetype(1));
        REQUIRE(QuickLook::click(world.w(), "updraftHelp"));
        UPDRAFT_COMPARE(asked, QStringList({ desk->helpPage(), desk->helpPage() }));
        quick_style::HelpDoor::opener() = nullptr;
    }

    void theKeyboardAlone()
    {
        FleetWindowWorld world;

        world.enter("oscar");

        QQuickWindow* window = world.w();

        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Machines));
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        REQUIRE(QuickLook::item(window, "search")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Down); // from the search into the list
        QTest::keyClick(window, Qt::Key_Down);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ FleetWindowWorld::kLow });
        QTest::keyClick(window, Qt::Key_Down, Qt::ShiftModifier);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(),
                        (QStringList{ FleetWindowWorld::kLow, FleetWindowWorld::kRoomy }));
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        UPDRAFT_COMPARE(world.machines()->chosen(), 3);
        QTest::keyClick(window, Qt::Key_Escape);
        UPDRAFT_COMPARE(world.machines()->chosen(), 0);
        world.machines()->sortBy(MachinesDesk::Name);
        QTest::keyClick(window, Qt::Key_Home);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(),
                        QStringList{ FleetWindowWorld::kSilent }); // downwards now: Lobby first
    }

    // ⌘F goes to the search of the page, tabs and headings work with the arrows and Return.
    void theKeyboardStaysOnThePage()
    {
        FleetWindowWorld world;

        world.enter("alice");

        QQuickWindow* window = world.w();

        const auto finds = [&](int place, const char* field)
        {
            world.desk()->setPlace(place);
            QuickLook::settle();
            test::Wait::wait(60);
            QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);

            const QQuickItem* item = QuickLook::item(window, field);

            return item && item->hasActiveFocus() && world.desk()->place() == place;
        };

        CHECK(finds(ConsoleDesk::Activity, "activitySearch"));
        CHECK(finds(ConsoleDesk::Accounts, "accountSearch"));
        CHECK(finds(ConsoleDesk::Keys, "keySearch"));
        world.desk()->software()->setView(SoftwareDesk::Assigned);
        CHECK(finds(ConsoleDesk::Software, "assignedSearch"));
        world.desk()->setPlace(
            ConsoleDesk::Rollouts); // nothing to search there yet: the machines, as from everywhere else
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Machines));
        REQUIRE(QuickLook::item(window, "search")->hasActiveFocus());

        world.desk()->setPlace(ConsoleDesk::Rollouts);
        QuickLook::settle();
        QuickLook::item(window, "choice0")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(window, Qt::Key_Right);
        UPDRAFT_COMPARE(world.desk()->rollouts()->view(), int(RolloutsDesk::Commands));
        REQUIRE(QuickLook::item(window, "choice1")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Left);
        QTest::keyClick(window, Qt::Key_Left); // there is none before the first
        UPDRAFT_COMPARE(world.desk()->rollouts()->view(), int(RolloutsDesk::Staged));
        world.desk()->rollouts()->setView(RolloutsDesk::Waiting);
        QTest::keyClick(window, Qt::Key_Return);
        UPDRAFT_COMPARE(world.desk()->rollouts()->view(), int(RolloutsDesk::Staged));

        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();

        const QString compliance = "sort" + QString::number(MachinesDesk::Compliance);

        UPDRAFT_TRY(QuickLook::item(window, compliance), 5000);
        QuickLook::item(window, compliance)->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(window, Qt::Key_Return);
        UPDRAFT_COMPARE(world.machines()->sortColumn(), int(MachinesDesk::Compliance));
    }

    // What the pointer is on: when a machine was last seen, and the whole of a name that is cut off.
    void whatIsCutOffIsSaidInFull()
    {
        FleetWindowWorld world;
        const std::string longName = "The computer behind the second door in the old cellar";

        world.report(FleetWindowWorld::kLow, longName, "{}");
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        UPDRAFT_TRY(QuickLook::item(world.w(), "tick-" + FleetWindowWorld::kLow), 5000);
        test::Wait::wait(60);

        const auto over = [&](const QString& heading)
        {
            const QQuickItem* head = QuickLook::item(world.w(), heading);
            const QQuickItem* tick = QuickLook::item(world.w(), "tick-" + FleetWindowWorld::kLow);

            REQUIRE(head);
            QTest::mouseMove(world.w(), QPoint(int(head->mapToScene(QPointF(20, 0)).x()),
                                               int(tick->mapToScene(QPointF(0, tick->height() / 2)).y())));
            QuickLook::settle();
        };

        over("sort" + QString::number(MachinesDesk::Name));
        UPDRAFT_TRY_COMPARE(QuickLook::text(world.w(), "tip"), QString::fromStdString(longName), 5000);
        world.look("console-22-cut-off");
        over("sort" + QString::number(MachinesDesk::LastSeen));
        UPDRAFT_TRY(QuickLook::text(world.w(), "tip").contains(QString::number(QDate::currentDate().year())), 5000);
        over("sort" + QString::number(MachinesDesk::Status)); // nothing to add to that
        UPDRAFT_TRY(!QuickLook::item(world.w(), "tip"), 5000);
    }

    void aConditionListsOnlyWhatItHoldsFor()
    {
        FleetWindowWorld world;

        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        REQUIRE(QuickLook::click(world.w(), "all"));
        UPDRAFT_COMPARE(world.machines()->chosen(), 3);
        REQUIRE(QuickLook::click(world.w(), "all"));
        UPDRAFT_COMPARE(world.machines()->chosen(), 0);
        REQUIRE(QuickLook::click(world.w(), "all"));
        REQUIRE(QuickLook::click(world.w(), "filters"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "condition"), 5000);
        world.type("condition", "disk.free < 10 GB");
        UPDRAFT_COMPARE(world.machines()->list()->count(), 3); // still typing
        QTest::keyClick(world.w(), Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.machines()->found(), QString("Holds for 1 machine, unknown for 1"), 10000);
        UPDRAFT_COMPARE(world.machines()->list()->count(), 1);
        UPDRAFT_COMPARE(world.machines()->chosen(), 0); // nothing was listed until the server had answered
        world.machines()->list()->choose(FleetWindowWorld::kLow);
        world.look("console-7-condition");
        world.report(FleetWindowWorld::kSilent, "Lobby",
                     R"({"disk.free_gb":2})"); // asked again when the machines change, without anybody typing
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(world.machines()->found(), QString("Holds for 2 machines"), 10000);
        UPDRAFT_COMPARE(world.machines()->list()->count(), 2);
        world.machines()->find("disk.free < 10", true);
        REQUIRE(world.machines()->wrong());
        UPDRAFT_COMPARE(world.machines()->chosen(), 0);
        UPDRAFT_COMPARE(world.machines()->state(), int(MachinesDesk::NoMatch));
        REQUIRE(QuickLook::click(world.w(), "filters"));
        world.look("console-8-condition-wrong");
        world.machines()->clearFilters();
        UPDRAFT_COMPARE(world.machines()->list()->count(), 3);
    }

    // What the system of the machine has not got can't be asked of it: the button says why.
    void whatAMachineCanNotDoIsOff()
    {
        FleetWindowWorld world;

        UPDRAFT_COMPARE(
            test::Fetch::run(
                "POST", world.s.base() + "/v1/report", "",
                R"({"machine":")" + FleetWindowWorld::kLow.toStdString() +
                    R"(","lacks":{"terminal":"old-system","manage":"system","desktop":"no-window","local-account":"system"},"reports":[]})")
                .status,
            200);
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(FleetWindowWorld::kLow);

        auto* window = world.w();

        for (const char* button : { "terminal", "desktop", "manage" })
        {
            REQUIRE(!QuickLook::enabled(window, button));
        }

        REQUIRE(QuickLook::enabled(window, "runScript"));
        REQUIRE(QuickLook::enabled(window, "send"));
        REQUIRE(world.machines()->whyNotTerminal().contains("too old"));
        REQUIRE(world.machines()->whyNotDesktop().contains("window"));
        REQUIRE(!world.machines()->detail()->whyNotAccounts().isEmpty());
        UPDRAFT_COMPARE(world.machines()->detail()->whyNotVms(), QString());
        world.look("console-9-cannot");

        // a window that is open for it, or opened some other way, says the same
        TerminalDesk terminal(&world.core, FleetWindowWorld::kLow, "Build Mac", nullptr);

        UPDRAFT_COMPARE(terminal.whyNot(), world.machines()->whyNotTerminal());

        world.clickRow(FleetWindowWorld::kRoomy); // said nothing: it is asked

        for (const char* button : { "terminal", "desktop", "manage" })
        {
            REQUIRE(QuickLook::enabled(window, button));
        }

        world.clickRow(FleetWindowWorld::kLow, Qt::ControlModifier);
        REQUIRE(world.machines()->whyNotTerminal().startsWith("Build Mac: ")); // one of them can't
    }

    // Two sides that don't understand each other have different versions: the older one is named, not "something".
    void theOlderSideIsNamed()
    {
        const auto machine = [](const char* version)
        {
            return QJsonObject{ { "agent", version } };
        };

        REQUIRE(MachineLimits::older(machine("0.43.0"), "Lab", "0.37.0").endsWith("Update the console."));
        REQUIRE(MachineLimits::older(machine("0.37.0"), "Lab", "0.43.0").endsWith("Update it there."));
        UPDRAFT_COMPARE(MachineLimits::older(machine("0.43.0"), "Lab", "0.43.0"), QString());
        UPDRAFT_COMPARE(MachineLimits::older({}, "Lab", "0.43.0"), QString());
    }

    void aViewerSeesWhatIsOffAndWhy()
    {
        FleetWindowWorld world;

        world.enter("vera");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(FleetWindowWorld::kLow);

        for (const char* button : { "send", "runScript", "terminal", "desktop", "manage", "wake", "tags", "forget" })
        {
            REQUIRE(QuickLook::item(world.w(), button));
            REQUIRE(!QuickLook::enabled(world.w(), button));
        }

        REQUIRE(!world.machines()->whyNot().isEmpty());
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "whyNot"), world.machines()->whyNot());
        REQUIRE(QuickLook::enabled(world.w(), "results"));
        world.look("console-9-viewer");
        world.machines()->send(); // and asked for anyway, nothing opens
        world.machines()->editAbout();
        REQUIRE(!QApplication::activeModalWidget());
        REQUIRE(!QuickLook::item(world.w(), "newTag"));
    }

    void tagsAndANote()
    {
        FleetWindowWorld world;

        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(FleetWindowWorld::kLow);
        world.machines()->editAbout();
        UPDRAFT_TRY(QuickLook::item(world.w(), "newTag"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "yes")); // nothing is different yet
        world.type("newTag", "a/b");
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.type("newTag", "VIP");
        QTest::keyClick(world.w(), Qt::Key_Return);
        REQUIRE(QuickLook::item(world.w(), "tag-vip"));
        REQUIRE(!QuickLook::item(world.w(), "tag-vip")->property("gone").toBool());
        UPDRAFT_COMPARE(QuickLook::item(world.w(), "tag-vip")->property("glyph").toInt(), int(ui_style::Glyph::Cancel));
        world.type("note", "Under the stairs");
        world.look("console-10-tags");
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(world.machines()->detail()->tags(), QStringList{ "vip" }, 10000);
        UPDRAFT_COMPARE(world.machines()->detail()->note(), QString("Under the stairs"));
        world.machines()->setTag("vip");
        UPDRAFT_COMPARE(world.machines()->list()->count(), 1);
        world.machines()->clearFilters();
        world.machines()->setSearch("stairs"); // the note is searched too
        UPDRAFT_COMPARE(world.machines()->list()->count(), 1);
        world.machines()->clearFilters();

        world.machines()->list()->chooseAll();
        world.machines()->editAbout();
        UPDRAFT_TRY(QuickLook::item(world.w(), "tag-vip"), 5000);
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "tag-vip"), QString("vip (1 of 3)"));
        REQUIRE(!QuickLook::item(world.w(), "note"));
        REQUIRE(QuickLook::click(world.w(), "tag-vip")); // away from all of them
        world.look("console-11-tags-several");
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(world.machines()->tags(), QStringList(), 10000);
        world.machines()->list()->choose(FleetWindowWorld::kLow);
        UPDRAFT_COMPARE(world.machines()->detail()->note(), QString("Under the stairs"));
    }

    void onlyWhatIsGoneIsForgotten()
    {
        FleetWindowWorld world;

        world.enter("alice");
        world.desk()->setPlace(ConsoleDesk::Machines);
        world.lastSeenDaysAgo(FleetWindowWorld::kLow, 60);
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(world.desk()->overview()->online(), 2, 10000);
        world.machines()->list()->chooseAll();
        REQUIRE(!world.machines()->whyNotForget().isEmpty()); // two are online
        world.machines()->askToForget();
        REQUIRE(!QuickLook::item(world.w(), "yes"));
        world.machines()->list()->choose(FleetWindowWorld::kLow);
        UPDRAFT_COMPARE(world.machines()->whyNotForget(), QString());
        world.machines()->askToForget();
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        world.look("console-12-forget");
        world.machines()->list()->choose(
            FleetWindowWorld::kRoomy); // what was asked about counts, not what is chosen by then
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(world.machines()->total(), 2, 10000);
        UPDRAFT_COMPARE(world.machines()->list()->rowOf(FleetWindowWorld::kLow), -1);

        // two at once, and one came back meanwhile: the notice says what became of each
        QStringList said;

        const auto onNotice = [&](const QString& text)
        {
            said << text;
        };

        QObject::connect(&world.core, &ConsoleCore::notice, &world.core, onNotice);

        for (const QString& id : { FleetWindowWorld::kRoomy, FleetWindowWorld::kSilent })
        {
            world.lastSeenDaysAgo(id, 60);
        }

        world.client.refresh();
        UPDRAFT_TRY_COMPARE(world.desk()->overview()->online(), 0, 10000);
        world.machines()->list()->chooseAll();
        world.machines()->askToForget();
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        world.report(FleetWindowWorld::kRoomy, "Front desk", R"({"disk.free_gb":400})");
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY(!said.isEmpty() &&
                        said.last().startsWith("Forgot 1 of 2. Front desk: Only a machine that is offline"),
                    10000);
        UPDRAFT_TRY_COMPARE(world.machines()->total(), 1, 10000);
    }

    void whatAComputerIsIsShownAndFound()
    {
        FleetWindowWorld world;

        world.raw(
            R"({"type":"state","machine":")" + FleetWindowWorld::kLow.toStdString() +
            R"(","platform":"macos-arm64","agent":"1.2.0","label":"Build Mac","products":[],"computer":{"name":"build.local","maker":"Apple",)"
            R"("model":"Mac mini","serial":"C02XY1234","system":"macOS 27.2","user":"kim","addresses":["192.0.2.7"],"macs":["aa:bb:cc:dd:ee:ff"]}})");
        world.raw(
            R"({"type":"disks","machine":")" + FleetWindowWorld::kLow.toStdString() +
            R"(","report":{"volumes":[{"name":"system","shown":"/","total_gb":100,"used_gb":40},{"name":"archive","shown":"/Volumes/Archive","total_gb":4000,"used_gb":3900}],)"
            R"("disks":[{"name":"disk0","model":"APPLE SSD","size_gb":931,"health":"good"},{"name":"disk4","model":"Old disk","size_gb":4000,"health":"failing"},{"name":"sdb","size_gb":10,"health":"unknown","reason":"no-tool"}]}})");
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(FleetWindowWorld::kLow);

        MachineDetail* one = world.machines()->detail();

        UPDRAFT_TRY(one->described(), 10000);

        const auto value = [one](const QString& key)
        {
            for (const QVariantMap& r : one->computer()->rows())
            {
                if (r["key"] == key)
                {
                    return r["value"].toString();
                }
            }

            return QString();
        };

        UPDRAFT_COMPARE(value("serial"), QString("C02XY1234"));
        UPDRAFT_COMPARE(value("macs"), QString("aa:bb:cc:dd:ee:ff"));
        UPDRAFT_COMPARE(one->volumes().size(), 2);
        UPDRAFT_COMPARE(one->volumes()[0].toMap()["now"].toString(), QString("60.0 of 100 GB free"));
        UPDRAFT_COMPARE(one->disks()->rows()[0]["value"].toString(), QString("Good, 931 GB"));
        UPDRAFT_COMPARE(one->disks()->rows()[1]["value"].toString(), QString("Failing, 4,000 GB"));
        UPDRAFT_COMPARE(one->disks()->rows()[2]["value"].toString(),
                        QString("Unknown: smartctl is not installed, 10 GB"));
        world.look("console-15-computer");
        world.machines()->setSearch("c02xy"); // by its serial number
        UPDRAFT_TRY(!QuickLook::item(world.w(), "tick-" + FleetWindowWorld::kRoomy), 5000);
        REQUIRE(QuickLook::item(world.w(), "tick-" + FleetWindowWorld::kLow));
        world.machines()->setSearch({});
        UPDRAFT_TRY(QuickLook::item(world.w(), "tick-" + FleetWindowWorld::kRoomy), 5000);
        world.clickRow(FleetWindowWorld::kRoomy);
        UPDRAFT_TRY((one->known() && !one->described()), 10000); // says nothing of the kind: the page says so
    }

    void whatChangedIsOnTheHistoryTab()
    {
        FleetWindowWorld world;
        const std::string id = FleetWindowWorld::kLow.toStdString();

        const auto state = [&](const std::string& agent, const std::string& products)
        {
            world.raw(R"({"type":"state","machine":")" + id + R"(","platform":"macos-arm64","agent":")" + agent +
                      R"(","label":"Build Mac","products":[)" + products + "]}");
        };

        state("1.2.0", R"({"product":"acme-app","installed":"2.0.0"})");
        world.enter("vera");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(FleetWindowWorld::kLow);

        MachineDetail* one = world.machines()->detail();

        UPDRAFT_TRY(one->known(), 10000);
        one->setTab(MachineDetail::History);
        UPDRAFT_TRY_COMPARE(one->history()->note(), QString("No change yet."), 10000);
        state("1.3.0", R"({"product":"acme-app","installed":"2.1.0"},{"product":"<b>x</b>","installed":"1.0.0"})");
        UPDRAFT_TRY_COMPARE(one->history()->rows()->count(), 3, 20000);
        UPDRAFT_COMPARE(one->history()->rows()->rows()[2]["name"].toString(), QString("Agent"));
        UPDRAFT_COMPARE(one->history()->rows()->rows()[2]["text"].toString(), QString("1.2.0 to 1.3.0"));
        UPDRAFT_COMPARE(one->history()->note(), QString("Kept for 400 days."));
        QuickLook::settle();
        UPDRAFT_COMPARE(one->history()->rows()->rows()[1]["name"].toString(),
                        QString("<b>x</b>")); // UText and USelectable show it as it is
        world.look("console-16-history");

        // many: the first page, and older ones on request, which stay when something new comes
        for (int i = 0; i < 230; ++i)
        {
            state(i % 2 ? "1.3.0" : "1.4.0", "");
        }

        UPDRAFT_TRY(one->history()->more(), 20000);
        UPDRAFT_COMPARE(one->history()->rows()->count(), 200);
        one->history()->older();
        UPDRAFT_TRY(!one->history()->more(), 10000);

        const int all = one->history()->rows()->count();

        REQUIRE(all > 200);
        state("1.5.0", "");
        UPDRAFT_TRY_COMPARE(one->history()->rows()->count(), all + 1, 20000);

        // another machine starts empty, on the same tab
        world.clickRow(FleetWindowWorld::kRoomy);
        UPDRAFT_COMPARE(one->tab(), int(MachineDetail::History));
        UPDRAFT_TRY_COMPARE(one->history()->note(), QString("No change yet."), 10000);
    }

    void localAccountsAreLockedAfterAQuestion()
    {
        FleetWindowWorld world;
        const std::string id = FleetWindowWorld::kLow.toStdString();

        world.report(FleetWindowWorld::kLow, "Build Mac", "{}");
        world.raw(
            R"({"type":"accounts","machine":")" + id +
            R"(","report":{"accounts":[{"name":"anna","enabled":"yes","admin":"yes","last":"2026-12-01T10:00:00Z"},{"name":"bob","enabled":"yes","admin":"no","last":"never"},)"
            R"({"name":"carl","enabled":"no","admin":"unknown"},{"name":"root","enabled":"no","admin":"yes","fixed":"system"}]}})");
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(FleetWindowWorld::kLow);

        MachineDetail* one = world.machines()->detail();

        UPDRAFT_TRY(one->accounts()->told(), 10000);
        one->setTab(MachineDetail::Accounts);
        QuickLook::settle();

        const auto act = [&](const char* op)
        {
            return QuickLook::item(world.w(), QStringLiteral("accountAct-") + op);
        };

        const auto why = [&](int i)
        {
            return one->accounts()->acts()[i].toMap()["why"].toString();
        };

        UPDRAFT_COMPARE(why(0), QString("Choose an account first."));
        REQUIRE(!act("lock")->isEnabled());
        REQUIRE(QuickLook::click(world.w(), "account-anna"));
        UPDRAFT_COMPARE(why(0), QString("No administrator would be left."));
        REQUIRE(QuickLook::click(world.w(), "account-root"));
        UPDRAFT_COMPARE(why(0), QString("The system's own account stays as it is."));
        REQUIRE(QuickLook::click(world.w(), "account-carl"));
        REQUIRE(act("unlock")->isEnabled());
        REQUIRE(QuickLook::click(world.w(), "account-bob"));
        REQUIRE((act("lock")->isEnabled() && act("admin")->isEnabled()));
        world.look("console-17-accounts");
        REQUIRE(QuickLook::click(world.w(), "accountAct-lock"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        world.look("console-17-accounts-ask");
        REQUIRE(QuickLook::click(world.w(), "no"));

        // another machine reports none, and has no such tab
        world.clickRow(FleetWindowWorld::kRoomy);
        UPDRAFT_TRY_COMPARE(one->tab(), int(MachineDetail::Summary), 10000);
        REQUIRE(!one->accounts()->told());
    }

    void installsAndVirtualMachines()
    {
        FleetWindowWorld world;
        const auto id = FleetWindowWorld::kLow.toStdString();

        world.report(
            FleetWindowWorld::kLow, "Build Mac",
            R"({"vms.count":2,"vm.lab01":"started","vm.lab02":"suspended","vms.networks":"lab office","vms.templates":"base","vms.on.fusion":"lab01 lab02","vms.permanent":"lab02","vms.page.proxmox":"https://pve.lab:8006","vmpage.lab01":"105","vms.adopting":true,"vmpool.linux":"state=on vms=0/1/2/0/3 done=41 failed=1 last=overran at=2026-12-20T10:00:00Z","vmpool.windows":"state=stopped vms=0/0/0/0/2 done=7 failed=3 last=guest-silent at=2026-12-30T10:00:00Z","vmpool.x":"state=<b>","vms.others.proxmox":"Windows XP/files","vmsnaps.lab01":"1","vmsnap.lab01.clean":"2026-12-01T10:00:00Z 100 without"})");
        world.raw(
            R"({"type":"install_log","machine":")" + id +
            R"(","log":"job-00000000000000b2","product":"acme-app","version":"2.1.0","kind":"update","state":"running"})");

        const auto print = [&](int seq, const char* stream, const char* data)
        {
            world.raw(R"({"type":"command_output","machine":")" + id + R"(","command":"job-00000000000000b2","seq":)" +
                      std::to_string(seq) + R"(,"stream":")" + stream + R"(","data":")" + data + R"("})");
        };

        print(1, "out", R"(<b>downloading</b> acme-app\n)");
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(FleetWindowWorld::kLow);

        MachineDetail* one = world.machines()->detail();

        UPDRAFT_TRY_COMPARE(one->vms()->total(), 2, 10000);
        one->setTab(MachineDetail::Software);

        const auto log = [&]
        {
            return QuickLook::item(world.w(), "installLog")
                       ? QuickLook::item(world.w(), "installLog")->property("text").toString()
                       : QString();
        };

        UPDRAFT_TRY_COMPARE(log(), QString("<b>downloading</b> acme-app\n"), 10000); // text, never markup
        print(2, "err", R"(asks for a restart\n)");
        UPDRAFT_TRY(log().endsWith("asks for a restart\n"), 10000);
        world.look("console-13-installs");

        one->setTab(MachineDetail::Vms);
        QuickLook::settle();

        const auto act = [&](fleet::VmEntry::Op op)
        {
            return QuickLook::item(world.w(), "vmAct" + QString::number(int(op)));
        };

        UPDRAFT_COMPARE(one->vms()->pools()->count(), 2); // and not what makes no sense
        REQUIRE((QuickLook::item(world.w(), "pausePool-linux")->property("tip").toString() == "Pause linux" &&
                 QuickLook::item(world.w(), "pausePool-windows")->property("tip").toString() == "Let windows go on"));
        REQUIRE(!act(fleet::VmEntry::Op::Stop)->isEnabled()); // none is ticked
        REQUIRE(QuickLook::click(world.w(), "vm-lab01"));
        UPDRAFT_COMPARE(one->vms()->one(), QString("lab01"));
        REQUIRE(QuickLook::item(world.w(), "snapshot-clean"));
        world.look("console-14-vms");
        REQUIRE((act(fleet::VmEntry::Op::Keep)->isEnabled() && !act(fleet::VmEntry::Op::Release)->isEnabled()));

        QUrl opened;

        const auto browser = [&](const QUrl& u)
        {
            opened = u;
            return true;
        };

        one->vms()->setBrowser(browser);
        REQUIRE(QuickLook::click(world.w(), "openVmPage"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        REQUIRE(opened.isEmpty()); // the address is shown first
        world.look("console-14-page");
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_COMPARE(opened.toString(QUrl::FullyEncoded),
                        QString("https://pve.lab:8006/#v1:0:=qemu%2F105:4:::::8::"));
        QuickLook::settle();
        REQUIRE(QuickLook::click(world.w(), "adoptVm"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "adoptOffer"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "yes")); // none is chosen
        QMetaObject::invokeMethod(QuickLook::item(world.w(), "adoptOffer"), "activated", Q_ARG(int, 0));
        QuickLook::item(world.w(), "adoptOffer")->setProperty("currentIndex", 0);
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "adoptLabel"), QString("windows-xp"));
        REQUIRE(QuickLook::enabled(world.w(), "yes"));
        world.look("console-14-adopt");
        world.type("adoptLabel", "lab01");
        REQUIRE(!QuickLook::enabled(world.w(), "yes")); // there is one
        REQUIRE(QuickLook::click(world.w(), "no"));
        REQUIRE(QuickLook::click(world.w(), "newSnapshot"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "snapshotName"), 5000);
        REQUIRE(QuickLook::enabled(world.w(), "yes"));
        world.type("snapshotName", "clean");
        REQUIRE(!QuickLook::enabled(world.w(), "yes")); // there is one
        REQUIRE(QuickLook::click(world.w(), "no"));

        REQUIRE(QuickLook::click(world.w(), "copyVm"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "copyName"), 5000);
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "copyName"), QString("lab03")); // lab02 is there
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));                            // no network is chosen
        one->vms()->copy()->setNetwork("office");
        one->vms()->copy()->setCount(3);
        QuickLook::settle();
        REQUIRE(QuickLook::enabled(world.w(), "yes"));
        world.look("console-14-copy");
        world.type("copyName", "lab02");
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.look("console-14-copy-taken");
        REQUIRE(QuickLook::click(world.w(), "no"));
        one->vms()->toggle("lab02");
        QuickLook::settle();
        UPDRAFT_COMPARE(act(fleet::VmEntry::Op::Stop)->property("text").toString(), QString("1 of 2"));
        UPDRAFT_COMPARE(act(fleet::VmEntry::Op::Stop)->property("tip").toString(), QString("Power off 1 of 2…"));
        world.look("console-14-vms-two");
        REQUIRE(!QuickLook::item(world.w(), "newSnapshot"));
        REQUIRE(!QuickLook::enabled(world.w(), "copyVm")); // one at a time

        // another machine starts empty, and without that tab
        world.clickRow(FleetWindowWorld::kRoomy);
        UPDRAFT_COMPARE(one->tab(), int(MachineDetail::Summary));
        UPDRAFT_COMPARE(one->vms()->rows()->count(), 0);
        REQUIRE(one->vms()->one().isEmpty());
    }

    void sendingStartsWithTheMachinesChosen()
    {
        FleetWindowWorld world;

        world.enter("oscar");

        QQuickWindow* window = world.w();

        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(FleetWindowWorld::kLow);
        world.clickRow(FleetWindowWorld::kRoomy, Qt::ControlModifier);
        REQUIRE(QuickLook::click(window, "send"));
        UPDRAFT_TRY(QuickLook::item(window, "action"), 5000);

        SendDesk* send = world.desk()->sending();

        UPDRAFT_COMPARE(send->target()->ticked(), 2);
        REQUIRE(!QuickLook::enabled(window, "yes")); // and it says why
        UPDRAFT_COMPARE(QuickLook::text(window, "why"), send->whyNot());
        world.look("send-1-what");
        send->setAction("check-now");
        QuickLook::settle();
        REQUIRE(QuickLook::click(window, "yes")); // whom it is for is known, so the review comes next
        UPDRAFT_COMPARE(send->step(), int(SendDesk::Review));
        REQUIRE(QuickLook::text(window, "forWhom").contains("Build Mac"));
        REQUIRE(!QuickLook::enabled(window, "yes")); // no key yet
        world.look("send-2-review");
        REQUIRE(QuickLook::click(window, "choice1"));
        UPDRAFT_COMPARE(send->step(), int(SendDesk::For));
        world.type("machineSearch", "lobby");
        REQUIRE(QuickLook::item(window, "pick-" + FleetWindowWorld::kSilent));
        UPDRAFT_TRY(!QuickLook::item(window, "pick-" + FleetWindowWorld::kLow), 5000);
        UPDRAFT_COMPARE(QuickLook::text(window, "tickedCount"),
                        QString("2 of 3")); // those hidden stay ticked, and count
        REQUIRE(QuickLook::click(window, "pick-" + FleetWindowWorld::kSilent));
        UPDRAFT_COMPARE(send->target()->ticked(), 3);
        world.look("send-3-for");
        QTest::keyClick(window, Qt::Key_Escape);
        UPDRAFT_TRY(!QuickLook::item(window, "steps"), 5000);
        UPDRAFT_COMPARE(world.client.commands().size(), 0);
    }

    void everyKindOfCommandHasItsFields()
    {
        FleetWindowWorld world;

        world.enter("oscar");

        QQuickWindow* window = world.w();

        world.desk()->send();
        UPDRAFT_TRY(QuickLook::item(window, "action"), 5000);

        const std::pair<const char*, const char*> kinds[] =
        {
            {
                "install",
                "version"
            },
            {
                "packages",
                "packagesOp"
            },
            {
                "fetch",
                "address"
            },
            {
                "collect",
                "fileLists"
            },
            {
                "message",
                "messageTitle"
            },
            {
                "local-account",
                "accountName"
            }
        };

        int n = 4;
        for (const auto& [action, field] : kinds)
        {
            world.desk()->sending()->setAction(action);
            QuickLook::settle();
            REQUIRE_MESSAGE(QuickLook::item(window, field), action);
            world.look(QStringLiteral("send-%1-").arg(n++) + action);
        }
    }

    void machinesToInstallAreFilledIn()
    {
        FleetWindowWorld world;

        world.enter("oscar");

        QQuickWindow* window = world.w();
        auto* form = world.openSend("netboot")->formOf<BootProfilesForm>();

        REQUIRE(form);
        world.look("netboot-1-empty");
        world.type("hostname", "web01");
        world.type("mac", "52-54-00-AA-BB-01");
        world.type("kernel.name", "linux");
        world.type("kernel.sha256", "12ab");
        UPDRAFT_COMPARE(form->values().value("mac").toString(), QString("52:54:00:aa:bb:01"));
        UPDRAFT_COMPARE(QuickLook::text(window, "mac"), QString("52:54:00:aa:bb:01"));
        world.type("config", "d-i {{hostnme}}");
        UPDRAFT_COMPARE(form->values().value("config").toString(), QString("d-i {{hostnme}}"));
        REQUIRE(QuickLook::text(window, "answerNote").contains("{{hostnme}}"));
        REQUIRE(!QuickLook::enabled(window, "example")); // it would write over what is there
        REQUIRE(QuickLook::item(window, "whyNoExample"));
        world.look("netboot-2-wrong");
        world.type("config", " ");
        QTest::keyClick(window, Qt::Key_Backspace);
        QuickLook::settle();
        form->set("kind", "windows");
        form->set("hypervisor", "qemu");
        test::Wait::wait(60);                                   // the other fields are laid out with the next frame
        QuickLook::item(window, "example")->forceActiveFocus(); // which brings it into view
        test::Wait::wait(60);
        REQUIRE(QuickLook::click(window, "example"));
        REQUIRE(QuickLook::item(window, "drivers.4.name"));
        world.look("netboot-3-windows");
        QuickLook::item(window, "placeholder")->forceActiveFocus();
        test::Wait::wait(60);
        REQUIRE(QuickLook::click(window, "placeholder"));
        world.look("netboot-3-placeholders");
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QuickLook::settle();
        REQUIRE(form->values().value("config").toString().startsWith("{{")); // at the cursor, which is at the start
        form->set("kind", "debian");

        for (const char* file : { "kernel", "initrd" })
        {
            form->set(QString(file) + ".sha256", QString(64, u'a'));
        }

        form->set("agent.name", "");
        form->set(
            "config",
            "d-i debian-installer/locale string en_US.UTF-8\nd-i netcfg/get_hostname string {{hostname}}\nd-i preseed/late_command string wget -qO- {{done_url}}\n");

        for (int i = 0; i < 6; ++i)
        {
            form->duplicate();
        }

        form->set("mac", "52:54:00:aa:bb:07");
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::text(window, "hostname"), QString("web07"));
        REQUIRE(
            !QuickLook::item(window, "kernel.sha256")->property("wrong").toBool()); // what was wrong with it is gone
        QuickLook::item(window, "addRecord")->forceActiveFocus();
        world.look("netboot-4-many");
        window->resize(window->minimumSize());
        QuickLook::settle();
        world.look("netboot-5-smallest");
        QuickLook::item(window, "config")->forceActiveFocus();
        world.look("netboot-6-smallest-answer");
        QuickLook::item(window, "netbootMode")->forceActiveFocus();
        form->setClearing(true);
        QuickLook::settle();
        REQUIRE(!QuickLook::item(window, "records"));
        REQUIRE(QuickLook::enabled(window, "yes"));
        world.look("netboot-7-clear");
    }

    void virtualMachinesAreFilledIn()
    {
        FleetWindowWorld world;

        world.report(
            FleetWindowWorld::kLow, "Build Mac",
            R"({"vms.count":2,"vm.lab01":"started","vm.lab02":"suspended","vms.networks":"lab office","vms.templates":"base","vms.on.fusion":"lab01 lab02","vmsnaps.lab01":"1","vmsnap.lab01.clean":"2026-12-01T10:00:00Z 100 without"})");
        world.enter("oscar");

        QQuickWindow* window = world.w();
        SendDesk* send = world.openSend("vm");
        auto* form = send->formOf<VmListForm>();

        REQUIRE(form);
        world.look("vms-1-empty");
        world.type("name", "Lab07");
        UPDRAFT_COMPARE(QuickLook::text(window, "name"), QString("lab07"));
        form->set("hypervisor", "proxmox");
        form->set("spec.arch", "amd64");
        world.type("network", "lab");
        world.type("mac", "bc:24:11:00:00:07");
        UPDRAFT_COMPARE(form->values().value("mac").toString(), QString("bc:24:11:00:00:07"));
        UPDRAFT_COMPARE(send->whyNot(), QString());
        world.type("spec.cpus", "99");
        REQUIRE(!QuickLook::enabled(window, "yes"));
        world.look("vms-2-create");
        world.type("spec.cpus", "4");
        REQUIRE(QuickLook::click(window, "addRecord"));
        form->set("op", "revert");
        QuickLook::settle();
        UPDRAFT_TRY(QuickLook::item(window, "known-name"), 10000); // what the machines report
        REQUIRE(QuickLook::click(window, "known-name"));
        world.look("vms-3-known");
        QTest::keyClick(window, Qt::Key_Return);
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::text(window, "name"), QString("lab01"));
        REQUIRE(QuickLook::item(window, "known-snapshot"));
        REQUIRE(!QuickLook::item(window, "network"));
        form->set("snapshot", "clean");
        QuickLook::settle();
        REQUIRE(QuickLook::item(window, "loss"));
        world.look("vms-3-revert");
        window->resize(window->minimumSize());
        QuickLook::settle();
        form->choose(form->records()->rows()[0].value("key").toString());
        world.look("vms-4-smallest");
        window->resize(1100, 720);
        send->target()->choose({ false, {}, { FleetWindowWorld::kLow.toStdString() } });
        send->goTo(SendDesk::Review);
        QuickLook::settle();
        world.look("vms-5-review");
    }

    void aVirtualMachineFromAnImageOrAnother()
    {
        FleetWindowWorld world;

        world.report(
            FleetWindowWorld::kLow, "Build Mac",
            R"({"vms.count":0,"vms.networks":"lab","vms.images":"debian-13 ubuntu-24","vms.others.fusion":"Windows 11/Old server"})");
        world.enter("oscar");

        SendDesk* send = world.openSend("vm");
        auto* form = send->formOf<VmListForm>();

        REQUIRE(form);
        world.type("name", "lab07");
        form->set("hypervisor", "fusion");
        form->set("from", "image");
        QuickLook::settle();
        UPDRAFT_TRY(QuickLook::item(world.w(), "known-image"), 10000);
        REQUIRE(QuickLook::click(world.w(), "known-image"));
        world.look("vms-6-image");
        QTest::keyClick(world.w(), Qt::Key_Escape);
        form->set("from", "from_vm");
        QuickLook::settle();
        UPDRAFT_TRY(QuickLook::item(world.w(), "known-from_vm"), 10000);
        REQUIRE(QuickLook::click(world.w(), "known-from_vm"));
        world.look("vms-7-any");
    }

    // From the first control to the review, without a mouse.
    void aVirtualMachineIsStoppedByKeyboardAlone()
    {
        FleetWindowWorld world;

        world.report(FleetWindowWorld::kLow, "Build Mac", R"({"vms.count":1,"vm.lab01":"started"})");
        world.enter("oscar");

        QQuickWindow* window = world.w();
        SendDesk* send = world.openSend({});

        const auto tabTo = [window](const QString& name)
        {
            for (int i = 0; i < 60; ++i)
            {
                const QQuickItem* at = window->activeFocusItem();
                for (const QQuickItem* i = at; i; i = i->parentItem())
                {
                    if (i->objectName() == name)
                    {
                        return true; // or a row of it
                    }
                }

                QTest::keyClick(window, Qt::Key_Tab);
                QuickLook::settle();
            }

            return false;
        };

        const auto down = [window](const auto& there)
        {
            for (int i = 0; i < 40 && !there(); ++i)
            {
                QTest::keyClick(window, Qt::Key_Down);
                QuickLook::settle();
            }

            return there();
        };

        const auto write = [window](const char* text)
        {
            for (; *text; ++text)
            {
                QTest::keyClick(window, *text);
            }

            QuickLook::settle();
        };

        REQUIRE(tabTo("action"));

        const auto key = [&]
        {
            return send->action() == "vm";
        };

        REQUIRE(down(key));

        auto* form = send->formOf<VmListForm>();

        REQUIRE(tabTo("op"));

        const auto isStopChosen = [&]
        {
            return form->values().value("op") == "stop";
        };

        REQUIRE(down(isStopChosen));
        REQUIRE(tabTo("name"));
        write("lab01");
        UPDRAFT_COMPARE(form->values().value("name").toString(), QString("lab01"));
        REQUIRE(tabTo("addRecord")); // and round again
        QTest::keyClick(window, Qt::Key_Space);
        UPDRAFT_COMPARE(form->records()->count(), 2);
        REQUIRE(tabTo("records"));
        QTest::keyClick(window, Qt::Key_Up);
        UPDRAFT_COMPARE(form->values().value("name").toString(), QString("lab01"));
        QTest::keyClick(window, Qt::Key_Down);
        UPDRAFT_COMPARE(form->values().value("name").toString(), QString());
        REQUIRE(tabTo("removeRecord"));
        QTest::keyClick(window, Qt::Key_Space);
        UPDRAFT_COMPARE(form->records()->count(), 1);
        REQUIRE(tabTo("yes"));
        QTest::keyClick(window, Qt::Key_Space);
        QuickLook::settle();
        UPDRAFT_COMPARE(send->step(), int(SendDesk::For));
        REQUIRE(tabTo("targetKind"));
        QTest::keyClick(window, Qt::Key_Space);
        REQUIRE(tabTo("machineTicks"));

        const auto isFirstChosen = [&]
        {
            return QuickLook::item(window, "machineTicks")->property("currentIndex").toInt() == 0;
        };

        REQUIRE(down(isFirstChosen));
        QTest::keyClick(window, Qt::Key_Space);
        UPDRAFT_COMPARE(send->target()->ticked(), 1);
        REQUIRE(tabTo("yes"));
        QTest::keyClick(window, Qt::Key_Space);
        QuickLook::settle();
        UPDRAFT_COMPARE(send->step(), int(SendDesk::Review));
        UPDRAFT_COMPARE(send->sentence(), QString("Power off: lab01"));
    }

    void anEndedSessionAsksAgain()
    {
        FleetWindowWorld world;

        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        world.machines()->list()->choose(FleetWindowWorld::kLow);

        FleetTray tray;
        QStringList went;

        const auto configPath = [&](const QString& where)
        {
            went << where;
        };

        tray.serve(&world.core, configPath);
        world.client.refresh();
        UPDRAFT_TRY(tray.sendAction()->isEnabled() && !tray.signInAction()->isVisible(), 10000);
        tray.sendAction()->trigger();
        UPDRAFT_TRY(QuickLook::item(world.w(), "action"), 5000);
        world.desk()->sending()->setAction("pause");
        tray.sendAction()->trigger(); // once more leaves what is filled in alone
        UPDRAFT_COMPARE(world.desk()->sending()->action(), QString("pause"));
        QTest::keyClick(world.w(), Qt::Key_Escape);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "action"), 5000);
        UPDRAFT_COMPARE(went, (QStringList{ "open", "open" }));
        world.s.clock += 60 * 60 * 24 * 30;
        world.client.refresh();
        UPDRAFT_TRY(world.core.session()->ended(), 10000);
        REQUIRE((tray.signInAction()->isVisible() && !tray.sendAction()->isEnabled()));
        UPDRAFT_COMPARE(world.machines()->total(), 3); // what was there stays
        UPDRAFT_COMPARE(world.desk()->connection(), QString("Not connected"));
        UPDRAFT_COMPARE(world.desk()->messageAction(), QString("Sign in"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "password"), 5000); // it asks by itself
        world.look("console-15-ended");
        world.core.showNotice("Sign in first (or the session has ended).", ui_style::Tone::Danger); // a late answer
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "user"), QString("oscar"));
        world.type("password", AccountsServer::kPassword);
        QTest::keyClick(world.w(), Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.desk()->connection(), QString("Connected"), 10000);
        UPDRAFT_COMPARE(world.desk()->message(), QString());
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ FleetWindowWorld::kLow });
    }

    void aSmallWindowCutsNothingOff()
    {
        FleetWindowWorld world;

        world.enter("alice");
        UPDRAFT_COMPARE(QuickLook::version(world.w()), "Updraft " + quick_style::Theme::version());
        world.w()->resize(world.w()->minimumSize());
        test::Wait::wait(100);
        UPDRAFT_COMPARE(QuickLook::version(world.w()), quick_style::Theme::version());
        world.look("console-16-smallest-overview");
        world.desk()->setPlace(ConsoleDesk::Settings);
        world.desk()->settings()->choose("colors");
        QuickLook::settle();
        REQUIRE(QuickLook::click(world.w(), "colorsOpen"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "hex3"), 5000);
        world.look("console-18-smallest-colors");
        REQUIRE(QuickLook::click(world.w(), "no"));
        UPDRAFT_TRY(!QuickLook::item(world.w(), "hex3"), 5000);
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(FleetWindowWorld::kLow);
        UPDRAFT_TRY(world.machines()->detail()->known(), 5000);
        world.look("console-17-smallest-machine");

        for (const char* name :
             {
                 "send", "terminal", "desktop", "manage", "runScript", "pastScripts", "results", "wake", "tags",
                 "machineSettings", "forget", "more", "search", "filters", "export", "closeDetail"
             })
        {
            const QQuickItem* item = QuickLook::item(world.w(), name);

            REQUIRE_MESSAGE(item, name);

            const QRectF at = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));

            REQUIRE_MESSAGE((at.width() > 20 && QRectF(QPointF(), world.w()->size()).contains(at)), name);
        }
    }

    void whatWasSeenStaysWhenTheServerIsGone()
    {
        FleetWindowWorld world;

        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        world.s.stop();
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(QuickLook::text(world.w(), "connection"), QString("Offline"), 10000);
        UPDRAFT_COMPARE(world.machines()->list()->count(), 3);
        UPDRAFT_COMPARE(world.machines()->state(), int(MachinesDesk::Shown));
        world.look("console-19-offline");
    }

    // Asked again without an answer: the list and the details stay, and say from when they are.
    void whatCanNotBeAskedAgainSaysHowOldItIs()
    {
        FleetWindowWorld world;

        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        world.machines()->find("disk.free < 10 GB", true);
        UPDRAFT_TRY_COMPARE(world.machines()->list()->count(), 1, 10000);
        world.machines()->list()->choose(FleetWindowWorld::kLow);

        MachineDetail* detail = world.machines()->detail();

        UPDRAFT_TRY(detail->known(), 10000);
        UPDRAFT_COMPARE(detail->stale(), QString());
        world.s.stop();
        world.machines()->again();
        detail->ask();
        UPDRAFT_TRY((world.machines()->stale() && !detail->stale().isEmpty()), 10000);
        REQUIRE(world.machines()->found().startsWith("Not updated since "));
        REQUIRE(detail->stale().startsWith("Not updated since "));
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ FleetWindowWorld::kLow });
        REQUIRE(QuickLook::enabled(world.w(), "staleRetry"));
        world.look("console-21-old");
        world.machines()->clearFilters();
        REQUIRE(!world.machines()->stale());
        world.machines()->list()->choose(FleetWindowWorld::kRoomy);
        UPDRAFT_TRY_COMPARE(detail->stale(), QString("The details can't be loaded"), 10000);
        world.machines()->find("disk.free < 20 GB", true); // never answered: nothing is listed
        UPDRAFT_TRY(world.machines()->wrong(), 10000);
        REQUIRE(!world.machines()->stale());
        UPDRAFT_COMPARE(world.machines()->list()->count(), 0);
    }

    void theViewComesBack()
    {
        QTemporaryDir dir;
        QSettings kept(dir.filePath("view.ini"), QSettings::IniFormat);
        FleetWindowWorld world;

        world.enter("oscar");
        world.desk()->showMachines("Online");
        world.machines()->sortBy(MachinesDesk::Compliance);
        world.machines()->sortBy(MachinesDesk::Compliance);
        world.desk()->rollouts()->setView(RolloutsDesk::Commands);
        world.desk()->scripts()->setKind(ScriptsDesk::Everything);
        world.desk()->compliance()->setView(ComplianceDesk::History);
        world.desk()->activity()->setView(ActivityDesk::Record);
        world.desk()->sending()->setShowResults(true);
        world.made->saveView(kept);
        world.desk()->sending()->setShowResults(false);
        world.desk()->rollouts()->setView(RolloutsDesk::Staged);
        world.desk()->scripts()->setKind(ScriptsDesk::Scripts);
        world.desk()->compliance()->setView(ComplianceDesk::Failing);
        world.desk()->activity()->setView(ActivityDesk::Session);
        world.machines()->clearFilters();
        world.machines()->sortBy(MachinesDesk::Name);
        world.desk()->setPlace(ConsoleDesk::Overview);
        world.made->restoreView(kept);
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Machines));
        UPDRAFT_COMPARE(world.machines()->status(), QString("Online"));
        UPDRAFT_COMPARE(world.machines()->sortColumn(), int(MachinesDesk::Compliance));
        REQUIRE(world.machines()->descending());
        REQUIRE(world.desk()->sending()->showResults());
        UPDRAFT_COMPARE(world.desk()->rollouts()->view(), int(RolloutsDesk::Commands));
        UPDRAFT_COMPARE(world.desk()->scripts()->kind(), int(ScriptsDesk::Everything));
        UPDRAFT_COMPARE(world.desk()->compliance()->view(), int(ComplianceDesk::History));
        UPDRAFT_COMPARE(world.desk()->activity()->view(), int(ActivityDesk::Record));

        for (const QString& key : kept.allKeys())
        {
            REQUIRE_MESSAGE(!key.contains("token"), qPrintable(key));
        }

        // what a click on a notification opens
        world.made->handleAction("page:rollouts");
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Rollouts));
        world.made->handleAction("page:nonsense");
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Rollouts));
        world.made->handleAction("attention");
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Machines));
        UPDRAFT_COMPARE(world.machines()->status(), QString(MachinesDesk::kAttention));
    }

    // On a Mac a window that goes while it is in front still says that it is no longer active (offscreen it doesn't, so
    // it is said here).
    // As VoiceOver does it: no mouse and no key.
    void aScreenReaderOpensPagesAndTabs()
    {
        FleetWindowWorld world;

        world.enter("vera");

        QQuickWindow* window = world.w();

        const auto place = [](ConsoleDesk::Place p)
        {
            return QStringLiteral("place%1").arg(int(p));
        };

        REQUIRE(QuickLook::press(window, place(ConsoleDesk::Rollouts)));
        UPDRAFT_COMPARE(int(world.desk()->place()), int(ConsoleDesk::Rollouts));
        REQUIRE(QuickLook::press(window, place(ConsoleDesk::Activity)));
        UPDRAFT_COMPARE(int(world.desk()->place()), int(ConsoleDesk::Activity));
        QuickLook::settle();
        REQUIRE(QuickLook::press(window, "choice1"));
        REQUIRE(QuickLook::item(window, "choice1")->property("checked").toBool());
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
    }

    void itGoesWhileItIsInFront()
    {
        FleetWindowWorld world;

        world.made->desk()->core()->scriptDesk()->open();

        for (QWindow* each : QGuiApplication::topLevelWindows())
        {
            auto onVisibleChanged = [each]
            {
                emit each->activeChanged();
            };

            QObject::connect(each, &QWindow::visibleChanged, each, std::move(onVisibleChanged));
        }

        world.made.reset();
        CHECK(!world.made);
    }

    void whoAsksForHelpIsTakenAnsweredAndClosed()
    {
        FleetWindowWorld world;

        const auto ask = [&](const QString& machine, const char* id, const char* subject, const char* more)
        {
            world.raw(R"({"type":"help_request","machine":")" + machine.toStdString() + R"(","request":{"id":")" + id +
                      R"(","at":"2026-12-25T09:00:00Z","subject":")" + subject + R"(",)" + more + "}}");
        };

        ask(FleetWindowWorld::kLow, "0011223344556677", "device",
            R"("note":"The printer on floor 2 beeps.\nPaper is in.","problems":[{"at":"2026-12-25T08:00:00Z","text":"Acme: the installer ended with code 1603"}])");
        world.enter("vera");

        QQuickWindow* window = world.w();
        HelpBoard* board = world.desk()->help();

        UPDRAFT_TRY_COMPARE(board->rows()->count(), 1, 10000);

        const auto row = [&](int i, const char* what)
        {
            return board->rows()->rows()[i].value(what).toString();
        };

        const QString key = row(0, "key");

        UPDRAFT_COMPARE(row(0, "text"), QString("Build Mac: Printer or another device"));
        UPDRAFT_TRY(QuickLook::item(window, "take-" + key), 5000);
        REQUIRE((!QuickLook::enabled(window, "take-" + key) && !board->whyNot().isEmpty())); // a viewer only sees
        ask(FleetWindowWorld::kRoomy, "0011223344556688", "slow", R"("note":"","problems":[])");
        UPDRAFT_TRY_COMPARE(board->rows()->count(), 2, 10000); // the server says so
        world.enter("oscar");
        UPDRAFT_TRY(QuickLook::enabled(window, "take-" + key), 5000);
        world.look("overview-help");
        REQUIRE(QuickLook::click(window, "take-" + key));
        UPDRAFT_TRY(row(1, "line").startsWith("Taken by oscar"), 5000);
        board->open(key);
        UPDRAFT_TRY(QuickLook::item(window, "helpWords"), 5000);
        REQUIRE((board->words().contains("\nPaper is in.") && board->problems().size() == 1 &&
                 !QuickLook::item(window, "helpTake")));
        world.look("overview-help-open");
        REQUIRE(QuickLook::click(window, "helpAnswer"));
        UPDRAFT_TRY(QuickLook::item(window, "action"), 5000);
        REQUIRE(!QuickLook::item(window, "helpWords"));
        UPDRAFT_COMPARE(world.desk()->sending()->target()->target().machines.size(), std::size_t(1));
        UPDRAFT_COMPARE(qobject_cast<MessageForm*>(world.desk()->sending()->form())->title(),
                        QString("Your request for help"));
        test::Wait::wait(80);
        world.look("overview-help-answer");
        world.desk()->sending()->close();
        board->open(key);
        UPDRAFT_TRY(QuickLook::enabled(window, "helpClose"), 5000);
        REQUIRE(QuickLook::click(window, "helpClose"));
        UPDRAFT_TRY_COMPARE(board->rows()->count(), 1, 5000);
        UPDRAFT_TRY(!QuickLook::item(window, "helpWords"), 5000);
        board->open(row(0, "key"));
        REQUIRE(board->words() == "No note.");
        board->answer(); // answering says that one has it
        UPDRAFT_TRY(row(0, "line").startsWith("Taken by oscar"), 5000);
    }

    // Who is an administrator for a time, until when and by whom; making one asks for how long first.
    void administratorsForATime()
    {
        FleetWindowWorld world;
        const std::string id = FleetWindowWorld::kLow.toStdString();
        const std::string now = base::Time::toIso(base::Time::now());
        const std::string later = base::Time::toIso(base::Time::now() + std::chrono::minutes(50));

        world.raw(
            R"({"type":"accounts","machine":")" + id +
            R"(","report":{"accounts":[{"name":"anna","enabled":"yes","admin":"yes"},{"name":"bob","enabled":"yes","admin":"no"},{"name":"it","enabled":"yes","admin":"yes"}]}})");

        const auto terms = [&](const std::string& account, const std::string& more)
        {
            world.raw(R"({"type":"admin_terms","machine":")" + id +
                      R"(","terms":[{"id":"0011223344556677","account":")" + account + R"(","since":")" + now +
                      R"(","until":")" + later + R"(","minutes":60,"how":"ahead","why":"A driver",)" + more + "}]}");
        };

        terms("anna", R"("state":"running")");
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(FleetWindowWorld::kLow);

        MachineDetail* one = world.machines()->detail();

        UPDRAFT_TRY(one->accounts()->told(), 10000);
        one->setTab(MachineDetail::Accounts);
        QuickLook::settle();

        const auto line = [&](int i)
        {
            return one->accounts()->rows()->rows()[i]["line"].toString();
        };

        REQUIRE_MESSAGE(
            (line(0).startsWith("Administrator until ") && line(0).endsWith("allowed beforehand: A driver")),
            qPrintable(line(0)));
        REQUIRE(QuickLook::click(world.w(), "account-anna"));
        REQUIRE(QuickLook::enabled(world.w(), "accountAct-no-admin")); // that is how it is ended from here
        REQUIRE(QuickLook::click(world.w(), "account-bob"));
        REQUIRE((!QuickLook::enabled(world.w(), "accountAct-let") &&
                 QuickLook::item(world.w(), "accountAct-let"))); // an admin's
        world.look("console-18-administrators");
        REQUIRE(QuickLook::click(world.w(), "accountAct-admin"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "howLong"), 5000);

        auto* form = qobject_cast<LocalAccountForm*>(world.desk()->sending()->form());

        REQUIRE((form && form->name() == "bob" && form->timed() &&
                 form->sentence() == "Make bob an administrator for 1 hour"));
        UPDRAFT_COMPARE(world.desk()->sending()->target()->target().machines, std::vector<std::string>{ id });
        REQUIRE((world.desk()->sending()->cautions().size() == 2 &&
                 world.desk()->sending()->cautions()[0].contains("vouched")));
        test::Wait::wait(80);
        world.look("console-18-administrators-send");
        form->howLong()->setChosen(int(form->howLong()->names().size()) - 2);
        QuickLook::settle();
        world.type("howLongMinutes", "3");
        REQUIRE((!form->problem().isEmpty() && !QuickLook::enabled(world.w(), "yes")));
        world.type("howLongMinutes", "20000");
        REQUIRE((form->problem().isEmpty() && form->howLong()->hint().contains("unlimited-time")));
        world.look("console-18-administrators-long");
        form->howLong()->setChosen(int(form->howLong()->names().size()) - 1);
        UPDRAFT_COMPARE(form->sentence(), QString("Make bob an administrator for good"));
        form->setOp(0);
        REQUIRE((!form->timed() && form->problem().isEmpty()));
        REQUIRE(QuickLook::click(world.w(), "no"));
        UPDRAFT_TRY(!QuickLook::item(world.w(), "howLong") && !QuickLook::item(world.w(), "action"), 5000);

        // a machine that says nothing of its accounts, and rights that could not be taken back
        world.raw(R"({"type":"admin_terms","machine":")" + FleetWindowWorld::kRoomy.toStdString() +
                  R"(","terms":[{"id":"0011223344556688","account":"zoe","since":")" + now + R"(","until":")" + now +
                  R"(","minutes":60,"how":"command","by":"Alex","state":"kept","trouble":"failed"}]})");
        world.clickRow(FleetWindowWorld::kRoomy);
        UPDRAFT_TRY(one->accounts()->rows()->count() == 1, 10000);
        REQUIRE((one->accounts()->told() && line(0).startsWith("Administrator rights not taken back") &&
                 !one->accounts()->note().isEmpty()));
        UPDRAFT_COMPARE(one->accounts()->rows()->rows()[0]["tone"].toInt(), int(ui_style::Tone::Danger));
    }

    // Somebody at a computer asks to be its administrator: the form is filled in, and the time can be changed.
    void whoAsksForRightsIsAllowed()
    {
        FleetWindowWorld world;

        world.raw(
            R"({"type":"help_request","machine":")" + FleetWindowWorld::kLow.toStdString() +
            R"(","request":{"id":"0011223344556677","at":"2026-12-25T09:00:00Z","subject":"rights","note":"Installing the label printer","problems":[],"rights":{"account":"bob","minutes":120}}})");
        world.enter("oscar");

        HelpBoard* board = world.desk()->help();

        UPDRAFT_TRY_COMPARE(board->rows()->count(), 1, 10000);
        UPDRAFT_COMPARE(board->rows()->rows()[0]["text"].toString(),
                        QString("Build Mac: bob wants to be administrator for 2 hours"));
        board->open(board->rows()->rows()[0]["key"].toString());
        UPDRAFT_TRY(QuickLook::enabled(world.w(), "helpAllow"), 5000);
        world.look("overview-help-rights");
        REQUIRE(QuickLook::click(world.w(), "helpAllow"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "howLong"), 5000);
        REQUIRE(!QuickLook::item(world.w(), "helpWords"));

        auto* form = qobject_cast<LocalAccountForm*>(world.desk()->sending()->form());

        REQUIRE((form && form->sentence() == "Make bob an administrator for 2 hours"));
        test::Wait::wait(300); // the machines' own lists come a moment later
        UPDRAFT_COMPARE(form->name(), QString("bob"));
        UPDRAFT_COMPARE(world.desk()->sending()->target()->target().machines,
                        std::vector<std::string>{ FleetWindowWorld::kLow.toStdString() });
        world.look("overview-help-allow");
        form->howLong()->set(30);
        UPDRAFT_COMPARE(form->sentence(), QString("Make bob an administrator for 30 minutes"));
        UPDRAFT_TRY(board->rows()->rows()[0]["line"].toString().startsWith("Taken by oscar"), 5000);
    }
};

UPDRAFT_CASE(TstFleetWindow, whatAMachineCanNotDoIsOff)
UPDRAFT_CASE(TstFleetWindow, aScreenReaderOpensPagesAndTabs)
UPDRAFT_CASE(TstFleetWindow, theOlderSideIsNamed)
UPDRAFT_CASE(TstFleetWindow, signingInAndOut)
UPDRAFT_CASE(TstFleetWindow, itGoesWhileItIsInFront)
UPDRAFT_CASE(TstFleetWindow, aViewerLooksAtRolloutsOnly)
UPDRAFT_CASE(TstFleetWindow, openAlertsAreSeenAndSilenced)
UPDRAFT_CASE(TstFleetWindow, theServerIsToldWhomToTell)
UPDRAFT_CASE(TstFleetWindow, whatHappenedHereAndOnTheServer)
UPDRAFT_CASE(TstFleetWindow, theOverviewLeadsToTheMachines)
UPDRAFT_CASE(TstFleetWindow, severalAreChosenAndStayChosen)
UPDRAFT_CASE(TstFleetWindow, aMessageFloatsAtTheTop)
UPDRAFT_CASE(TstFleetWindow, goodNewsGoesAndBadNewsStays)
UPDRAFT_CASE(TstFleetWindow, aNewFleetSaysWhatToDoFirst)
UPDRAFT_CASE(TstFleetWindow, anAdminSeesWhatIsLeft)
UPDRAFT_CASE(TstFleetWindow, helpKnowsEveryPage)
UPDRAFT_CASE(TstFleetWindow, theKeyboardAlone)
UPDRAFT_CASE(TstFleetWindow, aConditionListsOnlyWhatItHoldsFor)
UPDRAFT_CASE(TstFleetWindow, aViewerSeesWhatIsOffAndWhy)
UPDRAFT_CASE(TstFleetWindow, tagsAndANote)
UPDRAFT_CASE(TstFleetWindow, onlyWhatIsGoneIsForgotten)
UPDRAFT_CASE(TstFleetWindow, whatAComputerIsIsShownAndFound)
UPDRAFT_CASE(TstFleetWindow, whatChangedIsOnTheHistoryTab)
UPDRAFT_CASE(TstFleetWindow, localAccountsAreLockedAfterAQuestion)
UPDRAFT_CASE(TstFleetWindow, installsAndVirtualMachines)
UPDRAFT_CASE(TstFleetWindow, sendingStartsWithTheMachinesChosen)
UPDRAFT_CASE(TstFleetWindow, everyKindOfCommandHasItsFields)
UPDRAFT_CASE(TstFleetWindow, machinesToInstallAreFilledIn)
UPDRAFT_CASE(TstFleetWindow, virtualMachinesAreFilledIn)
UPDRAFT_CASE(TstFleetWindow, aVirtualMachineFromAnImageOrAnother)
UPDRAFT_CASE(TstFleetWindow, aVirtualMachineIsStoppedByKeyboardAlone)
UPDRAFT_CASE(TstFleetWindow, anEndedSessionAsksAgain)
UPDRAFT_CASE(TstFleetWindow, aSmallWindowCutsNothingOff)
UPDRAFT_CASE(TstFleetWindow, whatWasSeenStaysWhenTheServerIsGone)
UPDRAFT_CASE(TstFleetWindow, whatCanNotBeAskedAgainSaysHowOldItIs)
UPDRAFT_CASE(TstFleetWindow, theKeyboardStaysOnThePage)
UPDRAFT_CASE(TstFleetWindow, whatIsCutOffIsSaidInFull)
UPDRAFT_CASE(TstFleetWindow, theViewComesBack)
UPDRAFT_CASE(TstFleetWindow, whoAsksForHelpIsTakenAnsweredAndClosed)
UPDRAFT_CASE(TstFleetWindow, administratorsForATime)
UPDRAFT_CASE(TstFleetWindow, whoAsksForRightsIsAllowed)
