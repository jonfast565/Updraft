#include "FleetSummary.h"

#include "updraft/base/Version.h"

#include <chrono>
#include <optional>

using updraft::base::Json;
using updraft::base::Time;
using updraft::base::TimePoint;
using updraft::base::Version;

Json FleetSummary::build(const Filter& f, TimePoint now) const
{
    Products products;

    addReports(products, f);
    addSnapshots(products, f);

    const TimePoint staleBefore = now - std::chrono::days(f.staleDays);

    Json out
    {
        Json::Array{}
    };

    for (const auto& [name, p] : products)
    {
        Json product = productJson(name, p, f, staleBefore);
        if (!product.isNull())
        {
            out.push(std::move(product));
        }
    }

    Json result;

    result.set("products", std::move(out));
    return result;
}

void FleetSummary::addReports(Products& products, const Filter& f) const
{
    const updraft::db::Params filter = f.product.empty() ? updraft::db::Params{} : updraft::db::Params{ f.product };
    const auto rows = m_db.query(
        f.product.empty()
            ? "SELECT product, machine, version, from_version, channel, outcome, error_code, rollback, kind, received FROM reports WHERE machine NOT IN (SELECT machine FROM forgotten_machines) ORDER BY id"
            : "SELECT product, machine, version, from_version, channel, outcome, error_code, rollback, kind, received FROM reports WHERE product = ? AND machine NOT IN (SELECT machine FROM forgotten_machines) ORDER BY id",
        filter);
    for (const updraft::db::Row& q : rows.value_or(updraft::db::Rows{}))
    {
        addReport(products[q.text(0)], q);
    }
}

void FleetSummary::addReport(Product& p, const updraft::db::Row& q)
{
    Machine& machine = p.machines[q.text(1)];
    const std::string version = q.text(2);
    const std::string outcome = q.text(5);
    const std::string kind = q.text(8);

    if (machine.version.empty())
    {
        machine.version = q.text(3); // what it had before its first report
    }

    if (outcome == "succeeded")
    {
        machine.version = version;
    }

    if (!q.text(4).empty())
    {
        machine.channel = q.text(4);
    }

    machine.lastSeen = q.text(9);
    p.outcomes[outcome]++;

    const bool failed = outcome == "failed" || outcome == "rolledback";

    if (failed)
    {
        p.failures[{ version, q.text(6) }]++;
    }

    if (q.integer(7))
    {
        p.rollbacks++;
    }

    if (kind == "uninstall")
    {
        // `m` ends here: that machine no longer has the product
        if (outcome == "succeeded")
        {
            p.machines.erase(q.text(1));
        }

        return;
    }

    if (kind == "rollback" || outcome == "awaiting-approval")
    {
        return;
    }

    auto& attempt = p.attempts[version];

    attempt.first++;

    if (failed)
    {
        attempt.second++;
    }
}

// The snapshots: what a machine has right now is more current than the last install it reported.
void FleetSummary::addSnapshots(Products& products, const Filter& f) const
{
    const updraft::db::Params filter = f.product.empty() ? updraft::db::Params{} : updraft::db::Params{ f.product };
    const auto rows = m_db.query(
        f.product.empty()
            ? "SELECT product, machine, installed, channel, ready, ready_reason, install_at, received FROM machine_state WHERE product <> ''"
            : "SELECT product, machine, installed, channel, ready, ready_reason, install_at, received FROM machine_state WHERE product = ?",
        filter);
    for (const updraft::db::Row& q : rows.value_or(updraft::db::Rows{}))
    {
        Product& product = products[q.text(0)];
        Machine& machine = product.machines[q.text(1)];

        if (!q.text(2).empty())
        {
            machine.version = q.text(2);
        }

        if (!q.text(3).empty())
        {
            machine.channel = q.text(3);
        }

        if (machine.lastSeen.empty() || q.text(7) > machine.lastSeen)
        {
            machine.lastSeen = q.text(7);
        }

        if (!q.text(4).empty())
        {
            product.ready.push_back({ q.text(4), q.text(5), q.text(6), q.text(1) });
        }
    }
}

int FleetSummary::machinesJson(const Product& p, const Filter& f, TimePoint staleBefore, Json* versions, Json* stale)
{
    std::map<std::string, int> counts;
    int count = 0;

    for (const auto& [id, m] : p.machines)
    {
        if (!f.channel.empty() && m.channel != f.channel)
        {
            continue;
        }

        ++count;
        counts[m.version.empty() ? "(none)" : m.version]++;

        const auto seen = Time::parseIso(m.lastSeen);
        if (seen && *seen >= staleBefore)
        {
            continue; // an unreadable time counts as stale, as it did with Qt
        }

        Json json;

        stale->push(std::move(json.set("last_seen", m.lastSeen).set("machine", id).set("version", m.version)));
    }

    for (const auto& [v, n] : counts)
    {
        Json json;

        versions->push(std::move(json.set("machines", n).set("version", v)));
    }

    return count;
}

Json FleetSummary::failuresJson(const Product& p)
{
    Json fa
    {
        Json::Array{}
    };

    for (const auto& [key, n] : p.failures)
    {
        Json json;

        fa.push(std::move(json.set("count", n)
                              .set("error_code", key.second.empty() ? "unknown" : key.second)
                              .set("version", key.first)));
    }

    return fa;
}

Json FleetSummary::productJson(const std::string& name, const Product& p, const Filter& f, TimePoint staleBefore)
{
    Json versions
    {
        Json::Array{}
    };

    Json stale
    {
        Json::Array{}
    };

    const int count = machinesJson(p, f, staleBefore, &versions, &stale);

    if (count == 0)
    {
        return {};
    }

    Json outcomes
    {
        Json::Object{}
    };

    for (const auto& [o, n] : p.outcomes)
    {
        outcomes.set(o, n);
    }

    Json product;

    product.set("failures", failuresJson(p))
        .set("machines", count)
        .set("outcomes", std::move(outcomes))
        .set("product", name)
        .set("rollbacks", p.rollbacks)
        .set("stale", std::move(stale))
        .set("versions", std::move(versions));
    addReady(product, p, f);
    addNewest(product, p);
    return product;
}

// Downloaded and waiting, by version and why; and when they will install.
void FleetSummary::addReady(Json& product, const Product& p, const Filter& f)
{
    std::map<std::pair<std::string, std::string>, int> ready;
    std::map<std::string, int> scheduled;

    for (const Ready& r : p.ready)
    {
        const auto found = p.machines.find(r.machine);
        if (!f.channel.empty() && (found == p.machines.end() || found->second.channel != f.channel))
        {
            continue;
        }

        ready[{ r.version, r.reason }]++;

        if (!r.at.empty() && (r.reason == "scheduled" || r.reason == "window"))
        {
            scheduled[r.at]++;
        }
    }

    Json ra
    {
        Json::Array{}
    };

    Json sa
    {
        Json::Array{}
    };

    for (const auto& [key, n] : ready)
    {
        Json json;

        ra.push(std::move(json.set("machines", n).set("reason", key.second).set("version", key.first)));
    }

    for (const auto& [at, n] : scheduled)
    {
        Json json;

        sa.push(std::move(json.set("install_at", at).set("machines", n)));
    }

    if (!ready.empty())
    {
        product.set("ready", std::move(ra));
    }

    if (!scheduled.empty())
    {
        product.set("scheduled", std::move(sa));
    }
}

// How the newest version anyone tried is doing.
void FleetSummary::addNewest(Json& product, const Product& p)
{
    std::optional<Version> newest;
    std::pair<int, int> counts{ 0, 0 };

    for (const auto& [key, a] : p.attempts)
    {
        if (const auto version = Version::parse(key); version && (!newest || *newest < *version))
        {
            newest = version;
            counts = a;
        }
    }

    if (!newest)
    {
        return;
    }

    Json json;

    json.set("attempts", counts.first)
        .set("failed", counts.second)
        .set("failure_rate", counts.first ? double(counts.second) / counts.first : 0.0)
        .set("version", newest->toString());
    product.set("newest", std::move(json));
}
