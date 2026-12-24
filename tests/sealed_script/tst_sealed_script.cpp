// Encrypted scripts: who can read what, what a hostile fleet server can and cannot do, and the whole way from updraftctl over
// the server to the agent and back.
#include "RootText.h"
#include "../agent/AgentFixture.h"
#include "../support/Fetch.h"
#include "../support/FleetServerTest.h"
#include "ChildProcess.h"
#include "updraft/agent/ScriptSecrecy.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/results/Collector.h"
#include "updraft/sealed_script/PageReader.h"
#include "updraft/sealed_script/ScriptSealer.h"
#include "updraft/sealed_script/SealedOutput.h"

#include "Test.h"
#include "TestLoop.h"
#include "TestUtil.h"

using namespace updraft;
using namespace updraft::sealed_script;
using namespace agenttest;
using base::Crypto;
using base::Json;
using Encryption = AgentConfig::Scripts::Encryption;
using sealed::SealedBox;

namespace {

const std::string kSecret = "echo the-secret-word";

// A machine with a key of its own.
struct Machine {
    test::TempDir dir;
    std::string id;
    fleet::MachineKey key;
    explicit Machine(std::string name) : id(std::move(name)) { std::string why; REQUIRE_MESSAGE(key.load(dir.path() + "/desk.key", &why), why); }
    Json entry(std::vector<std::string> groups = {}) const
    {
        Json g = Json::Array{};
        for (const std::string &x : groups) g.push(x);
        return Json().set("id", id).set("label", "pc-" + id).set("host_groups", g).set("key", MachineCard::of(key, id).toJson());
    }
    SealedBox::Keys box() const { return *SealedBox::keysFor(key.secretKey()); }
};

struct Lab {
    test::TempDir dir;
    Machine a{"aaaa000011112222"}, b{"bbbb000011112222"};
    Crypto::KeyPair me = Crypto::generateKeyPair(), stranger = Crypto::generateKeyPair();
    KnownMachines known{dir.path() + "/keys/machine-keys.json"};

    Json machines() const { Json l = Json::Array{}; l.push(a.entry({"web"})); l.push(b.entry()); return l; }
    fleet::Command plain() const
    {
        fleet::Command c;
        c.id = "cmd-1";
        c.account = "alex";
        c.serial = 7;
        c.action = fleet::CommandAction::RunScript;
        c.allMachines = true;
        c.issued = base::Time::now();
        c.expires = c.issued + std::chrono::hours(1);
        c.script.interpreter = "sh";
        c.script.body = kSecret;
        c.script.args = {"one"};
        return c;
    }
    fleet::CommandTarget all() const { fleet::CommandTarget t; t.all = true; return t; }
    fleet::Command sealed() const
    {
        const auto r = ScriptSealer::seal(plain(), Recipients::of(machines(), all(), known), me.secretKey);
        REQUIRE_MESSAGE(r.command, r.error);
        return *r.command;
    }
    PageReader reader(bool withKey = true)
    {
        PageReader r([this](const std::string &m) { return known.identity(m); });
        if (withKey) REQUIRE(r.addKey(me.secretKey));
        return r;
    }
    void trust() { std::string why; REQUIRE_MESSAGE(known.remember({{a.id, a.key.publicKey()}, {b.id, b.key.publicKey()}}, &why), why); }
    Json chunk(const Machine &from, std::int64_t seq, const std::string &stream, const std::string &text, const std::string &command = "cmd-1") const
    {
        const std::string data = SealedOutput::seal({command, from.id, seq}, stream, text, SealedBox::keysFor(me.secretKey)->publicKey, from.key);
        return Json().set("seq", seq).set("stream", "sealed").set("data", data);
    }
};

Json page(std::vector<Json> chunks, bool final = true, const std::string &outcome = "applied")
{
    Json list = Json::Array{};
    for (Json &c : chunks) list.push(std::move(c));
    Json p = Json().set("chunks", std::move(list)).set("final", final).set("more", false).set("truncated", false);
    return final ? p.set("outcome", outcome) : p;
}

std::string textOf(const Json &page)
{
    std::string s;
    for (const Json &c : page["chunks"].array()) s += c["stream"].asString() + ":" + c["data"].asString() + ";";
    return s;
}

const std::string kPath = "/admin/commands/cmd-1/output?machine=aaaa000011112222&after=";
const std::string kEnd = R"({"outcome":"applied"})";

} // namespace

class TstSealedScript {
public:
    void onlyTheMachinesAndTheSignerReadIt()
    {
        Lab l;
        const fleet::Command sent = l.sealed();
        const std::string wire = fleet::CommandCodec::encode(sent);
        for (const char *word : {"the-secret-word", "interpreter", "one"}) REQUIRE_MESSAGE(!base::Text::contains(wire, word), word);
        std::string why;
        const auto c = fleet::CommandCodec::decode(wire, &why);
        REQUIRE_MESSAGE(c, why);
        REQUIRE((!c->allMachines && c->machines.size() == 2 && c->script.body.empty()));
        for (const Machine *m : {&l.a, &l.b}) {
            const auto s = ScriptSealer::open(*c, m->id, m->box(), &why);
            REQUIRE_MESSAGE(s, why);
            UPDRAFT_COMPARE(s->body, kSecret);
            UPDRAFT_COMPARE(s->args, std::vector<std::string>{"one"});
        }
        REQUIRE(!ScriptSealer::open(*c, l.a.id, l.b.box(), &why));
        REQUIRE(!ScriptSealer::open(*c, "cccc000011112222", l.a.box(), &why));
        UPDRAFT_COMPARE(ScriptSealer::openOwn("cmd-1", c->sealedScript, *SealedBox::keysFor(l.me.secretKey))->body, kSecret);
        REQUIRE(!ScriptSealer::openOwn("cmd-1", c->sealedScript, *SealedBox::keysFor(l.stranger.secretKey)));
        // the same bytes in another command, or for another reader of the output, do not open
        fleet::Command moved = *c;
        moved.id = "cmd-2";
        REQUIRE(!ScriptSealer::open(moved, l.a.id, l.a.box(), &why));
        moved = *c;
        moved.sealedScript.sealTo = SealedBox::keysFor(l.stranger.secretKey)->publicKey;
        REQUIRE(!ScriptSealer::open(moved, l.a.id, l.a.box(), &why));
    }

    void whatCannotBeSealed()
    {
        Lab l;
        const auto to = Recipients::of(l.machines(), l.all(), l.known);
        fleet::Command c = l.plain();
        c.cosign = true;
        REQUIRE(base::Text::contains(ScriptSealer::seal(c, to, l.me.secretKey).error, "two signatures"));
        c = l.plain();
        c.action = fleet::CommandAction::CheckNow;
        REQUIRE(!ScriptSealer::seal(c, to, l.me.secretKey).command);
        REQUIRE(!ScriptSealer::seal(l.plain(), to, "short").command);
        REQUIRE(!ScriptSealer::seal(l.plain(), {}, l.me.secretKey).command);
        c = l.plain();
        c.script.body = std::string(48 * 1024, 'x');   // the longest there is
        REQUIRE(ScriptSealer::seal(c, to, l.me.secretKey).command);
        c = l.sealed();
        c.allMachines = true;
        REQUIRE(!fleet::CommandCodec::decode(fleet::CommandCodec::encode(c)));
        c = l.sealed();
        c.sealedScript.keys.pop_back();
        REQUIRE(!fleet::CommandCodec::decode(fleet::CommandCodec::encode(c)));
    }

    void whoGetsIt()
    {
        Lab l;
        Json machines = l.machines();
        auto r = Recipients::of(machines, l.all(), l.known);
        UPDRAFT_COMPARE(r.problem(), std::string());
        UPDRAFT_COMPARE(r.first.size(), std::size_t(2));
        fleet::CommandTarget t;
        t.groups = {"web"};
        r = Recipients::of(machines, t, l.known);
        REQUIRE((r.ready.size() == 1 && r.ready[0].id == l.a.id));
        t = {};
        t.machines = {l.b.id, "0123456789abcdef"};
        r = Recipients::of(machines, t, l.known);
        UPDRAFT_COMPARE(r.without, std::vector<std::string>{"0123456789ab"});
        REQUIRE(base::Text::contains(r.problem(), "No key for encryption: 0123456789ab"));
        machines.push(Json().set("id", "old").set("label", "old-pc"));
        REQUIRE(base::Text::contains(Recipients::of(machines, l.all(), l.known).problem(), "old-pc"));
        // the server gives machine b another key: refused, whatever it signs with it
        l.trust();
        Machine fake(l.b.id);
        Json forged = Json::Array{};
        forged.push(l.a.entry());
        forged.push(fake.entry());
        r = Recipients::of(forged, l.all(), l.known);
        REQUIRE((r.changed.size() == 1 && r.ready.size() == 1 && r.first.empty()));
        REQUIRE(base::Text::contains(r.problem(), "The key has changed: pc-bbbb000011112222"));
        // the right identity with another box key, or another machine's card
        Json mixed = l.b.entry();
        Json card = mixed["key"];
        card.set("box", fake.entry()["key"]["box"]);
        Json list = Json::Array{};
        list.push(mixed.set("key", card));
        UPDRAFT_COMPARE(Recipients::of(list, l.all(), l.known).without.size(), std::size_t(1));
        REQUIRE(!MachineCard::read(l.a.entry()["key"], l.b.id));
    }

    void keysAreRememberedAndSaidWhenTheyChange()
    {
        Lab l;
        l.trust();
        KnownMachines again(l.known.file());
        std::string why;
        REQUIRE_MESSAGE(again.load(&why), why);
        REQUIRE(again.standing(l.a.id, l.a.key.publicKey()) == KnownMachines::Standing::Known);
        REQUIRE(again.standing(l.a.id, l.b.key.publicKey()) == KnownMachines::Standing::Changed);
        REQUIRE(again.standing("new", l.b.key.publicKey()) == KnownMachines::Standing::First);
        REQUIRE_MESSAGE(again.forget(l.a.id, &why), why);
        REQUIRE_MESSAGE(l.known.load(&why), why);
        REQUIRE(l.known.identity(l.a.id).empty());
        REQUIRE(!l.known.identity(l.b.id).empty());
        KnownMachines compared(l.known.file(), [&](const std::string &m) { return m == l.b.id ? l.a.key.publicKey() : std::string(); });
        REQUIRE(compared.load(&why));
        REQUIRE(compared.standing(l.b.id, l.b.key.publicKey()) == KnownMachines::Standing::Changed);   // what a person compared counts first
        // a damaged file is never taken for an empty one
        for (const char *bad : {"{", "{}", R"({"machines":{"a":"AAAA"}})", "[]"}) {
            REQUIRE(writeFile(l.known.file(), bad));
            REQUIRE_MESSAGE(!l.known.load(&why), bad);
            REQUIRE(!l.known.remember({{"a", l.a.key.publicKey()}}, &why));
            UPDRAFT_COMPARE(readAll(l.known.file()), std::string(bad));
        }
    }

    void theMachinesSide()
    {
        Lab l;
        std::string why;
        const auto side = [&](Encryption mode) {
            agent::ScriptSecrecy s(mode, l.a.id);
            REQUIRE_MESSAGE(s.load(l.a.dir.path() + "/desk.key", &why), why);
            return s;
        };
        const auto off = side(Encryption::Off), on = side(Encryption::On), required = side(Encryption::Required);
        REQUIRE(off.record().isNull());
        REQUIRE(MachineCard::read(on.record()["key"], l.a.id));
        const auto code = [&](const agent::ScriptSecrecy &s, fleet::Command c) { return s.open(&c, &why); };
        const fleet::Command sealed = l.sealed();
        UPDRAFT_COMPARE(code(off, sealed), std::string("sealed-off"));
        UPDRAFT_COMPARE(code(off, l.plain()), std::string());
        UPDRAFT_COMPARE(code(on, l.plain()), std::string());
        UPDRAFT_COMPARE(code(on, sealed), std::string());
        UPDRAFT_COMPARE(code(required, sealed), std::string());
        UPDRAFT_COMPARE(code(required, l.plain()), std::string("clear-text"));
        fleet::Command other = sealed;
        std::swap(other.sealedScript.keys[0], other.sealedScript.keys[1]);
        UPDRAFT_COMPARE(code(on, other), std::string("sealed-key"));
        fleet::Command check = l.plain();
        check.action = fleet::CommandAction::CheckNow;
        UPDRAFT_COMPARE(code(required, check), std::string());   // it has no script to hide
    }

    void theOutputOpens()
    {
        Lab l;
        const Json whole = page({l.chunk(l.a, 1, "out", "hello\n"), l.chunk(l.a, 2, "err", "oops\n"), l.chunk(l.a, 3, "end", kEnd)});
        PageReader r = l.reader();
        Json got = r.read(kPath + "0", whole);
        UPDRAFT_COMPARE(textOf(got), std::string("out:hello\n;err:oops\n;"));
        UPDRAFT_COMPARE(got["sealed"].asString(), std::string("unchecked"));   // the machine is not known here
        l.trust();
        r.again();
        UPDRAFT_COMPARE(r.read(kPath + "0", whole)["sealed"].asString(), std::string("opened"));
        // two views of the same output, each at its own place
        UPDRAFT_COMPARE(r.read(kPath + "3", page({}))["sealed"].asString(), std::string("opened"));
        PageReader blind = l.reader(false);
        got = blind.read(kPath + "0", whole);
        UPDRAFT_COMPARE(got["sealed"].asString(), std::string("no-key"));
        UPDRAFT_COMPARE(textOf(got), std::string());
        REQUIRE(blind.addKey(l.me.secretKey));
        UPDRAFT_COMPARE(blind.read(kPath + "0", whole)["sealed"].asString(), std::string("opened"));
        const Json clear = page({Json().set("seq", 1).set("stream", "out").set("data", "x")});
        REQUIRE(r.read("/admin/commands/cmd-9/output?machine=m&after=0", clear) == clear);   // a script that was not encrypted
        REQUIRE(r.read("/admin/machines", clear) == clear);
    }

    void whatAHostileServerTries()
    {
        Lab l;
        l.trust();
        const auto note = [&](std::vector<Json> chunks, const std::string &outcome = "applied", bool expected = false) {
            PageReader r = l.reader();
            if (expected) r.expect("cmd-1");
            const Json got = r.read(kPath + "0", page(std::move(chunks), true, outcome));
            REQUIRE(!base::Text::contains(textOf(got), "evil"));
            return got["sealed"].asString();
        };
        const Json one = l.chunk(l.a, 1, "out", "1"), two = l.chunk(l.a, 2, "out", "2"), end = l.chunk(l.a, 3, "end", kEnd);
        UPDRAFT_COMPARE(note({one, two, end}), std::string("opened"));
        UPDRAFT_COMPARE(note({one, two}), std::string("missing"));               // the tail
        UPDRAFT_COMPARE(note({one, end}), std::string("missing"));               // the middle
        UPDRAFT_COMPARE(note({two, end}), std::string("missing"));               // the start
        UPDRAFT_COMPARE(note({one, two, end}, "failed"), std::string("forged")); // another outcome than the machine's
        const Json clear = Json().set("seq", 2).set("stream", "out").set("data", "evil");
        UPDRAFT_COMPARE(note({one, clear, end}), std::string("forged"));
        UPDRAFT_COMPARE(note({l.chunk(l.b, 1, "out", "evil"), two, end}), std::string("forged"));                   // another machine
        UPDRAFT_COMPARE(note({l.chunk(Machine(l.a.id), 1, "out", "evil"), two, end}), std::string("forged"));       // a key of its own
        UPDRAFT_COMPARE(note({Json(two).set("seq", 1), Json(one).set("seq", 2), end}), std::string("forged"));      // another order
        UPDRAFT_COMPARE(note({l.chunk(l.a, 1, "out", "evil", "cmd-0"), two, end}), std::string("forged"));          // from an older command
        // sent encrypted from here: clear text or nothing is not the machine's answer
        UPDRAFT_COMPARE(note({Json(clear).set("seq", 1)}, "applied", true), std::string("forged"));
        UPDRAFT_COMPARE(note({}, "applied", true), std::string("missing"));
        UPDRAFT_COMPARE(note({}, "refused", true), std::string());               // it never ran
    }

    void theSignersOwnCopy()
    {
        Lab l;
        const Json answer = Json().set("sealed", fleet::SealedScript::toJson(l.sealed().sealedScript));
        UPDRAFT_COMPARE(l.reader().read("/admin/commands/cmd-1/script", answer)["script"]["body"].asString(), kSecret);
        REQUIRE(l.reader(false).read("/admin/commands/cmd-1/script", answer)["script"].isNull());
        REQUIRE(l.reader().read("/admin/commands/cmd-2/script", answer)["script"].isNull());
    }

    void theOwnersSetting()
    {
        const auto parse = [](const std::string &scripts, std::string *why) {
            return AgentConfig::fromJson(R"({"scope":"user","policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT R"(","products":[{"name":"p","repo":"o/r"}],"scripts":)" + scripts + "}", why);
        };
        std::string why;
        const auto mode = [&](const std::string &scripts) { const auto c = parse(scripts, &why); REQUIRE_MESSAGE(c, why); return c->scripts.encryption; };
        REQUIRE(mode(R"({"enabled":true,"interpreters":["sh"]})") == Encryption::Off);
        REQUIRE(mode(R"({"enabled":true,"interpreters":["sh"],"encryption":"on"})") == Encryption::On);
        REQUIRE(mode(R"({"enabled":true,"interpreters":["sh"],"encryption":"required"})") == Encryption::Required);
        REQUIRE(!parse(R"({"enabled":true,"interpreters":["sh"],"encryption":"maybe"})", &why));
        REQUIRE(!parse(R"({"enabled":true,"interpreters":["sh"],"encryption":true})", &why));
    }

    // updraftctl -> server -> agent -> server -> updraftctl. The server never sees a word of it.
    void allTheWayAndBack()
    {
#ifdef _WIN32
        const std::string shell = "cmd", body = "@echo off\r\necho the-secret-word %1\r\necho a-problem 1>&2\r\n";
#else
        const std::string shell = "sh", body = "echo the-secret-word $1\necho a-problem >&2\n";
#endif
        Fixture f;
        REQUIRE(f.init());
        std::string why, err;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.setPolicy(1, "1.0.0");
        FleetServer::Options so;
        so.reportToken = "agents";
        so.adminToken = "admin";
        so.keepBodies = true;
        so.http.maxRequest = 4 * 1024 * 1024;
        FleetServer server(so);
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), err);
        const std::string base = "http://127.0.0.1:" + std::to_string(server.port()), keyFile = f.root + "/pub.key", script = f.root + "/s.txt";
        REQUIRE(writeFile(script, body));
        REQUIRE(writeFile(keyFile, Crypto::toBase64(f.keys.secretKey)));
        AgentConfig cfg = f.config();
        cfg.report.url = base + "/v1/report";
        cfg.report.token = "agents";
        cfg.report.commands = true;
        cfg.scripts.enabled = true;
        cfg.scripts.interpreters = {shell};
        cfg.scripts.encryption = Encryption::Required;
        const std::string me = agenttest::Fixture::machineHash(cfg);
        const auto ctl = [&](std::vector<std::string> a, bool key = true) {
            test::Process p;
            base::Environment env = base::Environment::system();
            env.insert("UPDRAFT_MACHINE_KEYS", f.root + "/known/machine-keys.json");   // not the person's own
            env.remove("UPDRAFT_SIGNING_KEY");
            f.fleet.tell(f.root, &env);
            p.setProcessEnvironment(env);
            a.insert(a.begin(), "fleet");
            if (a[1] != "machine-keys") for (const char *x : {"--server", base.c_str(), "--token", "admin"}) a.push_back(x);
            if (key) { a.push_back("--key"); a.push_back(keyFile); }
            p.start(UPDRAFTCTL_EXE, a);
            test::Wait::waitFor([&] { return p.state() == test::Process::NotRunning; }, 30000);
            return std::pair<int, std::string>(p.exitCode(), std::string(p.readAllStandardOutput() + p.readAllStandardError()));
        };
        const auto get = [&](const std::string &path) { return Json::parse(test::Fetch::run("GET", base + path, "admin", {}).body).value_or(Json()); };
        TestEngine e(cfg);
        REQUIRE_MESSAGE(e.start(&err), err);
        e.checkNow();
        UPDRAFT_TRY(get("/admin/machines")["machines"][0]["key"].isObject(), 30000);

        const std::vector<std::string> push{"push", "--action", "run-script", "--script", script, "--interpreter", shell, "--arg", "an-argument", "--all"};
        std::vector<std::string> sealed = push;
        sealed.push_back("--encrypt");
        const auto first = ctl(sealed);
        REQUIRE_MESSAGE(first.first == 0, first.second);
        REQUIRE_MESSAGE(base::Text::contains(first.second, "new key for "), first.second);
        const std::string id = get("/admin/commands")["commands"][0]["id"].asString();
        const auto result = [&](const std::string &c) { return get("/admin/commands/" + c + "/machines")["machines"][0]; };
        e.checkNow();
        UPDRAFT_TRY(result(id)["final"].asBool(), 30000);
        UPDRAFT_COMPARE(result(id)["outcome"].asString(), std::string("applied"));
        const std::string stored = get("/admin/commands/" + id + "/output?machine=" + me + "&after=0").dump() + get("/admin/commands/" + id + "/script").dump();
        for (const std::string &text : {FleetServerTest::bodies(server), stored})
            for (const char *word : {"the-secret-word", "an-argument", "a-problem"}) REQUIRE_MESSAGE(!base::Text::contains(text, word), word);

        const auto shown = ctl({"output", "--command", id, "--machine", me});
        REQUIRE_MESSAGE(shown.first == 0, shown.second);
        for (const char *word : {"the-secret-word an-argument", "a-problem", "opened with your key"}) REQUIRE_MESSAGE(base::Text::contains(shown.second, word), shown.second);
        const auto results = ctl({"results", id});
        REQUIRE_MESSAGE((results.first == 0 && base::Text::contains(results.second, "the-secret-word an-argument")), results.second);
        for (const auto &blind : {ctl({"output", "--command", id, "--machine", me}, false), ctl({"results", id}, false)}) {
            REQUIRE_MESSAGE(base::Text::contains(blind.second, "Only the key that signed"), blind.second);
            REQUIRE_MESSAGE(!base::Text::contains(blind.second, "the-secret-word"), blind.second);
        }

        const auto plain = ctl(push);   // this machine takes only encrypted ones
        REQUIRE_MESSAGE(plain.first == 0, plain.second);
        const std::string second = get("/admin/commands")["commands"][0]["id"].asString();
        REQUIRE(second != id);
        e.checkNow();
        UPDRAFT_TRY(result(second)["outcome"].asString() == "refused", 30000);
        UPDRAFT_COMPARE(result(second)["code"].asString(), std::string("clear-text"));

        std::vector<std::string> wrong = sealed;
        wrong.push_back("--cosign");
        UPDRAFT_COMPARE(ctl(wrong).first, 2);
        const auto keys = ctl({"machine-keys"}, false);
        REQUIRE_MESSAGE((keys.first == 0 && base::Text::contains(keys.second, me)), keys.second);
        UPDRAFT_COMPARE(ctl({"machine-keys", "--forget", me}, false).first, 0);
        REQUIRE(ctl({"machine-keys"}, false).second.empty());
    }
};

UPDRAFT_CASE(TstSealedScript, onlyTheMachinesAndTheSignerReadIt)
UPDRAFT_CASE(TstSealedScript, whatCannotBeSealed)
UPDRAFT_CASE(TstSealedScript, whoGetsIt)
UPDRAFT_CASE(TstSealedScript, keysAreRememberedAndSaidWhenTheyChange)
UPDRAFT_CASE(TstSealedScript, theMachinesSide)
UPDRAFT_CASE(TstSealedScript, theOutputOpens)
UPDRAFT_CASE(TstSealedScript, whatAHostileServerTries)
UPDRAFT_CASE(TstSealedScript, theSignersOwnCopy)
UPDRAFT_CASE(TstSealedScript, theOwnersSetting)
UPDRAFT_CASE(TstSealedScript, allTheWayAndBack)
