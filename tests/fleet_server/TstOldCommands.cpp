// Signed commands on old systems: the console's side, the real fleet server, and the real client code, which sees what
// the agent sees.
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
            Json o = json(R"({"scripts":{"enabled":true,"interpreters":["cmd","bash"]},"products":[{"name":"app"}]})");

            for (const auto& [key, value] : more.object())
            {
                o.set(key, value);
            }

            return o;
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

        Command about(CommandAction action, const std::string& version = {})
        {
            Command c = command(action);
            c.product = "app";
            c.version = version;
            return c;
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
        Bench b;
        b.prints("the door is open\r\n");
        std::string file;
        const auto print = b.pc.m.onRun;
        b.pc.m.onRun = [&](const legacy::RunRequest& r)
        {
            file = Fs::readFile(r.file, 1 << 20).value_or("");
            print(r);
        };

        b.pc.line.clear();
        const std::string id = b.send(b.script(kScript));
        REQUIRE_MESSAGE(b.pc.run() == Cli::Ok, b.pc.error);
        UPDRAFT_COMPARE(b.result(id), std::string("applied"));
        REQUIRE(b.pc.m.runs.size() == 1);
        UPDRAFT_COMPARE(file, std::string("echo the door code is 4711\r\necho done\r\n")); // as COMMAND.COM wants it
        UPDRAFT_COMPARE(legacy::Paths::extension(b.pc.m.runs[0].file), std::string(".bat"));
        REQUIRE((!Fs::existsAny(b.pc.m.runs[0].file) && !Fs::existsAny(b.pc.m.runs[0].output))); // nothing stays there

        for (const std::string& there :
             { b.pc.line, b.output(id).dump(), b.s->call("GET", "/admin/commands/" + id + "/script", b.admin).text })
        {
            REQUIRE((!Text::contains(there, "code is 4711") && !Text::contains(there, "the door")));
        }

        const Json page = b.read(id, b.kim);
        UPDRAFT_COMPARE(page["sealed"].asString(), std::string("opened")); // all of it, and from this machine
        UPDRAFT_COMPARE(Bench::text(page), std::string("the door is open\r\n"));
        REQUIRE(!Text::contains(b.read(id, b.sam).dump(), "the door")); // Sam did not sign it
        REQUIRE_MESSAGE(Text::contains(b.pc.fact("Last command"), "run-script by Kim: applied"),
                        b.pc.fact("Last command"));

        REQUIRE(b.pc.run() == Cli::Ok); // and never again
        UPDRAFT_COMPARE(b.pc.m.runs.size(), std::size_t(1));
    }

    void tellsHowAScriptEnded()
    {
        Bench b;
        b.prints("no such file", 5);
        UPDRAFT_COMPARE(b.after(b.script(kScript)), std::string("failed exit"));

        b.pc.m.result =
        {
            RunResult::End::TimedOut,
            -1,
            {}
        };

        UPDRAFT_COMPARE(b.after(b.script(kScript)), std::string("failed timeout"));
        b.pc.m.result = { RunResult::End::NotStarted, -1, "No COMMAND.COM" };
        const std::string id = b.send(b.script(kScript));
        b.pc.run();
        UPDRAFT_COMPARE(b.result(id), std::string("failed start"));
        REQUIRE(Text::contains(Bench::text(b.read(id, b.kim)), "No COMMAND.COM"));

        b.pc.m.result =
        {
            RunResult::End::Exited,
            0,
            {}
        };

        Command c = b.command(CommandAction::RunScript);
        c.script.interpreter = "cmd";
        c.script.body = "ver";

        c.script.checks =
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
                b.pc.folder + "/config.jsn",
                {}
            }
        };

        const auto sealed = [&]
        {
            return test::SealedScripts::of(c, { { b.machine, b.OldBench::machine().key } }, b.kim);
        };

        b.prints("Windows 95. [Version 4.00.950]");
        UPDRAFT_COMPARE(b.after(sealed()), std::string("applied"));
        b.prints("Windows 98");
        c.id += "b";
        c.serial = ++b.serial;
        UPDRAFT_COMPARE(b.after(sealed()), std::string("failed check"));

        // More than the owner lets go out: cut, and said so.
        b.set(json(R"({"scripts.max_output_kib":20})"));
        b.pc.run();
        b.prints(std::string(50000, 'x'));
        const std::string longOne = b.send(b.script(kScript));
        b.pc.run();
        UPDRAFT_COMPARE(b.result(longOne), std::string("applied"));
        UPDRAFT_COMPARE(Bench::text(b.read(longOne, b.kim)).size(), std::size_t(20 * 1024));
        REQUIRE_MESSAGE(b.output(longOne)["truncated"].asBool(), b.output(longOne).dump().substr(0, 300));
    }

    // Sealed to the key that this computer renews in the very run that brings the script.
    void aScriptOnItsWayWhileTheKeyChanges()
    {
        Bench b;
        b.prints("done\r\n");
        const std::string before = b.OldBench::machine().key;
        Json all = b.pc.state();
        Json member = all["member"];
        member.set("made", base::Time::toIso(b.pc.m.time - std::chrono::hours(24 * 61)));
        REQUIRE(Fs::writeFileAtomic(b.pc.folder + "/state.jsn", all.set("member", member).dump()));
        UPDRAFT_COMPARE(b.after(b.script(kScript)), std::string("applied"));
        REQUIRE(b.OldBench::machine().key != before);
    }

    void refusesWhatItMayNotOrCannot()
    {
        Bench b;
        UPDRAFT_COMPARE(b.after(b.script("echo 1", "bash")),
                        std::string("refused no-bash")); // allowed, but not on Windows
        UPDRAFT_COMPARE(b.after(b.script("echo 1", "python3")), std::string("refused interpreter"));
        UPDRAFT_COMPARE(b.after(b.command(CommandAction::Restart)), std::string("refused old-system"));
        Command account = b.command(CommandAction::LocalAccount);
        account.localAccount.name = "anna";
        UPDRAFT_COMPARE(b.after(account), std::string("refused old-system"));
        UPDRAFT_COMPARE(b.after(b.command(CommandAction::CheckNow)), std::string("applied"));
        Command collect = b.command(CommandAction::Collect);
        collect.collect.names = { "logs" };
        UPDRAFT_COMPARE(b.after(collect), std::string("refused collect-off"));

        // Sealed to another machine's key: whoever passed it on swapped something.
        Command c = b.command(CommandAction::RunScript);
        c.script.interpreter = "cmd";
        c.script.body = "ver";
        UPDRAFT_COMPARE(b.after(test::SealedScripts::unread(c, b.kim)), std::string("refused sealed-key"));

        // Sam may let machines in, not give them orders; the server would not take it, so it is as if it had been
        // broken into.
        REQUIRE(b.pc.m.runs.empty());
        b.set(json(R"({"scripts.enabled":false})"));
        b.pc.run();
        UPDRAFT_COMPARE(b.after(b.script(kScript)), std::string("refused scripts-off"));
        REQUIRE(b.pc.m.runs.empty());

        // An owner who takes no commands at all
        Json off = *Json::parse(b.pc.config());
        Json report = off["report"];
        REQUIRE(
            Fs::writeFileAtomic(b.pc.folder + "/config.jsn", off.set("report", report.set("commands", false)).dump()));
        UPDRAFT_COMPARE(b.after(b.command(CommandAction::CheckNow)), std::string("nothing"));
        UPDRAFT_COMPARE(b.pc.fact("Commands"), std::string("no"));
    }

    void installsWhatSomebodyApprovedFor()
    {
        Bench b;
        b.release(json(R"({"type":"custom","license":{"name":"Vendor terms","url":"https://example.org/terms"}})"));
        Command c = b.command(CommandAction::Install);
        c.product = "app";
        c.version = "1.0.0";
        UPDRAFT_COMPARE(b.after(c), std::string("failed install")); // the licence
        REQUIRE(b.pc.m.runs.empty());
        Command yes = b.command(CommandAction::Install);
        yes.product = "app";
        yes.version = "1.0.0";
        yes.acceptLicense = "Vendor terms";
        UPDRAFT_COMPARE(b.after(yes), std::string("applied"));
        UPDRAFT_COMPARE(b.pc.view.software.at(0).installed, std::string("1.0.0"));
        Command other = b.command(CommandAction::Install);
        other.product = "tool";
        other.version = "1.0.0";
        UPDRAFT_COMPARE(b.after(other), std::string("refused no-product"));
        Command newer = b.command(CommandAction::Install);
        newer.product = "app";
        newer.version = "3.0.0";
        UPDRAFT_COMPARE(b.after(newer), std::string("failed install")); // the policy names none such
        UPDRAFT_COMPARE(b.pc.m.runs.size(), std::size_t(1));
    }

    // From the catalogue: nothing in this computer's settings names it, and its next check takes it away again.
    void installsAndRemovesFromTheCatalogue()
    {
        Bench b(Json().set("products", Json(Json::Array{})));
        b.set(json(R"({"report.software":true})"));
        b.release(json(R"({"type":"custom","root":"/opt/app","uninstall":{"program":"{root}/remove"}})"));
        UPDRAFT_COMPARE(b.after(b.about(CommandAction::Uninstall)), std::string("refused not-installed"));
        b.withdraw("app");
        UPDRAFT_COMPARE(b.after(b.about(CommandAction::Install, "1.0.0")), std::string("refused no-product"));
        const std::string id = b.send(b.about(CommandAction::Install, "1.0.0"));
        b.offer("app", test::TestCatalogue::vendor()); // published just before the computer asks
        b.pc.run();
        UPDRAFT_COMPARE(b.result(id), std::string("applied"));
        UPDRAFT_COMPARE(b.installed(), std::string("1.0.0"));
        b.pc.run();
        const auto app = [&]
        {
            return b.s->call("GET", "/admin/fleet?product=app", b.admin).body["products"][0];
        };

        REQUIRE_MESSAGE(Text::contains(app()["versions"].dump(), "1.0.0"), app().dump());

        b.pc.m.installedResult.exitCode = 3;
        UPDRAFT_COMPARE(b.after(b.about(CommandAction::Uninstall)), std::string("failed uninstall"));
        UPDRAFT_COMPARE(b.installed(), std::string("1.0.0"));
        b.pc.m.installedResult.exitCode = 0;
        UPDRAFT_COMPARE(b.after(b.about(CommandAction::Uninstall)), std::string("applied"));
        b.pc.run();
        REQUIRE(b.pc.view.software.empty());
        REQUIRE_MESSAGE(!Text::contains(app()["versions"].dump(), "1.0.0"), app().dump()); // the fleet knows it is gone

        b.offer("tool", test::TestCatalogue::system({ { "apt", "tool" } }));
        Command tool = b.about(CommandAction::Install, "1.0.0");
        tool.product = "tool";
        UPDRAFT_COMPARE(b.after(tool), std::string("refused system-package"));
        b.offer("app",
                []
                {
                    Grant g;
                    g.kind = Grant::Kind::Withdrawn;
                    return g;
                }());
        UPDRAFT_COMPARE(b.after(b.about(CommandAction::Install, "1.0.0")), std::string("refused not-granted"));
    }

    void asksTheFleetForSoftware()
    {
        Bench b(Json().set("products", Json(Json::Array{})));
        b.release();
        const auto change = [](Catalog::Package& p)
        {
            p.approval = true;
        };

        b.offer("app", test::TestCatalogue::vendor(), change);
        const auto requests = [&]
        {
            return b.s->call("GET", "/admin/software-requests", b.admin).body["requests"];
        };

        REQUIRE(b.pc.run({ "ask", "app" }) != Cli::Ok); // the owner did not allow it to be sent
        b.set(json(R"({"report.requests":true})"));
        b.pc.run();
        REQUIRE(b.pc.run({ "ask", "app", std::string(301, 'x') }) != Cli::Ok);
        REQUIRE_MESSAGE(b.pc.run({ "ask", "app", "For the lab, please" }) == Cli::Ok, b.pc.error);
        b.pc.run();
        UPDRAFT_COMPARE(requests().size(), std::size_t(1));
        UPDRAFT_COMPARE(requests()[0]["package"].asString() + ": " + requests()[0]["note"].asString(),
                        std::string("app: For the lab, please"));
        UPDRAFT_COMPARE(requests()[0]["machine"].asString(), b.machine);
        REQUIRE(b.pc.run({ "ask", "app" }) != Cli::Ok); // it was, today
        REQUIRE(b.pc.run({ "get", "app" }) != Cli::Ok);
        UPDRAFT_COMPARE(b.after(b.about(CommandAction::Install, "1.0.0")),
                        std::string("applied")); // a signed install is the answer
        UPDRAFT_COMPARE(b.installed(), std::string("1.0.0"));
    }

    void pausesGoesBackAndTellsWhoComesAfterIt()
    {
        Bench b(json(R"({"install_mode":"auto"})"));
        UPDRAFT_COMPARE(b.after(b.command(CommandAction::Pause)), std::string("applied"));
        b.release();
        UPDRAFT_COMPARE(b.pc.fact("Updates"), std::string("paused"));
        b.pc.run();
        REQUIRE(b.installed().empty());
        UPDRAFT_COMPARE(b.after(b.about(CommandAction::Install, "1.0.0")),
                        std::string("refused held")); // as the agent does
        UPDRAFT_COMPARE(b.after(b.command(CommandAction::Resume)), std::string("applied"));
        b.pc.run();
        UPDRAFT_COMPARE(b.installed(), std::string("1.0.0"));
        UPDRAFT_COMPARE(b.after(b.about(CommandAction::Rollback)),
                        std::string("failed rollback")); // there is nothing before it

        // A client can't say of itself that it was replaced: the next one does, by its version.
        const auto replacedBy = [&](const std::string& version)
        {
            const std::string id = b.send(b.command(CommandAction::Restart));
            Json all = b.pc.state();
            Json commands = all["commands"];
            commands.set("open", Json(Json::Array{ id }))
                .set("replacing", id)
                .set("replacing_with", version)
                .set("used", Json().set("kim", b.serial));
            REQUIRE(Fs::writeFileAtomic(b.pc.folder + "/state.jsn", all.set("commands", commands).dump()));
            b.pc.run();
            return b.result(id);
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
        Bench b(Json().set("collect", Json()
                                          .set("enabled", true)
                                          .set("max_kib", 512)
                                          .set("entries", Json()
                                                              .set("logs", Json(Json::Array{ logs.path() + "/*.log" }))
                                                              .set("own", Json(Json::Array{ "/nowhere/state.jsn" })))));
        const auto wants = [&](const std::string& name)
        {
            Command c = b.command(CommandAction::Collect);
            c.collect.names = { name };
            return c;
        };

        const std::string id = b.send(wants("logs"));
        b.pc.line.clear();
        REQUIRE(b.pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(b.result(id), std::string("applied"));

        const std::string base64 = b.files(id);
        REQUIRE(!Text::contains(b.pc.line, "first line"));
        const std::vector<std::string> keys{ b.OldBench::machine().key };
        const auto got = BundleReader::open(base64, b.kim, id, b.machine, keys);
        REQUIRE_MESSAGE(got.ok(), got.problem);
        UPDRAFT_COMPARE(got.files.size(), std::size_t(2)); // not the link, not the notes
        UPDRAFT_COMPARE(BundleReader::content(got, "logs/OLD.LOG"), old);
        const std::string big = BundleReader::content(got, "logs/big.log");
        REQUIRE((big.size() >= 128 * 1024 && big.size() <= 512 * 1024 && big.ends_with("the end")));
        REQUIRE(!BundleReader::open(base64, b.sam, id, b.machine, keys).ok());
        REQUIRE(!BundleReader::open(base64, b.kim, "c-other", b.machine, keys).ok());

        UPDRAFT_COMPARE(b.after(wants("own")), std::string("failed nothing"));
        UPDRAFT_COMPARE(b.after(wants("passwords")), std::string("refused not-listed"));
    }

    // Its own folder has its key in it, however the settings name it.
    void neverSendsItsOwnFiles()
    {
        Bench b;
        b.set(json(R"({"collect.enabled":true})"));
        b.set(Json().set("collect.entries",
                         Json().set("mine", Json(Json::Array{ b.pc.folder + "/*", b.pc.folder + "/work/*" }))));
        b.sign();
        b.pc.run();
        b.pc.run();
        Command c = b.command(CommandAction::Collect);
        c.collect.names = { "mine" };
        UPDRAFT_COMPARE(b.after(c), std::string("failed nothing"));
    }

    void neverRunsOneTwice()
    {
        Bench b;
        b.prints("ok");
        const auto print = b.pc.m.onRun;

        // The computer goes off in the middle of it.
        struct Off
        {};

        std::string left;
        b.pc.m.onRun = [&left](const legacy::RunRequest& r)
        {
            left = r.file;
            throw Off{};
        };

        const std::string id = b.send(b.script(kScript));
        CHECK_THROWS_AS(b.pc.run(), Off);
        UPDRAFT_COMPARE(b.result(id), std::string("nothing"));
        b.pc.m.onRun = print;
        REQUIRE(b.pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(b.result(id), std::string("failed interrupted"));
        REQUIRE((!left.empty() && !Fs::existsAny(left))); // nobody reads it there
        UPDRAFT_COMPARE(b.pc.m.runs.size(), std::size_t(1));

        // Nobody answers when it wants to say how it went: the output is lost, the result is not.
        const auto network = b.pc.m.onConnect;
        b.pc.m.onRun = [&](const legacy::RunRequest& r)
        {
            print(r);
            b.pc.m.onConnect = {};
        };

        const std::string later = b.send(b.script(kScript));
        b.pc.run();
        UPDRAFT_COMPARE(b.result(later), std::string("nothing"));
        b.pc.m.onConnect = network;
        b.pc.m.onRun = print;
        b.pc.run();
        UPDRAFT_COMPARE(b.result(later), std::string("applied"));
        UPDRAFT_COMPARE(b.read(later, b.kim)["sealed"].asString(), std::string("missing"));
        UPDRAFT_COMPARE(b.pc.m.runs.size(), std::size_t(2));

        // Records that say nothing true about it are damaged records, not a fresh start.
        std::string why;
        Json all = b.pc.state();
        Json commands = all["commands"];
        REQUIRE(
            !legacy::State::fromJson(all.set("commands", commands.set("used", json(R"({"kim":"5"})"))).dump(), &why));
    }

    // The key was renewed while the script was on its way.
    void opensWhatWasSealedToTheKeyBefore()
    {
        Bench b;
        b.prints("ok");
        const Command c = b.script(kScript);
        Json all = b.pc.state();
        Json member = all["member"];
        REQUIRE(Fs::writeFileAtomic(
            b.pc.folder + "/state.jsn",
            all.set("member", member.set("made", Time::toIso(b.pc.m.time - std::chrono::hours(24 * 61)))).dump()));
        const std::string key = b.OldBench::machine().key;
        b.pc.run();
        REQUIRE(b.OldBench::machine().key != key);
        UPDRAFT_COMPARE(b.after(c), std::string("applied"));
    }

    // Off until the machine's owner turns it on, and never for what stays behind.
    void withoutAPerson()
    {
        for (const bool on : { false, true })
        {
            Bench b(on ? Json().set("automation", Json().set("enabled", true)) : Json(Json::Object{}));
            const std::string bot = b.fleet.automation("bot", { "command:check-now" }, { b.machine });
            b.publishFleet();
            Command c = b.command(CommandAction::CheckNow);
            c.account = "bot";
            const auto sent = b.post("/admin/commands", *Json::parse(fleet::CommandSigner::sign(c, bot)));
            REQUIRE_MESSAGE(sent.status == 200, sent.text);
            b.pc.run();
            UPDRAFT_COMPARE(b.result(c.id), std::string(on ? "applied" : "refused automation-off"));

            if (on)
            {
                continue;
            }

            REQUIRE(
                Fs::writeFileAtomic(b.pc.folder + "/config.jsn",
                                    Json::parse(b.pc.config())->set("automation", Json().set("enabled", true)).dump()));
            b.pc.run(); // turned on later: what was refused stays so
            UPDRAFT_COMPARE(b.result(c.id), std::string("refused automation-off"));
            REQUIRE_MESSAGE(!Text::contains(b.pc.fact("Last command"), "check-now"), b.pc.fact("Last command"));
        }
    }

    // Two people, where the trust file asks for them.
    void twoPeople()
    {
        Bench b;
        b.prints("ok");
        const std::string lee = b.fleet.person("lee", { "command:run-script" }, "Lee");
        b.fleet.file.twoPersonActions = { "run-script" };
        b.publishFleet();
        UPDRAFT_COMPARE(b.after(b.script(kScript)), std::string("refused cosign-missing"));
        REQUIRE(b.pc.m.runs.empty());
        Command c = b.script(kScript);
        const auto first =
            b.post("/admin/pending", Json().set("envelope", json(fleet::CommandSigner::approveFirst(c, b.kim))));
        REQUIRE_MESSAGE(first.status == 200, first.text);
        std::string why;
        auto waiting = fleet::CommandReview::openAll(b.s->call("GET", "/admin/pending", b.admin).body, b.now(),
                                                     Time::now(), nullptr);
        REQUIRE(waiting.size() == 1);
        waiting[0].setScript(*sealed_script::ScriptSealer::open(waiting[0].command(), b.kim, &why));
        const auto second =
            b.post("/admin/pending/" + c.id + "/cosign", json(waiting[0].approve(lee, Time::now()).body));
        REQUIRE_MESSAGE(second.status == 200, second.text);
        b.pc.run();
        UPDRAFT_COMPARE(b.result(c.id), std::string("applied"));
        REQUIRE_MESSAGE(Text::contains(b.pc.fact("Last command"), "Kim and Lee"), b.pc.fact("Last command"));
    }

    // At a time of its own, once a slot, with results of its own; stopped from the console.
    void runsAScriptOnASchedule()
    {
        Bench b;
        b.prints("cleaned");
        Command c = b.command(CommandAction::RunScript);
        c.script.interpreter = "cmd";
        c.script.body = "echo clean";
        fleet::TaskSchedule t;
        t.name = "Clean up";
        t.kind = fleet::TaskSchedule::Kind::Every;
        t.everyMinutes = 15;
        t.until = c.issued + std::chrono::hours(24);
        c.schedule = t;
        c = test::SealedScripts::of(c, { { b.machine, b.OldBench::machine().key } }, b.kim);
        UPDRAFT_COMPARE(b.after(c), std::string("applied scheduled"));
        const std::size_t atOnce = b.pc.m.runs.size(); // the slot of the moment it was issued
        REQUIRE(atOnce <= 1);
        const auto start = b.pc.m.time;
        b.pc.run({ "status" });
        REQUIRE_MESSAGE(b.pc.fact("Scheduled script").rfind("Clean up, 20", 0) == 0,
                        b.pc.fact("Scheduled script")); // and when next
        b.pc.m.time = start + std::chrono::minutes(16);
        REQUIRE(b.pc.run() == Cli::Ok);
        REQUIRE(b.pc.run() == Cli::Ok); // the same slot: not again
        UPDRAFT_COMPARE(b.pc.m.runs.size(), atOnce + 1);
        const Json runs = b.s->call("GET", "/admin/commands/" + c.id + "/runs", b.admin).body;
        REQUIRE_MESSAGE(Text::contains(runs.dump(), c.id + "."), runs.dump());

        Command stop = b.command(CommandAction::Job);
        stop.job = { fleet::JobControl::Op::Pause, c.id };
        UPDRAFT_COMPARE(b.after(stop), std::string("applied"));
        UPDRAFT_COMPARE(b.result(c.id), std::string("applied task-paused"));
        UPDRAFT_COMPARE(b.pc.fact("Scheduled script"), std::string("Clean up, paused"));
        b.pc.m.time = start + std::chrono::minutes(32);
        b.pc.run();
        UPDRAFT_COMPARE(b.pc.m.runs.size(), atOnce + 1);
        stop = b.command(CommandAction::Job);
        stop.job = { fleet::JobControl::Op::Stop, c.id };
        UPDRAFT_COMPARE(b.after(stop), std::string("applied"));
        UPDRAFT_COMPARE(b.result(c.id), std::string("applied task-stopped"));
        REQUIRE(!b.pc.state().contains("tasks"));
        stop = b.command(CommandAction::Job);
        stop.job = { fleet::JobControl::Op::Stop, c.id };
        UPDRAFT_COMPARE(b.after(stop), std::string("refused no-job"));
    }

    void runsAScriptOnAScheduleInWords()
    {
        Bench b;
        b.prints("cleaned");
        Command c = b.command(CommandAction::RunScript);
        c.script.interpreter = "cmd";
        c.script.body = "echo clean";
        fleet::TaskSchedule t;
        t.name = "Clean up";
        t.kind = fleet::TaskSchedule::Kind::Rule;
        t.until = c.issued + std::chrono::hours(48);
        const auto due = c.issued + std::chrono::minutes(30);
        t.rule = fleet::RuleTimes::make("every day at " + base::LocalTime::text(due).substr(11),
                                        fleet::RuleTimes::dayOf(c.issued), c.issued, t.until);
        UPDRAFT_COMPARE(t.problem(c.issued), std::string());
        c.schedule = t;
        c = test::SealedScripts::of(c, { { b.machine, b.OldBench::machine().key } }, b.kim);
        UPDRAFT_COMPARE(b.after(c), std::string("applied scheduled"));
        REQUIRE(b.pc.m.runs.empty());
        b.pc.m.time = due + std::chrono::minutes(1);
        REQUIRE(b.pc.run() == Cli::Ok);
        REQUIRE(b.pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(b.pc.m.runs.size(), std::size_t(1));
    }

    void showsAMessageOnceSomebodyIsThere()
    {
        Bench b;
        b.pc.m.somebody = false;
        Command c = b.command(CommandAction::Message);
        c.message = { "Printer moved", "It is on the second floor now.", false };
        UPDRAFT_COMPARE(b.after(c), std::string("applied queued"));
        REQUIRE(b.pc.m.told.empty());
        b.pc.m.somebody = true;
        b.pc.m.closes = false; // it stood there and nobody closed it
        b.pc.run();
        UPDRAFT_COMPARE(b.result(c.id), std::string("applied queued"));
        b.pc.m.closes = true;
        b.pc.run();
        UPDRAFT_COMPARE(b.result(c.id), std::string("applied shown"));
        UPDRAFT_COMPARE(b.pc.m.told.back(), std::string("Kim: Printer moved\nIt is on the second floor now."));
        const auto shown = b.pc.m.told.size();
        b.pc.run();
        UPDRAFT_COMPARE(b.pc.m.told.size(), shown);

        b.pc.m.somebody = false; // nobody comes until it is over
        c = b.command(CommandAction::Message);
        c.message = { "Lunch", "Soup today.", false };
        b.after(c);
        b.pc.m.time = c.expires + std::chrono::minutes(1);
        b.pc.run();
        UPDRAFT_COMPARE(b.result(c.id), std::string("failed not-shown"));
    }

    void refusesMessagesItCannotOrMayNotShow()
    {
        Bench off(json(R"({"messages":{"enabled":false}})"));
        Command c = off.command(CommandAction::Message);
        c.message = { "Lunch", "Soup today.", false };
        UPDRAFT_COMPARE(off.after(c), std::string("refused messages-off"));
        Bench none;
        none.pc.m.tells = false;
        c = none.command(CommandAction::Message);
        c.message = { "Lunch", "Soup today.", false };
        UPDRAFT_COMPARE(none.after(c), std::string("refused old-system"));
    }
};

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
