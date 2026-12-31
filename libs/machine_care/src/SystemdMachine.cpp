#include "updraft/machine_care/SystemdMachine.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/machine_care/ServiceSpec.h"
#include "updraft/machine_care/ServiceUnit.h"
#include "updraft/manage/Limits.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <set>

namespace updraft::agent
{

using base::Json;
using base::Text;
using manage::LogFilter;
using manage::LogLevel;

namespace
{

constexpr const char* kSystemctl = "systemctl";
constexpr const char* kJournalctl = "journalctl";
constexpr const char* kProperties =
    "--property=Id,Description,LoadState,ActiveState,SubState,UnitFileState,MainPID,RefuseManualStop,InvocationID";

} // namespace

std::int64_t SystemdMachine::number(std::string_view s, std::int64_t otherwise)
{
    std::int64_t n = 0;

    return Text::toInt64(s, &n) ? n : otherwise;
}

bool SystemdMachine::validName(std::string_view unit)
{
    constexpr std::string_view kEnd = ".service";
    if (unit.size() <= kEnd.size() || unit.size() > 255 || unit.front() == '-' || !unit.ends_with(kEnd) ||
        unit.ends_with("@.service"))
    {
        return false;
    }

    const auto matches = [](unsigned char c)
    {
        return std::isalnum(c) || std::string_view(":-_.\\@").find(char(c)) != std::string_view::npos;
    };

    return std::ranges::all_of(unit, matches);
}

bool SystemdMachine::systemd()
{
    if (!m_systemd)
    {
        m_systemd = m_tools.run(kSystemctl, { "show", "--property=Version" }).ok();
    }

    return *m_systemd;
}

manage::ServiceState SystemdMachine::stateOf(const std::string& active, const std::string& sub)
{
    static const std::map<std::string, ServiceState> kStates
    {
        {
            "active",
            ServiceState::Running
        },
        {
            "inactive",
            ServiceState::Stopped
        },
        {
            "failed",
            ServiceState::Failed
        },
        {
            "activating",
            ServiceState::Busy
        },
        {
            "deactivating",
            ServiceState::Busy
        },
        {
            "reloading",
            ServiceState::Busy
        },
        {
            "refreshing",
            ServiceState::Busy
        }
    };

    const auto it = kStates.find(active);
    const ServiceState state = it == kStates.end() ? Service().state : it->second;

    return state == ServiceState::Running && sub == "exited" ? ServiceState::Finished : state;
}

manage::AtStart SystemdMachine::atStartOf(const std::string& unitFile)
{
    static const std::map<std::string, AtStart> kStarts
    {
        {
            "enabled",
            AtStart::On
        },
        {
            "enabled-runtime",
            AtStart::On
        },
        {
            "disabled",
            AtStart::Off
        }
    };

    const auto it = kStarts.find(unitFile);

    return it == kStarts.end() ? AtStart::Fixed : it->second;
}

SystemdMachine::Seen SystemdMachine::seen(const Properties& properties) const
{
    const auto of = [&properties](const char* key)
    {
        const auto it = properties.find(key);

        return it == properties.end() ? std::string() : it->second;
    };

    Seen seen;

    const std::string load = of("LoadState");
    if (load != "loaded" && load != "masked")
    {
        return seen;
    }

    seen.run = of("InvocationID");
    seen.service.name = of("Id");
    seen.service.title = of("Description");
    seen.service.pid = std::uint64_t(number(of("MainPID")));

    seen.service.state = stateOf(of("ActiveState"), of("SubState"));
    seen.service.atStart = atStartOf(of("UnitFileState"));

    // systemd lets these be stopped, but without them the log, devices or signing in end for the whole machine.
    static const std::set<std::string, std::less<>> kNeeded
    {
        "dbus.service", "dbus-broker.service", "systemd-journald.service", "systemd-logind.service",
        "systemd-udevd.service"
    };

    if (of("RefuseManualStop") == "yes" || kNeeded.contains(seen.service.name))
    {
        seen.service.fixed = "system-service";
    }

    if (seen.service.name == "updraftd.service" || (m_tools.self && seen.service.pid == m_tools.self))
    {
        seen.service.fixed = "own-service";
    }

    return seen;
}

// Blocks of NAME=value, one for each unit, an empty line between them.
std::vector<SystemdMachine::Seen> SystemdMachine::show(const std::vector<std::string>& names)
{
    std::vector<std::string> args{ "show", kProperties, "--" };

    args.insert(args.end(), names.begin(), names.end());

    const auto result = m_tools.run(kSystemctl, args);
    std::vector<Seen> out;
    Properties properties;

    const auto close = [&]
    {
        if (Seen currentSeen = seen(properties); !currentSeen.service.name.empty())
        {
            out.push_back(std::move(currentSeen));
        }

        properties.clear();
    };

    for (const std::string& line : Text::split(result.output, '\n'))
    {
        const std::size_t eq = line.find('=');
        if (line.empty())
        {
            close();
        }
        else if (eq != std::string::npos)
        {
            properties[line.substr(0, eq)] = line.substr(eq + 1);
        }
    }

    close();
    return out;
}

manage::Machine::Found<manage::Service> SystemdMachine::services()
{
    if (!systemd())
    {
        return { "unsupported", {} };
    }

    std::set<std::string> names;

    const auto gather = [&](std::vector<std::string> args)
    {
        args.insert(args.end(), { "--type=service", "--no-legend", "--no-pager", "--plain" });

        const auto result = m_tools.run(kSystemctl, args);

        for (const std::string& line : Text::split(result.output, '\n'))
        {
            if (const std::string name = line.substr(0, line.find(' ')); validName(name))
            {
                names.insert(name);
            }
        }

        return result;
    };

    const auto files = gather({ "list-unit-files" });
    if (const std::string why = reason(files); !why.empty())
    {
        return { why, {} };
    }

    gather({ "list-units", "--all" });

    std::map<std::string, Service> found; // by their own names: an alias is the same service

    const std::vector<std::string> all(names.begin(), names.end());
    constexpr std::size_t kAtOnce = 200;
    for (std::size_t i = 0; i < all.size(); i += kAtOnce)
    {
        for (Seen& s :
             show({ all.begin() + std::ptrdiff_t(i), all.begin() + std::ptrdiff_t(std::min(all.size(), i + kAtOnce)) }))
        {
            found[s.service.name] = std::move(s.service);
        }
    }

    Found<Service> out;

    for (auto& [name, s] : found)
    {
        out.items.push_back(std::move(s));
    }

    return out;
}

SystemdMachine::Seen SystemdMachine::look(const std::string& name)
{
    if (!validName(name))
    {
        return {};
    }

    auto all = show({ name });

    return all.size() == 1 ? std::move(all.front()) : Seen{};
}

base::Process::Outcome SystemdMachine::tell(ServiceOp op, const std::string& id)
{
    static constexpr const char* kVerbs[] = { "start", "stop", "restart", "enable", "disable" };

    return m_tools.run(kSystemctl, { kVerbs[std::size_t(op)], "--no-block", "--no-ask-password", "--", id });
}

manage::Machine::Found<std::string> SystemdMachine::sources()
{
    std::set<std::string> all;
    std::string why;

    for (const char* field : { "SYSLOG_IDENTIFIER", "_SYSTEMD_UNIT" })
    {
        const auto result = m_tools.run(kJournalctl, { "-q", "--no-pager", "-F", field });

        if (!result.started)
        {
            return { "unsupported", {} };
        }

        if (!result.ok())
        {
            why = reason(result);
            continue;
        }

        for (std::string& source : Text::split(result.output, '\n'))
        {
            all.insert(std::move(source));
        }
    }

    all.erase(""); // the output ends in an empty line

    if (!all.empty())
    {
        why.clear();
    }

    return { why, { all.begin(), all.end() } };
}

std::optional<SystemdMachine::Entry> SystemdMachine::entry(std::string_view json)
{
    const auto parsed = Json::parse(json);

    if (!parsed || !parsed->isObject())
    {
        return std::nullopt;
    }

    const Json& message = (*parsed)["MESSAGE"];
    Entry entry;

    if (message.isString())
    {
        entry.line.text = message.asString();
    }
    else if (message.isArray())
    {
        for (const Json& b : message.array())
        {
            entry.line.text += char(b.integer().value_or('?')); // bytes that are no text
        }
    }
    else
    {
        return std::nullopt; // too long for the journal to show
    }

    const std::int64_t level = number((*parsed)["PRIORITY"].asString(), 6);

    entry.line.level = level <= 3   ? LogLevel::Error
                       : level == 4 ? LogLevel::Warning
                       : level <= 6 ? LogLevel::Info
                                    : LogLevel::Debug;
    entry.line.ms = number((*parsed)["__REALTIME_TIMESTAMP"].asString()) / 1000;
    entry.line.source = (*parsed)["SYSLOG_IDENTIFIER"].asString();

    if (entry.line.source.empty())
    {
        entry.line.source = (*parsed)["_COMM"].asString();
    }

    entry.unit = (*parsed)["_SYSTEMD_UNIT"].asString();
    entry.cursor = (*parsed)["__CURSOR"].asString();
    return entry;
}

std::vector<std::string> SystemdMachine::journalArgs(LogLevel level, const std::vector<std::string>& more)
{
    static constexpr const char* kLevels[] = { "3", "4", "6", "7" };
    std::vector<std::string> args
    {
        "-q", "--no-pager", "-o", "json", "--output-fields=MESSAGE,PRIORITY,SYSLOG_IDENTIFIER,_COMM,_SYSTEMD_UNIT",
        "-p", kLevels[std::size_t(level)]
    };

    args.insert(args.end(), more.begin(), more.end());
    return args;
}

// The past comes newest first.
void SystemdMachine::addPast(const Entry& entry, const LogFilter& filter, const Sink& sink, Past* past)
{
    sink.reached(entry.line.ms);

    if (!filter.matches(entry.line, entry.unit))
    {
        return;
    }

    if (past->lines.size() >= past->most)
    {
        past->cut = true;
    }
    else
    {
        past->lines.push_front(manage::Limits::tidy(entry.line));
    }
}

// The past is read from its end, so that a large journal answers at once; what comes after goes on where that began.
std::string SystemdMachine::log(const LogFilter& filter, const Sink& sink)
{
    const std::int64_t now =
        std::chrono::duration_cast<std::chrono::seconds>(base::Time::now().time_since_epoch()).count();

    Past past
    {
        filter.most
    };

    std::string newest;
    const auto until = std::chrono::steady_clock::now() + kPastTime;

    const auto enough = [&]
    {
        return sink.stopped() || sink.enough() || past.cut || std::chrono::steady_clock::now() > until;
    };

    const auto passPastEntry = [&](std::string_view line)
    {
        const auto passed = past.cut ? std::nullopt : entry(line);

        if (!passed)
        {
            return;
        }

        if (newest.empty())
        {
            newest = passed->cursor;
        }

        addPast(*passed, filter, sink, &past);
    };

    const auto ignoreEnd = [] {};
    const std::string since = "--since=@" + std::to_string(now - std::int64_t(filter.minutes) * 60);
    const auto result =
        m_tools.stream(kJournalctl, journalArgs(filter.level, { "-r", since }), passPastEntry, ignoreEnd, enough);

    if (!result.started)
    {
        return "unsupported";
    }

    if (sink.stopped())
    {
        return {};
    }

    if (!result.ok() && !result.cancelled)
    {
        return reason(result);
    }

    past.early = result.cancelled;
    past.tellTo(sink);

    return !filter.follow || sink.stopped() ? std::string() : follow(filter, sink, newest, now);
}

std::string SystemdMachine::follow(const LogFilter& filter, const Sink& sink, const std::string& newest,
                                   std::int64_t from)
{
    const auto passEntry = [&](std::string_view line)
    {
        if (auto passed = entry(line); passed && filter.matches(passed->line, passed->unit))
        {
            sink.line(std::move(passed->line));
        }
    };

    const std::string start = newest.empty() ? "--since=@" + std::to_string(from) : "--after-cursor=" + newest;
    const auto live = m_tools.stream(kJournalctl, journalArgs(filter.level, { "-f", "--no-tail", start }), passEntry,
                                     sink.flush, sink.stopped);

    return sink.stopped() ? "" : live.ok() ? "log-ended" : reason(live);
}

} // namespace updraft::agent
