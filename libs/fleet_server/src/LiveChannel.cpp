#include "LiveChannel.h"

#include "EntryTopics.h"
#include "FleetFields.h"
#include "LiveChannelAgent.h"
#include "updraft/base/Crypto.h"

using updraft::base::Crypto;
using updraft::live::Hello;
using updraft::live::Hub;

const EntryTopics& LiveChannel::topicsOf(const std::string& type)
{
    static const EntryTopics products
    {
        "",
        { "machines", "compliance", "fleet" }
    };

    static const std::vector<EntryTopics> table =
    {
        {
            "command_result",
            { "commands" },
            true
        },
        {
            "command_output",
            {},
            true
        },
        {
            "install_log",
            {},
            true,
            true
        },
        {
            "telemetry",
            { "machines", "compliance" }
        },
        {
            "disks",
            { "machines", "compliance" }
        },
        {
            "system",
            { "machines", "compliance" }
        },
        {
            "accounts",
            { "machines", "compliance" }
        },
        {
            "admin_terms",
            { "machines" }
        },
        {
            "machine_wake",
            {}
        },
        {
            "software",
            { "machines", "assignments" }
        },
        {
            "software_request",
            { "assignments" }
        },
        {
            "files",
            {}
        },
        {
            "help_request",
            { "help" }
        },
        {
            "trust",
            { "machines" }
        },
    };

    for (const EntryTopics& t : table)
    {
        if (type == t.type)
        {
            return t;
        }
    }

    return products;
}

LiveChannel::LiveChannel(Hub::Options options, Access access)
    : m_access(std::move(access)),
      m_run(Crypto::toHex(Crypto::randomBytes(4))),
      m_hub(std::move(options),
      {
          [this](const Hub::Who& who, const Hello& h)
          {
              const std::lock_guard guard(m_access.lock);

              return who.kind == "agent" ? agentNow(who, h) : consoleNow(who, h);
          }
      })
{}

void LiveChannel::serveAgent(const updraft::http::ResponderPtr& s, const updraft::http::Request& r,
                             const std::string& machine)
{
    m_hub.serve(s, r, { "agent", machine, {}, std::chrono::milliseconds(0), std::chrono::milliseconds(20) });
}

void LiveChannel::serveConsole(const updraft::http::ResponderPtr& s, const updraft::http::Request& r,
                               const std::string& account, const std::string& session)
{
    m_hub.serve(s, r, { "console", account, session, std::chrono::milliseconds(400), {} });
}

// The version is what waits for it, so a command it cannot take is told once.
std::optional<Hub::Now> LiveChannel::agentNow(const Hub::Who& who, const Hello& h) const
{
    const LiveChannelAgent agent = LiveChannelAgent::of(h.fields);

    if (agent.machine.empty() || agent.machine != who.id || !m_access.isOpen(agent.machine))
    {
        return std::nullopt; // it speaks for itself only
    }

    Hub::Now now;
    now.key = agent.machine;

    const Json waiting = m_access.queue.deliverable(agent.machine, agent.groups, CommandQueue::Seen::of(h.fields),
                                                    updraft::base::Time::now());
    if (waiting.size() > 0)
    {
        now.topics["commands"] = Crypto::sha256Hex(waiting.dump()).substr(0, 16);
    }

    if (h.fields["settings_seen"].isObject())
    {
        if (const std::string news = m_access.settings(agent.machine, agent.groups, h.fields["settings_seen"]);
            !news.empty())
        {
            now.topics["settings"] = news;
        }
    }

    if (h.fields["help_seen"].isString())
    {
        if (const std::string news = m_access.help(agent.machine); news != h.fields["help_seen"].asString())
        {
            now.topics["help"] = "h" + news;
        }
    }

    if (h.fields["updates_seen"].isObject())
    {
        if (const std::string news = m_access.updates(agent.machine, h.fields["updates_seen"]); !news.empty())
        {
            now.topics["updates"] = news;
        }
    }

    if (h.fields["trust_seen"].isString())
    {
        if (const std::string news = m_access.trust(h.fields["trust_seen"].asString()); !news.empty())
        {
            now.topics["trust"] = Crypto::sha256Hex(news).substr(0, 16);
        }
    }

    return now;
}

std::optional<Hub::Now> LiveChannel::consoleNow(const Hub::Who& who, const Hello& h) const
{
    if (!m_access.mayRead(who.id, who.session))
    {
        return std::nullopt;
    }

    Hub::Now now;

    for (const auto& [topic, told] : h.topics)
    {
        now.topics[topic] = version(topic);
    }

    return now;
}

std::string LiveChannel::version(const std::string& topic) const
{
    const auto it = m_versions.find(topic);

    return m_run + '.' + std::to_string(it == m_versions.end() ? 0 : it->second);
}

// Machines name topics too. When there are too many, all begin anew under another run: every console looks once more,
// and none misses anything.
void LiveChannel::bump(const std::string& topic)
{
    if (m_versions.size() >= kMostTopics)
    {
        m_versions.clear();
        m_run = Crypto::toHex(Crypto::randomBytes(4));
    }

    ++m_versions[topic];
}

void LiveChannel::changed(std::initializer_list<std::string> topics)
{
    for (const std::string& t : topics)
    {
        bump(t);
    }

    const auto change = [&](const Hello& h)
    {
        for (const std::string& t : topics)
        {
            if (h.topics.contains(t))
            {
                return true;
            }
        }

        return false;
    };

    m_hub.changed("console", change);
}

void LiveChannel::queued(const updraft::fleet::Command& c)
{
    const auto change = [&c](const Hello& h)
    {
        const LiveChannelAgent agent = LiveChannelAgent::of(h.fields);

        return c.targets(agent.machine, agent.groups);
    };

    m_hub.changed("agent", change);
}

// `machine` proved who it is; what it says about others is left out, as in what is stored.
void LiveChannel::reported(const std::string& machine, const Json& report)
{
    for (const Json& entry : report["reports"].array())
    {
        if (entry["machine"].asString() != machine)
        {
            continue;
        }

        const std::string& command = entry["command"].asString();
        const EntryTopics& topics = topicsOf(entry["type"].asString());

        for (const char* list : topics.lists)
        {
            bump(list);
        }

        if (FleetFields::machineId(machine))
        {
            bump("machine:" + machine);
        }

        if (topics.installs && FleetFields::machineId(machine))
        {
            bump("installs:" + machine);
        }

        if (topics.command && !command.empty() && command.size() <= 64)
        {
            bump("command:" + command);
        }

        for (const Json& job : entry["type"].asString() == "files" ? entry["jobs"].array() : Json::Array{})
        {
            if (const std::string& its = job["command"].asString(); !its.empty() && its.size() <= 64)
            {
                bump("command:" + its);
            }
        }
    }

    m_hub.changed("console"); // each compares for itself

    if (report["machine"].asString() != machine || !FleetFields::machineId(machine))
    {
        return;
    }

    Json fields = Json::Object{};

    for (const char* f :
    {
        "machine", "host_groups", "after", "after_cosigned", "refused", "settings_seen", "help_seen", "updates_seen",
        "trust_seen"
    })
    {
        if (!report[f].isNull())
        {
            fields.set(f, report[f]);
        }
    }

    m_hub.update("agent", machine, fields);
}

LiveChannel::Json LiveChannel::asked(const std::string& machine, const Json& fields)
{
    Hello hello;
    hello.fields = fields;

    const auto now = agentNow({ "agent", machine, {}, {}, {} }, hello);

    if (!now)
    {
        return {};
    }

    Json waiting = Json::Object{};

    for (const auto& [topic, version] : now->topics)
    {
        waiting.set(topic, version);
    }

    return Json()
        .set("waiting", std::move(waiting))
        .set("again", m_asks.take(machine, updraft::base::Time::now()).count());
}

std::string LiveChannel::transportOf(const std::string& machine) const
{
    const auto transport = m_hub.transportOf("agent", machine);

    if (!transport && m_asks.has(machine, updraft::base::Time::now()))
    {
        return updraft::live::Transports::name(updraft::live::Transport::Poll);
    }

    return transport ? updraft::live::Transports::name(*transport) : std::string();
}
