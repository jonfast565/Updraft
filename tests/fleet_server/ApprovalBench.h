// +--------------------------------------------------------------------------------------------------+
// | File:        ApprovalBench.h                                                                     |
// | Description: A server that hands out a folder, and the fleet whose root is somewhere else.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A fleet server that signs, the folder it hands out, and the fleet whose root is somewhere else, for the suites.
#include "../accounts/AccountsServer.h"
#include "support/TempDir.h"
#include "support/TestFleet.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/certs/RenewalRound.h"
#include "updraft/publish/Destination.h"
#include "updraft/publish/PolicyPublisher.h"
#include "updraft/publish/TrustFiles.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <string>

namespace updraft::test
{

// A server that hands out a folder, and the fleet whose root is somewhere else.
struct ApprovalBench
{
    test::TempDir dir;
    std::string updates = dir.path() + "/updates";
    std::string keys = dir.path() + "/signer";
    std::string rootFile = dir.path() + "/root.pem";
    std::string tokens = dir.path() + "/fleet.sqlite";
    std::string admin;
    TestFleet fleet;
    std::string alex = fleet.person("alex", { "release", "policy" });
    std::string approveAs = "server-berlin";
    std::string automateAs; // for open(): "" = no automation
    bool mcp = false;
    int oldClientsPort = -1;
    Repository::Options repository;
    ReleaseFollower::Options follower
    {
        "http://127.0.0.1:1"
    }; // never the real GitHub
    std::size_t maxRequest = 0; // 0 = as it is
    std::string shelf;          // where it keeps files that are on their way; "" = its own place
    std::unique_ptr<AccountsServer> s;

    ApprovalBench()
    {
        REQUIRE(base::Fs::makeDirs(updates));
        REQUIRE(base::Fs::writeFileAtomic(rootFile, fleet.root.front().pem()));
        REQUIRE(base::Fs::writeFileAtomic(updates + "/trust.json", fleet.json()));
        REQUIRE(base::Fs::writeFileAtomic(updates + "/trust.json.sig", fleet.sig()));
        open();
        s->add("ada", accounts::Role::Admin);
        admin = s->token("ada");
        s->enroll(admin);
    }

    void publishFleet() // what the root says now, beside what the server's own round put there
    {
        std::string why;
        const auto there = TrustFile::parse(*base::Fs::readFile(updates + "/trust.json", 1 << 20), &why);

        REQUIRE_MESSAGE(there, why);

        for (const Account& a : there->accounts)
        {
            if (!fleet.file.find(a.id))
            {
                fleet.file.accounts.push_back(a);
            }
        }

        fleet.file.serial = there->serial + 1;
        REQUIRE(base::Fs::writeFileAtomic(updates + "/trust.json", fleet.json()));
        REQUIRE(base::Fs::writeFileAtomic(updates + "/trust.json.sig", fleet.sig()));
    }

    void open() // again: it starts from what is on the disk
    {
        s = std::make_unique<AccountsServer>(tokens);
        s->answersCodes = true;
        s->options().updates.folder = updates;
        s->options().rootFile = rootFile;
        s->options().approver = { approveAs, keys };

        if (!automateAs.empty())
        {
            s->options().automation = { automateAs, dir.path() + "/automation" };
        }

        s->options().mcp = mcp;
        s->options().oldClientsPort = oldClientsPort;
        s->options().repository = repository;
        s->options().follower = follower;

        if (maxRequest)
        {
            s->options().http.maxRequest = maxRequest;
        }

        if (!shelf.empty())
        {
            s->options().files.folder = shelf;
            s->options().files.keepFree = 0;
        }

        s->start();
    }

    AccountsServer::Answer post(const std::string& path, const base::Json& body)
    {
        return s->call("POST", path, admin, body);
    }

    base::Json approver() { return s->call("GET", "/admin/signer", admin).body["signer"]; }

    certs::RenewalRound round()
    {
        std::string why;
        const auto answer = s->call("GET", "/admin/requests", admin);
        auto parsedRound = certs::RenewalRound::parse(answer.body, &why);

        REQUIRE_MESSAGE(parsedRound, (why + answer.text));
        return *parsedRound;
    }

    certs::Issuer root() const
    {
        std::string why;

        return *certs::Issuer::with(fleet.root.back(), fleet.rootPair.secretKey, &why);
    }

    static certs::Issuer::Validity days(int n)
    {
        const auto from = std::chrono::floor<std::chrono::seconds>(base::Time::now()) - std::chrono::minutes(5);

        return { from, from + n * std::chrono::hours(24) };
    }

    // Where the root is: what waits is looked at, changed by `f`, and goes back.
    AccountsServer::Answer atTheRoot(const std::function<void(const certs::RenewalRound&, certs::TrustEditor&)>& f)
    {
        const certs::RenewalRound renewalRound = round();
        std::string why;
        auto edited = renewalRound.edit(root(), certs::Certificate::trustIn(fleet.root.front()), &why);

        REQUIRE_MESSAGE(edited, why);
        f(renewalRound, *edited);

        const auto next = edited->finish(base::Time::now(), &why);

        REQUIRE_MESSAGE(next, why);
        return post("/admin/trust", renewalRound.answer(*next, renewalRound.roots));
    }

    void admit(int lasts = 90)
    {
        const auto approveRequest = [&](const certs::RenewalRound& r, certs::TrustEditor& e)
        {
            REQUIRE(r.requests.size() == 1);
            UPDRAFT_COMPARE(e.add(r.requests[0].request(),
                                  { Account::Kind::Service, "Berlin", { "policy", "settings", "software" }, {} },
                                  days(lasts)),
                            std::string());
        };

        const auto one = atTheRoot(approveRequest);

        REQUIRE_MESSAGE(one.status == 200, one.text);
    }

    publish::PolicyFile policy() const
    {
        return
        {
            base::Fs::readFile(updates + "/channels.json", 1 << 20).value_or(""),
            base::Fs::readFile(updates + "/channels.json.sig", 1 << 20).value_or("")
        };
    }

    std::string base() const
    {
        const auto currentPolicy = policy();

        return currentPolicy.json.empty() ? std::string() : base::Crypto::sha256Hex(currentPolicy.json);
    }

    static base::Json promote(const std::string& version)
    {
        return base::Json(base::Json::Array
        {
            base::Json().set("do", "promote").set("product", "app").set("channel", "stable").set("version", version)
        });
    }

    AccountsServer::Answer change(const base::Json& changes)
    {
        return post("/admin/policy", base::Json().set("base", base()).set("changes", changes));
    }

    Trust now() const // what a machine of this fleet trusts
    {
        Trust trust = certs::Certificate::trustIn(fleet.root.front());
        std::string why;

        trust.take(*base::Fs::readFile(updates + "/trust.json", 1 << 20),
                   *base::Fs::readFile(updates + "/trust.json.sig", 1 << 20), &why,
                   base::Fs::readFile(updates + "/roots.json", 1 << 20).value_or(""));
        return trust;
    }

    // What a machine set up with the first root makes of the published policy.
    std::string machineSays() const
    {
        Trust trust = certs::Certificate::trustIn(fleet.root.front());
        std::string why;
        const auto roots = base::Fs::readFile(updates + "/roots.json", 1 << 20);

        trust.take(*base::Fs::readFile(updates + "/trust.json", 1 << 20),
                   *base::Fs::readFile(updates + "/trust.json.sig", 1 << 20), &why, roots.value_or(""));

        const auto currentPolicy = policy();

        return trust.verifyPolicy(currentPolicy.json, currentPolicy.signature, std::string(32, 'a'), base::Time::now());
    }

    bool recorded(const std::string& event, const std::string& part)
    {
        const base::Json entries = s->call("GET", "/admin/audit?limit=200", admin).body["entries"];

        const auto matches = [&](const base::Json& e)
        {
            return e["event"].asString() == event && base::Text::contains(e.dump(), part);
        };

        return std::any_of(entries.array().begin(), entries.array().end(), matches);
    }
};

} // namespace updraft::test
