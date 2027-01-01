#include "updraft/agent/AgentService.h"

#include "updraft/agent_run/MachineFiles.h"
#include "updraft/agent_sessions/ConsoleUser.h"

#include "updraft/agent/WorkControl.h"

#include "updraft/agent/SoftwarePortal.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent/ServiceIo.h"
#include "updraft/machine_facts/ComputerProbe.h"

#include "updraft/ipc/ServerCheck.h"

#include <algorithm>
#include <set>

namespace updraft::agent
{

using base::Json;
using ipc::Reply;

std::string AgentService::arg(const Json& p, const char* key)
{
    return p[key].asString();
}

// {"<key>": value}
Json AgentService::single(const char* key, Json value)
{
    Json json;

    json.set(key, std::move(value));
    return json;
}

int AgentService::limit(const Json& p, int def)
{
    return int(std::clamp<std::int64_t>(p["limit"].integer().value_or(def), 1, 1000));
}

AgentService::AgentService(AgentConfig config, ServiceIo io)
    : m_reactor(io.reactor),
      m_deskRetry(io.reactor),
      m_engine(std::move(config), AgentIo
      {
          io.http,
          io.reactor,
          std::move(io.metered),
          std::move(io.relay),
          &io.reactor,
          std::move(io.machine)
      }),
      m_server(io.reactor,
               [this](const std::string& m, const Json& p)
               {
                   return handle(m, p);
               })
{
    const auto onEngineEvent = [this](const std::string& name, const Json& params)
    {
        if (m_portal)
        {
            m_portal->engineEvent(name, params);
        }

        if (name == "restartChanged" && m_restart)
        {
            m_restart->announce();
        }

        if (name == "systemChanged")
        {
            if (m_settings)
            {
                m_settings->announce();
            }

            return;
        }

        if (name == "messagesChanged")
        {
            if (m_messages)
            {
                m_messages->announce();
            }

            return;
        }

        if (name != "deskChanged")
        {
            return m_server.broadcast(name, params);
        }

        if (m_desk)
        {
            m_desk->announce();
        }
    };

    m_engine.addEventListener(onEngineEvent);
    m_server.setAuthorizer(&AgentService::authorize);
    m_server.setAdmission({}, kPerUser, kAllUsers, true);
}

AgentService::~AgentService() = default;

std::optional<io::Proxy> AgentService::proxyFor(const AgentConfig& config)
{
    const auto& px = config.proxy;

    if (!px)
    {
        return std::nullopt;
    }

    return io::Proxy
    {
        px->type == ProxySpec::Type::Socks5,
        px->host,
        px->port,
        px->user,
        px->password
    };
}

std::string AgentService::authorize(const std::string& method, const ipc::Peer& peer)
{
    static const std::set<std::string, std::less<>> open
    {
        "status", "computer", "listProducts", "history", "jobs", "work", "schedules", "checkNow"
    };

    if (open.contains(method))
    {
        return {};
    }

    if (peer.known && (peer.admin || peer.sameUser))
    {
        return {};
    }

    // they are told of what is done with the files here, and can stop it
    if (method.ends_with("File") && ConsoleUser::is(peer))
    {
        return {};
    }

    return peer.known ? "'" + method + "' needs administrator rights"
                      : "'" + method + "' refused: the caller could not be identified";
}

bool AgentService::start(std::string* err)
{
    if (const std::string why = ipc::ServerCheck::nameProblem(m_engine.config().ipcName); !why.empty())
    {
        if (err)
        {
            *err = why;
        }

        return false;
    }

    if (!m_engine.start(err))
    {
        return false;
    }

    // System daemons: the socket is group-accessible, for the daemon's own primary group (root's: no "updraft" group is
    // created). User daemons: owner only. Either way, changes need a privileged peer (authorize()).
    if (!m_server.listen(m_engine.config().ipcName, m_engine.config().scope == Scope::System, err))
    {
        return false;
    }

    if (m_engine.deskBroker())
    {
        openDesk();
    }

    if (m_engine.restarts())
    {
        openRestart();
    }

    if (m_engine.config().portal.enabled || m_engine.config().selfService.any())
    {
        openPortal();
    }

    if (m_engine.messages())
    {
        openMessages();
    }

    if (!m_engine.config().file.empty())
    {
        openSettings();
    }

    return true;
}

// Without its socket nobody could put a restart off or see it coming: the history says so.
void AgentService::openRestart()
{
    const auto now = [this]
    {
        return m_engine.now();
    };

    auto restart = std::make_unique<RestartEndpoint>(m_reactor, *m_engine.restarts(), now, m_engine.config().scope);
    std::string why;
    if (restart->listen(m_engine.config().ipcName, &why))
    {
        m_restart = std::move(restart);
    }
    else
    {
        m_engine.note("error", "the tray app cannot show or put off a restart: " + why);
    }
}

void AgentService::openMessages()
{
    auto messages = std::make_unique<MessageEndpoint>(m_reactor, *m_engine.messages(), m_engine.config().scope);
    std::string why;
    if (messages->listen(m_engine.config().ipcName, &why))
    {
        m_messages = std::move(messages);
    }
    else
    {
        m_engine.note("error", "the tray app cannot show messages: " + why);
    }
}

void AgentService::openSettings()
{
    const auto settingsNow = [this]
    {
        return SettingsEndpoint::Now
        {
            m_engine.waitsWithSettings(),
            m_engine.systemStates()
        };
    };

    auto settings = std::make_unique<SettingsEndpoint>(m_reactor, m_engine.config(), settingsNow);
    std::string why;
    if (settings->listen(m_engine.config().ipcName, &why))
    {
        m_settings = std::move(settings);
    }
    else
    {
        m_engine.note("error", "the window cannot show the settings: " + why);
    }
}

void AgentService::openPortal()
{
    auto portal = std::make_unique<PortalEndpoint>(m_reactor, m_engine);
    std::string why;
    if (portal->listen(m_engine.config().ipcName, &why))
    {
        m_portal = std::move(portal);
    }
    else
    {
        m_engine.note("error", "nobody can choose software or see this machine's health there: " + why);
    }
}

// Screen sharing is not worth an agent that does not start: without its socket the rest goes on, and it is tried again.
void AgentService::openDesk()
{
    auto desk = std::make_unique<DeskEndpoint>(m_reactor, *m_engine.deskBroker(), m_engine.config().scope);
    std::string why;

    if (desk->listen(m_engine.config().ipcName, &why))
    {
        m_desk = std::move(desk);
        return;
    }

    if (why != m_deskProblem)
    {
        m_engine.note("error", "screen sharing is off for now: " + why);
    }

    m_deskProblem = why;

    const auto callback = [this]
    {
        openDesk();
    };

    m_deskRetry.setCallback(callback);
    m_deskRetry.start(m_deskEvery);
}

Reply AgentService::handle(const std::string& method, const Json& params)
{
    const auto& table = methods();
    const auto it = table.find(method);

    if (it == table.end())
    {
        return Reply::fail("unknown method '" + method + "'");
    }

    return it->second(*this, params);
}

const std::map<std::string, AgentService::Method>& AgentService::methods()
{
    static const std::map<std::string, Method> table
    {
        {
            "status",
            [](AgentService& s, const Json&)
            {
                return Reply::ok(s.m_engine.status());
            }
        },
        {
            "listProducts",
            [](AgentService& s, const Json&)
            {
                return Reply::ok(single("products", s.m_engine.products()));
            }
        },
        {
            "computer",
            [](AgentService&, const Json&)
            {
                return Reply::ok(ComputerProbe::read().toJson());
            }
        },
        {
            "history",
            [](AgentService& s, const Json& p)
            {
                return Reply::ok(single("events", s.m_engine.history(limit(p, 100))));
            }
        },
        {
            "jobs",
            [](AgentService& s, const Json& p)
            {
                return Reply::ok(single("jobs", s.m_engine.jobs(limit(p, 50))));
            }
        },
        {
            "checkNow",
            [](AgentService& s, const Json&)
            {
                s.m_engine.checkNow();
                return Reply::ok();
            }
        },
        {
            "pause",
            [](AgentService& s, const Json&)
            {
                s.m_engine.setPaused(true);
                return Reply::ok();
            }
        },
        {
            "resume",
            [](AgentService& s, const Json&)
            {
                s.m_engine.setPaused(false);
                s.m_engine.checkNow();
                return Reply::ok();
            }
        },
        {
            "install",
            [](AgentService& s, const Json& p)
            {
                std::string text;

                return done(s.m_engine.install(arg(p, "product"), arg(p, "version"), &text), text);
            }
        },
        {
            "rollback",
            [](AgentService& s, const Json& p)
            {
                std::string text;

                return done(s.m_engine.rollback(arg(p, "product"), arg(p, "version"), &text), text);
            }
        },
        {
            "approve",
            [](AgentService& s, const Json& p)
            {
                std::string text;
                const std::string when = p["when"].isString() ? p["when"].asString() : "now";

                return done(s.m_engine.approve(arg(p, "product"), arg(p, "version"), when, &text), text);
            }
        },
        {
            "launchInstaller",
            [](AgentService& s, const Json& p)
            {
                std::string text;

                return done(s.m_engine.launchInstaller(arg(p, "product"), arg(p, "version"), &text), text);
            }
        },
        {
            "uninstall",
            [](AgentService& s, const Json& p)
            {
                bool pending = false;
                const std::string why = s.m_engine.portal().uninstall(arg(p, "product"), {}, &pending);

                return why.empty() && pending ? Reply::ok(Json().set("pending", true)) : done(why.empty(), why);
            }
        },
        {
            "skip",
            [](AgentService& s, const Json& p)
            {
                std::string text;

                return done(s.m_engine.skip(arg(p, "product"), arg(p, "version"), &text), text);
            }
        },
        {
            "cancel",
            [](AgentService& s, const Json& p)
            {
                return s.m_engine.cancel(int(p["job"].integer().value_or(-1))) ? Reply::ok()
                                                                               : Reply::fail("no such running job");
            }
        },
        {
            "stopWork",
            [](AgentService& s, const Json& p)
            {
                return controlWork(s, p, fleet::JobControl::Op::Stop);
            }
        },
        {
            "pauseWork",
            [](AgentService& s, const Json& p)
            {
                return controlWork(s, p, fleet::JobControl::Op::Pause);
            }
        },
        {
            "resumeWork",
            [](AgentService& s, const Json& p)
            {
                return controlWork(s, p, fleet::JobControl::Op::Resume);
            }
        },
        {
            "stopFile",
            [](AgentService& s, const Json& p)
            {
                return controlFile(s, p, fleet::JobControl::Op::Stop);
            }
        },
        {
            "pauseFile",
            [](AgentService& s, const Json& p)
            {
                return controlFile(s, p, fleet::JobControl::Op::Pause);
            }
        },
        {
            "resumeFile",
            [](AgentService& s, const Json& p)
            {
                return controlFile(s, p, fleet::JobControl::Op::Resume);
            }
        },
        {
            "work",
            [](AgentService& s, const Json&)
            {
                return Reply::ok(single("work", s.m_engine.work().list()));
            }
        },
        {
            "schedules",
            [](AgentService& s, const Json&)
            {
                return Reply::ok(single("schedules", s.m_engine.schedules()));
            }
        },
        {
            "settingsChanged",
            [](AgentService& s, const Json&)
            {
                s.m_engine.ownFileChanged();

                if (s.m_settings)
                {
                    s.m_settings->announce();
                }

                return Reply::ok(single("waiting", s.m_engine.waitsWithSettings()));
            }
        },
        {
            "setChannel",
            &AgentService::setChannel
        },
        {
            "postponeRestart",
            [](AgentService& s, const Json& p)
            {
                return s.m_engine.restarts()
                           ? RestartEndpoint::handle(*s.m_engine.restarts(), s.m_engine.now(), "postponeRestart", p)
                           : Reply::fail("restart-off");
            }
        },
    };

    return table;
}

// {"job": N} (an install job, as jobs lists it) or {"command": ID} (work a signed command started). Refused with the
// engine's reason (no-job, not-stoppable, ...) when it cannot be done.
Reply AgentService::controlWork(AgentService& s, const Json& p, fleet::JobControl::Op op)
{
    const auto job = p["job"].integer();
    const std::string command = arg(p, "command");

    if (job.has_value() == !command.empty())
    {
        return Reply::fail("give either job or command");
    }

    const WorkAnswer answer =
        job ? s.m_engine.work().controlJob(op, int(*job)) : s.m_engine.work().controlCommand(op, command);

    if (!answer.refusal.empty())
    {
        return Reply::fail(answer.refusal);
    }

    return Reply::ok(single("pending", Json(answer.pending)));
}

Reply AgentService::controlFile(AgentService& s, const Json& p, fleet::JobControl::Op op)
{
    return arg(p, "command").starts_with(MachineFiles::kWork) ? controlWork(s, p, op)
                                                              : Reply::fail("only for operations with files");
}

Reply AgentService::setChannel(AgentService& s, const Json& p)
{
    const std::string product = arg(p, "product");
    const std::string channel = arg(p, "channel");
    auto rec = s.m_engine.db().product(product);

    if (!rec)
    {
        return Reply::fail("unknown product '" + product + "'");
    }

    if (channel.empty())
    {
        return Reply::fail("channel is required");
    }

    rec->channel = channel;
    s.m_engine.db().upsertProduct(*rec);
    s.m_engine.checkNow();
    return Reply::ok();
}

} // namespace updraft::agent
