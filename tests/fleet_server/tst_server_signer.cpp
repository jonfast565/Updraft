// The fleet server's own account: whom it signs for, what it never signs, and that its key is renewed and replaced without losing its place.
#include "../accounts/AccountsServer.h"
#include "TestFleet.h"
#include "Files.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/certs/RenewalRound.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/PolicyPublisher.h"
#include "updraft/secret_store/FileStore.h"

#include <algorithm>
#include <filesystem>

using namespace updraft;
using accounts::Role;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Text;
using base::Time;
using certs::Issuer;
using certs::Renewal;
using certs::RenewalRound;
using certs::TrustEditor;
using publish::PolicyFile;
using test::AccountsServer;
using test::TestFleet;

class TstServerSigner {
    static constexpr std::chrono::hours kDay{24};

    // A server that hands out a folder, and the fleet whose root is somewhere else.
    struct Bench {
        test::TempDir dir;
        std::string updates = dir.path() + "/updates", keys = dir.path() + "/signer", rootFile = dir.path() + "/root.pem", tokens = dir.path() + "/fleet.sqlite", admin;
        TestFleet fleet;
        std::string alex = fleet.person("alex", {"release", "policy"});
        std::string signAs = "server-berlin";
        std::unique_ptr<AccountsServer> s;

        Bench()
        {
            REQUIRE(Fs::makeDirs(updates));
            REQUIRE(Fs::writeFileAtomic(rootFile, fleet.root.front().pem()));
            REQUIRE(Fs::writeFileAtomic(updates + "/trust.json", fleet.json()));
            REQUIRE(Fs::writeFileAtomic(updates + "/trust.json.sig", fleet.sig()));
            open();
            s->add("ada", Role::Admin);
            admin = s->token("ada");
            s->enrol(admin);
        }
        void open()   // again: it starts from what is on the disk
        {
            s = std::make_unique<AccountsServer>(tokens);
            s->options().updates.folder = updates;
            s->options().rootFile = rootFile;
            s->options().signer = {signAs, keys};
            s->start();
        }
        AccountsServer::Answer post(const std::string &path, const Json &body) { return s->call("POST", path, admin, body); }
        Json signer() { return s->call("GET", "/admin/signer", admin).body["signer"]; }
        RenewalRound round()
        {
            std::string why;
            const auto a = s->call("GET", "/admin/requests", admin);
            auto r = RenewalRound::parse(a.body, &why);
            REQUIRE_MESSAGE(r, (why + a.text));
            return *r;
        }
        Issuer root() const
        {
            std::string why;
            return *Issuer::with(fleet.root.back(), fleet.rootPair.secretKey, &why);
        }
        static Issuer::Validity days(int n) { const auto from = std::chrono::floor<std::chrono::seconds>(Time::now()) - std::chrono::minutes(5); return {from, from + n * kDay}; }
        // Where the root is: what waits is looked at, changed by `f`, and goes back.
        AccountsServer::Answer atTheRoot(const std::function<void(const RenewalRound &, TrustEditor &)> &f)
        {
            const RenewalRound r = round();
            std::string why;
            auto e = r.edit(root(), certs::Certificate::trustIn(fleet.root.front()), &why);
            REQUIRE_MESSAGE(e, why);
            f(r, *e);
            const auto next = e->finish(Time::now(), &why);
            REQUIRE_MESSAGE(next, why);
            return post("/admin/trust", r.answer(*next, r.roots));
        }
        void admit(int lasts = 90)
        {
            const auto a = atTheRoot([&](const RenewalRound &r, TrustEditor &e) {
                REQUIRE(r.requests.size() == 1);
                UPDRAFT_COMPARE(e.add(r.requests[0].request(), {Account::Kind::Service, "Berlin", {"policy", "settings", "software"}, {}}, days(lasts)), std::string());
            });
            REQUIRE_MESSAGE(a.status == 200, a.text);
        }
        PolicyFile policy() const { return {Fs::readFile(updates + "/channels.json", 1 << 20).value_or(""), Fs::readFile(updates + "/channels.json.sig", 1 << 20).value_or("")}; }
        std::string base() const { const auto p = policy(); return p.json.empty() ? std::string() : Crypto::sha256Hex(p.json); }
        static Json promote(const std::string &version) { return Json(Json::Array{Json().set("do", "promote").set("product", "app").set("channel", "stable").set("version", version)}); }
        AccountsServer::Answer change(const Json &changes) { return post("/admin/policy", Json().set("base", base()).set("changes", changes)); }
        // What a machine set up with the first root makes of the published policy.
        std::string machineSays() const
        {
            Trust t = certs::Certificate::trustIn(fleet.root.front());
            std::string why;
            const auto roots = Fs::readFile(updates + "/roots.json", 1 << 20);
            t.take(*Fs::readFile(updates + "/trust.json", 1 << 20), *Fs::readFile(updates + "/trust.json.sig", 1 << 20), &why, roots.value_or(""));
            const auto p = policy();
            return t.verifyPolicy(p.json, p.signature, std::string(32, 'a'), Time::now());
        }
        bool recorded(const std::string &event, const std::string &part)
        {
            const Json entries = s->call("GET", "/admin/audit?limit=200", admin).body["entries"];
            return std::any_of(entries.array().begin(), entries.array().end(), [&](const Json &e) { return e["event"].asString() == event && Text::contains(e.dump(), part); });
        }
    };

public:
    void signsForAnAdminWithASecondFactorAndNobodyElse()
    {
        Bench b;
        const Json waiting = b.signer();
        UPDRAFT_COMPARE(waiting["account"].asString(), std::string("server-berlin"));
        UPDRAFT_COMPARE(waiting["problem"].asString(), std::string("it waits for its certificate"));
        UPDRAFT_COMPARE(b.change(Bench::promote("1.0.0")).status, 409);
        REQUIRE(b.policy().json.empty());
        b.admit();
        UPDRAFT_COMPARE(b.signer()["problem"].asString(), std::string());

        b.s->add("olga", Role::Operator);
        b.s->add("arne", Role::Admin);
        const std::string op = b.s->token("olga"), plain = b.s->token("arne");
        b.s->enrol(op);
        const Json one = Json().set("base", "").set("changes", Bench::promote("1.0.0"));
        for (const std::string &who : {op, plain, std::string("shared"), std::string()})
            for (const char *path : {"/admin/policy", "/admin/trust", "/admin/signer"}) REQUIRE_MESSAGE(b.s->call("POST", path, who, one).status == (who.empty() ? 401 : 403), path);
        REQUIRE(b.policy().json.empty());

        const auto a = b.post("/admin/policy", one);
        REQUIRE_MESSAGE(a.status == 200, a.text);
        UPDRAFT_COMPARE(b.machineSays(), std::string());
        UPDRAFT_COMPARE(a.body["file"].asString(), b.policy().json);
        REQUIRE(b.recorded("policy-signed", "ada"));
        REQUIRE(b.recorded("policy-signed", "promote app 1.0.0"));
        // two people at once: the second one looks again
        UPDRAFT_COMPARE(b.post("/admin/policy", one).status, 409);
        REQUIRE(b.recorded("signing-refused", "Look at it again"));
    }

    void signsOnlyWhatItMadeItself()
    {
        Bench b;
        b.admit();
        REQUIRE(b.change(Bench::promote("1.0.0")).status == 200);
        const std::string before = b.policy().json;
        for (const char *bad : {R"([{"do":"sign","text":"{}"}])", R"([{"do":"promote","product":"app","channel":"stable","version":"2.0.0","packages":["evil"]}])", R"({"serial":99})", "[]", R"([{"do":"rollout","product":"nope","channel":"stable","rollout":5}])"})
            REQUIRE_MESSAGE(b.change(*Json::parse(bad)).status == 400, bad);
        UPDRAFT_COMPARE(b.policy().json, before);
        // Somebody at the folder changed it: not signed over, but an admin who looked through it can say so.
        REQUIRE(Fs::writeFileAtomic(b.updates + "/channels.json", Text::replaceAll(before, "1.0.0", "1.0.1")));
        UPDRAFT_COMPARE(b.change(Bench::promote("2.0.0")).status, 409);
        REQUIRE(!b.machineSays().empty());
        UPDRAFT_COMPARE(b.change(Json(Json::Array{Json().set("do", "resign")})).status, 200);
        UPDRAFT_COMPARE(b.machineSays(), std::string());
        // too many at once
        int refused = 0;
        for (int i = 0; i < 30; ++i) refused += b.change(Bench::promote("2.0." + std::to_string(i))).status == 429;
        REQUIRE(refused > 5);
        b.s->clock += 3600;
        UPDRAFT_COMPARE(b.change(Bench::promote("3.0.0")).status, 200);
    }

    // With the server's key, its database and its folder.
    void aStolenServerCanDoNoMore()
    {
        Bench b;
        b.admit();
        REQUIRE(b.change(Bench::promote("1.0.0")).status == 200);
        std::string why;
        auto store = secret_store::FileStore::open(b.keys, &why);
        keys::KeyRing ring(std::move(store), b.keys + "/keys.json");
        const std::string stolen = ring.signingKey().key;
        REQUIRE(!stolen.empty());
        Trust t = certs::Certificate::trustIn(b.fleet.root.front());
        const std::string json = *Fs::readFile(b.updates + "/trust.json", 1 << 20), sig = *Fs::readFile(b.updates + "/trust.json.sig", 1 << 20);
        REQUIRE(t.take(json, sig, &why) == Trust::Taken::Changed);
        const std::string me = keys::SigningKey::publicKeyOf(stolen);
        for (const char *right : {"release", "command:run-script", "command:terminal", "command:desktop", "protected-settings", "enrol", "grant"}) REQUIRE_MESSAGE(!t.signingProblem(right, me, Time::now()).empty(), right);
        REQUIRE(!t.verifyRelease("{}", Signatures::file(DocumentKind::Release, "{}", stolen), std::string(32, 'a'), Time::now()).empty());
        // Itself with every right, signed by itself; and the file of the root from before it was admitted
        TrustFile more = *t.file();
        more.serial += 5;
        for (Account &a : more.accounts) a.may = {"release"};
        const std::string mine = more.dump();
        Trust later = t;
        REQUIRE(later.take(mine, Signatures::file(DocumentKind::Trust, mine, stolen), &why) == Trust::Taken::Refused);
        REQUIRE(later.take(b.fleet.json(), b.fleet.sig(), &why) != Trust::Taken::Changed);
        // A renewal in somebody else's name is not one it can prove; whoever has the root sees that, and an old trust file too.
        RenewalRound r = b.round();
        const std::string forged = Renewal::make("alex", Crypto::generateKeyPair().secretKey, stolen);
        r.requests = {*Renewal::parse(forged, &why)};
        auto e = r.edit(b.root(), t, &why);
        REQUIRE_MESSAGE(e, why);
        REQUIRE(r.renewAll(&*e, Bench::days(90)).renewed.empty());
        r.json = b.fleet.json();
        r.signature = b.fleet.sig();
        REQUIRE(!r.edit(b.root(), t, &why));
        REQUIRE(Text::contains(why, "older"));
    }

    // From the request to the new key's signature, the server is started afresh after each step.
    void renewsItsKeyAndSignsThePolicyAgain()
    {
        Bench b;
        b.admit(20);   // near its end from the start
        REQUIRE(b.change(Bench::promote("1.0.0")).status == 200);
        const std::string old = b.signer()["fingerprint"].asString();
        b.open();
        const RenewalRound r = b.round();
        REQUIRE((r.requests.size() == 1 && r.requests[0].hasProof()));
        const std::string next = r.requests[0].fingerprint();
        UPDRAFT_COMPARE(b.signer()["next"]["fingerprint"].asString(), next);
        UPDRAFT_COMPARE(b.round().requests[0].fingerprint(), next);   // the same key, however often it is asked
        b.open();
        UPDRAFT_COMPARE(b.round().requests[0].fingerprint(), next);
        REQUIRE(b.change(Bench::promote("1.1.0")).status == 200);     // the old key signs meanwhile
        const auto products = [&] { return (*Json::parse(b.policy().json))["products"].dump(); };
        const std::string same = products(), before = b.policy().json;

        // The new trust file is put into the folder by hand while the server is off.
        std::string why;
        auto e = b.round().edit(b.root(), certs::Certificate::trustIn(b.fleet.root.front()), &why);
        const auto done = b.round().renewAll(&*e, Bench::days(90));
        REQUIRE((done.renewed == std::vector<std::string>{"server-berlin"} && done.refused.empty()));
        const auto file = e->finish(Time::now(), &why);
        b.s.reset();
        REQUIRE(Fs::writeFileAtomic(b.updates + "/trust.json", file->json));
        REQUIRE(Fs::writeFileAtomic(b.updates + "/trust.json.sig", file->signature));
        b.open();
        UPDRAFT_COMPARE(b.signer()["fingerprint"].asString(), next);
        REQUIRE(old != next);
        REQUIRE(b.round().requests.empty());
        REQUIRE(b.policy().json != before);
        UPDRAFT_COMPARE(products(), same);
        REQUIRE(Text::contains(b.policy().signature, next));
        UPDRAFT_COMPARE(b.machineSays(), std::string());
        const std::string settled = b.policy().json;
        b.open();
        UPDRAFT_COMPARE(b.policy().json, settled);   // once is enough
    }

    void aPersonsRequestTravelsThroughTheServer()
    {
        Bench b;
        b.admit();
        const std::string manifest = R"({"format":1,"product":"app"})";
        for (const auto &[tag, key] : {std::pair{"v1", b.alex}, std::pair{"v2", Crypto::generateKeyPair().secretKey}}) {
            const std::string at = b.updates + "/releases/app/" + tag;
            const std::string text = manifest + tag;
            REQUIRE((Fs::makeDirs(at) && Fs::writeFileAtomic(at + "/manifest.json", text) && Fs::writeFileAtomic(at + "/manifest.json.sig", Signatures::file(DocumentKind::Release, text, key))));
        }
        b.s->add("olga", Role::Operator);
        const std::string op = b.s->token("olga"), fresh = Crypto::generateKeyPair().secretKey;
        const auto ask = [&](const std::string &text) { return b.s->call("POST", "/admin/requests", op, Json().set("request", text)); };
        const auto a = ask(Renewal::make("alex", fresh, b.alex));
        REQUIRE_MESSAGE(a.status == 200, a.text);
        UPDRAFT_COMPARE(ask(Renewal::make("alex", fresh, b.alex)).status, 200);   // the same one again
        UPDRAFT_COMPARE(ask("nonsense").status, 400);
        UPDRAFT_COMPARE(b.s->call("GET", "/admin/requests", op).status, 403);
        REQUIRE((b.round().requests.size() == 1 && b.round().releases.size() == 1));
        // another key in the same name: a person has to look, and takes one away
        const std::string rival = ask(Renewal::make("alex", Crypto::generateKeyPair().secretKey, "")).body["fingerprint"].asString();
        const auto now = Trust(b.fleet.trust()).file();
        REQUIRE(Renewal::states(b.round().requests, *now)[0] == Renewal::State::Rival);
        UPDRAFT_COMPARE(b.s->call("DELETE", "/admin/requests/" + rival, op).status, 403);
        UPDRAFT_COMPARE(b.s->call("DELETE", "/admin/requests/" + rival, b.admin).status, 200);
        const auto done = b.atTheRoot([](const RenewalRound &r, TrustEditor &e) {
            const auto d = r.renewAll(&e, Bench::days(90));
            REQUIRE((d.renewed == std::vector<std::string>{"alex"} && d.kept == 1));
        });
        REQUIRE_MESSAGE(done.status == 200, done.text);
        REQUIRE(b.round().requests.empty());
        REQUIRE(b.recorded("trust-published", "ada"));
        for (int i = 0; i < 10; ++i) REQUIRE(ask(Renewal::make("p" + std::to_string(i), Crypto::generateKeyPair().secretKey, "")).status == 200);
        UPDRAFT_COMPARE(ask(Renewal::make("p10", Crypto::generateKeyPair().secretKey, "")).status, 429);
    }

    void aStaleTrustFileIsNotTaken()
    {
        Bench b;
        const RenewalRound first = b.round();
        b.admit();
        std::string why;
        auto e = first.edit(b.root(), certs::Certificate::trustIn(b.fleet.root.front()), &why);
        REQUIRE(e->revoke("alex").empty());
        auto next = e->finish(Time::now(), &why);
        UPDRAFT_COMPARE(b.post("/admin/trust", first.answer(*next, "")).status, 409);
        RenewalRound lie = b.round();
        UPDRAFT_COMPARE(b.post("/admin/trust", lie.answer(*next, "")).status, 400);   // the right base, but no newer file
        next->signature = Signatures::file(DocumentKind::Trust, next->json, b.alex);
        UPDRAFT_COMPARE(b.post("/admin/trust", lie.answer(*next, "")).status, 400);
        REQUIRE(b.recorded("signing-refused", "trust file"));
    }

    void aStolenKeyIsReplaced()
    {
        Bench b;
        b.admit();
        REQUIRE(b.change(Bench::promote("1.0.0")).status == 200);
        UPDRAFT_COMPARE(b.post("/admin/signer", Json().set("replace", "alex")).status, 400);
        UPDRAFT_COMPARE(b.post("/admin/signer", Json().set("replace", "server-berlin-2")).status, 200);
        b.open();
        REQUIRE((b.round().requests.size() == 1 && !b.round().requests[0].hasProof()));
        const std::string said = ServerSigner::toCompare(b.round().texts[0]);
        REQUIRE((Text::contains(said, "server-berlin-2") && Text::contains(said, b.round().requests[0].fingerprint())));
        REQUIRE(ServerSigner::toCompare("").empty());
        const auto done = b.atTheRoot([](const RenewalRound &r, TrustEditor &e) {
            REQUIRE(r.renewAll(&e, Bench::days(90)).renewed.empty());   // nobody proves it: one at a time
            UPDRAFT_COMPARE(e.replace("server-berlin", r.requests[0].request(), Bench::days(90)), std::string());
        });
        REQUIRE_MESSAGE(done.status == 200, done.text);
        UPDRAFT_COMPARE(b.signer()["account"].asString(), std::string("server-berlin-2"));
        // What the stolen key signed counts no longer, and is not signed again unasked: a thief may have written it.
        REQUIRE(!b.machineSays().empty());
        UPDRAFT_COMPARE(b.change(Bench::promote("2.0.0")).status, 409);
        UPDRAFT_COMPARE(b.change(Json(Json::Array{Json().set("do", "resign")})).status, 200);
        UPDRAFT_COMPARE(b.machineSays(), std::string());
        b.open();
        UPDRAFT_COMPARE(b.signer()["account"].asString(), std::string("server-berlin-2"));   // still started with the first name
        UPDRAFT_COMPARE(b.change(Bench::promote("2.0.0")).status, 200);

        // Revoked without a word: it asks for nothing, until it is given another name, and then with another key.
        const std::string gone = b.signer()["fingerprint"].asString();
        REQUIRE(b.atTheRoot([](const RenewalRound &, TrustEditor &e) { REQUIRE(e.revoke("server-berlin-2").empty()); }).status == 200);
        REQUIRE(b.round().requests.empty());
        REQUIRE(Text::contains(b.signer()["problem"].asString(), "revoked"));
        b.signAs = "server-berlin-3";
        b.open();
        REQUIRE((b.round().requests.size() == 1 && b.round().requests[0].account() == "server-berlin-3" && b.round().requests[0].fingerprint() != gone));
    }

    void followsAnotherRoot()
    {
        Bench b;
        b.admit();
        REQUIRE(b.change(Bench::promote("1.0.0")).status == 200);
        const auto next = Crypto::generateKeyPair();
        std::string why;
        const auto c = Issuer::makeRoot("Second root", next.secretKey, Bench::days(3650), &why);
        const RenewalRound r = b.round();
        auto e = r.edit(b.root(), certs::Certificate::trustIn(b.fleet.root.front()), &why);
        RootChain chain;
        UPDRAFT_COMPARE(e->changeRoot(*Issuer::with(*c, next.secretKey, &why), &chain), std::string());
        const auto file = e->finish(Time::now(), &why);
        const auto a = b.post("/admin/trust", r.answer(*file, chain.dump()));
        REQUIRE_MESSAGE(a.status == 200, a.text);
        UPDRAFT_COMPARE(b.machineSays(), std::string());
        b.open();   // still with the first root's file
        UPDRAFT_COMPARE(b.change(Bench::promote("2.0.0")).status, 200);
        UPDRAFT_COMPARE(b.machineSays(), std::string());
    }

    // The same from the command line: beside the server, and with the root on a computer of its own.
    void fromTheCommandLine()
    {
        Bench b;
        const auto at = [&](const std::string &name) { return b.dir.path() + "/" + name; };
        REQUIRE(Fs::writeFileAtomic(at("root.key"), Crypto::toBase64(b.fleet.rootPair.secretKey), Fs::Access::Private, nullptr));
        std::string said;
        const auto run = [&](std::vector<std::string> args) {
            const auto r = base::Process::run(UPDRAFTCTL_EXE, args);
            said = r.output + r.errorOutput;
            return r.exitCode;
        };
        const std::vector<std::string> server{"--server", b.s->base(), "--token", b.admin}, root{"--root", b.rootFile, "--root-key", at("root.key")};
        const auto cert = [&](std::vector<std::string> args, const std::vector<std::vector<std::string>> &more) {
            args.insert(args.begin(), "cert");
            for (const auto &m : more) args.insert(args.end(), m.begin(), m.end());
            return run(args);
        };
        const auto policy = [&](std::vector<std::string> args, const std::string &token) {
            args.insert(args.begin(), "policy");
            args.insert(args.end(), {"--server", b.s->base() + "/", "--fleet-token", token});
            return run(args);
        };
        REQUIRE_MESSAGE(cert({"status"}, {server}) == 0, said);
        const std::string key = b.round().requests[0].fingerprint();
        REQUIRE((Text::contains(said, "waits: server-berlin") && Text::contains(said, key) && Text::contains(said, "new account")));
        CHECK_EQ(cert({"renew"}, {server, root}), 0);
        CHECK(Text::contains(said, "without a look"));
        REQUIRE_MESSAGE(cert({"issue", key.substr(0, 16), "--service", "--may", "policy,settings,software", "--days", "20"}, {server, root}) == 0, said);
        REQUIRE_MESSAGE(policy({"promote", "app", "1.0.0", "--rollout", "5"}, b.admin) == 0, said);
        CHECK(Text::contains(said, "signed and published by"));
        CHECK_EQ(b.machineSays(), std::string());
        CHECK_EQ(policy({"promote", "app", "1.0.1"}, "shared"), 1);
        CHECK_EQ(policy({"rollout", "nope", "50"}, b.admin), 1);

        // Its certificate ends soon, so it has asked again. Carried away, granted, and carried back.
        b.open();
        const std::vector<std::string> again{"--server", b.s->base(), "--token", b.admin}, carried{"--round", at("round.json"), "--out", at("answer.json")};
        REQUIRE_MESSAGE(cert({"status", "--out", at("round.json")}, {again}) == 0, said);
        const std::string before = b.signer()["fingerprint"].asString();
        CHECK_EQ(cert({"renew", "--round", at("round.json")}, {root}), 1);   // nowhere to put it
        REQUIRE_MESSAGE(cert({"renew"}, {carried, root}) == 0, said);
        CHECK(Text::contains(said, "renewed until"));
        CHECK_EQ(b.signer()["fingerprint"].asString(), before);
        REQUIRE_MESSAGE(cert({"publish", at("answer.json")}, {again}) == 0, said);
        CHECK(b.signer()["fingerprint"].asString() != before);
        CHECK_EQ(cert({"publish", at("answer.json")}, {again}), 0);          // again: it is there
        CHECK_EQ(b.machineSays(), std::string());

        // People only, and back
        REQUIRE_MESSAGE(cert({"mode", "people"}, {again, root}) == 0, said);
        CHECK(Text::contains(said, "server-berlin may now: nothing"));
        CHECK_EQ(b.change(Bench::promote("2.0.0")).status, 409);
        REQUIRE_MESSAGE(cert({"mode", "two-people"}, {again, root}) == 0, said);
        CHECK((Text::contains(said, "run-script") && Text::contains(said, "warning: ")));   // nobody there could sign one yet
        REQUIRE_MESSAGE(cert({"mode", "central"}, {again, root}) == 0, said);

        // Another root. The machines were told nothing.
        REQUIRE(run({"cert", "root", "Second root", "--out", at("new.pem"), "--key-out", at("new.key")}) == 0);
        REQUIRE_MESSAGE(cert({"change-root", "--new-root", at("new.pem"), "--new-root-key", at("new.key")}, {again, root}) == 0, said);
        CHECK_EQ(b.machineSays(), std::string());                   // the server has its right back, so what it signed counts
        CHECK_EQ(b.change(Bench::promote("2.0.0")).status, 200);
        CHECK_EQ(b.machineSays(), std::string());
        CHECK_EQ(cert({"revoke", "alex"}, {again, root}), 1);       // the old root decides nothing any more
        CHECK_EQ(cert({"revoke", "alex", "--root", at("new.pem"), "--root-key", at("new.key")}, {again}), 0);
        CHECK_EQ(run({"verify", b.updates + "/channels.json", "--root", b.rootFile}), 0);
    }

    void keepsItsKeyToItself()
    {
        test::TempDir dir;
        const std::string updates = dir.path() + "/updates";
        REQUIRE(Fs::makeDirs(updates + "/in"));
        const auto problem = [&](const std::string &keys) { return ServerSigner::Options::problem({"berlin", keys}, updates, "root.pem"); };
        REQUIRE(!problem(updates).empty());
        REQUIRE(!problem(updates + "/in/keys").empty());
        REQUIRE(!problem(dir.path()).empty());
        REQUIRE(!problem(dir.path() + "/x/../updates/keys").empty());
        UPDRAFT_COMPARE(problem(dir.path() + "/updates-keys"), std::string());
        REQUIRE(!ServerSigner::Options::problem({"berlin", ""}, updates, "root.pem").empty());
        REQUIRE(!ServerSigner::Options::problem({"berlin", dir.path() + "/k"}, "", "root.pem").empty());
#ifndef _WIN32
        std::error_code ec;
        std::filesystem::create_directory_symlink(updates, dir.path() + "/elsewhere", ec);
        REQUIRE(!problem(dir.path() + "/elsewhere/keys").empty());
#endif
        std::string why;
        const std::string folder = dir.path() + "/k";
        { auto s = secret_store::FileStore::open(folder, &why); REQUIRE(s); REQUIRE(s->keep("a", std::string("\0x", 2), "")); }
        auto s = secret_store::FileStore::open(folder, &why);
        REQUIRE(s->read("a").secret == std::string("\0x", 2));
        REQUIRE(base::TrustedPath::isPrivate(folder + "/secrets.json"));
        REQUIRE((s->remove("a") && !s->read("a").secret && !s->read("a").refused));
        REQUIRE(Fs::writeFileAtomic(folder + "/secrets.json", "{", Fs::Access::Private, &why));
        REQUIRE((!secret_store::FileStore::open(folder, &why) && Text::contains(why, "damaged")));
        REQUIRE((!s->keep("b", "x", "") && s->read("b").refused));   // never written over
#ifndef _WIN32
        std::filesystem::permissions(folder + "/secrets.json", std::filesystem::perms(0644));
        REQUIRE((!secret_store::FileStore::open(folder, &why) && Text::contains(why, "read by others")));
#endif
    }
};

UPDRAFT_CASE(TstServerSigner, signsForAnAdminWithASecondFactorAndNobodyElse)
UPDRAFT_CASE(TstServerSigner, signsOnlyWhatItMadeItself)
UPDRAFT_CASE(TstServerSigner, aStolenServerCanDoNoMore)
UPDRAFT_CASE(TstServerSigner, renewsItsKeyAndSignsThePolicyAgain)
UPDRAFT_CASE(TstServerSigner, aPersonsRequestTravelsThroughTheServer)
UPDRAFT_CASE(TstServerSigner, aStaleTrustFileIsNotTaken)
UPDRAFT_CASE(TstServerSigner, aStolenKeyIsReplaced)
UPDRAFT_CASE(TstServerSigner, followsAnotherRoot)
UPDRAFT_CASE(TstServerSigner, fromTheCommandLine)
UPDRAFT_CASE(TstServerSigner, keepsItsKeyToItself)
