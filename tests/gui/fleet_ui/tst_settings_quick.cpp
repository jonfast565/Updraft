// The Settings page of the Qt Quick console: the fleet this computer works for, the saved keys, where policies are published, and
// notifications; signed out and against a real in-process fleet server. UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../support/FleetServerTest.h"
#include "../support/QuickLook.h"
#include "FakeGitHub.h"
#include "FleetServer.h"
#include "Operators.h"
#include "Test.h"
#include "ThisComputer.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet_ui/DesktopDesk.h"
#include "updraft/fleet_ui/FleetEvents.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/secret_store/SecretStore.h"

#include <QDir>
#include <QMetaProperty>
#include <QSettings>
#include <QTemporaryDir>
#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Crypto;
using keys::KeyRing;
using keys::KnownFleet;
using test::QuickLook;

namespace
{

struct Store final : secret_store::MemoryStore
{
    bool lasts = true;

    bool persistent() const override { return lasts; }

    std::string describe() const override { return "the test store"; }
};

struct Sink final : notify::NotificationSink
{
    void show(const notify::Notification&) override {}
};

// A computer of its own: a key ring and a fleet in memory, nothing of either known yet.
struct Computer
{
    QTemporaryDir dir;
    std::shared_ptr<Store> store = std::make_shared<Store>();
    test::Operator alex = test::Operator::everything("Alex from IT");
    test::TestFleet fleet = test::Operators::fleet({ &alex });
    test::ThisComputer here;
    std::string why;

    Computer() { KeyRing::use(std::make_unique<KeyRing>(store, path("keys.json"))); }

    ~Computer()
    {
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    std::string path(const QString& name) const { return dir.filePath(name).toStdString(); }

    QString file(const QString& name, const std::string& bytes) const
    {
        REQUIRE(base::Fs::writeFileAtomic(path(name), bytes));
        return dir.filePath(name);
    }

    QString key(const QString& name, const std::string& secret) const { return file(name, Crypto::toBase64(secret)); }

    QString root(const QString& name, const test::TestFleet& f) const { return file(name, f.root.front().pem()); }
};

// Answers the questions of a desk that has no window.
struct Answers
{
    QList<SureQuestion> asked;
    std::function<void()> yes;

    SureQuestion::Ask ask()
    {
        return [this](const SureQuestion& q, std::function<void()> then)
        {
            asked << q;
            yes = std::move(then);
        };
    }
};

struct World : Computer
{
    std::unique_ptr<FleetServer> server;
    QtFleetClient client;
    ConsoleCore core{ &client };
    QSettings settings{ dir.filePath("s.ini"), QSettings::IniFormat };
    Publishing publishing;
    Sink sink;
    notify::Notifier notifier{ &sink, &settings };
    secret_store::MemoryStore sessions;
    std::unique_ptr<FleetWindow> made;

    World()
    {
        core.session()->setStore(&sessions);
        core.session()->setBrowser(
            [](const QUrl&)
            {
                return false;
            });
        publishing.setCopies(dir.filePath("copies"));
        publishing.setSettings(&settings);
        core.follow(&publishing);

        for (const auto& c : FleetEvents::categories())
        {
            notifier.addCategory(c);
        }

        made = std::make_unique<FleetWindow>(&core);
        made->desk()->setPublishing(&publishing);
        desk()->setNotifier(&notifier);
        desk()->setSettings(&settings);
        made->desk()->setPlace(ConsoleDesk::Settings);
        made->show();
        UPDRAFT_TRY(w()->isActive(), 5000);
    }

    void connect()
    {
        FleetServer::Options o;
        o.adminToken = "admin";
        o.rootFile = root("server-root.pem", fleet).toStdString();
        o.updates.folder = path("updates");
        REQUIRE(QDir().mkpath(dir.filePath("updates")));
        publish(fleet);
        server = std::make_unique<FleetServer>(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(*server, &err), qPrintable(err));
        REQUIRE(
            core.connectWithToken(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server->port())), "admin").isEmpty());
        UPDRAFT_TRY(client.connected(), 10000);
    }

    void publish(const test::TestFleet& f) const
    {
        REQUIRE((base::Fs::writeFileAtomic(path("updates/trust.json"), f.json()) &&
                 base::Fs::writeFileAtomic(path("updates/trust.json.sig"), f.sig())));
    }

    QQuickWindow* w() const { return made->window(); }

    fleet_ui::SettingsDesk* desk() const { return made->desk()->settings(); }

    void open(const QString& section) const
    {
        REQUIRE(QuickLook::click(w(), "section-" + section));
        UPDRAFT_COMPARE(desk()->chosen(), section);
        UPDRAFT_COMPARE(QuickLook::text(w(), "settingsTitle"), desk()->title());
    }

    void type(const QString& field, const QString& text) const
    {
        QQuickItem* f = QuickLook::item(w(), field);
        REQUIRE_MESSAGE(f, qPrintable(field));
        f->forceActiveFocus();
        QTest::keyClick(w(), Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(w(), Qt::Key_Delete);

        for (const QChar c : text)
        {
            QTest::keyClick(w(), c.toLatin1());
        }

        QuickLook::settle();
    }

    // Which control has the keyboard.
    QString focused() const
    {
        const QQuickItem* i = w()->activeFocusItem();
        return i ? i->objectName() : QString();
    }

    void tabTo(const QString& name) const
    {
        for (int i = 0; i < 40 && focused() != name; ++i)
        {
            QTest::keyClick(w(), Qt::Key_Tab);
            QuickLook::settle();
        }

        UPDRAFT_COMPARE(focused(), name);
    }

    void answer(const char* button) const
    {
        UPDRAFT_TRY(QuickLook::item(w(), button), 5000);
        REQUIRE(QuickLook::click(w(), button));
        UPDRAFT_TRY(!QuickLook::item(w(), button), 5000);
    }

    void look(const QString& name) const
    {
        test::Wait::wait(60);
        UPDRAFT_COMPARE(QuickLook::unnamed(w()), QString());
        QuickLook::snapBoth(w(), name);
    }
};

const QStringList kSections{ "server", "fleet", "keys", "publishing", "alerts", "screens", "notifications", "colors" };

// Every text a desk hands to the window.
QString everyText(const QObject* o)
{
    QString out;

    for (int i = 0; i < o->metaObject()->propertyCount(); ++i)
    {
        const QVariant v = o->metaObject()->property(i).read(o);
        out += v.toString() + u'\n' + v.toStringList().join(u'\n') + u'\n';

        if (const auto* rows = qobject_cast<RowsModel*>(v.value<QObject*>()))
        {
            for (const QVariantMap& r : rows->rows())
            {
                for (const QVariant& one : r)
                {
                    out += one.toString() + u'\n';
                }
            }
        }
    }

    return out;
}

} // namespace

class TstSettingsQuick : public QObject
{
public:
    // Nobody is signed in and there is no server: all of the page is there all the same.
    void itWorksSignedOut()
    {
        World w;
        REQUIRE((QuickLook::item(w.w(), "sections") && !QuickLook::item(w.w(), "elsewhere")));
        UPDRAFT_COMPARE(w.desk()->sections()->count(), int(kSections.size()));
        UPDRAFT_COMPARE(w.desk()->address(), QString("None yet"));
        UPDRAFT_COMPARE(w.desk()->sections()->rows()[0].value("line").toString(), QString("Not connected"));

        for (const QString& s : kSections)
        {
            w.open(s);
            w.look("settings-out-" + s);
        }

        w.open("server");
        REQUIRE(QuickLook::click(w.w(), "settingsSignIn"));
        UPDRAFT_TRY(QuickLook::item(w.w(), "password"), 5000);
        QTest::keyClick(w.w(), Qt::Key_Escape);
        UPDRAFT_TRY(!QuickLook::item(w.w(), "password"), 5000);
        w.made->desk()->setPlace(ConsoleDesk::Overview);
        w.made->handleAction("page:settings");
        UPDRAFT_COMPARE(w.made->desk()->place(), int(ConsoleDesk::Settings));
    }

    void theServerSaysHowItIs()
    {
        World w;
        w.connect();
        UPDRAFT_COMPARE(w.desk()->address(), w.client.server().toString());
        UPDRAFT_TRY_COMPARE(w.desk()->sections()->rows()[0].value("line").toString(), QString("127.0.0.1"), 5000);
        UPDRAFT_COMPARE(QuickLook::item(w.w(), "serverConnection")->property("value").toString(), QString("Connected"));
        w.look("settings-server");
        w.server.reset();
        w.client.refresh();
        UPDRAFT_TRY(QuickLook::item(w.w(), "serverProblem"), 10000);
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "serverProblem"), w.client.problem());
        UPDRAFT_COMPARE(w.desk()->sections()->rows()[0].value("line").toString(), QString("Can't be reached"));
        w.look("settings-server-gone");
    }

    // The root is chosen by a person, and only what it signed counts, wherever it comes from.
    void theFleetIsChosenOnce()
    {
        World w;
        w.connect();
        w.open("fleet");
        FleetDesk* d = w.desk()->trust();
        REQUIRE((d->words().startsWith("No root certificate") && !d->known() && d->accounts()->count() == 0));
        w.look("settings-fleet-none");
        d->setPick(
            [&]
            {
                return w.key("not-a-certificate.pem", w.alex.pair.secretKey);
            });
        REQUIRE(QuickLook::click(w.w(), "chooseRoot"));
        REQUIRE((QuickLook::item(w.w(), "rootProblem") && !KnownFleet::shared().root()));

        d->setPick(
            []
            {
                return QString();
            }); // cancelled
        REQUIRE(QuickLook::click(w.w(), "chooseRoot"));
        REQUIRE(!KnownFleet::shared().root());

        d->setPick(
            [&]
            {
                return w.root("root.pem", w.fleet);
            });
        REQUIRE(QuickLook::click(w.w(), "chooseRoot")); // the first one is not asked about, only shown
        REQUIRE((!QuickLook::item(w.w(), "yes") && !QuickLook::item(w.w(), "rootProblem")));
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "rootPrint").remove(u' ').remove(u'\n'),
                        QString::fromStdString(KeyFingerprint::of(w.fleet.root.front().key())));
        REQUIRE(QuickLook::text(w.w(), "rootSaid").contains("Compare the fingerprint"));
        UPDRAFT_TRY_COMPARE(d->accounts()->count(), 1, 10000);
        const QVariantMap alex = d->accounts()->rows().first();
        UPDRAFT_COMPARE(alex.value("name").toString(), QString("Alex from IT"));
        REQUIRE(alex.value("about").toString().startsWith("Person, until "));
        UPDRAFT_COMPARE(alex.value("may").toString(), QString("every command"));
        REQUIRE((FleetDesk::commands().contains("run-script") && d->file().startsWith("Number 1, ")));
        w.look("settings-fleet");

        // a newer one is taken over by itself; what another root signed never is
        const test::Operator sam("Sam", { "install" });
        w.fleet.enter(sam.id(), Account::Kind::Person, sam.rights(), "Sam", sam.pair);
        ++w.fleet.file.serial;
        w.publish(w.fleet);
        w.client.refresh();
        UPDRAFT_TRY_COMPARE(d->accounts()->count(), 2, 10000);
        UPDRAFT_COMPARE(d->accounts()->rows()[1].value("may").toString(), QString("install"));
        test::TestFleet rival = test::Operators::fleet({ &sam });
        rival.file.serial = 9;
        REQUIRE(KnownFleet::shared().take(rival.json(), rival.sig(), &w.why) == Trust::Taken::Refused);

        // another fleet: only after a question that shows both fingerprints, with Cancel as the default
        d->setPick(
            [&]
            {
                return w.root("rival.pem", rival);
            });
        REQUIRE(QuickLook::click(w.w(), "chooseRoot"));
        UPDRAFT_TRY_COMPARE(w.focused(), QString("no"), 5000);
        SureDesk* sure = w.made->desk()->sure();
        UPDRAFT_COMPARE(sure->title(), QString("Change the fleet?"));
        UPDRAFT_COMPARE(sure->verb(), QString("Change"));
        REQUIRE(sure->words().startsWith(
            QString::fromUtf8("This computer stops trusting accounts of the fleet “Test fleet”.")));
        REQUIRE((sure->words().contains(FleetDesk::printed(w.fleet.root.front().key())) &&
                 sure->words().contains(FleetDesk::printed(rival.root.front().key()))));
        w.look("settings-fleet-change");
        QTest::keyClick(w.w(), Qt::Key_Return);
        UPDRAFT_TRY(!QuickLook::item(w.w(), "no"), 5000);
        UPDRAFT_COMPARE(KnownFleet::shared().root()->der(), w.fleet.root.front().der());
        UPDRAFT_COMPARE(d->accounts()->count(), 2);
        REQUIRE(QuickLook::click(w.w(), "chooseRoot"));
        w.answer("yes");
        UPDRAFT_COMPARE(KnownFleet::shared().root()->der(), rival.root.front().der());
        REQUIRE((d->accounts()->count() == 0 && !w.core.fleetTrust()->trust().file()));
        REQUIRE(!KnownFleet::shared().holder(w.alex.pair.publicKey));
        UPDRAFT_TRY(QuickLook::item(w.w(), "fleetTrouble"), 10000); // the server is of the other fleet
        REQUIRE((d->trouble().startsWith("The server's trust file is refused") && d->words().isEmpty()));
        UPDRAFT_COMPARE(w.desk()->sections()->rows()[1].value("line").toString(), QString("Something is wrong"));
        w.look("settings-fleet-refused");
    }

    void anotherRootMeanwhileIsAnotherQuestion()
    {
        Computer c;
        QtFleetClient client;
        fleet_ui::FleetTrust trust(&client);
        FleetDesk d(&trust, &client);
        Answers a;
        d.setAsk(a.ask());
        test::TestFleet second = test::Operators::fleet({}), third = test::Operators::fleet({});
        d.setPick(
            [&]
            {
                return c.root("one.pem", c.fleet);
            });
        d.choose();
        UPDRAFT_COMPARE(d.words(), QString("No trust file yet. It comes from the server once you are connected."));
        d.setPick(
            [&]
            {
                return c.root("three.pem", third);
            });
        d.choose();
        UPDRAFT_COMPARE(int(a.asked.size()), 1);
        REQUIRE(KnownFleet::shared().setRoot(second.root.front(), &c.why)); // while the question is open
        a.yes();
        UPDRAFT_COMPARE(int(a.asked.size()), 2);
        REQUIRE(a.asked[1].words.contains(FleetDesk::printed(second.root.front().key())));
        UPDRAFT_COMPARE(KnownFleet::shared().root()->der(), second.root.front().der());
        a.yes();
        UPDRAFT_COMPARE(KnownFleet::shared().root()->der(), third.root.front().der());
        d.setPick(
            [&]
            {
                return c.root("three.pem", third);
            }); // the same again changes nothing, and is not asked about
        d.choose();
        UPDRAFT_COMPARE(int(a.asked.size()), 2);
    }

    void anEndedCertificateSaysSo()
    {
        Computer c;
        const auto now = base::Time::now();
        test::TestFleet old = test::Operators::fleet({ &c.alex }, {}, now - std::chrono::hours(24 * 100));
        test::ThisComputer::know(old);
        QtFleetClient client;
        fleet_ui::FleetTrust trust(&client);
        FleetDesk d(&trust, &client);
        const QVariantMap alex = d.accounts()->rows().first();
        REQUIRE(alex.value("about").toString().startsWith("Person, ended "));
        UPDRAFT_COMPARE(alex.value("tone").toInt(), int(ui_style::Tone::Danger));
    }

    void keysAreSavedAndRemoved()
    {
        World w;
        test::ThisComputer::know(w.fleet);
        w.core.fleetTrust()->refresh();
        w.open("keys");
        SavedKeysDesk* d = w.desk()->keys();
        const auto other = Crypto::generateKeyPair();
        const auto brief = [](const std::string& pub)
        {
            return QString::fromStdString(KeyFingerprint::shortForm(KeyFingerprint::of(pub)));
        };

        REQUIRE((QuickLook::item(w.w(), "noKeys") && QuickLook::enabled(w.w(), "addKey")));
        d->setPick(
            [&]
            {
                return w.key("me.key", w.alex.pair.secretKey);
            });
        REQUIRE(QuickLook::click(w.w(), "addKey")); // the first: no question, but its fingerprint
        REQUIRE((!QuickLook::item(w.w(), "yes") && d->rows()->count() == 1));
        UPDRAFT_COMPARE(d->rows()->rows()[0].value("name").toString(), QString("Alex from IT"));
        UPDRAFT_COMPARE(d->rows()->rows()[0].value("whole").toString(), FleetDesk::printed(w.alex.pair.publicKey));
        REQUIRE(d->said().contains(brief(w.alex.pair.publicKey) + " approves from now on"));

        d->setPick(
            [&]
            {
                return w.key("other.key", other.secretKey);
            });
        REQUIRE(QuickLook::click(w.w(), "addKey"));
        UPDRAFT_TRY_COMPARE(w.focused(), QString("no"), 5000);
        SureDesk* sure = w.made->desk()->sure();
        UPDRAFT_COMPARE(sure->title(), QString("Replace the key?"));
        REQUIRE(sure->words().startsWith("Machines refuse what the new key approves until it has a certificate."));
        REQUIRE((sure->words().contains(FleetDesk::printed(w.alex.pair.publicKey)) &&
                 sure->words().contains(FleetDesk::printed(other.publicKey))));
        w.look("settings-keys-replace");
        QTest::keyClick(w.w(), Qt::Key_Escape);
        UPDRAFT_TRY(!QuickLook::item(w.w(), "no"), 5000);
        UPDRAFT_COMPARE(d->rows()->count(), 1); // not agreed to
        REQUIRE(QuickLook::click(w.w(), "addKey"));
        w.answer("yes");
        UPDRAFT_COMPARE(d->rows()->count(), 2);
        UPDRAFT_COMPARE(d->rows()->rows()[0].value("how").toString(), QString("Retired"));
        UPDRAFT_COMPARE(d->rows()->rows()[1].value("how").toString(), QString("In use"));
        UPDRAFT_COMPARE(d->rows()->rows()[1].value("name").toString(), QString("No account yet"));
        REQUIRE(d->said().contains("until it has a certificate"));
        w.look("settings-keys");

        d->setPick(
            [&]
            {
                return w.dir.filePath("nothing");
            });
        REQUIRE(QuickLook::click(w.w(), "addKey"));
        REQUIRE(QuickLook::text(w.w(), "keysSaid").contains("Can't read"));

        const QString off = "remove-" + brief(other.publicKey);
        REQUIRE(QuickLook::click(w.w(), off));
        UPDRAFT_TRY_COMPARE(w.focused(), QString("no"), 5000);
        UPDRAFT_COMPARE(sure->title(), QString("Remove the key?"));
        REQUIRE((sure->words().startsWith("This can't be undone.") &&
                 sure->words().contains(FleetDesk::printed(other.publicKey))));
        w.answer("no");
        UPDRAFT_COMPARE(d->rows()->count(), 2);
        REQUIRE(QuickLook::click(w.w(), off));
        w.answer("yes");
        UPDRAFT_COMPARE(d->rows()->count(), 1);
        REQUIRE(!KeyRing::shared().approver()); // the retired one does not step in
        UPDRAFT_COMPARE(d->inUse(), QString("None in use"));

        const QString all = everyText(d) + sure->words();
        for (const std::string& secret : { w.alex.pair.secretKey, other.secretKey })
        {
            REQUIRE(!all.contains(QString::fromStdString(Crypto::toBase64(secret))));
        }
    }

    void theFileIsLookedAtAgainAfterTheQuestion()
    {
        Computer c;
        REQUIRE(KeyRing::shared().add(c.alex.pair.secretKey, &c.why));
        SavedKeysDesk d;
        Answers a;
        d.setAsk(a.ask());
        const auto shown = Crypto::generateKeyPair(), swapped = Crypto::generateKeyPair();
        d.setPick(
            [&]
            {
                return c.key("new.key", shown.secretKey);
            });
        d.add();
        UPDRAFT_COMPARE(int(a.asked.size()), 1);
        c.key("new.key", swapped.secretKey);
        a.yes();
        REQUIRE(d.said().contains("another key in it now"));
        UPDRAFT_COMPARE(KeyRing::shared().approver()->publicKey, c.alex.pair.publicKey);
        UPDRAFT_COMPARE(d.rows()->count(), 1);
        d.setPick(
            [&]
            {
                return c.key("me.key", c.alex.pair.secretKey);
            }); // the one in use, once more: nothing to ask
        d.add();
        UPDRAFT_COMPARE(int(a.asked.size()), 1);
    }

    void whyNoKeyCanBeSaved()
    {
        Computer c;
        SavedKeysDesk d;
        UPDRAFT_COMPARE(d.whyNotAdd(), QString());
        bool picked = false;
        d.setPick(
            [&]
            {
                picked = true;
                return QString();
            });
        c.store->lasts = false;
        d.refresh();
        UPDRAFT_COMPARE(d.whyNotAdd(), QString("This computer has no secret store, so no key can be saved."));
        d.add();
        REQUIRE(!picked);
        c.store->lasts = true;
        REQUIRE(KeyRing::shared().add(c.alex.pair.secretKey, &c.why));
        REQUIRE(KeyRing::shared().addNext(Crypto::generateKeyPair().secretKey, &c.why));
        d.refresh();
        REQUIRE(d.whyNotAdd().contains("waits for its certificate")); // not in the middle of a change
        c.file("keys.json", "{ not a list");
        d.refresh();
        REQUIRE((!d.trouble().isEmpty() && !d.whyNotAdd().isEmpty()));
        UPDRAFT_COMPARE(d.inUse(), QString("Can't be read"));
    }

    // A new key waits on this computer until the trust file has its certificate, and signs from then on.
    void aNewKeyApprovesOnceItHasItsCertificate()
    {
        World w;
        test::ThisComputer::know(w.fleet);
        w.core.fleetTrust()->refresh();
        REQUIRE(KeyRing::shared().add(w.alex.pair.secretKey, &w.why));
        const auto next = Crypto::generateKeyPair();
        REQUIRE(KeyRing::shared().addNext(next.secretKey, &w.why));
        w.connect();
        w.open("keys"); // looks again at what is saved
        SavedKeysDesk* d = w.desk()->keys();
        UPDRAFT_COMPARE(d->rows()->rows()[0].value("name").toString(), QString("Alex from IT"));
        UPDRAFT_COMPARE(d->rows()->rows()[1].value("name").toString(), QString("No account yet"));
        UPDRAFT_COMPARE(d->rows()->rows()[1].value("how").toString(), QString("Next"));
        REQUIRE((!QuickLook::enabled(w.w(), "addKey") && QuickLook::item(w.w(), "whyNotAdd")));
        w.look("settings-keys-next");
        w.fleet.certify(w.alex.id(), 90 * test::TestFleet::kDay, next);
        ++w.fleet.file.serial;
        w.publish(w.fleet);
        w.client.refresh();
        UPDRAFT_TRY(w.made->desk()->message().contains("approves from now on"), 10000);
        UPDRAFT_COMPARE(d->rows()->rows()[1].value("name").toString(), QString("Alex from IT"));
        UPDRAFT_COMPARE(d->rows()->rows()[1].value("how").toString(), QString("In use"));
        UPDRAFT_COMPARE(d->rows()->rows()[0].value("how").toString(), QString("Retired"));
        REQUIRE(QuickLook::enabled(w.w(), "addKey"));
    }

    void fieldsAreCheckedAsTheyAreEdited()
    {
        Computer c;
        PublishingForm f;
        using F = PublishingForm;
        f.setKind(F::GitHub);
        UPDRAFT_COMPARE(f.problems().join(QString()), QString()); // nothing was typed yet
        UPDRAFT_COMPARE(f.whyNot(), QString("Give the repository as owner/repo."));

        const struct
        {
            F::Field field;
            void (F::*set)(const QString&);
            const char *bad, *good;
        } cases[] =
        {
            { F::RepoField, &F::setRepo, "acme", "acme/policy" },
            { F::BranchField, &F::setBranch, " ", "main" },
            { F::PathField, &F::setPath, "../channels.json", "live/channels.json" },
            { F::ApiField, &F::setApi, "http://github.example.com", "https://github.example.com/api/v3/" }
        };

        for (const auto& one : cases)
        {
            (f.*one.set)(one.bad);

            for (int i = 0; i < F::FieldCount; ++i)
            {
                UPDRAFT_COMPARE(!f.problems()[i].isEmpty(), i == one.field); // at its own field only
            }

            REQUIRE(!f.whyNot().isEmpty());
            (f.*one.set)(one.good);
            UPDRAFT_COMPARE(f.problems()[one.field], QString());
        }

        UPDRAFT_COMPARE(f.whyNot(), QString());
        REQUIRE((f.tokenProblem("two words") != QString() && f.tokenProblem("").isEmpty() &&
                 f.tokenProblem(" ghp_1 ").isEmpty()));
        f.setKind(F::Folder);
        f.setFolder("/srv/www");
        f.setFolder("");
        UPDRAFT_COMPARE(f.problems()[F::FolderField], QString("Choose the folder."));
        f.setPick(
            [](const QString&)
            {
                return QString("/srv/site");
            });
        f.chooseFolder();
        UPDRAFT_COMPARE(f.folder(), QString("/srv/site"));
        UPDRAFT_COMPARE(f.whyNot(), QString());
        f.setKind(F::Server);
        UPDRAFT_COMPARE(f.whyNot(), QString("Connect to the fleet server first."));
        f.setServer("https://fleet.example.com");
        UPDRAFT_COMPARE(f.whyNot(), QString());
    }

    void policiesGoToAFolder()
    {
        World w;
        w.open("publishing");
        PublishingForm* f = w.desk()->publishing();
        UPDRAFT_COMPARE(f->now(), QString("By hand"));
        REQUIRE(QuickLook::click(w.w(), "publishSave")); // it confirms that as well
        UPDRAFT_COMPARE(f->said(), QString("Saved. You publish approved policies yourself."));
        const QString site = w.dir.filePath("site");
        REQUIRE(QDir().mkpath(site));
        f->setKind(PublishingForm::Folder);
        QuickLook::settle();
        REQUIRE((!QuickLook::enabled(w.w(), "publishSave") &&
                 QuickLook::text(w.w(), "publishWhy") == "Choose the folder."));
        f->setPick(
            [&](const QString&)
            {
                return site;
            });
        REQUIRE(QuickLook::click(w.w(), "pickFolder"));
        REQUIRE((f->edited() && !w.publishing.on()));
        UPDRAFT_COMPARE(w.desk()->sections()->rows()[3].value("line").toString(), QString("Not saved yet"));
        REQUIRE(QuickLook::click(w.w(), "publishSave"));
        UPDRAFT_TRY_COMPARE(f->said(), QString("Saved. No policy is there yet."), 10000);
        UPDRAFT_COMPARE(f->now(), site);
        w.look("settings-publishing-folder");

        {
            Publishing later;
            later.setSettings(&w.settings);
            UPDRAFT_COMPARE(later.name(), site);
        }

        auto e = publish::PolicyEditor::empty();
        const auto s = e.finish(w.alex.pair.secretKey, nullptr);
        REQUIRE((publish::PolicyFile{ s->json, s->signature }.write((site + "/channels.json").toStdString(), nullptr)));
        REQUIRE(QuickLook::click(w.w(), "publishSave")); // checks again
        UPDRAFT_TRY_COMPARE(f->said(), QString("Saved. The published policy was read."), 10000);
        REQUIRE(QDir().rename(site, site + "-away"));
        REQUIRE(QuickLook::click(w.w(), "publishSave"));
        UPDRAFT_TRY(f->said().startsWith("Saved, but it can't be read: "), 10000);
        UPDRAFT_COMPARE(f->saidTone(), int(ui_style::Tone::Danger));

        // what is being typed is not taken away by news of the server, and Undo goes back to what is saved
        w.type("publish1", "live.json");
        w.publishing.setServer("https://fleet.example.com", true);
        UPDRAFT_COMPARE(f->path(), QString("live.json"));
        REQUIRE(QuickLook::click(w.w(), "publishUndo"));
        UPDRAFT_COMPARE(f->path(), QString("channels.json"));
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "publish1"), QString("channels.json"));
        REQUIRE(!f->edited());
    }

    // A token is seen only by who asks for it, and is nowhere but in its field and then in the secret store.
    void aTokenStaysSecret()
    {
        World w;
        test::FakeGitHub hub;
        REQUIRE(hub.start());
        QStringList heard;
        QObject::connect(&w.core, &ConsoleCore::notice, w.w(),
                         [&](const QString& t)
                         {
                             heard << t;
                         });
        QObject::connect(&w.core, &ConsoleCore::logged, w.w(),
                         [&](const QString& t)
                         {
                             heard << t;
                         });
        const QString token = "ghp_verySecret1";
        w.open("publishing");
        PublishingForm* f = w.desk()->publishing();
        f->setKind(PublishingForm::GitHub);
        QuickLook::settle();
        w.look("settings-publishing-github");
        w.type("publish2", "acme");
        REQUIRE(QuickLook::item(w.w(), "publish2")->property("wrong").toBool());
        w.look("settings-publishing-wrong");
        w.type("publish2", "acme/policy");
        w.type("publish4", QString::fromStdString(hub.baseUrl().toString()));
        REQUIRE(!QuickLook::item(w.w(), "revealToken")); // there is nothing to show
        w.type("publishToken", token);
        const auto shown = [&]
        {
            return QuickLook::item(w.w(), "publishToken")->property("displayText").toString();
        };

        const auto read = [&]
        {
            return QAccessible::queryAccessibleInterface(QuickLook::item(w.w(), "publishToken"))
                ->text(QAccessible::Value);
        };

        REQUIRE((!shown().contains("ghp") && !read().contains("ghp")));
        w.look("settings-publishing-token");
        REQUIRE(QuickLook::click(w.w(), "revealToken"));
        UPDRAFT_COMPARE(shown(), token);
        REQUIRE(QuickLook::click(w.w(), "revealToken"));
        REQUIRE(!shown().contains("ghp"));
        REQUIRE(QuickLook::click(w.w(), "revealToken"));
        w.open("server"); // left without saving: it is gone
        w.open("publishing");
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "publishToken"), QString());
        w.type("publishToken", "two words");
        REQUIRE((!QuickLook::enabled(w.w(), "publishSave") &&
                 QuickLook::text(w.w(), "publishWhy") == "That isn't a token."));
        w.type("publishToken", token);
        REQUIRE(!shown().contains("ghp")); // hidden again
        REQUIRE(QuickLook::click(w.w(), "publishSave"));
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "publishToken"), QString());
        UPDRAFT_TRY(!f->busy() && f->said().startsWith("Saved"), 10000);
        UPDRAFT_COMPARE(KeyRing::shared().githubToken(hub.baseUrl().toString()), token.toStdString());
        UPDRAFT_COMPARE(f->tokenHint(), QString("Saved on this computer"));
        w.look("settings-publishing-saved");
        w.settings.sync();
        const std::string kept = base::Fs::readFile(w.path("s.ini"), 1 << 20).value_or("");
        REQUIRE((kept.find("ghp_") == std::string::npos && kept.find("acme") != std::string::npos));
        REQUIRE((!everyText(f).contains("ghp_") && !everyText(w.desk()).contains("ghp_") &&
                 !heard.join(u' ').contains("ghp_")));
        w.type("publishToken", token);
        emit w.core.session()->forgotten(); // signed out
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "publishToken"), QString());
    }

    // Whom the server tells is for a person's admin account: the shared token is refused, and the page says so.
    void alertsNeedAPerson()
    {
        World w;
        w.open("alerts");
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "alertsWords"), QString("Sign in to the fleet server first."));
        w.connect();
        UPDRAFT_TRY(QuickLook::text(w.w(), "alertsWords").contains("person's admin account"), 5000);
        REQUIRE(!QuickLook::item(w.w(), "alertsSave"));
    }

    void aSwitchAppliesAtOnce()
    {
        World w;
        w.open("notifications");
        NoticesDesk* d = w.desk()->notices();
        UPDRAFT_COMPARE(d->kinds()->count(), int(FleetEvents::categories().size()));
        const QString kind = FleetEvents::categories().first().id, name = "notify:" + kind;
        REQUIRE(QuickLook::click(w.w(), name));
        REQUIRE(!w.notifier.enabled(kind));
        REQUIRE(QuickLook::text(w.w(), "noticesSaid").startsWith("Saved. Off: "));
        w.look("settings-notifications");
        REQUIRE(QuickLook::click(w.w(), "mute"));
        REQUIRE((w.notifier.muted() && !QuickLook::enabled(w.w(), name)));
        REQUIRE(d->words().startsWith("All are muted.")); // why the others are off
        UPDRAFT_COMPARE(w.desk()->sections()->rows()[6].value("line").toString(), QString("Muted"));
        w.look("settings-notifications-muted");
        w.notifier.setMuted(false); // from the tray
        QuickLook::settle();
        REQUIRE((QuickLook::enabled(w.w(), name) && !QuickLook::item(w.w(), "mute")->property("checked").toBool()));
        REQUIRE(!QuickLook::item(w.w(), name)->property("checked").toBool()); // as it was before
        REQUIRE(QuickLook::click(w.w(), name));
        REQUIRE(w.notifier.enabled(kind));
    }

    void lighterSessionsAreOffUntilTurnedOn()
    {
        World w;
        w.open("screens");
        REQUIRE(
            (!w.desk()->lighterSessions() && !QuickLook::item(w.w(), "lighterSessions")->property("checked").toBool()));
        UPDRAFT_COMPARE(w.desk()->sections()->rows()[5].value("line").toString(), QString("Standard"));
        REQUIRE(QuickLook::click(w.w(), "lighterSessions"));
        REQUIRE((w.desk()->lighterSessions() && w.settings.value(DesktopDesk::kLighter).toBool()));
        UPDRAFT_COMPARE(w.desk()->sections()->rows()[5].value("line").toString(), QString("Lighter sessions"));
        w.look("settings-screens");
        REQUIRE(QuickLook::click(w.w(), "lighterSessions"));
        REQUIRE(!w.desk()->lighterSessions());
    }

    void colorsAreChangedInTheirSheet()
    {
        World w;
        w.open("colors");
        UPDRAFT_COMPARE(int(fleet_ui::SettingsDesk::colors().size()), 4);
        REQUIRE(fleet_ui::SettingsDesk::colors().first().toMap().value("value").toString().endsWith("standard"));
        REQUIRE(QuickLook::click(w.w(), "colorsOpen"));
        UPDRAFT_TRY(QuickLook::item(w.w(), "swatch01"), 5000);
        REQUIRE(QuickLook::click(w.w(), "swatch01"));
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY_COMPARE(fleet_ui::SettingsDesk::colors().first().toMap().value("value").toString(),
                            QString("#0b7285"), 5000);
        UPDRAFT_COMPARE(w.desk()->sections()->rows()[7].value("line").toString(), QString("Your own"));
        quick_style::Theme::instance()->choose(QList<QColor>(quick_style::Theme::Slots, QColor()));
        UPDRAFT_COMPARE(w.desk()->sections()->rows()[7].value("line").toString(), QString("Standard"));
    }

    void allOfItByKeyboard()
    {
        World w;
        REQUIRE(KeyRing::shared().add(w.alex.pair.secretKey, &w.why));
        QuickLook::item(w.w(), "sections")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(w.w(), Qt::Key_Down);
        UPDRAFT_COMPARE(w.desk()->chosen(), QString("fleet"));
        int picks = 0;
        w.desk()->trust()->setPick(
            [&]
            {
                ++picks;
                return w.root("root.pem", w.fleet);
            });
        w.tabTo("chooseRoot");
        QTest::keyClick(w.w(), Qt::Key_Return);
        UPDRAFT_COMPARE(picks, 1);
        REQUIRE(KnownFleet::shared().root());

        QuickLook::item(w.w(), "sections")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(w.w(), Qt::Key_Down);
        UPDRAFT_COMPARE(w.desk()->chosen(), QString("keys"));
        QuickLook::settle();
        w.tabTo("remove-" + w.desk()->keys()->rows()->rows()[0].value("brief").toString());
        QTest::keyClick(w.w(), Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(w.focused(), QString("no"), 5000);
        QTest::keyClick(w.w(), Qt::Key_Tab);
        UPDRAFT_COMPARE(w.focused(), QString("yes"));
        QTest::keyClick(w.w(), Qt::Key_Return);
        UPDRAFT_TRY(!KeyRing::shared().approver(), 5000);
        UPDRAFT_TRY(!QuickLook::item(w.w(), "yes"), 5000);

        QuickLook::item(w.w(), "sections")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(w.w(), Qt::Key_Down);
        UPDRAFT_COMPARE(w.desk()->chosen(), QString("publishing"));
        QuickLook::settle();
        w.tabTo("publishTo");
        QTest::keyClick(w.w(), Qt::Key_Down);
        UPDRAFT_COMPARE(w.desk()->publishing()->kind(), int(PublishingForm::Folder));
        QuickLook::settle();
        w.tabTo("publish0");

        for (const char c : w.path(""))
        {
            QTest::keyClick(w.w(), c);
        }

        QTest::keyClick(w.w(), Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(w.desk()->publishing()->said(), QString("Saved. No policy is there yet."), 10000);

        QuickLook::item(w.w(), "sections")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(w.w(), Qt::Key_Down);
        UPDRAFT_COMPARE(w.desk()->chosen(), QString("alerts"));
        QTest::keyClick(w.w(), Qt::Key_Down);
        QuickLook::settle();
        w.tabTo("lighterSessions");
        QTest::keyClick(w.w(), Qt::Key_Return);
        REQUIRE(w.desk()->lighterSessions());
        QTest::keyClick(w.w(), Qt::Key_Space);
        REQUIRE(!w.desk()->lighterSessions());

        QuickLook::item(w.w(), "sections")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(w.w(), Qt::Key_Down);
        QuickLook::settle();
        w.tabTo("mute");
        QTest::keyClick(w.w(), Qt::Key_Return);
        REQUIRE(w.notifier.muted());
        QTest::keyClick(w.w(), Qt::Key_Space);
        REQUIRE(!w.notifier.muted());
    }

    // The smallest window: what has the keyboard is brought into view, and nothing sticks out at the side.
    void aSmallWindowCutsNothingOff()
    {
        World w;
        const std::string build = w.fleet.service("build", { "release" }, "Build system");
        const std::string server =
            w.fleet.service("server", { "policy", "settings", "software" }, "Fleet server in Berlin");
        test::ThisComputer::know(w.fleet);
        w.core.fleetTrust()->refresh();
        REQUIRE((KeyRing::shared().add(build, &w.why) && KeyRing::shared().add(server, &w.why) &&
                 KeyRing::shared().add(w.alex.pair.secretKey, &w.why)));
        w.w()->resize(w.w()->minimumSize());
        test::Wait::wait(100);
        w.desk()->publishing()->setKind(PublishingForm::GitHub);

        for (const QString& s : kSections)
        {
            w.open(s);
            w.look("settings-small-" + s);
        }

        const auto inside = [&](const QString& name)
        {
            const QQuickItem* i = QuickLook::item(w.w(), name);
            REQUIRE_MESSAGE(i, qPrintable(name));
            const QRectF at = i->mapRectToScene(QRectF(0, 0, i->width(), i->height()));
            REQUIRE_MESSAGE((at.width() > 10 && QRectF(QPointF(), w.w()->size()).contains(at)), qPrintable(name));
        };

        w.open("publishing");
        w.type("publish2", "acme/policy");

        for (const char* name :
             { "publishTo", "publish2", "publish3", "publish1", "publish4", "publishToken", "publishSave" })
        {
            w.tabTo(name);
            inside(name);
        }

        w.look("settings-small-publishing-end");
        w.open("keys");

        for (const QVariantMap& r : w.desk()->keys()->rows()->rows())
        {
            const QString name = "remove-" + r.value("brief").toString();
            w.tabTo(name);
            inside(name);
        }

        w.desk()->trust()->setPick(
            [&]
            {
                return w.root("rival.pem", test::Operators::fleet({}));
            });
        w.open("fleet");
        REQUIRE(QuickLook::click(w.w(), "chooseRoot"));
        UPDRAFT_TRY(QuickLook::item(w.w(), "yes"), 5000);
        test::Wait::wait(200);
        inside("no");
        inside("yes");
        w.look("settings-small-question");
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
UPDRAFT_CASE(TstSettingsQuick, alertsNeedAPerson)
UPDRAFT_CASE(TstSettingsQuick, aSwitchAppliesAtOnce)
UPDRAFT_CASE(TstSettingsQuick, colorsAreChangedInTheirSheet)
UPDRAFT_CASE(TstSettingsQuick, lighterSessionsAreOffUntilTurnedOn)
UPDRAFT_CASE(TstSettingsQuick, allOfItByKeyboard)
UPDRAFT_CASE(TstSettingsQuick, aSmallWindowCutsNothingOff)
