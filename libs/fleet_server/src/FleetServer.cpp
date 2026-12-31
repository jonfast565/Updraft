#include "FleetServer.h"

#include "AdminTermStore.h"
#include "DataCopies.h"

#include "HelpStore.h"
#include "MachineSorting.h"
#include "Replies.h"
#include "updraft/accounts/OAuthAddress.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/ServiceLog.h"
#include "updraft/base/TrustedPath.h"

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
    makeApis();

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

        return m_commandsApi->push(envelope, {}, now, &id);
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

// What answers the requests, once there is all that it needs
void FleetServer::makeApis()
{
    const auto oldPort = [this]
    {
        return oldClientsPort();
    };

    const auto keep = [this](const std::string& body)
    {
        const std::lock_guard lock(m_bodiesLock);

        m_bodies.push_back(body);
    };

    m_machineDoor = std::make_unique<MachineDoor>(MachineDoor::Around
    {
        *m_db,
        *m_register,
        *m_machines,
        *m_reports,
        *m_removed,
        *m_commands,
        *m_settings,
        *m_alerts,
        m_desk,
        m_updates,
        *m_live,
        m_opt.keepBodies ? keep : std::function<void(const std::string&)>()
    });
    m_machinesApi = std::make_unique<MachinesApi>(MachinesApi::Around
    {
        *m_db,
        *m_accounts,
        *m_register,
        *m_machines,
        *m_care,
        *m_assignments,
        *m_audit,
        *m_alerts,
        *m_live,
        m_opt.retention,
        oldPort
    });
    m_commandsApi = std::make_unique<CommandsApi>(CommandsApi::Around
    {
        *m_commands,
        *m_pending,
        *m_drafts,
        *m_automation,
        *m_removed,
        m_trust,
        *m_audit,
        m_desk,
        *m_live,
        m_opt.retention
    });
    m_resultsApi = std::make_unique<ResultsApi>(ResultsApi::Around
    {
        *m_db,
        *m_commands,
        *m_removed,
        *m_audit
    });
    m_signingApi = std::make_unique<SigningApi>(
        SigningApi::Around
        {
            *m_approver,
            *m_trustDesk,
            *m_settings,
            *m_repository,
            m_follower,
            *m_news,
            *m_live
        });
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
        return m_machineDoor->answer(request);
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
        m_signingApi->tellOfUpdates(); // updraftctl may have written there itself
        m_machinesApi->followAssignments();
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

    if (r.path.starts_with("/v1/") && m_machineDoor->handle(s, r))
    {
        return;
    }

    if (r.path == "/metrics" && m_metrics)
    {
        m_audit->requestRefused(AuditLog::Refusal::Token, r.path, "wrong or missing metrics token", Time::now());
        return s->sendJson(401, Replies::message(false, "metrics token required"));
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
        return s->sendJson(404, Replies::message(false, "not found"));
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

    if (m_machinesApi->handle(s, r, caller) || m_alerts->handle(s, r, caller.label()) ||
        m_help->handle(s, r, caller.label()) || m_signingApi->handle(s, r, caller) ||
        m_commandsApi->handle(s, r, caller) || m_resultsApi->handle(s, r))
    {
        return;
    }

    if (r.path == "/admin/trust" && r.method == "GET")
    {
        // for the consoles, which check it against the root they were given
        const Json trust = m_updates.trustAfter(r.query.value("seen"));

        return s->sendJson(200, trust.isNull() ? Json(Json::Object{}) : Json().set("trust", trust));
    }

    if (r.path == "/admin/desk")
    {
        return handleDesk(s, r);
    }

    s->sendJson(404, Replies::message(false, "not found"));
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

void FleetServer::lookForUpdates()
{
    const std::lock_guard guard(m_lock);

    m_signingApi->tellOfUpdates();
}

// POST /admin/desk/ticket {"session"} -> {"ticket"}: only to the one whose command asked for that session.
void FleetServer::handleDeskTicket(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    const auto body = HttpServer::parseObject(r.body);
    const std::string ticket =
        body ? m_desk.ticket((*body)["session"].asString(), { caller.account.id, caller.session.id }) : std::string();

    if (ticket.empty())
    {
        return s->sendJson(404, Replies::message(false, "you have no such desktop session"));
    }

    s->sendJson(200, Json().set("ticket", ticket).set("ok", true), { { "Cache-Control", "no-store" } });
}

// GET /admin/audit?after=N&limit=M
void FleetServer::handleAudit(const ResponderPtr& s, const Request& r)
{
    if (r.method != "GET")
    {
        return s->sendJson(405, Replies::message(false, "use GET"));
    }

    std::string why;
    const auto query = updraft::fleet::AuditQuery::parse(r.query.value("after"), r.query.value("limit"), &why);

    if (!query)
    {
        return s->sendJson(400, Replies::message(false, why));
    }

    auto page = m_audit->page(*query);

    if (!page)
    {
        return s->sendJson(500, Replies::message(false, "the server could not read its record"));
    }

    page->keptDays = m_opt.retention.auditDays.value_or(0);

    Json out = page->toJson();

    s->sendJson(200, out.set("ok", true));
}

void FleetServer::handleDesk(const ResponderPtr& s, const Request& r)
{
    if (!Replies::isGet(s, r))
    {
        return;
    }

    Json out = m_desk.describe(port());

    s->sendJson(200, out.set("ok", true));
}
