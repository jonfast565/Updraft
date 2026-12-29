// An encrypted script and its output in the Qt Quick console, as others see it: a colleague without the key, with a
// wrong one and with the right one, and a computer that has the key saved. A real fleet server and a real agent.
// UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../support/GuiTestNetwork.h"
#include "Colleague.h"
#include "Ran.h"
#include "ScriptWorld.h"
#include "SealedQuickLasting.h"
#include "support/AdminSession.h"
#include "support/MarkedCommand.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using test::QuickLook;
using test::ScriptWorld;

namespace
{

// The keys saved on the computer a console runs on.
void saved(const std::vector<std::string>& keys)
{
    keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<SealedQuickLasting>(), std::string()));

    std::string why;
    for (const std::string& key : keys)
    {
        REQUIRE_MESSAGE(keys::KeyRing::shared().add(key, &why), why);
    }
}

}

class TstSealedQuick
{
public:
    void whoCanReadIt()
    {
        Ran result;
        const QString right = result.w.dir.filePath("signing.key");
        const QString other = result.w.dir.filePath("other.key");
        const QString none = result.w.dir.filePath("no.key");

        saved({});

        {
            Colleague colleague(result);

            colleague.closed();
            REQUIRE(colleague.page()->sealNote().contains("Only whoever approved the script"));
            ScriptWorld::look(colleague.made->window(), "sealed-0-output");

            // not a key at all: it says why
            REQUIRE(colleague.give(colleague.made->window(), "openKey", none)
                        .contains("isn't a base64 Ed25519 secret key"));
            colleague.closed();

            // someone else's key: every place says that it does not help
            UPDRAFT_COMPARE(colleague.give(colleague.made->window(), "openKey", other), QString());
            UPDRAFT_TRY(colleague.settled() && colleague.board()->sealNote().contains("no key given here opens it"),
                        20000);
            colleague.closed();
            REQUIRE(colleague.page()->sealNote().contains("No key given here opens it"));
            UPDRAFT_TRY(QuickLook::text(colleague.made->window(), "outputSeal").contains("No key given here opens it"),
                        5000);
            ScriptWorld::look(colleague.results(), "sealed-1-wrong-key");

            // the right one, from the results: all of it opens
            UPDRAFT_COMPARE(colleague.give(colleague.results(), "resultsOpenKey", right), QString());
            colleague.opened();
            UPDRAFT_TRY(colleague.page()->feed()->sealNote().contains("Opened with your key"),
                        10000); // the vouch counts here too: the machine wrote it
            ScriptWorld::look(colleague.made->window(), "sealed-2-opened");
        }

        {
            // and from the page
            Colleague colleague(result);

            colleague.closed();
            colleague.page()->setTab(ScriptsDesk::Script);
            UPDRAFT_TRY(QuickLook::item(colleague.made->window(), "openScriptKey"), 5000);
            UPDRAFT_COMPARE(colleague.give(colleague.made->window(), "openScriptKey", right), QString());
            colleague.opened();
        }

        saved({ result.f.keys.secretKey, base::Crypto::generateKeyPair().secretKey }); // retired: a newer one signs now

        {
            const Colleague colleague(result);

            colleague.opened();
            UPDRAFT_COMPARE(colleague.said, QStringList());
        }

        saved({ base::Crypto::generateKeyPair().secretKey }); // a saved key that is not the one

        {
            const Colleague colleague(result);

            colleague.closed();
        }

        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    // The server says that a person's script was automatic, and what it printed: the console looks who signed it.
    void aMarkIsNotBelieved()
    {
        saved({});

        test::MarkedCommand server;
        QtFleetClient client;
        PrivateScripts scripts(&client);

        scripts.setTrust(server.fleet.trust());
        REQUIRE(client.setSession(QUrl(QString::fromStdString(server.serve())), ::updraft::test::AdminSession::get())
                    .isEmpty());

        const auto say = [&](const std::string& envelope, bool ordinary = false)
        {
            const std::lock_guard lock(server.mutex());

            server.envelope = envelope;
            server.ordinary = ordinary;
        };

        const auto shown = [&](OutputFeed& feed)
        {
            feed.show(server.kId, server.kMachine);
            UPDRAFT_TRY(feed.over(), 10000);
            return feed.text();
        };

        for (const bool ordinary : { false, true })
        {
            say(server.byPerson(), ordinary);

            OutputFeed feed(&client);

            UPDRAFT_COMPARE(shown(feed), QString());
            REQUIRE(!feed.sealNote().contains("Opened"));
        }

        // Without a mark: it calls the script a job for packages, whose output is clear text.
        {
            const std::lock_guard lock(server.mutex());

            server.marked = false;
            server.action = "packages";
        }

        PrivateScripts another(&client);

        another.setTrust(server.fleet.trust());

        OutputFeed feed(&client);

        UPDRAFT_COMPARE(shown(feed), QString());
    }

    // What automation signed is read as the server opened it, and says so; also when who signs is known only later.
    void whatTheServerOpenedSaysSo()
    {
        saved({});

        test::MarkedCommand server;
        server.envelope = server.byAutomation();
        QtFleetClient client;
        PrivateScripts scripts(&client);

        REQUIRE(client.setSession(QUrl(QString::fromStdString(server.serve())), ::updraft::test::AdminSession::get())
                    .isEmpty());

        OutputFeed feed(&client);
        ResultsDesk desk(&client);
        ResultsWindows windows(&client, &desk);

        feed.show(server.kId, server.kMachine);
        desk.open({ server.kId });

        const auto settled = [&]
        {
            return feed.over() && windows.count() == 1 && windows.board()->report().rows.size() == 1 &&
                   !windows.board()->working();
        };

        UPDRAFT_TRY(settled(), 20000);
        UPDRAFT_COMPARE(feed.text(), QString());
        REQUIRE(!windows.board()->text().contains(server.kInvented));
        scripts.setTrust(server.fleet.trust());
        UPDRAFT_TRY(settled() && feed.text().contains(server.kInvented) &&
                        windows.board()->text().contains(server.kInvented),
                    20000);
        REQUIRE(feed.sealNote().startsWith("Opened by the fleet server"));
        UPDRAFT_COMPARE(feed.sealTone(), int(ui_style::Tone::Neutral));
        REQUIRE(windows.board()->sealNote().contains("opened by the fleet server"));
        ScriptWorld::look(windows.window(), "sealed-3-opened-by-server");

        // Clear text of what may be a script, and nothing that shows it.
        {
            const std::lock_guard lock(server.mutex());

            server.marked = false;
            server.ordinary = true;
            server.action = "packages";
            server.envelope.clear();
        }

        QtFleetClient another;
        PrivateScripts others(&another);

        others.setTrust(server.fleet.trust());
        REQUIRE(another.setSession(client.server(), ::updraft::test::AdminSession::get()).isEmpty());

        OutputFeed unproven(&another);

        unproven.show(server.kId, server.kMachine);
        UPDRAFT_TRY(unproven.over(), 10000);
        REQUIRE((unproven.text().contains(server.kInvented) && unproven.sealNote().contains("can't be checked")));
        UPDRAFT_COMPARE(unproven.sealTone(), int(ui_style::Tone::Warning));

        ResultsDesk doubt(&another);
        ResultsWindows doubts(&another, &doubt);

        doubt.open({ server.kId });
        UPDRAFT_TRY(doubts.count() == 1 && doubts.board()->text().contains(server.kInvented) &&
                        !doubts.board()->working(),
                    20000);
        REQUIRE(doubts.board()->sealNote().contains("can't be checked"));
        ScriptWorld::look(doubts.window(), "sealed-4-unproven");
    }
};

UPDRAFT_CASE(TstSealedQuick, whoCanReadIt)
UPDRAFT_CASE(TstSealedQuick, aMarkIsNotBelieved)
UPDRAFT_CASE(TstSealedQuick, whatTheServerOpenedSaysSo)
