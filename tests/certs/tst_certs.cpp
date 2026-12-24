// Certificates: what is issued reads back and also checks out with the openssl tool; what does not fit is refused.
#include "Test.h"
#include "TestFleet.h"
#include "Utility.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

using namespace updraft;
using base::Crypto;
using certs::Certificate;
using certs::Issuer;
using certs::Request;
using test::TestFleet;
using Kind = Certificate::Kind;

class TstCerts {
public:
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
        const auto b64 = [](std::string s) { std::string out; bool in = false; for (const std::string &l : base::Text::split(s, '\n')) { if (l.rfind("-----", 0) == 0) { in = !in; continue; } if (in) out += l; } return out; };
        std::string der = *Crypto::fromBase64Up(b64(pem), 4096);
        der.replace(der.find("alex"), 4, "eve!");
        CHECK(!Request::parse("-----BEGIN CERTIFICATE REQUEST-----\n" + Crypto::toBase64(der) + "\n-----END CERTIFICATE REQUEST-----\n", &why));
    }

    void whoMayIssueWhat()
    {
        TestFleet f;
        f.service("server", {"policy"});
        const auto serverPair = Crypto::generateKeyPair();
        const Certificate server = f.certificate(f.account("server"), serverPair, {f.start, f.start + 90 * TestFleet::kDay});
        CHECK((server.canIssue() && server.kind() == Kind::Service && server.issuedBy(f.root.front())));
        std::string why;
        const auto root = Issuer::with(f.root.front(), f.rootPair.secretKey, &why), byServer = Issuer::with(server, serverPair.secretKey, &why);
        REQUIRE((root && byServer));
        const auto request = *Request::parse(Request::make("0a1b", Crypto::generateKeyPair().secretKey), &why);
        const Issuer::Validity v{f.start, f.start + TestFleet::kDay};
        const auto machine = byServer->issue(request, {Kind::Machine, v}, &why);
        REQUIRE_MESSAGE(machine, why);
        CHECK((machine->issuedBy(server) && !machine->issuedBy(f.root.front()) && !machine->canIssue()));
        CHECK(!byServer->issue(request, {Kind::Person, v}, &why));      // a server makes nobody a person
        CHECK(!byServer->issue(request, {Kind::Service, v}, &why));
        CHECK(!root->issue(request, {Kind::Machine, v}, &why));
        CHECK(!root->issue(request, {Kind::Root, v}, &why));
        CHECK(!root->issue(request, {Kind::Person, {v.until, v.from}}, &why));
        const auto person = root->issue(request, {Kind::Person, v, true}, &why);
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
        TestFleet f;
        f.service("server", {"policy"});
        base::ScratchDir dir;
        const std::string root = dir.path() + "/root.pem", server = dir.path() + "/server.pem", machine = dir.path() + "/machine.pem";
        std::string why;
        const auto pair = Crypto::generateKeyPair();
        const Certificate s = f.certificate(f.account("server"), pair, {f.start, f.start + 90 * TestFleet::kDay});
        const auto request = Request::parse(Request::make("0a1b", Crypto::generateKeyPair().secretKey), &why);
        const auto m = Issuer::with(s, pair.secretKey, &why)->issue(*request, {Kind::Machine, {f.start, f.start + TestFleet::kDay}}, &why);
        REQUIRE((base::Fs::writeFileAtomic(root, f.root.front().pem()) && base::Fs::writeFileAtomic(server, s.pem()) && base::Fs::writeFileAtomic(machine, m->pem())));
        CHECK_EQ(run({"verify", "-x509_strict", "-CAfile", root, server}), 0);
        CHECK_EQ(run({"verify", "-x509_strict", "-CAfile", root, "-untrusted", server, machine}), 0);
        CHECK_NE(run({"verify", "-x509_strict", "-CAfile", root, machine}), 0);
    }

    void manglingFindsNoOther()
    {
        TestFleet f;
        f.person("alex", {"release"});
        const std::string good = f.account("alex").certificates[0].x509;
        test::Random rng(0xCE27);
        for (int i = 0; i < 3000; ++i) {
            std::string bad = good;
            for (int n = 0; n < 1 + int(rng.bounded(3u)); ++n) bad[rng.bounded(std::uint32_t(bad.size()))] = char(rng.bounded(256u));
            std::string why;
            const auto c = Certificate::parse(bad, &why);
            if (!c) REQUIRE(!why.empty());
            else REQUIRE((bad == good || !c->issuedBy(f.root.front())));
        }
    }

private:
    static int run(const std::vector<std::string> &args) { return base::Process::run(OPENSSL_EXE, args).exitCode; }
};

UPDRAFT_CASE(TstCerts, aRequestProvesItsKey)
UPDRAFT_CASE(TstCerts, whoMayIssueWhat)
UPDRAFT_CASE(TstCerts, theOpensslToolAgrees)
UPDRAFT_CASE(TstCerts, manglingFindsNoOther)
