// The trust file: who may tell a machine what to do. Everything the root did not say is refused.
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/model/Right.h"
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
        TestFleet fleet;
        const auto alex = fleet.person("alex", { "release" });
        const auto server = fleet.service("server", { "policy", "software" });
        const Trust trust = fleet.trust();
        const auto now = base::Time::now();

        CHECK_EQ(trust.verifyRelease("m", approvedBy(alex, DocumentKind::Release, "m"), "aa", now), "");
        CHECK_EQ(trust.verifyPolicy("p", approvedBy(server, DocumentKind::Policy, "p"), "aa", now), "");
        CHECK_EQ(trust.verifyPolicy("p", approvedBy(alex, DocumentKind::Policy, "p"), "aa", now),
                 "alex may not approve this: it needs the right 'policy'");
        CHECK_EQ(trust.verifyRelease("m", approvedBy(server, DocumentKind::Release, "m"), "aa", now),
                 "server may not approve this: it needs the right 'release'");

        // the root signs trust files and nothing else
        CHECK_EQ(trust.verifyPolicy("p", approvedBy(fleet.rootPair.secretKey, DocumentKind::Policy, "p"), "aa", now),
                 "approved by a key this machine does not trust");
        CHECK_EQ(trust.verifyRelease("m", approvedBy(fleet.rootPair.secretKey, DocumentKind::Release, "m"), "aa", now),
                 "approved by a key this machine does not trust");
        CHECK_EQ(trust
                     .approversOf(DocumentKind::Command, "c",
                                  { *Signature::make(DocumentKind::Command, "c", fleet.rootPair.secretKey) }, now)
                     .error,
                 "approved by a key this machine does not trust");

        // one kind is never taken for another, though the same key may sign both
        fleet.account("alex").may = { "policy", "release" };
        fleet.file.serial = 2;

        const Trust both = fleet.trust();

        CHECK_EQ(both.verifyPolicy("x", approvedBy(alex, DocumentKind::Release, "x"), "aa", now),
                 "signature verification failed");
        CHECK_EQ(both.verifyPolicy("other", approvedBy(alex, DocumentKind::Policy, "x"), "aa", now),
                 "signature verification failed");
    }

    // Trust files up to 0.40 say "enrol", and only their root could write a new one.
    void theFirstSpellingOfEnrollCounts()
    {
        TestFleet fleet;

        fleet.person("alex", { "enrol" });

        const Trust trust = fleet.trust();
        const Account* alex = trust.file()->find("alex");

        REQUIRE(alex);
        CHECK(alex->allows(Right::kEnroll));
        CHECK_FALSE(alex->allows("enrol"));
    }

    void scopeDecides()
    {
        TestFleet fleet;
        const auto server = fleet.service("berlin", { "policy" });
        fleet.account("berlin").allMachines = false;
        fleet.account("berlin").machines = { "aa", "bb" };
        const Trust trust = fleet.trust();
        const std::string sig = approvedBy(server, DocumentKind::Policy, "p");

        CHECK_EQ(trust.verifyPolicy("p", sig, "bb", base::Time::now()), "");
        CHECK_EQ(trust.verifyPolicy("p", sig, "cc", base::Time::now()), "berlin may not approve for this machine");
    }

    void datesDecide()
    {
        TestFleet fleet;
        const auto alex = fleet.person("alex", { "release" }, "Alex from IT");
        const Trust trust = fleet.trust();
        const std::string sig = approvedBy(alex, DocumentKind::Release, "m");

        CHECK(trust.verifyRelease("m", sig, "aa", fleet.start + 89 * TestFleet::kDay).empty());
        CHECK(trust.verifyRelease("m", sig, "aa", fleet.start + 90 * TestFleet::kDay)
                  .find("Alex from IT's certificate ended ") == 0);
        CHECK(
            trust.verifyRelease("m", sig, "aa", fleet.start - TestFleet::kDay).find("this computer's clock is wrong") ==
            0);

        // a release the root vouches for outlives its signer
        fleet.file.keptReleases = { Crypto::sha256Hex("m") };
        fleet.file.accounts.clear();
        fleet.file.serial = 2;

        const Trust later = fleet.trust();

        CHECK_EQ(later.verifyRelease("m", sig, "aa", fleet.start + 900 * TestFleet::kDay), "");
        CHECK_EQ(later.verifyRelease("n", approvedBy(alex, DocumentKind::Release, "n"), "aa", base::Time::now()),
                 "approved by a key this machine does not trust");
        CHECK_NE(later.verifyPolicy("m", sig, "aa", base::Time::now()), "");
    }

    void onlyNewerFilesCount()
    {
        TestFleet fleet;

        fleet.person("alex", { "release" });

        const std::string first = fleet.json();
        const std::string firstSig = fleet.sig();
        Trust trust = fleet.trust();
        std::string why;

        CHECK(trust.take(first, firstSig, &why) == Trust::Taken::Same);
        fleet.file.revoked = { "alex" };
        fleet.file.accounts.clear();
        CHECK(trust.take(fleet.json(), fleet.sig(), &why) == Trust::Taken::Refused);
        CHECK_EQ(why, "trust.json changed without a new serial");
        fleet.file.serial = 2;
        CHECK(trust.take(fleet.json(), fleet.sig(), &why) == Trust::Taken::Changed);
        CHECK(trust.take(first, firstSig, &why) == Trust::Taken::Same); // an old one brings nobody back
        CHECK(!trust.file()->find("alex"));

        Trust again(fleet.root.front().key());

        again.restore(trust.toJson());
        CHECK_EQ(again.problem(), "");
        CHECK_EQ(again.serial(), 2);

        TestFleet other;
        Trust fresh(other.root.front().key());

        fresh.restore(trust.toJson()); // set up again with another root
        CHECK((fresh.problem().empty() && !fresh.file()));
        CHECK(fresh.take(fleet.json(), fleet.sig(), &why) == Trust::Taken::Refused);
        CHECK_EQ(why, "trust.json is not approved by this machine's root");
    }

    void aDamagedRecordTrustsNobody()
    {
        TestFleet fleet;
        const auto alex = fleet.person("alex", { "release" });
        Trust trust(fleet.root.front().key());

        trust.restore("unreadable");

        std::string why;

        CHECK(trust.take(fleet.json(), fleet.sig(), &why) == Trust::Taken::Refused);
        CHECK_EQ(trust.verifyRelease("m", approvedBy(alex, DocumentKind::Release, "m"), "aa", base::Time::now()),
                 "the record of trusted accounts is damaged");
        CHECK_EQ(Trust().verifyRelease("m", approvedBy(alex, DocumentKind::Release, "m"), "aa", base::Time::now()),
                 "no trust file yet");
    }

    static std::string problemAfter(const std::function<void(TestFleet&)>& change)
    {
        TestFleet fleet;

        fleet.person("alex", { "release", "command:run-script" });
        fleet.service("server", { "policy" });
        change(fleet);
        return fleet.file.problem();
    }

    void whatIsRefusedAsAWhole()
    {
        const auto change = [](TestFleet&) {};

        CHECK_EQ(problemAfter(change), "");

        const auto allowScripts = [](TestFleet& f)
        {
            f.account("server").may.push_back("command:run-script");
        };

        CHECK_EQ(problemAfter(allowScripts), "server: a service can't hold command:run-script");

        const auto allowUnknownRight = [](TestFleet& f)
        {
            f.account("server").may.push_back("command:made-up-later");
        };

        CHECK_EQ(problemAfter(allowUnknownRight), "server: a service can't hold command:made-up-later");

        const auto allowGrant = [](TestFleet& f)
        {
            f.account("server").may.push_back("grant");
        };

        CHECK_EQ(problemAfter(allowGrant), "server: a service can't hold grant");

        const auto allowRelease = [](TestFleet& f)
        {
            f.account("server").may.push_back("release");
        };

        CHECK_EQ(problemAfter(allowRelease), "server: one service can't hold release and policy");

        const auto allowActivation = [](TestFleet& f)
        {
            f.account("alex").may.push_back("activation");
        };

        CHECK_EQ(problemAfter(allowActivation), "alex: a person can't hold activation");

        const auto repeatKey = [](TestFleet& f)
        {
            f.account("alex").certificates.push_back(f.account("server").certificates[0]);
        };

        CHECK_EQ(problemAfter(repeatKey), "server: a key is listed twice");

        const auto certifyTwice = [](TestFleet& f)
        {
            f.certify("alex");
            f.certify("alex");
        };

        CHECK_EQ(problemAfter(certifyTwice), "alex must have one certificate, or two while it is renewed");

        const auto setSimilarLabel = [](TestFleet& f)
        {
            f.account("server").label = "ALEX";
        };

        CHECK_EQ(problemAfter(setSimilarLabel), "server: its name looks the same as another account's");

        const auto revokeListed = [](TestFleet& f)
        {
            f.file.revoked = { "alex" };
        };

        CHECK_EQ(problemAfter(revokeListed), "alex was revoked: its id can't be used again");

        const auto repeatId = [](TestFleet& f)
        {
            f.account("alex").id = "server";
        };

        CHECK_EQ(problemAfter(repeatId), "server is listed twice");

        TestFleet fleet;

        fleet.person("alex", { "release" });
        fleet.account("alex").certificates[0].key = fleet.rootPair.publicKey;

        Trust trust(fleet.rootPair.publicKey);
        std::string why;

        CHECK(trust.take(fleet.json(), fleet.sig(), &why) == Trust::Taken::Refused);
        CHECK_EQ(why, "trust.json is not valid: the root can't be an account");
    }

    // Automation signs without a person: the file as a whole is refused when it could do more than it may.
    void automationIsKeptSmall()
    {
        const auto after = [](const std::function<void(TestFleet&, Account&)>& change)
        {
            TestFleet fleet;

            fleet.person("alex", { "command:run-script" });
            fleet.automation("bot", { "command:run-script", "command:check-now" }, { "0011223344556677" });
            change(fleet, fleet.account("bot"));

            std::string why;

            const auto parsed = TrustFile::parse(fleet.json(), &why);
            if (parsed)
            {
                CHECK((parsed->find("bot")->kind == Account::Kind::Automation && parsed->dump() == fleet.json()));
            }

            return why;
        };

        const auto delay = [](TestFleet&, Account&) {};

        CHECK_EQ(after(delay), "");

        const auto dropRights = [](TestFleet&, Account& a)
        {
            a.may.clear();
        };

        CHECK_EQ(after(dropRights),
                 ""); // one that is there and signs nothing

        const auto allowAllMachines = [](TestFleet&, Account& a)
        {
            a.allMachines = true;
            a.machines.clear();
        };

        CHECK(after(allowAllMachines).find("never for all") != std::string::npos);

        const auto dropMachines = [](TestFleet&, Account& a)
        {
            a.machines.clear();
        };

        CHECK(!after(dropMachines).empty());

        for (const char* more :
        {
            "policy", "release", "settings", "software", "grant", "enroll", "protected-settings", "unlimited-time",
            "command:terminal", "command:desktop", "command:manage", "command:macro", "command:local-account",
            "command:netboot", "command:vm", "command:fetch", "command:collect", "command:made-up-later",
            "a-right-of-tomorrow"
        })
        {
            const auto addRight = [&](TestFleet&, Account& a)
            {
                a.may.push_back(more);
            };

            CHECK_EQ(after(addRight), std::string("bot: automation can't hold ") + more);
        }

        const auto certifyTooLong = [](TestFleet& f, Account& a)
        {
            a.certificates.clear();
            f.certify("bot", 32 * TestFleet::kDay);
        };

        CHECK_EQ(after(certifyTooLong), "bot: a certificate of automation lasts at most 30 days");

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
            TestFleet fleet;

            fleet.automation("bot", { "command:check-now" }, one);

            if (!two.empty())
            {
                fleet.automation("bot-2", { "command:check-now" }, two);
            }

            std::string why;

            TrustFile::parse(fleet.json(), &why);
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
            TestFleet fleet;

            fleet.automation("bot", {}, { "0011223344556677" });
            return fleet.json();
        }();

        other.replace(other.find("\"automation\""), 12, "\"robot\"");
        CHECK(!TrustFile::parse(other, &why));
        CHECK_EQ(why, "bot: kind must be service, person or automation");
    }

    void automationIsNoSecondPerson()
    {
        TestFleet fleet;

        fleet.person("alex", { "command:run-script" });
        fleet.automation("bot", { "command:run-script" }, { "0011223344556677" });
        fleet.file.twoPersonActions = { "run-script" };
        CHECK_EQ(fleet.file.problem(), ""); // a warning: it must not stand in the way of a revocation
        CHECK_EQ(fleet.file.warnings(base::Time::now()),
                 (std::vector<std::string>
                 {
                     "run-script needs two people, and 1 may approve it",
                     "run-script needs two people, so bot can't approve it"
                 }));
    }

    // What must not stand in the way of an urgent revocation.
    void whatIsOnlyWarnedAbout()
    {
        TestFleet fleet;

        fleet.person("alex", { "command:run-script", "a-right-of-tomorrow" });
        fleet.service("server", { "policy", "another-new-one" });
        fleet.file.twoPersonActions = { "run-script", "an-action-of-tomorrow" };
        CHECK_EQ(fleet.file.problem(), "");

        const auto warnings = fleet.file.warnings(base::Time::now());

        CHECK_EQ(warnings.size(), 2u);
        CHECK_EQ(warnings.front(), "run-script needs two people, and 1 may approve it");
        CHECK_EQ(fleet.file.warnings(fleet.start + 200 * TestFleet::kDay).size(), 4u);
    }

    void certificatesMustMatch()
    {
        const auto refused = [](const std::function<void(TestFleet&)>& change)
        {
            TestFleet fleet;

            fleet.person("alex", { "release" });
            fleet.service("server", { "policy" });
            change(fleet);

            Trust trust(fleet.root.front().key(), certs::Certificate::checkedBy(fleet.root.front()));
            std::string why;

            CHECK(trust.take(fleet.json(), fleet.sig(), &why) == Trust::Taken::Refused);
            return why.substr(why.rfind(": ") + 2);
        };

        const auto changeUntil = [](TestFleet& f)
        {
            f.account("alex").certificates[0].until += TestFleet::kDay;
        };

        CHECK_EQ(refused(changeUntil), "the trust file says something else about it");

        const auto changeKey = [](TestFleet& f)
        {
            f.account("alex").certificates[0].key = Crypto::generateKeyPair().publicKey;
        };

        CHECK_EQ(refused(changeKey), "the trust file says something else about it");

        const auto changeId = [](TestFleet& f)
        {
            f.account("alex").id = "alexa";
        };

        CHECK_EQ(refused(changeId), "it is for 'alex'");

        const auto changeKind = [](TestFleet& f)
        {
            f.account("alex").kind = Account::Kind::Service;
        };

        CHECK_EQ(refused(changeKind), "it is of another kind");

        const auto changeAutomationKind = [](TestFleet& f)
        {
            f.automation("bot", {}, { "0011223344556677" });
            f.account("bot").kind = Account::Kind::Person;
        };

        CHECK_EQ(refused(changeAutomationKind), "it is of another kind");

        const auto useForeignCertificates = [](TestFleet& f)
        {
            TestFleet fleet;

            fleet.person("alex", {});
            f.account("alex").certificates = fleet.account("alex").certificates;
        };

        CHECK_EQ(refused(useForeignCertificates), "it was not issued by the root itself");

        const auto breakCertificate = [](TestFleet& f)
        {
            f.account("alex").certificates[0].x509 = "nonsense";
        };

        CHECK_EQ(refused(breakCertificate), "it is not a certificate");
    }

    void twoCertificatesAreOneApprover()
    {
        TestFleet fleet;
        const auto old = fleet.person("alex", { "release" });
        const auto next = fleet.certify("alex");
        const Trust trust = fleet.trust();

        const std::vector<Signature> both
        {
            *Signature::make(DocumentKind::Command, "c", old), *Signature::make(DocumentKind::Command, "c", next)
        };

        CHECK_EQ(trust.approversOf(DocumentKind::Command, "c", both, base::Time::now()).approvers.size(), 1u);
    }

    void followsItsRoots()
    {
        TestFleet fleet;

        fleet.person("alex", { "release" });

        const Trust first = fleet.trust();
        std::string why;
        std::string older;
        std::string olderSig;

        for (int i = 0; i < 2; ++i)
        {
            fleet.changeRoot();
            ++fleet.file.serial;

            if (!i)
            {
                older = fleet.json();
                olderSig = fleet.sig();
            }
        }

        const auto taken = [&](Trust t, const std::string& roots)
        {
            return t.take(fleet.json(), fleet.sig(), &why, roots);
        };

        Trust trust = first;

        REQUIRE(trust.take(fleet.json(), fleet.sig(), &why, fleet.roots()) == Trust::Taken::Changed);
        CHECK((trust.root() == fleet.root.back().key() && trust.home() == fleet.root.front().key() &&
               trust.serial() == 3));

        // it is still so after a restart, and what is older is not believed again
        Trust again = certs::Certificate::trustIn(fleet.root.front());

        again.restore(trust.toJson());
        CHECK((again.problem().empty() && again.root() == trust.root() && again.serial() == 3));
        CHECK(again.take(older, olderSig, &why, fleet.roots()) == Trust::Taken::Refused);
        CHECK(again.root() == trust.root());

        // no step without both signatures, no fork, and no way back
        const auto edited = [&](auto change)
        {
            auto parsed = *base::Json::parse(fleet.roots());
            auto steps = parsed["steps"].array();

            change(steps);
            return base::Json().set("format", 1).set("steps", base::Json(steps)).dump();
        };

        CHECK(taken(first, {}) == Trust::Taken::Refused);

        const auto edits = [](auto& s)
        {
            s.erase(s.begin());
        };

        CHECK(taken(first, edited(edits)) == Trust::Taken::Refused);

        const auto dropFirstSignature = [](auto& s)
        {
            auto one = s[0]["signatures"].array();

            one.erase(one.begin());
            s[0].set("signatures", base::Json(one));
        };

        CHECK(taken(first, edited(dropFirstSignature)) == Trust::Taken::Refused);

        const auto dropLastSignature = [](auto& s)
        {
            auto one = s[0]["signatures"].array();

            one.pop_back();
            s[0].set("signatures", base::Json(one));
        };

        CHECK(taken(first, edited(dropLastSignature)) == Trust::Taken::Refused);

        const auto repeatStep = [](auto& s)
        {
            s.push_back(s[0]);
        };

        CHECK(taken(first, edited(repeatStep)) == Trust::Taken::Refused);

        // the chain alone moves nobody: a trust file of the root it knows is taken as ever
        TestFleet other;

        CHECK(taken(other.trust(), fleet.roots()) == Trust::Taken::Refused);

        // one that was set up with a root in the middle follows from there
        Trust middle = certs::Certificate::trustIn(fleet.root[1]);

        CHECK(middle.take(fleet.json(), fleet.sig(), &why, fleet.roots()) == Trust::Taken::Changed);

        // a small client reads the key alone
        Trust small(fleet.root.front().key());

        CHECK(small.take(fleet.json(), fleet.sig(), &why, fleet.roots()) == Trust::Taken::Changed);

        Trust kept(fleet.root.front().key());

        kept.restore(small.toJson());
        CHECK(kept.root() == fleet.root.back().key());
    }

    void aCodeVouchesUntilTheTrustFileSpeaks()
    {
        TestFleet fleet;
        const auto pair = Crypto::generateKeyPair();

        const VouchedServer server
        {
            "home",
            pair.publicKey
        };

        Trust trust = fleet.trust();

        const auto problem = [&](const Trust& t, base::TimePoint at)
        {
            return t.serverProblem(pair.publicKey, "aa", at);
        };

        const auto next = [&]
        {
            std::string why;

            ++fleet.file.serial;
            REQUIRE(trust.take(fleet.json(), fleet.sig(), &why) == Trust::Taken::Changed);
        };

        CHECK_EQ(problem(trust, fleet.start), "that server is not in the trust file");
        CHECK(!Trust().mayVouchFor(server)); // without a trust file nothing is vouched for
        trust.vouchFor(server);
        CHECK_EQ(problem(trust, fleet.start), "");
        CHECK_NE(trust.serverProblem(Crypto::generateKeyPair().publicKey, "aa", fleet.start), "");

        // It is kept, and says nothing about what that key may approve.
        Trust kept(trust.home());

        kept.restore(trust.toJson());
        CHECK_EQ(problem(kept, fleet.start), "");
        CHECK_NE(kept.approvalProblem(Right::kPolicy, pair.publicKey, fleet.start), "");

        // From here on the trust file decides: when its certificate ends, and when it is revoked.
        fleet.enter("home", Account::Kind::Service, { "policy" }, "Home", pair);
        next();
        CHECK_EQ(problem(trust, fleet.start), "");
        CHECK_NE(problem(trust, fleet.start + 91 * TestFleet::kDay), "");
        fleet.file.accounts.clear();
        fleet.file.revoked = { "home" };
        next();
        CHECK_NE(problem(trust, fleet.start), "");
        CHECK(!trust.mayVouchFor(server));
    }
};

UPDRAFT_CASE(TstTrust, rightsDecide)
UPDRAFT_CASE(TstTrust, theFirstSpellingOfEnrollCounts)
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
UPDRAFT_CASE(TstTrust, aCodeVouchesUntilTheTrustFileSpeaks)
