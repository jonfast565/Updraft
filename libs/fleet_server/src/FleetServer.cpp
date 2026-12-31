#include "FleetServer.h"

#include "AbilityStore.h"

#include "AdminTermStore.h"
#include "DataCopies.h"

#include "FleetFields.h"
#include "MachineSorting.h"
#include "RolloutResults.h"
#include "updraft/accounts/OAuthAddress.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/ServiceLog.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleParser.h"

#include <cstdlib>
#include <iostream>

using updraft::base::Json;
using updraft::base::Time;
using updraft::http::HttpServer;

FleetServer::FleetServer(Options o)
    : m_opt(std::move(o))
{}

FleetServer::~FleetServer()
{
    m_http.reset();

    if (m_old)
    {
        m_old->stop();
    }

    m_updates.stop();

    {
        const std::lock_guard lock(m_lock);

        m_stopping = true; // workers and the housekeeper may still be at their last step
    }

    m_follower.reset(); // what it was fetching goes on after the next start
    m_metrics.reset();
    m_live.reset(); // its thread asks the stores
    m_desk.stop();

    if (m_oauth)
    {
        m_oauth->stop();
    }

    m_mcp.reset();
    m_accounts.reset(); // its workers finish first; what they answer goes nowhere now
    m_oauth.reset();
    m_housekeeper.reset(); // stops its thread, then writes what the record still owes
    m_alerts.reset();      // the same: it stops what is on its way
    m_audit.reset();
    m_export.reset();
    m_retention.reset();
    m_removed.reset();
    m_reports.reset();
    m_machines.reset();
    m_pending.reset();
    m_drafts.reset();
    m_commands.reset(); // the stores hold a reference to the database: they go first
    m_db.reset();
}

std::vector<std::string> FleetServer::receivedBodies() const
{
    std::lock_guard lock(m_bodiesLock);

    return m_bodies;
}

void FleetServer::clearReceivedBodies()
{
    std::lock_guard lock(m_bodiesLock);

    m_bodies.clear();
}

std::string FleetServer::databaseUrl(const Options& o)
{
    if (!o.dbUrl.empty())
    {
        return o.dbUrl;
    }

    return o.dataFile.empty() ? "sqlite::memory:" : "sqlite://" + o.dataFile;
}

std::string FleetServer::sqliteFile(const Options& o)
{
    const std::string url = databaseUrl(o);

    if (url.rfind("sqlite:", 0) != 0 || url == "sqlite::memory:")
    {
        return {};
    }

    const std::string path = url.substr(7);

    return path.rfind("//", 0) == 0 ? path.substr(2) : path;
}

std::string FleetServer::optionsProblem() const
{
    if (const std::string why = AuditExport::problem(m_opt.auditExport); !why.empty())
    {
        return why;
    }

    if (const std::string why = ReleaseFollower::problem(m_opt.follower); !why.empty())
    {
        return why;
    }

    if (const std::string why = FleetMetrics::problem(m_opt.metricsToken); !why.empty())
    {
        return why;
    }

    return OAuthDoor::problem(m_opt.mcpSignIn, m_opt.mcp, m_opt.accounts.sso);
}

bool FleetServer::start(std::string* err)
{
    if (const std::string why = optionsProblem(); !why.empty())
    {
        if (err)
        {
            *err = why;
        }

        return false;
    }

    const std::string trustFile =
        m_opt.updates.folder.empty() ? std::string() : m_opt.updates.folder + '/' + updraft::TrustFile::kName;
    if (!m_trust.start({ m_opt.rootFile, trustFile }, err))
    {
        return false;
    }

    if (!openStores(err))
    {
        return false;
    }

    startExport();

    if (!startApprovers(err) || !startDesks(err))
    {
        return false;
    }

    startLive();

    if (!startListening(err))
    {
        return false;
    }

    startHousekeeper();
    startFollower();
    return sayReady(err);
}

void FleetServer::startExport()
{
    if (!m_opt.auditExport.on())
    {
        return;
    }

    m_export = std::make_unique<AuditExport>(m_opt.auditExport);

    const auto sink = [this](const updraft::fleet::AuditEntry& entry)
    {
        m_export->offer(entry);
    };

    m_audit->setSink(sink);
    m_export->start();
}

bool FleetServer::startApprovers(std::string* err)
{
    m_approver = std::make_unique<ServerApprover>(m_trust, *m_audit, m_opt.accounts.clock);

    if (!m_approver->start(m_opt.approver, m_opt.updates.folder, Time::now(), err))
    {
        return false;
    }

    const auto entryOf = [this](const std::string& machine)
    {
        return m_register->entry(machine);
    };

    const auto machineOf = [this](const std::string& machine)
    {
        return m_machines->machine(machine, Time::now());
    };

    const auto pushEnvelope = [this](const std::string& envelope, updraft::base::TimePoint now)
    {
        std::string id;

        return push(envelope, {}, now, &id);
    };

    m_automation = std::make_unique<AutomationApprover>(*m_db, m_trust, *m_audit, *m_commands,
                                                        AutomationApprover::Around
                                                        {
                                                            entryOf,
                                                            machineOf,
                                                            pushEnvelope
                                                        });
    return m_automation->start(m_opt.automation, m_opt.approver, m_opt.updates.folder, Time::now(), err);
}

bool FleetServer::noTable(std::string* err) const
{
    if (err)
    {
        *err = "the database refused a table: " + m_db->lastError();
    }

    return false;
}

bool FleetServer::startDesks(std::string* err)
{
    m_opt.repository.follows = !m_opt.updates.folder.empty() && !m_opt.rootFile.empty();
    m_followed = std::make_unique<FollowedReleases>(*m_db);

    if (!m_followed->createTables())
    {
        return noTable(err);
    }

    m_repository = std::make_unique<Repository>(m_trust, *m_audit);
    m_repository->start(m_opt.repository, m_opt.updates.folder, m_opt.http.maxRequest);
    m_trustDesk =
        std::make_unique<TrustDesk>(*m_db, m_trust, *m_approver, *m_automation, *m_audit, m_opt.updates.folder);

    if (!m_trustDesk->createTables())
    {
        return noTable(err);
    }

    m_register = std::make_unique<MachineRegister>(*m_db, *m_approver, *m_audit);

    if (!m_register->open(err))
    {
        return false;
    }

    m_settings = std::make_unique<SettingsDesk>(*m_db, m_trust, *m_approver, *m_audit);

    if (!SettingsDesk::createTables(*m_db) || !MachineSorting::createTables(*m_db) || !Assignments::createTables(*m_db))
    {
        return noTable(err);
    }

    m_assignments = std::make_unique<Assignments>(*m_db, *m_machines, *m_audit, m_opt.updates.folder);
    m_news = std::make_unique<UpdateNews>(m_updates, *m_machines);
    return true;
}

void FleetServer::startLive()
{
    const auto mayStillWatch = [this](const std::string& account, const std::string& session)
    {
        return m_accounts->stillAllowed(updraft::accounts::Role::Viewer, account, session);
    };

    const auto isOpen = [this](const std::string& machine)
    {
        return m_register->isOpen(machine);
    };

    const auto waitsForSettings =
        [this](const std::string& machine, const std::vector<std::string>& groups, const Json& seen)
    {
        return m_settings->waitsFor(machine, groups, seen, Time::now());
    };

    const auto helpSeen = [this](const std::string& machine)
    {
        return updraft::HelpState::seen(HelpStore(*m_db).states(machine));
    };

    const auto waitsForNews = [this](const std::string& machine, const Json& seen)
    {
        return m_news->waitsFor(machine, seen);
    };

    const auto trustSeen = [this](const std::string& seen)
    {
        return m_news->trustFor(seen);
    };

    m_live = std::make_unique<LiveChannel>(m_opt.live,
                                           LiveChannel::Access
                                           {
                                               m_lock,
                                               *m_commands,
                                               mayStillWatch,
                                               isOpen,
                                               waitsForSettings,
                                               helpSeen,
                                               waitsForNews,
                                               trustSeen
                                           });

    if (m_opt.metricsToken.empty())
    {
        return;
    }

    const auto countAgents = [this]
    {
        return m_live->agents();
    };

    m_metrics = std::make_unique<FleetMetrics>(m_opt.metricsToken, m_lock, *m_db, *m_machines, countAgents);
}

bool FleetServer::startListening(std::string* err)
{
    if (!m_updates.start(m_opt.updates, m_opt.http, err))
    {
        return false;
    }

    m_news->look();

    const auto onMachineAnswer = [this](const Request& request)
    {
        return answerMachine(request);
    };

    m_old = std::make_unique<OldClients>(m_lock, *m_approver, *m_register, m_updates, m_desk, onMachineAnswer);

    if (!m_old->start(m_opt.updates.bind.empty() ? m_opt.http.bindAddress : m_opt.updates.bind, m_opt.oldClientsPort,
                      m_opt.http.proxies, err))
    {
        return false;
    }

    const auto onRequest = [this](const ResponderPtr& responder, const Request& request)
    {
        handle(responder, request);
    };

    m_http = std::make_unique<HttpServer>(m_opt.http, onRequest);
    return m_http->start(err);
}

void FleetServer::startFollower()
{
    if (!m_opt.repository.follows)
    {
        return;
    }

    const auto onChange = [this]
    {
        m_live->changed({ "software" });
    };

    auto follower = std::make_unique<ReleaseFollower>(
        m_opt.follower, ReleaseFollower::Around
        {
            m_lock,
            m_trust,
            *m_repository,
            *m_followed,
            *m_audit,
            m_opt.updates.folder,
            onChange
        });

    follower->start();

    const std::lock_guard guard(m_lock); // requests come in already

    m_follower = std::move(follower);
}

void FleetServer::startHousekeeper()
{
    const auto onHousekeeping = [this]
    {
        if (m_stopping)
        {
            return; // what follows may be gone already
        }

        recheckDesktops();
        updraft::base::ServiceLog::keepSmall();
        m_care->tick(Time::now());
        m_alerts->tick(Time::now());
        m_approver->tick(Time::now());
        m_automation->tick(Time::now());
        m_repository->tick(Time::now());
        tellOfUpdates(); // updraftctl may have written there itself
        followAssignments();
    };

    m_housekeeper = std::make_unique<Housekeeper>(m_lock, *m_retention, *m_audit, m_export.get(), onHousekeeping);
    m_housekeeper->start();
}

// "<version> <process>": whoever updates this server sees that this one listens (fleet_setup::OwnServer).
bool FleetServer::sayReady(std::string* err) const
{
    if (m_opt.readyFile.empty())
    {
        return true;
    }

    return updraft::base::Fs::writeFileAtomic(m_opt.readyFile,
                                              std::string(updraft::base::BuildVersion::text()) + " " +
                                                  std::to_string(updraft::base::Process::currentPid()) + "\n",
                                              updraft::base::Fs::Access::Private, err);
}

bool FleetServer::openStores(std::string* err)
{
    if (!openDatabase(err))
    {
        return false;
    }

    m_machines = std::make_unique<MachineStore>(*m_db);
    m_commands = std::make_unique<CommandQueue>(*m_db);
    m_pending = std::make_unique<PendingCommands>(*m_db, *m_commands, m_trust);
    m_drafts = std::make_unique<CommandDrafts>(*m_db);
    m_reports = std::make_unique<ReportStore>(*m_db, *m_machines, *m_commands);
    m_removed = std::make_unique<RemovedData>(*m_db, m_opt.retention);
    m_retention = std::make_unique<Retention>(*m_db, m_opt.retention);
    m_audit = std::make_unique<AuditLog>(*m_db, m_trust);
    makeCare();
    makeAlerts();
    m_opt.desk.offers = m_opt.live.offers; // one list for everything that stays connected

    if (!m_desk.start(m_opt.desk, m_opt.http, err))
    {
        return false;
    }

    const bool ok = m_reports->createTables(err) && m_machines->createTables(err) && m_commands->createTables(err) &&
                    m_pending->createTables(err) && m_drafts->createTables(err) && m_audit->createTables(err) &&
                    m_retention->createTables(err);
    if (!ok)
    {
        return false;
    }

    if (!TrustWatch::createTables(*m_db) || !m_alerts->open(Time::now()))
    {
        return noTable(err);
    }

    return startAccounts(err);
}

bool FleetServer::openDatabase(std::string* err)
{
    if (const std::string why = DataCopies::before(sqliteFile(m_opt), updraft::base::BuildVersion::text());
        !why.empty())
    {
        std::cerr << "note: no copy of the data from before this version: " << why << "\n";
    }

    m_db = updraft::db::Database::open(databaseUrl(m_opt), err);

    if (!m_db)
    {
        return false;
    }

    Retention::prepareStorage(*m_db);

    const std::string file = sqliteFile(m_opt);

    if (file.empty())
    {
        return true;
    }

    // It holds password hashes and authenticator secrets now: only this account reads it (main() says so when it can't
    // be).
    for (const char* part : { "", "-wal", "-shm" })
    {
        updraft::base::TrustedPath::restrictToOwner(file + part, nullptr);
    }

    return true;
}

void FleetServer::makeCare()
{
    const auto onCareChanged = [this](std::initializer_list<std::string> topics)
    {
        m_live->changed(topics);
        m_alerts->lookAgain();
    };

    m_care = std::make_unique<FleetCare>(*m_db, *m_machines, *m_audit, onCareChanged, m_opt.retention.changesDays);

    const auto onHelpChanged = [this]
    {
        m_live->helpChanged();
    };

    m_help = std::make_unique<HelpDesk>(*m_db, *m_audit, onHelpChanged, m_opt.retention.helpDays);
}

void FleetServer::makeAlerts()
{
    m_trustWatch = std::make_unique<TrustWatch>(*m_db, m_updates);

    const auto isConnected = [this](const std::string& machine)
    {
        return m_live && !m_live->transportOf(machine).empty();
    };

    const auto onAlertsChanged = [this]
    {
        if (m_live)
        {
            m_live->changed({ "alerts" });
        }
    };

    const auto collectEvents = [this]
    {
        auto all = m_help->events();

        for (auto& event : AdminTermStore(*m_db).events(Time::now()))
        {
            all.push_back(std::move(event));
        }

        for (auto& event : m_trustWatch->events(Time::now()))
        {
            all.push_back(std::move(event));
        }

        return all;
    };

    m_alerts = std::make_unique<AlertDesk>(
        *m_db, *m_machines, *m_audit, AlertDesk::Around
        {
            isConnected,
            onAlertsChanged,
            m_opt.alerts,
            collectEvents
        });
}

void FleetServer::exclusively(const std::function<void()>& f)
{
    std::lock_guard lock(m_lock);

    f();
}

Json FleetServer::message(bool ok, const std::string& text)
{
    Json json;

    json.set("message", text).set("ok", ok);
    return json;
}

void FleetServer::handle(const ResponderPtr& s, const Request& r)
{
    if (r.path == "/health")
    {
        Json json;

        s->sendJson(200, json.set("ok", true));
        return;
    }

    if (m_desk.serve(s, r) || m_updates.serve(s, r))
    {
        return;
    }

    if (r.path == "/metrics" && m_metrics && m_metrics->allowed(r))
    {
        return m_metrics->serve(s, r); // takes the lock only to count
    }

    std::lock_guard lock(m_lock);

    if (r.path.starts_with("/v1/") && handleMachine(s, r))
    {
        return;
    }

    if (r.path == "/metrics" && m_metrics)
    {
        m_audit->requestRefused(AuditLog::Refusal::Token, r.path, "wrong or missing metrics token", Time::now());
        return s->sendJson(401, message(false, "metrics token required"));
    }

    if (r.path == McpDoor::kPath && m_mcp)
    {
        return m_mcp->serve(s, r);
    }

    if (m_oauth && m_oauth->serve(s, r))
    {
        if (r.method == "POST")
        {
            m_live->changed({ "record" });
        }

        return;
    }

    if (r.path.rfind("/admin/", 0) != 0)
    {
        return s->sendJson(404, message(false, "not found"));
    }

    handleCaller(s, r, m_accounts->whoIs(r));
}

// One request of somebody who said who they are, from the console's door or a program's (McpDoor). Nothing under
// /admin/ is reached another way.
void FleetServer::handleCaller(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    m_audit->setActor(caller.kind == Caller::Kind::Nobody ? std::string() : caller.label());

    const bool goesOn = m_accounts->admit(s, r, caller);

    if (goesOn)
    {
        handleAdmitted(s, r, caller);
    }

    m_audit->setActor({});

    const bool part = r.method == "PUT" && r.path.starts_with("/admin/uploads/"); // one of thousands
    if (r.method != "GET" && !part && r.path != "/admin/live")
    {
        m_live->changed({ "record" });
    }

    if (goesOn || r.method == "GET")
    {
        return;
    }

    recheckDesktops(); // a session ended, or an account changed
    m_live->recheck();
}

void FleetServer::handleAdmitted(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    if (r.path == "/admin/live")
    {
        return m_live->serveConsole(s, r, caller.account.id, caller.session.id);
    }

    if (r.path == "/admin/audit")
    {
        return handleAudit(s, r);
    }

    if (r.path == "/admin/desk/ticket")
    {
        return handleDeskTicket(s, r, caller);
    }

    if (handleEnrolment(s, r, caller) || m_alerts->handle(s, r, caller.label()) ||
        m_help->handle(s, r, caller.label()) || handleCare(s, r, caller) || handleAssignments(s, r, caller) ||
        handleSorting(s, r, caller) || handleSigning(s, r, caller) || handleSettings(s, r, caller) ||
        handleRepository(s, r, caller))
    {
        return;
    }

    if (r.path.rfind("/admin/", 0) == 0 && r.path != "/admin/fleet" && handleAdmin(s, r, caller))
    {
        return;
    }

    if (r.path == "/admin/fleet")
    {
        return handleFleet(s, r);
    }

    s->sendJson(404, message(false, "not found"));
}

// Everything a machine sends but its first request is signed with its key: what it may do depends on who it is.
bool FleetServer::handleMachine(const ResponderPtr& s, const Request& r)
{
    const bool mine = r.path == "/v1/report" || r.path == "/v1/live" || r.path == "/v1/renew";
    if (!mine && r.path != "/v1/enrol")
    {
        return false;
    }

    if (r.method != "POST" && r.path != "/v1/live")
    {
        s->sendJson(405, message(false, "use POST"));
        return true;
    }

    const auto answer = [&s](const ServerApprover::Answer& a)
    {
        s->sendJson(a.status, a.body, { { "Cache-Control", "no-store" } });
        return true;
    };

    if (r.path != "/v1/live")
    {
        return answer(answerMachine(r));
    }

    const auto who = m_register->admit(r, Time::now());

    if (who.machine.empty())
    {
        return answer(who.answer);
    }

    handleLive(s, r, who.machine);
    return true;
}

ServerApprover::Answer FleetServer::answerMachine(const Request& r)
{
    const auto now = Time::now();

    const auto body = [&r]
    {
        return HttpServer::parseObject(r.body).value_or(Json());
    };

    if (r.path == "/v1/enrol")
    {
        return m_register->enrol(body(), now);
    }

    const auto who = m_register->admit(r, now);

    if (who.machine.empty())
    {
        return who.answer;
    }

    return r.path == "/v1/renew" ? m_register->renew(who.machine, body(), now) : takeReport(r, who.machine);
}

// Who may join, and which key each machine has (MachineRegister.h).
bool FleetServer::handleEnrolment(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    static const std::string codes = "/admin/enrolment/codes";
    static const std::string machines = "/admin/machines/";
    const auto body = r.method == "POST" ? HttpServer::parseObject(r.body).value_or(Json()) : Json();
    const auto now = Time::now();
    std::optional<ServerApprover::Answer> answer;

    if (r.path == "/admin/enrolment")
    {
        answer = m_register->list(now);

        if (oldClientsPort())
        {
            answer->body.set("old_port", std::int64_t(oldClientsPort())); // where a console sends old systems
        }
    }
    else if (r.path == codes)
    {
        answer = m_register->addCode(body, caller.label(), now);
    }
    else if (r.path.starts_with(codes + '/'))
    {
        answer = m_register->removeCode(r.path.substr(codes.size() + 1), now);
    }
    else if (r.method == "POST" && r.path.starts_with(machines))
    {
        const std::string rest = r.path.substr(machines.size());
        const std::string machine = rest.substr(0, rest.find('/'));
        const std::string what = rest.substr(std::min(rest.size(), machine.size() + 1));

        if (what == "vouch")
        {
            answer = m_register->vouch(machine, body, now);
        }

        // Whoever joins under this id next gets a certificate that the server signs, and what this machine was to get.
        const MayApprove approves = m_accounts->mayApprove(caller);
        if (what == "access" && body["access"].asString() == "again" && !approves.why.empty())
        {
            answer = { 403, Json(approves.hint).set("message", approves.why).set("ok", false) };
        }
        else if (what == "access")
        {
            answer = m_register->access(machine, body, now);
        }

        if (what == "access")
        {
            m_live->machineChanged();
        }
    }

    if (answer)
    {
        s->sendJson(answer->status, answer->body, { { "Cache-Control", "no-store" } });
    }

    return answer.has_value();
}

AccountsApi::Options FleetServer::accountOptions()
{
    AccountsApi::Options options = m_opt.accounts;
    options.https = !m_opt.http.tlsCert.empty();
    options.mcp = m_opt.mcp;

    if (!m_opt.mcpSignIn.empty())
    {
        options.signInAt = updraft::accounts::OAuthAddress::issuer(m_opt.mcpSignIn) + McpDoor::kPath;
    }

    options.events = [this, also = m_opt.accounts.events](const updraft::accounts::AccountEvent& event)
    {
        m_audit->account(event);

        if (also)
        {
            also(event);
        }
    };

    options.refused = [this](const Request& request, bool signedIn, const std::string& why)
    {
        m_audit->requestRefused(signedIn ? AuditLog::Refusal::Admin : AuditLog::Refusal::Token, request.path, why,
                                Time::now());
    };

    return options;
}

void FleetServer::exclusivelyThenRecheck(const std::function<void()>& work)
{
    const auto workAndRecheck = [this, &work]
    {
        work();
        recheckDesktops();

        if (m_live && !m_stopping)
        {
            m_live->recheck();
        }
    };

    exclusively(workAndRecheck);
}

void FleetServer::noteRefused(const Request& request, const std::string& why)
{
    m_audit->requestRefused(AuditLog::Refusal::Admin, request.path, why, Time::now());
}

bool FleetServer::startAccounts(std::string* err)
{
    const auto exclusive = [this](const std::function<void()>& work)
    {
        exclusivelyThenRecheck(work);
    };

    m_accounts = std::make_unique<AccountsApi>(*m_db, accountOptions(), exclusive);

    if (!m_opt.mcpSignIn.empty())
    {
        makeOAuthDoor();
    }

    if (m_opt.mcp)
    {
        makeMcpDoor();
    }

    return m_accounts->start(err);
}

void FleetServer::makeOAuthDoor()
{
    const auto handleUnsigned = [this](const ResponderPtr& responder, const Request& request)
    {
        handleCaller(responder, request, Caller{});
    };

    const auto exclusive = [this](const std::function<void()>& work)
    {
        exclusivelyThenRecheck(work);
    };

    const auto refused = [this](const Request& request, const std::string& why)
    {
        noteRefused(request, why);
    };

    const auto secondsNow = []
    {
        return Time::now().time_since_epoch() / std::chrono::seconds(1);
    };

    m_oauth = std::make_unique<OAuthDoor>(*m_accounts, m_opt.mcpSignIn,
                                          OAuthDoor::Around
                                          {
                                              handleUnsigned,
                                              exclusive,
                                              refused,
                                              m_opt.accounts.now ? m_opt.accounts.now : secondsNow,
                                              m_opt.clientFetch
                                          },
                                          m_opt.accounts.clock);
}

void FleetServer::makeMcpDoor()
{
    const auto handleSigned = [this](const ResponderPtr& responder, const Request& request, const Caller& caller)
    {
        handleCaller(responder, request, caller);
    };

    const auto updateFile = [this](const std::string& name)
    {
        const auto file = m_updates.find("/updates/" + name);

        return file ? updraft::base::Fs::readFile(*file, 16 << 20) : std::nullopt;
    };

    const auto refused = [this](const Request& request, const std::string& why)
    {
        noteRefused(request, why);
    };

    const auto oauthChallenge = [this](bool badToken)
    {
        return m_oauth->challenge(badToken);
    };

    m_mcp = std::make_unique<McpDoor>(*m_accounts,
                                      McpDoor::Around
                                      {
                                          handleSigned,
                                          updateFile,
                                          refused,
                                          m_oauth ? oauthChallenge : std::function<std::string(bool)>()
                                      },
                                      m_opt.accounts.clock);
}

// A screen-sharing session ends when whoever asked for it may no longer: signed out, disabled, demoted.
void FleetServer::recheckDesktops()
{
    if (m_stopping || !m_accounts)
    {
        return;
    }

    const auto stillAllowed = [this](const DeskRelay::Holder& h)
    {
        return m_accounts->stillAllowed(updraft::accounts::Role::Operator, h.account, h.session);
    };

    m_desk.recheck(stillAllowed);
}

// What the server signs, and who may (ServerApprover.h, TrustDesk.h). Who may ask was decided at the door.
bool FleetServer::handleSigning(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    static const std::string one = "/admin/requests/";
    const auto body = r.method == "POST" ? HttpServer::parseObject(r.body).value_or(Json()) : Json();
    const auto now = Time::now();
    std::optional<ServerApprover::Answer> answer;

    if (r.path == "/admin/signer")
    {
        answer = r.method == "GET"
                     ? ServerApprover::Answer{ 200, Json().set("signer", m_approver->state(now)).set("ok", true) }
                     : m_approver->replace(body["replace"].asString(), now);
    }
    else if (r.path == "/admin/policy")
    {
        answer = m_approver->changePolicy(body, caller.label(), now);
    }
    else if (r.path == "/admin/catalog")
    {
        const std::string missing = m_repository->missingIcon(body["changes"]);

        answer = missing.empty() ? m_approver->changeCatalog(body, caller.label(), now)
                                 : ServerApprover::Answer{ 400, message(false, missing) };

        if (answer->status == 200)
        {
            m_live->changed({ "software" });
        }
    }
    else if (r.path == "/admin/requests")
    {
        answer = r.method == "GET" ? m_trustDesk->round() : m_trustDesk->ask(body, caller.label(), now);
    }
    else if (r.path.starts_with(one))
    {
        answer = m_trustDesk->withdraw(r.path.substr(one.size()), now);
    }
    else if (r.path == "/admin/trust" && r.method == "POST")
    {
        answer = m_trustDesk->publish(body, now);
    }

    if (answer && r.method != "GET" && answer->status == 200)
    {
        tellOfUpdates();
    }

    if (answer)
    {
        s->sendJson(answer->status, answer->body, { { "Cache-Control", "no-store" } });
    }

    return answer.has_value();
}

void FleetServer::lookForUpdates()
{
    const std::lock_guard guard(m_lock);

    tellOfUpdates();
}

void FleetServer::tellOfUpdates()
{
    if (!m_news->look())
    {
        return;
    }

    m_live->updatesChanged();

    if (m_follower)
    {
        m_follower->look();
    }
}

// Tags and notes of machines, and what else looks after them. Tags can decide who gets which software.
bool FleetServer::handleCare(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    if (!m_care->handle(s, r, { caller.label(), m_accounts->mayApprove(caller) }))
    {
        return false;
    }

    if (r.method != "GET")
    {
        followAssignments();
    }

    return true;
}

// The machines are told by their settings, which the server signs when they ask for them.
bool FleetServer::handleAssignments(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    if (!Assignments::owns(r.path))
    {
        return false;
    }

    const auto body = r.method == "GET" ? Json() : HttpServer::parseObject(r.body).value_or(Json());
    const auto handle = m_assignments->handle(r.method, r.path, body, caller.label(), Time::now());

    if (r.method != "GET" && handle.status == 200 && r.path != "/admin/assignments/preview")
    {
        m_live->changed({ "assignments" });
        m_live->settingsChanged();
    }

    s->sendJson(handle.status, handle.body, { { "Cache-Control", "no-store" } });
    return true;
}

void FleetServer::followAssignments()
{
    if (!m_assignments->tick(Time::now()))
    {
        return;
    }

    m_live->changed({ "assignments" });
    m_live->settingsChanged();
}

// What the machines are sorted by. Their settings follow from it.
bool FleetServer::handleSorting(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    if (!MachineSorting::owns(r.path))
    {
        return false;
    }

    const bool read = r.method == "GET";
    const auto body = read ? Json() : HttpServer::parseObject(r.body).value_or(Json());
    const auto handle =
        MachineSorting(*m_db, *m_audit)
            .handle(r.method, r.path, body, caller.label(), read ? std::set<std::string>() : m_machines->known(),
                    m_accounts->mayApprove(caller), Time::now());

    if (!read && handle.status == 200)
    {
        m_live->changed({ "machines", "compliance", "sorting" });
        m_alerts->lookAgain();
        followAssignments();
        m_live->settingsChanged();
    }

    s->sendJson(handle.status, handle.body, { { "Cache-Control", "no-store" } });
    return true;
}

// Releases and icons (Repository.h), and where releases are fetched from (ReleaseFollower.h).
bool FleetServer::handleRepository(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    const auto now = Time::now();
    auto handle = std::optional<Repository::Answer>();

    if (r.path == "/admin/releases/check" || r.path == "/admin/releases/source")
    {
        handle = m_follower ? m_follower->handle(r.method, r.path, HttpServer::parseObject(r.body).value_or(Json()),
                                                 caller.label(), now)
                            : Repository::Answer
                            {
                                409, message(false, "This server hands out no updates, or has no "
                                                    "root certificate (--updates, --root).")
                            };
    }

    if (!handle)
    {
        handle = m_repository->handle(r.method, r.path, r.query.value("at"), r.body, now);
    }

    if (handle && m_follower && handle->status == 200 && r.path == "/admin/releases")
    {
        handle->body.set("followed", m_follower->state(now));
    }

    if (const auto parts = updraft::base::Text::split(r.path, '/'); handle && m_follower && handle->status == 200 &&
                                                                    r.method == "DELETE" && parts.size() == 5 &&
                                                                    parts[2] == "releases")
    {
        m_follower->removed(parts[3], parts[4]);
    }

    if (handle)
    {
        s->sendJson(handle->status, handle->body, { { "Cache-Control", "no-store" } });
    }

    return handle.has_value();
}

// What the machines are set to (SettingsDesk.h).
bool FleetServer::handleSettings(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    static const std::string all = "/admin/machine-settings";
    static const std::string one = all + "/machines/";

    if (r.path != all && !r.path.starts_with(all + '/'))
    {
        return false;
    }

    const auto body = r.method == "GET" ? Json() : HttpServer::parseObject(r.body).value_or(Json());
    const auto now = Time::now();

    ServerApprover::Answer answer
    {
        404,
        message(false, "not found")
    };

    if (r.path == all)
    {
        answer = r.method == "GET" ? m_settings->list(now) : m_settings->change(body, caller.label(), now);
    }
    else if (r.path == all + "/states")
    {
        answer = m_settings->states();
    }
    else if (r.path == all + "/waiting")
    {
        answer = m_settings->waiting(now);
    }
    else if (r.path == all + "/signed")
    {
        answer = m_settings->takeApproved(body, caller.label(), now);
    }
    else if (r.path.starts_with(one))
    {
        answer = m_settings->machine(r.path.substr(one.size()));
    }

    if (r.method != "GET" && answer.status == 200)
    {
        m_live->settingsChanged();
    }

    s->sendJson(answer.status, answer.body, { { "Cache-Control", "no-store" } });
    return true;
}

// POST /admin/desk/ticket {"session"} -> {"ticket"}: only to the one whose command asked for that session.
void FleetServer::handleDeskTicket(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    const auto body = HttpServer::parseObject(r.body);
    const std::string ticket =
        body ? m_desk.ticket((*body)["session"].asString(), { caller.account.id, caller.session.id }) : std::string();

    if (ticket.empty())
    {
        return s->sendJson(404, message(false, "you have no such desktop session"));
    }

    s->sendJson(200, Json().set("ticket", ticket).set("ok", true), { { "Cache-Control", "no-store" } });
}

// GET /admin/audit?after=N&limit=M
void FleetServer::handleAudit(const ResponderPtr& s, const Request& r)
{
    if (r.method != "GET")
    {
        return s->sendJson(405, message(false, "use GET"));
    }

    std::string why;
    const auto query = updraft::fleet::AuditQuery::parse(r.query.value("after"), r.query.value("limit"), &why);

    if (!query)
    {
        return s->sendJson(400, message(false, why));
    }

    auto page = m_audit->page(*query);

    if (!page)
    {
        return s->sendJson(500, message(false, "the server could not read its record"));
    }

    page->keptDays = m_opt.retention.auditDays.value_or(0);

    Json out = page->toJson();

    s->sendJson(200, out.set("ok", true));
}

// Agents say so in their config (report.live). What a hello says is checked like the same fields of a report.
void FleetServer::handleLive(const ResponderPtr& s, const Request& r, const std::string& machine)
{
    m_live->serveAgent(s, r, machine);
}

void FleetServer::wake(std::string_view envelope)
{
    std::string why;
    if (const auto queue = CommandQueue::open(envelope, &why))
    {
        m_live->queued(*queue);
    }
}

ServerApprover::Answer FleetServer::takeReport(const Request& r, const std::string& machine)
{
    const auto object = HttpServer::parseObject(r.body);

    if (!object || !(*object)["reports"].isArray())
    {
        return { 400, message(false, "expected {\"reports\":[...]}") };
    }

    if ((*object)["reports"].size() > 100)
    {
        return { 413, message(false, "at most 100 reports per request") };
    }

    if (m_opt.keepBodies)
    {
        std::lock_guard lock(m_bodiesLock);

        m_bodies.push_back(r.body);
    }

    Json answer = takeReports(machine, *object).set("ok", true);

    m_alerts->heard(machine, Time::now());

    if (!r.client.loopback)
    {
        m_machines->seenFrom(machine, r.client.address, Time::toIso(Time::now()));
    }

    m_live->reported(machine, *object);
    return { 200, std::move(answer) };
}

// A machine speaks for itself only: what it says about another one is left out, like anything malformed.
Json FleetServer::takeReports(const std::string& machine, const Json& sent)
{
    Json answer;
    Json reports = Json::Array{};

    for (const Json& one : sent["reports"].array())
    {
        if (one["machine"].asString() == machine)
        {
            reports.push(one);
        }
    }

    int late = 0; // about something the sweep removed: accepted, so the agent stops sending it, and not stored
    const Json current = m_removed->withoutLate(reports, &late);

    answer.set("accepted", m_reports->store(current, Time::now()) + late);

    if (sent["machine"].asString() == machine)
    {
        answerFor(machine, sent, &answer);
    }

    if (sent["trust_seen"].isString())
    {
        if (Json trust = m_updates.trustAfter(sent["trust_seen"].asString()); !trust.isNull())
        {
            answer.set("trust", std::move(trust));
        }
    }

    if (const std::string fresh = m_register->freshCertificate(machine, Time::now()); !fresh.empty())
    {
        answer.set("certificate", fresh);
    }

    return answer;
}

// What the machine gets when it speaks for itself: its settings, its commands and what goes with them.
void FleetServer::answerFor(const std::string& machine, const Json& sent, Json* answer)
{
    std::vector<std::string> groups;

    if (!MachineStore::validGroups(sent["host_groups"], &groups))
    {
        groups.clear();
    }

    AbilityStore(*m_db).store(machine, sent["lacks"]);

    const Json& seen = sent["settings_seen"];
    if (Json settings = seen.isObject() ? m_settings->forMachine(machine, groups, seen, Time::now()) : Json();
        !settings.isNull())
    {
        answer->set("settings", std::move(settings));
    }

    const Json commands = sent["commands"].isBool() && !sent["commands"].asBool()
                              ? Json(Json::Array{})
                              : m_commands->deliverable(machine, groups, CommandQueue::Seen::of(sent), Time::now());
    Json tickets = ticketsFor(commands);

    answer->set("commands", commands).set("advice", m_machines->advice(machine, Time::now()).toJson());

    if (sent["help_seen"].isString())
    {
        answer->set("help", HelpStore(*m_db).states(machine));
    }

    if (tickets.size() > 0)
    {
        answer->set("tickets", std::move(tickets));
    }
}

Json FleetServer::ticketsFor(const Json& commands)
{
    Json tickets = Json::Object{};

    for (const Json& envelope : commands.array())
    {
        std::string why;
        const auto command = CommandQueue::open(envelope.dump(), &why);
        const auto* grant = command ? command->sessionGrant() : nullptr;
        if (const std::string ticket = grant ? m_desk.machineTicket(grant->session) : std::string(); !ticket.empty())
        {
            tickets.set(grant->session, ticket);
        }
    }

    return tickets;
}

// stale_days as QString::toInt read it (surrounding spaces allowed, a sign allowed); 7 when it is not a number.
int FleetServer::staleDays(const std::string& text)
{
    const char* begin = text.c_str();
    char* end = nullptr;
    const long result = std::strtol(begin, &end, 10);

    while (end && *end == ' ')
    {
        ++end;
    }

    const bool ok = end != begin && end && *end == '\0' && result >= INT32_MIN && result <= INT32_MAX;

    return ok ? int(result) : 7;
}

void FleetServer::handleFleet(const ResponderPtr& s, const Request& r)
{
    if (r.method != "GET")
    {
        return s->sendJson(405, message(false, "use GET"));
    }

    const FleetSummary::Filter filter
    {
        r.query.value("product"),
        r.query.value("channel"),
        staleDays(r.query.value("stale_days"))
    };

    Json out = FleetSummary(*m_db).build(filter, Time::now());

    if (RetentionPolicy::limited(m_opt.retention.reportsDays))
    {
        out.set("reports_kept_days", *m_opt.retention.reportsDays);
    }

    s->sendJson(200, out.set("ok", true));
}

std::optional<bool> FleetServer::handleAdminPart(const ResponderPtr& responder, const Request& request,
                                                 const Caller& caller)
{
    const std::string& path = request.path;

    if (path == "/admin/commands")
    {
        return handleCommands(responder, request, caller);
    }

    if (path == "/admin/trust" && request.method == "GET")
    {
        // for the consoles, which check it against the root they were given
        const Json trust = m_updates.trustAfter(request.query.value("seen"));

        responder->sendJson(200, trust.isNull() ? Json(Json::Object{}) : Json().set("trust", trust));
        return true;
    }

    if (path == "/admin/pending" || path.starts_with("/admin/pending/"))
    {
        return handlePending(responder, request);
    }

    if (path == "/admin/automation" || path.starts_with("/admin/automation/"))
    {
        return handleAutomation(responder, request, caller);
    }

    if (path == "/admin/drafts" || path.starts_with("/admin/drafts/"))
    {
        return handleDrafts(responder, request, caller);
    }

    if (path == "/admin/jobs")
    {
        return handleJobs(responder, request);
    }

    if (path == "/admin/schedules")
    {
        return handleSchedules(responder, request);
    }

    if (path == "/admin/rollout")
    {
        return handleRollout(responder, request);
    }

    if (path == "/admin/desk")
    {
        return handleDesk(responder, request);
    }

    if (path.starts_with("/admin/commands/"))
    {
        return handleCommandDetail(responder, request);
    }

    if (path.starts_with("/admin/machines/") && path.find("/installs") != std::string::npos)
    {
        return handleInstallLogs(responder, request);
    }

    return std::nullopt;
}

bool FleetServer::changeRules(const ResponderPtr& responder, const Request& request)
{
    const auto object = HttpServer::parseObject(request.body);
    std::string why;
    const Json before = m_machines->rules();
    const auto exceptions = ExceptionStore(*m_db).all();

    if (!object || !(*object)["rules"].isArray() || !m_machines->setRules((*object)["rules"], &why))
    {
        const std::string reason = why.empty() ? "expected {\"rules\":[...]}" : why;

        m_audit->rulesRefused(reason, Time::now());
        responder->sendJson(400, message(false, reason));
        return false;
    }

    m_audit->rulesChanged(before, m_machines->rules(), Time::now());
    m_care->noteEnded(exceptions, Time::now());
    m_live->changed({ "rules", "compliance", "machines" });
    m_alerts->lookAgain();
    return true;
}

// The console API. Returns false for paths it does not own (the caller then answers 404).
bool FleetServer::handleAdmin(const ResponderPtr& responder, const Request& request, const Caller& caller)
{
    static const std::string machinePrefix = "/admin/machines/";

    if (const auto handled = handleAdminPart(responder, request, caller))
    {
        return *handled;
    }

    const bool machinePath =
        request.path.starts_with(machinePrefix) && FleetFields::machineId(request.path.substr(machinePrefix.size()));
    const bool known = request.path == "/admin/machines" || request.path == "/admin/rules" ||
                       request.path == "/admin/compliance" || machinePath;
    if (!known)
    {
        return false;
    }

    const bool put = request.method == "PUT";

    if (request.method != "GET" && !(put && request.path == "/admin/rules"))
    {
        responder->sendJson(405, message(false, "method not allowed"));
        return true;
    }

    if (put && !changeRules(responder, request))
    {
        return true; // it has its answer
    }

    if (request.path == "/admin/machines" && request.query.has("where"))
    {
        return handleSearch(responder, request);
    }

    bool found = true;
    Json out = adminView(request, caller, &found);

    if (!found)
    {
        responder->sendJson(404, message(false, "unknown machine"));
        return true;
    }

    responder->sendJson(200, out.set("ok", true));
    return true;
}

// /admin/machines?where=: the condition comes back as "where", so a caller can tell this server understood it.
bool FleetServer::handleSearch(const ResponderPtr& s, const Request& r) const
{
    const std::string where = r.query.value("where");
    const auto search = updraft::fleet::RuleLanguage::parseCondition(where);

    if (!search.ok())
    {
        s->sendJson(400, message(false, search.problem()));
        return true;
    }

    const Json found = m_machines->matching(search.expr, Time::now());

    s->sendJson(200, withLines(found).set("undetermined", found["undetermined"]).set("where", where).set("ok", true));
    return true;
}

// Which machines can be reached at once, and how ("live": "websocket", "sse" or "poll").
Json FleetServer::withLines(const Json& machines) const
{
    Json list = Json::Array{};

    for (Json m : machines["machines"].array())
    {
        if (const std::string transport = m_live->transportOf(m["id"].asString()); !transport.empty())
        {
            m.set("live", transport);
        }

        list.push(std::move(m));
    }

    return Json().set("machines", std::move(list));
}

Json FleetServer::adminView(const Request& r, const Caller& caller, bool* found) const
{
    const auto now = Time::now();

    if (r.path == "/admin/machines")
    {
        return withLines(m_machines->machines(now, r.query.value("facts") == "1"));
    }

    if (r.path == "/admin/compliance")
    {
        return m_machines->compliance(now);
    }

    if (r.path == "/admin/rules")
    {
        // a fix is script text, which is not for viewers
        return caller.readsScripts() ? m_machines->rules()
                                     : updraft::fleet::RuleParser::withoutScripts(m_machines->rules());
    }

    const std::string id = r.path.substr(std::string("/admin/machines/").size());
    const std::string metric = r.query.value("history");
    Json out = metric.empty() ? m_machines->machine(id, now) : m_machines->history(id, metric);
    *found = !out.isNull();

    return out;
}

bool FleetServer::handleDesk(const ResponderPtr& s, const Request& r)
{
    if (r.method != "GET")
    {
        s->sendJson(405, message(false, "use GET"));
        return true;
    }

    Json out = m_desk.describe(port());

    s->sendJson(200, out.set("ok", true));
    return true;
}

// /admin/jobs[?machine=]
bool FleetServer::handleJobs(const ResponderPtr& s, const Request& r)
{
    if (r.method != "GET")
    {
        s->sendJson(405, message(false, "use GET"));
        return true;
    }

    const std::string machine = r.query.value("machine");

    if (!machine.empty() && !FleetFields::machineId(machine))
    {
        s->sendJson(400, message(false, "machine must be a machine id"));
        return true;
    }

    Json out = m_commands->jobs(machine);

    m_removed->annotateJobs(&out);
    s->sendJson(200, out.set("ok", true));
    return true;
}

bool FleetServer::handleSchedules(const ResponderPtr& s, const Request& r)
{
    if (r.method != "GET")
    {
        s->sendJson(405, message(false, "use GET"));
        return true;
    }

    s->sendJson(200, ScheduleList(*m_db).list(Time::now(), r.query.value("ended") == "1").set("ok", true));
    return true;
}

// /admin/rollout?product=&version=&after= or ?commands=a,b
bool FleetServer::handleRollout(const ResponderPtr& s, const Request& r)
{
    if (r.method != "GET")
    {
        s->sendJson(405, message(false, "use GET"));
        return true;
    }

    const std::string product = r.query.value("product");
    const std::string version = r.query.value("version");
    const std::string commands = r.query.value("commands");
    std::int64_t after = 0;

    if (!r.query.value("after").empty() && !updraft::base::Text::toInt64(r.query.value("after"), &after))
    {
        s->sendJson(400, message(false, "after must be a number"));
        return true;
    }

    const std::vector<std::string> ids =
        commands.empty() ? std::vector<std::string>() : updraft::base::Text::split(commands, ',');

    if (ids.size() > RolloutResults::kMaxCommands || product.empty() != version.empty())
    {
        s->sendJson(400, message(false, "expected product and version, or at most 100 commands"));
        return true;
    }

    const RolloutResults results(*m_db);
    Json out =
        product.empty() ? results.commands(ids, Time::now()) : results.version(product, version, after, Time::now());

    s->sendJson(200, out.set("ok", true));
    return true;
}

// /admin/commands/<id>/machines, .../script, .../envelope, .../runs and /admin/commands/<id>/output?machine=&after=
bool FleetServer::handleCommandDetail(const ResponderPtr& s, const Request& r)
{
    const std::vector<std::string> parts =
        updraft::base::Text::split(r.path.substr(std::string("/admin/commands/").size()), '/');

    if (parts.size() != 2 || (parts[1] != "machines" && parts[1] != "output" && parts[1] != "script" &&
                              parts[1] != "envelope" && parts[1] != "runs"))
    {
        return false;
    }

    if (r.method != "GET")
    {
        s->sendJson(405, message(false, "use GET"));
        return true;
    }

    const std::string machine = r.query.value("machine");

    if ((parts[1] == "output" || (parts[1] == "runs" && !machine.empty())) && !FleetFields::machineId(machine))
    {
        s->sendJson(400, message(false, "machine must be a machine id"));
        return true;
    }

    std::int64_t after = 0;

    if (!r.query.value("after").empty() && !updraft::base::Text::toInt64(r.query.value("after"), &after))
    {
        s->sendJson(400, message(false, "after must be a number"));
        return true;
    }

    auto out = parts[1] == "machines"   ? m_commands->machines(parts[0])
               : parts[1] == "script"   ? m_commands->script(parts[0])
               : parts[1] == "runs"     ? m_commands->runs(parts[0], machine)
               : parts[1] == "envelope" ? m_commands->envelope(parts[0])
                                        : m_commands->output(parts[0], machine, after);

    if (out && parts[1] != "machines" && parts[1] != "runs")
    {
        m_audit->read(parts[1] + "-read", parts[0], parts[1] == "output" ? machine : std::string(), Time::now());
    }

    if (out && (parts[1] == "machines" || parts[1] == "output") && m_commands->automatic(parts[0]))
    {
        out->set("automatic", true);
    }

    if (!out)
    {
        out = m_removed->commandAnswer(parts[0]);
    }

    if (!out)
    {
        s->sendJson(404, message(false, "unknown command"));
        return true;
    }

    if (parts[1] == "machines")
    {
        m_removed->annotateMachines(parts[0], &*out);
    }

    if (parts[1] == "output")
    {
        m_removed->annotateOutput(parts[0], machine, &*out);
    }

    s->sendJson(200, out->set("ok", true));
    return true;
}

// /admin/machines/<id>/installs and /admin/machines/<id>/installs/<log>/output?after=
bool FleetServer::handleInstallLogs(const ResponderPtr& s, const Request& r)
{
    const std::vector<std::string> parts =
        updraft::base::Text::split(r.path.substr(std::string("/admin/machines/").size()), '/');
    const bool list = parts.size() == 2 && parts[1] == "installs";
    const bool output = parts.size() == 4 && parts[1] == "installs" && parts[3] == "output";

    if ((!list && !output) || !FleetFields::machineId(parts[0]))
    {
        return false;
    }

    if (r.method != "GET")
    {
        s->sendJson(405, message(false, "use GET"));
        return true;
    }

    std::int64_t after = 0;

    if (!r.query.value("after").empty() && !updraft::base::Text::toInt64(r.query.value("after"), &after))
    {
        s->sendJson(400, message(false, "after must be a number"));
        return true;
    }

    auto out = list ? std::optional<Json>(m_commands->installs(parts[0]))
                    : m_commands->installOutput(parts[0], parts[2], after);

    if (out && output)
    {
        m_audit->read("install-log-read", parts[2], parts[0], Time::now());
    }

    if (!out)
    {
        out = m_removed->installAnswer(parts[0], parts[2]);
    }

    if (!out)
    {
        s->sendJson(404, message(false, "unknown install log"));
        return true;
    }

    if (list)
    {
        m_removed->annotateInstalls(parts[0], &*out);
    }

    if (output)
    {
        m_removed->annotateOutput(parts[2], parts[0], &*out);
    }

    s->sendJson(200, out->set("ok", true));
    return true;
}

// /admin/pending, /admin/pending/<id>/cosign and /admin/pending/<id>/decline
bool FleetServer::handlePending(const ResponderPtr& s, const Request& r)
{
    const std::vector<std::string> parts =
        updraft::base::Text::split(r.path.substr(std::string("/admin/").size()), '/');
    const bool one = parts.size() == 3 && (parts[2] == "cosign" || parts[2] == "decline");

    if (parts.size() != 1 && !one)
    {
        return false;
    }

    const auto now = Time::now();

    if (!one && r.method == "GET")
    {
        Json out = m_pending->list(now);

        s->sendJson(200, out.set("ok", true));
        return true;
    }

    if (r.method != "POST")
    {
        s->sendJson(405, message(false, one ? "use POST" : "use GET or POST"));
        return true;
    }

    if (one && parts[2] == "decline")
    {
        const std::string denied = m_pending->envelope(parts[1]);
        const bool gone = m_pending->deny(parts[1]);

        if (gone)
        {
            m_audit->command("command-declined", denied, {}, now);
        }

        m_live->changed({ "pending", "commands" });
        s->sendJson(gone ? 200 : 404, message(gone, gone ? "declined" : "no such command is waiting"));
        return true;
    }

    const auto body = HttpServer::parseObject(r.body);
    std::string id = one ? parts[1] : std::string();
    const std::string waiting = one ? m_pending->envelope(id) : std::string();

    const std::string why = !body ? "expected a JSON object"
                            : one ? m_pending->approve(id, *body, now)
                                  : m_pending->add(*body, now, &id);
    if (!why.empty())
    {
        m_audit->commandRefused(why, now);
        s->sendJson(400, message(false, why));
        return true;
    }

    m_audit->command(one ? "command-cosigned" : "command-waiting", one ? waiting : m_pending->envelope(id),
                     one ? (*body)["key"].asString() : std::string(), now);
    s->sendJson(200, Json().set("id", id).set("ok", true));
    m_live->changed({ "pending", "commands", "command:" + id });

    if (one)
    {
        wake(waiting);
    }

    return true;
}

// /admin/drafts, /admin/drafts/<id> and /admin/drafts/<id>/decline or /sent
bool FleetServer::handleDrafts(const ResponderPtr& s, const Request& r, const Caller& by)
{
    const auto parts = updraft::base::Text::split(r.path.substr(std::string("/admin/").size()), '/');
    const std::string id = parts.size() > 1 ? parts[1] : std::string();
    const std::string verb = parts.size() == 3 ? parts[2] : std::string();
    const auto now = Time::now();

    if (r.method == "GET")
    {
        const auto out = id.empty() ? std::optional<Json>(m_drafts->list(now)) : m_drafts->state(id, now);

        s->sendJson(out ? 200 : 404, out ? Json(*out).set("ok", true) : message(false, "no such draft"));
        return true;
    }

    const Json body = HttpServer::parseObject(r.body).value_or(Json());
    if (id.empty())
    {
        std::string made;

        const std::string why = m_drafts->add(body, by.label(), now, &made);
        if (!why.empty())
        {
            s->sendJson(400, message(false, why));
            return true;
        }

        m_audit->changed("draft-made", made, Json().set("action", body["command"]["action"].asString()), now);
        s->sendJson(200, Json().set("id", made).set("ok", true));
    }
    else
    {
        const std::string command = body["command"].asString();
        const bool sent = verb == "sent";

        if (sent && !m_commands->envelope(command) && m_pending->envelope(command).empty())
        {
            s->sendJson(400, message(false, "the server has no such command"));
            return true;
        }

        if (!(sent ? m_drafts->sent(id, command, now) : m_drafts->deny(id, now)))
        {
            s->sendJson(404, message(false, "that draft doesn't wait any more"));
            return true;
        }

        m_audit->changed(sent ? "draft-sent" : "draft-declined", id,
                         sent ? Json().set("command", command) : Json(Json::Object{}), now);
        s->sendJson(200, message(true, sent ? "sent" : "declined"));
    }

    m_live->changed({ "drafts" });
    return true;
}

bool FleetServer::handleCommands(const ResponderPtr& s, const Request& r, const Caller& by)
{
    const auto now = Time::now();

    if (r.method == "GET")
    {
        Json out = m_commands->list(now);

        m_automation->mark(&out, by.readsScripts());

        if (RetentionPolicy::limited(m_opt.retention.commandsDays))
        {
            out.set("kept_days", *m_opt.retention.commandsDays);
        }

        s->sendJson(200, out.set("ok", true));
        return true;
    }

    if (r.method != "POST")
    {
        s->sendJson(405, message(false, "use GET or POST"));
        return true;
    }

    std::string id;

    const std::string why = push(r.body, { by.account.id, by.session.id }, now, &id);
    if (!why.empty())
    {
        m_audit->commandRefused(why, now);
        s->sendJson(400, message(false, why));
        return true;
    }

    s->sendJson(200, Json().set("id", id).set("ok", true));
    return true;
}

std::string FleetServer::push(const std::string& envelope, const DeskRelay::Holder& holder,
                              updraft::base::TimePoint now, std::string* id)
{
    std::string why;

    // The relay must have room before a machine can be told to come to it, and gives a place only to a queued command.
    // Requests are handled one at a time, so nothing comes between.
    const auto queue = CommandQueue::open(envelope, &why);

    if (queue && m_trust.now().file())
    {
        why = m_trust.approversOf(*updraft::fleet::CommandEnvelope::parse(envelope), now)
                  .error; // no machine would take it
    }

    if (queue && why.empty())
    {
        why = m_desk.refusal(*queue, now);
    }

    if (why.empty())
    {
        why = m_commands->enqueue(envelope, now, id);
    }

    if (!why.empty())
    {
        return why;
    }

    m_desk.admit(*queue, holder);
    m_audit->commandPushed(envelope, now);
    m_live->changed({ "commands", "command:" + *id });
    m_live->queued(*queue);
    return {};
}

// Commands that no person signs (AutomationApprover.h). Who may ask was decided at the door.
bool FleetServer::handleAutomation(const ResponderPtr& s, const Request& r, const Caller& by)
{
    const auto parts = updraft::base::Text::split(r.path.substr(std::string("/admin/").size()), '/');
    const std::string verb = parts.size() > 1 ? parts[1] : std::string();
    const auto now = Time::now();

    if (r.method == "GET" && verb.empty())
    {
        s->sendJson(200, Json().set("automation", m_automation->state(now)).set("ok", true));
        return true;
    }

    if (r.method == "GET")
    {
        const std::string machine = r.query.value("machine");
        std::int64_t after = 0;

        if (!FleetFields::machineId(machine))
        {
            s->sendJson(400, message(false, "machine must be a machine id"));
            return true;
        }

        if (!r.query.value("after").empty() &&
            (!updraft::base::Text::toInt64(r.query.value("after"), &after) || after < 0))
        {
            s->sendJson(400, message(false, "after must be a number"));
            return true;
        }

        auto out = m_automation->output(parts[2], machine, after);

        if (!out)
        {
            s->sendJson(404, message(false, "automation approved no such command"));
            return true;
        }

        m_audit->read("output-read", parts[2], machine, now);
        m_removed->annotateOutput(parts[2], machine, &*out);
        s->sendJson(200, out->set("ok", true));
        return true;
    }

    const Json body = HttpServer::parseObject(r.body).value_or(Json());
    const auto a = verb == "run"      ? m_automation->run(body, by.label(), now)
                   : verb == "stop"   ? m_automation->stop(by.label(), now)
                   : verb == "resume" ? m_automation->resume(now)
                                      : m_automation->replace(body["replace"].asString(), now);

    s->sendJson(a.status, a.body);
    m_live->changed({ "automation", "commands" });
    return true;
}
