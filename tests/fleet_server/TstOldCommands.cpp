// Signed commands on old systems: the console's side, the real fleet server, and the real client code, which sees what
// the agent sees.
#include "legacy/PretendRestarter.h"
#include "OldPc.h"
#include "OrdersBench.h"
#include "updraft/base/LocalTime.h"
#include "updraft/bundle/BundleReader.h"
#include "updraft/fleet/CommandReview.h"
#include "updraft/model/SealedPost.h"

using namespace updraft;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Text;
using base::Time;
using bundle::BundleReader;
using fleet::Command;
using fleet::CommandAction;
using legacy::Cli;
using legacy::RunResult;
using test::OldPc;

class TstOldCommands
{
    static Json json(const std::string& text) { return *Json::parse(text); }

    static constexpr const char* kScript = "echo the door code is 4711\necho done\n";

    // An old computer in the fleet, and Kim, who may do everything a person may.
    struct Bench : test::OrdersBench
    {
        OldPc pc;

        explicit Bench(Json more = Json::Object{})
            : pc(*this, "OLDPC", code(), with(std::move(more)))
        {
            REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
            machine = this->OldBench::machine().machine;
        }

        static Json with(Json more)
        {
            Json currentJson =
                json(R"({"scripts":{"enabled":true,"interpreters":["cmd","bash"]},"products":[{"name":"app"}]})");

            for (const auto& [key, value] : more.object())
            {
                currentJson.set(key, value);
            }

            return currentJson;
        }

        std::string after(const Command& c)
        {
            const std::string id = send(c);

            pc.run();
            return result(id);
        }

        void prints(const std::string& text, int exitCode = 0)
        {
            pc.m.result.exitCode = exitCode;

            pc.m.onRun = [text](const legacy::RunRequest& r)
            {
                REQUIRE(Fs::writeFileAtomic(r.output, text));
            };
        }

        // The server doesn't look at each of all machines: so it comes to one that can't do it.
        static Command toAll(Command c)
        {
            c.allMachines = true;
            c.machines.clear();

            return c;
        }

        Command about(CommandAction action, const std::string& version = {})
        {
            Command currentCommand = command(action);
            currentCommand.product = "app";
            currentCommand.version = version;

            return currentCommand;
        }

        std::string installed() const { return pc.view.software.at(0).installed; }

        void release(const Json& installer = Json().set("type", "custom"), const std::string& version = "1.0.0")
        {
            const std::string bytes = "@echo off\r\n";
            const std::string at = updates + "/releases/app/v" + version;
            const Json artifact = Json()
                                      .set("platform", "windows9x-x86")
                                      .set("asset", "APP.BAT")
                                      .set("size", std::int64_t(bytes.size()))
                                      .set("sha256", Crypto::sha256Hex(bytes))
                                      .set("installer", installer);
            const std::string manifest = Json()
                                             .set("product", "app")
                                             .set("version", version)
                                             .set("artifacts", Json(Json::Array{ artifact }))
                                             .dump();

            REQUIRE(Fs::makeDirs(at));
            REQUIRE((Fs::writeFileAtomic(at + "/APP.BAT", bytes) &&
                     Fs::writeFileAtomic(at + "/manifest.json", manifest) &&
                     Fs::writeFileAtomic(at + "/manifest.json.sig",
                                         Signatures::file(DocumentKind::Release, manifest, alex))));
        }
    };

public:
    void runsAScriptNobodyOnTheWayCanRead()
    {
        Bench bench;

        bench.prints("the door is open\r\n");

        std::string file;
        const auto print = bench.pc.m.onRun;

        bench.pc.m.onRun = [&](const legacy::RunRequest& r)
        {
            file = Fs::readFile(r.file, 1 << 20).value_or("");
            print(r);
        };

        bench.pc.line.clear();

        const std::string id = bench.send(bench.script(kScript));

        REQUIRE_MESSAGE(bench.pc.run() == Cli::Ok, bench.pc.error);
        UPDRAFT_COMPARE(bench.result(id), std::string("applied"));
        REQUIRE(bench.pc.m.runs.size() == 1);
        UPDRAFT_COMPARE(file, std::string("echo the door code is 4711\r\necho done\r\n")); // as COMMAND.COM wants it
        UPDRAFT_COMPARE(legacy::Paths::extension(bench.pc.m.runs[0].file), std::string(".bat"));
        REQUIRE((!Fs::existsAny(bench.pc.m.runs[0].file) &&
                 !Fs::existsAny(bench.pc.m.runs[0].output))); // nothing stays there

        for (const std::string& there :
        {
            bench.pc.line, bench.output(id).dump(),
            bench.s->call("GET", "/admin/commands/" + id + "/script", bench.admin).text
        })
        {
            REQUIRE((!Text::contains(there, "code is 4711") && !Text::contains(there, "the door")));
        }

        const Json page = bench.read(id, bench.kim);

        UPDRAFT_COMPARE(page["sealed"].asString(), std::string("opened")); // all of it, and from this machine
        UPDRAFT_COMPARE(Bench::text(page), std::string("the door is open\r\n"));
        REQUIRE(!Text::contains(bench.read(id, bench.sam).dump(), "the door")); // Sam did not sign it
        REQUIRE_MESSAGE(Text::contains(bench.pc.fact("Last command"), "run-script by Kim: applied"),
                        bench.pc.fact("Last command"));

        REQUIRE(bench.pc.run() == Cli::Ok); // and never again
        UPDRAFT_COMPARE(bench.pc.m.runs.size(), std::size_t(1));
    }

    void tellsHowAScriptEnded()
    {
        Bench bench;

        bench.prints("no such file", 5);
        UPDRAFT_COMPARE(bench.after(bench.script(kScript)), std::string("failed exit"));

        bench.pc.m.result =
        {
            RunResult::End::TimedOut,
            -1,
            {}
        };

        UPDRAFT_COMPARE(bench.after(bench.script(kScript)), std::string("failed timeout"));
        bench.pc.m.result = { RunResult::End::NotStarted, -1, "No COMMAND.COM" };

        const std::string id = bench.send(bench.script(kScript));

        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(id), std::string("failed start"));
        REQUIRE(Text::contains(Bench::text(bench.read(id, bench.kim)), "No COMMAND.COM"));

        bench.pc.m.result =
        {
            RunResult::End::Exited,
            0,
            {}
        };

        Command command = bench.command(CommandAction::RunScript);
        command.script.interpreter = "cmd";
        command.script.body = "ver";

        command.script.checks =
        {
            {
                "says-95",
                fleet::ScriptCheck::Kind::OutputContains,
                "Windows 95",
                {}
            },
            {
                "is-there",
                fleet::ScriptCheck::Kind::FileExists,
                bench.pc.folder + "/config.jsn",
                {}
            }
        };

        const auto sealed = [&]
        {
            return test::SealedScripts::of(command, { { bench.machine, bench.OldBench::machine().key } }, bench.kim);
        };

        bench.prints("Windows 95. [Version 4.00.950]");
        UPDRAFT_COMPARE(bench.after(sealed()), std::string("applied"));
        bench.prints("Windows 98");
        command.id += "b";
        command.serial = ++bench.serial;
        UPDRAFT_COMPARE(bench.after(sealed()), std::string("failed check"));

        // More than the owner lets go out: cut, and said so.
        bench.set(json(R"({"scripts.max_output_kib":20})"));
        bench.pc.run();
        bench.prints(std::string(50000, 'x'));

        const std::string longOne = bench.send(bench.script(kScript));

        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(longOne), std::string("applied"));
        UPDRAFT_COMPARE(Bench::text(bench.read(longOne, bench.kim)).size(), std::size_t(20 * 1024));
        REQUIRE_MESSAGE(bench.output(longOne)["truncated"].asBool(), bench.output(longOne).dump().substr(0, 300));
    }

    // Sealed to the key that this computer renews in the very run that brings the script.
    void aScriptOnItsWayWhileTheKeyChanges()
    {
        Bench bench;

        bench.prints("done\r\n");

        const std::string before = bench.OldBench::machine().key;
        Json all = bench.pc.state();
        Json member = all["member"];

        member.set("made", base::Time::toIso(bench.pc.m.time - std::chrono::hours(24 * 61)));
        REQUIRE(Fs::writeFileAtomic(bench.pc.folder + "/state.jsn", all.set("member", member).dump()));
        UPDRAFT_COMPARE(bench.after(bench.script(kScript)), std::string("applied"));
        REQUIRE(bench.OldBench::machine().key != before);
    }

    void refusesWhatItMayNotOrCannot()
    {
        Bench bench;

        UPDRAFT_COMPARE(bench.after(bench.script("echo 1", "bash")),
                        std::string("refused no-bash")); // allowed, but not on Windows
        UPDRAFT_COMPARE(bench.after(bench.script("echo 1", "python3")), std::string("refused interpreter"));
        UPDRAFT_COMPARE(bench.after(bench.toAll(bench.command(CommandAction::Restart))),
                        std::string("refused old-system"));

        Command account = bench.command(CommandAction::LocalAccount);
        account.localAccount.name = "anna";

        UPDRAFT_COMPARE(bench.after(bench.toAll(account)), std::string("refused old-system"));
        UPDRAFT_COMPARE(bench.after(bench.command(CommandAction::CheckNow)), std::string("applied"));

        Command collect = bench.command(CommandAction::Collect);
        collect.collect.names = { "logs" };

        UPDRAFT_COMPARE(bench.after(collect), std::string("refused collect-off"));

        // Sealed to another machine's key: whoever passed it on swapped something.
        Command command = bench.command(CommandAction::RunScript);
        command.script.interpreter = "cmd";
        command.script.body = "ver";

        UPDRAFT_COMPARE(bench.after(test::SealedScripts::unread(command, bench.kim)),
                        std::string("refused sealed-key"));

        // Sam may let machines in, not give them orders; the server would not take it, so it is as if it had been
        // broken into.
        REQUIRE(bench.pc.m.runs.empty());
        bench.set(json(R"({"scripts.enabled":false})"));
        bench.pc.run();
        UPDRAFT_COMPARE(bench.after(bench.script(kScript)), std::string("refused scripts-off"));
        REQUIRE(bench.pc.m.runs.empty());

        // An owner who takes no commands at all
        Json off = *Json::parse(bench.pc.config());
        Json report = off["report"];

        REQUIRE(Fs::writeFileAtomic(bench.pc.folder + "/config.jsn",
                                    off.set("report", report.set("commands", false)).dump()));
        UPDRAFT_COMPARE(bench.after(bench.command(CommandAction::CheckNow)), std::string("nothing"));
        UPDRAFT_COMPARE(bench.pc.fact("Commands"), std::string("no"));
    }

    void installsWhatSomebodyApprovedFor()
    {
        Bench bench;

        bench.release(json(R"({"type":"custom","license":{"name":"Vendor terms","url":"https://example.org/terms"}})"));

        Command command = bench.command(CommandAction::Install);
        command.product = "app";
        command.version = "1.0.0";

        UPDRAFT_COMPARE(bench.after(command), std::string("failed install")); // the licence
        REQUIRE(bench.pc.m.runs.empty());

        Command yes = bench.command(CommandAction::Install);
        yes.product = "app";
        yes.version = "1.0.0";
        yes.acceptLicense = "Vendor terms";

        UPDRAFT_COMPARE(bench.after(yes), std::string("applied"));
        UPDRAFT_COMPARE(bench.pc.view.software.at(0).installed, std::string("1.0.0"));

        Command other = bench.command(CommandAction::Install);
        other.product = "tool";
        other.version = "1.0.0";

        UPDRAFT_COMPARE(bench.after(other), std::string("refused no-product"));

        Command newer = bench.command(CommandAction::Install);
        newer.product = "app";
        newer.version = "3.0.0";

        UPDRAFT_COMPARE(bench.after(newer), std::string("failed install")); // the policy names none such
        UPDRAFT_COMPARE(bench.pc.m.runs.size(), std::size_t(1));
    }

    // From the catalogue: nothing in this computer's settings names it, and its next check takes it away again.
    void installsAndRemovesFromTheCatalogue()
    {
        Bench bench(Json().set("products", Json(Json::Array{})));

        bench.set(json(R"({"report.software":true})"));
        bench.release(json(R"({"type":"custom","root":"/opt/app","uninstall":{"program":"{root}/remove"}})"));
        UPDRAFT_COMPARE(bench.after(bench.about(CommandAction::Uninstall)), std::string("refused not-installed"));
        bench.withdraw("app");
        UPDRAFT_COMPARE(bench.after(bench.about(CommandAction::Install, "1.0.0")), std::string("refused no-product"));

        const std::string id = bench.send(bench.about(CommandAction::Install, "1.0.0"));

        bench.offer("app", test::TestCatalogue::vendor()); // published just before the computer asks
        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(id), std::string("applied"));
        UPDRAFT_COMPARE(bench.installed(), std::string("1.0.0"));
        bench.pc.run();

        const auto app = [&]
        {
            return bench.s->call("GET", "/admin/fleet?product=app", bench.admin).body["products"][0];
        };

        REQUIRE_MESSAGE(Text::contains(app()["versions"].dump(), "1.0.0"), app().dump());

        bench.pc.m.installedResult.exitCode = 3;
        UPDRAFT_COMPARE(bench.after(bench.about(CommandAction::Uninstall)), std::string("failed uninstall"));
        UPDRAFT_COMPARE(bench.installed(), std::string("1.0.0"));
        bench.pc.m.installedResult.exitCode = 0;
        UPDRAFT_COMPARE(bench.after(bench.about(CommandAction::Uninstall)), std::string("applied"));
        bench.pc.run();
        REQUIRE(bench.pc.view.software.empty());
        REQUIRE_MESSAGE(!Text::contains(app()["versions"].dump(), "1.0.0"), app().dump()); // the fleet knows it is gone

        bench.offer("tool", test::TestCatalogue::system({ { "apt", "tool" } }));

        Command tool = bench.about(CommandAction::Install, "1.0.0");
        tool.product = "tool";

        UPDRAFT_COMPARE(bench.after(tool), std::string("refused system-package"));

        Grant withdrawn;
        withdrawn.kind = Grant::Kind::Withdrawn;

        bench.offer("app", withdrawn);
        UPDRAFT_COMPARE(bench.after(bench.about(CommandAction::Install, "1.0.0")), std::string("refused not-granted"));
    }

    void asksTheFleetForSoftware()
    {
        Bench bench(Json().set("products", Json(Json::Array{})));

        bench.release();

        const auto change = [](Catalog::Package& p)
        {
            p.approval = true;
        };

        bench.offer("app", test::TestCatalogue::vendor(), change);

        const auto requests = [&]
        {
            return bench.s->call("GET", "/admin/software-requests", bench.admin).body["requests"];
        };

        REQUIRE(bench.pc.run({ "ask", "app" }) != Cli::Ok); // the owner did not allow it to be sent
        bench.set(json(R"({"report.requests":true})"));
        bench.pc.run();
        REQUIRE(bench.pc.run({ "ask", "app", std::string(301, 'x') }) != Cli::Ok);
        REQUIRE_MESSAGE(bench.pc.run({ "ask", "app", "For the lab, please" }) == Cli::Ok, bench.pc.error);
        bench.pc.run();
        UPDRAFT_COMPARE(requests().size(), std::size_t(1));
        UPDRAFT_COMPARE(requests()[0]["package"].asString() + ": " + requests()[0]["note"].asString(),
                        std::string("app: For the lab, please"));
        UPDRAFT_COMPARE(requests()[0]["machine"].asString(), bench.machine);
        REQUIRE(bench.pc.run({ "ask", "app" }) != Cli::Ok); // it was, today
        REQUIRE(bench.pc.run({ "get", "app" }) != Cli::Ok);
        UPDRAFT_COMPARE(bench.after(bench.about(CommandAction::Install, "1.0.0")),
                        std::string("applied")); // a signed install is the answer
        UPDRAFT_COMPARE(bench.installed(), std::string("1.0.0"));
    }

    void pausesGoesBackAndTellsWhoComesAfterIt()
    {
        Bench bench(json(R"({"install_mode":"auto"})"));

        UPDRAFT_COMPARE(bench.after(bench.command(CommandAction::Pause)), std::string("applied"));
        bench.release();
        UPDRAFT_COMPARE(bench.pc.fact("Updates"), std::string("paused"));
        bench.pc.run();
        REQUIRE(bench.installed().empty());
        UPDRAFT_COMPARE(bench.after(bench.about(CommandAction::Install, "1.0.0")),
                        std::string("refused held")); // as the agent does
        UPDRAFT_COMPARE(bench.after(bench.command(CommandAction::Resume)), std::string("applied"));
        bench.pc.run();
        UPDRAFT_COMPARE(bench.installed(), std::string("1.0.0"));
        UPDRAFT_COMPARE(bench.after(bench.about(CommandAction::Rollback)),
                        std::string("failed rollback")); // there is nothing before it

        // A client can't say of itself that it was replaced: the next one does, by its version.
        const auto replacedBy = [&](const std::string& version)
        {
            const std::string id = bench.send(bench.toAll(bench.command(CommandAction::Restart)));
            Json all = bench.pc.state();
            Json commands = all["commands"];

            commands.set("open", Json(Json::Array{ id }))
                .set("replacing", id)
                .set("replacing_with", version)
                .set("used", Json().set("kim", bench.serial));
            REQUIRE(Fs::writeFileAtomic(bench.pc.folder + "/state.jsn", all.set("commands", commands).dump()));
            bench.pc.run();
            return bench.result(id);
        };

        UPDRAFT_COMPARE(replacedBy(legacy::Engine::version().toString()), std::string("applied"));
        UPDRAFT_COMPARE(replacedBy("99.0.0"), std::string("failed install"));
    }

    void sendsFilesOnlyTheApproverCanOpen()
    {
        test::TempDir logs;
        const std::string old = "the first line\n";
        const std::string newest(3 * 1024 * 1024, 'n');

        REQUIRE((Fs::writeFileAtomic(logs.filePath("OLD.LOG"), old) &&
                 Fs::writeFileAtomic(logs.filePath("big.log"), newest + "the end") &&
                 Fs::writeFileAtomic(logs.filePath("notes.txt"), "private")));
        std::filesystem::create_symlink(logs.filePath("notes.txt"), logs.filePath("link.log"));

        Bench bench(
            Json().set("collect", Json()
                                      .set("enabled", true)
                                      .set("max_kib", 512)
                                      .set("entries", Json()
                                                          .set("logs", Json(Json::Array{ logs.path() + "/*.log" }))
                                                          .set("own", Json(Json::Array{ "/nowhere/state.jsn" })))));

        const auto wants = [&](const std::string& name)
        {
            Command command = bench.command(CommandAction::Collect);
            command.collect.names = { name };

            return command;
        };

        const std::string id = bench.send(wants("logs"));

        bench.pc.line.clear();
        REQUIRE(bench.pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(bench.result(id), std::string("applied"));

        const std::string base64 = bench.files(id);

        REQUIRE(!Text::contains(bench.pc.line, "first line"));

        const std::vector<std::string> keys{ bench.OldBench::machine().key };
        const auto got = BundleReader::open(base64, bench.kim, id, bench.machine, keys);

        REQUIRE_MESSAGE(got.ok(), got.problem);
        UPDRAFT_COMPARE(got.files.size(), std::size_t(2)); // not the link, not the notes
        UPDRAFT_COMPARE(BundleReader::content(got, "logs/OLD.LOG"), old);

        const std::string big = BundleReader::content(got, "logs/big.log");

        REQUIRE((big.size() >= 128 * 1024 && big.size() <= 512 * 1024 && big.ends_with("the end")));
        REQUIRE(!BundleReader::open(base64, bench.sam, id, bench.machine, keys).ok());
        REQUIRE(!BundleReader::open(base64, bench.kim, "c-other", bench.machine, keys).ok());

        UPDRAFT_COMPARE(bench.after(wants("own")), std::string("failed nothing"));
        UPDRAFT_COMPARE(bench.after(wants("passwords")), std::string("refused not-listed"));
    }

    // Its own folder has its key in it, however the settings name it.
    void neverSendsItsOwnFiles()
    {
        Bench bench;

        bench.set(json(R"({"collect.enabled":true})"));
        bench.set(Json().set("collect.entries", Json().set("mine", Json(Json::Array
        {
            bench.pc.folder + "/*", bench.pc.folder + "/work/*"
        }))));
        bench.sign();
        bench.pc.run();
        bench.pc.run();

        Command command = bench.command(CommandAction::Collect);
        command.collect.names = { "mine" };

        UPDRAFT_COMPARE(bench.after(command), std::string("failed nothing"));
    }

    void neverRunsOneTwice()
    {
        Bench bench;

        bench.prints("ok");

        const auto print = bench.pc.m.onRun;

        // The computer goes off in the middle of it.
        struct Off
        {};

        std::string left;

        bench.pc.m.onRun = [&left](const legacy::RunRequest& r)
        {
            left = r.file;
            throw Off{};
        };

        const std::string id = bench.send(bench.script(kScript));

        CHECK_THROWS_AS(bench.pc.run(), Off);
        UPDRAFT_COMPARE(bench.result(id), std::string("nothing"));
        bench.pc.m.onRun = print;
        REQUIRE(bench.pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(bench.result(id), std::string("failed interrupted"));
        REQUIRE((!left.empty() && !Fs::existsAny(left))); // nobody reads it there
        UPDRAFT_COMPARE(bench.pc.m.runs.size(), std::size_t(1));

        // Nobody answers when it wants to say how it went: the output is lost, the result is not.
        bench.pc.m.onRun = [&](const legacy::RunRequest& r)
        {
            print(r);
            bench.pc.m.unplug();
        };

        const std::string later = bench.send(bench.script(kScript));

        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(later), std::string("nothing"));
        bench.pc.m.plug();
        bench.pc.m.onRun = print;
        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(later), std::string("applied"));
        UPDRAFT_COMPARE(bench.read(later, bench.kim)["sealed"].asString(), std::string("missing"));
        UPDRAFT_COMPARE(bench.pc.m.runs.size(), std::size_t(2));

        // Records that say nothing true about it are damaged records, not a fresh start.
        std::string why;
        Json all = bench.pc.state();
        Json commands = all["commands"];

        REQUIRE(
            !legacy::State::fromJson(all.set("commands", commands.set("used", json(R"({"kim":"5"})"))).dump(), &why));
    }

    // The key was renewed while the script was on its way.
    void opensWhatWasSealedToTheKeyBefore()
    {
        Bench bench;

        bench.prints("ok");

        const Command command = bench.script(kScript);
        Json all = bench.pc.state();
        Json member = all["member"];

        REQUIRE(Fs::writeFileAtomic(
            bench.pc.folder + "/state.jsn",
            all.set("member", member.set("made", Time::toIso(bench.pc.m.time - std::chrono::hours(24 * 61)))).dump()));

        const std::string key = bench.OldBench::machine().key;

        bench.pc.run();
        REQUIRE(bench.OldBench::machine().key != key);
        UPDRAFT_COMPARE(bench.after(command), std::string("applied"));
    }

    // Off until the machine's owner turns it on, and never for what stays behind.
    void withoutAPerson()
    {
        for (const bool on : { false, true })
        {
            Bench bench(on ? Json().set("automation", Json().set("enabled", true)) : Json(Json::Object{}));
            const std::string bot = bench.fleet.automation("bot", { "command:check-now" }, { bench.machine });

            bench.publishFleet();

            Command command = bench.command(CommandAction::CheckNow);
            command.account = "bot";
            const auto sent = bench.post("/admin/commands", *Json::parse(fleet::CommandSigner::sign(command, bot)));

            REQUIRE_MESSAGE(sent.status == 200, sent.text);
            bench.pc.run();
            UPDRAFT_COMPARE(bench.result(command.id), std::string(on ? "applied" : "refused automation-off"));

            if (on)
            {
                continue;
            }

            REQUIRE(Fs::writeFileAtomic(
                bench.pc.folder + "/config.jsn",
                Json::parse(bench.pc.config())->set("automation", Json().set("enabled", true)).dump()));
            bench.pc.run(); // turned on later: what was refused stays so
            UPDRAFT_COMPARE(bench.result(command.id), std::string("refused automation-off"));
            REQUIRE_MESSAGE(!Text::contains(bench.pc.fact("Last command"), "check-now"), bench.pc.fact("Last command"));
        }
    }

    // Two people, where the trust file asks for them.
    void twoPeople()
    {
        Bench bench;

        bench.prints("ok");

        const std::string lee = bench.fleet.person("lee", { "command:run-script" }, "Lee");

        bench.fleet.file.twoPersonActions = { "run-script" };
        bench.publishFleet();
        UPDRAFT_COMPARE(bench.after(bench.script(kScript)), std::string("refused cosign-missing"));
        REQUIRE(bench.pc.m.runs.empty());

        Command command = bench.script(kScript);
        const auto first = bench.post(
            "/admin/pending", Json().set("envelope", json(fleet::CommandSigner::approveFirst(command, bench.kim))));

        REQUIRE_MESSAGE(first.status == 200, first.text);

        std::string why;
        auto waiting = fleet::CommandReview::openAll(bench.s->call("GET", "/admin/pending", bench.admin).body,
                                                     bench.now(), Time::now(), nullptr);

        REQUIRE(waiting.size() == 1);
        waiting[0].setScript(*sealed_script::ScriptSealer::open(waiting[0].command(), bench.kim, &why));

        const auto second =
            bench.post("/admin/pending/" + command.id + "/cosign", json(waiting[0].approve(lee, Time::now()).body));

        REQUIRE_MESSAGE(second.status == 200, second.text);
        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(command.id), std::string("applied"));
        REQUIRE_MESSAGE(Text::contains(bench.pc.fact("Last command"), "Kim and Lee"), bench.pc.fact("Last command"));
    }

    // At a time of its own, once a slot, with results of its own; stopped from the console.
    void runsAScriptOnASchedule()
    {
        Bench bench;

        bench.prints("cleaned");

        Command command = bench.command(CommandAction::RunScript);
        command.script.interpreter = "cmd";
        command.script.body = "echo clean";
        fleet::TaskSchedule schedule;
        schedule.name = "Clean up";
        schedule.kind = fleet::TaskSchedule::Kind::Every;
        schedule.everyMinutes = 15;
        schedule.until = command.issued + std::chrono::hours(24);
        command.schedule = schedule;
        command = test::SealedScripts::of(command, { { bench.machine, bench.OldBench::machine().key } }, bench.kim);

        UPDRAFT_COMPARE(bench.after(command), std::string("applied scheduled"));

        const std::size_t atOnce = bench.pc.m.runs.size(); // the slot of the moment it was issued

        REQUIRE(atOnce <= 1);

        const auto start = bench.pc.m.time;

        bench.pc.run({ "status" });
        REQUIRE_MESSAGE(bench.pc.fact("Scheduled script").rfind("Clean up, 20", 0) == 0,
                        bench.pc.fact("Scheduled script")); // and when next
        bench.pc.m.time = start + std::chrono::minutes(16);
        REQUIRE(bench.pc.run() == Cli::Ok);
        REQUIRE(bench.pc.run() == Cli::Ok); // the same slot: not again
        UPDRAFT_COMPARE(bench.pc.m.runs.size(), atOnce + 1);

        const Json runs = bench.s->call("GET", "/admin/commands/" + command.id + "/runs", bench.admin).body;

        REQUIRE_MESSAGE(Text::contains(runs.dump(), command.id + "."), runs.dump());

        Command stop = bench.command(CommandAction::Job);
        stop.job = { fleet::JobControl::Op::Pause, command.id };

        UPDRAFT_COMPARE(bench.after(stop), std::string("applied"));
        UPDRAFT_COMPARE(bench.result(command.id), std::string("applied task-paused"));
        UPDRAFT_COMPARE(bench.pc.fact("Scheduled script"), std::string("Clean up, paused"));
        bench.pc.m.time = start + std::chrono::minutes(32);
        bench.pc.run();
        UPDRAFT_COMPARE(bench.pc.m.runs.size(), atOnce + 1);
        stop = bench.command(CommandAction::Job);
        stop.job = { fleet::JobControl::Op::Stop, command.id };
        UPDRAFT_COMPARE(bench.after(stop), std::string("applied"));
        UPDRAFT_COMPARE(bench.result(command.id), std::string("applied task-stopped"));
        REQUIRE(!bench.pc.state().contains("tasks"));
        stop = bench.command(CommandAction::Job);
        stop.job = { fleet::JobControl::Op::Stop, command.id };
        UPDRAFT_COMPARE(bench.after(stop), std::string("refused no-job"));
    }

    void runsAScriptOnAScheduleInWords()
    {
        Bench bench;

        bench.prints("cleaned");

        Command command = bench.command(CommandAction::RunScript);
        command.script.interpreter = "cmd";
        command.script.body = "echo clean";
        fleet::TaskSchedule schedule;
        schedule.name = "Clean up";
        schedule.kind = fleet::TaskSchedule::Kind::Rule;
        schedule.until = command.issued + std::chrono::hours(48);
        const auto due = command.issued + std::chrono::minutes(30);
        schedule.rule = fleet::RuleTimes::make("every day at " + base::LocalTime::text(due).substr(11),
                                               fleet::RuleTimes::dayOf(command.issued), command.issued, schedule.until);

        UPDRAFT_COMPARE(schedule.problem(command.issued), std::string());
        command.schedule = schedule;
        command = test::SealedScripts::of(command, { { bench.machine, bench.OldBench::machine().key } }, bench.kim);
        UPDRAFT_COMPARE(bench.after(command), std::string("applied scheduled"));
        REQUIRE(bench.pc.m.runs.empty());
        bench.pc.m.time = due + std::chrono::minutes(1);
        REQUIRE(bench.pc.run() == Cli::Ok);
        REQUIRE(bench.pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(bench.pc.m.runs.size(), std::size_t(1));
    }

    void showsAMessageOnceSomebodyIsThere()
    {
        Bench bench;
        bench.pc.m.somebody = false;
        Command command = bench.command(CommandAction::Message);
        command.message = { "Printer moved", "It is on the second floor now.", false };

        UPDRAFT_COMPARE(bench.after(command), std::string("applied queued"));
        REQUIRE(bench.pc.m.told.empty());
        bench.pc.m.somebody = true;
        bench.pc.m.closes = false; // it stood there and nobody closed it
        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(command.id), std::string("applied queued"));
        bench.pc.m.closes = true;
        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(command.id), std::string("applied shown"));
        UPDRAFT_COMPARE(bench.pc.m.told.back(), std::string("Kim: Printer moved\nIt is on the second floor now."));

        const auto shown = bench.pc.m.told.size();

        bench.pc.run();
        UPDRAFT_COMPARE(bench.pc.m.told.size(), shown);

        bench.pc.m.somebody = false; // nobody comes until it is over
        command = bench.command(CommandAction::Message);
        command.message = { "Lunch", "Soup today.", false };
        bench.after(command);
        bench.pc.m.time = command.expires + std::chrono::minutes(1);
        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(command.id), std::string("failed not-shown"));
    }

    void refusesMessagesItCannotOrMayNotShow()
    {
        Bench off(json(R"({"messages":{"enabled":false}})"));
        Command command = off.command(CommandAction::Message);
        command.message = { "Lunch", "Soup today.", false };

        UPDRAFT_COMPARE(off.after(command), std::string("refused messages-off"));

        Bench none;
        none.pc.m.tells = false;

        command = none.command(CommandAction::Message);
        command.message = { "Lunch", "Soup today.", false };
        UPDRAFT_COMPARE(none.after(none.toAll(command)), std::string("refused old-system"));
    }

    // Warned first, started again when its time has come, and "done" only once it is back.
    void startsItsComputerAgain()
    {
        Bench bench(json(R"({"restart":{"enabled":true,"warn_minutes":5,"defer_hours":2}})"));
        test::FakeMachine& machine = bench.pc.m;
        test::PretendRestarter restarter(machine);

        bench.pc.run();

        const std::string id = bench.send(bench.toAll(bench.command(CommandAction::Restart)));

        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(id), std::string("applied queued"));
        UPDRAFT_COMPARE(machine.told.size(), std::size_t(1));
        REQUIRE_MESSAGE(Text::contains(machine.told[0], "This computer restarts at"), machine.told[0]);
        REQUIRE(Text::contains(bench.pc.fact("Restart planned"), "by Kim"));
        REQUIRE(restarter.asked == 0);

        // A second one has to wait, and nobody is told twice.
        UPDRAFT_COMPARE(bench.after(bench.toAll(bench.command(CommandAction::Restart))),
                        std::string("refused already-planned"));
        UPDRAFT_COMPARE(machine.told.size(), std::size_t(1));

        machine.time += std::chrono::minutes(6);
        machine.uptime += 360;
        bench.pc.run();
        UPDRAFT_COMPARE(restarter.asked, 1);
        bench.pc.run(); // it is back
        UPDRAFT_COMPARE(bench.result(id), std::string("applied restarted"));
        REQUIRE(bench.pc.fact("Restart planned").empty());
    }

    void whoeverIsThereMayPutARestartOff()
    {
        Bench bench(json(R"({"restart":{"enabled":true,"warn_minutes":5,"defer_hours":2}})"));
        test::FakeMachine& machine = bench.pc.m;
        test::PretendRestarter restarter(machine);

        machine.postpones = true;

        bench.pc.run();

        const std::string id = bench.send(bench.toAll(bench.command(CommandAction::Restart)));

        bench.pc.run();
        machine.time += std::chrono::minutes(30);
        bench.pc.run();
        REQUIRE(restarter.asked == 0);
        machine.time += std::chrono::minutes(33); // it is warned of again, and put off once more, to the limit
        bench.pc.run();
        UPDRAFT_COMPARE(machine.told.size(), std::size_t(2));

        machine.time += std::chrono::hours(1) - std::chrono::minutes(5);
        bench.pc.run();
        UPDRAFT_COMPARE(machine.told.size(), std::size_t(3)); // with nothing left to put off
        machine.time += std::chrono::minutes(6);
        bench.pc.run();
        UPDRAFT_COMPARE(restarter.asked, 1);
        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(id), std::string("applied restarted"));
    }

    void aRestartThatDoesNotComeAbout()
    {
        Bench bench(json(R"({"restart":{"enabled":true,"warn_minutes":1}})"));
        test::FakeMachine& machine = bench.pc.m;
        test::PretendRestarter restarter(machine);

        const auto later = [&](int minutes)
        {
            machine.time += std::chrono::minutes(minutes);
            machine.uptime += minutes * 60;
            bench.pc.run();
        };

        bench.pc.run();
        restarter.goesDown = false; // a program holds it up

        std::string id = bench.send(bench.toAll(bench.command(CommandAction::Restart)));

        bench.pc.run();
        later(2);
        UPDRAFT_COMPARE(restarter.asked, 1);
        UPDRAFT_COMPARE(bench.result(id), std::string("applied queued"));
        later(11);
        UPDRAFT_COMPARE(bench.result(id), std::string("failed not-restarted"));

        restarter.why = "no right";
        id = bench.send(bench.toAll(bench.command(CommandAction::Restart)));
        bench.pc.run();
        later(2);
        UPDRAFT_COMPARE(bench.result(id), std::string("failed exit"));

        // Called off, and switched off while one is planned.
        id = bench.send(bench.toAll(bench.command(CommandAction::Restart)));
        bench.pc.run();

        Command stop = bench.command(CommandAction::Job);
        stop.job.command = id;

        UPDRAFT_COMPARE(bench.after(stop), std::string("applied"));
        UPDRAFT_COMPARE(bench.result(id), std::string("failed cancelled"));
        id = bench.send(bench.toAll(bench.command(CommandAction::Restart)));
        bench.pc.run();
        bench.set(json(R"({"restart.enabled":false})"));
        bench.pc.run();
        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(id), std::string("refused restart-off"));
        UPDRAFT_COMPARE(bench.after(bench.toAll(bench.command(CommandAction::Restart))),
                        std::string("refused restart-off"));
        UPDRAFT_COMPARE(restarter.asked, 2);
    }

    // What the client says it can't do is what it refuses, no more and no less, and the server lets nobody ask it.
    void saysWhatItCanNotDo()
    {
        Bench bench;
        const Json said = bench.s->call("GET", "/admin/machines/" + bench.machine, bench.admin).body["lacks"];

        REQUIRE_MESSAGE(said.isObject(), said.dump());
        UPDRAFT_COMPARE(said["terminal"].asString(), std::string("old-system"));
        UPDRAFT_COMPARE(said["desktop"].asString(), std::string("old-system")); // no screen to show here
        REQUIRE(!said.contains("message"));

        const auto refused = [&](const Command& c)
        {
            return bench.post("/admin/commands", *Json::parse(fleet::CommandSigner::sign(c, bench.kim)));
        };

        const auto answer = refused(bench.command(CommandAction::Restart));

        UPDRAFT_COMPARE(answer.status, 400);
        REQUIRE_MESSAGE(Text::contains(answer.text, "too old"), answer.text);

        Command two = bench.command(CommandAction::Restart);

        two.machines.push_back(std::string(64, 'b')); // nobody knows what that one can do

        UPDRAFT_COMPARE(refused(two).status, 200);

        for (const auto& entry : fleet::Rights::table())
        {
            Command command = Bench::toAll(bench.command(entry.action));
            const bool bare = entry.action == CommandAction::Restart || entry.action == CommandAction::CheckNow;
            if (bare)
            {
                const bool old = bench.after(command) == "refused old-system";

                UPDRAFT_COMPARE(old, said.contains(fleet::CommandCodec::actionName(entry.action)));
            }
        }
    }
};

UPDRAFT_CASE(TstOldCommands, saysWhatItCanNotDo)
UPDRAFT_CASE(TstOldCommands, startsItsComputerAgain)
UPDRAFT_CASE(TstOldCommands, whoeverIsThereMayPutARestartOff)
UPDRAFT_CASE(TstOldCommands, aRestartThatDoesNotComeAbout)
UPDRAFT_CASE(TstOldCommands, runsAScriptOnASchedule)
UPDRAFT_CASE(TstOldCommands, runsAScriptOnAScheduleInWords)
UPDRAFT_CASE(TstOldCommands, showsAMessageOnceSomebodyIsThere)
UPDRAFT_CASE(TstOldCommands, refusesMessagesItCannotOrMayNotShow)
UPDRAFT_CASE(TstOldCommands, runsAScriptNobodyOnTheWayCanRead)
UPDRAFT_CASE(TstOldCommands, tellsHowAScriptEnded)
UPDRAFT_CASE(TstOldCommands, aScriptOnItsWayWhileTheKeyChanges)
UPDRAFT_CASE(TstOldCommands, refusesWhatItMayNotOrCannot)
UPDRAFT_CASE(TstOldCommands, installsWhatSomebodyApprovedFor)
UPDRAFT_CASE(TstOldCommands, installsAndRemovesFromTheCatalogue)
UPDRAFT_CASE(TstOldCommands, asksTheFleetForSoftware)
UPDRAFT_CASE(TstOldCommands, pausesGoesBackAndTellsWhoComesAfterIt)
UPDRAFT_CASE(TstOldCommands, sendsFilesOnlyTheApproverCanOpen)
UPDRAFT_CASE(TstOldCommands, neverSendsItsOwnFiles)
UPDRAFT_CASE(TstOldCommands, neverRunsOneTwice)
UPDRAFT_CASE(TstOldCommands, opensWhatWasSealedToTheKeyBefore)
UPDRAFT_CASE(TstOldCommands, withoutAPerson)
UPDRAFT_CASE(TstOldCommands, twoPeople)
