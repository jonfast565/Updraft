#pragma once
#include "Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Time.h"
#include "updraft/certs/Issuer.h"
#include "updraft/model/Trust.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::test {

// A throwaway fleet: a root, accounts with real certificates, and the signed trust file. `TestFleet f; f.person("alex", {"release"});`
class TestFleet {
public:
    using KeyPair = base::Crypto::KeyPair;
    static constexpr std::chrono::hours kDay{24};

    explicit TestFleet(base::TimePoint now = base::Time::now()) : start(std::chrono::floor<std::chrono::seconds>(now) - std::chrono::minutes(5)), rootPair(base::Crypto::generateKeyPair())
    {
        file.serial = 1;
        file.issued = start;
        std::string why;
        auto c = certs::Issuer::makeRoot("Test fleet", rootPair.secretKey, {start, start + 3650 * kDay}, &why);
        REQUIRE_MESSAGE(c, why);
        root.push_back(*c);
    }

    std::chrono::hours lasts = 90 * kDay;   // how long the certificates made from here on are good for
    // Returns the secret key of the new account.
    std::string person(const std::string &id, std::vector<std::string> may, const std::string &label = {}) { return add(id, Account::Kind::Person, std::move(may), label); }
    std::string service(const std::string &id, std::vector<std::string> may, const std::string &label = {}) { return add(id, Account::Kind::Service, std::move(may), label); }

    // The same for a key that is there already.
    void enter(const std::string &id, Account::Kind kind, std::vector<std::string> may, const std::string &label, const KeyPair &pair)
    {
        Account a;
        a.id = id;
        a.label = label;
        a.kind = kind;
        a.may = std::move(may);
        file.accounts.push_back(std::move(a));
        certify(id, lasts, pair);
    }
    // One more certificate for an account, with a key of its own.
    std::string certify(const std::string &id, std::chrono::hours days = 90 * kDay, const KeyPair &pair = base::Crypto::generateKeyPair())
    {
        account(id).certificates.push_back(certificate(account(id), pair, {start, start + days}).forTrustFile());
        return pair.secretKey;
    }
    certs::Certificate certificate(const Account &a, const KeyPair &pair, certs::Issuer::Validity v) const
    {
        std::string why;
        const auto issuer = certs::Issuer::with(root.front(), rootPair.secretKey, &why);
        const auto request = certs::Request::parse(certs::Request::make(a.id, pair.secretKey), &why);
        REQUIRE_MESSAGE((issuer && request), why);
        const bool service = a.kind == Account::Kind::Service;
        const auto c = issuer->issue(*request, {service ? certs::Certificate::Kind::Service : certs::Certificate::Kind::Person, v, service && !a.allows(Right::kRelease)}, &why);
        REQUIRE_MESSAGE(c, why);
        return *c;
    }
    Account &account(const std::string &id)
    {
        for (Account &a : file.accounts) if (a.id == id) return a;
        FAIL("no account " << id);
        return file.accounts.front();
    }

    std::string json() const { return file.dump(); }
    std::string sig() const { return Signatures::file(DocumentKind::Trust, json(), rootPair.secretKey); }
    // The two files updraftctl goes by, in `folder`, and the variables that name them.
    void tell(const std::string &folder, base::Environment *env) const
    {
        base::Fs::makeDirs(folder);
        const std::pair<const char *, std::string> files[] = {{"root.pem", root.front().pem()}, {"trust.json", json()}, {"trust.json.sig", sig()}};
        for (const auto &[name, text] : files) REQUIRE(base::Fs::writeFileAtomic(folder + "/" + name, text));
        env->insert("UPDRAFT_ROOT", folder + "/root.pem");
        env->insert("UPDRAFT_TRUST", folder + "/trust.json");
    }
    // What a machine of this fleet trusts once it has the file.
    Trust trust() const
    {
        Trust t(root.front().key(), certs::Certificate::checkedBy(root.front()));
        std::string why;
        const auto taken = t.take(json(), sig(), &why);
        REQUIRE_MESSAGE(taken == Trust::Taken::Changed, why);
        return t;
    }

    base::TimePoint start;             // a little before now: everything is valid from here on
    KeyPair rootPair;
    std::vector<certs::Certificate> root;   // one
    TrustFile file;

private:
    std::string add(const std::string &id, Account::Kind kind, std::vector<std::string> may, const std::string &label)
    {
        const KeyPair pair = base::Crypto::generateKeyPair();
        enter(id, kind, std::move(may), label, pair);
        return pair.secretKey;
    }
};

} // namespace updraft::test
