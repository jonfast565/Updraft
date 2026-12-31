#include "Fleet.h"

#include "Store.h"
#include "updraft/base/Fs.h"
#include "updraft/db/Transaction.h"

#include <cstdio>

using namespace updraft;

Fleet::Fleet(const std::string& url)
    : test::Store(url)
{
    for (int c = 0; c < kCommands; ++c)
    {
        push(test::Store::command(name(c), c + 1,
                                  c % 2 ? fleet::CommandAction::Install : fleet::CommandAction::RunScript, now),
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

    base::Json rules = base::Json::Array{};

    for (int r = 0; r < kRules; ++r)
    {
        rules.push(*base::Json::parse(R"({"id":"rule-)" + std::to_string(r) + R"(","title":"Rule )" +
                                      std::to_string(r) + R"(","fact":"f)" + std::to_string(r) +
                                      R"(","op":"lt","value":90})"));
    }

    std::string why;

    REQUIRE_MESSAGE(machines->rules().set(rules, &why), why);
    REQUIRE(db->execute(
        "INSERT INTO rule_exceptions(rule, machine, reason, last_day, made, made_by) VALUES ('rule-1', ?, 'known', '2027-01-01', '2026-12-01T00:00:00Z', 'olaf')",
        { id(95) }));
}

void Fleet::seed(int n) const
{
    base::Json facts = base::Json::Object{};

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

void Fleet::answer(int c) const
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
        const auto& outcome = outcomes[(n + c) % 6];

        REQUIRE(db->execute(
            "INSERT INTO command_results(command, machine, received, outcome, code, final, exit_code) VALUES (?,?,?,?,?,?,0)",
            {
                name, id(n), at(n % 97), std::string(outcome[0]), std::string(outcome[1]),
                *outcome[2] ? db::Value(std::int64_t(*outcome[2] - '0')) : db::Value()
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

std::string Fleet::timed(const char* name, const std::function<base::Json()>& ask) const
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
