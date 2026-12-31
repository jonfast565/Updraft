// +--------------------------------------------------------------------------------------------------+
// | File:        AccountsServer.h                                                                    |
// | Description: An in-process fleet server with accounts for the tests, with cheap password hashes  |
// |              and a clock they move.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The fleet server with accounts, for the suites: in process on an ephemeral loopback port, the cheapest password
// hashes, and a clock the suite moves. Every name and password in here is made up for the tests.
#include "FleetServer.h"
#include "support/Compare.h"
#include "support/Current.h"
#include "support/Fetch.h"
#include "support/Main.h"
#include "support/Rows.h"
#include "support/Skip.h"
#include "support/Suite.h"
#include "support/Teardowns.h"
#include "support/Test.h"
#include "support/TestAdmin.h"
#include "support/TestMachines.h"
#include "support/Wait.h"
#include "updraft/accounts/AccountRules.h"
#include "updraft/base/Base32.h"
#include "updraft/base/Base64Url.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Origin.h"
#include "updraft/base/PasswordHash.h"
#include "updraft/base/Totp.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::test
{

class AccountsServer
{
public:
    using Json = base::Json;
    static constexpr const char* kPassword = "made up for tests";
    static constexpr const char* kMachine = "0123456789abcdef0123456789abcdef";

    explicit AccountsServer(const std::string& dataFile = {}, const std::string& dbUrl = {})
    {
        m_options.dataFile = dataFile;
        m_options.dbUrl = dbUrl;
        m_options.follower.api = "http://127.0.0.1:1"; // never the real GitHub

        auto& otherAccounts = m_options.accounts;
        otherAccounts.passwordCost = base::PasswordHash::cheapest();

        otherAccounts.now = [this]
        {
            return clock.load();
        };

        otherAccounts.clock = [this]
        {
            return std::chrono::milliseconds(clock.load() * 1000);
        };

        otherAccounts.events = [this](const accounts::AccountEvent& e)
        {
            std::lock_guard guard(m_eventsLock);

            m_events.push_back(e);
        };
    }

    FleetServer::Options& options() { return m_options; } // before start()

    void start()
    {
        if (auto& sso = m_options.accounts.sso; sso && sso->publicUrl.empty())
        {
            // a sign-in is tied to the address, so it is chosen first
            const auto ignoreRequest = [](const http::ResponderPtr&, const http::Request&) {};
            http::HttpServer probe({}, ignoreRequest);
            std::string none;

            REQUIRE(probe.start(&none));
            m_options.http.port = probe.port();
            sso->publicUrl = "http://127.0.0.1:" + std::to_string(probe.port());
        }

        m_server = std::make_unique<FleetServer>(m_options);

        std::string why;

        REQUIRE_MESSAGE(m_server->start(&why), why.c_str());
        updraft::test::TestMachines::of(*m_server);
    }

    void stop() { m_server.reset(); }

    FleetServer& server() { return *m_server; }

    // An admin who is signed in, for what a suite looks up or changes on the side. It counts as an admin with a
    // password.
    std::string anAdmin()
    {
        TestAdmin::of(*m_server);
        return TestAdmin::kToken;
    }

    std::string base() const { return "http://127.0.0.1:" + std::to_string(m_server->port()); }

    // The steps of a company sign-in as the console makes them for this server.
    std::string verifier() const
    {
        return base::Base64Url::encode(base::Crypto::randomBytes(32)) + "." + base::Origin::digest(base());
    }

    std::string redirect(int port = 45678) const
    {
        return "http://127.0.0.1:" + std::to_string(port) + "/callback/" + base::Origin::tag(base());
    }

    struct Answer
    {
        int status;
        Json body;
        std::string text;
    };

    Answer call(const std::string& method, const std::string& path, const std::string& token,
                const Json& body = Json::Object())
    {
        const Answer answer = once(method, path, token, body);
        if (!answersCodes || answer.status != 403 || !answer.body["confirm"].asBool())
        {
            return answer;
        }

        REQUIRE(confirm(token).status == 200);
        return once(method, path, token, body);
    }

    bool answersCodes = false; // call() does as the console does: the code when it is asked for, then the same again

    // The second factor of whoever is signed in with `token`, for what makes the server sign.
    Answer confirm(const std::string& token)
    {
        return once("POST", "/admin/session/confirm", token,
                    Json().set("code", freshCode(once("GET", "/admin/session", token, {}).body["user"].asString())));
    }

    // A code this account has not used yet; the clock moves when it has to.
    std::string freshCode(const std::string& user)
    {
        std::string secret;
        std::int64_t last = 0;

        const auto readSecret = [&]
        {
            const auto& store = m_server->accounts().store();
            const auto found = store.byName(user);

            REQUIRE((found && found->secondFactor()));
            secret = found->totpSecret;
            last = store.lastStep(found->id);
        };

        m_server->exclusively(readSecret);
        clock = std::max(clock.load(), (last + 1) * 30);
        return code(secret);
    }

    Answer once(const std::string& method, const std::string& path, const std::string& token, const Json& body)
    {
        const auto result = Fetch::run(method, base() + path, token, method == "GET" ? std::string() : body.dump());

        return { result.status, Json::parse(result.body).value_or(Json()), result.body };
    }

    std::string add(const std::string& name, accounts::Role role, bool mustChange = false)
    {
        std::string id;
        std::string why;

        const auto addAccount = [&]
        {
            const auto now = [this]
            {
                return clock.load();
            };

            accounts::AccountAdmin admin(m_server->accounts().store(), {}, now);

            why = admin.create(
                { name, "", base::PasswordHash::make(kPassword, base::PasswordHash::cheapest()), role, mustChange },
                { "test", "" }, &id);
        };

        m_server->exclusively(addAccount);
        REQUIRE_MESSAGE(why.empty(), why.c_str());
        return id;
    }

    std::string admin(const std::function<std::string(accounts::AccountAdmin&)>& f)
    {
        std::string why;

        const auto changeAccounts = [&]
        {
            const auto now = [this]
            {
                return clock.load();
            };

            accounts::AccountAdmin accountAdmin(m_server->accounts().store(), {}, now);

            why = f(accountAdmin);
        };

        m_server->exclusively(changeAccounts);
        return why;
    }

    Answer signIn(const std::string& user, const std::string& password = kPassword, const std::string& device = {})
    {
        Json json;

        json.set("user", user).set("password", password).set("client", "tests");

        if (!device.empty())
        {
            json.set("device", device);
        }

        return call("POST", "/admin/session", {}, json);
    }

    std::string token(const std::string& user)
    {
        Answer answer = signIn(user);

        REQUIRE_MESSAGE(answer.status == 200, answer.text.c_str());

        if (answer.body["code_required"].asBool())
        {
            answer = once("POST", "/admin/session/code", {},
                          Json().set("challenge", answer.body["challenge"]).set("code", freshCode(user)));
        }

        REQUIRE_MESSAGE(answer.status == 200, answer.text.c_str());
        return answer.body["token"].asString();
    }

    // Turns the second factor on for a signed-in account; the raw secret.
    std::string enroll(const std::string& token, std::vector<std::string>* recovery = nullptr)
    {
        const Answer begun = call("POST", "/admin/session/two-factor", token, Json().set("password", kPassword));

        REQUIRE_MESSAGE(begun.status == 200, begun.text.c_str());

        const std::string secret = base::Base32::decode(begun.body["secret"].asString()).value();
        const Answer on = call("POST", "/admin/session/two-factor/confirm", token, Json().set("code", code(secret)));

        REQUIRE_MESSAGE(on.status == 200, on.text.c_str());

        if (recovery)
        {
            for (const Json& c : on.body["recovery_codes"].array())
            {
                recovery->push_back(c.asString());
            }
        }

        return secret;
    }

    std::string code(const std::string& secret, int stepsLater = 0) const
    {
        return base::Totp::code(secret, base::Totp::stepAt(clock) + stepsLater);
    }

    std::vector<accounts::AccountEvent> events() const
    {
        std::lock_guard guard(m_eventsLock);

        return m_events;
    }

    bool happened(const std::string& kind, const std::string& detailPart) const
    {
        for (const auto& e : events())
        {
            if (e.kind == kind && e.detail.find(detailPart) != std::string::npos)
            {
                return true;
            }
        }

        return false;
    }

    std::atomic<std::int64_t> clock{ 1'800'000'000 };

private:
    FleetServer::Options m_options;
    mutable std::mutex m_eventsLock;
    std::vector<accounts::AccountEvent> m_events;
    std::unique_ptr<FleetServer> m_server;
};

} // namespace updraft::test
