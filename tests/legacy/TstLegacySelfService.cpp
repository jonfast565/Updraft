// What whoever sits at an old computer can see and do without an administrator: its health, their programs, services,
// and asking for help.
#include "FakeMachine.h"
#include "UpdateFolder.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Contents.h"
#include "updraft/model/HelpRequest.h"

using namespace updraft;
using base::Json;
using legacy::Contents;
using legacy::Program;
using test::FakeMachine;
using test::UpdateFolder;
using Action = Contents::Action;
using Tab = Contents::Tab;

class TstLegacySelfService
{
    struct Computer
    {
        Computer()
        {
            u.policy(1);
            u.release("1.0.0");
            settings = u.settings();
        }

        bool run(const std::vector<std::string>& args)
        {
            u.put(u.state() + "/config.jsn", settings.dump());
            legacy::Cli c(m, u.state());
            const int code = c.run(args);
            REQUIRE(code != legacy::Cli::Usage);
            ini = c.view().ini();
            view = legacy::View::fromIni(ini);
            why = c.error();
            return code == legacy::Cli::Ok;
        }

        // A fleet server that can't be reached: what is asked waits.
        void fleet(const char* selfService)
        {
            settings.set("report", Json().set("url", "http://192.0.2.1:8446"))
                .set("self_service", *Json::parse(selfService));
            m.onConnect = [](const std::string&, int, std::string* w)
            {
                *w = "no network";
                return nullptr;
            };
        }

        Json state() const { return *Json::parse(*base::Fs::readFile(u.state() + "/state.jsn", 1 << 22)); }

        std::string fact(const std::string& name) const
        {
            for (const auto& [n, v] : view.facts)
            {
                if (n == name)
                {
                    return v;
                }
            }

            return {};
        }

        UpdateFolder u;
        FakeMachine m;
        Json settings;
        std::string ini;
        std::string why;
        legacy::View view;
    };

    struct Some : legacy::Programs
    {
        std::optional<std::vector<Program>> list(const std::vector<std::string>& services) override
        {
            if (broken)
            {
                return std::nullopt;
            }

            auto out = all;

            for (const std::string& s : services)
            {
                out.push_back({ .id = "service " + s, .name = s, .window = "Running", .service = true });
            }

            return out;
        }

        std::string end(const Program& p, bool force) override
        {
            ended.push_back(p.name + (force ? " forced" : ""));

            if (force)
            {
                all.erase(std::remove(all.begin(), all.end(), p), all.end());
            }

            return refusal;
        }

        std::vector<Program> all
        {
            {
                .id = "7",
                .name = "Write",
                .window = "Letter",
                .bytes = 1500000,
                .force = true
            },
            {
                .id = "9",
                .name = "calc",
                .window = "Calculator",
                .bytes = 200000
            }
        };
        std::vector<std::string> ended;
        std::string refusal;
        bool broken = false;
    };

    static bool contains(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

public:
    void askingForHelp()
    {
        Computer c;
        REQUIRE(!c.run({ "ask-help", "slow" })); // off from the start
        REQUIRE((contains(c.why, "turned off") && !c.view.help));
        c.fleet(R"({"help":true})");
        c.settings.set("install_mode", "auto");
        REQUIRE_MESSAGE(c.run({ "ask-help", "slow", "since Monday, secret" }), c.why);
        REQUIRE(c.view.help);
        UPDRAFT_COMPARE(c.m.runs.size(), std::size_t(0)); // it installs nothing
        const Json s = c.state();
        const Json sent = *Json::parse(s["unsent"][s["unsent"].size() - 1].asString());
        UPDRAFT_COMPARE(sent["type"].asString(), std::string("help_request"));
        const auto r = HelpRequest::read(sent["request"]);
        REQUIRE((r && r->note == "since Monday, secret" && r->subject == "slow"));
        UPDRAFT_COMPARE(s["help"][0]["id"].asString(), r->id);
        REQUIRE((!contains(s["help"].dump(), "secret") && !contains(c.ini, "secret"))); // others read those
        REQUIRE_MESSAGE(contains(c.fact("Asked for help"), "The computer is slow: waits to be sent"),
                        c.fact("Asked for help"));

        REQUIRE((!c.run({ "ask-help", "other" }) && contains(c.why, "few words")));
        REQUIRE((!c.run({ "ask-help", "rights", "please" }) && contains(c.why, "Not a subject")));
        REQUIRE((!c.run({ "ask-help", "slow", std::string(1001, 'x') })));

        for (int i = 1; i < HelpRequest::kPerDay; ++i)
        {
            REQUIRE(c.run({ "ask-help", "device" }));
        }

        REQUIRE((!c.run({ "ask-help", "device" }) && contains(c.why, "5 requests a day")));
        c.m.time += std::chrono::hours(25);
        REQUIRE(c.run({ "ask-help", "device" }));
        std::set<std::string> ids;

        const Json all = c.state()["help"];
        for (const Json& h : all.array())
        {
            ids.insert(h["id"].asString());
        }

        UPDRAFT_COMPARE(ids.size(), std::size_t(6)); // four of them in the same second
    }

    // Help is needed most when something is broken.
    void aFailedCheckDoesNotLoseARequest()
    {
        Computer c;
        c.fleet(R"({"help":true})");
        UpdateFolder::put(c.u.root() + "/channels.json", "{}");
        REQUIRE(!c.run({ "check" }));
        REQUIRE_MESSAGE(c.run({ "ask-help", "network" }), c.why);
        UPDRAFT_COMPARE(c.state()["help"].size(), std::size_t(1));
        REQUIRE(!c.why.empty()); // the window still says that the check failed
    }

    void theQuestion()
    {
        Computer c;
        c.fleet(R"({"help":true})");
        REQUIRE(c.run({ "check" }));
        Contents w;
        w.read(c.ini);
        REQUIRE((w.can(Action::Help) && w.mainButton(Tab::Computer).title == "Ask for Help..."));
        w.about(1);
        const auto q = w.question(Action::Help, c.m.time);
        REQUIRE((q && q->line && q->note && !q->needed && contains(q->text, "A program doesn't work")));
        REQUIRE(q->text.size() < 255); // what an old Mac's dialog takes
        REQUIRE(
            (w.task(Action::Help, "Paint").arguments == std::vector<std::string>{ "ask-help", "program", "Paint" }));
        REQUIRE((w.task(Action::Help).arguments == std::vector<std::string>{ "ask-help", "program" }));
        w.about(int(Contents::subjects().size()) - 1); // something else
        const auto other = w.question(Action::Help, c.m.time);
        REQUIRE((other->needed && !Contents::problem(Action::Help, " ", c.m.time, true).empty() &&
                 Contents::problem(Action::Help, "x", c.m.time, true).empty()));
        REQUIRE(!Contents::problem(Action::Help, std::string(201, 'x'), c.m.time).empty());
        w.onlyLooks("Only an administrator can ask here.");
        REQUIRE((!w.can(Action::Help) && contains(w.detail(Tab::Computer).text, "Only an administrator")));
        w.onlyLooks("");
        w.busy("Checking");
        REQUIRE(!w.can(Action::Help));
        c.settings.set("self_service", Json().set("help", false));
        REQUIRE(c.run({ "check" }));
        w.busy("");
        w.read(c.ini);
        REQUIRE((!w.can(Action::Help) && w.mainButton(Tab::Computer).title.empty()));
    }

    void health()
    {
        Computer c;

        c.m.someVolumes =
        {
            {
                "C:",
                true,
                2,
                1.95
            },
            {
                "D:",
                false,
                4,
                1
            }
        };

        c.m.uptime = 7200;
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.view.health.text, std::string("Little space left on C:"));
        UPDRAFT_COMPARE(c.view.facts[0].first, std::string("Needs attention")); // first of all
        UPDRAFT_COMPARE(c.fact("Disk"), std::string("C:, 1.95 of 2.00 GB used"));
        UPDRAFT_COMPARE(c.fact("On since"), legacy::Engine::when(c.m.time - std::chrono::hours(2)));
        Contents w;
        w.read(c.ini);
        REQUIRE(w.detail(Tab::Computer).tone == legacy::View::Tone::Warning);
        c.settings.set("self_service", Json().set("health", false));
        REQUIRE(c.run({ "check" }));
        REQUIRE((c.fact("Disk").empty() && c.fact("On since").empty() && c.view.health.text.empty()));
    }

    // Kept over a restart; what is damaged is left out and harms nothing else.
    void theRecords()
    {
        legacy::State s;
        const auto at = *base::Time::parseIso("2026-12-25T10:00:00Z");

        s.advice =
        {
            {
                { { "Disk nearly full", "Empty the bin." } }
            },
            at
        };

        s.help =
        {
            {
                "0123456789abcdef01234567",
                at,
                "slow",
                "taken"
            },
            {
                "0123456789abcdef01234568",
                at,
                "other",
                ""
            }
        };

        std::string why;
        Json j = *Json::parse(s.toJson());
        auto back = legacy::State::fromJson(j.dump(), &why);
        REQUIRE((back && back->advice.what == s.advice.what && back->advice.at == at && back->help.size() == 2));
        UPDRAFT_COMPARE(back->help[0].state, std::string("taken"));
        j.set(
             "help",
             *Json::parse(
                 R"([{"id":"x"},{"id":"0123456789abcdef01234567","at":"2026-12-25T10:00:00Z","subject":"slow","state":"gone"}])"))
            .set("advice", 7);
        back = legacy::State::fromJson(j.dump(), &why);
        REQUIRE((back && back->help.empty() && !back->advice.at));
    }

    void programs()
    {
        Computer c;
        REQUIRE(c.run({ "check" }));
        Contents w;
        Some some;
        w.read(c.ini);
        UPDRAFT_COMPARE(w.tabs(), 5);
        UPDRAFT_COMPARE(Contents(false).tabs(), 4); // a system that can't tell has no such tab
        UPDRAFT_COMPARE(w.detail(Tab::Programs).title, std::string("Looking..."));
        w.look(some);
        REQUIRE((w.rows(Tab::Programs) ==
                 std::vector<Contents::Row>{ { "calc", "Calculator", "196 KB" }, { "Write", "Letter", "1.4 MB" } }));
        REQUIRE((!w.can(Action::End) && w.detail(Tab::Programs).title == "Nothing is selected"));
        w.running().choose(1);
        w.busy("Checking"); // the client's work is no reason to wait
        REQUIRE((w.can(Action::End) && w.mainButton(Tab::Programs).title == "End..."));
        REQUIRE(contains(w.question(Action::End, c.m.time)->text, "may ask what to save"));
        REQUIRE(w.endProgram(some));
        w.look(some); // it is still there: now it can be forced
        UPDRAFT_COMPARE(w.mainButton(Tab::Programs).title, std::string("Force..."));
        REQUIRE(contains(w.question(Action::End, c.m.time)->text, "not saved is lost"));
        REQUIRE(w.endProgram(some));
        w.look(some);
        REQUIRE((some.ended == std::vector<std::string>{ "Write", "Write forced" }));
        REQUIRE((!w.running().chosen() && w.rows(Tab::Programs).size() == 1));

        w.running().choose(0); // one the system can't force
        REQUIRE(w.endProgram(some));
        w.look(some);
        REQUIRE(
            (w.mainButton(Tab::Programs).title == "End..." && contains(w.detail(Tab::Programs).text, "cannot force")));
        some.refusal = "It belongs to somebody else";
        REQUIRE(!w.endProgram(some));
        REQUIRE((w.detail(Tab::Programs).text == some.refusal &&
                 w.detail(Tab::Programs).tone == legacy::View::Tone::Danger));

        w.seek(Tab::Programs, "nothing");
        UPDRAFT_COMPARE(w.detail(Tab::Programs).title, std::string("Nothing matches."));
        w.seek(Tab::Programs, "CALC");
        UPDRAFT_COMPARE(w.rows(Tab::Programs).size(), std::size_t(1));
        w.seek(Tab::Programs, "");
        some.broken = true;
        w.look(some);
        UPDRAFT_COMPARE(w.detail(Tab::Programs).title, std::string("The list cannot be read now."));
        some.broken = false;

        some.all =
        {
            {
                .id = "1",
                .name = "Old",
                .asks = false,
                .fixed = "It takes no requests."
            },
            {
                .id = "2",
                .name = "Quiet",
                .asks = false,
                .force = true
            }
        };

        w.look(some);
        w.running().choose(0);
        REQUIRE((!w.can(Action::End) && w.detail(Tab::Programs).text == "It takes no requests."));
        w.running().choose(1);
        UPDRAFT_COMPARE(w.mainButton(Tab::Programs).title, std::string("Force...")); // it has nothing to ask
    }

    void servicesAndWhatIsOff()
    {
        Computer c;
        c.settings.set("self_service", *Json::parse(R"({"programs":false,"services":["Spooler"]})"));
        REQUIRE(!c.run({ "check" })); // Windows 95 has none
        REQUIRE_MESSAGE(contains(c.why, "self_service.services"), c.why);
        c.m.services = true;
        REQUIRE(c.run({ "check" }));
        Contents w;
        Some some;
        w.read(c.ini);
        w.look(some);
        REQUIRE((w.rows(Tab::Programs) ==
                 std::vector<Contents::Row>{ { "Spooler", "Running", "-" } })); // no programs with it
        w.running().choose(0);
        UPDRAFT_COMPARE(w.mainButton(Tab::Programs).title, std::string("Restart..."));
        REQUIRE((w.endProgram(some) && w.mainButton(Tab::Programs).title == "Restart..."));
        c.settings.set("self_service", *Json::parse(R"({"programs":false})"));
        REQUIRE(c.run({ "check" }));
        w.read(c.ini);
        w.look(some);
        REQUIRE((w.rows(Tab::Programs).empty() && w.detail(Tab::Programs).title == "Turned off" &&
                 w.mainButton(Tab::Programs).title.empty()));
        c.m.programs = false;
        c.settings.set("self_service", *Json::parse(R"({"programs":true})"));
        REQUIRE(!c.run({ "check" }));

        for (const char* bad : { R"({"admin":{}})", R"({"help":1})", R"({"services":["a/b"]})" })
        {
            c.settings.set("self_service", *Json::parse(bad));
            REQUIRE_MESSAGE(!c.run({ "check" }), bad);
        }
    }

    void whatBelongsToWindows()
    {
        for (const char* theirs :
        {
            "C:\\WINDOWS\\EXPLORER.EXE", "KERNEL32.DLL", "progman.exe", "Updraft.exe", "updraft9x.exe", "mmtask.tsk",
            "csrss.exe", "System", ""
        })
        {
            REQUIRE_MESSAGE(legacy::Programs::ofWindows(theirs), theirs);
        }

        for (const char* ones : { "C:\\WINDOWS\\NOTEPAD.EXE", "winword.exe", "explorer2.exe" })
        {
            REQUIRE_MESSAGE(!legacy::Programs::ofWindows(ones), ones);
        }
    }
};

UPDRAFT_CASE(TstLegacySelfService, askingForHelp)
UPDRAFT_CASE(TstLegacySelfService, aFailedCheckDoesNotLoseARequest)
UPDRAFT_CASE(TstLegacySelfService, theQuestion)
UPDRAFT_CASE(TstLegacySelfService, health)
UPDRAFT_CASE(TstLegacySelfService, theRecords)
UPDRAFT_CASE(TstLegacySelfService, programs)
UPDRAFT_CASE(TstLegacySelfService, servicesAndWhatIsOff)
UPDRAFT_CASE(TstLegacySelfService, whatBelongsToWindows)
