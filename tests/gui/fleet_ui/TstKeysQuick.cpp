// The page Keys: every key in one list, a new key for this person, and what to do when one is lost or stolen, in the
// real window against a real fleet server. UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../support/QuickLook.h"
#include "AccountsQuickLasting.h"
#include "Approvals.h"
#include "support/Test.h"
#include "support/ThisComputer.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/secret_store/MemoryStore.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Crypto;
using certs::Renewal;
using keys::KeyRing;
using test::QuickLook;

class TstKeysQuick : public QObject
{
    // A key store that keeps, as every computer of a person has one.
    static void keep(const Approvals& world)
    {
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<AccountsQuickLasting>(), world.at("keys.json")));
    }

    static void forget()
    {
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    static QStringList groups(const KeysDesk* desk)
    {
        QStringList out;

        for (const QVariantMap& row : const_cast<KeysDesk*>(desk)->list()->rows())
        {
            const QString group = row.value("group").toString();
            if (out.isEmpty() || out.last() != group)
            {
                out << group;
            }
        }

        return out;
    }

    static QString groupOf(KeysDesk* desk, const QString& key)
    {
        const int row = desk->list()->rowOf(key);

        return row < 0 ? QString() : desk->list()->rows()[row].value("group").toString();
    }

    static bool done(KeysDesk* desk, const QString& step)
    {
        const int row = desk->lost()->steps()->rowOf(step);

        return row >= 0 && desk->lost()->steps()->rows()[row].value("done").toBool();
    }

public:
    void everyKeyIsInOneList()
    {
        Approvals world(20);

        world.ask(Renewal::make("alex", world.alexNext.secretKey, world.alex.secretKey));
        world.enterTwice("alice");
        world.click("place" + QString::number(ConsoleDesk::Keys));

        KeysDesk* desk = world.desk()->keys();

        UPDRAFT_TRY(desk->list()->rowOf("id:olga") >= 0 && desk->programs()->state() == AccessKeysDesk::Empty, 10000);
        UPDRAFT_COMPARE(groups(desk), QStringList({ "Needs you", "Fleet", "Yours", "People", "Programs", "Machines" }));
        UPDRAFT_COMPARE(groupOf(desk, "id:alex"), QString("Needs you")); // it ends in 20 days
        REQUIRE(!groupOf(desk, "main").isEmpty());
        UPDRAFT_COMPARE(desk->needing(), 3); // the server's request, the renewal, and what it is for
        UPDRAFT_COMPARE(desk->pane(), int(KeysDesk::Main));
        world.look("keys-01-list");

        for (const char* key : { "mine", "fleet", "trust", "id:olga", "programs", "github", "machines" })
        {
            world.click(QStringLiteral("row-") + key);
            UPDRAFT_COMPARE(desk->chosen(), QString(key));
            world.look(QStringLiteral("keys-02-") + QString(key).section(u':', -1));
        }

        world.type("keySearch", "olga");
        UPDRAFT_COMPARE(desk->list()->count(), 1);
        UPDRAFT_COMPARE(desk->needing(), 3); // the search hides nothing from the badge
        world.type("keySearch", "nobody at all");
        world.look("keys-03-no-match");
        world.click("emptyAction");
        REQUIRE(desk->list()->count() > 5);
        world.click("row-machines");
        world.click("openJoining");
        REQUIRE((world.desk()->place() == ConsoleDesk::Machines &&
                 world.desk()->machinesView() == ConsoleDesk::JoiningMachines));
    }

    void whoIsNoAdminSeesTheirOwn()
    {
        Approvals world;

        world.enter("oscar");
        world.desk()->openKey("fleet"); // not theirs to see

        KeysDesk* desk = world.desk()->keys();

        UPDRAFT_COMPARE(desk->chosen(), QString("main"));
        UPDRAFT_TRY(desk->programs()->state() == AccessKeysDesk::Empty, 10000);

        for (const QVariantMap& row : desk->list()->rows())
        {
            const QString key = row.value("key").toString();

            REQUIRE_MESSAGE(QStringList({ "main", "mine", "programs", "machines" }).contains(key), qPrintable(key));
        }

        REQUIRE(!QuickLook::item(world.w(), "saveRequests"));
        world.look("keys-04-operator");
        world.click("lostKey");
        world.click("lost0");
        REQUIRE(!QuickLook::enabled(world.w(), "take-revoke"));
        world.desk()->signOut();
        UPDRAFT_TRY(desk->list()->rowOf("programs") < 0 && desk->chosen() == u"main", 5000);
    }

    void withoutATrustFileOneRowSaysWhy()
    {
        AccountsQuickWorld world;

        world.enter("alice");
        world.desk()->openKey("main");

        KeysDesk* desk = world.desk()->keys();

        UPDRAFT_TRY_COMPARE(groupOf(desk, "who"), QString("Needs you"), 10000);
        world.click("row-who");
        UPDRAFT_TRY(QuickLook::item(world.w(), "noApprovers"), 5000);
        REQUIRE(desk->approvers()->problem().contains("no updates"));
        world.look("keys-05-not-known");
    }

    // Made here, asked for on the server, and granted by the same person, who needs no fingerprint for it.
    void aKeyForMyself()
    {
        Approvals world;

        keep(world);
        world.enterTwice("alice");
        world.desk()->openKey("main");

        KeysDesk* desk = world.desk()->keys();

        UPDRAFT_TRY(desk->list()->rowOf("fleet") >= 0, 10000);
        world.click("newKey");
        UPDRAFT_TRY(QuickLook::item(world.w(), "newKeyName"), 5000);
        UPDRAFT_COMPARE(desk->fresh()->name(), QString("alice"));
        world.type("newKeyName", "Not A Name");
        REQUIRE((!desk->fresh()->nameProblem().isEmpty() && !QuickLook::enabled(world.w(), "yes")));
        world.type("newKeyName", "alice");
        world.look("keys-06-new");
        world.click("yes");
        UPDRAFT_TRY(desk->chosen().startsWith("ask:"), 10000);

        const auto mine = KeyRing::shared().approver();

        REQUIRE(mine);
        UPDRAFT_COMPARE(desk->chosen(), "ask:" + QString::fromStdString(fleet::KeyFingerprint::of(mine->publicKey)));
        UPDRAFT_COMPARE(world.waitsAs("alice"), QString("New account"));
        UPDRAFT_COMPARE(groupOf(desk, "mine"), QString("Needs you"));                    // it approves nothing yet
        UPDRAFT_COMPARE(world.approvers()->advice(), QString("Made on this computer.")); // nobody has to read it out
        world.look("keys-07-waits");

        // asked for again it is the same key
        world.click("newKey");
        world.click("yes");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "newKeyName"), 10000);
        UPDRAFT_COMPARE(KeyRing::shared().all().size(), std::size_t(1));
        UPDRAFT_COMPARE(world.waitsAs("alice"), QString("New account"));

        world.click("grant");
        UPDRAFT_TRY(QuickLook::item(world.w(), "grantFor"), 5000);
        world.approvers()->rights()->toggle("release");
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "rootSummary"), 5000);
        REQUIRE(!QuickLook::item(world.w(), "readOut"));
        world.approvedNow();
        UPDRAFT_TRY(world.known().find("alice"), 10000);
        UPDRAFT_TRY_COMPARE(groupOf(desk, "mine"), QString("Yours"), 10000);

        desk->fresh()->begin();
        UPDRAFT_COMPARE(desk->fresh()->who(), int(NewKeyForm::Somebody));
        world.click("for0");
        REQUIRE((!QuickLook::enabled(world.w(), "yes") && desk->fresh()->whyNot().contains("You have one")));
        world.click("no");
        forget();
    }

    void aKeyForSomethingElse()
    {
        Approvals world;

        world.openApprovals();

        KeysDesk* desk = world.desk()->keys();

        UPDRAFT_TRY(!world.waitsAs("server-berlin").isEmpty(), 10000);
        world.click("newKey");
        UPDRAFT_TRY(QuickLook::item(world.w(), "for2"), 5000);
        world.click("for1");
        world.look("keys-08-new-person");
        world.click("for2");
        world.click("yes");
        UPDRAFT_TRY(desk->chosen().startsWith("ask:") && world.approvers()->name() == u"server-berlin", 5000);
        world.click("newKey");
        world.click("for3");
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "keyName"), 5000);
        world.click("no");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "keyName"), 5000);
    }

    void aStolenKeyOfAPerson()
    {
        Approvals world;

        world.openApprovals();

        KeysDesk* desk = world.desk()->keys();

        world.click("lostKey");
        UPDRAFT_COMPARE(desk->pane(), int(KeysDesk::Lost));
        world.look("keys-09-lost");
        world.click("lost0");
        REQUIRE(!QuickLook::enabled(world.w(), "take-revoke")); // of whom?

        const int olga = int(desk->lost()->people().indexOf("olga"));

        REQUIRE(olga >= 0);
        desk->lost()->setPerson(olga);
        world.look("keys-10-lost-person");
        world.click("take-revoke");
        world.approvedNow();
        UPDRAFT_TRY(done(desk, "revoke"), 10000);
        REQUIRE(!world.known().find("olga"));
        UPDRAFT_COMPARE(desk->lost()->person(), olga); // still about them
        UPDRAFT_COMPARE(desk->pane(), int(KeysDesk::Lost));
        world.look("keys-11-lost-revoked");
        world.click("take-accounts");
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Accounts));
        world.desk()->setPlace(ConsoleDesk::Keys);
        REQUIRE(done(desk, "revoke"));
    }

    void aStolenKeyOfTheServer()
    {
        Approvals world;

        world.openApprovals();
        world.admitServer();

        KeysDesk* desk = world.desk()->keys();

        world.click("lostKey");
        world.click("lost1");
        REQUIRE((!done(desk, "replace") && !QuickLook::enabled(world.w(), "take-grant")));
        world.look("keys-12-lost-server");
        world.click("take-replace");
        UPDRAFT_TRY(QuickLook::item(world.w(), "serverName"), 5000);
        world.type("serverName", "server-new");
        world.click("yes");
        UPDRAFT_TRY(done(desk, "replace") && QuickLook::enabled(world.w(), "take-grant"), 10000);
        world.look("keys-13-lost-server-replaced");
        world.click("take-grant");
        UPDRAFT_TRY_COMPARE(world.approvers()->name(), QString("server-new"), 5000);
        world.click("grant");
        UPDRAFT_TRY(QuickLook::item(world.w(), "grantFor"), 5000);

        const auto& all = world.approvers()->work()->file()->accounts;

        const auto isOld = [](const Account& a)
        {
            return a.id == "server-berlin";
        };

        world.approvers()->rights()->setPlace(int(std::ranges::find_if(all, isOld) - all.begin()) + 1);
        world.click("yes");
        world.readOut(world.printOf("server-new").substr(0, 8));
        world.approvedNow();
        world.click("lostKey"); // it is where it was
        UPDRAFT_TRY(done(desk, "replace") && done(desk, "grant"), 15000);
        REQUIRE(!done(desk, "clean"));
        world.click("lost0");
        world.click("lost1"); // from the start, for the key it has now
        UPDRAFT_TRY(!done(desk, "replace"), 5000);
        world.click("take-clean");
        world.approvedNow();
        UPDRAFT_TRY(done(desk, "clean"), 10000);
        REQUIRE(!world.known().find("server-new"));
        world.look("keys-18-lost-server-revoked");
    }

    void theOtherCases()
    {
        Approvals world;

        world.openApprovals();
        world.click("lostKey");

        for (int i = 2; i < 6; ++i)
        {
            world.click("lost" + QString::number(i));
            REQUIRE(!world.desk()->keys()->lost()->words().isEmpty());
            world.look("keys-14-lost-" + QString::number(i));
        }

        world.click("lost4");
        world.click("take-main");
        UPDRAFT_COMPARE(world.desk()->keys()->pane(), int(KeysDesk::Main));
        world.click("lostKey");
        world.click("lost2");
        world.click("take-joining");
        UPDRAFT_COMPARE(world.desk()->machinesView(), int(ConsoleDesk::JoiningMachines));
    }

    void theOnlyCopyNeedsSomebody()
    {
        Approvals world;
        std::string why;

        keep(world);
        world.enterTwice("alice");
        world.desk()->openKey("main");
        REQUIRE_MESSAGE(KeyRing::shared().saveRootKey(world.fleet.rootPair.secretKey, false, &why), why);
        world.desk()->savedRoot()->look();

        KeysDesk* desk = world.desk()->keys();

        UPDRAFT_COMPARE(groupOf(desk, "main"), QString("Needs you"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "rootKeptAct"), 5000);
        world.look("keys-15-only-copy");

        const auto pick = [&]
        {
            return QString::fromStdString(world.at("copy.key"));
        };

        world.desk()->savedRoot()->setPick(pick);
        world.click("rootKeptAct");
        UPDRAFT_TRY_COMPARE(groupOf(desk, "main"), QString("Fleet"), 5000);
        forget();
    }

    void smallAndByKeyboard()
    {
        Approvals world;

        world.openApprovals();
        world.w()->resize(world.w()->minimumSize());
        test::Wait::wait(100);

        KeysDesk* desk = world.desk()->keys();

        desk->choose("main");
        world.look("keys-16-small-main");
        world.tabTo("keySearch");
        world.press(Qt::Key_Down);
        UPDRAFT_TRY(world.focused().startsWith("row-") || world.focused() == u"keys", 5000);

        const QString before = desk->chosen();

        world.press(Qt::Key_Down);
        REQUIRE(desk->chosen() != before);
        world.tabTo("lostKey");
        world.press(Qt::Key_Return);
        UPDRAFT_COMPARE(desk->pane(), int(KeysDesk::Lost));
        world.tabTo("lost1");
        world.press(Qt::Key_Space);
        UPDRAFT_COMPARE(desk->lost()->what(), int(LostKeyGuide::Server));
        world.look("keys-17-small-lost");
    }
};

UPDRAFT_CASE(TstKeysQuick, everyKeyIsInOneList)
UPDRAFT_CASE(TstKeysQuick, whoIsNoAdminSeesTheirOwn)
UPDRAFT_CASE(TstKeysQuick, withoutATrustFileOneRowSaysWhy)
UPDRAFT_CASE(TstKeysQuick, aKeyForMyself)
UPDRAFT_CASE(TstKeysQuick, aKeyForSomethingElse)
UPDRAFT_CASE(TstKeysQuick, aStolenKeyOfAPerson)
UPDRAFT_CASE(TstKeysQuick, aStolenKeyOfTheServer)
UPDRAFT_CASE(TstKeysQuick, theOtherCases)
UPDRAFT_CASE(TstKeysQuick, theOnlyCopyNeedsSomebody)
UPDRAFT_CASE(TstKeysQuick, smallAndByKeyboard)
