// The console's Qt Quick window (offscreen), against a real in-process fleet server with accounts: used as a person would,
// with clicks and keys. UPDRAFT_SCREENSHOTS=<dir> saves it in light and dark mode.
#include "../../accounts/AccountsServer.h"
#include "../support/QuickLook.h"
#include "MailSink.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/fleet_ui/BootProfilesForm.h"
#include "updraft/fleet_ui/SendForms.h"
#include "updraft/fleet_ui/FleetTray.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/fleet_ui/VmListForm.h"
#include "updraft/ui_style/Icons.h"
#include "updraft/secret_store/SecretStore.h"

#include <QApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>
#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using accounts::Role;
using test::AccountsServer;
using test::QuickLook;

namespace
{

const QString kLow = "0123456789abcdef", kRoomy = "fedcba9876543210", kSilent = "1234123412341234";

// A server with three machines and three people, and the window looking at it.
struct World
{
    QTemporaryDir dir;
    AccountsServer s{ dir.filePath("fleet.sqlite").toStdString() };
    QtFleetClient client;
    secret_store::MemoryStore store;
    ConsoleCore core{ &client };
    std::unique_ptr<FleetWindow> made;

    explicit World(bool machines = true)
    {
        s.start();
        s.add("alice", Role::Admin);
        s.add("oscar", Role::Operator);
        s.add("vera", Role::Viewer);

        if (machines)
        {
            reportAll();
        }

        core.session()->setStore(&store);
        core.session()->setBrowser(
            [](const QUrl&)
            {
                return false;
            });
        made = std::make_unique<FleetWindow>(&core);
        made->show();
        UPDRAFT_TRY(w()->isActive(), 5000);
    }

    void reportAll() const
    {
        report(
            kLow, "Build Mac",
            R"({"disk.free_gb":4,"disk.total_gb":500,"disk.used_gb":496,"cpu.percent":12.5,"memory.total_gb":32,"memory.used_gb":11.4,"os.version":"macOS 27.2","disk.encrypted":true})");
        report(kRoomy, "Front desk", R"({"disk.free_gb":400,"os.version":"macOS 27.1"})");
        report(kSilent, "Lobby", R"({"cpu.percent":3})");
    }

    QQuickWindow* w() const { return made->window(); }

    ConsoleDesk* desk() const { return made->desk(); }

    MachinesDesk* machines() const { return desk()->machines(); }

    QUrl url() const { return QUrl(QString::fromStdString(s.base())); }

    void raw(const std::string& report) const
    {
        UPDRAFT_COMPARE(test::Fetch::run("POST", s.base() + "/v1/report", "", R"({"reports":[)" + report + "]}").status,
                        200);
    }

    void report(const QString& id, const std::string& label, const std::string& facts) const
    {
        raw(R"({"type":"telemetry","machine":")" + id.toStdString() +
            R"(","platform":"macos-arm64","agent":"1.2.0","label":")" + label + R"(","host_groups":["lab"],"facts":)" +
            facts + "}");
    }

    void lastSeenDaysAgo(const QString& machine, int days) const
    {
        std::string err;
        const auto db = db::Database::open("sqlite://" + dir.filePath("fleet.sqlite").toStdString(), &err);
        REQUIRE_MESSAGE(db, err);
        REQUIRE(db->execute("UPDATE machine_telemetry SET received = ? WHERE machine = ?",
                            { base::Time::toIso(base::Time::now() - std::chrono::days(days)), machine.toStdString() }));
    }

    void type(const QString& field, const QString& text) const
    {
        QQuickItem* f = QuickLook::item(w(), field);
        REQUIRE_MESSAGE(f, qPrintable(field));
        f->forceActiveFocus();
        QTest::keyClick(w(), Qt::Key_A, Qt::ControlModifier);

        for (const QChar c : text)
        {
            QTest::keyClick(w(), c.toLatin1());
        }

        QuickLook::settle();
    }

    void signIn(const QString& user, const QString& password = AccountsServer::kPassword) const
    {
        core.session()->askToSignIn(url());
        UPDRAFT_TRY(QuickLook::item(w(), "password"), 5000);
        test::Wait::wait(60); // the sheet gives the keyboard to its first empty field, and then to nobody else
        type("user", user);
        type("password", password);
        REQUIRE(QuickLook::click(w(), "yes"));
    }

    void enter(const QString& user, int machinesThere = 3) const
    {
        signIn(user);
        UPDRAFT_TRY_COMPARE(machines()->total(), machinesThere, 10000);
        UPDRAFT_TRY(!QuickLook::item(w(), "password"), 5000);
    }

    void clickRow(const QString& id, Qt::KeyboardModifiers with = {}) const
    {
        UPDRAFT_TRY_MESSAGE(QuickLook::item(w(), "tick-" + id), qPrintable(id), 5000); // rows come with the next frame
        QQuickItem* tick = QuickLook::item(w(), "tick-" + id);
        test::Wait::wait(60);
        QTest::mouseClick(w(), Qt::LeftButton, with, tick->mapToScene(QPointF(60, tick->height() / 2)).toPoint());
        QuickLook::settle();
    }

    // Opens the send sheet, and waits until it has given the keyboard to its first control: after that it takes it from nobody.
    SendDesk* openSend(const QString& action) const
    {
        desk()->send();
        UPDRAFT_TRY(QuickLook::item(w(), "action"), 5000);
        UPDRAFT_TRY(w()->activeFocusItem() && w()->activeFocusItem()->objectName() == "steps", 5000);

        if (!action.isEmpty())
        {
            desk()->sending()->setAction(action);
        }

        QuickLook::settle();
        return desk()->sending();
    }

    void look(const QString& name) const
    {
        test::Wait::wait(60);
        UPDRAFT_COMPARE(QuickLook::unnamed(w()), QString());
        QuickLook::snapBoth(w(), name);
    }
};

} // namespace

class TstFleetWindow : public QObject
{
public:
    void signingInAndOut()
    {
        World world;
        QQuickWindow* w = world.w();
        UPDRAFT_COMPARE(QuickLook::text(w, "connection"), QString("Not connected"));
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
        UPDRAFT_TRY(QuickLook::item(w, "signInProblem"), 10000); // it stays, and says why
        world.look("console-1-sign-in");
        REQUIRE(!world.client.connected());
        world.type("password", AccountsServer::kPassword);
        QTest::keyClick(w, Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.machines()->total(), 3, 10000);
        UPDRAFT_TRY_COMPARE(QuickLook::text(w, "connection"), QString("Connected"), 5000);
        REQUIRE(world.desk()->account().startsWith("alice"));
        REQUIRE(QuickLook::item(w, "place8")); // Accounts, for an admin

        world.machines()->list()->choose(kLow);
        world.desk()->signOut();
        UPDRAFT_TRY_COMPARE(world.machines()->total(), 0, 5000); // nothing of it stays
        UPDRAFT_COMPARE(world.machines()->chosen(), 0);
        UPDRAFT_COMPARE(world.machines()->detail()->machine(), QString());
        UPDRAFT_COMPARE(world.desk()->overview()->total(), 0);
        REQUIRE(!QuickLook::item(w, "place8"));
    }

    void aViewerLooksAtRolloutsOnly()
    {
        World world;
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
        World world;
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
            world.s.server().exclusively(
                [&]
                {
                    world.s.server().alerts().tick(base::Time::now());
                });
        };

        look();
        world.enter("vera");
        QQuickWindow* w = world.w();
        AlertsDesk* d = world.desk()->alerts();
        UPDRAFT_TRY_COMPARE(d->rows()->count(), 1, 10000);
        const QString key = d->rows()->rows()[0].value("key").toString();
        REQUIRE(d->rows()->rows()[0].value("text").toString().startsWith("Build Mac: Room on the disk"));
        UPDRAFT_TRY(QuickLook::item(w, "acknowledge-" + key), 5000);
        REQUIRE(!QuickLook::enabled(w, "acknowledge-" + key)); // a viewer only sees
        world.report(kRoomy, "Front desk", R"({"disk.free_gb":2})");
        look();
        UPDRAFT_TRY_COMPARE(d->rows()->count(), 2, 10000); // the server says so, nobody asked
        world.enter("oscar");
        UPDRAFT_TRY(QuickLook::enabled(w, "acknowledge-" + key), 5000);
        world.look("overview-alerts");
        REQUIRE(QuickLook::click(w, "acknowledge-" + key));
        UPDRAFT_TRY_COMPARE(d->fresh(), 1, 5000);
        REQUIRE(d->rows()->rows()[1].value("line").toString().contains("Seen by oscar"));
        REQUIRE(QuickLook::click(w, "silence-" + key));
        UPDRAFT_TRY(QuickLook::item(w, "silenceFor"), 5000);
        UPDRAFT_COMPARE(d->whom().first(), QString("Only Build Mac"));
        world.look("overview-alerts-silence");
        REQUIRE(QuickLook::click(w, "yes"));
        UPDRAFT_TRY_COMPARE(d->silences()->count(), 1, 5000);
        REQUIRE(d->rows()->rows()[1].value("line").toString().contains("Silenced"));
        world.look("overview-alerts-silenced");
        REQUIRE(QuickLook::click(w, "tellAgain-machine:" + kLow));
        UPDRAFT_TRY_COMPARE(d->silences()->count(), 0, 5000);

        for (const QString& id : { kLow, kRoomy })
        {
            world.report(id, "x", R"({"disk.free_gb":200})");
        }

        look();
        UPDRAFT_TRY(!d->shown(), 10000);
        REQUIRE(!QuickLook::item(w, "openAlerts"));
    }

    void theServerIsToldWhomToTell()
    {
        test::MailSink sink;
        World w;
        w.enter("alice");
        fleet_ui::SettingsDesk* settings = w.desk()->settings();
        w.desk()->openSettings("alerts");
        AlertsForm* f = settings->alerts();
        UPDRAFT_TRY_MESSAGE(f->ready(), qPrintable(f->words()), 5000);
        w.core.saveRules(QJsonArray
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
        UPDRAFT_TRY_COMPARE(f->rules()->count(), 1, 5000);
        w.look("settings-alerts-off");
        REQUIRE(QuickLook::click(w.w(), "alertsContact"));
        w.type("alerts" + QString::number(AlertsForm::ContactMinutes), "2");
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "alertsWhy"), QString("After minutes: From 5 minutes to 7 days"));
        REQUIRE(!QuickLook::enabled(w.w(), "alertsSave"));
        w.type("alerts" + QString::number(AlertsForm::ContactMinutes), "15");
        REQUIRE(QuickLook::click(w.w(), "alertsRule-disk"));
        w.type("alertsAfter-disk", "20");
        REQUIRE(QuickLook::click(w.w(), "alertsHelp"));
        REQUIRE(f->help());
        REQUIRE((QuickLook::click(w.w(), "alertsRights") && f->rights()));
        REQUIRE(QuickLook::click(w.w(), "alertsMail"));
        const auto field = [](AlertsForm::Field x)
        {
            return "alerts" + QString::number(x);
        };

        w.type(field(AlertsForm::MailTo), "ann@example.com, bo");
        UPDRAFT_COMPARE(f->problems()[AlertsForm::MailTo], QString("Not an address: bo"));
        w.type(field(AlertsForm::MailTo), "ann@example.com, bo@example.com");
        w.type(field(AlertsForm::MailFrom), "updraft@example.com");
        w.type(field(AlertsForm::MailServer), "127.0.0.1");
        f->setSecurity(1);
        UPDRAFT_COMPARE(f->texts()[AlertsForm::MailPort], QString("465")); // the usual one comes along
        f->setSecurity(2);
        w.type(field(AlertsForm::MailPort), QString::number(sink.port()));
        f->setSecurity(0);
        UPDRAFT_COMPARE(f->texts()[AlertsForm::MailPort], QString::number(sink.port())); // one that was typed stays
        f->setSecurity(2);
        REQUIRE(!QuickLook::item(w.w(), "alertsWhy"));
        QuickLook::item(w.w(), "alertsTestMail")->forceActiveFocus(); // brings it into view
        QuickLook::settle();
        REQUIRE(QuickLook::click(w.w(), "alertsTestMail"));
        UPDRAFT_TRY(!f->busy(), 10000);
        REQUIRE_MESSAGE(f->saidTone() == int(ui_style::Tone::Success), qPrintable(f->said()));
        UPDRAFT_COMPARE(sink.mails().size(), std::size_t(1)); // what was typed, before it is saved
        UPDRAFT_COMPARE(sink.mails()[0].to.size(), std::size_t(2));
        w.look("settings-alerts-mail");

        w.type(field(AlertsForm::MailUser), "ann");
        REQUIRE(
            (!QuickLook::enabled(w.w(), "alertsSave") && QuickLook::text(w.w(), "alertsWhy").startsWith("Password: ")));
        QQuickItem* box = QuickLook::item(w.w(), "alertsPassword");
        REQUIRE(box);
        box->setProperty("text", "SECRET-ONE");
        QuickLook::settle();
        REQUIRE(QuickLook::enabled(w.w(), "alertsSave"));
        f->save(box->property("text").toString(), {});
        UPDRAFT_TRY(!f->busy(), 10000);
        REQUIRE_MESSAGE(f->said() == "Saved.", qPrintable(f->said()));
        REQUIRE((!f->edited() && f->passwordSet() && box->property("text").toString().isEmpty()));
        REQUIRE(!f->texts().join(u' ').contains("SECRET"));
        UPDRAFT_COMPARE(settings->sections()->rows()[4].value("line").toString(), QString("On"));
        w.type(field(AlertsForm::MailServer), "localhost"); // another server does not get the password of this one
        REQUIRE((!f->passwordSet() && !QuickLook::enabled(w.w(), "alertsSave")));
        w.look("settings-alerts-other-server");
        f->undo();
        REQUIRE((!f->edited() && f->passwordSet() && f->texts()[AlertsForm::MailServer] == "127.0.0.1"));
        emit w.core.session()->forgotten();
        REQUIRE((!f->ready() && f->texts()[AlertsForm::MailServer].isEmpty()));
    }

    void whatHappenedHereAndOnTheServer()
    {
        World world;
        world.enter("alice");
        QQuickWindow* w = world.w();
        ActivityDesk* a = world.desk()->activity();
        world.core.showNotice("Saved <b>it</b>.", ui_style::Tone::Success);
        world.core.showNotice("The server said no.", ui_style::Tone::Danger);
        world.desk()->setPlace(ConsoleDesk::Activity);
        UPDRAFT_COMPARE(a->rows()->rows()[0].value("text").toString(), QString("The server said no.")); // newest first
        UPDRAFT_COMPARE(a->rows()->rows()[0].value("result").toString(), QString("Problem"));
        world.look("activity-1-session");
        const int all = a->rows()->count();
        REQUIRE(QuickLook::click(w, "problemsOnly"));
        REQUIRE((a->rows()->count() > 0 && a->rows()->count() < all));
        world.type("activitySearch", "nothing like it");
        UPDRAFT_COMPARE(a->state(), int(ActivityDesk::NoMatch));
        REQUIRE(QuickLook::click(w, "emptyAction"));
        UPDRAFT_COMPARE(a->rows()->count(), all);

        REQUIRE(QuickLook::click(w, "choice1"));
        UPDRAFT_TRY(a->state() == ActivityDesk::Shown, 10000); // at least that alice signed in
        REQUIRE(QuickLook::item(w, "source"));
        REQUIRE(a->rows()->rows()[0].value("details").toString().contains("alice"));
        world.look("activity-2-record");
        world.desk()->signOut();
        UPDRAFT_TRY_COMPARE(a->rows()->count(), 0, 5000); // nothing of it stays for the next person

        for (int i = 0; i < ActivityDesk::kMaxSession + 5; ++i)
        {
            a->add("again", ui_style::Tone::Neutral);
        }

        a->setView(ActivityDesk::Session);
        UPDRAFT_COMPARE(a->rows()->count(), ActivityDesk::kMaxSession);
    }

    void theOverviewLeadsToTheMachines()
    {
        World world;
        world.enter("alice");
        QQuickWindow* w = world.w();
        UPDRAFT_TRY_COMPARE(world.desk()->overview()->total(), 3, 5000);
        world.lastSeenDaysAgo(kSilent, 30);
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
        REQUIRE(QuickLook::click(w, "online"));
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Machines));
        UPDRAFT_COMPARE(world.machines()->list()->count(), 2);
        REQUIRE(QuickLook::item(w, "chip-status")); // it says that it is filtered

        world.desk()->setPlace(ConsoleDesk::Overview);
        REQUIRE(QuickLook::click(w, "needing"));
        UPDRAFT_COMPARE(world.machines()->list()->count(), 1);
        // A machine opened from the list of those is shown although a filter hides it.
        world.machines()->setSearch("Build");
        UPDRAFT_COMPARE(world.machines()->list()->count(), 0);
        REQUIRE(QuickLook::item(w, "noMatch"));
        world.look("console-3-no-match");
        world.desk()->openMachine(kSilent);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ kSilent });
        UPDRAFT_COMPARE(world.machines()->search(), QString());
    }

    void severalAreChosenAndStayChosen()
    {
        World world;
        world.enter("oscar");
        QQuickWindow* w = world.w();
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.look("console-4-machines");
        world.clickRow(kLow);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ kLow });
        UPDRAFT_COMPARE(QuickLook::text(w, "machineName"), QString("Build Mac"));
        UPDRAFT_TRY(world.machines()->detail()->known(), 5000);
        world.look("console-5-machine");
        world.clickRow(kSilent, Qt::ShiftModifier);
        UPDRAFT_COMPARE(world.machines()->chosen(), 3);
        world.clickRow(kRoomy, Qt::ControlModifier);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), (QStringList{ kLow, kSilent }));
        UPDRAFT_COMPARE(world.machines()->detail()->machine(), QString()); // nobody's details with two
        REQUIRE(!QuickLook::item(w, "terminal"));
        REQUIRE(!QuickLook::item(w, "tabs"));
        world.look("console-6-several");

        // a refresh changes what is shown, not what is chosen, nor where the keyboard is
        QQuickItem* list = QuickLook::item(w, "machines");
        REQUIRE(list->hasActiveFocus());
        world.report(kRoomy, "Front desk", R"({"disk.free_gb":2})");
        world.client.refresh();
        UPDRAFT_TRY(world.client.updated().isValid(), 5000);
        test::Wait::wait(300);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), (QStringList{ kLow, kSilent }));
        REQUIRE(list->hasActiveFocus());

        // what a filter hides is no longer chosen
        world.machines()->setSearch("Lobby");
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ kSilent });
        world.machines()->clearFilters();
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ kSilent });
    }

    // With a machine open beside the list, a message covers neither.
    void aMessageCoversNoRow()
    {
        World world;
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(kLow);
        const double before = QuickLook::item(world.w(), "search")->mapToScene(QPointF()).y();
        world.core.showNotice("Something happened.", ui_style::Tone::Success);
        QuickLook::settle();
        const QQuickItem *said = QuickLook::item(world.w(), "message"), *search = QuickLook::item(world.w(), "search"),
                         *name = QuickLook::item(world.w(), "machineName");
        REQUIRE((said && search && name && said->height() > 0));
        const double over = said->mapToScene(QPointF()).y();
        REQUIRE((search->mapToScene(QPointF()).y() == before &&
                 over > name->mapToScene(QPointF()).y())); // nothing moved under the pointer
        const QQuickItem* list = QuickLook::item(world.w(), "machines");
        REQUIRE((list && list->mapToScene(QPointF(0, list->height())).y() <= over));
    }

    void goodNewsGoesAndBadNewsStays()
    {
        World world;
        world.enter("oscar");
        auto* timer = world.desk()->findChild<QTimer*>("goodNews");
        world.core.showNotice("Something happened.", ui_style::Tone::Success);
        REQUIRE((timer && timer->isActive() && timer->interval() >= 10000)); // long enough to read
        world.core.showNotice("The server said no.", ui_style::Tone::Danger);
        REQUIRE(!timer->isActive());
        world.core.showNotice("Something happened.", ui_style::Tone::Success);
        timer->start(1);
        UPDRAFT_TRY(world.desk()->message().isEmpty(), 5000);
    }

    void aNewFleetSaysWhatToDoFirst()
    {
        World world(false);
        world.enter("oscar", 0);
        UPDRAFT_TRY(QuickLook::item(world.w(), "step-machine"), 5000);
        UPDRAFT_COMPARE(world.desk()->firstSteps().size(), qsizetype(3));
        QuickLook::snapBoth(world.w(), "first-steps");
        REQUIRE(QuickLook::click(world.w(), "step-keys"));
        REQUIRE((world.desk()->place() == ConsoleDesk::Settings && world.desk()->settings()->chosen() == u"keys"));
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        REQUIRE(QuickLook::click(world.w(), "emptyAction"));
        UPDRAFT_COMPARE(world.desk()->machinesView(), int(ConsoleDesk::JoiningMachines));
        world.report(kLow, "Build Mac", "{}");
        world.client.refresh();
        UPDRAFT_TRY(world.desk()->firstSteps().isEmpty(), 5000);
    }

    void theKeyboardAlone()
    {
        World world;
        world.enter("oscar");
        QQuickWindow* w = world.w();
        QTest::keyClick(w, Qt::Key_2, Qt::ControlModifier);
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Machines));
        QTest::keyClick(w, Qt::Key_F, Qt::ControlModifier);
        REQUIRE(QuickLook::item(w, "search")->hasActiveFocus());
        QTest::keyClick(w, Qt::Key_Down); // from the search into the list
        QTest::keyClick(w, Qt::Key_Down);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ kLow });
        QTest::keyClick(w, Qt::Key_Down, Qt::ShiftModifier);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), (QStringList{ kLow, kRoomy }));
        QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier);
        UPDRAFT_COMPARE(world.machines()->chosen(), 3);
        QTest::keyClick(w, Qt::Key_Escape);
        UPDRAFT_COMPARE(world.machines()->chosen(), 0);
        world.machines()->sortBy(MachinesDesk::Name);
        QTest::keyClick(w, Qt::Key_Home);
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ kSilent }); // downwards now: Lobby first
    }

    // ⌘F goes to the search of the page, tabs and headings work with the arrows and Return.
    void theKeyboardStaysOnThePage()
    {
        World world;
        world.enter("alice");
        QQuickWindow* w = world.w();
        const auto finds = [&](int place, const char* field)
        {
            world.desk()->setPlace(place);
            QuickLook::settle();
            test::Wait::wait(60);
            QTest::keyClick(w, Qt::Key_F, Qt::ControlModifier);
            const QQuickItem* f = QuickLook::item(w, field);
            return f && f->hasActiveFocus() && world.desk()->place() == place;
        };

        CHECK(finds(ConsoleDesk::Activity, "activitySearch"));
        CHECK(finds(ConsoleDesk::Accounts, "accountSearch"));
        world.desk()->software()->setView(SoftwareDesk::Assigned);
        CHECK(finds(ConsoleDesk::Software, "assignedSearch"));
        world.desk()->setPlace(
            ConsoleDesk::Rollouts); // nothing to search there yet: the machines, as from everywhere else
        QTest::keyClick(w, Qt::Key_F, Qt::ControlModifier);
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Machines));
        REQUIRE(QuickLook::item(w, "search")->hasActiveFocus());

        world.desk()->setPlace(ConsoleDesk::Rollouts);
        QuickLook::settle();
        QuickLook::item(w, "choice0")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(w, Qt::Key_Right);
        UPDRAFT_COMPARE(world.desk()->rollouts()->view(), int(RolloutsDesk::Commands));
        REQUIRE(QuickLook::item(w, "choice1")->hasActiveFocus());
        QTest::keyClick(w, Qt::Key_Left);
        QTest::keyClick(w, Qt::Key_Left); // there is none before the first
        UPDRAFT_COMPARE(world.desk()->rollouts()->view(), int(RolloutsDesk::Staged));
        world.desk()->rollouts()->setView(RolloutsDesk::Waiting);
        QTest::keyClick(w, Qt::Key_Return);
        UPDRAFT_COMPARE(world.desk()->rollouts()->view(), int(RolloutsDesk::Staged));

        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        const QString compliance = "sort" + QString::number(MachinesDesk::Compliance);
        UPDRAFT_TRY(QuickLook::item(w, compliance), 5000);
        QuickLook::item(w, compliance)->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(w, Qt::Key_Return);
        UPDRAFT_COMPARE(world.machines()->sortColumn(), int(MachinesDesk::Compliance));
    }

    // What the pointer is on: when a machine was last seen, and the whole of a name that is cut off.
    void whatIsCutOffIsSaidInFull()
    {
        World world;
        const std::string longName = "The computer behind the second door in the old cellar";
        world.report(kLow, longName, "{}");
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        UPDRAFT_TRY(QuickLook::item(world.w(), "tick-" + kLow), 5000);
        test::Wait::wait(60);
        const auto over = [&](const QString& heading)
        {
            const QQuickItem *head = QuickLook::item(world.w(), heading),
                             *tick = QuickLook::item(world.w(), "tick-" + kLow);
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
        World world;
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
        world.machines()->list()->choose(kLow);
        world.look("console-7-condition");
        world.report(kSilent, "Lobby",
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

    void aViewerSeesWhatIsOffAndWhy()
    {
        World world;
        world.enter("vera");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(kLow);

        for (const char* button : { "send", "runScript", "terminal", "manage" })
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
        World world;
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(kLow);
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
        world.machines()->list()->choose(kLow);
        UPDRAFT_COMPARE(world.machines()->detail()->note(), QString("Under the stairs"));
    }

    void onlyWhatIsGoneIsForgotten()
    {
        World world;
        world.enter("alice");
        world.desk()->setPlace(ConsoleDesk::Machines);
        world.lastSeenDaysAgo(kLow, 60);
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(world.desk()->overview()->online(), 2, 10000);
        world.machines()->list()->chooseAll();
        REQUIRE(!world.machines()->whyNotForget().isEmpty()); // two are online
        world.machines()->askToForget();
        REQUIRE(!QuickLook::item(world.w(), "yes"));
        world.machines()->list()->choose(kLow);
        UPDRAFT_COMPARE(world.machines()->whyNotForget(), QString());
        world.machines()->askToForget();
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        world.look("console-12-forget");
        world.machines()->list()->choose(kRoomy); // what was asked about counts, not what is chosen by then
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(world.machines()->total(), 2, 10000);
        UPDRAFT_COMPARE(world.machines()->list()->rowOf(kLow), -1);

        // two at once, and one came back meanwhile: the notice says what became of each
        QStringList said;
        QObject::connect(&world.core, &ConsoleCore::notice, &world.core,
                         [&](const QString& text)
                         {
                             said << text;
                         });

        for (const QString& id : { kRoomy, kSilent })
        {
            world.lastSeenDaysAgo(id, 60);
        }

        world.client.refresh();
        UPDRAFT_TRY_COMPARE(world.desk()->overview()->online(), 0, 10000);
        world.machines()->list()->chooseAll();
        world.machines()->askToForget();
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        world.report(kRoomy, "Front desk", R"({"disk.free_gb":400})");
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY(!said.isEmpty() &&
                        said.last().startsWith("Forgot 1 of 2. Front desk: Only a machine that is offline"),
                    10000);
        UPDRAFT_TRY_COMPARE(world.machines()->total(), 1, 10000);
    }

    void whatAComputerIsIsShownAndFound()
    {
        World world;
        world.raw(
            R"({"type":"state","machine":")" + kLow.toStdString() +
            R"(","platform":"macos-arm64","agent":"1.2.0","label":"Build Mac","products":[],"computer":{"name":"build.local","maker":"Apple",)"
            R"("model":"Mac mini","serial":"C02XY1234","system":"macOS 27.2","user":"kim","addresses":["192.0.2.7"],"macs":["aa:bb:cc:dd:ee:ff"]}})");
        world.raw(
            R"({"type":"disks","machine":")" + kLow.toStdString() +
            R"(","report":{"volumes":[{"name":"system","shown":"/","total_gb":100,"used_gb":40},{"name":"archive","shown":"/Volumes/Archive","total_gb":4000,"used_gb":3900}],)"
            R"("disks":[{"name":"disk0","model":"APPLE SSD","size_gb":931,"health":"good"},{"name":"disk4","model":"Old disk","size_gb":4000,"health":"failing"},{"name":"sdb","size_gb":10,"health":"unknown","reason":"no-tool"}]}})");
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(kLow);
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
        UPDRAFT_TRY(!QuickLook::item(world.w(), "tick-" + kRoomy), 5000);
        REQUIRE(QuickLook::item(world.w(), "tick-" + kLow));
        world.machines()->setSearch({});
        UPDRAFT_TRY(QuickLook::item(world.w(), "tick-" + kRoomy), 5000);
        world.clickRow(kRoomy);
        UPDRAFT_TRY((one->known() && !one->described()), 10000); // says nothing of the kind: the page says so
    }

    void whatChangedIsOnTheHistoryTab()
    {
        World world;
        const std::string id = kLow.toStdString();
        const auto state = [&](const std::string& agent, const std::string& products)
        {
            world.raw(R"({"type":"state","machine":")" + id + R"(","platform":"macos-arm64","agent":")" + agent +
                      R"(","label":"Build Mac","products":[)" + products + "]}");
        };

        state("1.2.0", R"({"product":"acme-app","installed":"2.0.0"})");
        world.enter("vera");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(kLow);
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
        world.clickRow(kRoomy);
        UPDRAFT_COMPARE(one->tab(), int(MachineDetail::History));
        UPDRAFT_TRY_COMPARE(one->history()->note(), QString("No change yet."), 10000);
    }

    void localAccountsAreLockedAfterAQuestion()
    {
        World world;
        const std::string id = kLow.toStdString();
        world.report(kLow, "Build Mac", "{}");
        world.raw(
            R"({"type":"accounts","machine":")" + id +
            R"(","report":{"accounts":[{"name":"anna","enabled":"yes","admin":"yes","last":"2026-12-01T10:00:00Z"},{"name":"bob","enabled":"yes","admin":"no","last":"never"},)"
            R"({"name":"carl","enabled":"no","admin":"unknown"},{"name":"root","enabled":"no","admin":"yes","fixed":"system"}]}})");
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(kLow);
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
        world.clickRow(kRoomy);
        UPDRAFT_TRY_COMPARE(one->tab(), int(MachineDetail::Summary), 10000);
        REQUIRE(!one->accounts()->told());
    }

    void installsAndVirtualMachines()
    {
        World world;
        const auto id = kLow.toStdString();
        world.report(
            kLow, "Build Mac",
            R"({"vms.count":2,"vm.lab01":"started","vm.lab02":"suspended","vms.networks":"lab office","vms.templates":"base","vms.on.fusion":"lab01 lab02","vmsnaps.lab01":"1","vmsnap.lab01.clean":"2026-12-01T10:00:00Z 100 without"})");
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
        world.clickRow(kLow);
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

        REQUIRE(!act(fleet::VmEntry::Op::Stop)->isEnabled()); // none is ticked
        REQUIRE(QuickLook::click(world.w(), "vm-lab01"));
        UPDRAFT_COMPARE(one->vms()->one(), QString("lab01"));
        REQUIRE(QuickLook::item(world.w(), "snapshot-clean"));
        world.look("console-14-vms");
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
        UPDRAFT_COMPARE(act(fleet::VmEntry::Op::Stop)->property("text").toString(), QString("Stop 1 of 2…"));
        REQUIRE(!QuickLook::item(world.w(), "newSnapshot"));
        REQUIRE(!QuickLook::enabled(world.w(), "copyVm")); // one at a time

        // another machine starts empty, and without that tab
        world.clickRow(kRoomy);
        UPDRAFT_COMPARE(one->tab(), int(MachineDetail::Summary));
        UPDRAFT_COMPARE(one->vms()->rows()->count(), 0);
        REQUIRE(one->vms()->one().isEmpty());
    }

    void sendingStartsWithTheMachinesChosen()
    {
        World world;
        world.enter("oscar");
        QQuickWindow* w = world.w();
        world.desk()->setPlace(ConsoleDesk::Machines);
        QuickLook::settle();
        world.clickRow(kLow);
        world.clickRow(kRoomy, Qt::ControlModifier);
        REQUIRE(QuickLook::click(w, "send"));
        UPDRAFT_TRY(QuickLook::item(w, "action"), 5000);
        SendDesk* send = world.desk()->sending();
        UPDRAFT_COMPARE(send->target()->ticked(), 2);
        REQUIRE(!QuickLook::enabled(w, "yes")); // and it says why
        UPDRAFT_COMPARE(QuickLook::text(w, "why"), send->whyNot());
        world.look("send-1-what");
        send->setAction("check-now");
        QuickLook::settle();
        REQUIRE(QuickLook::click(w, "yes")); // whom it is for is known, so the review comes next
        UPDRAFT_COMPARE(send->step(), int(SendDesk::Review));
        REQUIRE(QuickLook::text(w, "forWhom").contains("Build Mac"));
        REQUIRE(!QuickLook::enabled(w, "yes")); // no key yet
        world.look("send-2-review");
        REQUIRE(QuickLook::click(w, "choice1"));
        UPDRAFT_COMPARE(send->step(), int(SendDesk::For));
        world.type("machineSearch", "lobby");
        REQUIRE(QuickLook::item(w, "pick-" + kSilent));
        UPDRAFT_TRY(!QuickLook::item(w, "pick-" + kLow), 5000);
        UPDRAFT_COMPARE(QuickLook::text(w, "tickedCount"), QString("2 of 3")); // those hidden stay ticked, and count
        REQUIRE(QuickLook::click(w, "pick-" + kSilent));
        UPDRAFT_COMPARE(send->target()->ticked(), 3);
        world.look("send-3-for");
        QTest::keyClick(w, Qt::Key_Escape);
        UPDRAFT_TRY(!QuickLook::item(w, "steps"), 5000);
        UPDRAFT_COMPARE(world.client.commands().size(), 0);
    }

    void everyKindOfCommandHasItsFields()
    {
        World world;
        world.enter("oscar");
        QQuickWindow* w = world.w();
        world.desk()->send();
        UPDRAFT_TRY(QuickLook::item(w, "action"), 5000);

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
            REQUIRE_MESSAGE(QuickLook::item(w, field), action);
            world.look(QStringLiteral("send-%1-").arg(n++) + action);
        }
    }

    void machinesToInstallAreFilledIn()
    {
        World world;
        world.enter("oscar");
        QQuickWindow* w = world.w();
        auto* form = world.openSend("netboot")->formOf<BootProfilesForm>();
        REQUIRE(form);
        world.look("netboot-1-empty");
        world.type("hostname", "web01");
        world.type("mac", "52-54-00-AA-BB-01");
        world.type("kernel.name", "linux");
        world.type("kernel.sha256", "12ab");
        UPDRAFT_COMPARE(form->values().value("mac").toString(), QString("52:54:00:aa:bb:01"));
        UPDRAFT_COMPARE(QuickLook::text(w, "mac"), QString("52:54:00:aa:bb:01"));
        world.type("config", "d-i {{hostnme}}");
        UPDRAFT_COMPARE(form->values().value("config").toString(), QString("d-i {{hostnme}}"));
        REQUIRE(QuickLook::text(w, "answerNote").contains("{{hostnme}}"));
        REQUIRE(!QuickLook::enabled(w, "example")); // it would write over what is there
        REQUIRE(QuickLook::item(w, "whyNoExample"));
        world.look("netboot-2-wrong");
        world.type("config", " ");
        QTest::keyClick(w, Qt::Key_Backspace);
        QuickLook::settle();
        form->set("kind", "windows");
        form->set("hypervisor", "qemu");
        test::Wait::wait(60);                              // the other fields are laid out with the next frame
        QuickLook::item(w, "example")->forceActiveFocus(); // which brings it into view
        test::Wait::wait(60);
        REQUIRE(QuickLook::click(w, "example"));
        REQUIRE(QuickLook::item(w, "drivers.4.name"));
        world.look("netboot-3-windows");
        QuickLook::item(w, "placeholder")->forceActiveFocus();
        test::Wait::wait(60);
        REQUIRE(QuickLook::click(w, "placeholder"));
        world.look("netboot-3-placeholders");
        QTest::keyClick(w, Qt::Key_Down);
        QTest::keyClick(w, Qt::Key_Return);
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
        UPDRAFT_COMPARE(QuickLook::text(w, "hostname"), QString("web07"));
        REQUIRE(!QuickLook::item(w, "kernel.sha256")->property("wrong").toBool()); // what was wrong with it is gone
        QuickLook::item(w, "addRecord")->forceActiveFocus();
        world.look("netboot-4-many");
        w->resize(w->minimumSize());
        QuickLook::settle();
        world.look("netboot-5-smallest");
        QuickLook::item(w, "config")->forceActiveFocus();
        world.look("netboot-6-smallest-answer");
        QuickLook::item(w, "netbootMode")->forceActiveFocus();
        form->setClearing(true);
        QuickLook::settle();
        REQUIRE(!QuickLook::item(w, "records"));
        REQUIRE(QuickLook::enabled(w, "yes"));
        world.look("netboot-7-clear");
    }

    void virtualMachinesAreFilledIn()
    {
        World world;
        world.report(
            kLow, "Build Mac",
            R"({"vms.count":2,"vm.lab01":"started","vm.lab02":"suspended","vms.networks":"lab office","vms.templates":"base","vms.on.fusion":"lab01 lab02","vmsnaps.lab01":"1","vmsnap.lab01.clean":"2026-12-01T10:00:00Z 100 without"})");
        world.enter("oscar");
        QQuickWindow* w = world.w();
        SendDesk* send = world.openSend("vm");
        auto* form = send->formOf<VmListForm>();
        REQUIRE(form);
        world.look("vms-1-empty");
        world.type("name", "Lab07");
        UPDRAFT_COMPARE(QuickLook::text(w, "name"), QString("lab07"));
        form->set("hypervisor", "proxmox");
        form->set("spec.arch", "amd64");
        world.type("network", "lab");
        world.type("mac", "bc:24:11:00:00:07");
        UPDRAFT_COMPARE(form->values().value("mac").toString(), QString("bc:24:11:00:00:07"));
        UPDRAFT_COMPARE(send->whyNot(), QString());
        world.type("spec.cpus", "99");
        REQUIRE(!QuickLook::enabled(w, "yes"));
        world.look("vms-2-create");
        world.type("spec.cpus", "4");
        REQUIRE(QuickLook::click(w, "addRecord"));
        form->set("op", "revert");
        QuickLook::settle();
        UPDRAFT_TRY(QuickLook::item(w, "known-name"), 10000); // what the machines report
        REQUIRE(QuickLook::click(w, "known-name"));
        world.look("vms-3-known");
        QTest::keyClick(w, Qt::Key_Return);
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::text(w, "name"), QString("lab01"));
        REQUIRE(QuickLook::item(w, "known-snapshot"));
        REQUIRE(!QuickLook::item(w, "network"));
        form->set("snapshot", "clean");
        QuickLook::settle();
        REQUIRE(QuickLook::item(w, "loss"));
        world.look("vms-3-revert");
        w->resize(w->minimumSize());
        QuickLook::settle();
        form->choose(form->records()->rows()[0].value("key").toString());
        world.look("vms-4-smallest");
        w->resize(1100, 720);
        send->target()->choose({ false, {}, { kLow.toStdString() } });
        send->goTo(SendDesk::Review);
        QuickLook::settle();
        world.look("vms-5-review");
    }

    void aVirtualMachineFromAnImageOrAnother()
    {
        World world;
        world.report(
            kLow, "Build Mac",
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
        World world;
        world.report(kLow, "Build Mac", R"({"vms.count":1,"vm.lab01":"started"})");
        world.enter("oscar");
        QQuickWindow* w = world.w();
        SendDesk* send = world.openSend({});
        const auto tabTo = [w](const QString& name)
        {
            for (int i = 0; i < 60; ++i)
            {
                const QQuickItem* at = w->activeFocusItem();
                for (const QQuickItem* i = at; i; i = i->parentItem())
                {
                    if (i->objectName() == name)
                    {
                        return true; // or a row of it
                    }
                }

                QTest::keyClick(w, Qt::Key_Tab);
                QuickLook::settle();
            }

            return false;
        };

        const auto down = [w](const auto& there)
        {
            for (int i = 0; i < 40 && !there(); ++i)
            {
                QTest::keyClick(w, Qt::Key_Down);
                QuickLook::settle();
            }

            return there();
        };

        const auto write = [w](const char* text)
        {
            for (; *text; ++text)
            {
                QTest::keyClick(w, *text);
            }

            QuickLook::settle();
        };

        REQUIRE(tabTo("action"));
        REQUIRE(down(
            [&]
            {
                return send->action() == "vm";
            }));
        auto* form = send->formOf<VmListForm>();
        REQUIRE(tabTo("op"));
        REQUIRE(down(
            [&]
            {
                return form->values().value("op") == "stop";
            }));
        REQUIRE(tabTo("name"));
        write("lab01");
        UPDRAFT_COMPARE(form->values().value("name").toString(), QString("lab01"));
        REQUIRE(tabTo("addRecord")); // and round again
        QTest::keyClick(w, Qt::Key_Space);
        UPDRAFT_COMPARE(form->records()->count(), 2);
        REQUIRE(tabTo("records"));
        QTest::keyClick(w, Qt::Key_Up);
        UPDRAFT_COMPARE(form->values().value("name").toString(), QString("lab01"));
        QTest::keyClick(w, Qt::Key_Down);
        UPDRAFT_COMPARE(form->values().value("name").toString(), QString());
        REQUIRE(tabTo("removeRecord"));
        QTest::keyClick(w, Qt::Key_Space);
        UPDRAFT_COMPARE(form->records()->count(), 1);
        REQUIRE(tabTo("yes"));
        QTest::keyClick(w, Qt::Key_Space);
        QuickLook::settle();
        UPDRAFT_COMPARE(send->step(), int(SendDesk::For));
        REQUIRE(tabTo("targetKind"));
        QTest::keyClick(w, Qt::Key_Space);
        REQUIRE(tabTo("machineTicks"));
        REQUIRE(down(
            [&]
            {
                return QuickLook::item(w, "machineTicks")->property("currentIndex").toInt() == 0;
            }));
        QTest::keyClick(w, Qt::Key_Space);
        UPDRAFT_COMPARE(send->target()->ticked(), 1);
        REQUIRE(tabTo("yes"));
        QTest::keyClick(w, Qt::Key_Space);
        QuickLook::settle();
        UPDRAFT_COMPARE(send->step(), int(SendDesk::Review));
        UPDRAFT_COMPARE(send->sentence(), QString("Stop: lab01"));
    }

    void anEndedSessionAsksAgain()
    {
        World world;
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        world.machines()->list()->choose(kLow);
        FleetTray tray;
        QStringList went;
        tray.serve(&world.core,
                   [&](const QString& where)
                   {
                       went << where;
                   });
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
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ kLow });
    }

    void aSmallWindowCutsNothingOff()
    {
        World world;
        world.enter("alice");
        world.w()->resize(world.w()->minimumSize());
        test::Wait::wait(100);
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
        world.clickRow(kLow);
        UPDRAFT_TRY(world.machines()->detail()->known(), 5000);
        world.look("console-17-smallest-machine");

        for (const char* name :
             { "send", "runScript", "terminal", "results", "more", "search", "filters", "export", "closeDetail" })
        {
            const QQuickItem* i = QuickLook::item(world.w(), name);
            REQUIRE_MESSAGE(i, name);
            const QRectF at = i->mapRectToScene(QRectF(0, 0, i->width(), i->height()));
            REQUIRE_MESSAGE((at.width() > 20 && QRectF(QPointF(), world.w()->size()).contains(at)), name);
        }
    }

    void whatWasSeenStaysWhenTheServerIsGone()
    {
        World world;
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
        World world;
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Machines);
        world.machines()->find("disk.free < 10 GB", true);
        UPDRAFT_TRY_COMPARE(world.machines()->list()->count(), 1, 10000);
        world.machines()->list()->choose(kLow);
        MachineDetail* d = world.machines()->detail();
        UPDRAFT_TRY(d->known(), 10000);
        UPDRAFT_COMPARE(d->stale(), QString());
        world.s.stop();
        world.machines()->again();
        d->ask();
        UPDRAFT_TRY((world.machines()->stale() && !d->stale().isEmpty()), 10000);
        REQUIRE(world.machines()->found().startsWith("Not updated since "));
        REQUIRE(d->stale().startsWith("Not updated since "));
        UPDRAFT_COMPARE(world.machines()->list()->chosen(), QStringList{ kLow });
        REQUIRE(QuickLook::enabled(world.w(), "staleRetry"));
        world.look("console-21-old");
        world.machines()->clearFilters();
        REQUIRE(!world.machines()->stale());
        world.machines()->list()->choose(kRoomy);
        UPDRAFT_TRY_COMPARE(d->stale(), QString("The details can't be loaded"), 10000);
        world.machines()->find("disk.free < 20 GB", true); // never answered: nothing is listed
        UPDRAFT_TRY(world.machines()->wrong(), 10000);
        REQUIRE(!world.machines()->stale());
        UPDRAFT_COMPARE(world.machines()->list()->count(), 0);
    }

    void theViewComesBack()
    {
        QTemporaryDir dir;
        QSettings kept(dir.filePath("view.ini"), QSettings::IniFormat);
        World world;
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

    // On a Mac a window that goes while it is in front still says that it is no longer active (offscreen it doesn't, so it is said here).
    void itGoesWhileItIsInFront()
    {
        World w;
        w.made->desk()->core()->scriptDesk()->open();

        for (QWindow* each : QGuiApplication::topLevelWindows())
        {
            QObject::connect(each, &QWindow::visibleChanged, each,
                             [each]
                             {
                                 emit each->activeChanged();
                             });
        }

        w.made.reset();
        CHECK(!w.made);
    }

    void whoAsksForHelpIsTakenAnsweredAndClosed()
    {
        World world;
        const auto ask = [&](const QString& machine, const char* id, const char* subject, const char* more)
        {
            world.raw(R"({"type":"help_request","machine":")" + machine.toStdString() + R"(","request":{"id":")" + id +
                      R"(","at":"2026-12-25T09:00:00Z","subject":")" + subject + R"(",)" + more + "}}");
        };

        ask(kLow, "0011223344556677", "device",
            R"("note":"The printer on floor 2 beeps.\nPaper is in.","problems":[{"at":"2026-12-25T08:00:00Z","text":"Acme: the installer ended with code 1603"}])");
        world.enter("vera");
        QQuickWindow* w = world.w();
        HelpBoard* b = world.desk()->help();
        UPDRAFT_TRY_COMPARE(b->rows()->count(), 1, 10000);
        const auto row = [&](int i, const char* what)
        {
            return b->rows()->rows()[i].value(what).toString();
        };

        const QString key = row(0, "key");
        UPDRAFT_COMPARE(row(0, "text"), QString("Build Mac: Printer or another device"));
        UPDRAFT_TRY(QuickLook::item(w, "take-" + key), 5000);
        REQUIRE((!QuickLook::enabled(w, "take-" + key) && !b->whyNot().isEmpty())); // a viewer only sees
        ask(kRoomy, "0011223344556688", "slow", R"("note":"","problems":[])");
        UPDRAFT_TRY_COMPARE(b->rows()->count(), 2, 10000); // the server says so
        world.enter("oscar");
        UPDRAFT_TRY(QuickLook::enabled(w, "take-" + key), 5000);
        world.look("overview-help");
        REQUIRE(QuickLook::click(w, "take-" + key));
        UPDRAFT_TRY(row(1, "line").startsWith("Taken by oscar"), 5000);
        b->open(key);
        UPDRAFT_TRY(QuickLook::item(w, "helpWords"), 5000);
        REQUIRE(
            (b->words().contains("\nPaper is in.") && b->problems().size() == 1 && !QuickLook::item(w, "helpTake")));
        world.look("overview-help-open");
        REQUIRE(QuickLook::click(w, "helpAnswer"));
        UPDRAFT_TRY(QuickLook::item(w, "action"), 5000);
        REQUIRE(!QuickLook::item(w, "helpWords"));
        UPDRAFT_COMPARE(world.desk()->sending()->target()->target().machines.size(), std::size_t(1));
        UPDRAFT_COMPARE(qobject_cast<MessageForm*>(world.desk()->sending()->form())->title(),
                        QString("Your request for help"));
        test::Wait::wait(80);
        world.look("overview-help-answer");
        world.desk()->sending()->close();
        b->open(key);
        UPDRAFT_TRY(QuickLook::enabled(w, "helpClose"), 5000);
        REQUIRE(QuickLook::click(w, "helpClose"));
        UPDRAFT_TRY_COMPARE(b->rows()->count(), 1, 5000);
        UPDRAFT_TRY(!QuickLook::item(w, "helpWords"), 5000);
        b->open(row(0, "key"));
        REQUIRE(b->words() == "No note.");
        b->answer(); // answering says that one has it
        UPDRAFT_TRY(row(0, "line").startsWith("Taken by oscar"), 5000);
    }

    // Who is an administrator for a time, until when and by whom; making one asks for how long first.
    void administratorsForATime()
    {
        World world;
        const std::string id = kLow.toStdString();
        const std::string now = base::Time::toIso(base::Time::now()),
                          later = base::Time::toIso(base::Time::now() + std::chrono::minutes(50));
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
        world.clickRow(kLow);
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
        world.raw(R"({"type":"admin_terms","machine":")" + kRoomy.toStdString() +
                  R"(","terms":[{"id":"0011223344556688","account":"zoe","since":")" + now + R"(","until":")" + now +
                  R"(","minutes":60,"how":"command","by":"Alex","state":"kept","trouble":"failed"}]})");
        world.clickRow(kRoomy);
        UPDRAFT_TRY(one->accounts()->rows()->count() == 1, 10000);
        REQUIRE((one->accounts()->told() && line(0).startsWith("Administrator rights not taken back") &&
                 !one->accounts()->note().isEmpty()));
        UPDRAFT_COMPARE(one->accounts()->rows()->rows()[0]["tone"].toInt(), int(ui_style::Tone::Danger));
    }

    // Somebody at a computer asks to be its administrator: the form is filled in, and the time can be changed.
    void whoAsksForRightsIsAllowed()
    {
        World world;
        world.raw(
            R"({"type":"help_request","machine":")" + kLow.toStdString() +
            R"(","request":{"id":"0011223344556677","at":"2026-12-25T09:00:00Z","subject":"rights","note":"Installing the label printer","problems":[],"rights":{"account":"bob","minutes":120}}})");
        world.enter("oscar");
        HelpBoard* b = world.desk()->help();
        UPDRAFT_TRY_COMPARE(b->rows()->count(), 1, 10000);
        UPDRAFT_COMPARE(b->rows()->rows()[0]["text"].toString(),
                        QString("Build Mac: bob wants to be administrator for 2 hours"));
        b->open(b->rows()->rows()[0]["key"].toString());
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
                        std::vector<std::string>{ kLow.toStdString() });
        world.look("overview-help-allow");
        form->howLong()->set(30);
        UPDRAFT_COMPARE(form->sentence(), QString("Make bob an administrator for 30 minutes"));
        UPDRAFT_TRY(b->rows()->rows()[0]["line"].toString().startsWith("Taken by oscar"), 5000);
    }
};

UPDRAFT_CASE(TstFleetWindow, signingInAndOut)
UPDRAFT_CASE(TstFleetWindow, itGoesWhileItIsInFront)
UPDRAFT_CASE(TstFleetWindow, aViewerLooksAtRolloutsOnly)
UPDRAFT_CASE(TstFleetWindow, openAlertsAreSeenAndSilenced)
UPDRAFT_CASE(TstFleetWindow, theServerIsToldWhomToTell)
UPDRAFT_CASE(TstFleetWindow, whatHappenedHereAndOnTheServer)
UPDRAFT_CASE(TstFleetWindow, theOverviewLeadsToTheMachines)
UPDRAFT_CASE(TstFleetWindow, severalAreChosenAndStayChosen)
UPDRAFT_CASE(TstFleetWindow, aMessageCoversNoRow)
UPDRAFT_CASE(TstFleetWindow, goodNewsGoesAndBadNewsStays)
UPDRAFT_CASE(TstFleetWindow, aNewFleetSaysWhatToDoFirst)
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
