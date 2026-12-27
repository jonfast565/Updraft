// Files sent back for a signed collect command: only the owner's listed ones, never through a link, readable by nobody but
// the one who signed, and all the way from the agent over the relay to updraftctl.
#include "RootText.h"
#include "AgentFixture.h"
#include "FleetServer.h"
#include "../support/Fetch.h"
#include "../support/FleetServerTest.h"
#include "../support/Joined.h"
#include "ChildProcess.h"
#include "Urls.h"
#include "updraft/agent/BundleRunner.h"
#include "updraft/base/Fs.h"
#include "updraft/bundle/BundleMaker.h"
#include "updraft/bundle/BundleReader.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/package/Tar.h"
#include "updraft/package/Zstd.h"
#include "updraft/model/Signatures.h"

#include "Test.h"
#include "TestLoop.h"
#include "TestUtil.h"

#include <filesystem>

using namespace updraft;
using namespace agenttest;
using base::Crypto;
using base::Json;
using bundle::BundleMaker;
using bundle::BundleReader;
using bundle::OwnFile;

namespace
{

std::string noise(std::size_t n)
{
    return Crypto::randomBytes(n);
} // does not compress

struct Folder
{
    test::TempDir dir;
    Crypto::KeyPair key = Crypto::generateKeyPair(), machine = Crypto::generateKeyPair();
    std::string root = base::Fs::utf8(std::filesystem::canonical(base::Fs::path(dir.path())));

    std::string file(const std::string& name, const std::string& data) const
    {
        REQUIRE(writeFile(root + "/" + name, data));
        return root + "/" + name;
    }

    fleet::Collect ask(std::vector<std::string> names) const { return { std::move(names) }; }

    BundleMaker::Options options(std::map<std::string, std::vector<std::string>> entries) const
    {
        return
        {
            std::move(entries),
            "cmd-1",
            "abcdef01",
            root + "/state",
            { key.publicKey },
            sign(),
            2048 * 1024,
            nullptr
        };
    }

    SealedOutput::Sign sign() const
    {
        return [this](std::string_view t)
        {
            return Signature::make(DocumentKind::Output, t, machine.secretKey)->signature;
        };
    }

    std::unique_ptr<MachineIdentity> identity() const
    {
        return test::Joined::in(root + "/identity", "abcdef01", machine);
    }

    BundleReader::Bundle open(const std::string& sealed) const
    {
        return BundleReader::open(Crypto::toBase64(sealed), key.secretKey, "cmd-1", "abcdef01", { machine.publicKey });
    }
};

// An archive as somebody else would make it.
std::string packed(const std::vector<pkg::TarEntry>& entries)
{
    std::string tar, why;
    pkg::TarWriter w(
        [&](const char* d, std::int64_t n)
        {
            tar.append(d, std::size_t(n));
            return true;
        });

    for (const auto& e : entries)
    {
        REQUIRE_MESSAGE(w.addEntry(e, &why), why);
    }

    w.finish();
    return pkg::ZstdCompressor::compress(tar);
}

pkg::TarEntry entry(const std::string& path, const std::string& data, char type = '0')
{
    pkg::TarEntry e;
    e.path = path;
    e.data = data;
    e.type = type;
    return e;
}

std::string listOf(const std::string& entry, const std::string& file, const std::string& command = "cmd-1")
{
    return R"({"v":1,"command":")" + command + R"(","machine":"abcdef01","entries":[{"name":")" + entry +
           R"(","files":[{"name":")" + file + R"("}]}]})";
}

} // namespace

class TstCollect
{
public:
    void onlyWhatThePatternNames()
    {
        for (const char* good : { "/var/log/nginx/*.log", "/var/log/app-?.txt", "/etc/hosts" })
        {
            REQUIRE_MESSAGE(OwnFile::validPattern(good), good);
        }

        for (const char* bad :
             { "", "logs/*.log", "/var/*/x.log", "/var/log/../../etc/shadow", "/var/log/", "/var/lo\ng/x" })
        {
            REQUIRE_MESSAGE(!OwnFile::validPattern(bad), bad);
        }

        REQUIRE(bundle::BundlePack::matches("*.log", "a.log"));
        REQUIRE(bundle::BundlePack::matches("a*b*c", "a--b-b-c"));
        REQUIRE(bundle::BundlePack::matches("?", "x"));
        REQUIRE(!bundle::BundlePack::matches("*.log", "a.log.1"));
        REQUIRE(!bundle::BundlePack::matches("?", ""));
        REQUIRE(!bundle::BundlePack::matches(std::string(40, '*') + "b",
                                             std::string(5000, 'a'))); // at once, not after years
    }

    void packedSealedAndOpenedAgain()
    {
        Folder f;
        const std::string one = f.file("a.log", "first\n"), two = f.file("b.log", std::string("\0\xff bytes", 8));
        f.file("notes.txt", "not asked for");
        const auto r =
            BundleMaker::make(f.ask({ "web", "empty" }), f.options(
            {
                { "web", { f.root + "/*.log", one } },
                { "empty", { f.root + "/*.nothing" } },
                { "other", { f.root + "/notes.txt" } }
            }));
        REQUIRE_MESSAGE(r.ok(), r.code);
        REQUIRE(base::Text::contains(r.summary, "web: 2 files, 1 KiB\n"));
        REQUIRE(base::Text::contains(r.summary, "empty: no files\n"));
        REQUIRE(!base::Text::contains(r.summary, ".log")); // the server sees this text
        REQUIRE(!base::Text::contains(r.sealed, "first"));
        const auto b = f.open(r.sealed);
        REQUIRE_MESSAGE(b.ok(), b.problem);
        UPDRAFT_COMPARE(b.files.size(), std::size_t(2)); // a.log once, though two patterns name it
        REQUIRE(base::Text::contains(b.tar, std::string_view("\0\xff bytes", 8)));
        REQUIRE(!base::Text::contains(b.tar, "not asked for"));
        REQUIRE(!base::Text::contains(b.tar, f.root)); // no folder names of the machine

        Folder stranger;
        REQUIRE(base::Text::contains(stranger.open(r.sealed).problem, "This key does not open"));
        std::string changed = r.sealed;
        changed[changed.size() / 2] ^= 1;
        REQUIRE(!f.open(changed).ok());
        REQUIRE(!f.open(r.sealed.substr(0, r.sealed.size() - 1)).ok());
        const std::string text = Crypto::toBase64(r.sealed);
        REQUIRE(!BundleReader::open(text, f.key.secretKey, "cmd-2", "abcdef01", {}).ok()); // from another command
        REQUIRE(!BundleReader::open(text, f.key.secretKey, "cmd-1", "abcdef02", {}).ok()); // or as another machine
        const auto unknown = BundleReader::open(text, f.key.secretKey, "cmd-1", "abcdef01", {});
        REQUIRE((unknown.ok() && unknown.unchecked && !b.unchecked)); // nobody vouched for it
        REQUIRE(base::Text::contains(
            BundleReader::open(text, f.key.secretKey, "cmd-1", "abcdef01", { stranger.machine.publicKey }).problem,
            "not from that machine"));
        REQUIRE(BundleReader::open(text, f.key.secretKey, "cmd-1", "abcdef01",
                                   { f.machine.publicKey, stranger.machine.publicKey })
                    .ok()); // sent before its key was renewed
    }

    void neverThroughALink()
    {
        Folder f;
        const std::string secret = f.file("secret", "root only");
        REQUIRE(base::Fs::makeDirs(f.root + "/logs"));
        REQUIRE(base::Fs::makeDirs(f.root + "/state"));
        f.file("state/machine.json", "the agent's own");
        std::error_code ec;
        std::filesystem::create_hard_link(base::Fs::path(secret), base::Fs::path(f.root + "/logs/hard.log"), ec);
        const bool hard = !ec;
        std::filesystem::create_symlink(base::Fs::path(secret), base::Fs::path(f.root + "/logs/soft.log"), ec);
        const bool soft = !ec; // Windows gives an ordinary user no such right
        REQUIRE((hard || soft));

        if (soft)
        {
            REQUIRE(!OwnFile::tail(f.root + "/logs/soft.log", 100).ok);
        }

        if (hard)
        {
            REQUIRE(!OwnFile::tail(f.root + "/logs/hard.log", 100).ok);
        }

        REQUIRE(!OwnFile::tail(f.root + "/logs", 100).ok);
        const auto r = BundleMaker::make(f.ask({ "logs" }),
                                         f.options({ { "logs", { f.root + "/logs/*", f.root + "/state/*" } } }));
        UPDRAFT_COMPARE(r.code, std::string("nothing"));
        REQUIRE(r.sealed.empty());
    }

    void longLogsAreCutToTheirNewestPart()
    {
        Folder f;
        f.file("big.log", noise(3 * 1024 * 1024) + "the last line\n");
        auto o = f.options({ { "logs", { f.root + "/big.log" } } });
        o.maxSealed = 600 * 1024;
        const auto r = BundleMaker::make(f.ask({ "logs" }), o);
        REQUIRE_MESSAGE(r.ok(), r.code);
        REQUIRE(r.sealed.size() <= o.maxSealed);
        REQUIRE(base::Text::contains(r.summary, "1 cut to the newest part"));
        REQUIRE(base::Text::contains(f.open(r.sealed).tar, "the last line\n"));
        o.maxSealed = 1024;
        UPDRAFT_COMPARE(BundleMaker::make(f.ask({ "logs" }), o).code, std::string("too-large"));
        const std::atomic<bool> stop{ true };
        o.cancel = &stop;
        UPDRAFT_COMPARE(BundleMaker::make(f.ask({ "logs" }), o).code, std::string("cancelled"));
    }

    // A machine is not trusted either, so the archive itself is checked like any hostile file.
    void hostileArchives()
    {
        const auto read = [](const std::string& bytes)
        {
            return BundleReader::read(bytes, "cmd-1", "abcdef01");
        };

        REQUIRE(read(packed({ entry("bundle.json", listOf("logs", "a.log")), entry("logs/a.log", "x") })).ok());

        for (const char* path : { "a.log", "logs/../../x", "logs/a/b", "Logs/a.log", "logs/c:x", "logs/a\\b" })
        {
            REQUIRE_MESSAGE(!read(packed({ entry("bundle.json", listOf("logs", "a.log")), entry(path, "x") })).ok(),
                            path);
        }

        REQUIRE(!read(packed({ entry("bundle.json", listOf("logs", "a.log")), entry("logs/b.log", "x") }))
                     .ok()); // not what the list says
        REQUIRE(!read(packed({ entry("logs/a.log", "x"), entry("bundle.json", listOf("logs", "a.log")) }))
                     .ok()); // the list comes first
        REQUIRE(
            !read(packed({ entry("bundle.json", listOf("logs", "a.log", "cmd-9")), entry("logs/a.log", "x") })).ok());
        REQUIRE(!read(packed({ entry("bundle.json", listOf("logs", "a.log")) })).ok());
        REQUIRE(!read({}).ok());
        REQUIRE(!read("not zstd").ok());
        const std::string bomb =
            pkg::ZstdCompressor::compress(std::string(std::size_t(BundleReader::kMaxTar) + 1, '\0'));
        REQUIRE(base::Text::contains(read(bomb).problem, "larger than any"));
    }

    void theCommand()
    {
        Folder f;
        fleet::Command c;
        c.id = "cmd-1";
        c.account = "alex";
        c.serial = 5;
        c.action = fleet::CommandAction::Collect;
        c.allMachines = true;
        c.issued = base::Time::now();
        c.expires = c.issued + std::chrono::hours(1);
        c.collect = f.ask({ "web", "system-log" });
        std::string why;
        const auto back = fleet::CommandCodec::decode(fleet::CommandCodec::encode(c), &why);
        REQUIRE_MESSAGE(back, why);
        UPDRAFT_COMPARE(back->collect.names, c.collect.names);
        const auto refused = [&](std::vector<std::string> names)
        {
            c.collect = { std::move(names) };
            return !fleet::CommandCodec::decode(fleet::CommandCodec::encode(c));
        };

        REQUIRE(refused({}));
        REQUIRE(refused({ "/etc/shadow" }));
        REQUIRE(refused({ "../x" }));
        REQUIRE(refused({ "web", "web" }));
        REQUIRE(refused(std::vector<std::string>(17, "a")));

        // pictures of VMs, alone or with files
        c.collect =
        {
            {},
            {
                "lab01"
            }
        };

        const auto pictures = fleet::CommandCodec::decode(fleet::CommandCodec::encode(c), &why);
        REQUIRE_MESSAGE(pictures, why);
        UPDRAFT_COMPARE(pictures->collect.vms, std::vector<std::string>{ "lab01" });
        UPDRAFT_COMPARE((fleet::Collect
        {
            { "web" },
            { "lab01" }
        }).describe(), std::string("web, the screen of lab01"));

        for (const fleet::Collect& bad :
             {
                 fleet::Collect
                 {
                   {},
                   { "Lab 1" }
                 },
                 { {}, { "a", "a" } },
                 { { "vm-screens" }, { "lab01" } }
             })
        {
            c.collect = bad;
            REQUIRE(!fleet::CommandCodec::decode(fleet::CommandCodec::encode(c)));
        }
    }

    void allOfItOrNothing()
    {
        Folder f;
        f.file("a.log", noise(100000));
        int room = 500;
        std::vector<std::string> results, streams, saved;
        std::string files;
        agent::BundleRunner::Host h;
        h.chunk = [&](const std::string&, const agent::ScriptChunk& c)
        {
            UPDRAFT_COMPARE(c.seq, std::int64_t(streams.size() + 1));
            REQUIRE(c.data.size() <= 20 * 1024);
            streams.push_back(c.stream);

            if (c.stream == "file")
            {
                files += c.data;
            }
        };

        h.result = [&](const std::string& id, const std::string& o, const std::string& code)
        {
            results.push_back(id + " " + o + "/" + code);
        };

        h.running = [&](const std::string& id)
        {
            saved.push_back(id);
        };

        h.room = [&]
        {
            return room;
        };

        const auto me = f.identity();

        AgentConfig::Collect config
        {
            true,
            { { "logs", { f.root + "/a.log" } } },
            2048
        };

        agent::BundleRunner r(test::TestLoop::loop(), { config, "abcdef01", {}, me.get() }, h);
        UPDRAFT_COMPARE(r.start("cmd-1", f.ask({ "passwords" }), { f.key.publicKey }), std::string("not-listed"));
        UPDRAFT_COMPARE(r.start("cmd-1", f.ask({ "logs" }), { f.key.publicKey }), std::string());
        UPDRAFT_COMPARE(r.start("cmd-2", f.ask({ "logs" }), { f.key.publicKey }), std::string("busy"));
        UPDRAFT_TRY(results.size() == 1, 10000);
        UPDRAFT_COMPARE(results[0], std::string("cmd-1 applied/"));
        const auto b = BundleReader::open(files, f.key.secretKey, "cmd-1", "abcdef01", { f.machine.publicKey });
        REQUIRE_MESSAGE(b.ok(), b.problem);
        streams.clear();
        room = 55; // the pieces and other reports would push the oldest out
        UPDRAFT_COMPARE(r.start("cmd-3", f.ask({ "logs" }), { f.key.publicKey }), std::string());
        UPDRAFT_TRY(results.size() == 2, 10000);
        UPDRAFT_COMPARE(results[1], std::string("cmd-3 failed/backlog"));
        UPDRAFT_COMPARE(streams, (std::vector<std::string>{ "out" }));
        streams.clear();
        r.start("cmd-4", f.ask({ "logs" }), { f.key.publicKey });
        r.cancel();
        UPDRAFT_TRY(results.size() == 3, 10000);
        UPDRAFT_COMPARE(results[2], std::string("cmd-4 failed/cancelled"));
        REQUIRE(saved.back().empty());
        r.interrupted("cmd-0");
        UPDRAFT_COMPARE(results[3], std::string("cmd-0 failed/interrupted"));
    }

    // Pictures come back whole, next to the files; a VM that gives none is said, and does not stop the others.
    void picturesOfVms()
    {
        Folder f;
        f.file("a.log", "line\n");
        const std::string png = "\x89PNG\r\n\x1a\n" + noise(200000);
        std::vector<std::string> results;
        std::string files, said;
        agent::BundleRunner::Host h;
        h.chunk = [&](const std::string&, const agent::ScriptChunk& c)
        {
            (c.stream == "file" ? files : said) += c.data;
        };

        h.result = [&](const std::string& id, const std::string& o, const std::string& code)
        {
            results.push_back(id + " " + o + "/" + code);
        };

        h.running = [](const std::string&) {};
        h.room = []
        {
            return 500;
        };

        h.picture = [&](const std::string& vm, agent::VmRunner::Picture* job) -> std::string
        {
            if (vm == "theirs")
            {
                return "not-ours";
            }

            if (job)
            {
                *job = [&png, vm](std::string* image) -> std::string
                {
                    return vm == "off" ? "it is not running" : (*image = png, "");
                };
            }

            return {};
        };

        const auto me = f.identity();
        agent::BundleRunner r(
            test::TestLoop::loop(),
            {
                AgentConfig::Collect
                {
                  true,
                  { { "logs", { f.root + "/a.log" } } },
                  2048
                },
                "abcdef01",
                {},
                me.get()
            }, h);
        UPDRAFT_COMPARE(r.start("cmd-1", { {}, { "theirs" } }, { f.key.publicKey }), std::string("not-ours"));
        UPDRAFT_COMPARE(r.start("cmd-1", { { "logs" }, { "lab01", "off" } }, { f.key.publicKey }), std::string());
        UPDRAFT_TRY(results.size() == 1, 10000);
        UPDRAFT_COMPARE(results[0], std::string("cmd-1 applied/"));
        REQUIRE(base::Text::contains(said, "off: no picture: it is not running"));
        const auto b = BundleReader::open(files, f.key.secretKey, "cmd-1", "abcdef01", { f.machine.publicKey });
        REQUIRE_MESSAGE(b.ok(), b.problem);
        UPDRAFT_COMPARE(b.files, (std::vector<std::string>{ "logs/a.log", "vm-screens/lab01.png" }));
        REQUIRE(BundleReader::content(b, "vm-screens/lab01.png") == png);
        REQUIRE(BundleReader::content(b, "vm-screens/x.png").empty());
        UPDRAFT_COMPARE(r.start("cmd-2", { {}, { "off" } }, { f.key.publicKey }), std::string());
        UPDRAFT_TRY(results.size() == 2, 10000);
        UPDRAFT_COMPARE(results[1], std::string("cmd-2 failed/nothing"));
        // an owner's own list may have the folder's name
        files.clear();
        agent::BundleRunner own(test::TestLoop::loop(),
                                {
                                    AgentConfig::Collect
                                    {
                                        true,
                                        { { "vm-screens", { f.root + "/a.log" } } },
                                        2048
                                    },
                                    "abcdef01",
                                    {},
                                    me.get()
                                },
                                h);
        UPDRAFT_COMPARE(own.start("cmd-3", { { "vm-screens" } }, { f.key.publicKey }), std::string());
        UPDRAFT_TRY(results.size() == 3, 10000);
        UPDRAFT_COMPARE(BundleReader::open(files, f.key.secretKey, "cmd-3", "abcdef01", { f.machine.publicKey }).files,
                        std::vector<std::string>{ "vm-screens/a.log" });
        // the owner turned pictures on, but not files
        agent::BundleRunner only(test::TestLoop::loop(), { AgentConfig::Collect{}, "abcdef01", {}, me.get() }, h);
        UPDRAFT_COMPARE(only.refusal({ { "logs" } }), std::string("collect-off"));
        UPDRAFT_COMPARE(only.refusal({ {}, { "lab01" } }), std::string());
        h.picture = nullptr;
        UPDRAFT_COMPARE(
            agent::BundleRunner(test::TestLoop::loop(), { AgentConfig::Collect{}, "abcdef01", {}, me.get() }, h)
                .refusal({ {}, { "lab01" } }),
            std::string("pictures-off"));
    }

    void theOwnersSettings()
    {
        const auto parse = [](const std::string& collect, std::string* why)
        {
            return AgentConfig::fromJson(R"({"scope":"user","policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                                         R"(","products":[{"name":"p","repo":"o/r"}],"collect":)" +
                                             collect + "}",
                                         why);
        };

        std::string why;
        const auto good = parse(R"({"enabled":true,"max_kib":512,"entries":{"web":["/var/log/nginx/*.log"]}})", &why);
        REQUIRE_MESSAGE(good, why);
        REQUIRE((good->collect.enabled && good->collect.maxKib == 512 && good->collect.entries.at("web").size() == 1));
        const auto noList = parse(R"({"enabled":true})", &why); // the list is signed by a person and may come later
        REQUIRE((noList && noList->collect.enabled && noList->collect.entries.empty()));
        REQUIRE(!parse(R"({"enabled":true,"entries":{"web":["logs/x"]}})", &why));
        REQUIRE(!parse(R"({"enabled":true,"entries":{"web":["/a",3]}})", &why));
        REQUIRE(!parse(R"({"enabled":true,"entries":{"We b":["/a"]}})", &why));
        REQUIRE(!parse(R"({"enabled":true,"max_kib":99999,"entries":{"web":["/a"]}})", &why));
    }

    // Agent -> outbox -> relay -> updraftctl. The relay holds only sealed bytes.
    void fromTheMachineToTheOneWhoApproved()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why, err;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        f.setPolicy(1, "1.0.0");
        FleetServer::Options so;
        so.adminToken = "admin";
        so.keepBodies = true;
        so.http.maxRequest = 4 * 1024 * 1024; // as the real server
        FleetServer server(so);
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), err);
        const std::string base = "http://127.0.0.1:" + std::to_string(server.port()), log = "WARN disk nearly full\n",
                          keyFile = f.root + "/pub.key", out = f.root + "/got.tar";
        REQUIRE(writeFile(f.root + "/app.log", noise(700000) + log)); // more than one upload
        REQUIRE(writeFile(keyFile, Crypto::toBase64(f.keys.secretKey)));
        AgentConfig cfg = f.config();
        cfg.report.url = base + "/v1/report";
        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.report.commands = true;

        cfg.collect =
        {
            true,
            {
                { "app", { f.root + "/*.log" } }
            },
            2048
        };

        const std::string me = agenttest::Fixture::machineHash(cfg);
        const auto ctl = [&](std::vector<std::string> a)
        {
            test::Process p;
            base::Environment env = base::Environment::system();
            f.fleet.tell(f.root, &env);
            p.setProcessEnvironment(env);
            a.insert(a.begin(), "fleet");

            for (const char* x :
            {
                "--server", base.c_str(), "--token-file", ::updraft::test::tokenFile("admin").c_str(), "--key",
                keyFile.c_str()
            })
            {
                a.push_back(x);
            }

            p.start(UPDRAFTCTL_EXE, a);
            test::Wait::waitFor(
                [&]
                {
                    return p.state() == test::Process::NotRunning;
                },
                30000);
            return std::pair<int, std::string>(p.exitCode(),
                                               std::string(p.readAllStandardOutput() + p.readAllStandardError()));
        };

        const auto get = [&](const std::string& path)
        {
            return Json::parse(test::Fetch::run("GET", base + path, "admin", {}).body).value_or(Json());
        };

        UPDRAFT_COMPARE(ctl({ "push", "--action", "collect", "--all" }).first, 2); // no --entry
        const auto pushed = ctl({ "push", "--action", "collect", "--entry", "app", "--machine", me });
        REQUIRE_MESSAGE(pushed.first == 0, pushed.second);
        const std::string id = get("/admin/commands")["commands"][0]["id"].asString();
        UPDRAFT_COMPARE(get("/admin/commands")["commands"][0]["subject"].asString(), std::string("app"));
        TestEngine e(cfg);
        REQUIRE_MESSAGE(e.start(&err), err);
        const auto result = [&]
        {
            return get("/admin/commands/" + id + "/machines")["machines"][0];
        };

        e.checkNow();
        UPDRAFT_TRY(result()["final"].asBool(), 30000);
        UPDRAFT_COMPARE(result()["outcome"].asString(), std::string("applied"));
        REQUIRE(!base::Text::contains(FleetServerTest::bodies(server), "app.log")); // not even the file's name
        const std::vector<std::string> save{ "files", "--command", id, "--machine", me, "--out", out };
        const auto saved = ctl(save);
        REQUIRE_MESSAGE(saved.first == 0, saved.second);
        REQUIRE(base::Text::contains(saved.second, "app/app.log"));
        REQUIRE(base::Text::contains(readAll(out), log));
        UPDRAFT_COMPARE(ctl(save).first, 2); // it does not write over a file
        const auto shown = ctl({ "output", "--command", id, "--machine", me });
        REQUIRE(base::Text::contains(shown.second, "app: 1 file"));
        REQUIRE_MESSAGE(shown.second.size() < 1000,
                        shown.second.substr(0, 300)); // the sealed bytes stay out of the terminal
    }
};

UPDRAFT_CASE(TstCollect, onlyWhatThePatternNames)
UPDRAFT_CASE(TstCollect, packedSealedAndOpenedAgain)
UPDRAFT_CASE(TstCollect, neverThroughALink)
UPDRAFT_CASE(TstCollect, longLogsAreCutToTheirNewestPart)
UPDRAFT_CASE(TstCollect, hostileArchives)
UPDRAFT_CASE(TstCollect, theCommand)
UPDRAFT_CASE(TstCollect, allOfItOrNothing)
UPDRAFT_CASE(TstCollect, picturesOfVms)
UPDRAFT_CASE(TstCollect, theOwnersSettings)
UPDRAFT_CASE(TstCollect, fromTheMachineToTheOneWhoApproved)
