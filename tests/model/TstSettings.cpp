// The settings a fleet makes for a machine: who may sign which, what a lock keeps, and the way back from bad ones.
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/base/Text.h"
#include "updraft/model/AssignedRecord.h"
#include "updraft/model/SettingsFile.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/model/Signatures.h"

#include <set>

using namespace updraft;
using base::Json;
using base::Text;
using base::Time;
using test::TestFleet;
using Part = SettingsSchema::Part;

namespace
{

const std::string kMachine(32, 'a');
const std::string kOther(32, 'b');

Json json(const char* text)
{
    return *Json::parse(text);
}

SettingsFile file(std::int64_t serial, const Json& settings, Part part = Part::Everyday)
{
    return { part, serial, kMachine, std::chrono::floor<std::chrono::seconds>(Time::now()), settings };
}

}

class TstSettings
{
public:
    void eachSettingHasOnePlace()
    {
        std::set<std::string> names;
        for (const auto& e : SettingsSchema::entries())
        {
            REQUIRE_MESSAGE(names.insert(e.path).second, e.path);

            for (const auto& other : SettingsSchema::entries())
            {
                REQUIRE_MESSAGE(!std::string(other.path).starts_with(std::string(e.path) + "."),
                                e.path); // none inside another
            }
        }

        // what could make a machine run something, or trust somebody, is no everyday setting
        for (const char* path :
        {
            "products", "terminal.shell", "collect.entries", "os_packages.upgrade", "source.url", "downloads.dir",
            "vms.templates", "external_installers.without_grant"
        })
        {
            REQUIRE_MESSAGE(SettingsSchema::find(path)->part == Part::Protected, path);
        }

        // and these are nobody's but the machine's own
        for (const char* path :
             {
                 "root_certificate", "locks", "report.url", "state_dir", "scope", "machine_id", "proxy", "github_token",
                 "swap_helper", "self_restart_command", "vms.vmcli", "source.authorization", "min_policy_serial",
                 "netboot", "ipc_name", "external_installers.products", "os_packages.allow"
             })
        {
            REQUIRE_MESSAGE(SettingsSchema::find(path) == nullptr, path);
        }
    }

    void whatIsRefused()
    {
        const auto everyday = [](const char* text)
        {
            return SettingsSchema::problem(json(text), Part::Everyday);
        };

        UPDRAFT_COMPARE(
            everyday(
                R"({"scripts":{"enabled":true,"interpreters":["sh"]},"check_interval_minutes":60,"install_mode":"ask","maintenance_window":{"from":"22:00"}})"),
            std::string());
        UPDRAFT_COMPARE(everyday("{}"), std::string());

        for (const char* bad :
             {
                 R"({"terminal":{"shell":"/bin/sh"}})", R"({"scripts":{"enabled":"yes"}})", R"({"scripts":true})",
                 R"({"scripts":{"later":1}})", R"({"check_interval_minutes":0})", R"({"check_interval_minutes":1.5})",
                 R"({"install_mode":"never"})", R"({"report":{"url":"https://x"}})", R"({"locks":[]})",
                 R"({"root_certificate":"x"})", R"({"scripts":{}})", R"({"report":{"label":"a\nb"}})", "[]", "7"
             })
        {
            REQUIRE_MESSAGE(!everyday(bad).empty(), bad);
        }

        REQUIRE(Text::contains(everyday(R"({"terminal":{"shell":"/bin/sh"}})"), "person"));
        UPDRAFT_COMPARE(SettingsSchema::problem(json(R"({"terminal":{"shell":"/bin/sh"}})"), Part::Protected),
                        std::string());
        REQUIRE(!SettingsSchema::problem(json(R"({"terminal":{"enabled":true}})"), Part::Protected).empty());
    }

    void oneOverTheOther()
    {
        const Json own = json(
            R"({"root_certificate":"R","scripts":{"enabled":false,"interpreters":["sh"]},"terminal":{"enabled":false,"shell":"/bin/zsh"}})");
        const Json fleet = json(R"({"scripts":{"enabled":true},"terminal":{"enabled":true},"keep_packages":5})");

        UPDRAFT_COMPARE(
            SettingsSchema::overlay(own, fleet).dump(),
            json(
                R"({"keep_packages":5,"root_certificate":"R","scripts":{"enabled":true,"interpreters":["sh"]},"terminal":{"enabled":true,"shell":"/bin/zsh"}})")
                .dump());
        UPDRAFT_COMPARE(
            SettingsSchema::overlay(own, fleet, { "terminal", "keep_packages" }).dump(),
            json(
                R"({"root_certificate":"R","scripts":{"enabled":true,"interpreters":["sh"]},"terminal":{"enabled":false,"shell":"/bin/zsh"}})")
                .dump());
        UPDRAFT_COMPARE(SettingsSchema::overlay(own, fleet, { "*" }).dump(), own.dump());

        for (const char* lock : { "scripts", "report", "report.telemetry", "*", "products" })
        {
            REQUIRE_MESSAGE(SettingsSchema::validLock(lock), lock);
        }

        for (const char* lock : { "script", "", "scripts.", "scripts.everything", "report.url" })
        {
            REQUIRE_MESSAGE(!SettingsSchema::validLock(lock), lock);
        }

        Json currentJson = json(R"({"report":{"wake":{"network":"a"}}})");

        SettingsSchema::set(&currentJson, "report.wake.network", Json());
        UPDRAFT_COMPARE(currentJson.dump(), std::string("{}")); // no empty shells
    }

    // Who may sign what: never the server for anything protected, and nobody for another machine.
    void whoseSignatureCounts()
    {
        TestFleet fleet;
        const std::string server = fleet.service("server", { "settings" });
        const std::string alex = fleet.person("alex", { "protected-settings" });
        const std::string sam = fleet.person("sam", { "release" });
        const std::string local = fleet.service("branch", { "settings" });
        fleet.account("branch").allMachines = false;
        fleet.account("branch").machines = { kOther };
        const Json shell = json(R"({"terminal":{"shell":"/bin/sh"}})");
        const Json on = json(R"({"terminal":{"enabled":true}})");

        const auto opened = [&](const SettingsFile& s, const std::string& key, const std::string& machine = kMachine)
        {
            const std::string text = s.dump();
            std::string why;

            return SettingsFile::open(text, Signatures::file(DocumentKind::Settings, text, key), fleet.trust(), machine,
                                      Time::now(), &why)
                       ? std::string()
                       : why;
        };

        UPDRAFT_COMPARE(opened(file(1, on), server), std::string());
        UPDRAFT_COMPARE(opened(file(1, shell, Part::Protected), alex), std::string());
        REQUIRE(!opened(file(1, shell, Part::Protected), server).empty());
        REQUIRE(!opened(file(1, shell), server).empty()); // called everyday, it still isn't
        REQUIRE(!opened(file(1, on), sam).empty());
        REQUIRE(!opened(file(1, on), local).empty());          // that server is for other machines
        REQUIRE(!opened(file(1, on), server, kOther).empty()); // another machine's

        const std::string text = file(1, on).dump();
        std::string why;

        REQUIRE(!SettingsFile::open(text, Signatures::file(DocumentKind::Policy, text, server), fleet.trust(), kMachine,
                                    Time::now(), &why)); // a signature for something else
        REQUIRE(!SettingsFile::open(text + " ", Signatures::file(DocumentKind::Settings, text, server), fleet.trust(),
                                    kMachine, Time::now(), &why));
        fleet.account("server").may = { "policy" };
        REQUIRE(!opened(file(1, on), server).empty());
    }

    // An answer of the server: what is taken, what is refused, and what only its sender could have wanted.
    void anAnswerIsTaken()
    {
        TestFleet fleet;
        const std::string server = fleet.service("server", { "settings", "software" });
        const std::string alex = fleet.person("alex", { "protected-settings" });

        const auto approvedBy = [](const SettingsFile& s, const std::string& key)
        {
            const std::string text = s.dump();

            return Json().set("file", text).set("signature", Signatures::file(DocumentKind::Settings, text, key));
        };

        SettingsKeeper keeper;
        std::string bad;

        const auto take = [&](Json::Array files)
        {
            const auto now = [&](const SettingsKeeper& with, std::string* why)
            {
                *why = "no such shell";

                return bad.empty() || !Text::contains(with.over(Json(Json::Object{})).dump(), bad);
            };

            return keeper.take(Json(std::move(files)), fleet.trust(), kMachine, Time::now(), now);
        };

        const Json on = approvedBy(file(1, json(R"({"terminal":{"enabled":true}})")), server);

        REQUIRE(!take({}).restart);
        bad = "/bin/none";

        const auto taken =
            take({ on, approvedBy(file(4, json(R"({"terminal":{"shell":"/bin/none"}})"), Part::Protected), alex) });

        REQUIRE((taken.restart && taken.trouble.size() == 1)); // one is good, whatever the other is
        UPDRAFT_COMPARE(keeper.serial(Part::Everyday), std::int64_t(1));
        UPDRAFT_COMPARE(keeper.serial(Part::Protected), std::int64_t(0));
        UPDRAFT_COMPARE(keeper.seen({})["refused"]["protected"]["why"].asString(), std::string("no such shell"));

        const std::string before = keeper.dump();

        REQUIRE((!take({ on }).restart && keeper.dump() == before)); // the same again
        REQUIRE(take({ approvedBy(file(9, json(R"({"terminal":{"enabled":false}})")), alex) }).trouble.size() ==
                1); // alex may sign the other part

        const Json newer = approvedBy(file(9, json(R"({"terminal":{"enabled":false}})")), server);

        REQUIRE(take({ newer, newer, newer, newer }).trouble.size() == 1); // more than there are parts
        UPDRAFT_COMPARE(keeper.dump(), before);
        bad = "assigned";
        REQUIRE(!take({ approvedBy(file(2, json(R"({"assigned":{}})"), Part::Software), server) })
                     .restart); // counts at once
        UPDRAFT_COMPARE(keeper.serial(Part::Software), std::int64_t(2));
    }

    void theFileIsReadBack()
    {
        std::string why;
        const auto parsed = SettingsFile::parse(file(7, json(R"({"scripts":{"enabled":true}})")).dump(), &why);

        REQUIRE_MESSAGE(parsed, why);
        UPDRAFT_COMPARE(parsed->serial, std::int64_t(7));
        UPDRAFT_COMPARE(parsed->settings.dump(), std::string(R"({"scripts":{"enabled":true}})"));

        for (
            const char* bad :
            {
                "", "{}", "[]",
                R"({"format":1,"part":"both","serial":1,"machine":"aaaaaaaa","issued":"2026-12-24T00:00:00Z","settings":{}})",
                R"({"format":1,"part":"everyday","serial":0,"machine":"aaaaaaaa","issued":"2026-12-24T00:00:00Z","settings":{}})",
                R"({"format":1,"part":"everyday","serial":1,"machine":"../x","issued":"2026-12-24T00:00:00Z","settings":{}})",
                R"({"format":1,"part":"everyday","serial":1,"machine":"aaaaaaaa","issued":"soon","settings":{}})",
                R"({"format":1,"part":"everyday","serial":1,"machine":"aaaaaaaa","issued":"2026-12-24T00:00:00Z","settings":{},"more":1})"
            })
        {
            REQUIRE_MESSAGE(!SettingsFile::parse(bad, &why), bad);
        }
    }

    void newOnesAreOnTrial()
    {
        const Json own = json(R"({"check_interval_minutes":240})");

        const auto interval = [&](const SettingsKeeper& k)
        {
            return k.over(own)["check_interval_minutes"].asInt();
        };

        const auto every = [](int minutes)
        {
            return Json().set("check_interval_minutes", minutes);
        };

        SettingsKeeper keeper;

        UPDRAFT_COMPARE(interval(keeper), std::int64_t(240));
        REQUIRE(keeper.offer(file(1, every(10))));
        REQUIRE(!keeper.offer(file(1, every(11)))); // each serial once
        REQUIRE(keeper.onTrial());
        keeper = SettingsKeeper::parse(keeper.dump()); // it restarts with them
        REQUIRE((!keeper.started() && interval(keeper) == 10));
        keeper.reached();
        REQUIRE(!keeper.onTrial());
        REQUIRE(!keeper.undo("late")); // they have proven good

        REQUIRE(keeper.offer(file(2, every(20))));
        REQUIRE(keeper.offer(
            file(1, json(R"({"terminal":{"shell":"/bin/sh"}})"), Part::Protected))); // both on trial together

        for (int i = 0; i < SettingsKeeper::kStarts; ++i)
        {
            keeper = SettingsKeeper::parse(keeper.dump());
            REQUIRE(!keeper.started());
        }

        keeper = SettingsKeeper::parse(keeper.dump());
        REQUIRE(keeper.started()); // it never got through
        UPDRAFT_COMPARE(interval(keeper), std::int64_t(10));
        UPDRAFT_COMPARE(keeper.serial(Part::Protected), std::int64_t(0));
        UPDRAFT_COMPARE(keeper.seen({})["refused"].size(), std::size_t(2)); // each part is remembered by itself
        REQUIRE(!keeper.seen({})["refused"]["everyday"]["final"].asBool());

        REQUIRE(keeper.offer(file(2, every(20)))); // perhaps the network was gone: once more
        REQUIRE(keeper.undo("again"));
        REQUIRE(!keeper.offer(file(2, every(20)))); // twice is enough
        REQUIRE(keeper.seen({})["refused"]["everyday"]["final"].asBool());
        REQUIRE(keeper.offer(file(3, every(30)))); // the next ones get their chance
        keeper.reached();
        UPDRAFT_COMPARE(interval(keeper), std::int64_t(30));

        keeper.refuse(file(4, every(5)), "no");

        const Json seen = SettingsKeeper::parse(keeper.dump()).seen({ "scripts" });

        UPDRAFT_COMPARE(seen["everyday"].asInt(), std::int64_t(3));
        UPDRAFT_COMPARE(seen["refused"]["everyday"]["serial"].asInt(), std::int64_t(4));
        UPDRAFT_COMPARE(seen["locks"][0].asString(), std::string("scripts"));
        UPDRAFT_COMPARE(interval(SettingsKeeper::parse("junk")),
                        std::int64_t(240)); // damaged: the machine's own file counts alone
    }

    // What the fleet puts on a machine is a part of its own: signed with another right, at once in force, and nothing
    // of agent.json.
    void assignedSoftware()
    {
        const Json what = json(
            R"({"assigned":{"fix":{"number":7,"required":true},"tool":{"number":8,"required":false}},"declined":["cow"]})");
        std::string why;

        UPDRAFT_COMPARE(SettingsSchema::problem(what, Part::Software), std::string());
        REQUIRE((!SettingsSchema::problem(what, Part::Everyday).empty() &&
                 !SettingsSchema::problem(json(R"({"keep_packages":3})"), Part::Software).empty()));

        for (const char* bad :
             {
                 R"({"assigned":[]})", R"({"assigned":{"../x":{"number":1,"required":true}}})",
                 R"({"assigned":{"fix":{"number":0,"required":true}}})", R"({"assigned":{"fix":{"number":1}}})",
                 R"({"assigned":{"fix":{"number":1,"required":1}}})",
                 R"({"assigned":{"fix":{"number":1,"required":true,"version":"2"}}})", R"({"assigned":{"fix":7}})",
                 R"({"declined":"cow"})", R"({"declined":[7]})"
             })
        {
            REQUIRE_MESSAGE(!SettingsSchema::problem(json(bad), Part::Software).empty(), bad);
        }

        TestFleet fleet;
        const std::string sets = fleet.service("sets", { "settings" });
        const std::string puts = fleet.service("puts", { "software" });
        const std::string text = file(1, what, Part::Software).dump();

        const auto opens = [&](const std::string& key)
        {
            return SettingsFile::open(text, Signatures::file(DocumentKind::Settings, text, key), fleet.trust(),
                                      kMachine, Time::now(), &why)
                .has_value();
        };

        REQUIRE((opens(puts) && !opens(sets)));

        const Json own = json(R"({"check_interval_minutes":240})");
        SettingsKeeper keeper;

        REQUIRE(keeper.offer(file(1, json(R"({"check_interval_minutes":10})"))));
        REQUIRE(keeper.offer(file(5, what, Part::Software)));
        REQUIRE(!keeper.offer(file(5, what, Part::Software)));
        keeper = SettingsKeeper::parse(keeper.dump());
        REQUIRE(keeper.undo("late")); // the other settings go back: this stays
        UPDRAFT_COMPARE(keeper.over(own).dump(), own.dump());

        const auto items = keeper.assigned({});

        REQUIRE((items.size() == 2 && items.at("fix") == AssignedSoftware::Item{ 7, true } &&
                 items.at("tool") == AssignedSoftware::Item{ 8, false }));
        REQUIRE((keeper.assigned({ "assigned" }).empty() &&
                 keeper.assigned({ "*" }).empty())); // the machine's owner may say no
        REQUIRE(keeper.denied() == std::vector<std::string>{ "cow" });
        UPDRAFT_COMPARE(keeper.seen({})["software"].asInt(), std::int64_t(5));
    }

    void triesAreCounted()
    {
        const AssignedSoftware::Item once
        {
            1,
            false
        };

        const AssignedSoftware::Item again
        {
            2,
            false
        };

        const AssignedSoftware::Item always
        {
            2,
            true
        };

        auto now = std::chrono::floor<std::chrono::seconds>(Time::now());
        AssignedRecord record;

        UPDRAFT_COMPARE(record.dump(), std::string());

        for (int i = 0; i < AssignedRecord::kTries; ++i)
        {
            REQUIRE(record.due("fix", once, now));
            record.trying("fix", once, now);
            record = AssignedRecord::parse(record.dump());
            REQUIRE(!record.due("fix", once, now + std::chrono::minutes(1)));
            now += AssignedRecord::kApart;
        }

        UPDRAFT_COMPARE(record.why("fix", once), std::string("failed"));
        REQUIRE((!record.due("fix", once, now) && record.due("fix", again, now))); // asked for once more
        record.here("fix", again);
        UPDRAFT_COMPARE(record.why("fix", again), std::string("removed")); // it was here, and somebody took it off
        REQUIRE((!record.due("fix", again, now) && record.due("fix", always, now))); // one that has to stay comes back
        record.trying("fix", again,
                      now + std::chrono::hours(48)); // a clock that was wrong and set back doesn't stop it for days
        REQUIRE(record.due("tool", once, now));
        record.keepOnly({ { "tool", once } });
        UPDRAFT_COMPARE(record.dump(), std::string());

        for (const char* junk : { "junk", "[]", R"({"fix":7})", R"({"fix":{"number":"x"}})" })
        {
            REQUIRE(AssignedRecord::parse(junk).due("fix", once, now));
        }
    }
};

UPDRAFT_CASE(TstSettings, eachSettingHasOnePlace)
UPDRAFT_CASE(TstSettings, whatIsRefused)
UPDRAFT_CASE(TstSettings, oneOverTheOther)
UPDRAFT_CASE(TstSettings, whoseSignatureCounts)
UPDRAFT_CASE(TstSettings, anAnswerIsTaken)
UPDRAFT_CASE(TstSettings, theFileIsReadBack)
UPDRAFT_CASE(TstSettings, newOnesAreOnTrial)
UPDRAFT_CASE(TstSettings, assignedSoftware)
UPDRAFT_CASE(TstSettings, triesAreCounted)
