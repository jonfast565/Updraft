// What the console waits for, on a fleet of a thousand machines: the answers are checked against the tables themselves, and how long
// each took is written down with UPDRAFT_TIMES=1. UPDRAFT_ANSWERS=<dir> keeps the answers, to compare them with another version's.
#include "AlertDesk.h"
#include "FleetSummary.h"
#include "StoreFixture.h"
#include "updraft/base/Fs.h"

#include <cstdio>
#include <map>

using namespace updraft;
using base::Json;
using test::Store;

namespace
{

constexpr int kMachines = 1000, kRules = 30, kCommands = 100;

struct Fleet : Store
{
    explicit Fleet(const std::string& url)
        : Store(url)
    {
        for (int c = 0; c < kCommands; ++c)
        {
            push(Store::command(name(c), c + 1, c % 2 ? fleet::CommandAction::Install : fleet::CommandAction::RunScript,
                                now),
                 now);
        }

        db::Transaction tx(*db);

        for (int n = 0; n < kMachines; ++n)
        {
            seed(n);
        }

        for (int c = 0; c < kCommands; ++c)
        {
            answer(c);
        }

        REQUIRE(tx.commit());
        Json rules = Json::Array{};

        for (int r = 0; r < kRules; ++r)
        {
            rules.push(*Json::parse(R"({"id":"rule-)" + std::to_string(r) + R"(","title":"Rule )" + std::to_string(r) +
                                    R"(","fact":"f)" + std::to_string(r) + R"(","op":"lt","value":90})"));
        }

        std::string why;
        REQUIRE_MESSAGE(machines->setRules(rules, &why), why);
        REQUIRE(db->execute(
            "INSERT INTO rule_exceptions(rule, machine, reason, last_day, made, made_by) VALUES ('rule-1', ?, 'known', '2027-01-01', '2026-12-01T00:00:00Z', 'olaf')",
            { id(95) }));
    }

    static std::string id(int n)
    {
        char s[33];
        std::snprintf(s, sizeof s, "%032x", n + 1);
        return s;
    }

    std::string at(int n) const { return base::Time::toIso(now - std::chrono::minutes(n)); }

    // Every tenth sends only what is installed, every eleventh only its telemetry.
    void seed(int n) const
    {
        Json facts = Json::Object{};

        for (int f = 0; f < kRules; ++f)
        {
            if ((n + f) % 50)
            {
                facts.set("f" + std::to_string(f), (n * 7 + f) % 100);
            }
        }

        if (n % 10)
        {
            REQUIRE(db->execute(
                "INSERT INTO machine_telemetry(machine, received, platform, agent, host_groups, label, hostname, interval_min, facts) VALUES (?,?,'macos-arm64','1.2.0','lab,office',?,'',240,?)",
                { id(n), at(n), "Host " + std::to_string(n), facts.dump() }));
        }

        if (n % 10 && n % 11 == 0)
        {
            return;
        }

        for (const char* p : { "alpha", "beta" })
        {
            REQUIRE(db->execute(
                "INSERT INTO machine_state(machine, product, received, platform, agent, host_groups, installed, channel, install_mode, ready) VALUES (?,?,?,'macos-arm64','1.2.0','lab',?,'stable','auto','')",
                { id(n), std::string(p), at(n + 1), std::string(n % 4 ? "2.0.0" : "1.9.0") }));
        }

        REQUIRE(db->execute("INSERT INTO machine_names(machine, label, hostname) VALUES (?,?,'')",
                            { id(n), "Named " + std::to_string(n) }));
        REQUIRE(db->execute(
            "INSERT INTO machine_about(machine, tags, note, changed, changed_by) VALUES (?,'one,two','','2026-12-01T00:00:00Z','olaf')",
            { id(n) }));

        for (int r = 0; r < 5; ++r)
        {
            REQUIRE(db->execute(
                "INSERT INTO reports(received, machine, product, version, outcome) VALUES (?,?,'alpha','2.0.0','succeeded')",
                { at(r), id(n) }));
        }
    }

    static std::string name(int command) { return "cmd-" + std::to_string(command); }

    void answer(int c) const
    {
        const std::string name = Fleet::name(c);

        if (c == 7)
        {
            return; // nobody answered
        }

        static const char* outcomes[][3] =
        {
            { "applied", "", "1" },
            { "applied", "started", "0" },
            { "failed", "exit", "1" },
            { "refused", "expired", "1" },
            { "applied", "queued", "0" },
            { "applied", "", "" }
        };

        for (int n = 0; n < kMachines; n += 1 + c % 3)
        {
            const auto& o = outcomes[(n + c) % 6];
            REQUIRE(db->execute(
                "INSERT INTO command_results(command, machine, received, outcome, code, final, exit_code) VALUES (?,?,?,?,?,?,0)",
                {
                    name, id(n), at(n % 97), std::string(o[0]), std::string(o[1]),
                    *o[2] ? db::Value(std::int64_t(*o[2] - '0')) : db::Value()
                }));

            if (c % 2 && n % 5 == 0)
            {
                REQUIRE(db->execute(
                    "INSERT INTO install_logs(machine, log, product, version, kind, state, started, updated) VALUES (?,?,'acme','1.2.3','install',?,?,?)",
                    { id(n), name, std::string(n % 2 ? "running" : "succeeded"), at(1), at(0) }));
            }

            if (n % 100 == 0)
            {
                REQUIRE(db->execute(
                    "INSERT INTO command_output(command, machine, seq, stream, data, size, received) VALUES (?,?,1,'out','x',10,?)",
                    { name, id(n), at(0) }));
            }
        }
    }

    std::string timed(const char* name, const std::function<Json()>& ask) const
    {
        const auto from = std::chrono::steady_clock::now();
        const std::string text = ask().dump();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();

        if (std::getenv("UPDRAFT_TIMES"))
        {
            std::printf("%-22s %8.1f ms  %8zu bytes\n", name, ms, text.size());
        }

        if (const char* dir = std::getenv("UPDRAFT_ANSWERS"))
        {
            REQUIRE(base::Fs::writeFileAtomic(std::string(dir) + "/" + name + ".json", text));
        }

        return text;
    }
};

} // namespace

class TstFleetSize
{
public:
    void theAnswersAreWhatTheTablesSay()
    {
        for (const std::string& url : Store::urls())
        {
            const Fleet f(url);
            const Json all = *Json::parse(f.timed("machines",
                                                  [&]
                                                  {
                                                      return f.machines->machines(f.now);
                                                  }));
            CHECK(all["machines"].size() == std::size_t(kMachines));
            const Json commands = *Json::parse(f.timed("commands",
                                                       [&]
                                                       {
                                                           return f.queue->list(f.now);
                                                       }));
            f.timed("compliance",
                    [&]
                    {
                        return f.machines->compliance(f.now);
                    });
            f.timed("jobs",
                    [&]
                    {
                        return f.queue->jobs({});
                    });
            f.timed("jobs-of-one",
                    [&]
                    {
                        return f.queue->jobs(Fleet::id(300));
                    });
            f.timed("fleet",
                    [&]
                    {
                        return FleetSummary(*f.db).build({}, f.now);
                    });
            f.timed("known",
                    [&]
                    {
                        Json o = Json::Array{};

                        for (const auto& id : f.machines->known())
                        {
                            o.push(id);
                        }

                        return o;
                    });
            countsHold(f, commands);

            for (const int n : { 0, 11, 95, 300, 999 })
            {
                const Json one = *Json::parse(f.timed(("machine-" + std::to_string(n)).c_str(),
                                                      [&]
                                                      {
                                                          return f.machines->machine(Fleet::id(n), f.now);
                                                      }));
                CHECK(one["compliance"] == all["machines"].array()[std::size_t(n)]["compliance"]);
                CHECK(one["products"] == all["machines"].array()[std::size_t(n)]["products"]);
            }

            CHECK(f.machines->machine("nobody", f.now).isNull());
        }
    }

    // With every rule watched and half the fleet silent: the look of each minute stays short, and tells of what the tables say.
    void aLookAtTheAlertsIsShort()
    {
        const Fleet f("sqlite::memory:");
        AlertStore store(*f.db);
        fleet::AlertSettings set;
        set.contact = { true, 30, "" };

        for (int r = 0; r < kRules; ++r)
        {
            set.rules.push_back({ "rule-" + std::to_string(r), 0 });
        }

        REQUIRE(store.save(set, "alice", f.now));
        AlertDesk desk(*f.db, *f.machines, *f.audit,
                       {
                           [](const std::string&)
                           {
                               return false;
                           },
                           [] {},
                           {}
                       });
        REQUIRE(desk.open(f.now));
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

        timed("alerts-first", f.now + std::chrono::minutes(1));
        std::size_t failing = 0;

        for (const auto& [machine, findings] : f.machines->findings({}, f.now))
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
            desk.heard(Fleet::id(i), f.now);
            most = std::max(most, timed("alerts-quiet", f.now + std::chrono::minutes(i)));
        }

        CHECK_MESSAGE(most < 1000, most);
    }

    // One row at a time, in place of the queries that count them.
    static void countsHold(const Fleet& f, const Json& commands)
    {
        std::map<std::string, std::map<std::string, std::int64_t>> want;
        std::set<std::pair<std::string, std::string>> ended;
        const auto logs = f.db->query("SELECT machine, log, state FROM install_logs"),
                   results =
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

        REQUIRE(commands["commands"].size() == std::size_t(kCommands));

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
