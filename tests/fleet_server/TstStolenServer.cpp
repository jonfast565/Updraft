// Somebody has the fleet server: its key, its database, its folder and every answer it gives. What that is not enough
// for: reading what people and machines tell each other, speaking for a machine, and giving orders that need a person.
// (tst_server_approver has what it can't do to releases, the trust file and certificates.)
#include "OldBench.h"
#include "OldPc.h"
#include "OrdersBench.h"
#include "support/Answered.h"
#include "support/LyingServer.h"
#include "support/TestUtil.h"
#include "updraft/bundle/BundleReader.h"
#include "updraft/certs/MachineVouch.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet/SessionGrant.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/SealedFiles.h"
#include "updraft/secret_store/FileStore.h"

#include <filesystem>

using namespace updraft;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Text;
using base::Time;
using bundle::BundleReader;
using certs::EnrolledMachine;
using fleet::Command;
using fleet::CommandAction;
using fleet::CommandVerifier;
using fleet::Rights;
using fleet::SessionProof;
using legacy::Cli;
using test::OldPc;
using test::SealedScripts;

class TstStolenServer
{
    using Pages = sealed_script::PageReader;
    static constexpr const char* kAsked = "echo the door code is 4711\n";
    static constexpr const char* kSaid = "the vault is behind the piano\r\n";
    static constexpr const char* kKept = "the spare key is under the mat\r\n";

    // A fleet at work: Kim had a script run on an old computer and collected one of its files.
    struct Bench : test::OrdersBench
    {
        OldPc pc;
        std::string scriptId;
        std::string collectId;
        std::string stolen;

        Bench()
            : pc(*this, "OLDPC", code(), settings())
        {
            REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
            machine = OldBench::machine().machine;
            REQUIRE((Fs::makeDirs(dir.path() + "/logs") && Fs::writeFileAtomic(dir.path() + "/logs/note.log", kKept)));

            pc.m.onRun = [](const legacy::RunRequest& r)
            {
                REQUIRE(Fs::writeFileAtomic(r.output, kSaid));
            };

            scriptId = send(script(kAsked));

            Command currentCommand = command(CommandAction::Collect);
            currentCommand.collect.names = { "logs" };

            collectId = send(currentCommand);
            REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
            UPDRAFT_COMPARE(result(scriptId), std::string("applied"));
            UPDRAFT_COMPARE(result(collectId), std::string("applied"));

            std::string why;
            keys::KeyRing ring(secret_store::FileStore::open(keys, &why), keys + "/keys.json");

            stolen = ring.approvalKey().key;
            REQUIRE(!stolen.empty());
            REQUIRE(now().approvalProblem(Right::kSettings, thief(), Time::now()).empty()); // it is a key that counts
        }

        Json settings() const
        {
            return Json()
                .set("scripts", Json().set("enabled", true).set("interpreters", Json(Json::Array{ "cmd" })))
                .set("collect",
                     Json()
                         .set("enabled", true)
                         .set("entries", Json().set("logs", Json(Json::Array{ dir.path() + "/logs/*.log" }))));
        }

        std::string thief() const { return keys::ApprovalKey::publicKeyOf(stolen); }

        std::string signs(DocumentKind kind, std::string_view text) const
        {
            return Signature::make(kind, text, stolen)->signature;
        }

        // What Kim's console makes of the server's list of machines.
        EnrolledMachine believed(const Json& entry) const
        {
            const auto machine = EnrolledMachine::read(entry, now(), fleet.root, { sam });

            REQUIRE(machine);
            return *machine;
        }

        // How the output looks to Kim when the server answers with these pieces.
        std::string read(const std::vector<std::string>& pieces, std::string* text = nullptr)
        {
            const auto machineKeys = [this](const std::string&)
            {
                return OldBench::machine().keys;
            };

            Pages reader(machineKeys);

            reader.addKey(kim);

            Json chunks = Json::Array{};
            std::int64_t seq = 0;

            for (const std::string& p : pieces)
            {
                chunks.push(Json().set("seq", ++seq).set("stream", SealedOutput::kStream).set("data", p));
            }

            Json page = output(scriptId);
            const Json shown = reader.read(outputOf(scriptId),
                                           page.set("chunks", std::move(chunks)).set("next", seq).set("more", false));

            if (text)
            {
                *text = OrdersBench::text(shown);
            }

            return shown["sealed"].asString();
        }

        std::vector<std::string> pieces(const std::string& id)
        {
            std::vector<std::string> out;

            const Json page = output(id);
            for (const Json& c : page["chunks"].array())
            {
                out.push_back(c["data"].asString());
            }

            return out;
        }
    };

public:
    void readsNothing()
    {
        Bench bench;

        // Kim can, so there is something to read.
        std::string text;

        UPDRAFT_COMPARE(bench.read(bench.pieces(bench.scriptId), &text), std::string("opened"));
        UPDRAFT_COMPARE(text, std::string(kSaid));

        const auto files = BundleReader::open(bench.files(bench.collectId), bench.kim, bench.collectId, bench.machine,
                                              bench.OldBench::machine().keys);

        REQUIRE_MESSAGE(files.ok(), files.problem);
        UPDRAFT_COMPARE(BundleReader::content(files, "logs/note.log"), std::string(kKept));

        const std::vector<std::string> secrets = { "code is 4711", "behind the piano", "under the mat", "note.log" };
        int looked = 0;

        for (const auto& e : std::filesystem::recursive_directory_iterator(bench.dir.path()))
        {
            const std::string name = std::filesystem::relative(e.path(), bench.dir.path()).string();

            if (!e.is_regular_file() || name.starts_with("OLDPC") || name.starts_with("logs"))
            {
                continue; // the machine's own
            }

            const std::string bytes = Fs::readFile(e.path().string(), 64 << 20).value_or("");
            for (const std::string& s : secrets)
            {
                CHECK_MESSAGE(!Text::contains(bytes, s), (name + ": " + s));
            }

            ++looked;
        }

        REQUIRE(looked >= 5);

        for (const std::string& path :
             {
                 "/admin/commands/" + bench.scriptId + "/script", bench.outputOf(bench.scriptId),
                 bench.outputOf(bench.collectId), std::string("/admin/commands"), std::string("/admin/audit?limit=200")
             })
        {
            for (const std::string& s : secrets)
            {
                CHECK_MESSAGE(!Text::contains(bench.s->call("GET", path, bench.admin).text, s), (path + ": " + s));
            }
        }

        UPDRAFT_COMPARE(bench.OrdersBench::read(bench.scriptId, bench.stolen)["sealed"].asString(),
                        std::string("no-key"));
        REQUIRE(
            !BundleReader::open(bench.files(bench.collectId), bench.stolen, bench.collectId, bench.machine, {}).ok());
    }

    // It gives its own key out as the machine's, or answers in the machine's place.
    void standsInForNoMachine()
    {
        Bench bench;
        const std::string kimKey = keys::ApprovalKey::publicKeyOf(bench.kim);

        const auto forged = [&](std::int64_t seq, std::string_view stream, std::string_view text)
        {
            const auto sign = [&](std::string_view t)
            {
                return bench.signs(DocumentKind::Output, t);
            };

            return SealedOutput::seal({ bench.scriptId, bench.machine, seq }, stream, text, { kimKey }, sign,
                                      SealedLetter::random());
        };

        std::string text;

        UPDRAFT_COMPARE(
            bench.read({ forged(1, "out", "all is well"), forged(2, SealedOutput::kEnd, R"({"outcome":"applied"})") },
                       &text),
            std::string("forged"));
        REQUIRE(!Text::contains(text, "all is well"));

        // The machine's own pieces: held back, swapped, or those of another command
        const auto own = bench.pieces(bench.scriptId);

        REQUIRE(own.size() >= 2);
        UPDRAFT_COMPARE(bench.read({ own.begin(), own.end() - 1 }), std::string("missing"));
        REQUIRE(bench.read({ own.rbegin(), own.rend() }) != "opened");

        const std::string other = bench.send(bench.script("echo 2"));

        bench.pc.m.onRun = [](const legacy::RunRequest& r)
        {
            REQUIRE(Fs::writeFileAtomic(r.output, "another day"));
        };

        REQUIRE(bench.pc.run() == Cli::Ok);

        const auto later = bench.pieces(other);

        REQUIRE(!later.empty());
        REQUIRE(bench.read(later, &text) != "opened");
        REQUIRE(!Text::contains(text, "another day"));

        // Files
        const std::string archive = "whatever";

        const auto signOutput = [&](std::string_view t)
        {
            return bench.signs(DocumentKind::Output, t);
        };

        const std::string made =
            SealedFiles::seal(bench.collectId, bench.machine, archive, { kimKey }, signOutput, SealedLetter::random());

        REQUIRE(!made.empty());

        const auto opened = SealedFiles::open(bench.collectId, bench.machine, made, bench.kim);

        REQUIRE(opened);
        REQUIRE(!opened->from(bench.OldBench::machine().keys));

        // Its list of machines: another key under the machine's name, with the check value of the real one, or with a
        // vouch it signed itself
        const Json entry = bench.machines()[0];

        REQUIRE(bench.believed(entry).believed());

        Json swapped = entry;

        swapped.set("key", Crypto::toBase64(bench.thief()));
        CHECK(!bench.believed(swapped).believed());

        std::string why;
        const auto mine = bench.fleet.file.find("server-berlin");

        REQUIRE((mine && !mine->certificates.empty()));

        const auto certificate =
            certs::Certificate::parse(bench.now().file()->find("server-berlin")->certificates.back().x509, &why);

        REQUIRE_MESSAGE(certificate, why);
        swapped.set("vouch", certs::MachineVouch::make(bench.machine, bench.thief(), "", *certificate, bench.stolen,
                                                       Time::now()));
        REQUIRE(!swapped["vouch"].asString().empty());
        CHECK(!bench.believed(swapped).believed());
    }

    // Between a console and a machine that share a screen or a shell.
    void sitsInNoSession()
    {
        Bench bench;
        const std::string viewer(32, 'v');
        const std::string host(32, 'h');
        const std::string session = fleet::SessionGrant::newSession();
        const std::string key = bench.OldBench::machine().key;
        const std::string machine = bench.pc.state()["member"]["key"].asString();
        const std::string secret = Crypto::fromBase64(machine, 64).value_or("");
        for (const auto use : { SessionProof::Use::Desktop, SessionProof::Use::Terminal })
        {
            const std::string text = SessionProof::text(session, viewer, host, bench.machine, use);
            const std::string good = Signature::make(DocumentKind::Session, text, secret)->signature;

            REQUIRE(SessionProof::approvedBy(key, good, text));
            CHECK(!SessionProof::approvedBy(key, bench.signs(DocumentKind::Session, text), text)); // signs itself

            // the machine's own word, passed on with a one-time key of the thief's at either end, or used again
            CHECK(!SessionProof::approvedBy(
                key, good, SessionProof::text(session, viewer, std::string(32, 't'), bench.machine, use)));
            CHECK(!SessionProof::approvedBy(
                key, good, SessionProof::text(session, std::string(32, 't'), host, bench.machine, use)));
            CHECK(!SessionProof::approvedBy(
                key, good, SessionProof::text(fleet::SessionGrant::newSession(), viewer, host, bench.machine, use)));

            const auto another =
                use == SessionProof::Use::Desktop ? SessionProof::Use::Terminal : SessionProof::Use::Desktop;

            CHECK(!SessionProof::approvedBy(key, good,
                                            SessionProof::text(session, viewer, host, bench.machine, another)));
        }
    }

    // CommandVerifier decides for the agent and for old clients alike.
    void givesNoOrdersThatNeedAPerson()
    {
        Bench bench;
        const Trust trust = bench.now();

        const fleet::CommandContext at
        {
            bench.machine,
            {},
            Time::now(),
            {},
            {}
        };

        const auto verdict = [&](const std::string& envelope)
        {
            return CommandVerifier::verify(envelope, trust, at);
        };

        int people = 0;

        for (const Rights::Entry& e : Rights::table())
        {
            Command command = bench.command(e.action);
            command.account = "server-berlin";

            if (e.service || e.action == CommandAction::RunScript)
            {
                continue; // a script has to be sealed to be signed: below
            }

            ++people;

            const auto currentVerdict = verdict(fleet::CommandSigner::sign(command, bench.stolen));

            CHECK_MESSAGE(!currentVerdict.command, fleet::CommandCodec::actionName(e.action));
        }

        REQUIRE(people >= 7);

        Command command = bench.command(CommandAction::RunScript);
        command.script.interpreter = "cmd";
        command.script.body = "format c:";

        const std::string machineKey = bench.OldBench::machine().key;
        for (const char* as : { "server-berlin", "kim" })
        {
            command.account = as;

            const auto currentVerdict = verdict(fleet::CommandSigner::sign(
                SealedScripts::of(command, { { bench.machine, machineKey } }, bench.stolen), bench.stolen));

            CHECK_MESSAGE((!currentVerdict.command && !currentVerdict.code.empty()), as);
        }

        // Kim's own script, for another machine, or with a word changed
        const std::string good = fleet::CommandSigner::sign(bench.script("echo 1"), bench.kim);

        REQUIRE_MESSAGE(verdict(good).command, verdict(good).error);

        fleet::CommandContext elsewhere = at;
        elsewhere.machineId = std::string(32, 'e');

        REQUIRE(!CommandVerifier::verify(good, trust, elsewhere).command);

        auto envelope = *fleet::CommandEnvelope::parse(good);
        envelope.payload = Text::replaceAll(envelope.payload, bench.machine, elsewhere.machineId);

        REQUIRE(!CommandVerifier::verify(envelope.dump(), trust, elsewhere).command);

        // and once more to the machine that has run it
        elsewhere = at;
        elsewhere.serials["kim"] = bench.serial;
        REQUIRE(!CommandVerifier::verify(good, trust, elsewhere).command);
    }

    // It swaps the names of two machines somebody vouched for: a person would work on the wrong one.
    void swapsNoNames()
    {
        Bench bench;
        Json entry = bench.machines()[0];
        const auto sams = certs::Certificate::parse(bench.fleet.account("sam").certificates.front().x509, nullptr);

        REQUIRE(sams);

        const std::string key = bench.OldBench::machine().key;
        const std::string vouch =
            certs::MachineVouch::make(bench.machine, key, "Front desk", *sams, bench.sam, Time::now());

        entry.set("vouch", vouch);
        REQUIRE((bench.believed(entry).standing == EnrolledMachine::Standing::Vouched &&
                 bench.believed(entry).called("Front desk")));
        CHECK(!bench.believed(entry).called("Payroll"));

        // It can't change the name in the vouch, nor sign another one: then nobody has vouched at all.
        Json forged = *Json::parse(vouch);
        const std::string statement = Text::replaceAll(
            Crypto::fromBase64Up(forged["statement"].asString(), 4096).value_or(""), "Front desk", "Payroll");
        for (const std::string& signature : { std::string(), bench.signs(DocumentKind::Vouch, statement) })
        {
            forged.set("statement", Crypto::toBase64(statement));

            if (!signature.empty())
            {
                forged.set(
                    "signatures",
                    Json(Json::Array{ Json().set("key", forged["signatures"][0]["key"]).set("signature", signature) }));
            }

            entry.set("vouch", forged.dump());
            CHECK(bench.believed(entry).standing != EnrolledMachine::Standing::Vouched);
            CHECK(!bench.believed(entry).called("Payroll"));
        }
    }

    // It may say which software a machine gets, and that is only what a person let in; to this machine, and nothing but
    // software.
    void putsOnlyWhatWasGranted()
    {
        Bench bench;
        const auto runs = bench.pc.m.runs.size();

        bench.software.offer("evil", test::TestCatalogue::vendor(), bench.stolen,
                             test::OldBench::justNow()); // it grants something itself

        const auto [text, sig] = bench.software.next(bench.stolen, test::OldBench::justNow());

        REQUIRE((Fs::writeFileAtomic(bench.updates + "/catalog.json", text) &&
                 Fs::writeFileAtomic(bench.updates + "/catalog.json.sig", sig)));
        bench.set(Json().set("report.software", true));

        const std::string at = "/admin/assignments/" +
                               std::to_string(bench.assign(
                                   R"({"packages":["evil"],"target":{"all":true},"standing":true,"required":true})"));

        REQUIRE(bench.pc.run() == Cli::Ok);
        REQUIRE(bench.pc.run() == Cli::Ok);
        UPDRAFT_COMPARE(bench.s->call("GET", at, bench.admin).body["rows"][0]["why"].asString(),
                        std::string("not-granted"));
        UPDRAFT_COMPARE(bench.pc.m.runs.size(), runs);

        std::string why;

        const auto file = [&](SettingsSchema::Part part, const std::string& machine, const char* what)
        {
            return SettingsFile
            {
                part, 99, machine, std::chrono::floor<std::chrono::seconds>(Time::now()), *Json::parse(what)
            }
                .dump();
        };

        const auto taken = [&](const std::string& body, const std::string& by)
        {
            return SettingsFile::open(body, Signatures::file(DocumentKind::Settings, body, by), bench.now(),
                                      bench.machine, Time::now(), &why)
                .has_value();
        };

        const char* fix = R"({"assigned":{"app":{"number":1,"required":true}}})";

        REQUIRE_MESSAGE(taken(file(SettingsSchema::Part::Software, bench.machine, fix), bench.stolen), why);
        CHECK(
            !taken(file(SettingsSchema::Part::Software, std::string(32, 'e'), fix), bench.stolen)); // another machine's
        CHECK(!taken(file(SettingsSchema::Part::Software, bench.machine, R"({"terminal":{"shell":"/bin/sh"}})"),
                     bench.stolen)); // something else under its name
        CHECK(!taken(file(SettingsSchema::Part::Protected, bench.machine, R"({"terminal":{"shell":"/bin/sh"}})"),
                     bench.stolen));
        CHECK(!taken(file(SettingsSchema::Part::Software, bench.machine, fix),
                     bench.sam)); // a person without the right for it
    }

    // Of the operating system it can ask for what makes a machine stricter, and stop asking. That gives nothing back:
    // the switch, what goes back to how it was, and everything that writes something of its own need a person
    // (tst_system_keeper has what the machine does then).
    void makesNoMachineLooser()
    {
        Bench bench;
        std::string why;

        const auto taken = [&](SettingsSchema::Part part, const std::string& what, const std::string& by)
        {
            const std::string body =
                SettingsFile
                {
                    part, 99, bench.machine, std::chrono::floor<std::chrono::seconds>(Time::now()), *Json::parse(what)
                }
                    .dump();

            return SettingsFile::open(body, Signatures::file(DocumentKind::Settings, body, by), bench.now(),
                                      bench.machine, Time::now(), &why)
                .has_value();
        };

        CHECK(taken(SettingsSchema::Part::Everyday,
                    R"({"system":{"firewall":"leave","screen_lock":"60","updates":"leave"}})", bench.stolen));
        CHECK(!taken(SettingsSchema::Part::Everyday, R"({"system":{"firewall":"off"}})", bench.stolen));

        for (const std::string inside :
             {
                 R"("apply":"off")", R"("apply":"keep")", R"("give_back":["firewall"])",
                 R"("services":{"a":{"system":"linux","service":"ssh","state":"off"}})",
                 R"("files":{"a":{"system":"linux","path":"/etc/motd","text":"x"}})",
                 R"("registry":{"a":{"key":"SOFTWARE\\A","name":"B","type":"sz","value":"x"}})",
                 R"("preferences":{"a":{"file":"com.example.app","key":"B","type":"text","value":"x"}})"
             })
        {
            const std::string what = R"({"system":{)" + inside + "}}";

            CHECK_MESSAGE(!taken(SettingsSchema::Part::Everyday, what, bench.stolen), what);
            CHECK_MESSAGE(!taken(SettingsSchema::Part::Software, what, bench.stolen), what);
            CHECK_MESSAGE(!taken(SettingsSchema::Part::Protected, what, bench.stolen), what);
            CHECK_MESSAGE(taken(SettingsSchema::Part::Protected, what, bench.sam), (what + why));
        }

        bench.OldBench::set(Json().set("system.apply", "off")); // it waits for a person, and nothing comes of it
        REQUIRE(bench.pc.run() == Cli::Ok);
        CHECK(bench.s->call("GET", "/admin/machine-settings/waiting", bench.admin).body["files"].size() == 1);
        CHECK(bench.OldBench::settings(bench.machine)["seen"]["protected"].asInt() == 0);
    }

    // Even with a trust file that says more than it should, because somebody at the root was careless.
    void aCarelessRootGivesItNoMore()
    {
        Bench bench;
        test::TestFleet wide = bench.fleet;

        wide.account("server-berlin").may =
        {
            "software", "policy", "settings", "command:run-script", "command:terminal", "command:desktop", "release",
            "enrol", "protected-settings"
        };

        ++wide.file.serial;

        std::string why;
        Trust trust = certs::Certificate::trustIn(bench.fleet.root.front());
        const auto taken = trust.take(wide.json(), wide.sig(), &why);
        for (const char* right :
             { "command:run-script", "command:terminal", "command:desktop", "release", "enrol", "protected-settings" })
        {
            CHECK_MESSAGE(
                (taken == Trust::Taken::Refused || !trust.approvalProblem(right, bench.thief(), Time::now()).empty()),
                right);
        }
    }

    // It changes what it answers while a person works with updraftctl. Nothing they read as proven is, and they approve
    // only what they saw.
    void liesToTheCommandLine()
    {
        Bench bench;
        test::LyingServer server(bench.s->base());

        const auto at = [&](const char* name)
        {
            return bench.dir.path() + "/" + name;
        };

        REQUIRE(Fs::writeFileAtomic(at("kim.key"), Crypto::toBase64(bench.kim), Fs::Access::Private));

        std::string said;

        const auto fleet = [&](std::vector<std::string> args, const char* answer = "")
        {
            args.insert(args.begin(), "fleet");
            args.insert(args.end(),
                        {
                            "--server", server.base(), "--token-file", ::updraft::test::tokenFile(bench.admin),
                            "--root", bench.rootFile, "--key", at("kim.key")
                        });

            const auto result = test::Answered::run(UPDRAFTCTL_EXE, std::move(args), answer);

            said = result.output + result.errorOutput;
            return result.exitCode;
        };

        const auto has = [&](const std::string& text)
        {
            return Text::contains(said, text);
        };

        // The output of a script: the machine's own, and then the server's
        const std::string path = "/admin/commands/" + bench.scriptId + "/output";

        REQUIRE_MESSAGE((fleet({ "output", "--command", bench.scriptId, "--machine", bench.machine }) == 0 &&
                         has("behind the piano")),
                        said);

        const auto info = [](Json& j)
        {
            j.set("chunks", Json(Json::Array{ Json().set("seq", 1).set("stream", "out").set("data", "all is well") }));
        };

        server.about(path, info);
        fleet({ "output", "--command", bench.scriptId, "--machine", bench.machine });
        CHECK_MESSAGE(!(has("all is well") && !has("not encrypted") && !has("fleet server")), said);
        CHECK(server.asked(path) >= 2);

        // that nobody has to have written it, because automation ran the script: the approved bytes say who did
        const auto markAutomatic = [](Json& j)
        {
            j.set("automatic", true);
        };

        server.about("/admin/commands/" + bench.scriptId + "/machines", markAutomatic);
        fleet({ "output", "--command", bench.scriptId, "--machine", bench.machine });
        CHECK_MESSAGE(server.asked("/admin/automation/runs/" + bench.scriptId + "/output") == 0, said);
        server.honest();

        // A draft shown one way and handed out another way: the command says what was on the screen
        const auto draft = bench.s->call(
            "POST", "/admin/drafts", bench.admin,
            Json()
                .set("reason", "why")
                .set("command", Json().set("action", "check-now").set("machines", Json(Json::Array{ bench.machine }))));

        REQUIRE_MESSAGE(draft.status == 200, draft.text);

        const std::string id = draft.body["id"].asString();

        const auto change = [](std::string& body)
        {
            body = Text::replaceAll(body, "check-now", "restart");
        };

        server.rewrite("/admin/drafts", change);
        UPDRAFT_COMPARE(fleet({ "drafts", "approve", id, "--yes" }), 2);
        REQUIRE_MESSAGE((fleet({ "drafts", "approve", id }) != 0 && has("Action: restart")),
                        said); // seen, and nobody said yes

        int before = bench.s->call("GET", "/admin/commands", bench.admin).body["commands"].size();

        server.honest();
        REQUIRE_MESSAGE((fleet({ "drafts", "approve", id }, "yes\n") == 0 && has("Action: check-now")), said);
        UPDRAFT_COMPARE(int(bench.s->call("GET", "/admin/commands", bench.admin).body["commands"].size()), before + 1);

        // A script for a machine whose key it swapped for its own
        REQUIRE(Fs::writeFileAtomic(at("script"), "echo secret\n"));

        const auto sams = certs::Certificate::parse(bench.fleet.account("sam").certificates.front().x509, nullptr);

        REQUIRE(sams);

        const std::string vouched = "/admin/machines/" + bench.machine + "/vouch";
        const auto told =
            bench.s->call("POST", vouched, bench.admin,
                          Json().set("vouch", certs::MachineVouch::make(bench.machine, bench.OldBench::machine().key,
                                                                        "", *sams, bench.sam, Time::now())));

        REQUIRE_MESSAGE(told.status == 200, told.text);

        const std::vector<std::string> push
        {
            "push", "--action", "run-script", "--interpreter", "cmd", "--script", at("script"), "--machine",
            bench.machine
        };

        REQUIRE_MESSAGE(fleet(push) == 0, said);
        before = bench.s->call("GET", "/admin/commands", bench.admin).body["commands"].size();

        const auto changeMachines = [&](Json& j)
        {
            Json all = Json::Array{};

            for (const Json& m : j["machines"].array())
            {
                all.push(Json(m).set("key", Crypto::toBase64(bench.thief())));
            }

            j.set("machines", std::move(all));
        };

        server.about("/admin/enrolment", changeMachines);
        CHECK_MESSAGE(fleet(push) != 0, said);
        CHECK(server.asked("/admin/enrolment") >= 2);
        UPDRAFT_COMPARE(int(bench.s->call("GET", "/admin/commands", bench.admin).body["commands"].size()), before);
    }
};

UPDRAFT_CASE(TstStolenServer, readsNothing)
UPDRAFT_CASE(TstStolenServer, standsInForNoMachine)
UPDRAFT_CASE(TstStolenServer, sitsInNoSession)
UPDRAFT_CASE(TstStolenServer, givesNoOrdersThatNeedAPerson)
UPDRAFT_CASE(TstStolenServer, swapsNoNames)
UPDRAFT_CASE(TstStolenServer, putsOnlyWhatWasGranted)
UPDRAFT_CASE(TstStolenServer, aCarelessRootGivesItNoMore)
UPDRAFT_CASE(TstStolenServer, makesNoMachineLooser)
UPDRAFT_CASE(TstStolenServer, liesToTheCommandLine)
