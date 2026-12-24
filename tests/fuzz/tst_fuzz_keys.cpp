// Mutation fuzzing of the trust file, its record, certificate requests and key backups: anyone on the way may change them.
#include "Test.h"
#include "TestFleet.h"
#include "updraft/certs/RenewalRound.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/base/Fs.h"
#include "updraft/keys/KeyBackup.h"
#include "updraft/keys/SigningKey.h"

#include "FuzzSupport.h"

using namespace updraft;

class TstFuzzKeys {
public:
    // What the root signs is read only after its signature; the reader still has to stand anything, and take only what it would write.
    void aMangledTrustFile()
    {
        test::Random rng(0x6E75);
        test::TestFleet f;
        f.person("alex", {"release", "command:run-script"}, "Alex from IT");
        f.person("sam", {"command:run-script"});
        f.service("server", {"policy", "software"});
        f.file.cosign = {"run-script"};
        f.file.revoked = {"eve"};
        f.file.keptReleases = {std::string(64, 'a')};
        const std::string good = f.json(), sig = f.sig();
        const Trust before = f.trust();
        int refused = 0;
        for (int i = 0; i < kTextIters; ++i) {
            const std::string bad = mutate(rng, good);
            std::string why;
            const auto read = TrustFile::parse(bad, &why);
            if (!read) { ++refused; REQUIRE(!why.empty()); }
            else REQUIRE(read->problem().empty());
            Trust t = before;
            REQUIRE((bad == good || t.take(bad, sig, &why) == Trust::Taken::Refused));
            REQUIRE(t.json() == good);
            REQUIRE((sig == mutate(rng, sig) || t.file()->accounts.size() == 3));
        }
        REQUIRE(refused > kTextIters / 2);
    }

    void aMangledRecordTrustsNoStranger()
    {
        test::Random rng(0x5E7);
        test::TestFleet f;
        f.person("alex", {"release"});
        const Trust t = f.trust();
        const std::string saved = t.toJson(), key = f.file.accounts[0].certificates[0].key;
        for (int i = 0; i < kTextIters; ++i) {
            Trust m(f.root.front().key(), certs::Certificate::checkedBy(f.root.front()));
            m.restore(mutate(rng, saved));
            if (!m.file()) continue;
            REQUIRE((m.file()->accounts.size() == 1 && m.file()->accounts[0].certificates[0].key == key));
        }
    }

    // A renewal round comes from the server, or from a stick somebody carried: whatever is done to it, nobody gets in who has no proof.
    void aMangledRoundRenewsNobodyElse()
    {
        test::Random rng(0x90D);
        test::TestFleet f;
        const std::string alex = f.person("alex", {"release"});
        f.person("sam", {"command:run-script"});
        const std::string next = base::Crypto::generateKeyPair().secretKey, thief = base::Crypto::generateKeyPair().secretKey;
        certs::RenewalRound r;
        r.json = f.json();
        r.signature = f.sig();
        for (const std::string &text : {certs::Renewal::make("alex", next, alex), certs::Renewal::make("sam", thief, thief)}) {
            r.texts.push_back(text);
            r.requests.push_back(*certs::Renewal::parse(text, nullptr));
        }
        const std::string good = r.toJson().dump(), wanted = keys::SigningKey::publicKeyOf(next);
        const Trust known = f.trust();
        const auto from = f.start;
        int renewed = 0;
        for (int i = 0; i < kTextIters / 4; ++i) {
            const auto o = base::Json::parse(i ? mutate(rng, good) : good);
            std::string why;
            const auto round = o ? certs::RenewalRound::parse(*o, &why) : std::nullopt;
            if (!round) continue;
            auto e = round->edit(*certs::Issuer::with(f.root.front(), f.rootPair.secretKey, &why), known, &why);
            if (!e) { REQUIRE(!why.empty()); continue; }
            const auto done = round->renewAll(&*e, {from, from + 90 * test::TestFleet::kDay});
            REQUIRE((done.renewed.empty() || done.renewed == std::vector<std::string>{"alex"}));
            UPDRAFT_COMPARE(e->file().find("sam")->certificates.size(), std::size_t(1));
            for (const AccountCertificate &c : e->file().find("alex")->certificates) REQUIRE((c.key == wanted || c.key == f.account("alex").certificates[0].key));
            renewed += !done.renewed.empty();
        }
        REQUIRE(renewed > 0);
    }

    // Changes to a policy come from the network, and the server signs what they make: all of a list or nothing, and only a policy that is one.
    void aMangledListOfChanges()
    {
        test::Random rng(0xC4A);
        const std::string good = R"([{"do":"promote","product":"app","channel":"stable","version":"2.0.0","rollout":5},{"do":"pin","product":"app","who":"host-group:lab","version":"1.0.0"},)"
                                 R"({"do":"recall","product":"app","version":"1.5.0"},{"do":"expire","days":30}])";
        int refused = 0, made = 0;
        const std::string key = base::Crypto::generateKeyPair().secretKey;
        const auto now = base::Time::now();
        const auto shown = [&](publish::PolicyEditor e) { std::string bad; const auto done = e.finish(key, &bad, now); return done ? done->json : bad; };
        const std::string before = shown(publish::PolicyEditor::empty());
        for (int i = 0; i < kTextIters; ++i) {
            const auto list = base::Json::parse(i ? mutate(rng, good) : good);
            std::string why;
            const auto changes = list ? publish::PolicyChanges::parse(*list, &why) : std::nullopt;
            if (!changes) { ++refused; REQUIRE((!list || !why.empty())); continue; }
            auto editor = publish::PolicyEditor::empty();
            if (!changes->apply(&editor).empty()) { ++refused; UPDRAFT_COMPARE(shown(editor), before); continue; }
            ++made;
            REQUIRE(!changes->describe().empty());
        }
        REQUIRE((refused > 0 && made > 0));
    }

    void aMangledRequest()
    {
        test::Random rng(0x207);
        const auto pair = base::Crypto::generateKeyPair();
        const std::string good = certs::Request::make("alex", pair.secretKey);
        for (int i = 0; i < kTextIters; ++i) {
            std::string why;
            const auto r = certs::Request::parse(mutate(rng, good), &why);
            if (!r) REQUIRE(!why.empty());
            else REQUIRE((r->name() == "alex" && r->key() == pair.publicKey));   // signed with its own key: another name or key breaks that
        }
    }

    // Whatever is done to a certificate: it is not the root's any more, unless it is still the same one. Trust files hold them, so they come from outside.
    void aMangledCertificate()
    {
        test::Random rng(0x509);
        test::TestFleet f;
        f.person("alex", {"release"});
        const certs::Certificate &root = f.root.front();
        const std::string good = f.file.accounts[0].certificates[0].x509, pem = root.pem();
        std::string why;
        REQUIRE(certs::Certificate::parse(good, &why));
        int read = 0;
        for (int i = 0; i < kTextIters; ++i) {
            why.clear();
            const std::string bad = mutate(rng, good);
            const auto c = certs::Certificate::parse(bad, &why);
            if (!c) REQUIRE(!why.empty());
            else if (bad != good) { ++read; REQUIRE(!c->issuedBy(root)); }
            const auto r = certs::Certificate::parseRoot(mutate(rng, pem), &why);
            if (r) REQUIRE(r->key() == root.key());
        }
        REQUIRE(read < kTextIters);
    }

    // No damaged chain leads to a root that did not sign it, and no damaged renewal proves anything about another key.
    void aMangledChainAndRenewal()
    {
        test::Random rng(0x2007);
        test::TestFleet f;
        const std::string alex = f.person("alex", {"release"});
        const Trust before = f.trust();
        f.changeRoot();
        ++f.file.serial;
        const auto next = base::Crypto::generateKeyPair();
        const std::string roots = f.roots(), renewal = certs::Renewal::make("alex", next.secretKey, alex);
        for (int i = 0; i < kTextIters / 2; ++i) {
            std::string why;
            Trust t = before;
            if (t.take(f.json(), f.sig(), &why, mutate(rng, roots)) == Trust::Taken::Changed) REQUIRE(t.root() == f.root.back().key());
            else REQUIRE((t.root() == before.root() && !why.empty()));
            why.clear();
            const auto r = certs::Renewal::parse(mutate(rng, renewal), &why);
            if (!r) REQUIRE(!why.empty());
            else if (r->provenBy(f.file)) REQUIRE(r->request().key() == next.publicKey);
        }
    }

    // A backup opens to the keys that were put in, or not at all.
    void aMangledBackup()
    {
        test::Random rng(0xBAC);
        base::ScratchDir dir;
        std::string why;
        const std::string file = dir.path() + "/backup", code = keys::RecoveryCode::make();
        const auto pair = base::Crypto::generateKeyPair();
        keys::KeyRing ring(std::make_shared<secret_store::MemoryStore>(), {});
        REQUIRE(ring.add(pair.secretKey, &why));
        REQUIRE(keys::KeyBackup::write(ring, keys::RecoveryCode::publicKey(code), file).empty());
        const std::string good = *base::Fs::readFile(file, 1 << 20);
        for (int i = 0; i < 300; ++i) {
            REQUIRE(base::Fs::writeFileAtomic(file, mutate(rng, good)));
            why.clear();
            const auto got = keys::KeyBackup::open(file, code, &why);
            if (!got) REQUIRE(!why.empty());
            else REQUIRE((got->size() == 1 && got->front().key == pair.secretKey));
        }
        for (int i = 0; i < kTextIters; ++i)
            if (const auto read = keys::RecoveryCode::read(mutate(rng, code))) REQUIRE(keys::RecoveryCode::read(*read) == read);
    }
};

UPDRAFT_CASE(TstFuzzKeys, aMangledTrustFile)
UPDRAFT_CASE(TstFuzzKeys, aMangledRecordTrustsNoStranger)
UPDRAFT_CASE(TstFuzzKeys, aMangledBackup)
UPDRAFT_CASE(TstFuzzKeys, aMangledRoundRenewsNobodyElse)
UPDRAFT_CASE(TstFuzzKeys, aMangledListOfChanges)
UPDRAFT_CASE(TstFuzzKeys, aMangledRequest)
UPDRAFT_CASE(TstFuzzKeys, aMangledChainAndRenewal)
UPDRAFT_CASE(TstFuzzKeys, aMangledCertificate)
