// What the console waits for, on a fleet of a thousand machines: the answers are checked against the tables themselves,
// and how long each took is written down with UPDRAFT_TIMES=1. UPDRAFT_ANSWERS=<dir> keeps the answers, to compare them
// with another version's.
#include "../../apps/updraft-fleet-server/AlertDesk.h"
#include "../../apps/updraft-fleet-server/FleetSummary.h"
#include "Fleet.h"
#include "Store.h"

#include <algorithm>
#include <cstdio>
#include <map>

using namespace updraft;
using base::Json;
using test::Store;

class TstFleetSize
{
public:
    void theAnswersAreWhatTheTablesSay()
    {
        for (const std::string& url : Store::urls())
        {
            const Fleet fleet(url);

            const auto ask = [&]
            {
                return fleet.machines->machines(fleet.now);
            };

            const Json all = *Json::parse(fleet.timed("machines", ask));

            CHECK(all["machines"].size() == std::size_t(Fleet::kMachines));

            const auto listCommands = [&]
            {
                return fleet.queue->list(fleet.now);
            };

            const Json commands = *Json::parse(fleet.timed("commands", listCommands));

            const auto listCompliance = [&]
            {
                return fleet.machines->compliance(fleet.now);
            };

            fleet.timed("compliance", listCompliance);

            const auto listJobs = [&]
            {
                return fleet.queue->jobs({});
            };

            fleet.timed("jobs", listJobs);

            const auto listJobsOfOne = [&]
            {
                return fleet.queue->jobs(Fleet::id(300));
            };

            fleet.timed("jobs-of-one", listJobsOfOne);

            const auto buildSummary = [&]
            {
                return FleetSummary(*fleet.db).build({}, fleet.now);
            };

            fleet.timed("fleet", buildSummary);

            const auto listKnown = [&]
            {
                Json array = Json::Array{};

                for (const auto& id : fleet.machines->known())
                {
                    array.push(id);
                }

                return array;
            };

            fleet.timed("known", listKnown);
            countsHold(fleet, commands);

            for (const int n : { 0, 11, 95, 300, 999 })
            {
                const auto readMachine = [&]
                {
                    return fleet.machines->machine(Fleet::id(n), fleet.now);
                };

                const Json one = *Json::parse(fleet.timed(("machine-" + std::to_string(n)).c_str(), readMachine));

                CHECK(one["compliance"] == all["machines"].array()[std::size_t(n)]["compliance"]);
                CHECK(one["products"] == all["machines"].array()[std::size_t(n)]["products"]);
            }

            CHECK(fleet.machines->machine("nobody", fleet.now).isNull());
        }
    }

    // With every rule watched and half the fleet silent: the look of each minute stays short, and tells of what the
    // tables say.
    void aLookAtTheAlertsIsShort()
    {
        const Fleet otherFleet("sqlite::memory:");
        AlertStore store(*otherFleet.db);
        fleet::AlertSettings set;
        set.contact = { true, 30, "" };

        for (int r = 0; r < Fleet::kRules; ++r)
        {
            set.rules.push_back({ "rule-" + std::to_string(r), 0 });
        }

        REQUIRE(store.save(set, "alice", otherFleet.now));

        const auto neverConnected = [](const std::string&)
        {
            return false;
        };

        const auto ignoreChange = [] {};
        AlertDesk desk(*otherFleet.db, *otherFleet.machines, *otherFleet.audit, { neverConnected, ignoreChange, {} });

        REQUIRE(desk.open(otherFleet.now));

        const auto timed = [&](const char* name, base::TimePoint at)
        {
            const auto from = std::chrono::steady_clock::now();

            desk.tick(at);

            const double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();

            if (std::getenv("UPDRAFT_TIMES"))
            {
                std::printf("%-22s %8.1f ms\n", name, ms);
            }

            return ms;
        };

        timed("alerts-first", otherFleet.now + std::chrono::minutes(1));

        std::size_t failing = 0;

        for (const auto& [machine, findings] : otherFleet.machines->findings({}, otherFleet.now))
        {
            for (const auto& one : findings)
            {
                failing += one.verdict == fleet::Verdict::Fail;
            }
        }

        CHECK(store.open().size() == std::min<std::size_t>(failing, AlertStore::kMaxOpen));

        double most = 0;

        for (int i = 2; i < 6; ++i)
        {
            desk.heard(Fleet::id(i), otherFleet.now);
            most = std::max(most, timed("alerts-quiet", otherFleet.now + std::chrono::minutes(i)));
        }

        CHECK_MESSAGE(most < 1000, most);
    }

    // One row at a time, in place of the queries that count them.
    static void countsHold(const Fleet& f, const Json& commands)
    {
        std::map<std::string, std::map<std::string, std::int64_t>> want;
        std::set<std::pair<std::string, std::string>> ended;
        const auto logs = f.db->query("SELECT machine, log, state FROM install_logs");
        const auto results =
            f.db->query("SELECT command, machine, outcome, code, COALESCE(final, 0) FROM command_results");

        REQUIRE((logs && results));

        for (const auto& r : *logs)
        {
            if (r.text(2) != "running" && r.text(2) != "paused")
            {
                ended.insert({ r.text(0), r.text(1) });
            }
        }

        for (const auto& r : *results)
        {
            const bool final = r.integer(4) != 0;
            const bool going = !final && (r.text(3) == "started" || r.text(3) == "queued" || r.text(3) == "paused");

            ++want[r.text(0)][going ? "running" : r.text(2)];
            want[r.text(0)]["open"] += r.text(2) == "applied" && !final && !ended.contains({ r.text(1), r.text(0) });
        }

        REQUIRE(commands["commands"].size() == std::size_t(Fleet::kCommands));

        for (const Json& c : commands["commands"].array())
        {
            for (const char* k : { "applied", "refused", "failed", "running", "open" })
            {
                CHECK_MESSAGE(c[k].asInt(-1) == want[c["id"].asString()][k], (c["id"].asString() + " " + k));
            }
        }
    }
};

UPDRAFT_CASE(TstFleetSize, aLookAtTheAlertsIsShort)
UPDRAFT_CASE(TstFleetSize, theAnswersAreWhatTheTablesSay)
