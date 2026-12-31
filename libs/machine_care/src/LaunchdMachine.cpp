#include "updraft/machine_care/LaunchdMachine.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/machine_care/ServiceSpec.h"
#include "updraft/machine_care/ServiceUnit.h"
#include "updraft/uds/Files.h"

#include <algorithm>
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

constexpr const char* kLaunchctl = "/bin/launchctl";
constexpr const char* kLog = "/usr/bin/log";
constexpr const char* kPlutil = "/usr/bin/plutil";
// how launchctl ends: no such service; still at it
constexpr int kUnknown = 113;
constexpr int kGoing = 36;

}

std::optional<manage::Service> LaunchdMachine::serviceIn(const std::string& line)
{
    const std::size_t space = line.find(' ');
    const std::size_t tab = line.rfind('\t');
    std::uint64_t pid = 0;

    if (space == std::string::npos || tab == std::string::npos || !Text::toUInt64(line.substr(0, space), &pid))
    {
        return std::nullopt;
    }

    Service service;
    service.name = line.substr(tab + 1);
    service.pid = pid;
    service.state = pid ? ServiceState::Running : ServiceState::Stopped;
    service.atStart = AtStart::On;

    return service;
}

std::map<std::string, manage::Service> LaunchdMachine::servicesIn(const std::string& printed)
{
    std::map<std::string, Service> found;

    bool inside = false;
    for (const std::string& line : Text::split(printed, '\n'))
    {
        if (line == "\tservices = {")
        {
            inside = true;
            continue;
        }

        if (inside && line == "\t}")
        {
            break;
        }

        if (auto service = inside ? serviceIn(Text::trimmed(line)) : std::nullopt)
        {
            found[service->name] = std::move(*service);
        }
    }

    return found;
}

void LaunchdMachine::noteDisabled(const std::string& printed, std::map<std::string, Service>* services)
{
    for (const std::string& line : Text::split(printed, '\n'))
    {
        const std::size_t open = line.find('"');
        const std::size_t close = line.rfind('"');

        if (open == std::string::npos || close <= open || !(line.ends_with("=> disabled") || line.ends_with("=> true")))
        {
            continue;
        }

        const std::string name = line.substr(open + 1, close - open - 1);
        Service& service = (*services)[name];

        if (service.name.empty())
        {
            service.state = ServiceState::Stopped;
        }

        service.name = name;
        service.atStart = AtStart::Off;
    }
}

// "launchctl print system" has a part "services = {" with lines of a pid (0: not running), how it last ended, and the
// name;
// "print-disabled" says which of all known ones do not start.
manage::Machine::Found<manage::Service> LaunchdMachine::services()
{
    const auto result = m_tools.run(kLaunchctl, { "print", "system" });

    if (const std::string why = reason(result); !why.empty())
    {
        return { why, {} };
    }

    std::map<std::string, Service> found = servicesIn(result.output);

    noteDisabled(m_tools.run(kLaunchctl, { "print-disabled", "system" }).output, &found);

    Found<Service> out;

    for (auto& [name, service] : found)
    {
        if (name.starts_with("com.apple."))
        {
            service.fixed = "system-service";
        }

        if (name == ServiceUnit::launchdLabel(Scope::System) || (m_tools.self && service.pid == m_tools.self))
        {
            service.fixed = "own-service";
        }

        out.items.push_back(std::move(service));
    }

    return out;
}

LaunchdMachine::Seen LaunchdMachine::look(const std::string& name)
{
    for (Service& s : services().items)
    {
        if (s.name == name)
        {
            return { s, std::to_string(s.pid) };
        }
    }

    return {};
}

base::Process::Outcome LaunchdMachine::tell(ServiceOp op, const std::string& id)
{
    const std::string target = "system/" + id;

    switch (op)
    {
    case ServiceOp::Start:
        if (const auto loaded = load(id); !loaded.ok())
        {
            return loaded;
        }

        return m_tools.run(kLaunchctl, { "kickstart", target });
    case ServiceOp::Stop:
        break;
    case ServiceOp::Restart:
        if (const auto loaded = load(id); !loaded.ok())
        {
            return loaded;
        }

        return m_tools.run(kLaunchctl, { "kickstart", "-k", target });
    case ServiceOp::Enable:
        if (const auto result = m_tools.run(kLaunchctl, { "enable", target }); !result.ok())
        {
            return result;
        }

        return load(id);
    case ServiceOp::Disable:
        return m_tools.run(kLaunchctl, { "disable", target });
    }

    // launchd starts one with KeepAlive again after a signal, disabled or not. One that isn't to start any more is
    // taken out.
    if (look(id).service.atStart != AtStart::Off)
    {
        return m_tools.run(kLaunchctl, { "kill", "SIGTERM", target });
    }

    auto result = m_tools.run(kLaunchctl, { "bootout", target });

    if (result.exitCode == kGoing)
    {
        result.exitCode = 0; // settle() sees when it is through
    }

    return result;
}

// One that was disabled when the Mac started, or stopped since, is unknown to launchd until its file is loaded.
base::Process::Outcome LaunchdMachine::load(const std::string& id)
{
    auto known = m_tools.run(kLaunchctl, { "print", "system/" + id });

    if (known.exitCode != kUnknown)
    {
        return known;
    }

    const std::string file = fileOf(id);

    return file.empty() ? known : m_tools.run(kLaunchctl, { "bootstrap", "system", file });
}

// Usually named as the service is, but only the label in it counts.
std::string LaunchdMachine::fileOf(const std::string& id)
{
    bool ok = false;
    std::vector<std::string> files = uds::Files::list(daemons, &ok);

    const auto matches = [&](const std::string& f)
    {
        return f == id + ".plist";
    };

    std::stable_partition(files.begin(), files.end(), matches);

    for (const std::string& f : files)
    {
        const std::string path = daemons + "/" + f;

        if (!f.ends_with(".plist"))
        {
            continue;
        }

        if (const auto result = m_tools.run(kPlutil, { "-extract", "Label", "raw", "-o", "-", path });
            result.ok() && Text::trimmed(result.output) == id)
        {
            return path;
        }
    }

    return {};
}

// The log has no list of who writes it; whoever runs now is the best there is.
manage::Machine::Found<std::string> LaunchdMachine::sources()
{
    std::set<std::string> all{ "kernel" };

    for (const manage::Process& p : m_tools.processes())
    {
        all.insert(p.name);
    }

    return { {}, { all.begin(), all.end() } };
}

std::optional<LaunchdMachine::Entry> LaunchdMachine::entry(std::string_view json)
{
    const auto parsed = Json::parse(json);

    if (!parsed || !parsed->isObject() || !(*parsed)["messageType"].isString() || !(*parsed)["eventMessage"].isString())
    {
        return std::nullopt; // activities, and the count at the end
    }

    Entry entry;
    const std::string& type = (*parsed)["messageType"].asString();
    const std::string& path = (*parsed)["processImagePath"].asString();
    entry.line.level = type == "Error" || type == "Fault" ? LogLevel::Error
                       : type == "Default"                ? LogLevel::Info
                                                          : LogLevel::Debug;
    entry.line.text = (*parsed)["eventMessage"].asString();
    entry.line.source = path.substr(path.rfind('/') + 1);
    entry.subsystem = (*parsed)["subsystem"].asString();
    std::string when = (*parsed)["timestamp"].asString(); // 2026-12-25 15:19:59.956007-0500

    if (when.size() != 31)
    {
        return std::nullopt;
    }

    when[10] = 'T';
    when.insert(29, ":").erase(23, 3); // as ISO 8601, in milliseconds

    const auto iso = base::Time::parseIso(when);

    if (!iso)
    {
        return std::nullopt;
    }

    entry.line.ms = std::chrono::duration_cast<std::chrono::milliseconds>(iso->time_since_epoch()).count();
    return entry;
}

std::vector<std::string> LaunchdMachine::only(std::vector<std::string> args, LogLevel level)
{
    args.insert(args.end(), { "--style", "ndjson" });

    if (level <= LogLevel::Warning)
    {
        args.insert(args.end(),
                    { "--predicate", "messageType == error OR messageType == fault" }); // a Mac has no warnings
    }

    return args;
}

std::string LaunchdMachine::read(const LogFilter& filter, std::int64_t from, std::int64_t to, Past* out,
                                 const std::function<bool()>& stop)
{
    std::vector<std::string> args{ "show", "--start", "@" + std::to_string(from), "--end", "@" + std::to_string(to) };

    if (filter.level == LogLevel::Debug)
    {
        args.insert(args.end(), { "--info", "--debug" });
    }

    const auto collectEntry = [&](std::string_view line)
    {
        if (auto currentEntry = entry(line);
            currentEntry && filter.matches(currentEntry->line, currentEntry->subsystem))
        {
            out->add(std::move(currentEntry->line));
        }
    };

    const auto neverStop = [] {};
    const auto result = m_tools.stream(kLog, only(std::move(args), filter.level), collectEntry, neverStop, stop);

    return !result.started ? "unsupported" : result.cancelled ? std::string() : reason(result);
}

// A Mac writes tens of thousands of lines a minute and shows them oldest first: so the past is read in slices from its
// end, each longer than the one after it, until there is enough. Between the last slice and what comes live a second
// may be missing.
std::string LaunchdMachine::log(const LogFilter& filter, const Sink& sink)
{
    const auto now = []
    {
        return std::chrono::duration_cast<std::chrono::seconds>(base::Time::now().time_since_epoch()).count();
    };

    const auto until = std::chrono::steady_clock::now() + kPastTime;

    const auto stop = [&]
    {
        return sink.stopped() || sink.enough() || std::chrono::steady_clock::now() > until;
    };

    const std::int64_t begin = now();
    const std::int64_t oldest = begin - std::int64_t(filter.minutes) * 60;

    Past past
    {
        filter.most
    };

    std::int64_t to = begin;

    std::int64_t length = 60;
    for (; to > oldest && !past.cut && !stop(); length *= 3)
    {
        const std::int64_t from = std::max(oldest, to - length);

        Past slice
        {
            filter.most
        };

        if (const std::string why = read(filter, from, to, &slice, stop); !why.empty())
        {
            return why;
        }

        if (stop())
        {
            break; // half a slice has the oldest of its lines: not what comes next
        }

        past.before(std::move(slice));
        to = from;
        sink.reached(to * 1000);
    }

    if (sink.stopped())
    {
        return {};
    }

    past.early = to > oldest;

    if (Past since{ filter.most }; filter.follow && read(filter, begin, now() + 1, &since, sink.stopped).empty())
    {
        since.before(std::move(past));
        past = std::move(since);
    }

    past.tellTo(sink);

    if (!filter.follow || sink.stopped())
    {
        return {};
    }

    const auto passEntry = [&](std::string_view line)
    {
        if (auto currentEntry = entry(line);
            currentEntry && filter.matches(currentEntry->line, currentEntry->subsystem))
        {
            sink.line(std::move(currentEntry->line));
        }
    };

    const auto live = m_tools.stream(
        kLog, only({ "stream", "--level", filter.level == LogLevel::Debug ? "debug" : "default" }, filter.level),
        passEntry, sink.flush, sink.stopped);

    return sink.stopped() ? "" : live.ok() ? "log-ended" : reason(live);
}

} // namespace updraft::agent
