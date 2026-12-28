// Certificates: what is issued reads back and also checks out with the openssl tool; what does not fit is refused.
#include "support/Random.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"
#include "updraft/certs/ReadOut.h"
#include "updraft/certs/RenewalRound.h"
#include "updraft/certs/TrustEditor.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signatures.h"

using namespace updraft;
using base::Crypto;
using certs::Certificate;
using certs::Issuer;
using certs::Request;
using test::TestFleet;
using Kind = Certificate::Kind;

class TstCerts
{
public:
    void whatIsReadOut()
    {
        using certs::ReadOut;
        using Says = ReadOut::Says;
        const std::string whole = KeyFingerprint::of(Crypto::generateKeyPair().publicKey);
        const std::string first = whole.substr(0, 8);

        const auto says = [&](std::string_view typed)
        {
            return ReadOut::compare(typed, whole);
        };

        std::string late = whole.substr(0, 9);
        late[8] = late[8] == '0' ? '1' : '0';

        CHECK((says(first) == Says::Same && says(whole) == Says::Same &&
               says("  " + base::Text::upperUnicode(first.substr(0, 4)) + " " + first.substr(4) + "\n") == Says::Same));
        CHECK((says("") == Says::Nothing && says("  ") == Says::Nothing && says(whole.substr(0, 7)) == Says::TooShort &&
               says(whole + "0") == Says::TooLong));
        CHECK((says(late) == Says::Other && says(whole.substr(1, 8)) == Says::Other &&
               says("not a hex") == Says::NoDigits));
        CHECK((ReadOut::compare(first, "") == Says::Other && ReadOut::compare("", "") == Says::Nothing &&
               ReadOut::compare(first, first) == Says::Other));
        CHECK((ReadOut::problem(Says::Same).empty() && !ReadOut::problem(Says::Nothing).empty() &&
               !ReadOut::problem(Says::Other).empty()));
        CHECK((ReadOut::tail(whole) == whole.substr(58) && ReadOut::tail("ab") == "ab"));
    }

    void aRequestProvesItsKey()
    {
        const auto pair = Crypto::generateKeyPair();
        std::string why;
        const std::string pem = Request::make("alex", pair.secretKey);
        const auto request = Request::parse(pem, &why);

        REQUIRE_MESSAGE(request, why);
        CHECK_EQ(request->name(), "alex");
        CHECK_EQ(request->key(), pair.publicKey);
        CHECK(pem.find("PRIVATE") == std::string::npos);
        CHECK(Request::make("alex", "short").empty());
        CHECK(Request::make("", pair.secretKey).empty());
        CHECK(!Request::parse("nonsense", &why));

        // the name changed on the way: the signature no longer fits
        const auto b64 = [](std::string s)
        {
            std::string out;

            bool in = false;
            for (const std::string& l : base::Text::split(s, '\n'))
            {
                if (l.rfind("-----", 0) == 0)
                {
                    in = !in;
                    continue;
                }

                if (in)
                {
                    out += l;
                }
            }

            return out;
        };

        std::string der = *Crypto::fromBase64Up(b64(pem), 4096);

        der.replace(der.find("alex"), 4, "eve!");
        CHECK(!Request::parse("-----BEGIN CERTIFICATE REQUEST-----\n" + Crypto::toBase64(der) +
                                  "\n-----END CERTIFICATE REQUEST-----\n",
                              &why));
    }

    void whoMayIssueWhat()
    {
        TestFleet fleet;

        fleet.service("server", { "policy" });

        const auto serverPair = Crypto::generateKeyPair();
        const Certificate server =
            fleet.certificate(fleet.account("server"), serverPair, { fleet.start, fleet.start + 90 * TestFleet::kDay });

        CHECK((server.canIssue() && server.kind() == Kind::Service && server.issuedBy(fleet.root.front())));

        std::string why;
        const auto root = Issuer::with(fleet.root.front(), fleet.rootPair.secretKey, &why);
        const auto byServer = Issuer::with(server, serverPair.secretKey, &why);

        REQUIRE((root && byServer));

        const auto request = *Request::parse(Request::make("0a1b", Crypto::generateKeyPair().secretKey), &why);

        const Issuer::Validity validity
        {
            fleet.start,
            fleet.start + TestFleet::kDay
        };

        const auto machine = byServer->issue(request, { Kind::Machine, validity }, &why);

        REQUIRE_MESSAGE(machine, why);
        CHECK((machine->issuedBy(server) && !machine->issuedBy(fleet.root.front()) && !machine->canIssue()));
        CHECK(!byServer->issue(request, { Kind::Person, validity }, &why)); // a server makes nobody a person
        CHECK(!byServer->issue(request, { Kind::Service, validity }, &why));
        CHECK(!root->issue(request, { Kind::Machine, validity }, &why));
        CHECK(!root->issue(request, { Kind::Root, validity }, &why));
        CHECK(!root->issue(request, { Kind::Person, { validity.until, validity.from } }, &why));

        const auto person = root->issue(request, { Kind::Person, validity, true }, &why);

        CHECK((person && !person->canIssue()));
        CHECK(!Issuer::with(*person, serverPair.secretKey, &why));
        CHECK(!Issuer::with(server, fleet.rootPair.secretKey, &why));
        CHECK(!Certificate::parseRoot(server.pem(), &why));
        CHECK(Certificate::parseRoot(fleet.root.front().pem(), &why));
        CHECK(!Certificate::parsePem(server.pem() + server.pem(), &why));
        CHECK(!Certificate::parse(server.der() + "x", &why));
    }

    // Other programs read them too.
    void theOpensslToolAgrees()
    {
        if (run({ "version" }) != 0)
        {
            MESSAGE("no openssl program here");
            return;
        }

        TestFleet fleet;

        fleet.service("server", { "policy" });

        base::ScratchDir dir;
        const std::string root = dir.path() + "/root.pem";
        const std::string server = dir.path() + "/server.pem";
        const std::string machine = dir.path() + "/machine.pem";
        std::string why;
        const auto pair = Crypto::generateKeyPair();
        const Certificate certificate =
            fleet.certificate(fleet.account("server"), pair, { fleet.start, fleet.start + 90 * TestFleet::kDay });
        const auto request = Request::parse(Request::make("0a1b", Crypto::generateKeyPair().secretKey), &why);
        const auto issued =
            Issuer::with(certificate, pair.secretKey, &why)
                ->issue(*request, { Kind::Machine, { fleet.start, fleet.start + TestFleet::kDay } }, &why);

        REQUIRE((base::Fs::writeFileAtomic(root, fleet.root.front().pem()) &&
                 base::Fs::writeFileAtomic(server, certificate.pem()) &&
                 base::Fs::writeFileAtomic(machine, issued->pem())));
        CHECK_EQ(run({ "verify", "-x509_strict", "-CAfile", root, server }), 0);
        CHECK_EQ(run({ "verify", "-x509_strict", "-CAfile", root, "-untrusted", server, machine }), 0);
        CHECK_NE(run({ "verify", "-x509_strict", "-CAfile", root, machine }), 0);
    }

    void manglingFindsNoOther()
    {
        TestFleet fleet;

        fleet.person("alex", { "release" });

        const std::string good = fleet.account("alex").certificates[0].x509;
        test::Random rng(0xCE27);
        for (int i = 0; i < 3000; ++i)
        {
            std::string bad = good;

            for (int n = 0; n < 1 + int(rng.bounded(3u)); ++n)
            {
                bad[rng.bounded(std::uint32_t(bad.size()))] = char(rng.bounded(256u));
            }

            std::string why;
            const auto certificate = Certificate::parse(bad, &why);
            if (!certificate)
            {
                REQUIRE(!why.empty());
            }
            else
            {
                REQUIRE((bad == good || !certificate->issuedBy(fleet.root.front())));
            }
        }
    }

private:
    static int run(const std::vector<std::string>& args) { return base::Process::run(OPENSSL_EXE, args).exitCode; }

public:
    using State = certs::Renewal::State;

    static certs::Renewal renewal(const std::string& id, const std::string& secret, const std::string& present)
    {
        std::string why;
        const auto parsedRenewal = certs::Renewal::parse(certs::Renewal::make(id, secret, present), &why);

        REQUIRE_MESSAGE(parsedRenewal, why);
        return *parsedRenewal;
    }

    static certs::TrustEditor editor(const TestFleet& f)
    {
        std::string why;
        auto opened =
            certs::TrustEditor::open(*Issuer::with(f.root.back(), f.rootPair.secretKey, &why), f.json(), f.sig(), &why);

        REQUIRE_MESSAGE(opened, why);
        return *opened;
    }

    static std::string fresh() { return Crypto::generateKeyPair().secretKey; }

    void aRenewalProvesWhoAsks()
    {
        TestFleet fleet;
        const std::string alex = fleet.person("alex", { "release" });
        const std::string sam = fleet.person("sam", { "release" });
        const std::string next = fresh();

        const auto sort = [&](std::vector<certs::Renewal> all)
        {
            return certs::Renewal::states(all, fleet.file);
        };

        CHECK(sort({ renewal("alex", next, alex) }) == std::vector{ State::Ready });
        CHECK(sort({ renewal("alex", next, sam) }) == std::vector{ State::NoProof }); // somebody else of the fleet
        CHECK(sort({ renewal("alex", next, {}) }) ==
              std::vector{ State::NoProof }); // a stolen server can write that much
        CHECK(sort({ renewal("kim", next, alex) }) == std::vector{ State::NewAccount });
        CHECK(sort({ renewal("alex", sam, alex) }) == std::vector{ State::Rival }); // the key of another account
        CHECK(sort({ renewal("alex", next, alex), renewal("alex", fresh(), alex) }) ==
              std::vector{ State::Rival, State::Rival });
        CHECK(sort({ renewal("alex", next, alex), renewal("alex", next, alex) }) ==
              std::vector{ State::Ready, State::Ready }); // asked twice

        // the proof is for this key, not for any
        auto parsed = base::Json::parse(certs::Renewal::make("alex", next, alex));
        auto otherParsed = base::Json::parse(certs::Renewal::make("alex", fresh(), {}));
        std::string why;
        const auto mixed = certs::Renewal::parse(otherParsed->set("signatures", (*parsed)["signatures"]).dump(), &why);

        REQUIRE(mixed);
        CHECK(sort({ *mixed }) == std::vector{ State::NoProof });

        // a request as an openssl user makes it is read too
        CHECK((certs::Renewal::parse(Request::make("kim", next), &why) && !certs::Renewal::parse("{}", &why)));
    }

    void renewingClearsAwayWhatIsNotInUse()
    {
        TestFleet fleet;

        const Issuer::Validity validity
        {
            fleet.start,
            fleet.start + 90 * TestFleet::kDay
        };

        const std::string first = fleet.person("alex", { "release" });
        const std::string second = fresh();
        const std::string third = fresh();
        auto currentEditor = editor(fleet);

        CHECK_EQ(currentEditor.renew(renewal("alex", second, first), validity), "");
        CHECK_EQ(currentEditor.file().find("alex")->certificates.size(), 2u);
        CHECK_EQ(currentEditor.renew(renewal("alex", third, second), validity),
                 ""); // the second is in use by now, so the first is not
        CHECK_EQ(currentEditor.file().find("alex")->certificates.size(), 2u);
        CHECK_EQ(currentEditor.file().holder(KeyFingerprint::of(first.substr(32))), nullptr);
        CHECK_EQ(currentEditor.renew(renewal("alex", fresh(), first), validity),
                 "nothing proves that the request is alex's own"); // dropped

        // renewed too late: one that has ended still says whose the request is, and is cleared away then
        TestFleet late(base::Time::now() - 200 * TestFleet::kDay);
        const std::string old = late.person("alex", { "release" });
        const std::string now = fresh();
        auto otherEditor = editor(late);
        const auto today = base::Time::now();

        CHECK_EQ(otherEditor.renew(renewal("alex", now, old), { today, today + 90 * TestFleet::kDay }), "");
        CHECK_EQ(otherEditor.file().find("alex")->certificates.size(), 1u);
    }

    void aStolenKeyEndsWithItsAccount()
    {
        TestFleet fleet;

        const Issuer::Validity validity
        {
            fleet.start,
            fleet.start + 90 * TestFleet::kDay
        };

        const std::string alex = fleet.person("alex", { "release", "command:run-script" }, "Alex from IT");
        const std::string next = fresh();

        fleet.account("alex").allMachines = false;
        fleet.account("alex").machines = { "aabbccdd" };

        std::string why;
        auto currentEditor = editor(fleet);

        const certs::TrustEditor::Manifest kept
        {
            "m",
            Signatures::file(DocumentKind::Release, "m", alex)
        };

        const certs::TrustEditor::Manifest other
        {
            "n",
            Signatures::file(DocumentKind::Release, "n", fresh())
        };

        CHECK_EQ(currentEditor.keepReleasesOf("alex", { kept, other, kept }), 1);
        CHECK_EQ(currentEditor.forgetReleasesOf("alex", { kept, other }), 1);
        CHECK_EQ(currentEditor.replace("alex", *Request::parse(Request::make("alex", next), &why), validity),
                 "ask for the new certificate under another id: the old one ends for good");
        REQUIRE(currentEditor.file().find("alex"));
        CHECK_EQ(currentEditor.replace("alex", *Request::parse(Request::make("alex-2", next), &why), validity), "");

        const Account* account = currentEditor.file().find("alex-2");

        REQUIRE((account && !currentEditor.file().find("alex")));
        CHECK((account->label == "Alex from IT" && account->may == fleet.account("alex").may &&
               account->machines == fleet.account("alex").machines && !account->allMachines &&
               account->certificates.size() == 1));
        CHECK(currentEditor.finish(base::Time::now(), &why));
    }

    // The number in a certificate says which kind it is of: one that is out there must go on meaning the same.
    void aKindKeepsItsNumber()
    {
        std::vector<std::string> last;

        for (const Kind k : { Kind::Service, Kind::Person, Kind::Machine, Kind::Automation })
        {
            last.push_back(Certificate::usageOf(k).substr(Certificate::usageOf(k).rfind('.') + 1));
        }

        CHECK_EQ(last, (std::vector<std::string>{ "1", "2", "3", "4" }));
    }

    void automationIsRenewedByAPersonOnly()
    {
        TestFleet fleet;

        fleet.person("alex", { "release" });

        const std::string before = fleet.automation("bot", { "command:check-now" }, { "0011223344556677" });
        const std::string next = fresh();
        const certs::Renewal proven = renewal("bot", next, before);

        CHECK(certs::Renewal::states({ proven }, fleet.file) == std::vector<State>{ State::Alone });

        certs::RenewalRound round;
        round.requests = { proven };
        auto currentEditor = editor(fleet);

        round.renewAll(&currentEditor, { fleet.start, fleet.start + 30 * TestFleet::kDay });
        CHECK((currentEditor.file().find("bot")->certificates.size() == 1 &&
               !currentEditor.file().holder(proven.fingerprint())));
        CHECK_EQ(currentEditor.renew(proven, { fleet.start, fleet.start + 30 * TestFleet::kDay }),
                 ""); // one that was chosen
        CHECK(currentEditor.file().holder(proven.fingerprint()));
        CHECK(!editor(fleet).renew(proven, { fleet.start, fleet.start + 90 * TestFleet::kDay }).empty());
        CHECK_EQ(currentEditor.reach("bot", { "0011223344556677", "8899aabbccddeeff" }), "");
        CHECK_EQ(currentEditor.file().find("bot")->machines.size(), 2u);
        CHECK(!currentEditor.reach("bot", {}).empty()); // that would be every machine
        CHECK((!currentEditor.file().find("bot")->allMachines &&
               !currentEditor.reach("nobody", { "0011223344556677" }).empty()));
        CHECK_EQ(currentEditor.reach("alex", { "0011223344556677" }), "");
        CHECK(!currentEditor.file().find("alex")->covers("8899aabbccddeeff"));
    }

    void anotherRootTakesOver()
    {
        TestFleet fleet;

        fleet.person("alex", { "release" });
        fleet.service("server", { "policy" });
        fleet.automation("bot", { "command:check-now" }, { "0011223344556677" });

        auto currentEditor = editor(fleet);
        std::string why;
        const auto pair = Crypto::generateKeyPair();
        const auto root =
            Issuer::makeRoot("Next", pair.secretKey, { fleet.start, fleet.start + 3650 * TestFleet::kDay }, &why);
        RootChain chain;

        CHECK_EQ(currentEditor.changeRoot(*Issuer::with(*root, pair.secretKey, &why), &chain), "");

        const auto result = currentEditor.finish(base::Time::now(), &why);

        REQUIRE_MESSAGE(result, why);

        Trust machine = fleet.trust();

        CHECK(machine.take(result->json, result->signature, &why) == Trust::Taken::Refused); // not without the chain
        CHECK(machine.take(result->json, result->signature, &why, chain.dump()) == Trust::Taken::Changed);
        CHECK(machine.root() == pair.publicKey);

        for (const char* id : { "alex", "server", "bot" })
        {
            const auto& before = fleet.account(id).certificates[0];
            const auto& after = machine.file()->find(id)->certificates[0];

            CHECK((before.key == after.key && before.from == after.from && before.until == after.until &&
                   before.x509 != after.x509));
        }

        CHECK(Certificate::parse(machine.file()->find("server")->certificates[0].x509, &why)->canIssue());

        // stopped after the chain was written: the same step is found again; another root in its place is not
        auto again = editor(fleet);
        auto rival = editor(fleet);

        CHECK_EQ(again.changeRoot(*Issuer::with(*root, pair.secretKey, &why), &chain), "");
        CHECK_EQ(chain.steps().size(), 1u);

        const auto third = Crypto::generateKeyPair();

        CHECK_EQ(rival.changeRoot(*Issuer::with(*Issuer::makeRoot("Other", third.secretKey,
                                                                  { fleet.start, fleet.start + TestFleet::kDay }, &why),
                                                third.secretKey, &why),
                                  &chain),
                 "roots.json leads to another root than this one");
    }
};

UPDRAFT_CASE(TstCerts, whatIsReadOut)
UPDRAFT_CASE(TstCerts, aRequestProvesItsKey)
UPDRAFT_CASE(TstCerts, whoMayIssueWhat)
UPDRAFT_CASE(TstCerts, theOpensslToolAgrees)
UPDRAFT_CASE(TstCerts, manglingFindsNoOther)
UPDRAFT_CASE(TstCerts, aRenewalProvesWhoAsks)
UPDRAFT_CASE(TstCerts, renewingClearsAwayWhatIsNotInUse)
UPDRAFT_CASE(TstCerts, aStolenKeyEndsWithItsAccount)
UPDRAFT_CASE(TstCerts, aKindKeepsItsNumber)
UPDRAFT_CASE(TstCerts, automationIsRenewedByAPersonOnly)
UPDRAFT_CASE(TstCerts, anotherRootTakesOver)
