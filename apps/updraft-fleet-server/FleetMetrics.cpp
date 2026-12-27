#include "FleetMetrics.h"

#include "updraft/base/BuildVersion.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"

#include <cstdio>
#include <map>

using updraft::base::Json;
using updraft::base::Text;

void MetricsText::gauge(std::string_view name, std::string_view help)
{
    m_name = name;
    m_text += "# HELP " + m_name + " " + std::string(help) + "\n# TYPE " + m_name + " gauge\n";
}

void MetricsText::sample(const Labels& labels, double value)
{
    m_text += m_name;

    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        m_text += (i ? "," : "{") + std::string(labels[i].first) + "=\"" + escaped(labels[i].second) + "\"";
    }

    char number[40];
    std::snprintf(number, sizeof number, "%.0f", value); // everything here is a whole number
    m_text += (labels.empty() ? " " : "} ") + std::string(number) + "\n";
}

std::string MetricsText::escaped(std::string_view v)
{
    std::string out;

    for (const char c : v)
    {
        if (c == '\\' || c == '"')
        {
            out += '\\';
        }

        if (c == '\n')
        {
            out += "\\n";
        }
        else if (static_cast<unsigned char>(c) >= 0x20)
        {
            out += c;
        }
    }

    return out;
}

FleetMetrics::FleetMetrics(std::string token, std::mutex& lock, updraft::db::Database& db, const MachineStore& machines,
                           std::function<std::size_t()> agents)
    : m_token(std::move(token)),
      m_lock(lock),
      m_db(db),
      m_machines(machines),
      m_agents(std::move(agents))
{}

std::string FleetMetrics::problem(const std::string& token, const std::string& adminToken)
{
    if (token.empty())
    {
        return {};
    }

    if (token.size() < kMinToken)
    {
        return "the metrics token must have at least " + std::to_string(kMinToken) + " characters";
    }

    if (token == adminToken)
    {
        return "the metrics token must differ from the admin token";
    }

    return {};
}

void FleetMetrics::serve(const updraft::http::ResponderPtr& s, const updraft::http::Request& r)
{
    if (r.method != "GET")
    {
        return s->sendJson(405, Json().set("message", "use GET").set("ok", false));
    }

    const std::lock_guard answer(m_answerLock);

    const auto now = std::chrono::steady_clock::now();
    if (m_answer.empty() || now - m_counted >= kKept)
    {
        const std::lock_guard lock(m_lock);
        m_answer = count();
        m_counted = now;
    }

    s->send(200, m_answer,
            { { "Content-Type", "text/plain; version=0.0.4; charset=utf-8" }, { "Cache-Control", "no-store" } });
}

std::string FleetMetrics::count() const
{
    MetricsText out;
    out.gauge("updraft_server_info", "The fleet server's version.");
    out.sample({ { "version", updraft::base::BuildVersion::text() } }, 1);
    machines(&out);
    rules(&out);
    versions(&out);
    commands(&out);
    out.gauge("updraft_live_agents", "Machines with an open live line.");
    out.sample({}, double(m_agents()));
    out.gauge("updraft_database_bytes", "Size of the server's database.");
    out.sample({}, databaseBytes());
    return out.text();
}

void FleetMetrics::machines(MetricsText* out) const
{
    std::map<std::string, int> count
    {
        {
            "online",
            0
        },
        {
            "stale",
            0
        },
        {
            "offline",
            0
        }
    };

    const Json all = m_machines.machines(updraft::base::Time::now()); // named: the loop reads a part of it
    for (const Json& m : all["machines"].array())
    {
        ++count[Text::lower(m["presence"].asString())];
    }

    out->gauge("updraft_machines", "Machines that ever reported, by presence.");

    for (const auto& [presence, n] : count)
    {
        out->sample({ { "presence", presence } }, n);
    }
}

void FleetMetrics::rules(MetricsText* out) const
{
    out->gauge("updraft_rule_machines", "Machines each compliance rule applies to, by verdict.");

    const Json compliance = m_machines.compliance(updraft::base::Time::now());
    for (const Json& rule : compliance["rules"].array())
    {
        for (const char* verdict : { "pass", "fail", "unknown", "excepted" })
        {
            out->sample({ { "rule", rule["id"].asString() }, { "verdict", verdict } }, rule[verdict].asNumber());
        }
    }
}

void FleetMetrics::versions(MetricsText* out) const
{
    out->gauge("updraft_product_machines", "Machines with a product installed, by version.");
    const auto rows = m_db.query(
        "SELECT product, installed, COUNT(*) FROM machine_state WHERE installed IS NOT NULL AND installed <> '' GROUP BY product, installed ORDER BY 3 DESC, 1, 2");

    if (!rows)
    {
        return;
    }

    std::int64_t others = 0;

    for (std::size_t i = 0; i < rows->size(); ++i)
    {
        const updraft::db::Row& q = (*rows)[i];
        if (i < kMaxVersions)
        {
            out->sample({ { "product", q.text(0) }, { "version", q.text(1) } }, double(q.integer(2)));
        }
        else
        {
            others += q.integer(2);
        }
    }

    if (others)
    {
        out->sample({ { "product", "other" }, { "version", "other" } }, double(others));
    }
}

void FleetMetrics::commands(MetricsText* out) const
{
    out->gauge("updraft_command_results", "Results machines gave to the approved commands kept here, by outcome.");

    std::map<std::string, std::int64_t> count
    {
        {
            "applied",
            0
        },
        {
            "failed",
            0
        },
        {
            "refused",
            0
        }
    };

    const auto rows = m_db.query("SELECT outcome, COUNT(*) FROM command_results GROUP BY outcome");
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        count[q.text(0)] = q.integer(1);
    }

    for (const auto& [outcome, n] : count)
    {
        out->sample({ { "outcome", outcome } }, double(n));
    }
}

double FleetMetrics::databaseBytes() const
{
    const bool postgres = m_db.engine() == updraft::db::Engine::Postgres;
    const auto rows =
        m_db.query(postgres ? "SELECT pg_database_size(current_database())"
                            : "SELECT page_count * page_size FROM pragma_page_count(), pragma_page_size()");
    return rows && !rows->empty() ? double((*rows)[0].integer(0)) : 0;
}
