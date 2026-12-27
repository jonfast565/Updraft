// "Set up a fleet" in the console's window, with the real server program: from nothing to a signed-in admin. The keys
// are only in this process and its scratch folder. UPDRAFT_SCREENSHOTS=<dir> saves the pages in light and dark mode.
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "ServerProcess.h"
#include "ThisComputer.h"
#include "updraft/base/TextCodec.h"
#include "updraft/base/Totp.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/fleet_ui/NewFleetDesk.h"

#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;
using fleet_setup::NewFleet;
using test::QuickLook;

namespace
{

const QString kPassword = QStringLiteral("a few good words");

struct World
{
    test::ThisComputer here; // works for no fleet yet
    QTemporaryDir dir;
    std::shared_ptr<test::LastingStore> store = std::make_shared<test::LastingStore>();
    std::shared_ptr<test::ServerProcess> server = std::make_shared<test::ServerProcess>();
    secret_store::MemoryStore sessions;
    QtFleetClient client;
    ConsoleCore core{ &client };
    std::unique_ptr<FleetWindow> made;
    QString picked; // what the file dialog answers
    int port = test::ServerProcess::freePort();

    World()
    {
        keys::KeyRing::use(std::make_unique<keys::KeyRing>(store, std::string()));
        core.session()->setStore(&sessions);
        core.session()->setBrowser(
            [](const QUrl&)
            {
                return false;
            });
        made = std::make_unique<FleetWindow>(&core);
        desk()->setMake(
            [this]
            {
                return std::make_unique<NewFleet>(
                    NewFleet::Place
                    {
                        FLEET_SERVER_EXE,
                        folder(),
                        server,
                        base::PasswordHash::cheapest(),
                        port
                    },
                    keys::KeyRing::shared(), keys::KnownFleet::shared());
            });
        desk()->setPick(
            [this](const QString&, bool)
            {
                return picked;
            });
        made->show();
        UPDRAFT_TRY(w()->isActive(), 5000);
    }

    std::string folder() const { return dir.filePath("fleet").toStdString(); }

    QQuickWindow* w() const { return made->window(); }

    NewFleetDesk* desk() const { return made->desk()->newFleet(); }

    MyAccountDesk* me() const { return made->desk()->me(); }

    QQuickItem* item(const char* name) const { return QuickLook::item(w(), name); }

    void click(const char* name) const
    {
        UPDRAFT_TRY_MESSAGE(QuickLook::enabled(w(), name), name, 5000);
        test::Wait::wait(60);
        REQUIRE_MESSAGE(QuickLook::click(w(), name), name);
    }

    void type(const char* field, const QString& text) const
    {
        UPDRAFT_TRY_MESSAGE(item(field), field, 5000);
        test::Wait::wait(60);
        item(field)->forceActiveFocus();
        QTest::keyClick(w(), Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(w(), Qt::Key_Backspace);

        for (const QChar c : text)
        {
            QTest::keyClick(w(), c.toLatin1());
        }

        QuickLook::settle();
    }

    void look(const char* name) const
    {
        test::Wait::wait(60);
        UPDRAFT_COMPARE(QuickLook::unnamed(w()), QString());
        QuickLook::snapBoth(w(), name);
    }

    void fillIn() const
    {
        type("fleetNameField", "Example Ltd");
        type("newUser", "alex");
        type("newPerson", "Alex from IT");
        type("firstPassword", kPassword);
        type("firstPasswordAgain", kPassword);
    }

    void secondFactor() const
    {
        UPDRAFT_TRY(me()->step() == MyAccountDesk::Factor && item("myPassword"), 5000);
        type("myPassword", kPassword);
        click("yes");
        UPDRAFT_TRY(me()->step() == MyAccountDesk::FactorKey, 10000);
        const std::string secret = base::Base32::decode(me()->key().toStdString()).value();
        type("myCode",
             QString::fromStdString(base::Totp::code(
                 secret,
                 base::Totp::stepAt(
                     std::chrono::duration_cast<std::chrono::seconds>(base::Time::now().time_since_epoch()).count()))));
        click("yes");
        UPDRAFT_TRY(item("recoveryCodes"), 10000);
        click("keptCodes");
        click("goOn");
        UPDRAFT_TRY(item("whoIAm"), 5000);
        click("putAway"); // closes My account
    }
};

struct TstNewFleetQuick
{
    void fromNothingToAFleet()
    {
        World world;
        UPDRAFT_TRY(world.item("emptySecond"), 5000);
        world.look("new-fleet-0-signed-out");
        world.click("emptySecond");
        UPDRAFT_TRY(world.item("newFleetSheet") || world.item("fleetNameField"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.type("newUser", "fleet-server");
        UPDRAFT_COMPARE(world.desk()->userProblem(), QString("The server has that name."));
        world.fillIn();
        world.look("new-fleet-1-form");
        world.click("yes");

        UPDRAFT_TRY(world.item("copyRoot"), 30000);
        world.look("new-fleet-2-ready");
        REQUIRE((world.client.connected() && world.made->desk()->admin()));
        UPDRAFT_COMPARE(world.desk()->address(), QString("http://127.0.0.1:%1").arg(world.port));
        REQUIRE((keys::KeyRing::shared().approver() && keys::KnownFleet::shared().root()));
        world.picked = world.dir.filePath("root.key");
        world.click("copyRoot");
        UPDRAFT_COMPARE(world.desk()->copyProblem(), QString());
        REQUIRE(base::Fs::existsAny(world.picked.toStdString()));
        world.look("new-fleet-3-copied");
        world.click("addFactor"); // recommended, and back here afterwards
        world.secondFactor();
        UPDRAFT_TRY(world.item("copyRoot") && !world.item("addFactor"), 10000);
        REQUIRE(world.item("copyRoot"));
        world.click("firstMachine");
        UPDRAFT_TRY(!world.item("copyRoot"), 5000);
        world.look("new-fleet-4-first-machine");
    }

    void whatFailsLeavesNothingAndSaysWhy()
    {
        World world;
        world.server->refuses = "launchd did not take it.";
        world.click("emptySecond");
        world.fillIn();
        world.click("yes");
        UPDRAFT_TRY_COMPARE(world.desk()->problem(), QString("launchd did not take it."), 30000);
        REQUIRE((world.desk()->step() == NewFleetDesk::Form && !base::Fs::existsAny(world.folder())));
        REQUIRE((!keys::KeyRing::shared().approver() && !keys::KnownFleet::shared().root()));
        world.look("new-fleet-5-failed");
        world.server->refuses.clear(); // and it can be tried again at once
        world.click("yes");
        UPDRAFT_TRY(world.item("copyRoot"), 30000);
    }

    void anotherFleetIsGivenUpKnowingly()
    {
        World world;
        test::TestFleet old;
        test::ThisComputer::know(old);
        world.desk()->setMake(
            [&world]
            {
                return std::make_unique<NewFleet>(NewFleet::Place
                {
                    FLEET_SERVER_EXE,
                    world.folder(),
                    world.server,
                    base::PasswordHash::cheapest(),
                    world.port
                },
                                                  keys::KeyRing::shared(), keys::KnownFleet::shared());
            });
        world.click("emptySecond");
        world.fillIn();
        REQUIRE((world.item("replacesWarning") && !QuickLook::enabled(world.w(), "yes")));
        world.look("new-fleet-6-replaces");
        world.click("replaceIt");
        REQUIRE(QuickLook::enabled(world.w(), "yes"));
        world.click("openToOthers"); // then it takes an address and a certificate
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.type("newHostField", "https://fleet.example.com");
        REQUIRE(!world.desk()->hostProblem().isEmpty());
        world.look("new-fleet-7-others");
    }
};

}

UPDRAFT_CASE(TstNewFleetQuick, fromNothingToAFleet)
UPDRAFT_CASE(TstNewFleetQuick, whatFailsLeavesNothingAndSaysWhy)
UPDRAFT_CASE(TstNewFleetQuick, anotherFleetIsGivenUpKnowingly)
