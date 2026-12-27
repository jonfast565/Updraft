// The trust file: who may tell a machine what to do. Everything the root did not say is refused.
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/model/Signatures.h"

using namespace updraft;
using base::Crypto;
using test::TestFleet;

class TstTrust
{
public:
    static std::string approvedBy(const std::string& secret, DocumentKind kind, const std::string& text)
    {
        return Signatures::file(kind, text, secret);
    }

    void rightsDecide()
    {
        TestFleet f;
        const auto alex = f.person("alex", { "release" });
        const auto server = f.service("server", { "policy", "software" });
        const Trust t = f.trust();
        const auto now = base::Time::now();
        CHECK_EQ(t.verifyRelease("m", approvedBy(alex, DocumentKind::Release, "m"), "aa", now), "");
        CHECK_EQ(t.verifyPolicy("p", approvedBy(server, DocumentKind::Policy, "p"), "aa", now), "");
        CHECK_EQ(t.verifyPolicy("p", approvedBy(alex, DocumentKind::Policy, "p"), "aa", now),
                 "alex may not approve this: it needs the right 'policy'");
        CHECK_EQ(t.verifyRelease("m", approvedBy(server, DocumentKind::Release, "m"), "aa", now),
                 "server may not approve this: it needs the right 'release'");
        // the root signs trust files and nothing else
        CHECK_EQ(t.verifyPolicy("p", approvedBy(f.rootPair.secretKey, DocumentKind::Policy, "p"), "aa", now),
                 "approved by a key this machine does not trust");
        CHECK_EQ(t.verifyRelease("m", approvedBy(f.rootPair.secretKey, DocumentKind::Release, "m"), "aa", now),
                 "approved by a key this machine does not trust");
        CHECK_EQ(t.approversOf(DocumentKind::Command, "c",
                               { *Signature::make(DocumentKind::Command, "c", f.rootPair.secretKey) }, now)
                     .error,
                 "approved by a key this machine does not trust");
        // one kind is never taken for another, though the same key may sign both
        f.account("alex").may = { "policy", "release" };
        f.file.serial = 2;
        const Trust both = f.trust();
        CHECK_EQ(both.verifyPolicy("x", approvedBy(alex, DocumentKind::Release, "x"), "aa", now),
                 "signature verification failed");
        CHECK_EQ(both.verifyPolicy("other", approvedBy(alex, DocumentKind::Policy, "x"), "aa", now),
                 "signature verification failed");
    }

    void scopeDecides()
    {
        TestFleet f;
        const auto server = f.service("berlin", { "policy" });
        f.account("berlin").allMachines = false;
        f.account("berlin").machines = { "aa", "bb" };
        const Trust t = f.trust();
        const std::string sig = approvedBy(server, DocumentKind::Policy, "p");
        CHECK_EQ(t.verifyPolicy("p", sig, "bb", base::Time::now()), "");
        CHECK_EQ(t.verifyPolicy("p", sig, "cc", base::Time::now()), "berlin may not approve for this machine");
    }

    void datesDecide()
    {
        TestFleet f;
        const auto alex = f.person("alex", { "release" }, "Alex from IT");
        const Trust t = f.trust();
        const std::string sig = approvedBy(alex, DocumentKind::Release, "m");
        CHECK(t.verifyRelease("m", sig, "aa", f.start + 89 * TestFleet::kDay).empty());
        CHECK(
            t.verifyRelease("m", sig, "aa", f.start + 90 * TestFleet::kDay).find("Alex from IT's certificate ended ") ==
            0);
        CHECK(t.verifyRelease("m", sig, "aa", f.start - TestFleet::kDay).find("this computer's clock is wrong") == 0);
        // a release the root vouches for outlives its signer
        f.file.keptReleases = { Crypto::sha256Hex("m") };
        f.file.accounts.clear();
        f.file.serial = 2;
        const Trust later = f.trust();
        CHECK_EQ(later.verifyRelease("m", sig, "aa", f.start + 900 * TestFleet::kDay), "");
        CHECK_EQ(later.verifyRelease("n", approvedBy(alex, DocumentKind::Release, "n"), "aa", base::Time::now()),
                 "approved by a key this machine does not trust");
        CHECK_NE(later.verifyPolicy("m", sig, "aa", base::Time::now()), "");
    }

    void onlyNewerFilesCount()
    {
        TestFleet f;
        f.person("alex", { "release" });
        const std::string first = f.json();
        const std::string firstSig = f.sig();
        Trust t = f.trust();
        std::string why;
        CHECK(t.take(first, firstSig, &why) == Trust::Taken::Same);
        f.file.revoked = { "alex" };
        f.file.accounts.clear();
        CHECK(t.take(f.json(), f.sig(), &why) == Trust::Taken::Refused);
        CHECK_EQ(why, "trust.json changed without a new serial");
        f.file.serial = 2;
        CHECK(t.take(f.json(), f.sig(), &why) == Trust::Taken::Changed);
        CHECK(t.take(first, firstSig, &why) == Trust::Taken::Same); // an old one brings nobody back
        CHECK(!t.file()->find("alex"));

        Trust again(f.root.front().key());
        again.restore(t.toJson());
        CHECK_EQ(again.problem(), "");
        CHECK_EQ(again.serial(), 2);
        TestFleet other;
        Trust fresh(other.root.front().key());
        fresh.restore(t.toJson()); // set up again with another root
        CHECK((fresh.problem().empty() && !fresh.file()));
        CHECK(fresh.take(f.json(), f.sig(), &why) == Trust::Taken::Refused);
        CHECK_EQ(why, "trust.json is not approved by this machine's root");
    }

    void aDamagedRecordTrustsNobody()
    {
        TestFleet f;
        const auto alex = f.person("alex", { "release" });
        Trust t(f.root.front().key());
        t.restore("unreadable");
        std::string why;
        CHECK(t.take(f.json(), f.sig(), &why) == Trust::Taken::Refused);
        CHECK_EQ(t.verifyRelease("m", approvedBy(alex, DocumentKind::Release, "m"), "aa", base::Time::now()),
                 "the record of trusted accounts is damaged");
        CHECK_EQ(Trust().verifyRelease("m", approvedBy(alex, DocumentKind::Release, "m"), "aa", base::Time::now()),
                 "no trust file yet");
    }

    static std::string problemAfter(const std::function<void(TestFleet&)>& change)
    {
        TestFleet f;
        f.person("alex", { "release", "command:run-script" });
        f.service("server", { "policy" });
        change(f);
        return f.file.problem();
    }

    void whatIsRefusedAsAWhole()
    {
        const auto change = [](TestFleet&) {};
        CHECK_EQ(problemAfter(change), "");
        const auto l1 = [](TestFleet& f)
        {
            f.account("server").may.push_back("command:run-script");
        };

        CHECK_EQ(problemAfter(l1), "server: a service can't hold command:run-script");
        const auto l2 = [](TestFleet& f)
        {
            f.account("server").may.push_back("command:made-up-later");
        };

        CHECK_EQ(problemAfter(l2), "server: a service can't hold command:made-up-later");
        const auto l3 = [](TestFleet& f)
        {
            f.account("server").may.push_back("grant");
        };

        CHECK_EQ(problemAfter(l3), "server: a service can't hold grant");
        const auto l4 = [](TestFleet& f)
        {
            f.account("server").may.push_back("release");
        };

        CHECK_EQ(problemAfter(l4), "server: one service can't hold release and policy");
        const auto l5 = [](TestFleet& f)
        {
            f.account("alex").may.push_back("activation");
        };

        CHECK_EQ(problemAfter(l5), "alex: a person can't hold activation");
        const auto l6 = [](TestFleet& f)
        {
            f.account("alex").certificates.push_back(f.account("server").certificates[0]);
        };

        CHECK_EQ(problemAfter(l6), "server: a key is listed twice");
        const auto l7 = [](TestFleet& f)
        {
            f.certify("alex");
            f.certify("alex");
        };

        CHECK_EQ(problemAfter(l7), "alex must have one certificate, or two while it is renewed");
        const auto l8 = [](TestFleet& f)
        {
            f.account("server").label = "ALEX";
        };

        CHECK_EQ(problemAfter(l8), "server: its name looks the same as another account's");
        const auto l9 = [](TestFleet& f)
        {
            f.file.revoked = { "alex" };
        };

        CHECK_EQ(problemAfter(l9), "alex was revoked: its id can't be used again");
        const auto l10 = [](TestFleet& f)
        {
            f.account("alex").id = "server";
        };

        CHECK_EQ(problemAfter(l10), "server is listed twice");
        TestFleet f;
        f.person("alex", { "release" });
        f.account("alex").certificates[0].key = f.rootPair.publicKey;
        Trust t(f.rootPair.publicKey);
        std::string why;
        CHECK(t.take(f.json(), f.sig(), &why) == Trust::Taken::Refused);
        CHECK_EQ(why, "trust.json is not valid: the root can't be an account");
    }

    // Automation signs without a person: the file as a whole is refused when it could do more than it may.
    void automationIsKeptSmall()
    {
        const auto after = [](const std::function<void(TestFleet&, Account&)>& change)
        {
            TestFleet f;
            f.person("alex", { "command:run-script" });
            f.automation("bot", { "command:run-script", "command:check-now" }, { "0011223344556677" });
            change(f, f.account("bot"));
            std::string why;

            const auto parsed = TrustFile::parse(f.json(), &why);
            if (parsed)
            {
                CHECK((parsed->find("bot")->kind == Account::Kind::Automation && parsed->dump() == f.json()));
            }

            return why;
        };

        const auto delay = [](TestFleet&, Account&) {};
        CHECK_EQ(after(delay), "");
        const auto l1 = [](TestFleet&, Account& a)
        {
            a.may.clear();
        };

        CHECK_EQ(after(l1),
                 ""); // one that is there and signs nothing
        const auto l2 = [](TestFleet&, Account& a)
        {
            a.allMachines = true;
            a.machines.clear();
        };

        CHECK(after(l2).find("never for all") != std::string::npos);
        const auto l3 = [](TestFleet&, Account& a)
        {
            a.machines.clear();
        };

        CHECK(!after(l3).empty());

        for (const char* more :
        {
            "policy", "release", "settings", "software", "grant", "enrol", "protected-settings", "unlimited-time",
            "command:terminal", "command:desktop", "command:manage", "command:macro", "command:local-account",
            "command:netboot", "command:vm", "command:fetch", "command:collect", "command:made-up-later",
            "a-right-of-tomorrow"
        })
        {
            const auto l4 = [&](TestFleet&, Account& a)
            {
                a.may.push_back(more);
            };

            CHECK_EQ(after(l4), std::string("bot: automation can't hold ") + more);
        }

        const auto l5 = [](TestFleet& f, Account& a)
        {
            a.certificates.clear();
            f.certify("bot", 32 * TestFleet::kDay);
        };

        CHECK_EQ(after(l5), "bot: a certificate of automation lasts at most 30 days");
        // Fifty machines, however many accounts they are spread over
        const auto many = [](int from, int to)
        {
            std::vector<std::string> out;

            for (int i = from; i < to; ++i)
            {
                out.push_back("00112233445566" + std::string(1, "0123456789abcdef"[i / 16]) +
                              std::string(1, "0123456789abcdef"[i % 16]));
            }

            return out;
        };

        const auto spread = [](const std::vector<std::string>& one, const std::vector<std::string>& two)
        {
            TestFleet f;
            f.automation("bot", { "command:check-now" }, one);

            if (!two.empty())
            {
                f.automation("bot-2", { "command:check-now" }, two);
            }

            std::string why;
            TrustFile::parse(f.json(), &why);
            return why;
        };

        CHECK_EQ(spread(many(0, 50), {}), "");
        CHECK(spread(many(0, 51), {}).find("at most 50 machines") != std::string::npos);
        CHECK_EQ(spread(many(0, 30), many(30, 50)), "");
        CHECK_EQ(spread(many(0, 50), many(10, 40)), ""); // the same ones
        CHECK(spread(many(0, 30), many(30, 51)).find("over all its accounts") != std::string::npos);
        std::string why;
        std::string other = []
        {
            TestFleet f;
            f.automation("bot", {}, { "0011223344556677" });
            return f.json();
        }();
        other.replace(other.find("\"automation\""), 12, "\"robot\"");
        CHECK(!TrustFile::parse(other, &why));
        CHECK_EQ(why, "bot: kind must be service, person or automation");
    }

    void automationIsNoSecondPerson()
    {
        TestFleet f;
        f.person("alex", { "command:run-script" });
        f.automation("bot", { "command:run-script" }, { "0011223344556677" });
        f.file.twoPersonActions = { "run-script" };
        CHECK_EQ(f.file.problem(), ""); // a warning: it must not stand in the way of a revocation
        CHECK_EQ(f.file.warnings(base::Time::now()),
                 (std::vector<std::string>
                 {
                     "run-script needs two people, and 1 may approve it",
                     "run-script needs two people, so bot can't approve it"
                 }));
    }

    // What must not stand in the way of an urgent revocation.
    void whatIsOnlyWarnedAbout()
    {
        TestFleet f;
        f.person("alex", { "command:run-script", "a-right-of-tomorrow" });
        f.service("server", { "policy", "another-new-one" });
        f.file.twoPersonActions = { "run-script", "an-action-of-tomorrow" };
        CHECK_EQ(f.file.problem(), "");
        const auto w = f.file.warnings(base::Time::now());
        CHECK_EQ(w.size(), 2u);
        CHECK_EQ(w.front(), "run-script needs two people, and 1 may approve it");
        CHECK_EQ(f.file.warnings(f.start + 200 * TestFleet::kDay).size(), 4u);
    }

    void certificatesMustMatch()
    {
        const auto refused = [](const std::function<void(TestFleet&)>& change)
        {
            TestFleet f;
            f.person("alex", { "release" });
            f.service("server", { "policy" });
            change(f);
            Trust t(f.root.front().key(), certs::Certificate::checkedBy(f.root.front()));
            std::string why;
            CHECK(t.take(f.json(), f.sig(), &why) == Trust::Taken::Refused);
            return why.substr(why.rfind(": ") + 2);
        };

        const auto l1 = [](TestFleet& f)
        {
            f.account("alex").certificates[0].until += TestFleet::kDay;
        };

        CHECK_EQ(refused(l1), "the trust file says something else about it");
        const auto l2 = [](TestFleet& f)
        {
            f.account("alex").certificates[0].key = Crypto::generateKeyPair().publicKey;
        };

        CHECK_EQ(refused(l2), "the trust file says something else about it");
        const auto l3 = [](TestFleet& f)
        {
            f.account("alex").id = "alexa";
        };

        CHECK_EQ(refused(l3), "it is for 'alex'");
        const auto l4 = [](TestFleet& f)
        {
            f.account("alex").kind = Account::Kind::Service;
        };

        CHECK_EQ(refused(l4), "it is of another kind");
        const auto l5 = [](TestFleet& f)
        {
            f.automation("bot", {}, { "0011223344556677" });
            f.account("bot").kind = Account::Kind::Person;
        };

        CHECK_EQ(refused(l5), "it is of another kind");
        const auto l6 = [](TestFleet& f)
        {
            TestFleet g;
            g.person("alex", {});
            f.account("alex").certificates = g.account("alex").certificates;
        };

        CHECK_EQ(refused(l6), "it was not issued by the root itself");
        const auto l7 = [](TestFleet& f)
        {
            f.account("alex").certificates[0].x509 = "nonsense";
        };

        CHECK_EQ(refused(l7), "it is not a certificate");
    }

    void twoCertificatesAreOneApprover()
    {
        TestFleet f;
        const auto old = f.person("alex", { "release" });
        const auto next = f.certify("alex");
        const Trust t = f.trust();

        const std::vector<Signature> both
        {
            *Signature::make(DocumentKind::Command, "c", old), *Signature::make(DocumentKind::Command, "c", next)
        };

        CHECK_EQ(t.approversOf(DocumentKind::Command, "c", both, base::Time::now()).approvers.size(), 1u);
    }

    void followsItsRoots()
    {
        TestFleet f;
        f.person("alex", { "release" });
        const Trust first = f.trust();
        std::string why;
        std::string older;
        std::string olderSig;

        for (int i = 0; i < 2; ++i)
        {
            f.changeRoot();
            ++f.file.serial;

            if (!i)
            {
                older = f.json();
                olderSig = f.sig();
            }
        }

        const auto taken = [&](Trust t, const std::string& roots)
        {
            return t.take(f.json(), f.sig(), &why, roots);
        };

        Trust t = first;
        REQUIRE(t.take(f.json(), f.sig(), &why, f.roots()) == Trust::Taken::Changed);
        CHECK((t.root() == f.root.back().key() && t.home() == f.root.front().key() && t.serial() == 3));
        // it is still so after a restart, and what is older is not believed again
        Trust again = certs::Certificate::trustIn(f.root.front());
        again.restore(t.toJson());
        CHECK((again.problem().empty() && again.root() == t.root() && again.serial() == 3));
        CHECK(again.take(older, olderSig, &why, f.roots()) == Trust::Taken::Refused);
        CHECK(again.root() == t.root());
        // no step without both signatures, no fork, and no way back
        const auto edited = [&](auto change)
        {
            auto o = *base::Json::parse(f.roots());
            auto steps = o["steps"].array();
            change(steps);
            return base::Json().set("format", 1).set("steps", base::Json(steps)).dump();
        };

        CHECK(taken(first, {}) == Trust::Taken::Refused);
        const auto edits = [](auto& s)
        {
            s.erase(s.begin());
        };

        CHECK(taken(first, edited(edits)) == Trust::Taken::Refused);
        const auto l1 = [](auto& s)
        {
            auto one = s[0]["signatures"].array();
            one.erase(one.begin());
            s[0].set("signatures", base::Json(one));
        };

        CHECK(taken(first, edited(l1)) == Trust::Taken::Refused);
        const auto l2 = [](auto& s)
        {
            auto one = s[0]["signatures"].array();
            one.pop_back();
            s[0].set("signatures", base::Json(one));
        };

        CHECK(taken(first, edited(l2)) == Trust::Taken::Refused);
        const auto l3 = [](auto& s)
        {
            s.push_back(s[0]);
        };

        CHECK(taken(first, edited(l3)) == Trust::Taken::Refused);
        // the chain alone moves nobody: a trust file of the root it knows is taken as ever
        TestFleet other;
        CHECK(taken(other.trust(), f.roots()) == Trust::Taken::Refused);
        // one that was set up with a root in the middle follows from there
        Trust middle = certs::Certificate::trustIn(f.root[1]);
        CHECK(middle.take(f.json(), f.sig(), &why, f.roots()) == Trust::Taken::Changed);
        // a small client reads the key alone
        Trust small(f.root.front().key());
        CHECK(small.take(f.json(), f.sig(), &why, f.roots()) == Trust::Taken::Changed);
        Trust kept(f.root.front().key());
        kept.restore(small.toJson());
        CHECK(kept.root() == f.root.back().key());
    }
};

UPDRAFT_CASE(TstTrust, rightsDecide)
UPDRAFT_CASE(TstTrust, scopeDecides)
UPDRAFT_CASE(TstTrust, datesDecide)
UPDRAFT_CASE(TstTrust, onlyNewerFilesCount)
UPDRAFT_CASE(TstTrust, aDamagedRecordTrustsNobody)
UPDRAFT_CASE(TstTrust, whatIsRefusedAsAWhole)
UPDRAFT_CASE(TstTrust, automationIsKeptSmall)
UPDRAFT_CASE(TstTrust, automationIsNoSecondPerson)
UPDRAFT_CASE(TstTrust, whatIsOnlyWarnedAbout)
UPDRAFT_CASE(TstTrust, certificatesMustMatch)
UPDRAFT_CASE(TstTrust, twoCertificatesAreOneApprover)
UPDRAFT_CASE(TstTrust, followsItsRoots)
