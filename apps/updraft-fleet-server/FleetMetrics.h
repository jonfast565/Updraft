#pragma once
#include "MachineStore.h"
#include "updraft/db/Database.h"
#include "updraft/httpserver/HttpServer.h"

#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

// Numbers in the Prometheus text format, one metric at a time: its name and help once, then its samples.
class MetricsText {
public:
    using Labels = std::vector<std::pair<std::string_view, std::string>>;
    void gauge(std::string_view name, std::string_view help);
    void sample(const Labels &labels, double value);
    const std::string &text() const { return m_text; }
    static std::string escaped(std::string_view labelValue);

private:
    std::string m_name, m_text;
};

// GET /metrics for a Prometheus server: totals only. No machine, name, group, tag or note is in it, so its token (which
// opens nothing else, and which no other token replaces) can live in a monitoring system's config.
class FleetMetrics {
public:
    static constexpr std::chrono::seconds kKept{15};      // an answer is given again for this long
    static constexpr std::size_t kMaxVersions = 200;      // product versions named; the rest are counted together
    static constexpr std::size_t kMinToken = 16;

    // `lock` is the server's; it is taken only to count anew. `agents`: how many machines have a live line.
    FleetMetrics(std::string token, std::mutex &lock, updraft::db::Database &db, const MachineStore &machines, std::function<std::size_t()> agents);
    // Why a token cannot be used, "" when it can.
    static std::string problem(const std::string &token, const std::string &reportToken, const std::string &adminToken);

    bool allowed(const updraft::http::Request &r) const { return updraft::http::HttpServer::bearerMatches(r, m_token); }
    void serve(const updraft::http::ResponderPtr &s, const updraft::http::Request &r);

    std::string count() const;   // under the server's lock

private:
    void machines(MetricsText *out) const;
    void rules(MetricsText *out) const;
    void versions(MetricsText *out) const;
    void commands(MetricsText *out) const;
    double databaseBytes() const;

    std::string m_token;
    std::mutex &m_lock;
    updraft::db::Database &m_db;
    const MachineStore &m_machines;
    std::function<std::size_t()> m_agents;
    std::mutex m_answerLock;   // taken before m_lock, so that many scrapes at once count only once
    std::string m_answer;
    std::chrono::steady_clock::time_point m_counted;
};
