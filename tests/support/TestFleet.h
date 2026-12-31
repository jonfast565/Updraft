// +--------------------------------------------------------------------------------------------------+
// | File:        TestFleet.h                                                                         |
// | Description: A throwaway fleet: a root, accounts with real certificates, and the signed trust    |
// |              file.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Compare.h"
#include "Current.h"
#include "Main.h"
#include "Rows.h"
#include "Skip.h"
#include "Suite.h"
#include "Teardowns.h"
#include "Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Time.h"
#include "updraft/certs/Issuer.h"
#include "updraft/model/CarriedProof.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/Trust.h"
#include "Wait.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::test
{

// A throwaway fleet: a root, accounts with real certificates, and the signed trust file. `TestFleet f; f.person("alex",
// {"release"});`
class TestFleet
{
public:
    using KeyPair = base::Crypto::KeyPair;
    static constexpr std::chrono::hours kDay{ 24 };

    explicit TestFleet(base::TimePoint now = base::Time::now())
        : TestFleet(base::Crypto::generateKeyPair(), now)
    {}

    // With a root key that something else knows already.
    explicit TestFleet(const KeyPair& rootKey, base::TimePoint now = base::Time::now())
        : start(std::chrono::floor<std::chrono::seconds>(now) - std::chrono::minutes(5)),
          rootPair(rootKey)
    {
        file.serial = 1;
        file.issued = start;

        std::string why;
        auto otherRoot =
            certs::Issuer::makeRoot("Test fleet", rootPair.secretKey, { start, start + 3650 * kDay }, &why);

        REQUIRE_MESSAGE(otherRoot, why);
        root.push_back(*otherRoot);
    }

    std::chrono::hours lasts = 90 * kDay; // how long the certificates made from here on are good for

    // Returns the secret key of the new account.
    std::string person(const std::string& id, std::vector<std::string> may, const std::string& label = {})
    {
        return add(id, Account::Kind::Person, std::move(may), label);
    }

    std::string service(const std::string& id, std::vector<std::string> may, const std::string& label = {})
    {
        return add(id, Account::Kind::Service, std::move(may), label);
    }

    // Its certificate can't last longer than 30 days: a fleet with a fixed date gives the day it begins.
    std::string automation(const std::string& id, std::vector<std::string> may, std::vector<std::string> machines,
                           std::optional<base::TimePoint> from = {})
    {
        Account currentAccount;
        currentAccount.id = id;
        currentAccount.kind = Account::Kind::Automation;
        currentAccount.may = std::move(may);
        currentAccount.allMachines = false;
        currentAccount.machines = std::move(machines);

        file.accounts.push_back(std::move(currentAccount));

        const auto pair = base::Crypto::generateKeyPair();
        const auto begins = from.value_or(start);

        account(id).certificates.push_back(
            certificate(account(id), pair, { begins, begins + Account::lasts(Account::Kind::Automation) })
                .forTrustFile());
        return pair.secretKey;
    }

    // The same for a key that is there already.
    void enter(const std::string& id, Account::Kind kind, std::vector<std::string> may, const std::string& label,
               const KeyPair& pair)
    {
        Account currentAccount;
        currentAccount.id = id;
        currentAccount.label = label;
        currentAccount.kind = kind;
        currentAccount.may = std::move(may);

        file.accounts.push_back(std::move(currentAccount));
        certify(id, lasts, pair);
    }

    // One more certificate for an account, with a key of its own.
    std::string certify(const std::string& id, std::chrono::hours days = 90 * kDay,
                        const KeyPair& pair = base::Crypto::generateKeyPair())
    {
        account(id).certificates.push_back(certificate(account(id), pair, { start, start + days }).forTrustFile());
        return pair.secretKey;
    }

    certs::Certificate certificate(const Account& a, const KeyPair& pair, certs::Issuer::Validity v) const
    {
        std::string why;
        const auto issuer = certs::Issuer::with(root.back(), rootPair.secretKey, &why);
        const auto request = certs::Request::parse(certs::Request::make(a.id, pair.secretKey), &why);

        REQUIRE_MESSAGE((issuer && request), why);

        const bool service = a.kind == Account::Kind::Service;
        const auto issued = issuer->issue(
            *request, { certs::Certificate::kindFor(a.kind), v, service && !a.allows(Right::kRelease) }, &why);

        REQUIRE_MESSAGE(issued, why);
        return *issued;
    }

    // What a fleet server gives a machine that joined; `secret`: that server's.
    certs::Certificate machine(const std::string& server, const std::string& secret, const std::string& id,
                               const std::string& key, std::chrono::hours days = 60 * kDay)
    {
        std::string why;
        const auto issuer = certs::Issuer::with(
            *certs::Certificate::parse(account(server).certificates.back().x509, &why), secret, &why);

        REQUIRE_MESSAGE(issuer, why);

        const auto issued = issuer->issueMachine(id, key, { start, start + days }, &why);

        REQUIRE_MESSAGE(issued, why);
        return *issued;
    }

    Account& account(const std::string& id)
    {
        for (Account& a : file.accounts)
        {
            if (a.id == id)
            {
                return a;
            }
        }

        FAIL("no account " << id);
        return file.accounts.front();
    }

    // The next root: the old one hands over, and the accounts get their certificates from the new one. Raise the serial
    // to publish it.
    void changeRoot()
    {
        std::string why;
        const auto next = base::Crypto::generateKeyPair();
        const auto otherRoot = certs::Issuer::makeRoot("Test fleet " + std::to_string(root.size() + 1), next.secretKey,
                                                       { start, start + 3650 * kDay }, &why);

        REQUIRE_MESSAGE(otherRoot, why);

        const auto from = certs::Issuer::with(root.back(), rootPair.secretKey, &why);
        const auto to = certs::Issuer::with(*otherRoot, next.secretKey, &why);

        why = from->handOver(*to, &chain);
        REQUIRE_MESSAGE(why.empty(), why);

        for (Account& a : file.accounts)
        {
            for (AccountCertificate& listed : a.certificates)
            {
                const auto again = to->reissue(*certs::Certificate::parse(listed.x509, &why), &why);

                REQUIRE_MESSAGE(again, why);
                listed = again->forTrustFile();
            }
        }

        root.push_back(*otherRoot);
        rootPair = next;
    }

    std::string roots() const { return chain.steps().empty() ? std::string() : chain.dump(); }

    std::string json() const { return file.dump(); }

    std::string sig() const { return Signatures::file(DocumentKind::Trust, json(), rootPair.secretKey); }

    CarriedProof::Files carried() const
    {
        return { json(), sig(), roots() };
    } // what a signature for an installer brings along

    // The two files updraftctl goes by, in `folder`, and the variables that name them.
    void tell(const std::string& folder, base::Environment* env) const
    {
        base::Fs::makeDirs(folder);

        const std::pair<const char*, std::string> files[] =
        {
            {
                "root.pem",
                root.front().pem()
            },
            {
                "trust.json",
                json()
            },
            {
                "trust.json.sig",
                sig()
            }
        };

        for (const auto& [name, text] : files)
        {
            REQUIRE(base::Fs::writeFileAtomic(folder + "/" + name, text));
        }

        env->insert("UPDRAFT_ROOT", folder + "/root.pem");
        env->insert("UPDRAFT_TRUST", folder + "/trust.json");
    }

    // What a machine of this fleet trusts once it has the file.
    Trust trust() const
    {
        Trust currentTrust = certs::Certificate::trustIn(root.front());
        std::string why;
        const auto taken = currentTrust.take(json(), sig(), &why, roots());

        REQUIRE_MESSAGE(taken == Trust::Taken::Changed, why);
        return currentTrust;
    }

    base::TimePoint start; // a little before now: everything is valid from here on
    KeyPair rootPair;
    std::vector<certs::Certificate> root; // the one machines are set up with, then those that followed
    RootChain chain;
    TrustFile file;

private:
    std::string add(const std::string& id, Account::Kind kind, std::vector<std::string> may, const std::string& label)
    {
        const KeyPair pair = base::Crypto::generateKeyPair();

        enter(id, kind, std::move(may), label, pair);
        return pair.secretKey;
    }
};

} // namespace updraft::test
