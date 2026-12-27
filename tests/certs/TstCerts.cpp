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
        const auto r = Request::parse(pem, &why);
        REQUIRE_MESSAGE(r, why);
        CHECK_EQ(r->name(), "alex");
        CHECK_EQ(r->key(), pair.publicKey);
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
        TestFleet f;
        f.service("server", { "policy" });
        const auto serverPair = Crypto::generateKeyPair();
        const Certificate server =
            f.certificate(f.account("server"), serverPair, { f.start, f.start + 90 * TestFleet::kDay });
        CHECK((server.canIssue() && server.kind() == Kind::Service && server.issuedBy(f.root.front())));
        std::string why;
        const auto root = Issuer::with(f.root.front(), f.rootPair.secretKey, &why);
        const auto byServer = Issuer::with(server, serverPair.secretKey, &why);
        REQUIRE((root && byServer));
        const auto request = *Request::parse(Request::make("0a1b", Crypto::generateKeyPair().secretKey), &why);

        const Issuer::Validity v
        {
            f.start,
            f.start + TestFleet::kDay
        };

        const auto machine = byServer->issue(request, { Kind::Machine, v }, &why);
        REQUIRE_MESSAGE(machine, why);
        CHECK((machine->issuedBy(server) && !machine->issuedBy(f.root.front()) && !machine->canIssue()));
        CHECK(!byServer->issue(request, { Kind::Person, v }, &why)); // a server makes nobody a person
        CHECK(!byServer->issue(request, { Kind::Service, v }, &why));
        CHECK(!root->issue(request, { Kind::Machine, v }, &why));
        CHECK(!root->issue(request, { Kind::Root, v }, &why));
        CHECK(!root->issue(request, { Kind::Person, { v.until, v.from } }, &why));
        const auto person = root->issue(request, { Kind::Person, v, true }, &why);
        CHECK((person && !person->canIssue()));
        CHECK(!Issuer::with(*person, serverPair.secretKey, &why));
        CHECK(!Issuer::with(server, f.rootPair.secretKey, &why));
        CHECK(!Certificate::parseRoot(server.pem(), &why));
        CHECK(Certificate::parseRoot(f.root.front().pem(), &why));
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

        TestFleet f;
        f.service("server", { "policy" });
        base::ScratchDir dir;
        const std::string root = dir.path() + "/root.pem";
        const std::string server = dir.path() + "/server.pem";
        const std::string machine = dir.path() + "/machine.pem";
        std::string why;
        const auto pair = Crypto::generateKeyPair();
        const Certificate s = f.certificate(f.account("server"), pair, { f.start, f.start + 90 * TestFleet::kDay });
        const auto request = Request::parse(Request::make("0a1b", Crypto::generateKeyPair().secretKey), &why);
        const auto m = Issuer::with(s, pair.secretKey, &why)
                           ->issue(*request, { Kind::Machine, { f.start, f.start + TestFleet::kDay } }, &why);
        REQUIRE((base::Fs::writeFileAtomic(root, f.root.front().pem()) && base::Fs::writeFileAtomic(server, s.pem()) &&
                 base::Fs::writeFileAtomic(machine, m->pem())));
        CHECK_EQ(run({ "verify", "-x509_strict", "-CAfile", root, server }), 0);
        CHECK_EQ(run({ "verify", "-x509_strict", "-CAfile", root, "-untrusted", server, machine }), 0);
        CHECK_NE(run({ "verify", "-x509_strict", "-CAfile", root, machine }), 0);
    }

    void manglingFindsNoOther()
    {
        TestFleet f;
        f.person("alex", { "release" });

        const std::string good = f.account("alex").certificates[0].x509;
        test::Random rng(0xCE27);
        for (int i = 0; i < 3000; ++i)
        {
            std::string bad = good;

            for (int n = 0; n < 1 + int(rng.bounded(3u)); ++n)
            {
                bad[rng.bounded(std::uint32_t(bad.size()))] = char(rng.bounded(256u));
            }

            std::string why;
            const auto c = Certificate::parse(bad, &why);
            if (!c)
            {
                REQUIRE(!why.empty());
            }
            else
            {
                REQUIRE((bad == good || !c->issuedBy(f.root.front())));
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
        const auto r = certs::Renewal::parse(certs::Renewal::make(id, secret, present), &why);
        REQUIRE_MESSAGE(r, why);
        return *r;
    }

    static certs::TrustEditor editor(const TestFleet& f)
    {
        std::string why;
        auto e =
            certs::TrustEditor::open(*Issuer::with(f.root.back(), f.rootPair.secretKey, &why), f.json(), f.sig(), &why);
        REQUIRE_MESSAGE(e, why);
        return *e;
    }

    static std::string fresh() { return Crypto::generateKeyPair().secretKey; }

    void aRenewalProvesWhoAsks()
    {
        TestFleet f;
        const std::string alex = f.person("alex", { "release" });
        const std::string sam = f.person("sam", { "release" });
        const std::string next = fresh();
        const auto sort = [&](std::vector<certs::Renewal> all)
        {
            return certs::Renewal::states(all, f.file);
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
        auto a = base::Json::parse(certs::Renewal::make("alex", next, alex));
        auto b = base::Json::parse(certs::Renewal::make("alex", fresh(), {}));
        std::string why;
        const auto mixed = certs::Renewal::parse(b->set("signatures", (*a)["signatures"]).dump(), &why);
        REQUIRE(mixed);
        CHECK(sort({ *mixed }) == std::vector{ State::NoProof });
        // a request as an openssl user makes it is read too
        CHECK((certs::Renewal::parse(Request::make("kim", next), &why) && !certs::Renewal::parse("{}", &why)));
    }

    void renewingClearsAwayWhatIsNotInUse()
    {
        TestFleet f;

        const Issuer::Validity v
        {
            f.start,
            f.start + 90 * TestFleet::kDay
        };

        const std::string first = f.person("alex", { "release" });
        const std::string second = fresh();
        const std::string third = fresh();
        auto e = editor(f);
        CHECK_EQ(e.renew(renewal("alex", second, first), v), "");
        CHECK_EQ(e.file().find("alex")->certificates.size(), 2u);
        CHECK_EQ(e.renew(renewal("alex", third, second), v), ""); // the second is in use by now, so the first is not
        CHECK_EQ(e.file().find("alex")->certificates.size(), 2u);
        CHECK_EQ(e.file().holder(KeyFingerprint::of(first.substr(32))), nullptr);
        CHECK_EQ(e.renew(renewal("alex", fresh(), first), v),
                 "nothing proves that the request is alex's own"); // dropped
        // renewed too late: one that has ended still says whose the request is, and is cleared away then
        TestFleet late(base::Time::now() - 200 * TestFleet::kDay);
        const std::string old = late.person("alex", { "release" });
        const std::string now = fresh();
        auto l = editor(late);
        const auto today = base::Time::now();
        CHECK_EQ(l.renew(renewal("alex", now, old), { today, today + 90 * TestFleet::kDay }), "");
        CHECK_EQ(l.file().find("alex")->certificates.size(), 1u);
    }

    void aStolenKeyEndsWithItsAccount()
    {
        TestFleet f;

        const Issuer::Validity v
        {
            f.start,
            f.start + 90 * TestFleet::kDay
        };

        const std::string alex = f.person("alex", { "release", "command:run-script" }, "Alex from IT");
        const std::string next = fresh();
        f.account("alex").allMachines = false;
        f.account("alex").machines = { "aabbccdd" };
        std::string why;
        auto e = editor(f);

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

        CHECK_EQ(e.keepReleasesOf("alex", { kept, other, kept }), 1);
        CHECK_EQ(e.forgetReleasesOf("alex", { kept, other }), 1);
        CHECK_EQ(e.replace("alex", *Request::parse(Request::make("alex", next), &why), v),
                 "ask for the new certificate under another id: the old one ends for good");
        REQUIRE(e.file().find("alex"));
        CHECK_EQ(e.replace("alex", *Request::parse(Request::make("alex-2", next), &why), v), "");
        const Account* a = e.file().find("alex-2");
        REQUIRE((a && !e.file().find("alex")));
        CHECK((a->label == "Alex from IT" && a->may == f.account("alex").may &&
               a->machines == f.account("alex").machines && !a->allMachines && a->certificates.size() == 1));
        CHECK(e.finish(base::Time::now(), &why));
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
        TestFleet f;
        f.person("alex", { "release" });
        const std::string before = f.automation("bot", { "command:check-now" }, { "0011223344556677" });
        const std::string next = fresh();
        const certs::Renewal proven = renewal("bot", next, before);
        CHECK(certs::Renewal::states({ proven }, f.file) == std::vector<State>{ State::Alone });
        certs::RenewalRound round;
        round.requests = { proven };
        auto e = editor(f);
        round.renewAll(&e, { f.start, f.start + 30 * TestFleet::kDay });
        CHECK((e.file().find("bot")->certificates.size() == 1 && !e.file().holder(proven.fingerprint())));
        CHECK_EQ(e.renew(proven, { f.start, f.start + 30 * TestFleet::kDay }), ""); // one that was chosen
        CHECK(e.file().holder(proven.fingerprint()));
        CHECK(!editor(f).renew(proven, { f.start, f.start + 90 * TestFleet::kDay }).empty());
        CHECK_EQ(e.reach("bot", { "0011223344556677", "8899aabbccddeeff" }), "");
        CHECK_EQ(e.file().find("bot")->machines.size(), 2u);
        CHECK(!e.reach("bot", {}).empty()); // that would be every machine
        CHECK((!e.file().find("bot")->allMachines && !e.reach("nobody", { "0011223344556677" }).empty()));
        CHECK_EQ(e.reach("alex", { "0011223344556677" }), "");
        CHECK(!e.file().find("alex")->covers("8899aabbccddeeff"));
    }

    void anotherRootTakesOver()
    {
        TestFleet f;
        f.person("alex", { "release" });
        f.service("server", { "policy" });
        f.automation("bot", { "command:check-now" }, { "0011223344556677" });
        auto e = editor(f);
        std::string why;
        const auto pair = Crypto::generateKeyPair();
        const auto root = Issuer::makeRoot("Next", pair.secretKey, { f.start, f.start + 3650 * TestFleet::kDay }, &why);
        RootChain chain;
        CHECK_EQ(e.changeRoot(*Issuer::with(*root, pair.secretKey, &why), &chain), "");
        const auto s = e.finish(base::Time::now(), &why);
        REQUIRE_MESSAGE(s, why);
        Trust machine = f.trust();
        CHECK(machine.take(s->json, s->signature, &why) == Trust::Taken::Refused); // not without the chain
        CHECK(machine.take(s->json, s->signature, &why, chain.dump()) == Trust::Taken::Changed);
        CHECK(machine.root() == pair.publicKey);

        for (const char* id : { "alex", "server", "bot" })
        {
            const auto& before = f.account(id).certificates[0];
            const auto& after = machine.file()->find(id)->certificates[0];
            CHECK((before.key == after.key && before.from == after.from && before.until == after.until &&
                   before.x509 != after.x509));
        }

        CHECK(Certificate::parse(machine.file()->find("server")->certificates[0].x509, &why)->canIssue());
        // stopped after the chain was written: the same step is found again; another root in its place is not
        auto again = editor(f);
        auto rival = editor(f);
        CHECK_EQ(again.changeRoot(*Issuer::with(*root, pair.secretKey, &why), &chain), "");
        CHECK_EQ(chain.steps().size(), 1u);
        const auto third = Crypto::generateKeyPair();
        CHECK_EQ(rival.changeRoot(*Issuer::with(*Issuer::makeRoot("Other", third.secretKey,
                                                                  { f.start, f.start + TestFleet::kDay }, &why),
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
