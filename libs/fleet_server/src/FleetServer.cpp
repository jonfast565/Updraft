#include "FleetServer.h"

#include "AdminTermStore.h"
#include "CertificateWatch.h"

#include "HelpStore.h"
#include "MachineSorting.h"
#include "updraft/accounts/OAuthAddress.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/ServiceLog.h"

#include <iostream>

using updraft::base::Json;
using updraft::base::Time;
using updraft::http::HttpServer;

FleetServer::FleetServer(Options o)
    : m_opt(std::move(o)),
      m_door(
      {
          m_lock,
          m_stopping,
          m_stores,
          m_desk,
          m_updates,
          m_opt.retention,
          [this]
          {
              return port();
          },
          m_metrics,
          m_machineDoor,
          m_mcp,
          m_oauth,
          m_accounts,
          m_live,
          m_machinesApi,
          m_alerts,
          m_help,
          m_signingApi,
          m_commandsApi,
          m_filesApi,
          m_resultsApi
      })
{}

FleetServer::~FleetServer()
{
    m_find.reset(); // its thread asks the stores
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
    m_stores.audit.reset();
    m_export.reset(); // the record wrote to it
    m_stores.close();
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
    return ServerStores::sqliteFile(databaseUrl(o));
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

    if (const std::string why = FindDoor::problem(m_opt.find); !why.empty())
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

    startFinding();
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

    m_stores.audit->setSink(sink);
    m_export->start();
}

bool FleetServer::startApprovers(std::string* err)
{
    m_approver = std::make_unique<ServerApprover>(m_trust, *m_stores.audit, m_opt.accounts.clock);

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
        return m_stores.machines->machine(machine, Time::now());
    };

    const auto pushEnvelope = [this](const std::string& envelope, updraft::base::TimePoint now)
    {
        std::string id;

        return m_commandsApi->push(envelope, {}, now, &id);
    };

    m_automation = std::make_unique<AutomationApprover>(*m_stores.db, m_trust, *m_stores.audit, *m_stores.commands,
                                                        AutomationApprover::Around
                                                        {
                                                            entryOf,
                                                            machineOf,
                                                            pushEnvelope
                                                        });
    return m_automation->start(m_opt.automation, m_opt.approver, m_opt.updates.folder, Time::now(), err);
}

bool FleetServer::startDesks(std::string* err)
{
    m_opt.repository.follows = !m_opt.updates.folder.empty() && !m_opt.rootFile.empty();
    m_followed = std::make_unique<FollowedReleases>(*m_stores.db);

    if (!m_followed->createTables())
    {
        return m_stores.noTable(err);
    }

    if (!m_stores.shelf->open(m_opt.files, err))
    {
        return false;
    }

    m_repository = std::make_unique<Repository>(m_trust, *m_stores.audit);
    m_repository->start(m_opt.repository, m_opt.updates.folder, m_opt.http.maxRequest);
    m_trustDesk = std::make_unique<TrustDesk>(*m_stores.db, m_trust, *m_approver, *m_automation, *m_stores.audit,
                                              m_opt.updates.folder);

    if (!m_trustDesk->createTables())
    {
        return m_stores.noTable(err);
    }

    m_register = std::make_unique<MachineRegister>(*m_stores.db, *m_approver, *m_stores.audit);

    if (!m_register->open(err))
    {
        return false;
    }

    m_settings = std::make_unique<SettingsDesk>(*m_stores.db, m_trust, *m_approver, *m_stores.audit);

    if (!SettingsDesk::createTables(*m_stores.db) || !MachineSorting::createTables(*m_stores.db) ||
        !Assignments::createTables(*m_stores.db))
    {
        return m_stores.noTable(err);
    }

    m_assignments =
        std::make_unique<Assignments>(*m_stores.db, *m_stores.machines, *m_stores.audit, m_opt.updates.folder);
    m_news = std::make_unique<UpdateNews>(m_updates, *m_stores.machines);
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
        return updraft::HelpState::seen(HelpStore(*m_stores.db).states(machine));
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
                                               *m_stores.commands,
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
        return live() ? live()->agents() : 0;
    };

    m_metrics =
        std::make_unique<FleetMetrics>(m_opt.metricsToken, m_lock, *m_stores.db, *m_stores.machines, countAgents);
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

    m_filesApi =
        std::make_unique<FilesApi>(*m_stores.shelf, FileQueueStore(*m_stores.db), *m_stores.commands, *m_stores.audit);
    m_machineDoor = std::make_unique<MachineDoor>(
        MachineDoor::Around
        {
            *m_stores.db,
            *m_register,
            *m_stores.machines,
            *m_stores.reports,
            *m_stores.removed,
            *m_stores.commands,
            *m_settings,
            *m_alerts,
            m_desk,
            m_updates,
            *m_live,
            m_trust,
            *m_filesApi,
            m_opt.keepBodies ? keep : std::function<void(const std::string&)>()
        });
    m_machinesApi = std::make_unique<MachinesApi>(
        MachinesApi::Around
        {
            *m_stores.db,
            *m_accounts,
            *m_register,
            *m_stores.machines,
            *m_care,
            *m_assignments,
            *m_stores.audit,
            *m_alerts,
            *m_live,
            m_opt.retention,
            *m_approver,
            oldPort
        });
    m_commandsApi = std::make_unique<CommandsApi>(
        CommandsApi::Around
        {
            *m_stores.commands,
            *m_stores.pending,
            *m_stores.drafts,
            *m_automation,
            *m_stores.removed,
            m_trust,
            *m_stores.audit,
            m_desk,
            *m_live,
            *m_filesApi,
            m_opt.retention
        });
    m_resultsApi = std::make_unique<ResultsApi>(
        ResultsApi::Around
        {
            *m_stores.db,
            *m_stores.commands,
            *m_stores.removed,
            *m_stores.audit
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

    m_old = std::make_unique<OldClients>(m_lock, *m_approver, *m_register, m_updates, m_desk, *m_filesApi, *m_live,
                                         onMachineAnswer);

    if (!m_old->start(m_opt.updates.bind.empty() ? m_opt.http.bindAddress : m_opt.updates.bind, m_opt.oldClientsPort,
                      m_opt.http.proxies, err))
    {
        return false;
    }

    const auto onRequest = [this](const ResponderPtr& responder, const Request& request)
    {
        m_door.take(responder, request);
    };

    m_http = std::make_unique<HttpServer>(m_opt.http, onRequest);
    return m_http->start(err);
}

void FleetServer::startFinding()
{
    FindDoor::Doors doors;

    doors.bind = m_opt.http.bindAddress;
    doors.port = port();
    doors.certificate = m_opt.http.tlsCert;
    doors.oldBind = m_opt.updates.bind.empty() ? m_opt.http.bindAddress : m_opt.updates.bind;
    doors.oldPort = oldClientsPort();

    m_find = std::make_unique<FindDoor>(m_lock, m_trust, *m_approver, *m_register);
    m_findProblem = m_find->start(m_opt.find, doors);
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
            *m_stores.audit,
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

        m_door.recheckDesktops();
        updraft::base::ServiceLog::keepSmall();
        m_care->tick(Time::now());
        m_alerts->tick(Time::now());
        m_approver->tick(Time::now());
        m_automation->tick(Time::now());
        m_repository->tick(Time::now());
        m_stores.shelf->tick(Time::now());
        m_signingApi->tellOfUpdates(); // updraftctl may have written there itself
        m_machinesApi->followAssignments();
    };

    m_housekeeper =
        std::make_unique<Housekeeper>(m_lock, *m_stores.retention, *m_stores.audit, m_export.get(), onHousekeeping);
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
    if (!m_stores.open(databaseUrl(m_opt), m_opt.retention, m_trust, err))
    {
        return false;
    }

    makeCare();
    makeAlerts();
    m_opt.desk.offers = m_opt.live.offers; // one list for everything that stays connected

    if (!m_desk.start(m_opt.desk, m_opt.http, err))
    {
        return false;
    }

    if (!m_stores.createTables(err))
    {
        return false;
    }

    if (!TrustWatch::createTables(*m_stores.db) || !m_alerts->open(Time::now()))
    {
        return m_stores.noTable(err);
    }

    return startAccounts(err);
}

void FleetServer::makeCare()
{
    const auto onCareChanged = [this](std::initializer_list<std::string> topics)
    {
        if (live())
        {
            live()->changed(topics);
        }

        m_alerts->lookAgain();
    };

    m_care = std::make_unique<FleetCare>(*m_stores.db, *m_stores.machines, *m_stores.audit, onCareChanged,
                                         m_opt.retention.changesDays);

    const auto onHelpChanged = [this]
    {
        if (live())
        {
            live()->helpChanged();
        }
    };

    m_help = std::make_unique<HelpDesk>(*m_stores.db, *m_stores.audit, onHelpChanged, m_opt.retention.helpDays);
}

void FleetServer::makeAlerts()
{
    m_trustWatch = std::make_unique<TrustWatch>(*m_stores.db, m_updates);

    const auto isConnected = [this](const std::string& machine)
    {
        return live() && !live()->transportOf(machine).empty();
    };

    const auto onAlertsChanged = [this]
    {
        if (live())
        {
            live()->changed({ "alerts" });
        }
    };

    const auto collectEvents = [this]
    {
        auto all = m_help->events();

        for (auto& event : AdminTermStore(*m_stores.db).events(Time::now()))
        {
            all.push_back(std::move(event));
        }

        for (auto& event : CertificateWatch(*m_approver).events(Time::now()))
        {
            all.push_back(std::move(event));
        }

        for (auto& event : m_trustWatch->events(Time::now()))
        {
            all.push_back(std::move(event));
        }

        return all;
    };

    m_alerts =
        std::make_unique<AlertDesk>(*m_stores.db, *m_stores.machines, *m_stores.audit,
                                    AlertDesk::Around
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
        m_stores.audit->account(event);

        if (also)
        {
            also(event);
        }
    };

    options.refused = [this](const Request& request, bool signedIn, const std::string& why)
    {
        m_stores.audit->requestRefused(signedIn ? AuditLog::Refusal::Admin : AuditLog::Refusal::Token, request.path,
                                       why, Time::now());
    };

    return options;
}

void FleetServer::exclusivelyThenRecheck(const std::function<void()>& work)
{
    const auto workAndRecheck = [this, &work]
    {
        work();
        m_door.recheckDesktops();

        if (live())
        {
            live()->recheck();
        }
    };

    exclusively(workAndRecheck);
}

bool FleetServer::startAccounts(std::string* err)
{
    const auto exclusive = [this](const std::function<void()>& work)
    {
        exclusivelyThenRecheck(work);
    };

    m_accounts = std::make_unique<AccountsApi>(*m_stores.db, accountOptions(), exclusive);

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
        m_door.takeFrom(responder, request, Caller{});
    };

    const auto exclusive = [this](const std::function<void()>& work)
    {
        exclusivelyThenRecheck(work);
    };

    const auto refused = [this](const Request& request, const std::string& why)
    {
        m_door.noteRefused(request, why);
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
        m_door.takeFrom(responder, request, caller);
    };

    const auto updateFile = [this](const std::string& name)
    {
        const auto file = m_updates.find("/updates/" + name);

        return file ? updraft::base::Fs::readFile(*file, 16 << 20) : std::nullopt;
    };

    const auto refused = [this](const Request& request, const std::string& why)
    {
        m_door.noteRefused(request, why);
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

void FleetServer::lookForUpdates()
{
    const std::lock_guard guard(m_lock);

    m_signingApi->tellOfUpdates();
}
