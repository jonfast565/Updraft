#include "LiveChannel.h"
#include "FleetFields.h"
#include "updraft/base/Crypto.h"

using updraft::base::Crypto;
using updraft::base::Json;
using updraft::live::Hello;
using updraft::live::Hub;

namespace
{

struct Agent
{
    std::string machine; // "" when it is not a machine's id
    std::vector<std::string> groups;

    static Agent of(const Json& fields)
    {
        Agent a;

        if (const std::string& m = fields["machine"].asString(); FleetFields::machineId(m))
        {
            a.machine = m;
        }

        for (const Json& g : fields["host_groups"].array())
        {
            a.groups.push_back(g.asString());
        }

        return a;
    }
};

// What a report's entry changes for a console, by its type; the rest are about installs of products.
struct EntryTopics
{
    const char* type;
    std::vector<const char*> lists;
    bool command = false, installs = false;
};

const EntryTopics& topicsOf(const std::string& type)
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

} // namespace

LiveChannel::LiveChannel(Hub::Options options, Access access)
    : m_access(std::move(access)),
      m_run(Crypto::toHex(Crypto::randomBytes(4))),
      m_hub(std::move(options),
      {
          [this](const Hub::Who& who, const Hello& h)
          {
              const std::lock_guard l(m_access.lock);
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
    const Agent a = Agent::of(h.fields);

    if (a.machine.empty() || a.machine != who.id || !m_access.isOpen(a.machine))
    {
        return std::nullopt; // it speaks for itself only
    }

    Hub::Now n;
    n.key = a.machine;

    const Json waiting =
        m_access.queue.deliverable(a.machine, a.groups, CommandQueue::Seen::of(h.fields), updraft::base::Time::now());
    if (waiting.size() > 0)
    {
        n.topics["commands"] = Crypto::sha256Hex(waiting.dump()).substr(0, 16);
    }

    if (h.fields["settings_seen"].isObject())
    {
        if (const std::string news = m_access.settings(a.machine, a.groups, h.fields["settings_seen"]); !news.empty())
        {
            n.topics["settings"] = news;
        }
    }

    if (h.fields["help_seen"].isString())
    {
        if (const std::string news = m_access.help(a.machine); news != h.fields["help_seen"].asString())
        {
            n.topics["help"] = "h" + news;
        }
    }

    if (h.fields["updates_seen"].isObject())
    {
        if (const std::string news = m_access.updates(a.machine, h.fields["updates_seen"]); !news.empty())
        {
            n.topics["updates"] = news;
        }
    }

    if (h.fields["trust_seen"].isString())
    {
        if (const std::string news = m_access.trust(h.fields["trust_seen"].asString()); !news.empty())
        {
            n.topics["trust"] = Crypto::sha256Hex(news).substr(0, 16);
        }
    }

    return n;
}

std::optional<Hub::Now> LiveChannel::consoleNow(const Hub::Who& who, const Hello& h) const
{
    if (!m_access.mayRead(who.id, who.session))
    {
        return std::nullopt;
    }

    Hub::Now n;

    for (const auto& [topic, told] : h.topics)
    {
        n.topics[topic] = version(topic);
    }

    return n;
}

std::string LiveChannel::version(const std::string& topic) const
{
    const auto it = m_versions.find(topic);
    return m_run + '.' + std::to_string(it == m_versions.end() ? 0 : it->second);
}

// Machines name topics too. When there are too many, all begin anew under another run: every console looks once more, and none misses anything.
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

    m_hub.changed("console",
                  [&](const Hello& h)
                  {
                      for (const std::string& t : topics)
                      {
                          if (h.topics.contains(t))
                          {
                              return true;
                          }
                      }

                      return false;
                  });
}

void LiveChannel::queued(const updraft::fleet::Command& c)
{
    m_hub.changed("agent",
                  [&c](const Hello& h)
                  {
                      const Agent a = Agent::of(h.fields);
                      return c.targets(a.machine, a.groups);
                  });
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
        const EntryTopics& t = topicsOf(entry["type"].asString());

        for (const char* list : t.lists)
        {
            bump(list);
        }

        if (FleetFields::machineId(machine))
        {
            bump("machine:" + machine);
        }

        if (t.installs && FleetFields::machineId(machine))
        {
            bump("installs:" + machine);
        }

        if (t.command && !command.empty() && command.size() <= 64)
        {
            bump("command:" + command);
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

std::string LiveChannel::transportOf(const std::string& machine) const
{
    const auto t = m_hub.transportOf("agent", machine);
    return t ? updraft::live::Transports::name(*t) : std::string();
}
