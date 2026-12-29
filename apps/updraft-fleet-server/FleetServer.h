// +--------------------------------------------------------------------------------------------------+
// | File:        FleetServer.h                                                                       |
// | Description: Collects fleet reports from agents and summarises them for admins.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AccountsApi.h"
#include "AlertDesk.h"
#include "Assignments.h"
#include "AuditExport.h"
#include "AuditLog.h"
#include "AutomationApprover.h"
#include "Caller.h"
#include "CommandDrafts.h"
#include "CommandQueue.h"
#include "DeskRelay.h"
#include "FleetCare.h"
#include "FleetMetrics.h"
#include "FleetSummary.h"
#include "HelpDesk.h"
#include "Housekeeper.h"
#include "LiveChannel.h"
#include "MachineRegister.h"
#include "MachineStore.h"
#include "McpDoor.h"
#include "OAuthDoor.h"
#include "OldClients.h"
#include "PendingCommands.h"
#include "ReleaseFollower.h"
#include "ReportStore.h"
#include "Repository.h"
#include "Retention.h"
#include "ScheduleList.h"
#include "ServerApprover.h"
#include "SettingsDesk.h"
#include "TrustDesk.h"
#include "TrustWatch.h"
#include "UpdateFolder.h"
#include "UpdateNews.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include "updraft/db/Database.h"

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace updraft::test
{

class TestMachines;

}

// Collects fleet reports from agents and summarises them for admins.
//
//   POST /v1/report     {"reports":[{machine, platform, agent, product, from, version, channel, kind, automatic,
//                        outcome, error_code?, rollback, ts}, ...]}    signed by that machine (model::MachineProof);
//                        what is about another one is left out
//                       -> {"ok":true,"accepted":N}. At most 100 reports per request; malformed ones are skipped.
//                       A {"type":"state", machine, platform, agent, host_groups?, products:[{product, installed,
//                       channel, install_mode, ready?, ready_reason?, install_at?}]} entry is a snapshot of one
//                       machine: it replaces that machine's previous one (what is installed now, and what is downloaded
//                       and waiting for when).
//   GET|POST /v1/live   the live channel (libs/live), signed by the machine: a WebSocket, a stream of events or a held
//   poll
//                       on which an agent hears that a command waits for it (LiveChannel.h). /admin/live is the
//                       console's.
//   GET  /admin/fleet?product=P&channel=C&stale_days=N                  (Authorization: Bearer <a session>)
//                       -> {"products":[{product, machines, versions[], outcomes{}, failures[], rollbacks, stale[],
//                       newest{},
//                          ready[{version, reason, machines}], scheduled[{install_at, machines}]}]}
//   Console API (somebody signed in): GET /admin/machines[?facts=1], GET /admin/machines/<id>[?history=<metric>],
//   GET|PUT
//   /admin/rules
//                       ({"rules":[...]} replaces all or none), GET /admin/compliance, GET /admin/jobs, GET
//                       /admin/commands/<id>/script (see CommandQueue.h). See MachineStore.h for telemetry entries.
//   Tags, notes and the rest of looking after machines: FleetCare.h. Categories and smart groups: MachineSorting.h
//   Which software is put on which machines, and answers to requests: Assignments.h
//   Signed commands (relay only, see CommandQueue.h): POST|GET /admin/commands; /v1/report may carry machine,
//   host_groups and
//                       after, and then answers with the commands addressed to that machine.
//                       It may also bring "tickets" for the relay, a newer "trust" file and the machine's
//                       "certificate".
//   GET  /admin/help, POST /admin/help/<number>: people at the machines who asked for help (HelpDesk.h)
//   POST /v1/enrol, /v1/renew: joining the fleet, and a machine's next key (MachineRegister.h)
//   GET|POST /v1/old: the same three for old systems, sealed, on a port of its own (OldClients.h)
//   GET  /admin/audit?after=N&limit=M                                  the server's own record (see AuditLog.h)
//   What the sweep removed (Retention.h) is said so: "removed" or "output_removed" {at, reason, days|cap_bytes} in
//   place of
//                       the text, "kept_days" on lists that only go back that far (reports_kept_days on /admin/fleet).
//   Commands waiting for a second signature (PendingCommands.h): GET|POST /admin/pending, POST
//   /admin/pending/<id>/cosign|decline This server's own signatures: ServerApprover.h, and commands without a person:
//   /AutomationApprover.h. Requests for certificates and the trust file: TrustDesk.h
//   GET  /admin/desk    -> {"enabled", "scheme", "port", "url"?}: where the desktop relay is (DeskRelay.h, --desk or
//   --desk-port) GET  /updates/...   -> a file of the signed update folder (UpdateFolder.h, --updates); no token
//   POST /mcp           the admin API as tools for AI clients (McpDoor.h, --mcp)
//   GET  /health
//
// Who may use /admin/: AccountsApi.h (accounts and sessions).
//
// Storage is a database (--db-url sqlite:///file or postgres://...), or one SQLite file (--data); without either the
// server keeps everything in memory.
class FleetServer
{
public:
    struct Options
    {
        updraft::http::HttpServer::Options http;
        ServerApprover::Options approver;       // off: this server signs nothing
        AutomationApprover::Options automation; // off: no command goes out that a person did not sign
        std::string dataFile;                   // "" = in memory (ignored when dbUrl is set)
        std::string dbUrl;                      // "sqlite:///path" or "postgres://..."; "" = use dataFile
        std::string readyFile;                  // written once it listens; "" = none
        bool mcp = false; // programs with a person's access key may use the admin API at /mcp (McpDoor.h)
        std::string
            // this server's public address: programs may also sign people in on a page (OAuthDoor.h); "" = access keys
            // only
            mcpSignIn;
        OAuthDoor::Fetch clientFetch; // tests: instead of fetching a program's description
        std::string metricsToken;     // opens /metrics and nothing else; "" = no /metrics
        RetentionPolicy retention;    // nothing set = everything is kept
        std::string rootFile; // the fleet's root certificate (PEM), to check signatures here too; "" = only pass on
        AuditExport::Options auditExport;
        AlertSender::Options alerts;       // limits; whom to tell is set in the console
        updraft::live::Hub::Options live;  // the live channel of agents and consoles
        DeskRelay::Options desk;           // the relay for screen sharing; off by default
        UpdateFolder::Options updates;     // the update folder, handed out to agents; off by default
        Repository::Options repository;    // ...and filled over the network; the same
        ReleaseFollower::Options follower; // ...and from GitHub, once a grant names a repository
        int oldClientsPort =
            -1; // for systems without TLS (OldClients.h), at updates.bind; -1 = none, 0 = any free port
        AccountsApi::Options accounts; // https is filled in by start()
        bool keepBodies = false;       // tests: keep every accepted POST body (receivedBodies())
    };

    explicit FleetServer(Options o);
    ~FleetServer();
    FleetServer(const FleetServer&) = delete;
    FleetServer& operator=(const FleetServer&) = delete;
    bool start(std::string* err);
    static std::string databaseUrl(const Options& o);
    static std::string sqliteFile(const Options& o); // "" for another engine or in memory

    std::uint16_t port() const { return m_http ? m_http->port() : 0; }

    const DeskRelay& desk() const { return m_desk; }

    const UpdateFolder& updates() const { return m_updates; }

    void lookForUpdates(); // the update folder was changed from outside: tells machines now and not at the next upkeep

    std::uint16_t oldClientsPort() const { return m_old ? m_old->port() : 0; }

    std::string scheme() const { return m_http ? m_http->scheme() : "http"; }

    std::vector<std::string> receivedBodies() const;
    void clearReceivedBodies();
    // Runs `f` while no request is being handled: for anything else that uses the database.
    void exclusively(const std::function<void()>& f);

    AccountsApi& accounts() { return *m_accounts; } // after start(), inside exclusively()

    AlertDesk& alerts() { return *m_alerts; } // the same

    std::string approverRequest() const { return m_approver->waiting(); } // the same; "" = its key has its certificate

private:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;
    static Json message(bool ok, const std::string& text);
    friend class updraft::test::TestMachines;
    Json takeReports(const std::string& machine, const Json& sent); // of a machine that proved who it is; the answer
    void answerFor(const std::string& machine, const Json& sent, Json* answer);
    Json ticketsFor(const Json& commands); // of the sessions these commands open
    void handle(const ResponderPtr& s, const Request& r);
    bool handleMachine(const ResponderPtr& s, const Request& r);
    ServerApprover::Answer answerMachine(const Request& r); // joining, renewing and reports, however they came
    ServerApprover::Answer takeReport(const Request& r, const std::string& machine);
    void handleLive(const ResponderPtr& s, const Request& r, const std::string& machine);
    void wake(std::string_view envelope); // tells the agents a command was queued
    void handleFleet(const ResponderPtr& s, const Request& r);
    bool handleAdmin(const ResponderPtr& responder, const Request& request, const Caller& caller);
    // The paths of handleAdmin() that have a handler of their own; nullopt for the others.
    std::optional<bool> handleAdminPart(const ResponderPtr& responder, const Request& request, const Caller& caller);
    bool changeRules(const ResponderPtr& responder, const Request& request); // false: refused, and answered
    bool handleCommandDetail(const ResponderPtr& s, const Request& r);
    bool handleInstallLogs(const ResponderPtr& s, const Request& r);
    bool handleDesk(const ResponderPtr& s, const Request& r);
    bool handleJobs(const ResponderPtr& s, const Request& r);
    bool handleSchedules(const ResponderPtr& s, const Request& r);
    bool handleRollout(const ResponderPtr& s, const Request& r);
    bool handlePending(const ResponderPtr& s, const Request& r);
    bool handleDrafts(const ResponderPtr& s, const Request& r, const Caller& by);
    std::string push(const std::string& envelope, const DeskRelay::Holder& holder, updraft::base::TimePoint now,
                     std::string* id); // the one way into the queue; "" or why not
    bool handleAutomation(const ResponderPtr& s, const Request& r, const Caller& by);
    bool handleCommands(const ResponderPtr& s, const Request& r, const Caller& by);
    void handleAudit(const ResponderPtr& s, const Request& r);
    bool handleEnrolment(const ResponderPtr& s, const Request& r, const Caller& caller);
    void handleCaller(const ResponderPtr& s, const Request& r, const Caller& caller);
    void handleAdmitted(const ResponderPtr& s, const Request& r, const Caller& caller);
    bool handleCare(const updraft::http::ResponderPtr& s, const updraft::http::Request& r, const Caller& caller);
    bool handleAssignments(const updraft::http::ResponderPtr& s, const updraft::http::Request& r, const Caller& caller);
    void followAssignments(); // what changed about the machines may change who gets what
    bool handleSorting(const updraft::http::ResponderPtr& s, const updraft::http::Request& r, const Caller& caller);
    bool handleSigning(const updraft::http::ResponderPtr& s, const updraft::http::Request& r, const Caller& caller);
    void
    tellOfUpdates(); // the machines it concerns, when the update folder has another policy, catalogue or trust file
    bool handleRepository(const ResponderPtr& s, const Request& r, const Caller& caller);
    bool handleSettings(const updraft::http::ResponderPtr& s, const updraft::http::Request& r, const Caller& caller);
    void handleDeskTicket(const ResponderPtr& s, const Request& r, const Caller& caller);
    // The steps of start(), in this order.
    std::string optionsProblem() const; // "" = they go together
    void startExport();
    bool startApprovers(std::string* err);
    bool startDesks(std::string* err);
    void startLive();
    bool startListening(std::string* err);
    void startHousekeeper();
    void startFollower();
    // The accounts and the doors that go by them, a part of openStores().
    bool startAccounts(std::string* err);
    AccountsApi::Options accountOptions();
    void makeOAuthDoor();
    void makeMcpDoor();
    // For the accounts' workers: what they do may end sessions that desktops and live lines go by.
    void exclusivelyThenRecheck(const std::function<void()>& work);
    void noteRefused(const Request& request, const std::string& why);
    void recheckDesktops();
    bool openStores(std::string* err);
    bool noTable(std::string* err) const; // says why; always false
    bool openDatabase(std::string* err);
    void makeCare();
    void makeAlerts();
    bool sayReady(std::string* err) const;
    Json withLines(const Json& machines) const;
    bool handleSearch(const ResponderPtr& s, const Request& r) const;
    Json adminView(const Request& r, const Caller& caller, bool* found) const;
    static int staleDays(const std::string& text);

    Options m_opt;
    std::mutex
        // the database and every store on it: held for each request, by a worker for its last step, and by the
        // housekeeper for one batch
        m_lock;
    bool m_stopping = false; // under m_lock: the relay and the accounts are going away
    mutable std::mutex m_bodiesLock;
    std::vector<std::string> m_bodies;
    std::unique_ptr<updraft::db::Database> m_db;
    std::unique_ptr<MachineStore> m_machines;
    std::unique_ptr<CommandQueue> m_commands;
    std::unique_ptr<PendingCommands> m_pending;
    std::unique_ptr<CommandDrafts> m_drafts;
    std::unique_ptr<ReportStore> m_reports;
    std::unique_ptr<RemovedData> m_removed;
    std::unique_ptr<Retention> m_retention;
    std::unique_ptr<AuditLog> m_audit;
    std::unique_ptr<FleetCare> m_care;
    std::unique_ptr<HelpDesk> m_help;
    std::unique_ptr<TrustWatch> m_trustWatch;
    std::unique_ptr<AlertDesk> m_alerts;
    std::unique_ptr<FleetMetrics> m_metrics; // only with a metrics token
    std::unique_ptr<AuditExport> m_export;   // null = the record is not exported
    std::unique_ptr<Housekeeper> m_housekeeper;
    UpdateFolder m_updates;
    FleetTrust m_trust;
    std::unique_ptr<ServerApprover> m_approver;
    std::unique_ptr<AutomationApprover> m_automation;
    std::unique_ptr<TrustDesk> m_trustDesk;
    std::unique_ptr<Repository> m_repository;
    std::unique_ptr<FollowedReleases> m_followed;
    std::unique_ptr<ReleaseFollower> m_follower; // null: this server follows nothing
    std::unique_ptr<MachineRegister> m_register;
    std::unique_ptr<SettingsDesk> m_settings;
    std::unique_ptr<Assignments> m_assignments;
    DeskRelay m_desk;
    std::unique_ptr<AccountsApi> m_accounts;
    std::unique_ptr<McpDoor> m_mcp;     // null: /mcp is not there
    std::unique_ptr<OAuthDoor> m_oauth; // null: with access keys only
    std::unique_ptr<UpdateNews> m_news;
    std::unique_ptr<LiveChannel> m_live;
    std::unique_ptr<OldClients> m_old;
    std::unique_ptr<updraft::http::HttpServer> m_http;
};
