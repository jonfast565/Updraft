// Replacing the signing key, with a folder as the place to publish to and machines that follow it as an agent does: what
// waits for what, stopping at any moment, and what somebody else may have done meanwhile.
#include "Files.h"
#include "TestUtil.h"
#include "Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/keys/KeyBackup.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/model/Policy.h"
#include "updraft/model/SignedDocument.h"
#include "updraft/model/TrustedKeys.h"
#include "updraft/publish/KeySteps.h"
#include "updraft/rotation/KeyRotation.h"

#include <algorithm>
#include <stdexcept>

using namespace updraft;
using namespace updraft::rotation;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Time;
using keys::KeyRing;
using keys::Role;
using keys::SigningKey;
using keys::State;

namespace {

struct Store final : secret_store::MemoryStore {
    bool persistent() const override { return true; }
    std::string describe() const override { return "the test store"; }
};

struct Crash : std::runtime_error { using runtime_error::runtime_error; };

// What an agent does with what is published, and what it says about it.
struct Machine {
    std::string id;
    TrustedKeys keys;
    std::int64_t serial = 0;
    bool takesPolicy(const std::string &folder) const
    {
        return keys.verify(test::readAll(folder + "/channels.json"), test::readAll(folder + "/channels.json.sig")).empty();
    }
    void check(const std::string &folder)
    {
        std::string why;
        if (Fs::existsAny(folder + "/keys.json")) keys.adopt(test::readAll(folder + "/keys.json"), &why);
        REQUIRE_MESSAGE(why.empty(), why);
        REQUIRE(takesPolicy(folder));   // at no moment is there a policy that a machine which just looked refuses
        serial = Policy::fromJson(test::readAll(folder + "/channels.json"))->serial;
    }
    Json report(base::TimePoint now) const
    {
        Json known = Json::Array{};
        for (const std::string &k : keys.publisher()) known.push(fleet::KeyFingerprint::of(k));
        const std::string ts = Time::toIso(now);
        return Json().set("id", id).set("label", "Desk " + id).set("last_seen", ts)
            .set("trust", Json().set("sequence", keys.sequence()).set("publisher", known).set("commands", known).set("policy", serial).set("received", ts));
    }
};

struct Bench {
    test::TempDir dir;
    std::shared_ptr<Store> store = std::make_shared<Store>();
    std::string folder = dir.filePath("www"), record = dir.filePath("own/rotation.json"), backup = dir.filePath("safe/keys.backup"), index = dir.filePath("own/keys.json");
    std::unique_ptr<KeyRing> ring = std::make_unique<KeyRing>(store, index);
    std::string a = Crypto::generateKeyPair().secretKey, code = keys::RecoveryCode::make();
    base::TimePoint now = Time::now();
    int stopAt = -1, points = 0;
    std::vector<Machine> fleet;

    Bench()
    {
        std::string why;
        for (const char *d : {"www", "own", "safe"}) REQUIRE(Fs::makeDirs(dir.filePath(d)));
        REQUIRE_MESSAGE(ring->add(a, Role::Commands, &why), why);
        policy(1, a);
        release("1.0.0", a);
        for (const char *id : {"0000000000000000", "1111111111111111"}) fleet.push_back(machine(id));
    }
    Machine machine(const std::string &id) const { return {id, TrustedKeys(Crypto::toBase64(SigningKey::publicKeyOf(a)), {}, {})}; }
    static std::string pub(const std::string &secret) { return SigningKey::publicKeyOf(secret); }
    void put(const std::string &name, const std::string &text, const std::string &key) const
    {
        REQUIRE(test::writeFile(folder + "/" + name, text));
        REQUIRE(test::writeFile(folder + "/" + name + ".sig", SignedDocument::sign(text, key)));
    }
    void policy(int serial, const std::string &key, const std::string &version = "1.0.0") const
    {
        put("channels.json", R"({"serial":)" + std::to_string(serial) + R"(,"products":{"acme":{"channels":{"stable":{"version":")" + version + R"("}}}}})", key);
    }
    std::string release(const std::string &version, const std::string &key) const
    {
        const std::string m = R"({"product":"acme","version":")" + version + R"(","released":"2026-12-01T10:00:00Z","artifacts":[{"platform":"linux-x64","asset":"a.upkg","size":1,"sha256":")" + std::string(64, 'a') + R"("}]})";
        put("releases/acme/v" + version + "/manifest.json", m, key);
        return m;
    }
    KeyRotation rotation()
    {
        points = 0;
        return KeyRotation({*ring, record, {}, [this](const std::string &what) { if (points++ == stopAt) throw Crash(what); }, [this] { return now; }});
    }
    KeyRotation::Setup setup(bool silent = false) const
    {
        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = folder;
        return {"https://fleet.example.com", to, keys::RecoveryCode::publicKey(code), backup, {}, silent};
    }
    void on(bool silent = false)
    {
        const std::string why = rotation().setUp(setup(silent));
        REQUIRE_MESSAGE(why.empty(), why);
    }
    static KeyRotation::Fleet reported(const Json &list) { return {"https://fleet.example.com/", list}; }
    KeyRotation::Fleet machines() const
    {
        Json out = Json::Array{};
        for (const Machine &m : fleet) out.push(m.report(now));
        return reported(out);
    }
    void check() { for (Machine &m : fleet) m.check(folder); }
    Status go() { return rotation().advance(machines()); }
    std::string signer() const { return ring->signer(Role::Releases)->publicKey; }
    // Until one key is left again.
    void finish()
    {
        for (int i = 0; i < 6; ++i) {
            check();
            const Status s = go();
            REQUIRE_MESSAGE(s.problem.empty(), s.problem);
            if (s.stage == Stage::Idle) return check();
        }
        REQUIRE(false);
    }
    void begin() { REQUIRE(rotation().startNow().empty()); }
};

} // namespace

class TstRotation {
public:
    void fromOneKeyToTheNext()
    {
        Bench t;
        UPDRAFT_COMPARE(int(t.go().stage), int(Stage::Off));
        t.on();
        Status s = t.go();
        REQUIRE((s.stage == Stage::Idle && s.daysLeft >= 89 && s.done.empty() && !Fs::existsAny(t.folder + "/keys.json")));
        const std::string old = t.signer(), manifest = test::readAll(t.folder + "/releases/acme/v1.0.0/manifest.json"), signature = test::readAll(t.folder + "/releases/acme/v1.0.0/manifest.json.sig");

        t.now += std::chrono::days(91);
        s = t.go();
        REQUIRE_MESSAGE(s.problem.empty(), s.problem);
        UPDRAFT_COMPARE(int(s.stage), int(Stage::Introducing));
        UPDRAFT_COMPARE(s.holdups.size(), std::size_t(2));
        UPDRAFT_COMPARE(s.holdups[0].name, std::string("Desk 0000000000000000"));
        UPDRAFT_COMPARE(t.signer(), old);   // nothing is signed with the new one yet
        t.now = Time::now();                // the new key's age is counted by the real clock
        UPDRAFT_COMPARE(test::readAll(t.folder + "/channels.json").find("\"serial\":1") != std::string::npos, true);

        t.fleet[0].check(t.folder);
        s = t.go();
        UPDRAFT_COMPARE(s.holdups.size(), std::size_t(1));
        t.check();
        s = t.go();
        UPDRAFT_COMPARE(int(s.stage), int(Stage::Confirming));
        UPDRAFT_COMPARE(s.holdups.size(), std::size_t(2));
        REQUIRE(t.signer() != old);
        UPDRAFT_COMPARE(t.ring->openingKeys().size(), std::size_t(2));   // what was encrypted for the old one still opens
        UPDRAFT_COMPARE(int(t.rotation().look(t.machines()).stage), int(Stage::Confirming));
        t.check();
        s = t.go();
        UPDRAFT_COMPARE(int(s.stage), int(Stage::Idle));
        REQUIRE(s.daysLeft >= 80);
        t.check();
        for (const Machine &m : t.fleet) {
            UPDRAFT_COMPARE(m.keys.publisher().size(), std::size_t(1));
            REQUIRE(m.keys.verifyManifest(manifest, signature).empty());
            REQUIRE(!m.keys.verifyManifest(manifest + " ", SignedDocument::sign(manifest + " ", t.a)).empty());
        }
    }

    void aMachineOffForTwoRotations()
    {
        Bench t;
        t.on();
        Machine asleep = t.machine("2222222222222222");
        for (int i = 0; i < 2; ++i) { t.begin(); t.go(); t.finish(); }
        asleep.check(t.folder);
        UPDRAFT_COMPARE(asleep.keys.sequence(), std::int64_t(4));
        REQUIRE(asleep.keys.publisher() == std::vector<std::string>{t.signer()});
        REQUIRE(asleep.keys.verifyManifest(test::readAll(t.folder + "/releases/acme/v1.0.0/manifest.json"), test::readAll(t.folder + "/releases/acme/v1.0.0/manifest.json.sig")).empty());
    }

    // Stopped at each moment in turn, by a crash or a lost connection, and gone on with by a program that remembers nothing.
    void stoppedAnywhere()
    {
        int stops = 0;
        for (int at = 0; at < 40; ++at) {
            Bench t;
            t.on();
            t.begin();
            bool stopped = false;
            int seen = 0;
            for (int i = 0; i < 6; ++i) {
                t.stopAt = stopped ? -1 : at - seen;
                try {
                    const Status s = t.go();
                    REQUIRE_MESSAGE(s.problem.empty(), s.problem);
                    if (s.stage == Stage::Idle) break;
                    seen += t.points;
                } catch (const Crash &) {
                    stopped = true;
                    t.ring = std::make_unique<KeyRing>(t.store, t.index);
                    if (t.ring->next() && Fs::existsAny(t.folder + "/keys.json")) REQUIRE(keys::KeyBackup::covers(*t.ring, keys::RecoveryCode::publicKey(t.code), t.backup));
                }
                t.check();
            }
            if (!stopped) break;
            ++stops;
            t.stopAt = -1;
            t.finish();
            UPDRAFT_COMPARE(t.fleet[0].keys.sequence(), std::int64_t(2));   // one rotation, not two
            REQUIRE(t.fleet[0].keys.publisher() == std::vector<std::string>{t.signer()});
        }
        REQUIRE(stops >= 9);
    }

    void whatHoldsItUp()
    {
        Bench t;
        t.on(true);
        t.begin();
        t.go();
        t.check();
        UPDRAFT_COMPARE(int(t.rotation().advance(std::nullopt).stage), int(Stage::Introducing));   // no answer is not a yes
        KeyRotation::Fleet elsewhere = t.machines();
        elsewhere.server = "https://other.example.com";
        const Status s0 = t.rotation().advance(elsewhere);                            // nor is another fleet's
        REQUIRE((s0.stage == Stage::Introducing && s0.problem.find("https://fleet.example.com") != std::string::npos));
        UPDRAFT_COMPARE(t.rotation().advance(Bench::reported(Json::Array{})).holdups.at(0).id, std::string("nobody"));
        const auto why = [&](const std::function<void(Json &)> &edit) {
            Json m = t.fleet[0].report(t.now);
            edit(m);
            const auto h = t.rotation().advance(Bench::reported(Json::Array{m})).holdups;
            return h.empty() ? std::string() : h[0].why;
        };
        const auto trust = [](Json &m, const char *key, const Json &v) { Json n = m["trust"]; n.set(key, v); m.set("trust", n); };
        const std::string old = fleet::KeyFingerprint::of(Bench::pub(t.a));
        REQUIRE(why([](Json &m) { m.set("trust", Json()); }).starts_with("Has not said which"));
        REQUIRE(why([&](Json &m) { trust(m, "problem", "refused"); }).starts_with("It refused"));
        REQUIRE(why([&](Json &m) { trust(m, "problem", "damaged"); }).starts_with("Its record"));
        REQUIRE(why([&](Json &m) { trust(m, "received", Time::toIso(t.now - std::chrono::days(3))); }).starts_with("Has not said lately"));
        REQUIRE(why([&](Json &m) { trust(m, "publisher", Json::Array{old}); }).starts_with("Does not know"));
        REQUIRE(why([&](Json &m) { trust(m, "publisher", Json::Array{std::string(64, '1')}); }).starts_with("Trusts another"));
        REQUIRE(why([&](Json &m) { trust(m, "commands", Json::Array{old}); }).starts_with("Does not take commands"));
        REQUIRE(t.signer() == Bench::pub(t.a));

        // a person decides, for this step alone; machines nobody can see are never waited for in silence
        t.fleet.push_back(t.machine("2222222222222222"));
        UPDRAFT_COMPARE(t.go().holdups.size(), std::size_t(1));
        REQUIRE(t.rotation().excuse({"2222222222222222"}).empty());
        UPDRAFT_COMPARE(int(t.go().stage), int(Stage::Confirming));
        t.fleet[0].check(t.folder);
        t.fleet[1].check(t.folder);
        const Status s = t.go();
        UPDRAFT_COMPARE(s.holdups.size(), std::size_t(2));
        UPDRAFT_COMPARE(s.holdups[1].id, std::string("silent"));
        t.fleet[2].check(t.folder);
        UPDRAFT_COMPARE(t.go().holdups.size(), std::size_t(1));
        REQUIRE(t.rotation().excuse({"silent"}).empty());
        UPDRAFT_COMPARE(int(t.go().stage), int(Stage::Idle));
    }

    void aReleaseThatWasNotFound()
    {
        Bench t;
        t.on();
        t.begin();
        t.go();
        t.check();
        t.go();
        t.check();
        Fs::removeTree(t.folder + "/releases/acme");
        const Status s = t.go();
        UPDRAFT_COMPARE(int(s.stage), int(Stage::Confirming));
        UPDRAFT_COMPARE(s.holdups.at(0).id, std::string("release:acme 1.0.0"));
        t.release("1.0.0", t.a);
        UPDRAFT_COMPARE(int(t.go().stage), int(Stage::Idle));
    }

    void whatOthersDid()
    {
        Bench t;
        const std::string stranger = Crypto::generateKeyPair().secretKey;
        t.on();
        t.begin();
        t.policy(5, stranger);
        REQUIRE(t.go().problem.find("not signed with your key") != std::string::npos);
        REQUIRE((!t.ring->next() && !Fs::existsAny(t.folder + "/keys.json")));
        t.policy(1, t.a);
        t.go();
        t.check();
        const std::string mine = test::readAll(t.folder + "/keys.json");
        t.policy(5, stranger);   // between two steps: never signed again as if it were ours
        UPDRAFT_COMPARE(int(t.go().stage), int(Stage::Stuck));
        t.policy(6, t.a);

        Fs::remove(t.folder + "/keys.json");   // lost, or an older one put back
        UPDRAFT_COMPARE(int(t.go().stage), int(Stage::Confirming));
        REQUIRE(test::readAll(t.folder + "/keys.json") == mine);

        KeyFile rival;
        REQUIRE(rival.put(*publish::KeySteps::add(KeyChain(Bench::pub(t.a)), t.a, stranger)).empty());
        REQUIRE(test::writeFile(t.folder + "/keys.json", rival.dump()));
        REQUIRE(t.go().problem.find("Another computer") != std::string::npos);
        REQUIRE(test::readAll(t.folder + "/keys.json") == rival.dump());
        REQUIRE(test::writeFile(t.folder + "/keys.json", "{"));
        UPDRAFT_COMPARE(int(t.go().stage), int(Stage::Stuck));
        REQUIRE(test::writeFile(t.folder + "/keys.json", mine));

        // the other computer, which knows nothing, still signs with the old key
        t.policy(9, t.a);
        t.go();
        t.check();
        REQUIRE(t.fleet[0].serial == 10);
        t.finish();
    }

    // A colleague's computer, once the key it has is retired.
    void aComputerLeftBehind()
    {
        Bench t;
        t.on();
        t.begin();
        t.go();
        t.finish();
        KeyRing other(std::make_shared<Store>(), t.dir.filePath("other/keys.json"));
        std::string why;
        REQUIRE(other.add(t.a, Role::Commands, &why));
        KeyRotation r({other, t.dir.filePath("other/rotation.json"), {}});
        REQUIRE(r.setUp(t.setup()).empty());
        REQUIRE(r.advance(t.machines()).problem.find("retired") != std::string::npos);
    }

    void withoutABackupNothingStarts()
    {
        Bench t;
        KeyRotation::Setup s = t.setup();
        s.recoveryKey.clear();
        REQUIRE(!t.rotation().setUp(s).empty());
        s = t.setup();
        s.destination = {};
        REQUIRE(!t.rotation().setUp(s).empty());
        t.on();
        t.begin();
        Fs::removeTree(t.dir.filePath("safe"));   // the disk with the backup is gone
        REQUIRE(t.go().problem.find("backup") != std::string::npos);
        REQUIRE(!Fs::existsAny(t.folder + "/keys.json"));
        REQUIRE(Fs::makeDirs(t.dir.filePath("safe")));
        UPDRAFT_COMPARE(int(t.go().stage), int(Stage::Introducing));
        REQUIRE(!t.rotation().turnOff().empty());
        REQUIRE(!t.rotation().startNow().empty());
        t.finish();
        REQUIRE(t.rotation().turnOff().empty());
    }

    // The computer is lost halfway: the backup and the written code are enough on another one.
    void onAnotherComputer()
    {
        for (const bool switched : {false, true}) {
            Bench t;
            t.on();
            t.begin();
            t.go();
            t.check();
            if (switched) t.go();
            std::string why;
            const auto entries = keys::KeyBackup::open(t.backup, t.code, &why);
            REQUIRE_MESSAGE(entries, why);
            t.store = std::make_shared<Store>();
            t.index = t.dir.filePath("new/keys.json");
            t.record = t.dir.filePath("new/rotation.json");
            t.ring = std::make_unique<KeyRing>(t.store, t.index);
            UPDRAFT_COMPARE(t.ring->restore(*entries, &why).value_or(-1), 2);
            t.on();
            t.finish();
            UPDRAFT_COMPARE(t.fleet[0].keys.sequence(), std::int64_t(2));
        }
    }

    void aKeySavedForBothPurposes()
    {
        Bench t;
        std::string why;
        REQUIRE(t.ring->add(t.a, Role::Releases, &why));
        t.on();
        t.begin();
        t.go();
        t.finish();
        REQUIRE((t.ring->signer(Role::Commands)->publicKey == t.signer() && t.signer() != Bench::pub(t.a)));
    }

    void oneProgramAtATime()
    {
        Bench t;
        t.on();
        t.begin();
        REQUIRE(Fs::makeDirs(t.record + ".lock"));
        REQUIRE((t.go().stage == Stage::Idle && !t.ring->next() && !t.rotation().startNow().empty()));
        Fs::removeTree(t.record + ".lock");
        UPDRAFT_COMPARE(int(t.go().stage), int(Stage::Introducing));
    }
};

UPDRAFT_CASE(TstRotation, fromOneKeyToTheNext)
UPDRAFT_CASE(TstRotation, aMachineOffForTwoRotations)
UPDRAFT_CASE(TstRotation, stoppedAnywhere)
UPDRAFT_CASE(TstRotation, whatHoldsItUp)
UPDRAFT_CASE(TstRotation, aReleaseThatWasNotFound)
UPDRAFT_CASE(TstRotation, whatOthersDid)
UPDRAFT_CASE(TstRotation, aComputerLeftBehind)
UPDRAFT_CASE(TstRotation, withoutABackupNothingStarts)
UPDRAFT_CASE(TstRotation, onAnotherComputer)
UPDRAFT_CASE(TstRotation, aKeySavedForBothPurposes)
UPDRAFT_CASE(TstRotation, oneProgramAtATime)
