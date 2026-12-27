// Old systems as members of a fleet: the real client code against the real fleet server, over plain HTTP that somebody
// listens to.
#include "../legacy/FakeAccess.h"
#include "../legacy/Ground.h"
#include "OldBench.h"
#include "OldPc.h"
#include "OrdersBench.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/bundle/BundleReader.h"
#include "updraft/certs/EnrolledMachine.h"
#include "updraft/certs/MachineVouch.h"
#include "updraft/fleet/Rights.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/SavedKey.h"
#include "updraft/keys/State.h"
#include "updraft/legacy/Cli.h"
#include "updraft/model/EnrolCode.h"
#include "updraft/model/SealedPost.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/secret_store/MemoryStore.h"
#include "updraft/secret_store/SecretStore.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <future>

using namespace updraft;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Text;
using base::Time;
using legacy::Cli;
using Standing = certs::EnrolledMachine::Standing;

class TstOldMembers
{
    using Bench = test::OldBench;
    using OldPc = test::OldPc;

    static Json json(const char* text) { return *Json::parse(text); }

    // An old system in an emulator. The fleet sets what it installs; for the products it needs a person, once the
    // machine is known.
    struct Live
    {
        test::OrdersBench b;
        // sent as soon as the machine has joined
        std::string script;
        std::string scriptId;
        std::string collectId;
        std::string folder = b.dir.path() + "/vm";
        std::string root = UPDRAFT_SOURCE_DIR;
        std::string platform;
        std::string config;

        Live(const std::string& platformName, const std::string& asset, const std::string& installer,
             const std::string& log)
            : platform(platformName)
        {
            const std::string at = b.updates + "/releases/app/v1.0.0";
            const std::string server = "http://10.0.2.100";
            const Json artifact = Json()
                                      .set("platform", platform)
                                      .set("asset", asset)
                                      .set("size", std::int64_t(installer.size()))
                                      .set("sha256", Crypto::sha256Hex(installer))
                                      .set("installer", Json().set("type", "custom"));
            const std::string manifest = Json()
                                             .set("product", "app")
                                             .set("version", "1.0.0")
                                             .set("artifacts", Json(Json::Array{ artifact }))
                                             .dump();
            REQUIRE(Fs::makeDirs(at));
            REQUIRE((Fs::writeFileAtomic(at + "/" + asset, installer) &&
                     Fs::writeFileAtomic(at + "/manifest.json", manifest) &&
                     Fs::writeFileAtomic(at + "/manifest.json.sig",
                                         Signatures::file(DocumentKind::Release, manifest, b.alex))));
            b.set(json(
                R"({"install_mode":"auto","host_groups":["old"],"scripts.enabled":true,"scripts.interpreters":["cmd","osascript"],"collect.enabled":true})"));
            b.set(Json().set("collect.entries", Json().set("logs", Json(Json::Array{ log }))));
            config = Json()
                         .set("root_certificate", Crypto::toBase64(b.fleet.root.front().der()))
                         .set("source", Json().set("url", server + "/updates"))
                         .set("report", Json().set("url", server).set("telemetry", true).set("commands", true))
                         .set("enrol_code", b.code())
                         .set("locks", Json(Json::Array{ "host_groups" }))
                         .set("proxy", "none")
                         .dump();
        }

        void run(std::vector<std::string> command)
        {
            command.insert(command.begin(), "SERVE=80:" + std::to_string(b.s->server().oldClientsPort()));
            const auto work = [&]
            {
                base::Process::Options o;
                o.timeoutMs = 400000;
                o.captureStderr = true;
                return base::Process::run("/usr/bin/env", command, o);
            };

            auto vm = std::async(std::launch::async, work);
            const auto waits = [&]
            {
                return b.s->call("GET", "/admin/machine-settings/waiting", b.admin).body["files"].size() > 0;
            };

            while (vm.wait_for(std::chrono::milliseconds(200)) != std::future_status::ready && !waits())
            {
            }

            const bool joined = waits();

            if (joined)
            {
                order();
            }

            const auto r = vm.get();
            REQUIRE_MESSAGE(joined,
                            (r.output + r.errorOutput + file(platform.starts_with("mac") ? "Log" : "CHECK.TXT")));
        }

        void order()
        {
            b.sign();
            b.machine = b.OldBench::machine().machine;
            b.assign(R"({"packages":["app"],"target":{"all":true},"standing":true,"required":true})");
            scriptId = b.send(b.script(script, platform.starts_with("mac") ? "osascript" : "cmd"));
            fleet::Command c = b.command(fleet::CommandAction::Collect);
            c.collect.names = { "logs" };
            collectId = b.send(c);
        }

        // The script's result, what it said, and the one file.
        void orders(const std::string& result, const std::string& said, const std::string& name,
                    const std::string& content)
        {
            UPDRAFT_COMPARE(b.result(scriptId), result);
            const Json page = b.read(scriptId, b.kim);
            UPDRAFT_COMPARE(page["sealed"].asString(), std::string("opened"));
            CHECK_MESSAGE(Text::contains(b.text(page), said), b.text(page));
            UPDRAFT_COMPARE(b.result(collectId), std::string("applied"));
            const auto got = bundle::BundleReader::open(b.files(collectId), b.kim, collectId, b.machine,
                                                        { b.OldBench::machine().key });
            REQUIRE_MESSAGE(got.ok(), got.problem);
            CHECK_MESSAGE(Text::contains(bundle::BundleReader::content(got, "logs/" + name), content),
                          Text::join(got.files, ", "));
        }

        std::string file(const std::string& name) const
        {
            return Fs::readFile(folder + "/result/" + name, 1 << 20).value_or("(no " + name + ")");
        }

        void look(const std::string& configFile, const std::string& proof)
        {
            const auto m = b.OldBench::machine();
            CHECK(m.standing == Standing::Fits);
            CHECK((Text::contains(file(configFile), "root_certificate") &&
                   !Text::contains(file(configFile), "enrol_code")));
            CHECK_MESSAGE(Text::contains(file(proof), "installed"), file(proof));
            const Json seen = b.settings(m.machine)["seen"];
            CHECK_MESSAGE((seen["everyday"].asInt() > 0 && seen["protected"].asInt() > 0 && !seen["trial"].asBool() &&
                           seen["locks"].size() == 1),
                          seen.dump());
            const std::string known = b.s->call("GET", "/admin/machines/" + m.machine, b.admin).body.dump();
            CHECK_MESSAGE((Text::contains(known, platform) && Text::contains(known, "\"installed\":\"1.0.0\"")), known);
        }
    };

public:
    void joinsReportsAndTakesSettings()
    {
        Bench b;
        OldPc pc(b, "OLDPC", b.code(), json(R"({"locks":["install_mode"]})"));
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        UPDRAFT_COMPARE(pc.fact("Fleet server"), b.url());
        REQUIRE(!Text::contains(pc.config(), "enrol_code")); // nobody finds it there afterwards
        const auto joined = b.machine();
        REQUIRE(joined.standing == Standing::Fits); // its key was made from this code, whatever the server says
        UPDRAFT_COMPARE(pc.fact("Key of this computer"), KeyFingerprint::of(joined.key));
        const std::string id = joined.machine;
        const Json known = b.s->call("GET", "/admin/machines/" + id, b.admin).body;
        REQUIRE_MESSAGE(
            (Text::contains(known.dump(), "windows9x-x86") && Text::contains(known.dump(), "agent.old_system")),
            known.dump());
        REQUIRE(!Text::contains(known.dump(), "OLDPC"));
        UPDRAFT_COMPARE(b.settings(id)["seen"]["locks"][0].asString(), std::string("install_mode"));

        // Everyday ones from the server and the products from a person: read at once, in the same run.
        b.set(json(
            R"({"install_mode":"auto","host_groups":["old"],"terminal.enabled":true,"products":[{"name":"app","repo":"o/r","channel":"stable"}],"external_installers.enabled":true,"portal.enabled":true})"));
        REQUIRE(pc.run() == Cli::Ok);
        b.sign();
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        REQUIRE((pc.view.software.size() == 1 && pc.view.software[0].name == "app"));
        UPDRAFT_COMPARE(pc.fact("Groups"), std::string("old"));
        UPDRAFT_COMPARE(pc.fact("Settings by the fleet"),
                        std::string("5, 1 of them not possible here")); // install_mode is locked
        const Json seen = b.settings(id)["seen"];
        REQUIRE((seen["everyday"].asInt() > 0 && seen["protected"].asInt() > 0 && !seen["trial"].asBool()));
        UPDRAFT_COMPARE(seen["ignored"].dump(), std::string(R"(["terminal.enabled"])"));
        UPDRAFT_COMPARE(b.s->call("GET", "/admin/machine-settings/waiting", b.admin).body["files"].size(),
                        std::size_t(0));

        // What it can't use is refused with the reason, and the rest goes on.
        b.set(json(R"({"source.url":"https://updates.example.org/"})"));
        b.sign();
        REQUIRE(pc.run() == Cli::Ok);
        REQUIRE_MESSAGE(Text::contains(b.settings(id)["seen"]["refused"]["protected"]["why"].asString(), "https:"),
                        b.settings(id).dump());
        UPDRAFT_COMPARE(pc.view.software.size(), std::size_t(1));
    }

    // A person signs what is to be in a file; the server hears how that stands, and what somebody else did to it.
    void keepsItsSystemAsTheFleetSays()
    {
        Bench b;
        test::Ground ground;
        test::FakeAccess access;
        OldPc pc(b, "OLDPC", b.code());
        pc.m.ground = &ground;
        pc.m.keeps = &access;
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        const std::string id = b.machine().machine;
        const std::string place =
            "/" + std::filesystem::canonical(std::filesystem::temp_directory_path()).relative_path().generic_string() +
            "/old-" + Crypto::toHex(Crypto::randomBytes(8));
        const std::string motd = place + "/motd";
        b.set(Json()
                  .set("system.apply", "keep")
                  .set("system.firewall", "on")
                  .set("system.files",
                       Json().set("motd", Json().set("system", "macos").set("path", motd).set("text", "hello"))));
        b.sign();
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        const auto about = [&]
        {
            return b.s->call("GET", "/admin/machines/" + id, b.admin).body;
        };

        UPDRAFT_COMPARE(Fs::readFile(motd, 100).value_or(""), std::string("hello"));
        UPDRAFT_COMPARE(about()["system"].dump(), std::string(R"({"file:motd":{"state":"in-place"}})"));
        const Json seen = b.settings(id)["seen"];
        REQUIRE((!seen["trial"].asBool() && seen["ignored"].dump() == R"(["system.firewall"])"));
        const Json kept = Json::parse(pc.state()["kept"].asString()).value_or(Json());
        REQUIRE_MESSAGE((!kept.isNull() && !Text::contains(kept.dump(), "fresh")),
                        kept.dump()); // nothing to undo any more

        REQUIRE(Fs::writeFileAtomic(motd, "somebody else's"));
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(Fs::readFile(motd, 100).value_or(""), std::string("hello"));
        const Json changes = b.s->call("GET", "/admin/changes?machine=" + id, b.admin).body;
        REQUIRE_MESSAGE(Text::contains(changes.dump(), "put-back"), changes.dump());
        REQUIRE(!Text::contains(about().dump() + changes.dump(), motd)); // names and states, no paths
        std::filesystem::remove_all(place);
    }

    // The fleet server puts it there: at the next check, and the server hears how it went.
    void whatTheFleetAssigns()
    {
        Bench b;
        release(b);
        OldPc pc(b, "OLDPC", b.code(), json(R"({"install_mode":"ask"})"));
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        const std::string at =
            "/admin/assignments/" +
            std::to_string(b.assign(R"({"packages":["app"],"target":{"all":true},"standing":true,"required":true})"));
        const auto row = [&]
        {
            return b.s->call("GET", at, b.admin).body["rows"][0];
        };

        UPDRAFT_COMPARE(row()["state"].asString(),
                        std::string("unknown")); // it doesn't tell unless report.software is on
        b.set(json(R"({"report.software":true})"));
        pc.m.result.exitCode = 1;

        for (int i = 0; i < 4; ++i)
        {
            REQUIRE(pc.run() == Cli::Ok);
            pc.m.time += std::chrono::minutes(31);
        }

        UPDRAFT_COMPARE(row()["why"].asString(), std::string("failed"));
        pc.m.result.exitCode = 0;
        REQUIRE(b.post(at + "/retry", Json(Json::Object{})).status == 200);
        UPDRAFT_COMPARE(row()["why"].asString(), std::string());
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        UPDRAFT_COMPARE(row()["state"].asString(), std::string("has"));
        REQUIRE(pc.run({ "remove", "app" }) == Cli::Failed);
        REQUIRE_MESSAGE(Text::contains(pc.error, "wants it to stay"), pc.error);
        REQUIRE(b.s->call("DELETE", at, b.admin).status == 200);
        REQUIRE(pc.run() == Cli::Ok);
        REQUIRE_MESSAGE(b.settings(b.machine().machine)["files"]["software"]["current"].asBool(), "told");
        REQUIRE((pc.run() == Cli::Ok &&
                 !pc.state()["products"]["app"]["installed"].asString().empty())); // it ends: what is there stays
    }

    // It is asked for, and the answer comes with the settings.
    void aRequestIsAnswered()
    {
        Bench b;
        release(b);
        const auto change = [](Catalog::Package& p)
        {
            p.approval = true;
        };

        b.offer("app", test::TestCatalogue::vendor(), change);
        OldPc pc(b, "OLDPC", b.code(), json(R"({"install_mode":"ask"})"));
        b.set(json(R"({"report.software":true,"report.requests":true})"));
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        const auto ask = [&]
        {
            REQUIRE_MESSAGE(pc.run({ "ask", "app", "for the drawings" }) == Cli::Ok, pc.error);
        };

        const auto waiting = [&]
        {
            return b.s->call("GET", "/admin/software-requests", b.admin).body["requests"];
        };

        const auto answer = [&](bool yes)
        {
            REQUIRE(b.post("/admin/software-requests/" + std::to_string(waiting()[0]["id"].asInt()),
                           Json().set("approve", yes))
                        .status == 200);
        };

        ask();
        UPDRAFT_COMPARE(waiting()[0]["note"].asString(), std::string("for the drawings"));
        answer(false);
        REQUIRE(pc.run() == Cli::Ok);
        REQUIRE(pc.run({ "software" }) == Cli::Ok);
        REQUIRE_MESSAGE(Text::contains(pc.output, "said no"), pc.output);
        ask();
        answer(true);
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        REQUIRE(!pc.state()["products"]["app"]["installed"].asString().empty());
        UPDRAFT_COMPARE(waiting().size(), std::size_t(0));
    }

    // Whoever sits there sees what the fleet found, asks for help, and hears what became of it.
    void helpsWhoeverSitsThere()
    {
        Bench b;
        OldPc pc(b, "OLDPC", b.code());
        pc.m.programs = false; // as System 6
        REQUIRE(
            b.s->call(
                   "PUT", "/admin/rules", b.admin,
                   json(
                       R"({"rules":[{"id":"old","title":"Old system","fact":"agent.old_system","op":"eq","value":false,"notice":"Ask for a newer computer."}]})"))
                .status == 200);
        b.set(json(R"({"self_service.help":true,"self_service.programs":true})"));

        for (int i = 0; i < 2; ++i)
        {
            REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        }

        UPDRAFT_COMPARE(pc.fact("Needs attention"), std::string("Old system: Ask for a newer computer."));
        REQUIRE((pc.view.help && !pc.view.programs));
        UPDRAFT_COMPARE(b.settings(b.machine().machine)["seen"]["ignored"].dump(),
                        std::string(R"(["self_service.programs"])"));

        REQUIRE_MESSAGE(pc.run({ "ask-help", "device", "the printer eats paper" }) == Cli::Ok, pc.error);
        REQUIRE_MESSAGE(Text::contains(pc.fact("Asked for help"), "Printer or another device: sent"),
                        pc.fact("Asked for help")); // the server has it already
        const Json one = b.s->call("GET", "/admin/help", b.admin).body["requests"][0];
        UPDRAFT_COMPARE(one["request"]["note"].asString(), std::string("the printer eats paper"));
        REQUIRE(b.post("/admin/help/" + std::to_string(one["number"].asInt()), json(R"({"state":"taken"})")).status ==
                200);
        REQUIRE(pc.run() == Cli::Ok);
        REQUIRE_MESSAGE(Text::contains(pc.fact("Asked for help"), "somebody looks at it"), pc.fact("Asked for help"));
    }

    static void release(Bench& b)
    {
        const std::string bytes = "@echo off\r\n";
        const std::string at = b.updates + "/releases/app/v1.0.0";
        const Json artifact = Json()
                                  .set("platform", "windows9x-x86")
                                  .set("asset", "APP.BAT")
                                  .set("size", std::int64_t(bytes.size()))
                                  .set("sha256", Crypto::sha256Hex(bytes))
                                  .set("installer", Json().set("type", "custom"));
        const std::string manifest =
            Json().set("product", "app").set("version", "1.0.0").set("artifacts", Json(Json::Array{ artifact })).dump();
        REQUIRE(Fs::makeDirs(at));
        REQUIRE((
            Fs::writeFileAtomic(at + "/APP.BAT", bytes) && Fs::writeFileAtomic(at + "/manifest.json", manifest) &&
            Fs::writeFileAtomic(at + "/manifest.json.sig", Signatures::file(DocumentKind::Release, manifest, b.alex))));
    }

    void tellsHowAnInstallEnded()
    {
        Bench b;
        release(b);
        OldPc pc(b, "OLDPC", b.code(), json(R"({"products":[{"name":"app"}]})"));
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        const auto app = [&]
        {
            return b.s->call("GET", "/admin/fleet?product=app", b.admin).body["products"][0];
        };

        REQUIRE_MESSAGE(Text::contains(app()["ready"].dump(), "approval"), app().dump());
        pc.m.result.exitCode = 1;
        REQUIRE(pc.run({ "install", "app" }) == Cli::Failed);
        UPDRAFT_COMPARE(app()["outcomes"]["failed"].asInt(), std::int64_t(1));
        pc.m.result.exitCode = 0;
        // nobody answers when it has something to say: said the next time
        const auto network = pc.m.onConnect;
        pc.m.onRun = [&](const legacy::RunRequest&)
        {
            pc.m.onConnect = {};
        };

        REQUIRE_MESSAGE(pc.run({ "install", "app" }) == Cli::Ok, pc.error);
        UPDRAFT_COMPARE(pc.state()["unsent"].size(), std::size_t(1));
        pc.m.onConnect = network;
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(app()["outcomes"]["succeeded"].asInt(), std::int64_t(1));
        UPDRAFT_COMPARE(pc.state()["unsent"].size(), std::size_t(0));
        REQUIRE(Text::contains(app()["versions"].dump(), "1.0.0"));
    }

    // The real programs on the real systems, in emulators that reach this server and nothing else. Images are only
    // read. UPDRAFT_WINDOWS95=<disk image> build/mac-debug/tests/tst_old_members -tc='*aRealWindows95*'
    void aRealWindows95()
    {
        const char* image = std::getenv("UPDRAFT_WINDOWS95");

        if (!image)
        {
            return;
        }

        Live l("windows9x-x86", "APP.BAT", "@echo off\r\necho installed > C:\\UPDRAFT\\PROOF.TXT\r\n", "C:\\AUTO*.BAT");
        l.script = "@echo off\nver\necho the code is 4711\nif exist C:\\WINDOWS\\WIN.INI echo it is here\n";
        REQUIRE((Fs::makeDirs(l.folder + "/APP") && Fs::writeFileAtomic(l.folder + "/APP/config.jsn", l.config)));
        std::filesystem::copy_file(l.root + "/build/win9x/updraft9x.exe", l.folder + "/APP/UPDRAFT9X.EXE");
        std::string go = "cd APP\r\n";

        for (int i = 0; i < 12; ++i)
        {
            go += "UPDRAFT9X.EXE check > ..\\CHECK.TXT\r\n";
        }

        // What the fleet keeps there: as it was set, after somebody changed it, and after the next run.
        l.b.set(json(
            R"j({"system.apply":"keep","system.firewall":"on","system.files":{"motd":{"system":"windows","path":"C:\\FLEET\\Message of the day.txt","text":"hello\n"}},
            "system.registry":{"owner":{"key":"SOFTWARE\\ExampleFleet","name":"Owner","type":"sz","value":"Accounts"},"level":{"key":"SOFTWARE\\ExampleFleet","name":"Level","type":"dword","value":"258"}}})j"));
        const auto look = [](const std::string& n)
        {
            return "copy C:\\FLEET\\MESSAG~1.TXT KEPT" + n + ".TXT\r\n";
        };

        go += "cd ..\r\n" + look("1") + "echo other> C:\\FLEET\\MESSAG~1.TXT\r\n" + look("2") +
              "cd APP\r\nUPDRAFT9X.EXE check > ..\\CHECK2.TXT\r\ncd ..\r\n" + look("3") + "cd APP\r\n";
        REQUIRE(Fs::writeFileAtomic(
            l.folder + "/GO.BAT", go + "UPDRAFT9X.EXE status > ..\\STATUS.TXT\r\ncopy config.jsn ..\\CONFIG.JSN\r\n"));
        l.run({ "QEMU=1", l.root + "/tools/win9x/run-on-windows95.sh", image, l.folder, "300" });

        if (const char* keep = std::getenv("UPDRAFT_RESULTS"))
        {
            std::filesystem::copy(l.folder + "/result", keep,
                                  std::filesystem::copy_options::recursive |
                                      std::filesystem::copy_options::overwrite_existing);
        }

        l.look("CONFIG.JSN", "PROOF.TXT");
        l.orders("applied", "Windows 95", "AUTOEXEC.BAT", "START.REG");
        CHECK(Text::contains(l.b.text(l.b.read(l.scriptId, l.b.kim)), "it is here"));
        CHECK(Text::contains(l.file("STATUS.TXT"), "app  1.0.0"));

        for (const char* n : { "1", "2", "3" })
        {
            CHECK_MESSAGE(Text::contains(l.file(std::string("KEPT") + n + ".TXT"), n[0] == '2' ? "other" : "hello"), n);
        }

        UPDRAFT_COMPARE(
            l.b.s->call("GET", "/admin/machines/" + l.b.machine, l.b.admin).body["system"].dump(),
            std::string(
                R"({"file:motd":{"state":"in-place"},"registry:level":{"state":"in-place"},"registry:owner":{"state":"in-place"}})"));
        const std::string changes = l.b.s->call("GET", "/admin/changes?machine=" + l.b.machine, l.b.admin).body.dump();
        CHECK_MESSAGE(Text::contains(changes, "put-back"), changes);
    }

    // UPDRAFT_MACOS9_CD=<install CD> UPDRAFT_MACOS9_DISK=<initialised disk>, and HFS as in run-on-macos9.sh.
    // UPDRAFT_RESULTS=<folder> keeps the pictures.
    void aRealMacOs9()
    {
        const char* cd = std::getenv("UPDRAFT_MACOS9_CD");
        const char* disk = std::getenv("UPDRAFT_MACOS9_DISK");

        if (!cd || !disk)
        {
            return;
        }

        Live l(
            "macos9-ppc", "app.applescript",
            "set f to open for access file \"Updraft:Proof\" with write permission\nwrite \"installed\" to f\nclose access f\n",
            "Updraft:Not*");
        l.script =
            "set f to open for access file \"Updraft:Note\" with write permission\nwrite \"it was me\" to f\nclose access f\nerror \"the disk is full\" number 42";
        REQUIRE((Fs::makeDirs(l.folder) && Fs::writeFileAtomic(l.folder + "/config.jsn", l.config)));
        l.run({ l.root + "/tools/oldsystems/run-on-macos9.sh", cd, disk, l.folder, "6" });

        if (const char* keep = std::getenv("UPDRAFT_RESULTS"))
        {
            std::filesystem::copy(l.folder + "/result", keep,
                                  std::filesystem::copy_options::recursive |
                                      std::filesystem::copy_options::overwrite_existing);
        }

        l.look("config.jsn", "Proof");
        l.orders("failed exit", "the disk is full", "Note", "it was me");
    }

    void theListenerLearnsNothing()
    {
        Bench b;
        const std::string code = b.code();
        OldPc pc(b, "OLDPC", code);
        REQUIRE(pc.run() == Cli::Ok);

        const std::string id = b.machine().machine;
        const std::string member = pc.state()["member"].dump();

        for (const std::string& secret :
             {
                 id, std::string("reports"), std::string("settings_seen"), std::string("windows9x"),
                 std::string("statement"), std::string("Updraft-Machine"), pc.state()["member"]["realm"].asString()
             })
        {
            REQUIRE_MESSAGE(!Text::contains(pc.line, secret), secret);
        }

        const auto c = EnrolCode::parse(code, nullptr);
        for (const std::string& half : { c->open(), c->secret() })
        {
            REQUIRE((!Text::contains(pc.line, Crypto::toBase64(half)) && !Text::contains(pc.line, half)));
        }

        // Sent once more, as recorded: the server has seen it. Changed: it does not open.
        const std::string start = "POST /v1/old";
        const std::string http = pc.line;
        const std::size_t last = http.rfind(start);
        const std::size_t body = http.find("\r\n\r\n", last) + 4;
        const std::size_t end = http.find("HTTP/1.", body);
        const std::string recorded = http.substr(body, end - body);
        const auto plain = [&](const std::string& text)
        {
            return test::Fetch::run("POST", b.url() + "/v1/old", {}, text);
        };

        const auto again = plain(recorded);
        UPDRAFT_COMPARE(again.status, 200);
        const auto e = SealedPost::parse(recorded, nullptr);
        REQUIRE(e);
        std::string key;
        const auto shared = Crypto::agree(*Crypto::fromBase64(pc.state()["member"]["key"].asString(), 64),
                                          e->to); // what only this machine and the server know
        REQUIRE(SealedPost::open(*e, shared, &key));
        std::string why;
        const auto said = SealedPost::openAnswer(again.body, key, &why);
        REQUIRE((said && said->status == 409));
        Json changed = *Json::parse(recorded);
        std::string box = *Crypto::fromBase64Up(changed["box"].asString(), 1 << 20);
        box[box.size() / 2] = char(box[box.size() / 2] ^ 1);
        UPDRAFT_COMPARE(plain(changed.set("box", Crypto::toBase64(box)).dump()).status, 400);

        for (const char* bad : { "", "{}", R"({"format":1})", R"({"format":2,"from":"","to":"","box":""})" })
        {
            UPDRAFT_COMPARE(plain(bad).status, 400);
        }

        // An answer is for one request only, and a request sent back is no answer.
        const std::size_t answers = http.find("\r\n\r\n", http.find("HTTP/1.", http.find(start))) + 4;
        const std::string earlier =
            http.substr(answers, http.find("GET ", answers) == std::string::npos
                                     ? std::string::npos
                                     : std::min(http.find("GET ", answers), http.find(start, answers)) - answers);
        REQUIRE((!SealedPost::openAnswer(earlier, key, &why) && !SealedPost::openAnswer(recorded, key, &why)));
    }

    // Whoever stands in for the server gets nothing: the trust file says whose key counts.
    void talksOnlyToTheFleetsServer()
    {
        Bench b;
        OldPc pc(b, "OLDPC", b.code());
        const auto thief = Crypto::generateKeyPair();
        std::string asked;
        const auto real = pc.m.onConnect;

        class Reply : public legacy::Stream
        {
        public:
            Reply(std::string answer, std::string* asked, std::unique_ptr<legacy::Stream> real)
                : m_answer(std::move(answer)),
                  m_asked(asked),
                  m_real(std::move(real))
            {}

            bool write(const char* from, std::size_t n) override
            {
                const std::string text(from, n);
                m_mine = Text::contains(text, "/v1/old");

                if (m_mine)
                {
                    *m_asked += text;
                }

                return m_mine || m_real->write(from, n);
            }

            std::ptrdiff_t read(char* to, std::size_t max) override
            {
                if (!m_mine)
                {
                    return m_real->read(to, max);
                }

                const std::size_t n = std::min(max, m_answer.size());
                m_answer.copy(to, n);
                m_answer.erase(0, n);
                return std::ptrdiff_t(n);
            }

            bool finish() override { return true; }

        private:
            std::string m_answer;
            std::string* m_asked;
            std::unique_ptr<legacy::Stream> m_real;
            bool m_mine = false;
        };

        const std::string hello = Json().set("key", Crypto::toBase64(thief.publicKey)).dump();
        pc.m.onConnect = [&](const std::string& s, int p, std::string* w) -> std::unique_ptr<legacy::Stream>
        {
            return std::make_unique<Reply>("HTTP/1.0 200 OK\r\n\r\n" + hello, &asked, real(s, p, w));
        };

        REQUIRE(pc.run() == Cli::Ok); // updates go on without it
        REQUIRE_MESSAGE(Text::contains(pc.fact("Fleet server"), "not in the trust file"), pc.fact("Fleet server"));
        REQUIRE(!Text::contains(asked, "POST"));
        REQUIRE(Text::contains(pc.config(), "enrol_code"));

        // Nor to a person's key, a build server's, or a server that is for other machines.
        const Trust t = b.now();
        const auto of = [](const std::string& secret)
        {
            return secret.substr(32);
        };

        REQUIRE(Text::contains(t.serverProblem(of(b.sam), b.machines().size() ? "" : std::string(32, 'a'), Time::now()),
                               "not in the trust file"));
        pc.m.onConnect = real;
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(pc.fact("Fleet server"), b.url());
    }

    void renewsItsKeyWithoutRandomNumbers()
    {
        Bench b;
        OldPc pc(b, "OLDPC", b.code());
        REQUIRE(pc.run() == Cli::Ok);
        const auto first = b.machine();
        const std::string sams = certs::MachineVouch::make(
            first.machine, first.key, "",
            *certs::Certificate::parse(b.fleet.account("sam").certificates.front().x509, nullptr), b.sam, Time::now());
        REQUIRE(b.post("/admin/machines/" + first.machine + "/vouch", Json().set("vouch", sams)).status == 200);
        // the server's certificate would have ended for this computer's clock, so only its own key is old
        Json s = pc.state();
        const auto age = [&](int days)
        {
            Json member = pc.state()["member"];
            Json all = pc.state();
            REQUIRE(Fs::writeFileAtomic(
                pc.folder + "/state.jsn",
                all.set("member", member.set("made", Time::toIso(pc.m.time - std::chrono::hours(24 * days)))).dump()));
        };

        age(59);
        REQUIRE(pc.run() == Cli::Ok);
        REQUIRE(b.machine().key == first.key);
        age(61);
        REQUIRE(pc.run() == Cli::Ok);
        const auto second = b.machine();
        REQUIRE((second.key != first.key &&
                 second.standing == Standing::Vouched)); // it follows from the key somebody vouched for
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(pc.fact("Fleet server"), b.url());

        // The answer gets lost: the server has the new key already, and the computer asks again with the old one.
        age(61);
        const auto network = pc.m.onConnect;
        int posts = 0;
        pc.m.onConnect = [&](const std::string& server, int port, std::string* why) -> std::unique_ptr<legacy::Stream>
        {
            class Deaf : public legacy::Stream
            {
            public:
                Deaf(std::unique_ptr<legacy::Stream> s, int* posts)
                    : m_s(std::move(s)),
                      m_posts(posts)
                {}
                bool write(const char* from, std::size_t n) override
                {
                    m_deaf = Text::contains(std::string(from, n), "POST") && ++*m_posts == 2;
                    return m_s->write(from, n);
                }
                std::ptrdiff_t read(char* to, std::size_t max) override
                {
                    const auto n = m_s->read(to, max);
                    return m_deaf ? -1 : n;
                }
                bool finish() override { return true; }

            private:
                std::unique_ptr<legacy::Stream> m_s;
                int* m_posts;
                bool m_deaf = false;
            };

            auto s = network(server, port, why);
            return s ? std::make_unique<Deaf>(std::move(s), &posts) : nullptr;
        };

        REQUIRE(pc.run() == Cli::Ok);
        pc.m.onConnect = network;
        REQUIRE(pc.run() == Cli::Ok);
        const auto third = b.machine();
        REQUIRE(
            (third.key != second.key && third.standing == Standing::Vouched && pc.state()["member"]["next"].isNull()));
        UPDRAFT_COMPARE(pc.fact("Key of this computer"), KeyFingerprint::of(third.key));
    }

    void aClockThatGoesBackACopyAndTheDoor()
    {
        Bench b;
        OldPc pc(b, "OLDPC", b.code());
        REQUIRE(pc.run() == Cli::Ok);
        pc.m.time -= std::chrono::minutes(3); // and the records say less than the server knows
        Json member = pc.state()["member"];
        Json all = pc.state();
        REQUIRE(Fs::writeFileAtomic(pc.folder + "/state.jsn", all.set("member", member.set("counter", 5)).dump()));
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(pc.fact("Fleet server"), b.url());

        // Two computers from one disk
        OldPc twin(b, "TWIN", {});
        std::filesystem::copy_file(pc.folder + "/state.jsn", twin.folder + "/state.jsn");
        twin.m.name = "OLDPC";

        for (int i = 0; i < 2; ++i)
        {
            twin.run();
            pc.run();
        }

        REQUIRE_MESSAGE((Text::contains(pc.fact("Fleet server"), "another copy") &&
                         Text::contains(twin.fact("Fleet server"), "another copy")),
                        pc.fact("Fleet server"));

        // Let in again, with a new code; an old one is no way back
        const std::string id = b.machines()[0]["machine"].asString();
        REQUIRE(b.post("/admin/machines/" + id + "/access", Json().set("access", "again")).status == 200);
        Json c = *Json::parse(pc.config());
        REQUIRE(Fs::writeFileAtomic(pc.folder + "/config.jsn", c.set("enrol_code", b.code()).dump()));
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(pc.fact("Fleet server"), b.url());
        REQUIRE(b.machine().standing == Standing::Fits);
        REQUIRE(b.post("/admin/machines/" + id + "/access", Json().set("access", "shut")).status == 200);
        REQUIRE(pc.run() == Cli::Ok);
        REQUIRE(Text::contains(pc.fact("Fleet server"), "shut out"));
    }

    void goesBackWithoutItsServer()
    {
        Bench b;
        OldPc pc(b, "OLDPC", b.code());
        REQUIRE(pc.run() == Cli::Ok);
        const auto network = pc.m.onConnect;
        b.set(json(R"({"host_groups":["old"]})"));
        // the settings arrive, and from then on nobody answers
        int reports = 0;
        pc.m.onConnect = [&](const std::string& server, int port, std::string* why) -> std::unique_ptr<legacy::Stream>
        {
            if (pc.state()["settings"].isString() &&
                !Json::parse(pc.state()["settings"].asString()).value_or(Json())["trial"].isNull() && ++reports)
            {
                *why = "gone";
                return nullptr;
            }

            return network(server, port, why);
        };

        pc.run();
        REQUIRE(reports > 0);
        UPDRAFT_COMPARE(pc.fact("Groups"), std::string("old"));

        for (int i = 0; i < SettingsKeeper::kStarts; ++i)
        {
            pc.run();
        }

        UPDRAFT_COMPARE(pc.fact("Groups"), std::string());
        pc.m.onConnect = network;
        REQUIRE(pc.run() == Cli::Ok); // tried once more, now it works
        REQUIRE(pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(pc.fact("Groups"), std::string("old"));
    }

    // It stopped while the code was taken out of the settings.
    void theSettingsSurviveTheCode()
    {
        Bench b;
        OldPc pc(b, "OLDPC", {});
        std::filesystem::rename(pc.folder + "/config.jsn", pc.folder + "/config.new");
        REQUIRE(pc.run() == Cli::Ok);
        REQUIRE(Text::contains(pc.fact("Fleet server"), "needs an enrolment code"));
        REQUIRE(Fs::existsAny(pc.folder + "/config.jsn"));

        FleetServer::Options o; // without a key of its own there is nothing to seal for
        o.http.port = 0;
        o.oldClientsPort = 0;
        std::string why;
        FleetServer none(o);
        REQUIRE((!none.start(&why) && Text::contains(why, "approve-as")));
    }

    // As the agent: a fleet without a policy is new, not broken; one whose policy is gone is.
    void aNewFleetHasPublishedNothing()
    {
        Bench b;
        const std::string policy = b.updates + "/channels.json";
        const std::string aside = b.dir.path() + "/channels.json";
        std::filesystem::rename(policy, aside);
        OldPc pc(b, "pc", b.code());
        UPDRAFT_COMPARE(pc.run(), int(Cli::Ok));
        REQUIRE((pc.error.empty() && pc.view.status.text == "Nothing published yet" &&
                 pc.view.status.tone == legacy::View::Tone::Neutral));
        REQUIRE(Text::contains(pc.output, "published nothing yet"));
        std::filesystem::rename(aside, policy);
        UPDRAFT_COMPARE(pc.run(), int(Cli::Ok));
        REQUIRE(pc.view.status.text != "Nothing published yet");
        std::filesystem::remove(policy);
        UPDRAFT_COMPARE(pc.run(), int(Cli::Failed));
        REQUIRE(Text::contains(pc.error, "does not have that file"));
    }

    void saysItsNameWhenThatIsOn()
    {
        Bench b;
        OldPc pc(b, "pc", b.code());
        pc.m.characters = legacy::Charset::Name::MacRoman;
        pc.m.name = "Ren\x8e's\tMac"; // as Mac OS writes it
        const auto hostname = [&]
        {
            return b.s->call("GET", "/admin/machines", b.admin).body["machines"][0]["hostname"].asString();
        };

        UPDRAFT_COMPARE(pc.run(), int(Cli::Ok));
        UPDRAFT_COMPARE(hostname(), std::string());
        Json own = *Json::parse(pc.config());
        own.set("report", Json(own["report"]).set("identify", true));
        REQUIRE(Fs::writeFileAtomic(pc.folder + "/config.jsn", own.dump()));
        UPDRAFT_COMPARE(pc.run(), int(Cli::Ok));
        UPDRAFT_COMPARE(hostname(), std::string("Ren\u00e9'sMac"));

        // With its name go its details, unless its owner says otherwise.
        const auto computer = [&]
        {
            return b.s->call("GET", "/admin/machines", b.admin).body["machines"][0]["computer"];
        };

        pc.m.computerDetails.model = "Power Macintosh G3";
        pc.m.computerDetails.macs = { "00:05:02:ab:cd:ef" };
        UPDRAFT_COMPARE(pc.run(), int(Cli::Ok));
        UPDRAFT_COMPARE(computer()["model"].asString(), std::string("Power Macintosh G3"));
        UPDRAFT_COMPARE(computer()["macs"][0].asString(), std::string("00:05:02:ab:cd:ef"));
        own.set("report", Json(own["report"]).set("details", false));
        REQUIRE(Fs::writeFileAtomic(pc.folder + "/config.jsn", own.dump()));
        UPDRAFT_COMPARE(pc.run(), int(Cli::Ok));
        REQUIRE(computer().isNull());
    }

    // Its volumes only while that is switched on, with their names in letters everybody has.
    void saysItsVolumesWhenThatIsOn()
    {
        Bench b;
        OldPc pc(b, "pc", b.code());
        pc.m.characters = legacy::Charset::Name::MacRoman;

        pc.m.someVolumes =
        {
            {
                "Ren\x8e",
                true,
                2,
                1.5
            },
            {
                "Archive",
                false,
                1,
                0.25
            }
        };

        const auto machine = [&]
        {
            return b.s
                ->call("GET",
                       "/admin/machines/" +
                           b.s->call("GET", "/admin/machines", b.admin).body["machines"][0]["id"].asString(),
                       b.admin)
                .body;
        };

        UPDRAFT_COMPARE(pc.run(), int(Cli::Ok));
        REQUIRE(machine()["facts"].isObject());
        REQUIRE(machine()["disks"].isNull());
        Json own = *Json::parse(pc.config());
        const auto with = [&](bool on)
        {
            own.set("report", Json(own["report"]).set("disks", on));
            REQUIRE(Fs::writeFileAtomic(pc.folder + "/config.jsn", own.dump()));
            UPDRAFT_COMPARE(pc.run(), int(Cli::Ok));
        };

        with(true);
        const Json told = machine();
        UPDRAFT_COMPARE(told["disks"]["volumes"][0]["shown"].asString(), std::string("Ren\u00e9"));
        UPDRAFT_COMPARE(told["facts"]["volume.archive.used_percent"].asInt(), std::int64_t(25));
        UPDRAFT_COMPARE(told["facts"]["disks.failing"].asString(), std::string("unknown")); // nobody there can say
        with(false);
        REQUIRE(machine()["disks"].isNull());
    }
};

UPDRAFT_CASE(TstOldMembers, joinsReportsAndTakesSettings)
UPDRAFT_CASE(TstOldMembers, aNewFleetHasPublishedNothing)
UPDRAFT_CASE(TstOldMembers, saysItsNameWhenThatIsOn)
UPDRAFT_CASE(TstOldMembers, saysItsVolumesWhenThatIsOn)
UPDRAFT_CASE(TstOldMembers, tellsHowAnInstallEnded)
UPDRAFT_CASE(TstOldMembers, whatTheFleetAssigns)
UPDRAFT_CASE(TstOldMembers, aRequestIsAnswered)
UPDRAFT_CASE(TstOldMembers, helpsWhoeverSitsThere)
UPDRAFT_CASE(TstOldMembers, aRealWindows95)
UPDRAFT_CASE(TstOldMembers, aRealMacOs9)
UPDRAFT_CASE(TstOldMembers, theListenerLearnsNothing)
UPDRAFT_CASE(TstOldMembers, talksOnlyToTheFleetsServer)
UPDRAFT_CASE(TstOldMembers, renewsItsKeyWithoutRandomNumbers)
UPDRAFT_CASE(TstOldMembers, aClockThatGoesBackACopyAndTheDoor)
UPDRAFT_CASE(TstOldMembers, goesBackWithoutItsServer)
UPDRAFT_CASE(TstOldMembers, theSettingsSurviveTheCode)
UPDRAFT_CASE(TstOldMembers, keepsItsSystemAsTheFleetSays)
