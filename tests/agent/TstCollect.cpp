// Files sent back for a signed collect command: only the owner's listed ones, never through a link, readable by nobody
// but the one who signed, and all the way from the agent over the relay to updraftctl.
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "Fixture.h"
#include "Folder.h"
#include "support/Fetch.h"
#include "support/FleetServerTest.h"
#include "support/Process.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "support/Url.h"
#include "support/Wait.h"
#include "TestEngine.h"
#include "updraft/agent/BundleRunner.h"
#include "updraft/base/Fs.h"
#include "updraft/bundle/BundleMaker.h"
#include "updraft/bundle/BundleReader.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/package/TarEntry.h"
#include "updraft/package/TarWriter.h"
#include "updraft/package/ZstdCompressor.h"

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

// An archive as somebody else would make it.
std::string packed(const std::vector<pkg::TarEntry>& entries)
{
    std::string tar;
    std::string why;

    const auto sink = [&](const char* d, std::int64_t n)
    {
        tar.append(d, std::size_t(n));
        return true;
    };

    pkg::TarWriter writer(sink);

    for (const auto& e : entries)
    {
        REQUIRE_MESSAGE(writer.addEntry(e, &why), why);
    }

    writer.finish();
    return pkg::ZstdCompressor::compress(tar);
}

pkg::TarEntry entry(const std::string& path, const std::string& data, char type = '0')
{
    pkg::TarEntry tarEntry;
    tarEntry.path = path;
    tarEntry.data = data;
    tarEntry.type = type;

    return tarEntry;
}

std::string listOf(const std::string& entry, const std::string& file, const std::string& command = "cmd-1")
{
    return R"({"v":1,"command":")" + command + R"(","machine":"abcdef01","entries":[{"name":")" + entry +
           R"(","files":[{"name":")" + file + R"("}]}]})";
}

}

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
        Folder folder;
        const std::string one = folder.file("a.log", "first\n");
        const std::string two = folder.file("b.log", std::string("\0\xff bytes", 8));

        folder.file("notes.txt", "not asked for");

        const auto made = BundleMaker::make(folder.ask({ "web", "empty" }),
                                            folder.options(
                                            {
                                                { "web", { folder.root + "/*.log", one } },
                                                { "empty", { folder.root + "/*.nothing" } },
                                                { "other", { folder.root + "/notes.txt" } }
                                            }));

        REQUIRE_MESSAGE(made.ok(), made.code);
        REQUIRE(base::Text::contains(made.summary, "web: 2 files, 1 KiB\n"));
        REQUIRE(base::Text::contains(made.summary, "empty: no files\n"));
        REQUIRE(!base::Text::contains(made.summary, ".log")); // the server sees this text
        REQUIRE(!base::Text::contains(made.sealed, "first"));

        const auto opened = folder.open(made.sealed);

        REQUIRE_MESSAGE(opened.ok(), opened.problem);
        UPDRAFT_COMPARE(opened.files.size(), std::size_t(2)); // a.log once, though two patterns name it
        REQUIRE(base::Text::contains(opened.tar, std::string_view("\0\xff bytes", 8)));
        REQUIRE(!base::Text::contains(opened.tar, "not asked for"));
        REQUIRE(!base::Text::contains(opened.tar, folder.root)); // no folder names of the machine

        Folder stranger;

        REQUIRE(base::Text::contains(stranger.open(made.sealed).problem, "This key does not open"));

        std::string changed = made.sealed;
        changed[changed.size() / 2] ^= 1;

        REQUIRE(!folder.open(changed).ok());
        REQUIRE(!folder.open(made.sealed.substr(0, made.sealed.size() - 1)).ok());

        const std::string text = Crypto::toBase64(made.sealed);

        REQUIRE(!BundleReader::open(text, folder.key.secretKey, "cmd-2", "abcdef01", {}).ok()); // from another command
        REQUIRE(!BundleReader::open(text, folder.key.secretKey, "cmd-1", "abcdef02", {}).ok()); // or as another machine

        const auto unknown = BundleReader::open(text, folder.key.secretKey, "cmd-1", "abcdef01", {});

        REQUIRE((unknown.ok() && unknown.unchecked && !opened.unchecked)); // nobody vouched for it
        REQUIRE(base::Text::contains(
            BundleReader::open(text, folder.key.secretKey, "cmd-1", "abcdef01", { stranger.machine.publicKey }).problem,
            "not from that machine"));
        REQUIRE(BundleReader::open(text, folder.key.secretKey, "cmd-1", "abcdef01",
                                   { folder.machine.publicKey, stranger.machine.publicKey })
                    .ok()); // sent before its key was renewed
    }

    void neverThroughALink()
    {
        Folder folder;
        const std::string secret = folder.file("secret", "root only");

        REQUIRE(base::Fs::makeDirs(folder.root + "/logs"));
        REQUIRE(base::Fs::makeDirs(folder.root + "/state"));
        folder.file("state/machine.json", "the agent's own");

        std::error_code ec;

        std::filesystem::create_hard_link(base::Fs::path(secret), base::Fs::path(folder.root + "/logs/hard.log"), ec);

        const bool hard = !ec;

        std::filesystem::create_symlink(base::Fs::path(secret), base::Fs::path(folder.root + "/logs/soft.log"), ec);

        const bool soft = !ec; // Windows gives an ordinary user no such right

        REQUIRE((hard || soft));

        if (soft)
        {
            REQUIRE(!OwnFile::tail(folder.root + "/logs/soft.log", 100).ok);
        }

        if (hard)
        {
            REQUIRE(!OwnFile::tail(folder.root + "/logs/hard.log", 100).ok);
        }

        REQUIRE(!OwnFile::tail(folder.root + "/logs", 100).ok);

        const auto made =
            BundleMaker::make(folder.ask({ "logs" }),
                              folder.options({ { "logs", { folder.root + "/logs/*", folder.root + "/state/*" } } }));

        UPDRAFT_COMPARE(made.code, std::string("nothing"));
        REQUIRE(made.sealed.empty());
    }

    void longLogsAreCutToTheirNewestPart()
    {
        Folder folder;

        folder.file("big.log", noise(3 * 1024 * 1024) + "the last line\n");

        auto options = folder.options({ { "logs", { folder.root + "/big.log" } } });
        options.maxSealed = 600 * 1024;
        const auto made = BundleMaker::make(folder.ask({ "logs" }), options);

        REQUIRE_MESSAGE(made.ok(), made.code);
        REQUIRE(made.sealed.size() <= options.maxSealed);
        REQUIRE(base::Text::contains(made.summary, "1 cut to the newest part"));
        REQUIRE(base::Text::contains(folder.open(made.sealed).tar, "the last line\n"));
        options.maxSealed = 1024;
        UPDRAFT_COMPARE(BundleMaker::make(folder.ask({ "logs" }), options).code, std::string("too-large"));

        const std::atomic<bool> stop{ true };

        options.cancel = &stop;
        UPDRAFT_COMPARE(BundleMaker::make(folder.ask({ "logs" }), options).code, std::string("cancelled"));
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
        Folder folder;
        fleet::Command command;
        command.id = "cmd-1";
        command.account = "alex";
        command.serial = 5;
        command.action = fleet::CommandAction::Collect;
        command.allMachines = true;
        command.issued = base::Time::now();
        command.expires = command.issued + std::chrono::hours(1);
        command.collect = folder.ask({ "web", "system-log" });
        std::string why;
        const auto back = fleet::CommandCodec::decode(fleet::CommandCodec::encode(command), &why);

        REQUIRE_MESSAGE(back, why);
        UPDRAFT_COMPARE(back->collect.names, command.collect.names);

        const auto refused = [&](std::vector<std::string> names)
        {
            command.collect = { std::move(names) };
            return !fleet::CommandCodec::decode(fleet::CommandCodec::encode(command));
        };

        REQUIRE(refused({}));
        REQUIRE(refused({ "/etc/shadow" }));
        REQUIRE(refused({ "../x" }));
        REQUIRE(refused({ "web", "web" }));
        REQUIRE(refused(std::vector<std::string>(17, "a")));

        // pictures of VMs, alone or with files
        command.collect =
        {
            {},
            {
                "lab01"
            }
        };

        const auto pictures = fleet::CommandCodec::decode(fleet::CommandCodec::encode(command), &why);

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
            command.collect = bad;
            REQUIRE(!fleet::CommandCodec::decode(fleet::CommandCodec::encode(command)));
        }
    }

    void allOfItOrNothing()
    {
        Folder folder;

        folder.file("a.log", noise(100000));

        int room = 500;
        std::vector<std::string> results;
        std::vector<std::string> streams;
        std::vector<std::string> saved;
        std::string files;
        agent::BundleRunner::Host host;

        host.chunk = [&](const std::string&, const agent::ScriptChunk& c)
        {
            UPDRAFT_COMPARE(c.seq, std::int64_t(streams.size() + 1));
            REQUIRE(c.data.size() <= 20 * 1024);
            streams.push_back(c.stream);

            if (c.stream == "file")
            {
                files += c.data;
            }
        };

        host.result = [&](const std::string& id, const std::string& o, const std::string& code)
        {
            results.push_back(id + " " + o + "/" + code);
        };

        host.running = [&](const std::string& id)
        {
            saved.push_back(id);
        };

        host.room = [&]
        {
            return room;
        };

        const auto me = folder.identity();

        AgentConfig::Collect config
        {
            true,
            { { "logs", { folder.root + "/a.log" } } },
            2048
        };

        agent::BundleRunner runner(test::TestLoop::loop(), { config, "abcdef01", {}, me.get() }, host);

        UPDRAFT_COMPARE(runner.start("cmd-1", folder.ask({ "passwords" }), { folder.key.publicKey }),
                        std::string("not-listed"));
        UPDRAFT_COMPARE(runner.start("cmd-1", folder.ask({ "logs" }), { folder.key.publicKey }), std::string());
        UPDRAFT_COMPARE(runner.start("cmd-2", folder.ask({ "logs" }), { folder.key.publicKey }), std::string("busy"));
        UPDRAFT_TRY(results.size() == 1, 10000);
        UPDRAFT_COMPARE(results[0], std::string("cmd-1 applied/"));

        const auto opened =
            BundleReader::open(files, folder.key.secretKey, "cmd-1", "abcdef01", { folder.machine.publicKey });

        REQUIRE_MESSAGE(opened.ok(), opened.problem);
        streams.clear();
        room = 55; // the pieces and other reports would push the oldest out
        UPDRAFT_COMPARE(runner.start("cmd-3", folder.ask({ "logs" }), { folder.key.publicKey }), std::string());
        UPDRAFT_TRY(results.size() == 2, 10000);
        UPDRAFT_COMPARE(results[1], std::string("cmd-3 failed/backlog"));
        UPDRAFT_COMPARE(streams, (std::vector<std::string>{ "out" }));
        streams.clear();
        runner.start("cmd-4", folder.ask({ "logs" }), { folder.key.publicKey });
        runner.cancel();
        UPDRAFT_TRY(results.size() == 3, 10000);
        UPDRAFT_COMPARE(results[2], std::string("cmd-4 failed/cancelled"));
        REQUIRE(saved.back().empty());
        runner.interrupted("cmd-0");
        UPDRAFT_COMPARE(results[3], std::string("cmd-0 failed/interrupted"));
    }

    // Pictures come back whole, next to the files; a VM that gives none is said, and does not stop the others.
    void picturesOfVms()
    {
        Folder folder;

        folder.file("a.log", "line\n");

        const std::string png = "\x89PNG\r\n\x1a\n" + noise(200000);
        std::vector<std::string> results;
        std::string files;
        std::string said;
        agent::BundleRunner::Host host;

        host.chunk = [&](const std::string&, const agent::ScriptChunk& c)
        {
            (c.stream == "file" ? files : said) += c.data;
        };

        host.result = [&](const std::string& id, const std::string& o, const std::string& code)
        {
            results.push_back(id + " " + o + "/" + code);
        };

        host.running = [](const std::string&) {};

        host.room = []
        {
            return 500;
        };

        host.picture = [&](const std::string& vm, agent::VmRunner::Picture* job) -> std::string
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

        const auto me = folder.identity();
        agent::BundleRunner runner(test::TestLoop::loop(),
                                   {
                                       AgentConfig::Collect
                                       {
                                           true,
                                           { { "logs", { folder.root + "/a.log" } } },
                                           2048
                                       },
                                       "abcdef01",
                                       {},
                                       me.get()
                                   },
                                   host);

        UPDRAFT_COMPARE(runner.start("cmd-1", { {}, { "theirs" } }, { folder.key.publicKey }), std::string("not-ours"));
        UPDRAFT_COMPARE(runner.start("cmd-1", { { "logs" }, { "lab01", "off" } }, { folder.key.publicKey }),
                        std::string());
        UPDRAFT_TRY(results.size() == 1, 10000);
        UPDRAFT_COMPARE(results[0], std::string("cmd-1 applied/"));
        REQUIRE(base::Text::contains(said, "off: no picture: it is not running"));

        const auto opened =
            BundleReader::open(files, folder.key.secretKey, "cmd-1", "abcdef01", { folder.machine.publicKey });

        REQUIRE_MESSAGE(opened.ok(), opened.problem);
        UPDRAFT_COMPARE(opened.files, (std::vector<std::string>{ "logs/a.log", "vm-screens/lab01.png" }));
        REQUIRE(BundleReader::content(opened, "vm-screens/lab01.png") == png);
        REQUIRE(BundleReader::content(opened, "vm-screens/x.png").empty());
        UPDRAFT_COMPARE(runner.start("cmd-2", { {}, { "off" } }, { folder.key.publicKey }), std::string());
        UPDRAFT_TRY(results.size() == 2, 10000);
        UPDRAFT_COMPARE(results[1], std::string("cmd-2 failed/nothing"));

        // an owner's own list may have the folder's name
        files.clear();

        agent::BundleRunner own(test::TestLoop::loop(),
                                {
                                    AgentConfig::Collect
                                    {
                                        true,
                                        { { "vm-screens", { folder.root + "/a.log" } } },
                                        2048
                                    },
                                    "abcdef01",
                                    {},
                                    me.get()
                                },
                                host);

        UPDRAFT_COMPARE(own.start("cmd-3", { { "vm-screens" } }, { folder.key.publicKey }), std::string());
        UPDRAFT_TRY(results.size() == 3, 10000);
        UPDRAFT_COMPARE(
            BundleReader::open(files, folder.key.secretKey, "cmd-3", "abcdef01", { folder.machine.publicKey }).files,
            std::vector<std::string>{ "vm-screens/a.log" });

        // the owner turned pictures on, but not files
        agent::BundleRunner only(test::TestLoop::loop(), { AgentConfig::Collect{}, "abcdef01", {}, me.get() }, host);

        UPDRAFT_COMPARE(only.refusal({ { "logs" } }), std::string("collect-off"));
        UPDRAFT_COMPARE(only.refusal({ {}, { "lab01" } }), std::string());
        host.picture = nullptr;
        UPDRAFT_COMPARE(
            agent::BundleRunner(test::TestLoop::loop(), { AgentConfig::Collect{}, "abcdef01", {}, me.get() }, host)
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
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string err;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        FleetServer::Options so;
        so.adminToken = "admin";
        so.keepBodies = true;
        so.http.maxRequest = 4 * 1024 * 1024; // as the real server
        FleetServer server(so);

        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), err);

        const std::string base = "http://127.0.0.1:" + std::to_string(server.port());
        const std::string log = "WARN disk nearly full\n";
        const std::string keyFile = fixture.root + "/pub.key";
        const std::string out = fixture.root + "/got.tar";

        REQUIRE(writeFile(fixture.root + "/app.log", noise(700000) + log)); // more than one upload
        REQUIRE(writeFile(keyFile, Crypto::toBase64(fixture.keys.secretKey)));

        AgentConfig cfg = fixture.config();
        cfg.report.url = base + "/v1/report";

        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.report.commands = true;

        cfg.collect =
        {
            true,
            {
                { "app", { fixture.root + "/*.log" } }
            },
            2048
        };

        const std::string me = agenttest::Fixture::machineHash(cfg);

        const auto ctl = [&](std::vector<std::string> a)
        {
            test::Process process;
            base::Environment env = base::Environment::system();

            fixture.fleet.tell(fixture.root, &env);
            process.setProcessEnvironment(env);
            a.insert(a.begin(), "fleet");

            for (const char* x :
            {
                "--server", base.c_str(), "--token-file", ::updraft::test::tokenFile("admin").c_str(), "--key",
                keyFile.c_str()
            })
            {
                a.push_back(x);
            }

            process.start(UPDRAFTCTL_EXE, a);

            const auto done = [&]
            {
                return process.state() == test::Process::NotRunning;
            };

            test::Wait::waitFor(done, 30000);
            return std::pair<int, std::string>(
                process.exitCode(), std::string(process.readAllStandardOutput() + process.readAllStandardError()));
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

        TestEngine engine(cfg);

        REQUIRE_MESSAGE(engine.start(&err), err);

        const auto result = [&]
        {
            return get("/admin/commands/" + id + "/machines")["machines"][0];
        };

        engine.checkNow();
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
