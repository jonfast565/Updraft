// The Settings page of the Qt Quick console: the fleet this computer works for, the saved keys, where policies are
// published, and notifications; signed out and against a real in-process fleet server. UPDRAFT_SCREENSHOTS=<dir> saves
// the views in light and dark mode.
#include "../support/QuickLook.h"
#include "Answers.h"
#include "Computer.h"
#include "SettingsQuickWorld.h"
#include "support/FakeGitHub.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/Test.h"
#include "support/ThisComputer.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/FleetEvents.h"
#include "updraft/console_core/Publishing.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/session_ui/DesktopDesk.h"

#include <QDir>
#include <QMetaProperty>
#include <QSettings>
#include <QTemporaryDir>
#include <QVariant>

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Crypto;
using keys::KeyRing;
using keys::KnownFleet;
using test::QuickLook;

namespace
{

const QStringList kSections{ "server", "publishing", "alerts", "screens", "notifications", "colors" };

// Every text a desk hands to the window.
QString everyText(const QObject* desk)
{
    QString out;

    for (int i = 0; i < desk->metaObject()->propertyCount(); ++i)
    {
        const QVariant content = desk->metaObject()->property(i).read(desk);

        out += content.toString() + u'\n' + content.toStringList().join(u'\n') + u'\n';

        const auto* rows = qobject_cast<RowsModel*>(content.value<QObject*>());

        if (!rows)
        {
            continue;
        }

        for (const QVariantMap& row : rows->rows())
        {
            for (const QVariant& one : row)
            {
                out += one.toString() + u'\n';
            }
        }
    }

    return out;
}

}

class TstSettingsQuick : public QObject
{
public:
    // Nobody is signed in and there is no server: all of the page is there all the same.
    void itWorksSignedOut()
    {
        SettingsQuickWorld world;

        REQUIRE((QuickLook::item(world.w(), "sections") && !QuickLook::item(world.w(), "elsewhere")));
        UPDRAFT_COMPARE(world.desk()->sections()->count(), int(kSections.size()));
        UPDRAFT_COMPARE(world.desk()->address(), QString("None yet"));
        UPDRAFT_COMPARE(world.desk()->sections()->rows()[0].value("line").toString(), QString("Not connected"));

        for (const QString& s : kSections)
        {
            world.open(s);
            world.look("settings-out-" + s);
        }

        world.open("server");
        REQUIRE(QuickLook::click(world.w(), "settingsSignIn"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "password"), 5000);
        QTest::keyClick(world.w(), Qt::Key_Escape);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "password"), 5000);
        world.made->desk()->setPlace(ConsoleDesk::Overview);
        world.made->handleAction("page:settings");
        UPDRAFT_COMPARE(world.made->desk()->place(), int(ConsoleDesk::Settings));
    }

    void theServerSaysHowItIs()
    {
        SettingsQuickWorld world;

        world.connect();
        UPDRAFT_COMPARE(world.desk()->address(), world.client.server().toString());
        UPDRAFT_TRY_COMPARE(world.desk()->sections()->rows()[0].value("line").toString(), QString("127.0.0.1"), 5000);
        UPDRAFT_COMPARE(QuickLook::item(world.w(), "serverConnection")->property("value").toString(),
                        QString("Connected"));
        world.look("settings-server");
        world.server.reset();
        world.client.refresh();
        UPDRAFT_TRY(QuickLook::item(world.w(), "serverProblem"), 10000);
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "serverProblem"), world.client.problem());
        UPDRAFT_COMPARE(world.desk()->sections()->rows()[0].value("line").toString(), QString("Can't be reached"));
        world.look("settings-server-gone");
    }

    // The root is chosen by a person, and only what it signed counts, wherever it comes from.
    void theFleetIsChosenOnce()
    {
        SettingsQuickWorld world;

        world.connect();
        world.openKey("main");

        FleetDesk* desk = world.keys()->fleet();

        REQUIRE((desk->words().startsWith("No root certificate") && !desk->known() && desk->accounts()->count() == 0));
        world.look("settings-fleet-none");

        const auto pick = [&]
        {
            return world.key("not-a-certificate.pem", world.alex.pair.secretKey);
        };

        desk->setPick(pick);
        REQUIRE(QuickLook::click(world.w(), "chooseRoot"));
        REQUIRE((QuickLook::item(world.w(), "rootProblem") && !KnownFleet::shared().root()));

        const auto pickNothing = []
        {
            return QString();
        };

        desk->setPick(pickNothing); // cancelled
        REQUIRE(QuickLook::click(world.w(), "chooseRoot"));
        REQUIRE(!KnownFleet::shared().root());

        const auto pickRoot = [&]
        {
            return world.root("root.pem", world.fleet);
        };

        desk->setPick(pickRoot);
        REQUIRE(QuickLook::click(world.w(), "chooseRoot")); // the first one is not asked about, only shown
        REQUIRE((!QuickLook::item(world.w(), "yes") && !QuickLook::item(world.w(), "rootProblem")));
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "rootPrint").remove(u' ').remove(u'\n'),
                        QString::fromStdString(KeyFingerprint::of(world.fleet.root.front().key())));
        REQUIRE(QuickLook::text(world.w(), "rootSaid").contains("Compare the fingerprint"));
        UPDRAFT_TRY_COMPARE(desk->accounts()->count(), 1, 10000);

        const QVariantMap alex = desk->accounts()->rows().first();

        UPDRAFT_COMPARE(alex.value("name").toString(), QString("Alex from IT"));
        REQUIRE(alex.value("about").toString().startsWith("Person, until "));
        UPDRAFT_COMPARE(alex.value("may").toString(), QString("every command"));
        REQUIRE((FleetDesk::commands().contains("run-script") && desk->file().startsWith("Number 1, ")));
        world.look("settings-fleet");

        // a newer one is taken over by itself; what another root signed never is
        const test::Operator sam("Sam", { "install" });

        world.fleet.enter(sam.id(), Account::Kind::Person, sam.rights(), "Sam", sam.pair);
        ++world.fleet.file.serial;
        world.publish(world.fleet);
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(desk->accounts()->count(), 2, 10000);
        UPDRAFT_COMPARE(desk->accounts()->rows()[1].value("may").toString(), QString("install"));

        test::TestFleet rival = test::Operators::fleet({ &sam });
        rival.file.serial = 9;

        REQUIRE(KnownFleet::shared().take(rival.json(), rival.sig(), &world.why) == Trust::Taken::Refused);

        // another fleet: only after a question that shows both fingerprints, with Cancel as the default
        const auto pickRival = [&]
        {
            return world.root("rival.pem", rival);
        };

        desk->setPick(pickRival);
        REQUIRE(QuickLook::click(world.w(), "chooseRoot"));
        UPDRAFT_TRY_COMPARE(world.focused(), QString("no"), 5000);

        SureDesk* sure = world.made->desk()->sure();

        UPDRAFT_COMPARE(sure->title(), QString("Change the fleet?"));
        UPDRAFT_COMPARE(sure->verb(), QString("Change"));
        REQUIRE(sure->words().startsWith(
            QString::fromUtf8("This computer stops trusting accounts of the fleet “Test fleet”.")));
        REQUIRE((sure->words().contains(FleetDesk::printed(world.fleet.root.front().key())) &&
                 sure->words().contains(FleetDesk::printed(rival.root.front().key()))));
        world.look("settings-fleet-change");
        QTest::keyClick(world.w(), Qt::Key_Return);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "no"), 5000);
        UPDRAFT_COMPARE(KnownFleet::shared().root()->der(), world.fleet.root.front().der());
        UPDRAFT_COMPARE(desk->accounts()->count(), 2);
        REQUIRE(QuickLook::click(world.w(), "chooseRoot"));
        world.answer("yes");
        UPDRAFT_COMPARE(KnownFleet::shared().root()->der(), rival.root.front().der());
        REQUIRE((desk->accounts()->count() == 0 && !world.core.fleetTrust()->trust().file()));
        REQUIRE(!KnownFleet::shared().holder(world.alex.pair.publicKey));
        UPDRAFT_TRY(QuickLook::item(world.w(), "fleetTrouble"), 10000); // the server is of the other fleet
        REQUIRE((desk->trouble().startsWith("The server's trust file is refused") && desk->words().isEmpty()));
        UPDRAFT_COMPARE(world.keys()->list()->rows()[0].value("line").toString(), QString("Something is wrong"));
        world.look("settings-fleet-refused");
    }

    void anotherRootMeanwhileIsAnotherQuestion()
    {
        Computer computer;
        QtFleetClient client;
        fleet_ui::FleetTrust trust(&client);
        FleetDesk desk(&trust, &client);
        Answers answers;

        desk.setAsk(answers.ask());

        test::TestFleet second = test::Operators::fleet({});
        test::TestFleet third = test::Operators::fleet({});

        const auto pick = [&]
        {
            return computer.root("one.pem", computer.fleet);
        };

        desk.setPick(pick);
        desk.choose();
        UPDRAFT_COMPARE(desk.words(), QString("No trust file yet. It comes from the server once you are connected."));

        const auto pickThird = [&]
        {
            return computer.root("three.pem", third);
        };

        desk.setPick(pickThird);
        desk.choose();
        UPDRAFT_COMPARE(int(answers.asked.size()), 1);
        REQUIRE(KnownFleet::shared().setRoot(second.root.front(), &computer.why)); // while the question is open
        answers.yes();
        UPDRAFT_COMPARE(int(answers.asked.size()), 2);
        REQUIRE(answers.asked[1].words.contains(FleetDesk::printed(second.root.front().key())));
        UPDRAFT_COMPARE(KnownFleet::shared().root()->der(), second.root.front().der());
        answers.yes();
        UPDRAFT_COMPARE(KnownFleet::shared().root()->der(), third.root.front().der());

        const auto pickThirdAgain = [&]
        {
            return computer.root("three.pem", third);
        };

        desk.setPick(pickThirdAgain); // the same again changes nothing, and is not asked about
        desk.choose();
        UPDRAFT_COMPARE(int(answers.asked.size()), 2);
    }

    void anEndedCertificateSaysSo()
    {
        Computer computer;
        const auto now = base::Time::now();
        test::TestFleet old = test::Operators::fleet({ &computer.alex }, {}, now - std::chrono::hours(24 * 100));

        test::ThisComputer::know(old);

        QtFleetClient client;
        fleet_ui::FleetTrust trust(&client);
        FleetDesk desk(&trust, &client);
        const QVariantMap alex = desk.accounts()->rows().first();

        REQUIRE(alex.value("about").toString().startsWith("Person, ended "));
        UPDRAFT_COMPARE(alex.value("tone").toInt(), int(ui_style::Tone::Danger));
    }

    void keysAreSavedAndRemoved()
    {
        SettingsQuickWorld world;

        test::ThisComputer::know(world.fleet);
        world.core.fleetTrust()->refresh();
        world.openKey("mine");

        SavedKeysDesk* desk = world.keys()->mine();
        const auto other = Crypto::generateKeyPair();

        const auto brief = [](const std::string& pub)
        {
            return QString::fromStdString(KeyFingerprint::shortForm(KeyFingerprint::of(pub)));
        };

        REQUIRE((QuickLook::item(world.w(), "noKeys") && QuickLook::enabled(world.w(), "addKey")));

        const auto pick = [&]
        {
            return world.key("me.key", world.alex.pair.secretKey);
        };

        desk->setPick(pick);
        REQUIRE(QuickLook::click(world.w(), "addKey")); // the first: no question, but its fingerprint
        REQUIRE((!QuickLook::item(world.w(), "yes") && desk->rows()->count() == 1));
        UPDRAFT_COMPARE(desk->rows()->rows()[0].value("name").toString(), QString("Alex from IT"));
        UPDRAFT_COMPARE(desk->rows()->rows()[0].value("whole").toString(),
                        FleetDesk::printed(world.alex.pair.publicKey));
        REQUIRE(desk->said().contains(brief(world.alex.pair.publicKey) + " approves from now on"));

        const auto pickOtherKey = [&]
        {
            return world.key("other.key", other.secretKey);
        };

        desk->setPick(pickOtherKey);
        REQUIRE(QuickLook::click(world.w(), "addKey"));
        UPDRAFT_TRY_COMPARE(world.focused(), QString("no"), 5000);

        SureDesk* sure = world.made->desk()->sure();

        UPDRAFT_COMPARE(sure->title(), QString("Replace the key?"));
        REQUIRE(sure->words().startsWith("Machines refuse what the new key approves until it has a certificate."));
        REQUIRE((sure->words().contains(FleetDesk::printed(world.alex.pair.publicKey)) &&
                 sure->words().contains(FleetDesk::printed(other.publicKey))));
        world.look("settings-keys-replace");
        QTest::keyClick(world.w(), Qt::Key_Escape);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "no"), 5000);
        UPDRAFT_COMPARE(desk->rows()->count(), 1); // not agreed to
        REQUIRE(QuickLook::click(world.w(), "addKey"));
        world.answer("yes");
        UPDRAFT_COMPARE(desk->rows()->count(), 2);
        UPDRAFT_COMPARE(desk->rows()->rows()[0].value("how").toString(), QString("Retired"));
        UPDRAFT_COMPARE(desk->rows()->rows()[1].value("how").toString(), QString("In use"));
        UPDRAFT_COMPARE(desk->rows()->rows()[1].value("name").toString(), QString("No account yet"));
        REQUIRE(desk->said().contains("until it has a certificate"));
        world.look("settings-keys");

        const auto pickMissing = [&]
        {
            return world.dir.filePath("nothing");
        };

        desk->setPick(pickMissing);
        REQUIRE(QuickLook::click(world.w(), "addKey"));
        REQUIRE(QuickLook::text(world.w(), "keysSaid").contains("Can't read"));

        const QString off = "remove-" + brief(other.publicKey);

        REQUIRE(QuickLook::click(world.w(), off));
        UPDRAFT_TRY_COMPARE(world.focused(), QString("no"), 5000);
        UPDRAFT_COMPARE(sure->title(), QString("Remove the key?"));
        REQUIRE((sure->words().startsWith("This can't be undone.") &&
                 sure->words().contains(FleetDesk::printed(other.publicKey))));
        world.answer("no");
        UPDRAFT_COMPARE(desk->rows()->count(), 2);
        REQUIRE(QuickLook::click(world.w(), off));
        world.answer("yes");
        UPDRAFT_COMPARE(desk->rows()->count(), 1);
        REQUIRE(!KeyRing::shared().approver()); // the retired one does not step in
        UPDRAFT_COMPARE(desk->inUse(), QString("None in use"));

        const QString all = everyText(desk) + sure->words();
        for (const std::string& secret : { world.alex.pair.secretKey, other.secretKey })
        {
            REQUIRE(!all.contains(QString::fromStdString(Crypto::toBase64(secret))));
        }
    }

    void theFileIsLookedAtAgainAfterTheQuestion()
    {
        Computer computer;

        REQUIRE(KeyRing::shared().add(computer.alex.pair.secretKey, &computer.why));

        SavedKeysDesk desk;
        Answers answers;

        desk.setAsk(answers.ask());

        const auto shown = Crypto::generateKeyPair();
        const auto swapped = Crypto::generateKeyPair();

        const auto pick = [&]
        {
            return computer.key("new.key", shown.secretKey);
        };

        desk.setPick(pick);
        desk.add();
        UPDRAFT_COMPARE(int(answers.asked.size()), 1);
        computer.key("new.key", swapped.secretKey);
        answers.yes();
        REQUIRE(desk.said().contains("another key in it now"));
        UPDRAFT_COMPARE(KeyRing::shared().approver()->publicKey, computer.alex.pair.publicKey);
        UPDRAFT_COMPARE(desk.rows()->count(), 1);

        const auto pickSameKey = [&]
        {
            return computer.key("me.key", computer.alex.pair.secretKey);
        };

        desk.setPick(pickSameKey); // the one in use, once more: nothing to ask
        desk.add();
        UPDRAFT_COMPARE(int(answers.asked.size()), 1);
    }

    void whyNoKeyCanBeSaved()
    {
        Computer computer;
        SavedKeysDesk desk;

        UPDRAFT_COMPARE(desk.whyNotAdd(), QString());

        bool picked = false;

        const auto pick = [&]
        {
            picked = true;
            return QString();
        };

        desk.setPick(pick);
        computer.store->lasts = false;
        desk.refresh();
        UPDRAFT_COMPARE(desk.whyNotAdd(), QString("This computer has no secret store, so no key can be saved."));
        desk.add();
        REQUIRE(!picked);
        computer.store->lasts = true;
        REQUIRE(KeyRing::shared().add(computer.alex.pair.secretKey, &computer.why));
        REQUIRE(KeyRing::shared().addNext(Crypto::generateKeyPair().secretKey, &computer.why));
        desk.refresh();
        REQUIRE(desk.whyNotAdd().contains("waits for its certificate")); // not in the middle of a change
        computer.file("keys.json", "{ not a list");
        desk.refresh();
        REQUIRE((!desk.trouble().isEmpty() && !desk.whyNotAdd().isEmpty()));
        UPDRAFT_COMPARE(desk.inUse(), QString("Can't be read"));
    }

    // A new key waits on this computer until the trust file has its certificate, and signs from then on.
    void aNewKeyApprovesOnceItHasItsCertificate()
    {
        SettingsQuickWorld world;

        test::ThisComputer::know(world.fleet);
        world.core.fleetTrust()->refresh();
        REQUIRE(KeyRing::shared().add(world.alex.pair.secretKey, &world.why));

        const auto next = Crypto::generateKeyPair();

        REQUIRE(KeyRing::shared().addNext(next.secretKey, &world.why));
        world.connect();
        world.openKey("mine"); // looks again at what is saved

        SavedKeysDesk* desk = world.keys()->mine();

        UPDRAFT_COMPARE(desk->rows()->rows()[0].value("name").toString(), QString("Alex from IT"));
        UPDRAFT_COMPARE(desk->rows()->rows()[1].value("name").toString(), QString("No account yet"));
        UPDRAFT_COMPARE(desk->rows()->rows()[1].value("how").toString(), QString("Next"));
        REQUIRE((!QuickLook::enabled(world.w(), "addKey") && QuickLook::item(world.w(), "whyNotAdd")));
        world.look("settings-keys-next");
        world.fleet.certify(world.alex.id(), 90 * test::TestFleet::kDay, next);
        ++world.fleet.file.serial;
        world.publish(world.fleet);
        world.client.refresh();
        UPDRAFT_TRY(world.made->desk()->message().contains("approves from now on"), 10000);
        UPDRAFT_COMPARE(desk->rows()->rows()[1].value("name").toString(), QString("Alex from IT"));
        UPDRAFT_COMPARE(desk->rows()->rows()[1].value("how").toString(), QString("In use"));
        UPDRAFT_COMPARE(desk->rows()->rows()[0].value("how").toString(), QString("Retired"));
        REQUIRE(QuickLook::enabled(world.w(), "addKey"));
    }

    void fieldsAreCheckedAsTheyAreEdited()
    {
        Computer computer;
        PublishingForm form;
        using F = PublishingForm;

        form.setKind(F::GitHub);
        UPDRAFT_COMPARE(form.problems().join(QString()), QString()); // nothing was typed yet
        UPDRAFT_COMPARE(form.whyNot(), QString("Give the repository as owner/repo."));

        const struct
        {
            F::Field field;
            void (F::*set)(const QString&);
            const char* bad;
            const char* good;
        } cases[] =
        {
            { F::RepoField, &F::setRepo, "acme", "acme/policy" },
            { F::BranchField, &F::setBranch, " ", "main" },
            { F::PathField, &F::setPath, "../channels.json", "live/channels.json" },
            { F::ApiField, &F::setApi, "http://github.example.com", "https://github.example.com/api/v3/" }
        };

        for (const auto& one : cases)
        {
            (form.*one.set)(one.bad);

            for (int i = 0; i < F::FieldCount; ++i)
            {
                UPDRAFT_COMPARE(!form.problems()[i].isEmpty(), i == one.field); // at its own field only
            }

            REQUIRE(!form.whyNot().isEmpty());
            (form.*one.set)(one.good);
            UPDRAFT_COMPARE(form.problems()[one.field], QString());
        }

        UPDRAFT_COMPARE(form.whyNot(), QString());
        REQUIRE((form.tokenProblem("two words") != QString() && form.tokenProblem("").isEmpty() &&
                 form.tokenProblem(" ghp_1 ").isEmpty()));
        form.setKind(F::Folder);
        form.setFolder("/srv/www");
        form.setFolder("");
        UPDRAFT_COMPARE(form.problems()[F::FolderField], QString("Choose the folder."));

        const auto pick = [](const QString&)
        {
            return QString("/srv/site");
        };

        form.setPick(pick);
        form.chooseFolder();
        UPDRAFT_COMPARE(form.folder(), QString("/srv/site"));
        UPDRAFT_COMPARE(form.whyNot(), QString());
        form.setKind(F::Server);
        UPDRAFT_COMPARE(form.whyNot(), QString("Connect to the fleet server first."));
        form.setServer("https://fleet.example.com");
        UPDRAFT_COMPARE(form.whyNot(), QString());
    }

    void policiesGoToAFolder()
    {
        SettingsQuickWorld world;

        world.open("publishing");

        PublishingForm* form = world.desk()->publishing();

        UPDRAFT_COMPARE(form->now(), QString("By hand"));
        REQUIRE(QuickLook::click(world.w(), "publishSave")); // it confirms that as well
        UPDRAFT_COMPARE(form->said(), QString("Saved. You publish approved policies yourself."));

        const QString site = world.dir.filePath("site");

        REQUIRE(QDir().mkpath(site));
        form->setKind(PublishingForm::Folder);
        QuickLook::settle();
        REQUIRE((!QuickLook::enabled(world.w(), "publishSave") &&
                 QuickLook::text(world.w(), "publishWhy") == "Choose the folder."));

        const auto pick = [&](const QString&)
        {
            return site;
        };

        form->setPick(pick);
        REQUIRE(QuickLook::click(world.w(), "pickFolder"));
        REQUIRE((form->edited() && !world.publishing.on()));
        UPDRAFT_COMPARE(world.desk()->sections()->rows()[1].value("line").toString(), QString("Not saved yet"));
        REQUIRE(QuickLook::click(world.w(), "publishSave"));
        UPDRAFT_TRY_COMPARE(form->said(), QString("Saved. No policy is there yet."), 10000);
        UPDRAFT_COMPARE(form->now(), site);
        world.look("settings-publishing-folder");

        {
            Publishing later;

            later.setSettings(&world.settings);
            UPDRAFT_COMPARE(later.name(), site);
        }

        auto empty = publish::PolicyEditor::empty();
        const auto result = empty.finish(world.alex.pair.secretKey, nullptr);

        REQUIRE((publish::PolicyFile{ result->json, result->signature }.write((site + "/channels.json").toStdString(),
                                                                              nullptr)));
        REQUIRE(QuickLook::click(world.w(), "publishSave")); // checks again
        UPDRAFT_TRY_COMPARE(form->said(), QString("Saved. The published policy was read."), 10000);
        REQUIRE(QDir().rename(site, site + "-away"));
        REQUIRE(QuickLook::click(world.w(), "publishSave"));
        UPDRAFT_TRY(form->said().startsWith("Saved, but it can't be read: "), 10000);
        UPDRAFT_COMPARE(form->saidTone(), int(ui_style::Tone::Danger));

        // what is being typed is not taken away by news of the server, and Undo goes back to what is saved
        world.type("publish1", "live.json");
        world.publishing.setServer("https://fleet.example.com", true);
        UPDRAFT_COMPARE(form->path(), QString("live.json"));
        REQUIRE(QuickLook::click(world.w(), "publishUndo"));
        UPDRAFT_COMPARE(form->path(), QString("channels.json"));
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "publish1"), QString("channels.json"));
        REQUIRE(!form->edited());
    }

    // A token is seen only by who asks for it, and is nowhere but in its field and then in the secret store.
    void aTokenStaysSecret()
    {
        SettingsQuickWorld world;
        test::FakeGitHub hub;

        REQUIRE(hub.start());

        QStringList heard;

        const auto onNotice = [&](const QString& t)
        {
            heard << t;
        };

        QObject::connect(&world.core, &ConsoleCore::notice, world.w(), onNotice);

        const auto onLogged = [&](const QString& t)
        {
            heard << t;
        };

        QObject::connect(&world.core, &ConsoleCore::logged, world.w(), onLogged);

        const QString token = "ghp_verySecret1";

        world.open("publishing");

        PublishingForm* form = world.desk()->publishing();

        form->setKind(PublishingForm::GitHub);
        QuickLook::settle();
        world.look("settings-publishing-github");
        world.type("publish2", "acme");
        REQUIRE(QuickLook::item(world.w(), "publish2")->property("wrong").toBool());
        world.look("settings-publishing-wrong");
        world.type("publish2", "acme/policy");
        world.type("publish4", QString::fromStdString(hub.baseUrl().toString()));
        REQUIRE(!QuickLook::item(world.w(), "revealToken")); // there is nothing to show
        world.type("publishToken", token);

        const auto shown = [&]
        {
            return QuickLook::item(world.w(), "publishToken")->property("displayText").toString();
        };

        const auto read = [&]
        {
            return QAccessible::queryAccessibleInterface(QuickLook::item(world.w(), "publishToken"))
                ->text(QAccessible::Value);
        };

        REQUIRE((!shown().contains("ghp") && !read().contains("ghp")));
        world.look("settings-publishing-token");
        REQUIRE(QuickLook::click(world.w(), "revealToken"));
        UPDRAFT_COMPARE(shown(), token);
        REQUIRE(QuickLook::click(world.w(), "revealToken"));
        REQUIRE(!shown().contains("ghp"));
        REQUIRE(QuickLook::click(world.w(), "revealToken"));
        world.open("server"); // left without saving: it is gone
        world.open("publishing");
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "publishToken"), QString());
        world.type("publishToken", "two words");
        REQUIRE((!QuickLook::enabled(world.w(), "publishSave") &&
                 QuickLook::text(world.w(), "publishWhy") == "That isn't a token."));
        world.type("publishToken", token);
        REQUIRE(!shown().contains("ghp")); // hidden again
        REQUIRE(QuickLook::click(world.w(), "publishSave"));
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "publishToken"), QString());
        UPDRAFT_TRY(!form->busy() && form->said().startsWith("Saved"), 10000);
        UPDRAFT_COMPARE(KeyRing::shared().githubToken(hub.baseUrl().toString()), token.toStdString());
        UPDRAFT_COMPARE(form->tokenHint(), QString("Saved on this computer"));
        world.look("settings-publishing-saved");
        world.settings.sync();

        const std::string kept = base::Fs::readFile(world.path("s.ini"), 1 << 20).value_or("");

        REQUIRE((kept.find("ghp_") == std::string::npos && kept.find("acme") != std::string::npos));
        REQUIRE((!everyText(form).contains("ghp_") && !everyText(world.desk()).contains("ghp_") &&
                 !heard.join(u' ').contains("ghp_")));
        world.type("publishToken", token);
        emit world.core.session()->forgotten(); // signed out
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "publishToken"), QString());
    }

    // Whom the server tells is for an admin, and the page says so to everybody else.
    void alertsNeedAnAdmin()
    {
        SettingsQuickWorld world;

        world.open("alerts");
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "alertsWords"), QString("Sign in to the fleet server first."));
        world.connect(accounts::Role::Viewer);
        UPDRAFT_TRY(QuickLook::text(world.w(), "alertsWords").contains("Needs the admin role"), 5000);
        REQUIRE(!QuickLook::item(world.w(), "alertsSave"));
    }

    void aSwitchAppliesAtOnce()
    {
        SettingsQuickWorld world;

        world.open("notifications");

        NoticesDesk* desk = world.desk()->notices();

        UPDRAFT_COMPARE(desk->kinds()->count(), int(FleetEvents::categories().size()));

        const QString kind = FleetEvents::categories().first().id;
        const QString name = "notify:" + kind;

        REQUIRE(QuickLook::click(world.w(), name));
        REQUIRE(!world.notifier.enabled(kind));
        REQUIRE(QuickLook::text(world.w(), "noticesSaid").startsWith("Saved. Off: "));
        world.look("settings-notifications");
        REQUIRE(QuickLook::click(world.w(), "mute"));
        REQUIRE((world.notifier.muted() && !QuickLook::enabled(world.w(), name)));
        REQUIRE(desk->words().startsWith("All are muted.")); // why the others are off
        UPDRAFT_COMPARE(world.desk()->sections()->rows()[4].value("line").toString(), QString("Muted"));
        world.look("settings-notifications-muted");
        world.notifier.setMuted(false); // from the tray
        QuickLook::settle();
        REQUIRE(
            (QuickLook::enabled(world.w(), name) && !QuickLook::item(world.w(), "mute")->property("checked").toBool()));
        REQUIRE(!QuickLook::item(world.w(), name)->property("checked").toBool()); // as it was before
        REQUIRE(QuickLook::click(world.w(), name));
        REQUIRE(world.notifier.enabled(kind));
    }

    void lighterSessionsAreOffUntilTurnedOn()
    {
        SettingsQuickWorld world;

        world.open("screens");
        REQUIRE((!world.desk()->lighterSessions() &&
                 !QuickLook::item(world.w(), "lighterSessions")->property("checked").toBool()));
        UPDRAFT_COMPARE(world.desk()->sections()->rows()[3].value("line").toString(), QString("Standard"));
        REQUIRE(QuickLook::click(world.w(), "lighterSessions"));
        REQUIRE((world.desk()->lighterSessions() && world.settings.value(DesktopDesk::kLighter).toBool()));
        UPDRAFT_COMPARE(world.desk()->sections()->rows()[3].value("line").toString(), QString("Lighter sessions"));
        world.look("settings-screens");
        REQUIRE(QuickLook::click(world.w(), "lighterSessions"));
        REQUIRE(!world.desk()->lighterSessions());
    }

    void colorsAreChangedInTheirSheet()
    {
        SettingsQuickWorld world;

        world.open("colors");
        UPDRAFT_COMPARE(int(fleet_ui::SettingsDesk::colors().size()), 4);
        REQUIRE(fleet_ui::SettingsDesk::colors().first().toMap().value("value").toString().endsWith("standard"));
        REQUIRE(QuickLook::click(world.w(), "colorsOpen"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "swatch01"), 5000);
        REQUIRE(QuickLook::click(world.w(), "swatch01"));
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(fleet_ui::SettingsDesk::colors().first().toMap().value("value").toString(),
                            QString("#0b7285"), 5000);
        UPDRAFT_COMPARE(world.desk()->sections()->rows()[5].value("line").toString(), QString("Your own"));
        quick_style::Theme::instance()->choose(QList<QColor>(quick_style::Theme::Slots, QColor()));
        UPDRAFT_COMPARE(world.desk()->sections()->rows()[5].value("line").toString(), QString("Standard"));
    }

    void allOfItByKeyboard()
    {
        SettingsQuickWorld world;

        REQUIRE(KeyRing::shared().add(world.alex.pair.secretKey, &world.why));
        world.openKey("main");

        int picks = 0;

        const auto pick = [&]
        {
            ++picks;
            return world.root("root.pem", world.fleet);
        };

        world.keys()->fleet()->setPick(pick);
        world.tabTo("chooseRoot");
        QTest::keyClick(world.w(), Qt::Key_Return);
        UPDRAFT_COMPARE(picks, 1);
        REQUIRE(KnownFleet::shared().root());

        QuickLook::item(world.w(), "keys")->forceActiveFocus(Qt::TabFocusReason);

        // a key without a certificate is among what needs somebody, above the main key
        const int away = world.keys()->list()->rowOf("mine") - world.keys()->list()->rowOf("main");
        for (int i = 0; i < qAbs(away); ++i)
        {
            QTest::keyClick(world.w(), away < 0 ? Qt::Key_Up : Qt::Key_Down);
        }

        UPDRAFT_COMPARE(world.keys()->chosen(), QString("mine"));
        QuickLook::settle();
        world.tabTo("remove-" + world.keys()->mine()->rows()->rows()[0].value("brief").toString());
        QTest::keyClick(world.w(), Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.focused(), QString("no"), 5000);
        QTest::keyClick(world.w(), Qt::Key_Tab);
        UPDRAFT_COMPARE(world.focused(), QString("yes"));
        QTest::keyClick(world.w(), Qt::Key_Return);
        UPDRAFT_TRY(!KeyRing::shared().approver(), 5000);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "yes"), 5000);

        world.made->desk()->setPlace(ConsoleDesk::Settings);
        QuickLook::settle();
        QuickLook::item(world.w(), "sections")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(world.w(), Qt::Key_Down);
        UPDRAFT_COMPARE(world.desk()->chosen(), QString("publishing"));
        QuickLook::settle();
        world.tabTo("publishTo");
        QTest::keyClick(world.w(), Qt::Key_Down);
        UPDRAFT_COMPARE(world.desk()->publishing()->kind(), int(PublishingForm::Folder));
        QuickLook::settle();
        world.tabTo("publish0");

        for (const char c : world.path(""))
        {
            QTest::keyClick(world.w(), c);
        }

        QTest::keyClick(world.w(), Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.desk()->publishing()->said(), QString("Saved. No policy is there yet."), 10000);

        QuickLook::item(world.w(), "sections")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(world.w(), Qt::Key_Down);
        UPDRAFT_COMPARE(world.desk()->chosen(), QString("alerts"));
        QTest::keyClick(world.w(), Qt::Key_Down);
        QuickLook::settle();
        world.tabTo("lighterSessions");
        QTest::keyClick(world.w(), Qt::Key_Return);
        REQUIRE(world.desk()->lighterSessions());
        QTest::keyClick(world.w(), Qt::Key_Space);
        REQUIRE(!world.desk()->lighterSessions());

        QuickLook::item(world.w(), "sections")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(world.w(), Qt::Key_Down);
        QuickLook::settle();
        world.tabTo("mute");
        QTest::keyClick(world.w(), Qt::Key_Return);
        REQUIRE(world.notifier.muted());
        QTest::keyClick(world.w(), Qt::Key_Space);
        REQUIRE(!world.notifier.muted());
    }

    // The smallest window: what has the keyboard is brought into view, and nothing sticks out at the side.
    void aSmallWindowCutsNothingOff()
    {
        SettingsQuickWorld world;
        const std::string build = world.fleet.service("build", { "release" }, "Build system");
        const std::string server =
            world.fleet.service("server", { "policy", "settings", "software" }, "Fleet server in Berlin");

        test::ThisComputer::know(world.fleet);
        world.core.fleetTrust()->refresh();
        REQUIRE((KeyRing::shared().add(build, &world.why) && KeyRing::shared().add(server, &world.why) &&
                 KeyRing::shared().add(world.alex.pair.secretKey, &world.why)));
        world.w()->resize(world.w()->minimumSize());
        test::Wait::wait(100);
        world.desk()->publishing()->setKind(PublishingForm::GitHub);

        for (const QString& s : kSections)
        {
            world.open(s);
            world.look("settings-small-" + s);
        }

        const auto inside = [&](const QString& name)
        {
            const QQuickItem* item = QuickLook::item(world.w(), name);

            REQUIRE_MESSAGE(item, qPrintable(name));

            const QRectF at = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));

            REQUIRE_MESSAGE((at.width() > 10 && QRectF(QPointF(), world.w()->size()).contains(at)), qPrintable(name));
        };

        world.open("publishing");
        world.type("publish2", "acme/policy");

        for (const char* name :
             { "publishTo", "publish2", "publish3", "publish1", "publish4", "publishToken", "publishSave" })
        {
            world.tabTo(name);
            inside(name);
        }

        world.look("settings-small-publishing-end");
        world.openKey("mine");

        for (const QVariantMap& r : world.keys()->mine()->rows()->rows())
        {
            const QString name = "remove-" + r.value("brief").toString();

            world.tabTo(name);
            inside(name);
        }

        const auto pick = [&]
        {
            return world.root("rival.pem", test::Operators::fleet({}));
        };

        world.keys()->fleet()->setPick(pick);
        world.openKey("main");
        REQUIRE(QuickLook::click(world.w(), "chooseRoot"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        test::Wait::wait(200);
        inside("no");
        inside("yes");
        world.look("settings-small-question");
    }
};

UPDRAFT_CASE(TstSettingsQuick, itWorksSignedOut)
UPDRAFT_CASE(TstSettingsQuick, theServerSaysHowItIs)
UPDRAFT_CASE(TstSettingsQuick, theFleetIsChosenOnce)
UPDRAFT_CASE(TstSettingsQuick, anotherRootMeanwhileIsAnotherQuestion)
UPDRAFT_CASE(TstSettingsQuick, anEndedCertificateSaysSo)
UPDRAFT_CASE(TstSettingsQuick, keysAreSavedAndRemoved)
UPDRAFT_CASE(TstSettingsQuick, theFileIsLookedAtAgainAfterTheQuestion)
UPDRAFT_CASE(TstSettingsQuick, whyNoKeyCanBeSaved)
UPDRAFT_CASE(TstSettingsQuick, aNewKeyApprovesOnceItHasItsCertificate)
UPDRAFT_CASE(TstSettingsQuick, fieldsAreCheckedAsTheyAreEdited)
UPDRAFT_CASE(TstSettingsQuick, policiesGoToAFolder)
UPDRAFT_CASE(TstSettingsQuick, aTokenStaysSecret)
UPDRAFT_CASE(TstSettingsQuick, alertsNeedAnAdmin)
UPDRAFT_CASE(TstSettingsQuick, aSwitchAppliesAtOnce)
UPDRAFT_CASE(TstSettingsQuick, colorsAreChangedInTheirSheet)
UPDRAFT_CASE(TstSettingsQuick, lighterSessionsAreOffUntilTurnedOn)
UPDRAFT_CASE(TstSettingsQuick, allOfItByKeyboard)
UPDRAFT_CASE(TstSettingsQuick, aSmallWindowCutsNothingOff)
