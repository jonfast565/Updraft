// Settings from the fleet: which machine gets which, who has to sign, and what a real agent does with them.
#include "ApprovalBench.h"
#include "support/Answered.h"
#include "support/Process.h"
#include "support/TestUtil.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/base/Process.h"
#include "updraft/model/SettingsFile.h"
#include "updraft/model/SettingsKeeper.h"

using namespace updraft;
using accounts::Role;
using agent::CentralSettings;
using base::Fs;
using base::Json;
using base::Text;
using base::Time;
using test::AccountsServer;
using Part = SettingsSchema::Part;

class TstMachineSettings
{
    static inline const std::string kBerlin = std::string(32, '1');
    static inline const std::string kKiosk = std::string(32, '2');

    struct Bench : test::ApprovalBench
    {
        explicit Bench(bool serverApproves = true)
        {
            if (serverApproves)
            {
                admit();
            }
        }

        AccountsServer::Answer set(const std::string& scope, const std::string& name, const Json& what,
                                   const std::string& who = {})
        {
            return s->call("PUT", "/admin/machine-settings", who.empty() ? admin : who,
                           Json().set("scope", scope).set("name", name).set("set", what));
        }

        void ok(const std::string& scope, const std::string& name, const Json& what)
        {
            const auto a = set(scope, name, what);

            REQUIRE_MESSAGE(a.status == 200, a.text);
        }

        Json report(const std::string& machine, const std::vector<std::string>& groups = {},
                    const Json& seen = Json::Object{})
        {
            Json array = Json::Array{};

            for (const std::string& one : groups)
            {
                array.push(one);
            }

            return test::TestMachines::report(s->server(), machine,
                                              Json()
                                                  .set("reports", Json::Array{})
                                                  .set("machine", machine)
                                                  .set("host_groups", array)
                                                  .set("settings_seen", seen))["settings"];
        }

        SettingsFile opened(const Json& one, const std::string& machine) const
        {
            std::string why;
            const auto currentOpened = SettingsFile::open(one["file"].asString(), one["signature"].asString(), now(),
                                                          machine, Time::now(), &why);

            REQUIRE_MESSAGE(currentOpened, why);
            return *currentOpened;
        }

        Json about(const std::string& machine)
        {
            return s->call("GET", "/admin/machine-settings/machines/" + machine, admin).body;
        }

        Json waiting() { return s->call("GET", "/admin/machine-settings/waiting", admin).body["files"]; }
    };

    static Json json(const char* text) { return *Json::parse(text); }

    // A machine whose key somebody has, and who writes its requests by hand.
    struct Stolen
    {
        Bench& b;
        std::string id;
        base::Crypto::KeyPair key = base::Crypto::generateKeyPair();
        std::string realm;
        std::int64_t counter = 1;

        Stolen(Bench& bench, std::string machine)
            : b(bench),
              id(std::move(machine))
        {
            const EnrolCode code = *EnrolCode::from(base::Crypto::randomBytes(EnrolCode::kHalf),
                                                    base::Crypto::generateKeyPair().secretKey);

            REQUIRE(
                b.post("/admin/enrolment/codes", Json()
                                                     .set("hash", code.hash())
                                                     .set("uses", 1)
                                                     .set("until", Time::toIso(Time::now() + std::chrono::hours(1))))
                    .status == 200);

            const auto answer = b.s->call("POST", "/v1/enrol", "none",
                                          Json()
                                              .set("code", base::Crypto::toBase64(code.open()))
                                              .set("statement", MachineKey::make(id, key.secretKey))
                                              .set("check", EnrolCode::check(code.secret(), id, key.publicKey)));

            REQUIRE_MESSAGE(answer.status == 200, answer.text);
            realm = answer.body["realm"].asString();
        }

        Json report(const std::string& as)
        {
            io::HttpRequest request;
            request.method = "POST";
            request.url = b.s->base() + "/v1/report";
            request.body =
                Json().set("machine", as).set("reports", Json::Array{}).set("settings_seen", Json::Object{}).dump();
            MachineProof proof;
            proof.machine = id;
            proof.run = "00000000000000c1";
            proof.counter = ++counter;

            request.setHeader("Content-Type", "application/json");
            request.setHeader("Authorization",
                              proof.header({ "POST", "/v1/report", request.body }, realm, key.secretKey));

            const auto result = test::Fetch::run(std::move(request));

            REQUIRE_MESSAGE(result.status == 200, result.body);
            return Json::parse(result.body).value_or(Json());
        }
    };

    // The real agent, as a service would run it.
    struct Agent
    {
        test::Process p;
        std::string dir;
        std::string config;

        Agent(Bench& b, const std::string& name, Json more = Json::Object{}, const Json& live = true)
            : dir(b.dir.path() + "/" + name),
              config(dir + "/agent.json")
        {
            REQUIRE(dir.size() < 100);
            test::TestMachines::letIn(b.s->server(), dir);
            more.set("scope", "user")
                .set("source", Json().set("kind", "https").set("url", "file:///nowhere/"))
                .set("products", Json::Array{})
                .set("state_dir", dir)
                .set("root_certificate", base::Crypto::toBase64(b.fleet.root.front().der()))
                .set("machine_id", name)
                .set("ipc_name", dir + "/s")
                .set("report", Json().set("url", b.s->base() + "/v1/report").set("commands", true).set("live", live));
            REQUIRE(Fs::writeFileAtomic(config, more.dump(), Fs::Access::Private));
        }

        void run()
        {
            p.setProcessChannelMode(test::Process::MergedChannels);
            p.start(UPDRAFTD_EXE, { "--config", config });
            REQUIRE(p.waitForStarted());
        }

        Json kept() const
        {
            return Json::parse(Fs::readFile(dir + "/settings.json", 1 << 20).value_or("")).value_or(Json());
        }
    };

    static bool until(const std::function<bool()>& f, int seconds = 30)
    {
        for (int i = 0; i < seconds * 20; ++i)
        {
            if (f())
            {
                return true;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }

        return false;
    }

    // The machine's id, once it has told the server what it runs with.
    static std::string onlyMachine(Bench& b)
    {
        std::string id;

        const auto hasMachines = [&]
        {
            const Json all = b.s->call("GET", "/admin/enrolment", b.admin).body["machines"];
            if (all.size() > 0)
            {
                id = all[0]["machine"].asString();
            }

            return !id.empty() && b.about(id)["seen"].isObject();
        };

        until(hasMachines);
        return id;
    }

public:
    void theLaterLayerWins()
    {
        Bench bench;

        REQUIRE(bench.report(kBerlin).isNull()); // nobody decided anything
        bench.ok("fleet", "", json(R"({"scripts.enabled":true,"check_interval_minutes":60})"));
        bench.ok("group", "kiosks", json(R"({"scripts.enabled":false,"desktop.enabled":true})"));
        bench.ok("group", "berlin", json(R"({"scripts.enabled":true})"));
        bench.ok("machine", kKiosk, json(R"({"check_interval_minutes":5})"));

        UPDRAFT_COMPARE(bench.opened(bench.report(kBerlin)[0], kBerlin).settings.dump(),
                        std::string(R"({"check_interval_minutes":60,"scripts":{"enabled":true}})"));

        const auto kiosk = [&]
        {
            return bench.opened(bench.report(kKiosk, { "berlin", "kiosks" })[0], kKiosk);
        };

        const SettingsFile first = kiosk();

        UPDRAFT_COMPARE(
            first.settings.dump(),
            std::string(R"({"check_interval_minutes":5,"desktop":{"enabled":true},"scripts":{"enabled":true}})"));
        UPDRAFT_COMPARE(kiosk().serial, first.serial); // the same thing is signed once
        UPDRAFT_COMPARE(
            bench.s->call("PUT", "/admin/machine-settings", bench.admin, json(R"({"order":["berlin","kiosks"]})"))
                .status,
            200);
        REQUIRE(!kiosk().settings["scripts"]["enabled"].asBool());
        REQUIRE(kiosk().serial > first.serial);

        const Json seen = Json().set("everyday", kiosk().serial).set("protected", 0);

        REQUIRE(bench.report(kKiosk, { "berlin", "kiosks" }, seen).isNull()); // it has them
        UPDRAFT_COMPARE(bench.about(kKiosk)["settings"]["scripts.enabled"]["from"].asString(),
                        std::string("group kiosks"));
        REQUIRE(bench.about(kKiosk)["files"]["everyday"]["current"].asBool());

        // a machine that is further than this server, whose database was set back
        const Json ahead = Json().set("everyday", kiosk().serial + 5).set("protected", 0);

        bench.report(kKiosk, { "berlin", "kiosks" }, ahead);

        // taking a setting back gives the machine's own file its say again
        bench.ok("machine", kKiosk, json(R"({"check_interval_minutes":null})"));
        UPDRAFT_COMPARE(kiosk().settings["check_interval_minutes"].asInt(), std::int64_t(60));

        for (const char* layer : { "kiosks", "berlin" })
        {
            bench.ok("group", layer, json(R"({"scripts.enabled":null,"desktop.enabled":null})"));
        }

        bench.ok("fleet", "", json(R"({"scripts.enabled":null,"check_interval_minutes":null})"));
        UPDRAFT_COMPARE(kiosk().settings.dump(), std::string("{}"));
        UPDRAFT_COMPARE(bench.s->call("GET", "/admin/machine-settings", bench.admin).body["layers"].size(),
                        std::size_t(0));
    }

    void whoMaySetWhat()
    {
        Bench bench;

        bench.s->add("olga", Role::Operator);
        bench.s->add("arne", Role::Admin);

        const std::string op = bench.s->token("olga");
        const std::string plain = bench.s->token("arne");

        bench.s->enrol(op);

        const Json on = json(R"({"scripts.enabled":true})");

        for (const std::string& who : { op, std::string("shared") })
        {
            UPDRAFT_COMPARE(bench.set("fleet", "", on, who).status, 403);
        }

        REQUIRE(bench.report(kBerlin).isNull());

        for (const char* bad :
        {
            R"({"scripts.enabled":"yes"})", R"({"root_certificate":"x"})", R"({"locks":[]})",
            R"({"report.url":"https://x"})", R"({"scripts":{"enabled":true}})", "{}"
        })
        {
            UPDRAFT_COMPARE(bench.set("fleet", "", json(bad)).status, 400);
        }

        UPDRAFT_COMPARE(bench.set("group", "a", json(R"({"host_groups":["b"]})")).status, 400);
        UPDRAFT_COMPARE(bench.set("fleet", "x", on).status, 400);
        UPDRAFT_COMPARE(bench.set("machine", "../x", on).status, 400);
        UPDRAFT_COMPARE(bench.set("everyone", "", on).status, 400);
        UPDRAFT_COMPARE(bench.set("fleet", "", on, plain).status, 403); // a password is not enough
        bench.s->enrol(plain);
        UPDRAFT_COMPARE(bench.set("fleet", "", on, plain).status, 200);
        REQUIRE(bench.recorded("machine-settings-changed", "scripts.enabled"));
    }

    // Two layers that are good by themselves, and that a machine in both would refuse together.
    void layersThatClashAreRefused()
    {
        Bench bench;

        bench.report(kBerlin);
        bench.report(kKiosk, { "kiosks" });
        bench.ok("fleet", "", json(R"({"system.files":{"motd":{"system":"linux","path":"/etc/motd","text":"all"}}})"));

        const auto clash =
            bench.set("group", "kiosks",
                      json(R"({"system.files":{"hello":{"system":"linux","path":"/etc/motd","text":"kiosk"}}})"));

        UPDRAFT_COMPARE(clash.status, 409);
        REQUIRE_MESSAGE(Text::contains(clash.text, kKiosk.substr(0, 8)), clash.text);
        UPDRAFT_COMPARE(bench.s->call("GET", "/admin/machine-settings", bench.admin).body["layers"].size(),
                        std::size_t(1)); // nothing of it was kept
        bench.ok("group", "kiosks",
                 json(
                     // the same name takes its place
                     R"({"system.files":{"motd":{"system":"linux","path":"/etc/motd","text":"kiosk"}}})"));
        UPDRAFT_COMPARE(bench.about(kKiosk)["settings"]["system.files"]["value"]["motd"]["text"].asString(),
                        std::string("kiosk"));
        UPDRAFT_COMPARE(bench.about(kBerlin)["settings"]["system.files"]["value"]["motd"]["text"].asString(),
                        std::string("all"));
    }

    // A program's name never goes out on the server's word, whoever asked for it.
    void whatNeedsAPerson()
    {
        Bench bench;

        bench.ok("fleet", "", json(R"({"terminal.enabled":true,"terminal.shell":"/bin/sh"})"));

        const Json got = bench.report(kBerlin);

        UPDRAFT_COMPARE(got.size(), std::size_t(1));
        REQUIRE(bench.opened(got[0], kBerlin).part == Part::Everyday);

        const Json waits = bench.waiting();

        UPDRAFT_COMPARE(waits.size(), std::size_t(1));

        const std::string text = waits[0]["file"].asString();
        const std::string sam = bench.fleet.person("sam", { "protected-settings" });

        const auto send = [&](const std::string& file, const std::string& key)
        {
            return bench.post(
                "/admin/machine-settings/signed",
                Json().set("files",
                           Json::Array
                           {
                               Json()
                                   .set("file", file)
                                   .set("signature", Signatures::file(DocumentKind::Settings, file, key))
                           }));
        };

        UPDRAFT_COMPARE(send(text, bench.alex).status, 403); // a person, without the right
        UPDRAFT_COMPARE(send(text, sam).status, 403);        // not in the published trust file yet
        bench.publishFleet();

        std::string other = text;

        other.replace(other.find("/bin/sh"), 7, "/tmp/sh");
        UPDRAFT_COMPARE(send(other, sam).status, 409); // nobody asked for that

        const auto answer = send(text, sam);

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
        UPDRAFT_COMPARE(bench.waiting().size(), std::size_t(0));

        const Json both = bench.report(kBerlin);

        UPDRAFT_COMPARE(both.size(), std::size_t(2));
        UPDRAFT_COMPARE(bench.opened(both[1], kBerlin).settings["terminal"]["shell"].asString(),
                        std::string("/bin/sh"));
        UPDRAFT_COMPARE(send(text, sam).status, 409); // the same file again
        test::TestMachines::authorization("POST", bench.s->base() + "/v1/report",
                                          Json().set("machine", kBerlin).dump()); // it joins
        UPDRAFT_COMPARE(bench.s->call("DELETE", "/admin/machines/" + kBerlin, bench.admin).status, 200);
        REQUIRE(bench.about(kBerlin)["files"].size() == 0);
    }

    // It reads its own settings and no others, can't pass its own off as another's, and signs nothing that anybody
    // takes.
    void aStolenMachineGetsNoFurther()
    {
        Bench bench;

        bench.ok("machine", kBerlin, json(R"({"report.label":"the thief's"})"));
        bench.ok("machine", kKiosk, json(R"({"report.label":"cash desk"})"));

        Stolen stolen(bench, kBerlin);

        REQUIRE(!stolen.report(kKiosk).contains("settings"));

        const Json own = stolen.report(kBerlin)["settings"];

        REQUIRE(own.size() == 1);
        UPDRAFT_COMPARE(bench.opened(own[0], kBerlin).settings["report"]["label"].asString(),
                        std::string("the thief's"));

        std::string why;

        REQUIRE(!SettingsFile::open(own[0]["file"].asString(), own[0]["signature"].asString(), bench.now(), kKiosk,
                                    Time::now(), &why));

        const std::string forged =
            SettingsFile{ Part::Everyday, 99, kKiosk, Time::now(), json(R"({"scripts":{"enabled":true}})") }.dump();

        REQUIRE(!SettingsFile::open(forged, Signatures::file(DocumentKind::Settings, forged, stolen.key.secretKey),
                                    bench.now(), kKiosk, Time::now(), &why));

        for (const char* right : { Right::kSettings, Right::kPolicy, Right::kRelease })
        {
            REQUIRE(!bench.now().approvalProblem(right, stolen.key.publicKey, Time::now()).empty());
        }

        for (const char* path : { "/admin/machine-settings", "/admin/machine-settings/waiting" })
        {
            UPDRAFT_COMPARE(bench.s->call("GET", path, "none").status, 401);
        }
    }

    void aServerThatApprovesNothing()
    {
        Bench bench(false);

        bench.ok("fleet", "", json(R"({"scripts.enabled":true})"));
        REQUIRE(bench.report(kBerlin).isNull());
        UPDRAFT_COMPARE(bench.waiting().size(), std::size_t(1)); // everyday settings wait for a person too
    }

    void anAgentRunsWithThem()
    {
        Bench bench;
        Agent agent(bench, "desk", json(R"({"locks":["terminal"],"check_interval_minutes":600})"));

        // the way an installer does it: the code is in the config, and goes out of it
        const auto own = Json::parse(*Fs::readFile(agent.config, 1 << 20));

        REQUIRE(Fs::writeFileAtomic(agent.config,
                                    Json(*own).set("enrol_code", *Fs::readFile(agent.dir + "/enrol.code", 256)).dump(),
                                    Fs::Access::Private));
        REQUIRE(Fs::remove(agent.dir + "/enrol.code"));
        agent.run();

        const std::string id = onlyMachine(bench);

        REQUIRE_MESSAGE(!id.empty(), agent.p.readAll());
        UPDRAFT_COMPARE(Json::parse(*Fs::readFile(agent.config, 1 << 20))->dump(), own->dump());
        UPDRAFT_COMPARE(bench.about(id)["seen"]["locks"][0].asString(), std::string("terminal"));

        bench.ok("fleet", "",
                 json(R"({"keep_packages":7,"terminal.enabled":true})")); // it hears of it at once, over the live line

        const auto inForce = [&](const char* part)
        {
            const Json about = bench.about(id);

            return about["seen"][part].asInt() > 0 && about["seen"][part] == about["files"][part]["serial"] &&
                   !about["seen"]["trial"].asBool();
        };

        const auto all = [&]
        {
            return inForce("everyday");
        };

        REQUIRE_MESSAGE(until(all), (agent.p.readAll() + bench.about(id).dump()));

        std::string why;
        const auto ignoreLine = [](const std::string&, const std::string&) {};
        const auto runs = CentralSettings::load(agent.config, &why, ignoreLine);

        REQUIRE_MESSAGE(runs, why);
        UPDRAFT_COMPARE(runs->keepPackages, 7);
        REQUIRE(!runs->terminal.enabled); // locked on that machine

        // settings that make no sense together are not taken, and it says which
        const std::int64_t good = bench.about(id)["seen"]["everyday"].asInt();

        bench.ok("machine", id, json(R"({"report.commands":false})")); // report.live needs them

        const auto isEverydayRefused = [&]
        {
            return bench.about(id)["seen"]["refused"]["everyday"].isObject();
        };

        REQUIRE_MESSAGE(until(isEverydayRefused), (agent.p.readAll() + bench.about(id).dump() + agent.kept().dump()));

        const Json seen = bench.about(id)["seen"];

        REQUIRE(Text::contains(seen["refused"]["everyday"]["why"].asString(), "report.live"));
        UPDRAFT_COMPARE(seen["everyday"].asInt(), good);
        bench.ok("machine", id, json(R"({"report.commands":false,"report.live":false})"));

        const auto isEverydayInForce = [&]
        {
            return inForce("everyday");
        };

        REQUIRE(until(isEverydayInForce));
        REQUIRE(!bench.about(id)["seen"].contains("refused"));

        // without commands it still asks for settings, so this is no way out of the fleet
        const auto ignoreProblem = [](const std::string&, const std::string&) {};

        REQUIRE(!CentralSettings::load(agent.config, &why, ignoreProblem)->report.commands);
    }

    // Hints that there are new settings, over each way the live channel has; the agent asks by itself only every ten
    // hours here.
    void eachTransportSaysSo()
    {
        Bench bench;
        std::vector<std::unique_ptr<Agent>> agents;

        for (const char* way : { "websocket", "sse", "poll" })
        {
            // two letters for the folder: a socket's path must stay short
            agents.push_back(std::make_unique<Agent>(
                bench, std::string(way, 2), json(R"({"check_interval_minutes":600})"), Json(Json::Array{ way })));
            agents.back()->run();
        }

        const auto all = [&](const std::function<bool(const Json&)>& f)
        {
            const Json there = bench.s->call("GET", "/admin/enrolment", bench.admin).body["machines"];

            const auto matches = [&](const Json& m)
            {
                return f(bench.about(m["machine"].asString()));
            };

            return there.size() == agents.size() && std::all_of(there.array().begin(), there.array().end(), matches);
        };

        std::string first;

        const auto haveAllSeen = [&]
        {
            const auto only = [](const Json& m)
            {
                return m["seen"].isObject();
            };

            return all(only);
        };

        const bool here = until(haveAllSeen);

        if (!here)
        {
            for (const auto& a : agents)
            {
                first += a->p.readAll() + "----\n";
            }
        }

        REQUIRE_MESSAGE(here, first);
        std::this_thread::sleep_for(std::chrono::seconds(2)); // their first reports are over
        bench.ok("fleet", "", json(R"({"keep_packages":7})"));

        const auto haveAllTaken = [&]
        {
            const auto only = [](const Json& m)
            {
                return m["seen"]["everyday"].asInt() > 0 && m["seen"]["everyday"] == m["files"]["everyday"]["serial"];
            };

            return all(only);
        };

        const bool taken = until(haveAllTaken);
        std::string said;

        for (const auto& a : agents)
        {
            said += a->p.readAll();
        }

        REQUIRE_MESSAGE(taken, said);
    }

    // It never gets through with them: after some starts the ones before are back, and that is told.
    void withoutItsServerItGoesBack()
    {
        Bench bench;
        Agent agent(bench, "desk", json(R"({"keep_packages":4})"));
        SettingsKeeper keeper;

        REQUIRE(keeper.offer({ Part::Everyday, 5, std::string(32, 'a'), Time::now(), json(R"({"keep_packages":9})") }));
        REQUIRE(Fs::writeFileAtomic(agent.dir + "/settings.json", keeper.dump(), Fs::Access::Private));

        std::vector<std::string> said;

        const auto start = [&]
        {
            std::string why;

            const auto keepProblem = [&](const std::string&, const std::string& m)
            {
                said.push_back(m);
            };

            const auto settings = CentralSettings::load(agent.config, &why, keepProblem);

            REQUIRE_MESSAGE(settings, why);
            return settings->keepPackages;
        };

        for (int i = 0; i < SettingsKeeper::kStarts; ++i)
        {
            UPDRAFT_COMPARE(start(), 9);
        }

        REQUIRE(said.empty());
        UPDRAFT_COMPARE(start(), 4);
        REQUIRE((said.size() == 1 && Text::contains(said[0], "undone")));
        UPDRAFT_COMPARE(agent.kept()["refused"]["everyday"]["serial"].asInt(), std::int64_t(5));

        // one that is left running
        REQUIRE(keeper.offer({ Part::Everyday, 6, std::string(32, 'a'), Time::now(), json(R"({"keep_packages":9})") }));
        REQUIRE(Fs::writeFileAtomic(agent.dir + "/settings.json", keeper.dump(), Fs::Access::Private));

        std::string why;
        const auto ignoreProblem = [](const std::string&, const std::string&) {};

        const auto log = [&](const std::string&, const std::string& m)
        {
            said.push_back(m);
        };

        CentralSettings running(*CentralSettings::load(agent.config, &why, ignoreProblem), log);

        REQUIRE((running.onTrial() && running.giveUp() && !running.onTrial() && !running.giveUp()));
        UPDRAFT_COMPARE(start(), 4);

        // damaged, or no longer possible with this agent.json: its own file counts
        REQUIRE(Fs::writeFileAtomic(agent.dir + "/settings.json", "{\"now\":7", Fs::Access::Private));
        UPDRAFT_COMPARE(start(), 4);
    }

    // The whole way with the two programs: a code, a machine that joins, vouching, settings of both kinds.
    void fromTheCommandLine()
    {
        Bench bench;
        const std::string sam = bench.fleet.person("sam", { "enrol", "protected-settings" });
        const std::string dir = bench.dir.path();

        bench.publishFleet();
        REQUIRE(Fs::writeFileAtomic(dir + "/sam.key", base::Crypto::toBase64(sam), Fs::Access::Private));
        REQUIRE(Fs::writeFileAtomic(dir + "/alex.key", base::Crypto::toBase64(bench.alex), Fs::Access::Private));

        std::string out;
        std::string said;
        std::string answer;

        const auto run = [&](const char* exe, std::vector<std::string> args)
        {
            const auto result = test::Answered::run(exe, args, answer);

            out = result.output;
            said = result.output + result.errorOutput;

            while (out.ends_with('\n') || out.ends_with('\r'))
            {
                out.pop_back();
            }

            return result.exitCode;
        };

        const auto fleet = [&](std::vector<std::string> args, const char* key = "sam")
        {
            args.insert(args.begin(), "fleet");
            args.insert(args.end(),
                        {
                            "--server", bench.s->base(), "--token-file", ::updraft::test::tokenFile(bench.admin),
                            "--root", bench.rootFile, "--key", dir + "/" + key + ".key"
                        });
            return run(UPDRAFTCTL_EXE, args);
        };

        UPDRAFT_COMPARE(fleet({ "enrol-code" }, "alex"),
                        1); // may not vouch, so may not make codes that vouch by themselves
        REQUIRE_MESSAGE(fleet({ "enrol-code", "--uses", "2", "--label", "Berlin" }) == 0, said);

        const std::string code = out.substr(out.rfind('\n') + 1);
        const std::string config = dir + "/m/agent.json";

        REQUIRE(Fs::makeDirs(dir + "/m"));
        REQUIRE(run(UPDRAFTD_EXE, { "enrol", "--config", config, "--code", code }) == 1);
        REQUIRE(Text::contains(said, "--server"));

        // where the machine keeps its key is its own file's business
        REQUIRE(Fs::writeFileAtomic(
            config,
            Json()
                .set("scope", "user")
                .set("state_dir", dir + "/m/state")
                .set("machine_id", "one")
                .set("report", Json().set("commands", true).set("live", true).set("identify", false))
                .set("ipc_name", dir + "/m/s")
                .dump(),
            Fs::Access::Private));

        const auto enrol = [&](const std::string& c)
        {
            return run(UPDRAFTD_EXE,
            {
                "enrol", "--config", config, "--server", bench.s->base() + "/", "--root", bench.rootFile, "--code", c
            });
        };

        REQUIRE(enrol("ABCDE-FGHIJ") == 1);
        REQUIRE_MESSAGE(enrol(code) == 0, said);
        REQUIRE_MESSAGE(run(UPDRAFTD_EXE, { "fingerprint", "--config", config }) == 0, said);

        const std::string print = out;

        UPDRAFT_COMPARE(print.size(), std::size_t(64));

        REQUIRE_MESSAGE(fleet({ "enrolled" }, "alex") == 0, said);
        REQUIRE((Text::contains(said, "nobody vouched yet") && Text::contains(said, "1 of 2 used")));

        const std::string id = out.substr(out.rfind('\n') + 1, 32);

        REQUIRE_MESSAGE(fleet({ "vouch" }) == 0, said);
        REQUIRE(Text::contains(said, "vouched for " + id));
        REQUIRE((fleet({ "enrolled" }, "alex") == 0 && Text::contains(said, "vouched for by sam")));
        UPDRAFT_COMPARE(fleet({ "vouch", id, "--fingerprint", print }, "alex"), 1); // it is done, and Alex could not

        test::Process agent;

        agent.start(UPDRAFTD_EXE, { "--config", config });

        const auto all = [&]
        {
            return bench.about(id)["seen"].isObject();
        };

        REQUIRE(until(all));

        // It gets a name, which is only the server's word until somebody vouches for it.
        test::TestMachines::report(
            bench.s->server(), id,
            Json().set("reports", Json(Json::Array
            {
                Json()
                    .set("type", "telemetry")
                    .set("machine", id)
                    .set("platform", "macos-arm64")
                    .set("agent", "1")
                    .set("label", "Lobby")
                    .set("facts", Json().set("os.name", "macOS"))
            })));
        REQUIRE((fleet({ "enrolled" }, "alex") == 0 && Text::contains(said, "its name \"Lobby\" is not vouched for")));
        REQUIRE((fleet({ "vouch" }) == 0 && Text::contains(said, "others are waiting")));
        REQUIRE((fleet({ "vouch", id }) == 1 && Text::contains(said, "--name \"Lobby\"")));
        REQUIRE((fleet({ "vouch", id, "--name", "Hall" }) == 1 && Text::contains(said, "is not called that")));
        REQUIRE_MESSAGE(fleet({ "vouch", id, "--name", "Lobby" }) == 0, said);
        REQUIRE((fleet({ "enrolled" }, "alex") == 0 && Text::contains(said, "vouched for by sam  Lobby")));
        REQUIRE_MESSAGE(fleet(
        {
            "settings", "set", "--all", "keep_packages=6", "scripts.interpreters=sh,bash", "terminal.shell=/bin/sh"
        }) == 0,
                        said);
        REQUIRE(Text::contains(said, "1 waiting"));
        UPDRAFT_COMPARE(fleet({ "settings", "set", "--all", "keep_packages=many" }), 2);
        REQUIRE((fleet({ "settings", "approve", "--yes" }) == 2 && fleet({ "settings", "approve" }) == 1 &&
                 Text::contains(said, "not approved"))); // nobody approves it unread
        answer = "yes\n";
        UPDRAFT_COMPARE(fleet({ "settings", "approve" }, "alex"), 1);
        REQUIRE_MESSAGE(fleet({ "settings", "approve" }) == 0, said);
        REQUIRE(Text::contains(said, "terminal.shell: \"/bin/sh\" (1 machine: Lobby (" + id.substr(0, 8) + "))"));

        const auto hasBothSettings = [&]
        {
            const Json about = bench.about(id);

            return about["seen"]["protected"].asInt() > 0 && about["seen"]["everyday"].asInt() > 0 &&
                   !about["seen"]["trial"].asBool();
        };

        const bool both = until(hasBothSettings);

        REQUIRE_MESSAGE(both, (agent.readAll() + bench.about(id).dump()));
        REQUIRE((fleet({ "settings" }) == 0 && Text::contains(said, "scripts.interpreters = [\"sh\",\"bash\"]")));
        REQUIRE_MESSAGE(fleet({ "shut-out", id.substr(0, 8) }) == 0, said);
        REQUIRE((fleet({ "enrolled" }) == 0 && Text::contains(said, "shut out")));
        REQUIRE(enrol(code) == 1); // a second use, but an admin decided
        REQUIRE((fleet({ "join-again", id }) == 0 && enrol(code) == 0));
    }

    void locksAreReadStrictly()
    {
        Bench bench(false);
        Agent agent(bench, "desk", json(R"({"locks":["script"]})"));
        std::string why;
        const auto ignoreProblem = [](const std::string&, const std::string&) {};

        REQUIRE(!CentralSettings::load(agent.config, &why, ignoreProblem));
        REQUIRE(Text::contains(why, "script"));
    }
};

UPDRAFT_CASE(TstMachineSettings, theLaterLayerWins)
UPDRAFT_CASE(TstMachineSettings, whoMaySetWhat)
UPDRAFT_CASE(TstMachineSettings, layersThatClashAreRefused)
UPDRAFT_CASE(TstMachineSettings, whatNeedsAPerson)
UPDRAFT_CASE(TstMachineSettings, aStolenMachineGetsNoFurther)
UPDRAFT_CASE(TstMachineSettings, aServerThatApprovesNothing)
UPDRAFT_CASE(TstMachineSettings, anAgentRunsWithThem)
UPDRAFT_CASE(TstMachineSettings, eachTransportSaysSo)
UPDRAFT_CASE(TstMachineSettings, withoutItsServerItGoesBack)
UPDRAFT_CASE(TstMachineSettings, fromTheCommandLine)
UPDRAFT_CASE(TstMachineSettings, locksAreReadStrictly)
