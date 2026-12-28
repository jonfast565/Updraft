// The fleet a person's computer works for, changing its trust file, and `updraftctl cert` doing both. Only files in a
// scratch folder: never this computer's own key store.
#include "support/Bytes.h"
#include "support/DeadlineTimer.h"
#include "support/ElapsedTimer.h"
#include "support/Env.h"
#include "support/Log.h"
#include "support/Random.h"
#include "support/Regex.h"
#include "support/RegexMatch.h"
#include "support/RegexMatchIterator.h"
#include "support/Sys.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "support/Uuid.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"
#include "updraft/certs/TrustEditor.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/KeyFingerprint.h"

using namespace updraft;
using base::Crypto;
using base::Fs;
using base::Text;
using certs::Issuer;
using certs::Request;
using certs::TrustEditor;
using keys::KnownFleet;
using test::TestFleet;
using Taken = Trust::Taken;

class TstKnownFleet
{
public:
    void theRootIsChosenOnce()
    {
        base::ScratchDir dir;
        const std::string file = dir.path() + "/fleet.json";
        TestFleet fleet;
        TestFleet other;
        const auto alex = fleet.person("alex", { "release" });
        std::string why;
        KnownFleet knownFleet(file);

        CHECK(!knownFleet.root());
        CHECK(knownFleet.take(fleet.json(), fleet.sig(), &why) == Taken::Refused); // nobody said which root counts
        REQUIRE_MESSAGE(knownFleet.setRoot(fleet.root.front(), &why), why);
        CHECK(knownFleet.take(fleet.json(), fleet.sig(), &why) == Taken::Changed);
        CHECK(knownFleet.take(other.json(), other.sig(), &why) == Taken::Refused);

        KnownFleet again(file);

        CHECK_EQ(again.problem(), "");
        CHECK_EQ(again.trust().serial(), 1);

        const auto who = again.holder(Crypto::generateKeyPair().publicKey);
        const auto me = again.holder(fleet.file.accounts[0].certificates[0].key);

        CHECK((!who && me && me->id == "alex"));

        REQUIRE(again.setRoot(other.root.front(), &why)); // another fleet: nobody of the old one counts
        CHECK((!again.trust().file() && !KnownFleet(file).trust().file()));
    }

    void whatIsDamagedKnowsNobody()
    {
        base::ScratchDir dir;
        const std::string file = dir.path() + "/fleet.json";
        TestFleet fleet;

        fleet.person("alex", { "release" });

        std::string why;
        KnownFleet knownFleet(file);

        REQUIRE((knownFleet.setRoot(fleet.root.front(), &why) &&
                 knownFleet.take(fleet.json(), fleet.sig(), &why) == Taken::Changed));

        const std::string good = *Fs::readFile(file, 1 << 24);
        for (std::size_t cut = 0; cut + 2 < good.size(); cut += 97)
        {
            REQUIRE(Fs::writeFileAtomic(file, good.substr(0, cut)));

            KnownFleet bad(file);

            REQUIRE((!bad.problem().empty() && !bad.root() && !bad.trust().file()));
        }
    }

    void whatTheEditorChanges()
    {
        TestFleet fleet;
        Rig rig(fleet);

        const auto open = [&](const std::optional<TrustEditor::Signed>& s)
        {
            return TrustEditor::open(rig.issuer(), s ? s->json : "", s ? s->signature : "", &rig.why);
        };

        auto opened = open(std::nullopt);

        REQUIRE_MESSAGE(opened, rig.why);

        const auto alex = Crypto::generateKeyPair();
        const auto next = Crypto::generateKeyPair();
        const auto third = Crypto::generateKeyPair();

        CHECK_EQ(opened->add(rig.request("alex", alex),
                             { Account::Kind::Person, "Alex", { "release", "command:run-script" }, {} }, rig.quarter),
                 "");
        CHECK(Text::contains(
            opened->add(rig.request("alex", next), { Account::Kind::Person, "", { "release" }, {} }, rig.quarter),
            "already"));
        CHECK(Text::contains(opened->add(rig.request("root", fleet.rootPair),
                                         { Account::Kind::Person, "", { "release" }, {} }, rig.quarter),
                             "root's own key"));
        CHECK(!opened
                   ->add(rig.request("server", next), { Account::Kind::Service, "", { "command:run-script" }, {} },
                         rig.quarter)
                   .empty());
        CHECK(!opened->add(rig.request("copy", alex), { Account::Kind::Person, "", { "release" }, {} }, rig.quarter)
                   .empty()); // one key is one account's
        CHECK_EQ(opened->file().accounts.size(), std::size_t(1));

        auto result = opened->finish(base::Time::now(), &rig.why);

        REQUIRE_MESSAGE(result, rig.why);

        KnownFleet knownFleet{ std::string() };

        REQUIRE((knownFleet.setRoot(fleet.root.front(), &rig.why) &&
                 knownFleet.take(result->json, result->signature, &rig.why) == Taken::Changed));
        opened = open(result);
        REQUIRE(opened);
        CHECK_EQ(opened->renew(rig.request("alex", next), rig.quarter), "");
        CHECK(Text::contains(opened->renew(rig.request("alex", third), rig.quarter), "two certificates already"));
        CHECK(Text::contains(opened->renew(rig.request("sam", third), rig.quarter), "no account"));
        result = opened->finish(base::Time::now(), &rig.why);
        REQUIRE((result && knownFleet.take(result->json, result->signature, &rig.why) == Taken::Changed &&
                 knownFleet.trust().serial() == 2));
        CHECK((knownFleet.holder(alex.publicKey)->id == "alex" && knownFleet.holder(next.publicKey)->id == "alex"));

        CHECK_EQ(opened->drop("alex", KeyFingerprint::of(alex.publicKey)), "");
        CHECK(Text::contains(opened->drop("alex", KeyFingerprint::of(next.publicKey)), "only certificate"));
        result = opened->finish(base::Time::now(), &rig.why);
        REQUIRE((result && knownFleet.take(result->json, result->signature, &rig.why) == Taken::Changed));
        CHECK((!knownFleet.holder(alex.publicKey) && knownFleet.holder(next.publicKey)));

        CHECK_EQ(opened->revoke("alex"), "");
        CHECK(!opened->add(rig.request("alex", third), { Account::Kind::Person, "", { "release" }, {} }, rig.quarter)
                   .empty()); // the id is gone for good
        result = opened->finish(base::Time::now(), &rig.why);
        REQUIRE((result && knownFleet.take(result->json, result->signature, &rig.why) == Taken::Changed &&
                 knownFleet.trust().serial() == 4 && !knownFleet.holder(next.publicKey)));
    }

    void anotherRootEditsNothing()
    {
        TestFleet fleet;
        TestFleet other;

        fleet.person("alex", { "release" });

        std::string why;

        CHECK(!TrustEditor::open(Rig(other).issuer(), fleet.json(), fleet.sig(), &why));
        CHECK(Text::contains(why, "root"));
        CHECK(!TrustEditor::open(Rig(fleet).issuer(), fleet.json(), {}, &why));
    }

    // Root, requests, certificates, a policy, and what a revoked account's signature is worth afterwards.
    void theCommandLine()
    {
        base::ScratchDir dir;

        const auto at = [&](const std::string& name)
        {
            return dir.path() + "/" + name;
        };

        std::string said;

        const auto ctl = [&](std::vector<std::string> args)
        {
            const auto result = base::Process::run(UPDRAFTCTL_EXE, args);

            said = Text::replaceAll(result.output + result.errorOutput, "\r\n", "\n");
            return result.exitCode;
        };

        const std::vector<std::string> root
        {
            "--root", at("root.pem"), "--root-key", at("root.key"), "--trust", at("trust.json")
        };

        const auto cert = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), "cert");
            args.insert(args.end(), root.begin(), root.end());
            return ctl(args);
        };

        const auto request = [&](const std::string& id, const std::string& name)
        {
            return ctl({ "cert", "request", id, "--key-out", at(name + ".key"), "--out", at(name + ".csr") });
        };

        const auto print = [&](const std::string& name)
        {
            return KeyFingerprint::of(
                keys::ApprovalKey::publicKeyOf(keys::ApprovalKey::load(keys::KeyRef::file(at(name + ".key"))).key));
        };

        const auto promote = [&](const std::string& version, const std::string& key)
        {
            return ctl(
            {
                "policy", "promote", "acme-app", version, "--file", at("channels.json"), "--key", at(key), "--root",
                at("root.pem")
            });
        };

        const auto verify = [&](const std::string& file)
        {
            return ctl({ "verify", at(file), "--root", at("root.pem") });
        };

        REQUIRE_MESSAGE(ctl({ "cert", "root", "Acme", "--out", at("root.pem"), "--key-out", at("root.key") }) == 0,
                        said);
        CHECK_EQ(ctl({ "cert", "root", "Acme", "--out", at("root.pem"), "--key-out", at("more.key") }),
                 1); // never written over
        REQUIRE((request("alex", "alex") == 0 && request("sam", "sam") == 0 && request("alex", "alex2") == 0));
        CHECK(
            !Text::contains(*Fs::readFile(at("alex.csr"), 65536), Text::trimmed(*Fs::readFile(at("alex.key"), 4096))));
        CHECK_EQ(cert({ "issue", at("alex.csr"), "--may", "policy,everything" }), 2);
        CHECK_EQ(cert({ "issue", at("alex.csr"), "--may", "policy,commands", "--label", "Alex" }),
                 1); // whose key is it?
        CHECK((Text::contains(said, "--fingerprint") && !Text::contains(said, print("alex").substr(0, 8)) &&
               !Fs::existsAny(at("trust.json"))));
        CHECK_EQ(cert(
        {
            "issue", at("alex.csr"), "--may", "policy,commands", "--label", "Alex", "--fingerprint", print("sam")
        }),
                 1);
        REQUIRE_MESSAGE(cert(
        {
            "issue", at("alex.csr"), "--may", "policy,commands", "--label", "Alex", "--fingerprint",
            print("alex").substr(0, 8)
        }) == 0,
                        said);
        REQUIRE_MESSAGE(
            cert({ "issue", at("sam.csr"), "--may", "command:run-script", "--fingerprint", print("sam") }) == 0, said);
        REQUIRE(request("bot", "bot") == 0);
        CHECK_NE(cert(
        {
            "issue", at("bot.csr"), "--fingerprint", print("bot"), "--automation", "--may", "command:check-now"
        }),
                 0); // which machines?
        CHECK_NE(cert(
        {
            "issue", at("bot.csr"), "--fingerprint", print("bot"), "--automation", "--may", "command:terminal",
            "--machine", "0011223344556677"
        }),
                 0);
        CHECK_NE(cert(
        {
            "issue", at("bot.csr"), "--fingerprint", print("bot"), "--automation", "--may", "commands", "--machine",
            "0011223344556677", "--days", "90"
        }),
                 0);
        REQUIRE_MESSAGE(cert(
        {
            "issue", at("bot.csr"), "--fingerprint", print("bot"), "--automation", "--may", "commands", "--machine",
            "0011223344556677"
        }) == 0,
                        said);
        CHECK_EQ(cert(
        {
            "allow", "bot", "--may", "command:check-now", "--machine", "0011223344556677", "--machine",
            "8899aabbccddeeff"
        }),
                 0);
        CHECK_EQ(ctl({ "cert", "show", at("trust.json") }), 0);
        CHECK_MESSAGE(Text::contains(said, "bot, automation, 2 machine(s)\n    may: command:check-now"), said);
        CHECK_EQ(cert({ "revoke", "bot" }), 0);
        CHECK_EQ(cert({ "two-people", "terminal" }), 2);
        CHECK_EQ(cert({ "two-people", "run-script" }), 0);

        REQUIRE_MESSAGE(promote("1.0.0", "alex.key") == 0, said);
        CHECK_EQ(promote("1.0.1", "sam.key"), 1);
        CHECK(Text::contains(said, "needs the right 'policy'"));
        CHECK_EQ(promote("1.0.1", "root.key"), 1); // the root signs the trust file and nothing else
        CHECK((verify("channels.json") == 0 && verify("trust.json") == 0));

        const std::string good = *Fs::readFile(at("channels.json"), 65536);
        std::string bad = good;

        bad.replace(bad.find("1.0.0"), 5, "6.6.6");
        REQUIRE(Fs::writeFileAtomic(at("channels.json"), bad));
        CHECK((verify("channels.json") == 1 && promote("2.0.0", "alex.key") == 1)); // and it is not signed over
        REQUIRE(Fs::writeFileAtomic(at("channels.json"), good));

        CHECK_EQ(cert({ "renew", at("alex2.csr") }), 1);
        CHECK_EQ(cert({ "renew", at("alex2.csr"), "--fingerprint", print("alex2") }), 0);
        CHECK((verify("channels.json") == 0 && promote("1.0.1", "alex2.key") == 0));
        CHECK_EQ(cert({ "revoke", "alex" }), 0);
        CHECK_EQ(verify("channels.json"), 1);
        CHECK_EQ(ctl({ "cert", "show", at("trust.json") }), 0);
        CHECK_MESSAGE(Text::contains(said, "revoked: bot, alex"), said);
    }

private:
    struct Rig
    {
        explicit Rig(const TestFleet& f)
            : fleet(f),
              quarter{ f.start, f.start + 90 * TestFleet::kDay }
        {}

        Issuer issuer()
        {
            auto one = Issuer::with(fleet.root.front(), fleet.rootPair.secretKey, &why);

            REQUIRE_MESSAGE(one, why);
            return *one;
        }

        Request request(const std::string& id, const Crypto::KeyPair& pair)
        {
            auto parsedRequest = Request::parse(Request::make(id, pair.secretKey), &why);

            REQUIRE_MESSAGE(parsedRequest, why);
            return *parsedRequest;
        }

        const TestFleet& fleet;
        Issuer::Validity quarter;
        std::string why;
    };
};

UPDRAFT_CASE(TstKnownFleet, theRootIsChosenOnce)
UPDRAFT_CASE(TstKnownFleet, whatIsDamagedKnowsNobody)
UPDRAFT_CASE(TstKnownFleet, whatTheEditorChanges)
UPDRAFT_CASE(TstKnownFleet, anotherRootEditsNothing)
UPDRAFT_CASE(TstKnownFleet, theCommandLine)
