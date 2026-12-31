#include "updraft/agent/SelfService.h"

#include "updraft/agent/Reboot.h"
#include "updraft/base/Time.h"
#include "updraft/machine_facts/BootMark.h"
#include "updraft/manage/Limits.h"
#include "updraft/model/FleetAdvice.h"

#include <algorithm>
#include <thread>
#include <utility>

namespace updraft::agent
{

using base::Json;
using base::SystemStats;
using ipc::Reply;

namespace
{

constexpr const char* kAdvice = "self_service.advice";
constexpr const char* kHelp = "self_service.requests";

}

SelfService::SelfService(io::Scheduler& scheduler, const AgentConfig::SelfServe& config, Host host)
    : m_config(config),
      m_host(std::move(host)),
      m_look(
          scheduler, kFresh,
          [this]
          {
              m_before = DiskCollector::keepAsleep(m_look.last()->disks, m_before);
              m_at = base::Time::toIso(base::Time::now());
              m_host.tell("healthChanged");
          },
          [this](const std::function<bool()>& cancelled)
          {
              return look(cancelled);
          }),
      m_services(
          scheduler, std::chrono::seconds(10),
          [this]
          {
              m_host.tell("servicesChanged");
          },
          [this](const std::function<bool()>& cancelled)
          {
              return listed(cancelled);
          }),
      m_restart(
          scheduler, std::chrono::seconds(0),
          [this]
          {
              restarted();
          },
          [this](const std::function<bool()>& cancelled)
          {
              return m_host.machine(cancelled)->act(manage::ServiceOp::Restart, m_restarting);
          })
{
    if (!m_host.restartWanted)
    {
        m_host.restartWanted = &Reboot::wanted;
    }

    makeHelp();

    m_host.rights.changed = [this]
    {
        m_host.tell("rightsChanged");
    };

    m_rights = std::make_unique<OwnRights>(scheduler, m_config, m_host.rights, m_help.get());
}

void SelfService::makeHelp()
{
    if (!m_config.help || !m_host.help)
    {
        return;
    }

    HelpKeeper::Host help;

    help.saved = [this]
    {
        return m_host.setting(kHelp);
    };

    help.save = [this](const std::string& state)
    {
        m_host.keep(kHelp, state);
    };

    help.changed = [this]
    {
        m_host.tell("helpChanged");
    };

    help.send = m_host.help;
    help.problems = m_host.problems;

    help.record = [this](const std::string& text)
    {
        m_host.record("info", text);
    };

    m_help = std::make_unique<HelpKeeper>(std::move(help));
}

std::string SelfService::who(const ipc::Peer& peer)
{
    const std::string name = ipc::Peer::nameOf(peer);

    return name.empty() ? "somebody at this computer" : name + " at this computer";
}

std::optional<Reply> SelfService::handle(const std::string& method, const Json& p, const ipc::Peer& peer)
{
    if (method == "selfService")
    {
        return Reply::ok(Json()
                             .set("health", m_config.health)
                             .set("programs", m_config.programs)
                             .set("services", m_host.machine && !m_config.services.empty())
                             .set("help", m_help != nullptr)
                             .set("rights", m_rights->offered()));
    }

    if (method == "help" || method == "helpProblems" || method == "askForHelp")
    {
        return m_help ? m_help->handle(method, p, peer) : Reply::fail("off");
    }

    if (auto rights = m_rights->handle(method, p, peer))
    {
        return rights;
    }

    if (method == "health")
    {
        return m_config.health ? Reply::ok(health()) : Reply::fail("off");
    }

    if (method == "services")
    {
        return m_host.machine && !m_config.services.empty() ? Reply::ok(services()) : Reply::fail("off");
    }

    if (method != "restartService")
    {
        return std::nullopt;
    }

    const std::string why = restart(p["name"].asString(), peer);

    return why.empty() ? Reply::ok() : Reply::fail(why);
}

std::vector<manage::Service> SelfService::listed(const manage::Machine::Stopped& stopped) const
{
    auto all = m_host.machine(stopped)->services().items;

    const auto matches = [this](const manage::Service& s)
    {
        return std::ranges::find(m_config.services, s.name) == m_config.services.end();
    };

    std::erase_if(all, matches);
    return all;
}

Json SelfService::services()
{
    static const std::map<manage::ServiceState, const char*> states
    {
        {
            manage::ServiceState::Running,
            "running"
        },
        {
            manage::ServiceState::Stopped,
            "stopped"
        },
        {
            manage::ServiceState::Failed,
            "failed"
        },
        {
            manage::ServiceState::Busy,
            "busy"
        },
        {
            manage::ServiceState::Finished,
            "finished"
        },
        {
            manage::ServiceState::Unknown,
            "unknown"
        }
    };

    m_services.refresh(base::Time::now());

    Json list = Json::Array{};

    for (const std::string& name : m_config.services)
    {
        Json one = Json().set("name", name).set("doing", name == m_restarting);

        if (const auto it = m_restarts.find(name); it != m_restarts.end())
        {
            one.set("result", it->second.code);
        }

        if (const auto& all = m_services.last())
        {
            const auto hasName = [&](const manage::Service& s)
            {
                return s.name == name;
            };

            const auto it = std::ranges::find_if(*all, hasName);

            one.set("state", it == all->end() ? "missing" : states.at(it->state))
                .set("title", it == all->end() ? std::string() : manage::Limits::tidy(*it).title);
        }

        list.push(std::move(one));
    }

    return Json().set("known", m_services.last().has_value()).set("services", std::move(list));
}

std::string SelfService::restart(const std::string& name, const ipc::Peer& peer)
{
    if (!m_host.machine || std::ranges::find(m_config.services, name) == m_config.services.end())
    {
        return "not-listed";
    }

    if (!m_restarting.empty())
    {
        return "busy";
    }

    if (const auto it = m_restarts.find(name);
        it != m_restarts.end() && std::chrono::steady_clock::now() - it->second.at < m_host.again)
    {
        return "wait";
    }

    m_restarting = name;
    m_by = who(peer);
    m_restart.forget();
    m_restart.refresh(base::Time::now());
    m_host.tell("servicesChanged");
    return {};
}

void SelfService::restarted()
{
    const std::string name = std::exchange(m_restarting, {});
    const std::string code = *m_restart.last();

    m_restarts[name] = { code, std::chrono::steady_clock::now() };
    m_host.record(code.empty() ? "info" : "warn",
                  m_by + " restarted the service " + name + (code.empty() ? "" : ": " + code));
    m_services.forget();
    m_host.tell("servicesChanged");
}

// Over a moment: what the processors did since the machine started says nothing about now.
double SelfService::load(const std::function<bool()>& cancelled)
{
    const auto before = SystemStats::cpuTimes();

    for (int i = 0; i < 10 && !cancelled(); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    return SystemStats::cpuPercent(before, SystemStats::cpuTimes());
}

SelfService::Look SelfService::look(const std::function<bool()>& cancelled) const
{
    Look look;
    look.cpu = load(cancelled); // before the tools below make work
    look.memory = SystemStats::memory();
    look.restart = m_host.restartWanted();
    look.uptime = BootMark::now().uptimeMs / 1000;
    look.disks = m_host.disks(cancelled);

    return look;
}

Json SelfService::health()
{
    const bool fresh = m_look.refresh(base::Time::now());
    Json json = Json().set("looking", !fresh).set("advice", advice());

    if (!m_look.last())
    {
        return json;
    }

    const Look& look = *m_look.last();

    json.set("at", m_at)
        .set("disks", m_before.toJson())
        .set("uptime_s", look.uptime)
        .set("restart", look.restart || (m_host.restartPlanned && m_host.restartPlanned()));

    if (look.cpu >= 0)
    {
        json.set("cpu_percent", look.cpu);
    }

    if (look.memory.valid())
    {
        json.set("memory", Json()
                               .set("used_gb", SystemStats::gigabytes(look.memory.usedBytes))
                               .set("total_gb", SystemStats::gigabytes(look.memory.totalBytes)));
    }

    return json;
}

// {"at", "items"}; null when the fleet never said anything about this.
Json SelfService::advice() const
{
    const auto kept = Json::parse(m_host.setting(kAdvice));

    return kept && kept->isObject() && FleetAdvice::read((*kept)["items"]) ? *kept : Json();
}

void SelfService::alone()
{
    for (const char* key : { kAdvice, kHelp })
    {
        if (!m_host.setting(key).empty())
        {
            m_host.keep(key, {});
        }
    }
}

void SelfService::advised(const Json& answer)
{
    if (m_help)
    {
        m_help->answered(answer);
    }

    if (!answer.contains("advice"))
    {
        return;
    }

    const auto readAdvice = FleetAdvice::read(answer["advice"]);

    if (!readAdvice)
    {
        return;
    }

    const Json items = readAdvice->toJson();
    const bool same = advice()["items"].dump() == items.dump();

    m_host.keep(kAdvice, Json().set("at", base::Time::toIso(base::Time::now())).set("items", items).dump());

    if (!same)
    {
        m_host.tell("healthChanged");
    }
}

} // namespace updraft::agent
