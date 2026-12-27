// Accounts with what the rest of the server does: the record names who acted, and screen sharing belongs to a person.
#include "AccountsServer.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/fleet/AuditPage.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/DesktopGrant.h"

using namespace updraft;
using accounts::Role;
using base::Json;
using test::AccountsServer;

class TstAccountsJoined
{
    const base::Crypto::KeyPair m_keys = base::Crypto::generateKeyPair();
    std::int64_t m_serial = 0;

    static void withRelay(AccountsServer& s)
    {
        s.options().desk.port = 0;
        s.start();
    }

    // Asks for a session as `token`; the session's id.
    std::string ask(AccountsServer& s, const std::string& token)
    {
        fleet::DesktopGrant g;
        g.session = fleet::DesktopGrant::newSession();
        g.viewerKey = base::Crypto::randomBytes(32);
        g.relay = "wss://fleet.example.com:8445";
        auto built = fleet::CommandBuilder::buildDesktop(g, AccountsServer::kMachine, base::Time::now(), m_serial, 15);
        REQUIRE_MESSAGE(built.command, built.error.c_str());
        m_serial = built.command->serial;
        built.command->account = "jon";
        const auto a = s.call("POST", "/admin/commands", token,
                              *Json::parse(fleet::CommandSigner::sign(*built.command, m_keys.secretKey)));
        REQUIRE_MESSAGE(a.status == 200, a.text.c_str());
        return g.session;
    }

    static int ticket(AccountsServer& s, const std::string& token, const std::string& session)
    {
        const auto a = s.call("POST", "/admin/desk/ticket", token, Json().set("session", session));
        REQUIRE((a.status == 200) == !a.body["ticket"].asString().empty());
        return a.status;
    }

    // The relay closes what has ended within a second or so.
    static bool ended(AccountsServer& s)
    {
        const auto done = [&]
        {
            return s.server().desk().sessions() == 0;
        };

        return test::Wait::waitFor(done, 5000);
    }

public:
    void aDesktopBelongsToWhoAskedForIt()
    {
        AccountsServer s;
        withRelay(s);

        for (const char* name : { "olive", "oscar" })
        {
            s.add(name, Role::Operator);
        }

        s.add("vera", Role::Viewer);
        const std::string olive = s.token("olive");
        const std::string oscar = s.token("oscar");
        const std::string vera = s.token("vera");
        const std::string again = s.token("olive");
        const std::string session = ask(s, olive);
        UPDRAFT_COMPARE(ticket(s, olive, session), 200);
        UPDRAFT_COMPARE(ticket(s, oscar, session), 404);
        UPDRAFT_COMPARE(ticket(s, again, session), 404); // the same person, but another sign-in
        UPDRAFT_COMPARE(ticket(s, "shared", session), 404);
        UPDRAFT_COMPARE(ticket(s, vera, session), 403);
        UPDRAFT_COMPARE(ticket(s, "", session), 401);
        UPDRAFT_COMPARE(ticket(s, olive, fleet::DesktopGrant::newSession()), 404);
        UPDRAFT_COMPARE(ticket(s, "shared", ask(s, "shared")), 200);
    }

    void aDesktopEndsWithTheAccess()
    {
        AccountsServer s;
        withRelay(s);
        s.add("root", Role::Admin);
        const std::string id = s.add("olive", Role::Operator);
        const std::string root = s.token("root");
        const auto change = [&](const Json& body)
        {
            UPDRAFT_COMPARE(s.call("PUT", "/admin/accounts/" + id, root, body).status, 200);
        };

        ask(s, s.token("olive"));
        UPDRAFT_COMPARE(s.server().desk().sessions(), std::size_t(1));
        change(Json().set("role", "viewer"));
        REQUIRE(ended(s));
        change(Json().set("role", "operator"));

        ask(s, s.token("olive"));
        change(Json().set("enabled", false));
        REQUIRE(ended(s));
        change(Json().set("enabled", true));

        const std::string olive = s.token("olive");
        const std::string other = s.token("olive");
        const std::string session = ask(s, olive);
        UPDRAFT_COMPARE(s.call("DELETE", "/admin/session", other).status,
                        200); // her other sign-in ends: this one goes on
        UPDRAFT_COMPARE(ticket(s, olive, session), 200);
        UPDRAFT_COMPARE(s.call("DELETE", "/admin/session", olive).status, 200);
        REQUIRE(ended(s));

        ask(s, s.token("olive")); // from now on she owes a second factor, and may do nothing until it is set up
        UPDRAFT_COMPARE(s.call("PUT", "/admin/settings", root, Json().set("require_2fa_operator", true)).status, 200);
        REQUIRE(ended(s));

        ask(s, "shared");
        UPDRAFT_COMPARE(s.call("PUT", "/admin/settings", root, Json().set("shared_token", false)).status, 200);
        REQUIRE(ended(s));
    }

    void theRecordNamesWhoActed()
    {
        AccountsServer s;
        withRelay(s);
        s.add("root", Role::Admin);
        s.add("olive", Role::Operator);
        const std::string vera = (s.add("vera", Role::Viewer), s.token("vera"));
        const std::string olive = s.token("olive");
        const std::string root = s.token("root");
        ask(s, olive);
        ask(s, "shared");
        UPDRAFT_COMPARE(s.call("PUT", "/admin/rules", olive, Json().set("rules", Json::Array{})).status, 200);
        UPDRAFT_COMPARE(s.call("PUT", "/admin/rules", vera, Json().set("rules", Json::Array{})).status, 403);

        for (int i = 0; i < 3; ++i)
        {
            UPDRAFT_COMPARE(s.signIn("olive", "not the password").status, 401);
        }

        UPDRAFT_COMPARE(s.call("PUT", "/admin/settings", root, Json().set("shared_token", true)).status, 200);

        const auto page = fleet::AuditPage::fromJson(s.call("GET", "/admin/audit?after=0&limit=500", olive).body);
        REQUIRE(page);
        const auto has = [&](const std::string& event, const std::string& part)
        {
            const auto matches = [&](const fleet::AuditEntry& e)
            {
                return e.event == event && e.details().find(part) != std::string::npos;
            };

            return std::ranges::any_of(page->entries, matches);
        };

        REQUIRE(has("command-pushed", ", by olive"));
        REQUIRE(has("command-pushed", ", by shared admin token"));
        REQUIRE(has("rules-changed", ", by olive"));
        REQUIRE(has("request-refused", ", by vera"));
        REQUIRE(has("sign-in", "olive"));
        REQUIRE(has("sign-in-failed", "olive"));

        const std::string all = page->toJson().dump();
        for (const std::string& secret :
        {
            olive, root, vera, std::string(AccountsServer::kPassword), std::string("not the password"),
            std::string("127.0.0.1")
        })
        {
            REQUIRE(all.find(secret) == std::string::npos);
        }

        UPDRAFT_COMPARE(s.call("GET", "/admin/audit", vera).status, 403);
    }
};

UPDRAFT_CASE(TstAccountsJoined, aDesktopBelongsToWhoAskedForIt)
UPDRAFT_CASE(TstAccountsJoined, aDesktopEndsWithTheAccess)
UPDRAFT_CASE(TstAccountsJoined, theRecordNamesWhoActed)
