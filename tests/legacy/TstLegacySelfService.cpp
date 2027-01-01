// What whoever sits at an old computer can see and do without an administrator: its health, their programs, services,
// and asking for help.
#include "FakeMachine.h"
#include "UpdateFolder.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/FileLine.h"
#include "updraft/legacy/HelpText.h"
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

            legacy::Cli cli(m, u.state());
            const int code = cli.run(args);

            REQUIRE(code != legacy::Cli::Usage);
            ini = cli.view().ini();
            view = legacy::View::fromIni(ini);
            why = cli.error();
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
                out.push_back(
                {
                    .id = "service " + s,
                    .name = s,
                    .window = "Running",
                    .service = true
                });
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
        Computer computer;

        REQUIRE(!computer.run({ "ask-help", "slow" })); // off from the start
        REQUIRE((contains(computer.why, "turned off") && !computer.view.help));
        computer.fleet(R"({"help":true})");
        computer.settings.set("install_mode", "auto");
        REQUIRE_MESSAGE(computer.run({ "ask-help", "slow", "since Monday, secret" }), computer.why);
        REQUIRE(computer.view.help);
        UPDRAFT_COMPARE(computer.m.runs.size(), std::size_t(0)); // it installs nothing

        const Json state = computer.state();
        const Json sent = *Json::parse(state["unsent"][state["unsent"].size() - 1].asString());

        UPDRAFT_COMPARE(sent["type"].asString(), std::string("help_request"));

        const auto request = HelpRequest::read(sent["request"]);

        REQUIRE((request && request->note == "since Monday, secret" && request->subject == "slow"));
        UPDRAFT_COMPARE(state["help"][0]["id"].asString(), request->id);
        REQUIRE((!contains(state["help"].dump(), "secret") && !contains(computer.ini, "secret"))); // others read those
        REQUIRE_MESSAGE(contains(computer.fact("Asked for help"), "The computer is slow: waits to be sent"),
                        computer.fact("Asked for help"));

        REQUIRE((!computer.run({ "ask-help", "other" }) && contains(computer.why, "few words")));
        REQUIRE((!computer.run({ "ask-help", "rights", "please" }) && contains(computer.why, "Not a subject")));
        REQUIRE((!computer.run({ "ask-help", "slow", std::string(1001, 'x') })));

        for (int i = 1; i < HelpRequest::kPerDay; ++i)
        {
            REQUIRE(computer.run({ "ask-help", "device" }));
        }

        REQUIRE((!computer.run({ "ask-help", "device" }) && contains(computer.why, "5 requests a day")));
        computer.m.time += std::chrono::hours(25);
        REQUIRE(computer.run({ "ask-help", "device" }));

        std::set<std::string> ids;

        const Json all = computer.state()["help"];
        for (const Json& h : all.array())
        {
            ids.insert(h["id"].asString());
        }

        UPDRAFT_COMPARE(ids.size(), std::size_t(6)); // four of them in the same second
    }

    // Help is needed most when something is broken.
    void aFailedCheckDoesNotLoseARequest()
    {
        Computer computer;

        computer.fleet(R"({"help":true})");
        UpdateFolder::put(computer.u.root() + "/channels.json", "{}");
        REQUIRE(!computer.run({ "check" }));
        REQUIRE_MESSAGE(computer.run({ "ask-help", "network" }), computer.why);
        UPDRAFT_COMPARE(computer.state()["help"].size(), std::size_t(1));
        REQUIRE(!computer.why.empty()); // the window still says that the check failed
    }

    void theQuestion()
    {
        Computer computer;

        computer.fleet(R"({"help":true})");
        REQUIRE(computer.run({ "check" }));

        Contents contents;

        contents.read(computer.ini);
        REQUIRE((contents.can(Action::Help) && contents.mainButton(Tab::Computer).title == "Ask for Help..."));
        contents.about(1);

        const auto question = contents.question(Action::Help, computer.m.time);

        REQUIRE((question && question->line && question->note && !question->needed &&
                 contains(question->text, "A program doesn't work")));
        REQUIRE(question->text.size() < 255); // what an old Mac's dialog takes
        REQUIRE((contents.task(Action::Help, "Paint").arguments ==
                 std::vector<std::string>{ "ask-help", "program", "Paint" }));
        REQUIRE((contents.task(Action::Help).arguments == std::vector<std::string>{ "ask-help", "program" }));
        contents.about(int(Contents::subjects().size()) - 1); // something else

        const auto other = contents.question(Action::Help, computer.m.time);

        REQUIRE((other->needed && !Contents::problem(Action::Help, " ", computer.m.time, true).empty() &&
                 Contents::problem(Action::Help, "x", computer.m.time, true).empty()));
        REQUIRE(!Contents::problem(Action::Help, std::string(201, 'x'), computer.m.time).empty());
        contents.onlyLooks("Only an administrator can ask here.");
        REQUIRE(
            (!contents.can(Action::Help) && contains(contents.detail(Tab::Computer).text, "Only an administrator")));
        contents.onlyLooks("");
        contents.busy("Checking");
        REQUIRE(!contents.can(Action::Help));
        computer.settings.set("self_service", Json().set("help", false));
        REQUIRE(computer.run({ "check" }));
        contents.busy("");
        contents.read(computer.ini);
        REQUIRE((!contents.can(Action::Help) && contents.mainButton(Tab::Computer).title.empty()));
    }

    void health()
    {
        Computer computer;

        computer.m.someVolumes =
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

        computer.m.uptime = 7200;
        REQUIRE(computer.run({ "check" }));
        UPDRAFT_COMPARE(computer.view.health.text, std::string("Little space left on C:"));
        UPDRAFT_COMPARE(computer.view.facts[0].first, std::string("Needs attention")); // first of all
        UPDRAFT_COMPARE(computer.fact("Disk"), std::string("C:, 1.95 of 2.00 GB used"));
        UPDRAFT_COMPARE(computer.fact("On since"), legacy::Engine::when(computer.m.time - std::chrono::hours(2)));

        Contents contents;

        contents.read(computer.ini);
        REQUIRE(contents.detail(Tab::Computer).tone == legacy::View::Tone::Warning);
        computer.settings.set("self_service", Json().set("health", false));
        REQUIRE(computer.run({ "check" }));
        REQUIRE(
            (computer.fact("Disk").empty() && computer.fact("On since").empty() && computer.view.health.text.empty()));
    }

    // Kept over a restart; what is damaged is left out and harms nothing else.
    void theRecords()
    {
        legacy::State state;
        const auto at = *base::Time::parseIso("2026-12-25T10:00:00Z");

        state.advice =
        {
            {
                { { "Disk nearly full", "Empty the bin." } }
            },
            at
        };

        state.help =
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
        Json parsed = *Json::parse(state.toJson());
        auto back = legacy::State::fromJson(parsed.dump(), &why);

        REQUIRE((back && back->advice.what == state.advice.what && back->advice.at == at && back->help.size() == 2));
        UPDRAFT_COMPARE(back->help[0].state, std::string("taken"));
        parsed
            .set(
                "help",
                *Json::parse(
                    R"([{"id":"x"},{"id":"0123456789abcdef01234567","at":"2026-12-25T10:00:00Z","subject":"slow","state":"gone"}])"))
            .set("advice", 7);
        back = legacy::State::fromJson(parsed.dump(), &why);
        REQUIRE((back && back->help.empty() && !back->advice.at));
    }

    void programs()
    {
        Computer computer;

        REQUIRE(computer.run({ "check" }));

        Contents contents;
        Some some;

        contents.read(computer.ini);
        UPDRAFT_COMPARE(Contents(false).detail(Tab::Programs).title, std::string("Not on this system"));
        UPDRAFT_COMPARE(contents.detail(Tab::Programs).title, std::string("Looking..."));
        contents.look(some);
        REQUIRE((contents.rows(Tab::Programs) ==
                 std::vector<Contents::Row>{ { "calc", "Calculator", "196 KB" }, { "Write", "Letter", "1.4 MB" } }));
        REQUIRE((!contents.can(Action::End) && contents.detail(Tab::Programs).title == "Nothing is selected"));
        contents.running().choose(1);
        contents.busy("Checking"); // the client's work is no reason to wait
        REQUIRE((contents.can(Action::End) && contents.mainButton(Tab::Programs).title == "End..."));
        REQUIRE(contains(contents.question(Action::End, computer.m.time)->text, "may ask what to save"));
        REQUIRE(contents.endProgram(some));
        contents.look(some); // it is still there: now it can be forced
        UPDRAFT_COMPARE(contents.mainButton(Tab::Programs).title, std::string("Force..."));
        REQUIRE(contains(contents.question(Action::End, computer.m.time)->text, "not saved is lost"));
        REQUIRE(contents.endProgram(some));
        contents.look(some);
        REQUIRE((some.ended == std::vector<std::string>{ "Write", "Write forced" }));
        REQUIRE((!contents.running().chosen() && contents.rows(Tab::Programs).size() == 1));

        contents.running().choose(0); // one the system can't force
        REQUIRE(contents.endProgram(some));
        contents.look(some);
        REQUIRE((contents.mainButton(Tab::Programs).title == "End..." &&
                 contains(contents.detail(Tab::Programs).text, "cannot force")));
        some.refusal = "It belongs to somebody else";
        REQUIRE(!contents.endProgram(some));
        REQUIRE((contents.detail(Tab::Programs).text == some.refusal &&
                 contents.detail(Tab::Programs).tone == legacy::View::Tone::Danger));

        contents.seek(Tab::Programs, "nothing");
        UPDRAFT_COMPARE(contents.detail(Tab::Programs).title, std::string("Nothing matches."));
        contents.seek(Tab::Programs, "CALC");
        UPDRAFT_COMPARE(contents.rows(Tab::Programs).size(), std::size_t(1));
        contents.seek(Tab::Programs, "");
        some.broken = true;
        contents.look(some);
        UPDRAFT_COMPARE(contents.detail(Tab::Programs).title, std::string("The list cannot be read now."));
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

        contents.look(some);
        contents.running().choose(0);
        REQUIRE((!contents.can(Action::End) && contents.detail(Tab::Programs).text == "It takes no requests."));
        contents.running().choose(1);
        UPDRAFT_COMPARE(contents.mainButton(Tab::Programs).title, std::string("Force...")); // it has nothing to ask
    }

    void filesPage()
    {
        using legacy::FileLine;

        const auto line = [](std::uint64_t number, const char* text, const char* state, bool over)
        {
            FileLine out;
            out.number = number;
            out.text = text;
            out.state = state;
            out.over = over;
            out.failed = over;

            return out;
        };

        const std::vector<FileLine> all =
        {
            line(7, "Receiving a.txt from Anna", "Running, 45%", false), line(8, "Deleting b", "Waiting", false),
            line(3, "Copying c", "Failed: the disk is full", true)
        };

        Contents contents;

        UPDRAFT_COMPARE(contents.detail(Tab::Files).title, std::string("Turned off"));
        UPDRAFT_COMPARE(contents.mainButton(Tab::Files).title, std::string());

        REQUIRE(contents.files().read(FileLine::ini(all)));
        REQUIRE(!contents.files().read(FileLine::ini(all))); // nothing new
        UPDRAFT_COMPARE(contents.rows(Tab::Files).size(), std::size_t(3));
        REQUIRE((!contents.can(Action::Stop) && contents.detail(Tab::Files).title == "Nothing is selected"));

        contents.files().choose(2);
        REQUIRE(!contents.can(Action::Stop)); // it is over
        REQUIRE((contents.detail(Tab::Files).tone == legacy::View::Tone::Danger));

        contents.files().choose(1);
        contents.busy("Receiving a.txt"); // somebody may stop what the client does now
        REQUIRE((contents.can(Action::Stop) && contents.mainButton(Tab::Files).title == "Stop"));
        UPDRAFT_COMPARE(contents.files().stop().number, std::uint64_t(8));
        REQUIRE((!contents.can(Action::Stop) && contents.detail(Tab::Files).title == "Stopping..."));

        contents.files().read(FileLine::ini({ all[1], all[2] })); // the first is gone: the choice moves along
        UPDRAFT_COMPARE(contents.files().row(), 0);
        contents.files().read(FileLine::ini({ all[2] }));
        REQUIRE(!contents.files().chosen());

        contents.seek(Tab::Files, "DISK full");
        UPDRAFT_COMPARE(contents.rows(Tab::Files).size(), std::size_t(1));
        contents.seek(Tab::Files, "nowhere");
        UPDRAFT_COMPARE(contents.detail(Tab::Files).title, std::string("Nothing matches"));
    }

    void stopsFilesFromOutside()
    {
        Computer computer;
        int code = -1;

        computer.run({ "check" }); // there is a folder now
        REQUIRE(!legacy::Cli::stopsFiles(computer.m, computer.u.state(), { "stop-files", "x" }, &code));
        REQUIRE(!legacy::Cli::stopsFiles(computer.m, computer.u.state(), { "check" }, &code));
        REQUIRE((legacy::Cli::stopsFiles(computer.m, computer.u.state(), { "stop-files", "12" }, &code) && code == 0));

        const auto wishes = legacy::FileLine::wishes(computer.m, computer.u.state());

        REQUIRE((wishes.size() == 1 && wishes[0].number == 12 && wishes[0].wish == legacy::FileLine::Wish::Stop));
    }

    void servicesAndWhatIsOff()
    {
        Computer computer;

        computer.settings.set("self_service", *Json::parse(R"({"programs":false,"services":["Spooler"]})"));
        REQUIRE(!computer.run({ "check" })); // Windows 95 has none
        REQUIRE_MESSAGE(contains(computer.why, "self_service.services"), computer.why);
        computer.m.services = true;
        REQUIRE(computer.run({ "check" }));

        Contents contents;
        Some some;

        contents.read(computer.ini);
        contents.look(some);
        REQUIRE((contents.rows(Tab::Programs) ==
                 std::vector<Contents::Row>{ { "Spooler", "Running", "-" } })); // no programs with it
        contents.running().choose(0);
        UPDRAFT_COMPARE(contents.mainButton(Tab::Programs).title, std::string("Restart..."));
        REQUIRE((contents.endProgram(some) && contents.mainButton(Tab::Programs).title == "Restart..."));
        computer.settings.set("self_service", *Json::parse(R"({"programs":false})"));
        REQUIRE(computer.run({ "check" }));
        contents.read(computer.ini);
        contents.look(some);
        REQUIRE((contents.rows(Tab::Programs).empty() && contents.detail(Tab::Programs).title == "Turned off" &&
                 contents.mainButton(Tab::Programs).title.empty()));
        computer.m.programs = false;
        computer.settings.set("self_service", *Json::parse(R"({"programs":true})"));
        REQUIRE(!computer.run({ "check" }));

        for (const char* bad : { R"({"admin":{}})", R"({"help":1})", R"({"services":["a/b"]})" })
        {
            computer.settings.set("self_service", *Json::parse(bad));
            REQUIRE_MESSAGE(!computer.run({ "check" }), bad);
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

    // The help as text, for windows whose system has no viewer for it.
    void theHelp()
    {
        const auto topics = legacy::HelpText::topics();

        REQUIRE(topics.size() == 7);
        CHECK(topics[0].name == "updates");
        CHECK(topics[0].title == "Updates");

        for (const auto& topic : topics)
        {
            CHECK_MESSAGE(topic.text.find_first_of("*[]#") == std::string::npos, topic.text);
            CHECK(topic.text.find("DO IT\n\n") != std::string::npos);
            CHECK(topic.text.size() < 8000); // the text fields of old Macs take 32,000
        }

        CHECK(legacy::HelpText::plain("# A\n\n## See also\n\n- [**B**](help:b)\n") == "A\n\nSEE ALSO\n\n- B");
        CHECK(legacy::HelpText::plain("### Why?\n\nSo.\n\n### And?\n") == "Why?\nSo.\n\nAnd?");
        CHECK(legacy::HelpText::plain("## Do [it").find("DO IT") == 0); // whatever is written, it ends
        CHECK(topics[legacy::HelpText::of(Contents::Tab::Software)].title == "Get software");
        CHECK(topics[legacy::HelpText::of(Contents::Tab::Programs)].title == "This computer");
    }
};

UPDRAFT_CASE(TstLegacySelfService, theHelp)
UPDRAFT_CASE(TstLegacySelfService, askingForHelp)
UPDRAFT_CASE(TstLegacySelfService, aFailedCheckDoesNotLoseARequest)
UPDRAFT_CASE(TstLegacySelfService, theQuestion)
UPDRAFT_CASE(TstLegacySelfService, health)
UPDRAFT_CASE(TstLegacySelfService, theRecords)
UPDRAFT_CASE(TstLegacySelfService, programs)
UPDRAFT_CASE(TstLegacySelfService, filesPage)
UPDRAFT_CASE(TstLegacySelfService, stopsFilesFromOutside)
UPDRAFT_CASE(TstLegacySelfService, servicesAndWhatIsOff)
UPDRAFT_CASE(TstLegacySelfService, whatBelongsToWindows)
