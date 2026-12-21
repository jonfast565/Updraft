#pragma once
#include "CommandQueue.h"
#include "FleetSummary.h"
#include "MachineStore.h"
#include "ReportStore.h"
#include "updraft/httpserver/HttpServer.h"

#include "updraft/db/Database.h"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

// Collects fleet reports from agents and summarises them for admins.
//
//   POST /v1/report     {"reports":[{machine, platform, agent, product, from, version, channel, kind, automatic,
//                        outcome, error_code?, rollback, ts}, ...]}    (Authorization: Bearer <report token>, if set)
//                       -> {"ok":true,"accepted":N}. At most 100 reports per request; malformed ones are skipped.
//                       A {"type":"state", machine, platform, agent, host_groups?, products:[{product, installed, channel,
//                       install_mode, ready?, ready_reason?, install_at?}]} entry is a snapshot of one machine: it replaces
//                       that machine's previous one (what is installed now, and what is downloaded and waiting for when).
//   GET  /admin/fleet?product=P&channel=C&stale_days=N                  (Authorization: Bearer <admin token>)
//                       -> {"products":[{product, machines, versions[], outcomes{}, failures[], rollbacks, stale[], newest{},
//                          ready[{version, reason, machines}], scheduled[{install_at, machines}]}]}
//   Console API (admin token): GET /admin/machines, GET /admin/machines/<id>[?history=<metric>], GET|PUT /admin/rules
//                       ({"rules":[...]} replaces all or none), GET /admin/compliance, GET /admin/jobs, GET /admin/commands/<id>/script (see CommandQueue.h). See MachineStore.h for telemetry entries.
//   Signed commands (relay only, see CommandQueue.h): POST|GET /admin/commands; /v1/report may carry machine, host_groups and
//                       after, and then answers with the commands addressed to that machine.
//   GET  /health
//
// Storage is a database (--db-url sqlite:///file or postgres://...), or one SQLite file (--data); without either the
// server keeps everything in memory.
class FleetServer {
public:
    struct Options {
        updraft::http::HttpServer::Options http;
        std::string dataFile;      // "" = in memory (ignored when dbUrl is set)
        std::string dbUrl;         // "sqlite:///path" or "postgres://..."; "" = use dataFile
        std::string reportToken;   // "" = anyone who can reach the server may report
        std::string adminToken;    // "" = no admin API
        bool keepBodies = false;   // tests: keep every accepted POST body (receivedBodies())
    };
    explicit FleetServer(Options o);
    ~FleetServer();
    FleetServer(const FleetServer &) = delete;
    FleetServer &operator=(const FleetServer &) = delete;
    bool start(std::string *err);
    std::uint16_t port() const { return m_http ? m_http->port() : 0; }
    std::string scheme() const { return m_http ? m_http->scheme() : "http"; }
    std::vector<std::string> receivedBodies() const;
    void clearReceivedBodies();

private:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;
    static Json message(bool ok, const std::string &text);
    void handle(const ResponderPtr &s, const Request &r);
    void handleReport(const ResponderPtr &s, const Request &r);
    void handleFleet(const ResponderPtr &s, const Request &r);
    bool handleAdmin(const ResponderPtr &s, const Request &r);
    bool handleCommandDetail(const ResponderPtr &s, const Request &r);
    bool handleInstallLogs(const ResponderPtr &s, const Request &r);
    bool handleJobs(const ResponderPtr &s, const Request &r);
    bool handleCommands(const ResponderPtr &s, const Request &r);
    Json adminView(const Request &r, bool *found) const;
    static int staleDays(const std::string &text);

    Options m_opt;
    mutable std::mutex m_bodiesLock;
    std::vector<std::string> m_bodies;
    std::unique_ptr<updraft::db::Database> m_db;
    std::unique_ptr<MachineStore> m_machines;
    std::unique_ptr<CommandQueue> m_commands;
    std::unique_ptr<ReportStore> m_reports;
    std::unique_ptr<updraft::http::HttpServer> m_http;
};
