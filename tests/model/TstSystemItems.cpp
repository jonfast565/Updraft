// How the operating system is to be: what an entry may say, how layers come together, and what a machine writes down
// about each.
#include "support/Test.h"
#include "updraft/base/Text.h"
#include "updraft/model/SettingsFile.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemItems.h"
#include "updraft/model/SystemRecord.h"
#include "updraft/model/SystemReport.h"
#include "updraft/model/SystemState.h"
#include "updraft/model/SystemWords.h"

using namespace updraft;
using base::Json;
using base::Text;
using Part = SettingsSchema::Part;

namespace
{

Json json(const std::string& text)
{
    std::string why;
    const auto parsed = Json::parse(text, &why);

    REQUIRE_MESSAGE(parsed, why);
    return *parsed;
}

SystemItems items(const std::string& text)
{
    std::string why;
    const auto parsedItems = SystemItems::parse(json(text), &why);

    REQUIRE_MESSAGE(parsedItems, why);
    return *parsedItems;
}

std::string refused(const std::string& text)
{
    std::string why;

    return SystemItems::parse(json(text), &why) ? "" : why.empty() ? "no reason" : why;
}

}

class TstSystemItems
{
public:
    void everythingIsRead()
    {
        const auto currentItems =
            items(R"({"apply":"keep","firewall":"on","screen_lock":"10","updates":"leave","give_back":["updates"],
            "services":{"web":{"system":"linux","service":"nginx.service","state":"running"},"spool":{"system":"windows","service":"Spooler","state":"off"},"gone":{"leave":true}},
            "files":{"motd":{"system":"linux","path":"/etc/motd","text":"Hello\n","readers":"everyone","restart":"ssh"}},
            "registry":{"theme":{"key":"SOFTWARE\\Example","name":"Dark","type":"dword","value":"1"}},
            "preferences":{"window":{"file":"com.apple.loginwindow","key":"SHOWFULLNAME","type":"yesno","value":"yes"}}})");

        REQUIRE(currentItems.apply == SystemItems::Apply::Keep);

        std::vector<std::string> ids;

        for (const auto& i : currentItems.items)
        {
            ids.push_back(i.id());
        }

        UPDRAFT_COMPARE(
            Text::join(ids, " "),
            std::string("firewall screen_lock service:spool service:web file:motd registry:theme preference:window"));
        REQUIRE((currentItems.items[1].minutes == 10 && !currentItems.items[2].running &&
                 currentItems.items[3].running && currentItems.items[4].service == "ssh" &&
                 currentItems.items[4].text == "Hello\n"));
        REQUIRE((currentItems.items[5].system == "windows" && currentItems.items[6].system == "macos" &&
                 currentItems.giveBack == std::vector<std::string>{ "updates" }));
        REQUIRE((SystemItems::parse(Json(), nullptr)->apply == SystemItems::Apply::Off));
    }

    void whatIsRefused()
    {
        for (const char* bad :
        {
            R"([])", R"({"later":1})", R"({"apply":"on"})", R"({"firewall":"off"})", R"({"firewall":true})",
            R"({"screen_lock":"0"})", R"({"screen_lock":"61"})", R"({"updates":"never"})", R"({"give_back":["files"]})",
            R"({"services":{"Web":{"system":"linux","service":"a","state":"off"}}})",
            R"({"services":{"a":{"system":"linux","service":"-a","state":"off"}}})",
            R"({"services":{"a":{"service":"a","state":"off"}}})",
            R"({"services":{"a":{"system":"linux","service":"a","state":"gone"}}})",
            R"({"services":{"a":{"leave":false}}})", R"({"services":{"a":{"leave":true,"system":"linux"}}})",
            R"({"services":[]})", R"({"files":{"a":{"system":"linux","path":"/etc/a"}}})",
            R"({"files":{"a":{"system":"linux","path":"/etc/a","text":"","mode":7}}})",
            R"({"files":{"a":{"system":"amiga","path":"/etc/a","text":""}}})",
            R"({"files":{"a":{"system":"linux","path":"/etc/a","text":"\u0000"}}})",
            R"({"files":{"a":{"system":"linux","path":"/etc/a","text":"","restart":""}}})"
        })
        {
            REQUIRE_MESSAGE(!refused(bad).empty(), bad);
        }

        // two names for one thing would take turns
        REQUIRE(Text::contains(
            refused(
                R"({"files":{"a":{"system":"windows","path":"C:\\A\\b","text":"1"},"b":{"system":"windows","path":"c:/a/B","text":"2"}}})"),
            "same"));
        REQUIRE(
            refused(
                R"({"files":{"a":{"system":"linux","path":"/A","text":"1"},"b":{"system":"linux","path":"/a","text":"2"}}})")
                .empty());

        std::string many = R"({"services":{)";

        for (int i = 0; i < 65; ++i)
        {
            many += (i ? "," : "") + std::string("\"s") + std::to_string(i) + R"(":{"system":"linux","service":"s)" +
                    std::to_string(i) + R"(","state":"off"})";
        }

        REQUIRE(!refused(many + "}}").empty());

        Json files = Json::Object{};

        for (const char* n : { "a", "b", "c", "d" })
        {
            files.set(
                n,
                Json().set("system", "linux").set("path", std::string("/") + n).set("text", std::string(15000, 'x')));
        }

        REQUIRE(Text::contains(SystemItems::listProblem("system.files", files), "48 KiB"));
    }

    void pathsStayInTheirPlace()
    {
        for (const char* good : { "/etc/motd", "/a b/c" })
        {
            UPDRAFT_COMPARE(SystemItems::pathProblem("linux", good), std::string());
        }

        for (const char* bad : { "", "/", "etc/motd", "/etc/../root/x", "/etc//x", "/etc/", "/a\nb", "C:\\x" })
        {
            REQUIRE_MESSAGE(!SystemItems::pathProblem("linux", bad).empty(), bad);
        }

        for (const char* good : { "C:\\ProgramData\\a.ini", "d:/x/y" })
        {
            UPDRAFT_COMPARE(SystemItems::pathProblem("windows", good), std::string());
        }

        for (const char* bad :
        {
            "C:\\", "C:x", "\\\\server\\share\\x", "\\\\?\\C:\\x", "C:\\a\\..\\b", "C:\\a:stream", "C:\\a.",
            "C:\\a \\b", "C:\\PROGRA~1\\x", "/etc/x"
        })
        {
            REQUIRE_MESSAGE(!SystemItems::pathProblem("windows", bad).empty(), bad);
        }

        for (const char* good : { "SOFTWARE\\Example", "system\\CurrentControlSet\\Control\\X" })
        {
            UPDRAFT_COMPARE(SystemItems::registryKeyProblem(good), std::string());
        }

        for (const char* bad :
             {
                 "", "HKLM\\SOFTWARE\\X", "SAM\\X", "SOFTWARE", "SOFTWARE\\",
                 "SYSTEM\\ControlSet001\\Services\\updraftd",
                 "SYSTEM\\CurrentControlSet\\Services\\UpdraftD\\Parameters", "SOFTWARE\\..\\X"
             })
        {
            REQUIRE_MESSAGE(!SystemItems::registryKeyProblem(bad).empty(), bad);
        }

        for (const char* bad : { "com.updraft.agent", "../x", "com.example.plist", ".x", "a/b" })
        {
            REQUIRE_MESSAGE(!SystemItems::preferenceFileProblem(bad).empty(), bad);
        }

        for (const auto& [type, value] : std::vector<std::pair<const char*, const char*>>
        {
            { "dword", "4294967296" },
            { "dword", "-1" },
            { "dword", "01" },
            { "dword", "" },
            { "bin", "x" },
            { "sz", "a\nb" }
        })
        {
            REQUIRE_MESSAGE(!SystemItems::registryValueProblem(type, value).empty(), value);
        }

        UPDRAFT_COMPARE(SystemItems::registryValueProblem("qword", "4294967296"), std::string());
    }

    void readyMadeOnesHaveNoSecondWay()
    {
        for (
            const char* bad :
            {
                R"({"registry":{"a":{"key":"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System","name":"inactivityTimeoutSecs","type":"dword","value":"0"}}})",
                R"({"registry":{"a":{"key":"SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate\\AU","name":"NoAutoUpdate","type":"dword","value":"1"}}})",
                R"({"registry":{"a":{"key":"SOFTWARE\\Policies\\Microsoft\\WindowsFirewall\\DomainProfile","name":"EnableFirewall","type":"dword","value":"0"}}})",
                R"({"preferences":{"a":{"file":"com.apple.SoftwareUpdate","key":"AutomaticCheckEnabled","type":"yesno","value":"no"}}})"
            })
        {
            REQUIRE_MESSAGE(Text::contains(refused(bad), "its own") + Text::contains(refused(bad), "their own") > 0,
                            bad);
        }
    }

    // The server may sign what makes a machine stricter, and nothing else of it.
    void whoSignsWhat()
    {
        const auto as = [](const char* text, Part part)
        {
            return SettingsSchema::problem(json(text), part);
        };

        for (const char* ready :
        {
            R"({"system":{"firewall":"on"}})", R"({"system":{"firewall":"leave"}})",
            R"({"system":{"screen_lock":"5"}})", R"({"system":{"updates":"automatic"}})"
        })
        {
            UPDRAFT_COMPARE(as(ready, Part::Everyday), std::string());
        }

        for (const char* bad :
        {
            R"({"system":{"firewall":"off"}})", R"({"system":{"screen_lock":"0"}})", R"({"system":{"updates":"off"}})"
        })
        {
            REQUIRE_MESSAGE(!as(bad, Part::Everyday).empty(), bad);
        }

        for (const char* person :
        {
            R"({"system":{"apply":"keep"}})", R"({"system":{"give_back":["firewall"]}})",
            R"({"system":{"services":{"a":{"system":"linux","service":"a","state":"off"}}}})",
            R"({"system":{"files":{"a":{"system":"linux","path":"/a","text":""}}}})", R"({"system":{"registry":{}}})",
            R"({"system":{"preferences":{}}})"
        })
        {
            REQUIRE_MESSAGE(Text::contains(as(person, Part::Everyday), "person"), person);
            UPDRAFT_COMPARE(as(person, Part::Protected), std::string());
        }

        REQUIRE(!as(R"({"system":{"give_back":["files"]}})", Part::Protected).empty());
        REQUIRE(!as(R"({"system":{"files":{"a":{"path":"/a"}}}})", Part::Protected).empty());
    }

    void layersComeTogetherByName()
    {
        const Json all = json(
            R"({"system":{"services":{"a":{"system":"linux","service":"a","state":"off"},"b":{"system":"linux","service":"b","state":"off"}}},"collect":{"entries":{"x":["/x"]}}})");
        const Json lab = json(
            R"({"system":{"services":{"b":{"leave":true},"c":{"system":"linux","service":"c","state":"off"}}},"collect":{"entries":{"y":["/y"]}}})");
        const Json both = SettingsSchema::overlay(all, lab);

        UPDRAFT_COMPARE(both["collect"].dump(),
                        std::string(R"({"entries":{"y":["/y"]}})")); // as before: the later one as a whole

        std::string why;
        const auto items = SystemItems::parse(both["system"], &why);

        REQUIRE_MESSAGE(items, why);
        REQUIRE(
            (items->items.size() == 2 && items->items[0].id() == "service:a" && items->items[1].id() == "service:c"));
        UPDRAFT_COMPARE(SettingsSchema::overlay(all, lab, { "system.services" })["system"].dump(),
                        all["system"].dump());
        UPDRAFT_COMPARE(SettingsSchema::overlay(all, lab, { "system" })["system"].dump(), all["system"].dump());
    }

    void theValueFromBeforeStays()
    {
        SystemRecord record;
        SystemItem item = items(R"({"files":{"motd":{"system":"linux","path":"/etc/motd","text":"one"}}})").items[0];

        record.begin(item, "old", 100);
        item.text = "two";
        record.begin(item, "one", 200);

        const SystemRecord again = SystemRecord::parse(record.dump());
        const auto* found = again.find("file:motd");

        REQUIRE(found);
        UPDRAFT_COMPARE(found->before.asString(), std::string("old"));
        REQUIRE((found->wanted == item.wanted() && found->tried == 200 && !found->set));
        UPDRAFT_COMPARE(again.dump(), record.dump());

        for (const char* damaged : { "", "{", "[]", R"({"entries":{"a":5}})" })
        {
            UPDRAFT_COMPARE(SystemRecord::parse(damaged).dump(), std::string());
        }
    }

    void itStopsFighting()
    {
        SystemRecord record;
        SystemItem item;
        item.name = "firewall";
        const std::int64_t day = SystemRecord::kDay;

        record.begin(item, false, 1000);

        for (int n = 0; n < SystemRecord::kFights; ++n)
        {
            REQUIRE(record.mayPutBack("firewall", 1000 + n));
        }

        record.find("firewall")->tried = 1002;
        REQUIRE(!record.mayPutBack("firewall", 1003));
        REQUIRE(
            !SystemRecord::parse(record.dump()).mayPutBack("firewall", 1000 + day / 2)); // a restart doesn't forget it
        REQUIRE(record.mayPutBack("firewall", 1002 + day));
        record.find("firewall")->tried = 5 * day;
        REQUIRE(record.mayPutBack("firewall", 2 * day)); // the clock was set back
    }

    void everyStateHasAWord()
    {
        for (const auto is :
        {
            SystemState::Is::InPlace, SystemState::Is::Differs, SystemState::Is::Failed, SystemState::Is::ChangedBack,
            SystemState::Is::Elsewhere, SystemState::Is::Impossible, SystemState::Is::Restart, SystemState::Is::Unknown
        })
        {
            REQUIRE(SystemState::of(SystemState::word(is)) == is);
        }

        REQUIRE(!SystemState::of("fine"));
    }

    void whatIsReported()
    {
        using Is = SystemState::Is;

        SystemReport report
        {
            "2026-12-26T10:00:00Z",
            {
                { "firewall", { Is::Failed, "no-rule: sshd (22/tcp)" } },
                { "service:web", { Is::InPlace, "" } },
                { "file:motd", { Is::Elsewhere, "managed" } }
            },
            {
                { "file:motd", "put-back", "" },
                { "file:motd", "set", "" }
            }
        };

        const auto back = SystemReport::read(report.toJson());

        REQUIRE(back);
        REQUIRE((back->states == report.states && back->events.size() == 1)); // a first setting is told by its state
        UPDRAFT_COMPARE(report.facts()["kept.differing"].asInt(), std::int64_t(1));
        UPDRAFT_COMPARE(report.facts()["setting.service.web.state"].asString(), std::string("in-place"));
        report.states["updates"] = { Is::Unknown, "failed" };
        UPDRAFT_COMPARE(report.facts()["kept.differing"].asString(), std::string("unknown")); // never a pass
        report.states["updates"] = { Is::Failed, "one\nline\x01 " + std::string(500, 'x') };
        REQUIRE(SystemReport::read(report.toJson())); // whatever a tool says can be sent

        for (const char* bad :
             {
                 R"({"at":"x","events":[]})", R"({"at":"x","states":{"door":{"state":"differs"}},"events":[]})",
                 R"({"at":"x","states":{"firewall":{"state":"fine"}},"events":[]})",
                 R"({"at":"x","states":{"service:":{"state":"differs"}},"events":[]})",
                 R"({"at":"x","states":{"firewall":{"state":"differs","why":"a\nb"}},"events":[]})",
                 R"({"at":"x","states":{},"events":[{"id":"firewall","what":"set"}]})",
                 R"({"at":1,"states":{},"events":[]})"
             })
        {
            REQUIRE_MESSAGE(!SystemReport::read(*base::Json::parse(bad)), bad);
        }

        for (const auto& path : { "system.firewall", "system.services", "system.files" })
        {
            UPDRAFT_COMPARE(SystemReport::below(back->states, path).size(), std::size_t(1));
        }
    }

    void whatPeopleReadAboutIt()
    {
        using Is = SystemState::Is;

        SystemReport::States states
        {
            {
                "service:a",
                { Is::InPlace, "" }
            },
            {
                "service:b",
                { Is::Failed, "no-service" }
            },
            {
                "service:c",
                { Is::InPlace, "" }
            },
            {
                "service:d",
                { Is::Impossible, "not-here" }
            }
        };

        UPDRAFT_COMPARE(SystemWords::sum(states), std::string("2 of 4 not in place"));
        UPDRAFT_COMPARE(
            base::Text::join(SystemWords::lines(states, 3), "|"),
            std::string(
                "b: Could not be set: there is no such service|d: Not possible: this system has nothing like it|and 2 more"));
        UPDRAFT_COMPARE(SystemWords::lines({ { "firewall", { Is::Failed, "no-rule: sshd (22/tcp)" } } }, 5).front(),
                        std::string("Could not be set: it would cut off sshd (22/tcp)"));
        UPDRAFT_COMPARE(SystemWords::tally({ { Is::InPlace, 40 }, { Is::Impossible, 3 }, { Is::Differs, 2 } }),
                        std::string("In place on 40, differs on 2, not possible on 3"));
        REQUIRE((SystemWords::sum({}).empty() && SystemWords::tally({}).empty() && SystemWords::lines({}, 5).empty()));
        UPDRAFT_COMPARE(SystemWords::name("preference:dock"), std::string("Preference dock"));
    }
};

UPDRAFT_CASE(TstSystemItems, everythingIsRead)
UPDRAFT_CASE(TstSystemItems, whatIsRefused)
UPDRAFT_CASE(TstSystemItems, pathsStayInTheirPlace)
UPDRAFT_CASE(TstSystemItems, readyMadeOnesHaveNoSecondWay)
UPDRAFT_CASE(TstSystemItems, whoSignsWhat)
UPDRAFT_CASE(TstSystemItems, layersComeTogetherByName)
UPDRAFT_CASE(TstSystemItems, theValueFromBeforeStays)
UPDRAFT_CASE(TstSystemItems, itStopsFighting)
UPDRAFT_CASE(TstSystemItems, everyStateHasAWord)
UPDRAFT_CASE(TstSystemItems, whatIsReported)
UPDRAFT_CASE(TstSystemItems, whatPeopleReadAboutIt)
