#include "updraft/agent/LaunchdMachine.h"

#include "updraft/agent/ServiceSpec.h"
#include "updraft/agent/ServiceUnit.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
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

// "launchctl print system" has a part "services = {" with lines of a pid (0: not running), how it last ended, and the
// name;
// "print-disabled" says which of all known ones do not start.
manage::Machine::Found<manage::Service> LaunchdMachine::services()
{
    const auto o = m_tools.run(kLaunchctl, { "print", "system" });

    if (const std::string why = reason(o); !why.empty())
    {
        return { why, {} };
    }

    std::map<std::string, Service> found;

    bool inside = false;
    for (const std::string& line : Text::split(o.output, '\n'))
    {
        if (line == "\tservices = {")
        {
            inside = true;
        }
        else if (inside && line == "\t}")
        {
            break;
        }
        else if (inside)
        {
            const std::string t = Text::trimmed(line);
            const std::size_t space = t.find(' ');
            const std::size_t tab = t.rfind('\t');
            std::uint64_t pid = 0;

            if (space == std::string::npos || tab == std::string::npos || !Text::toUInt64(t.substr(0, space), &pid))
            {
                continue;
            }

            Service s;
            s.name = t.substr(tab + 1);
            s.pid = pid;
            s.state = pid ? ServiceState::Running : ServiceState::Stopped;
            s.atStart = AtStart::On;
            found[s.name] = std::move(s);
        }
    }

    const auto disabled = m_tools.run(kLaunchctl, { "print-disabled", "system" });
    for (const std::string& line : Text::split(disabled.output, '\n'))
    {
        const std::size_t a = line.find('"');
        const std::size_t b = line.rfind('"');

        if (a == std::string::npos || b <= a || !(line.ends_with("=> disabled") || line.ends_with("=> true")))
        {
            continue;
        }

        Service& s = found[line.substr(a + 1, b - a - 1)];

        if (s.name.empty())
        {
            s.state = ServiceState::Stopped;
        }

        s.name = line.substr(a + 1, b - a - 1);
        s.atStart = AtStart::Off;
    }

    Found<Service> out;

    for (auto& [name, s] : found)
    {
        if (name.starts_with("com.apple."))
        {
            s.fixed = "system-service";
        }

        if (name == ServiceUnit::launchdLabel(Scope::System) || (m_tools.self && s.pid == m_tools.self))
        {
            s.fixed = "own-service";
        }

        out.items.push_back(std::move(s));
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
        if (const auto o = load(id); !o.ok())
        {
            return o;
        }

        return m_tools.run(kLaunchctl, { "kickstart", target });
    case ServiceOp::Stop:
        break;
    case ServiceOp::Restart:
        if (const auto o = load(id); !o.ok())
        {
            return o;
        }

        return m_tools.run(kLaunchctl, { "kickstart", "-k", target });
    case ServiceOp::Enable:
        if (const auto o = m_tools.run(kLaunchctl, { "enable", target }); !o.ok())
        {
            return o;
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

    auto o = m_tools.run(kLaunchctl, { "bootout", target });

    if (o.exitCode == kGoing)
    {
        o.exitCode = 0; // settle() sees when it is through
    }

    return o;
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

        if (const auto o = m_tools.run(kPlutil, { "-extract", "Label", "raw", "-o", "-", path });
            o.ok() && Text::trimmed(o.output) == id)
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
    const auto j = Json::parse(json);

    if (!j || !j->isObject() || !(*j)["messageType"].isString() || !(*j)["eventMessage"].isString())
    {
        return std::nullopt; // activities, and the count at the end
    }

    Entry e;
    const std::string& type = (*j)["messageType"].asString();
    const std::string& path = (*j)["processImagePath"].asString();
    e.line.level = type == "Error" || type == "Fault" ? LogLevel::Error
                   : type == "Default"                ? LogLevel::Info
                                                      : LogLevel::Debug;
    e.line.text = (*j)["eventMessage"].asString();
    e.line.source = path.substr(path.rfind('/') + 1);
    e.subsystem = (*j)["subsystem"].asString();
    std::string when = (*j)["timestamp"].asString(); // 2026-12-25 15:19:59.956007-0500

    if (when.size() != 31)
    {
        return std::nullopt;
    }

    when[10] = 'T';
    when.insert(29, ":").erase(23, 3); // as ISO 8601, in milliseconds
    const auto t = base::Time::parseIso(when);

    if (!t)
    {
        return std::nullopt;
    }

    e.line.ms = std::chrono::duration_cast<std::chrono::milliseconds>(t->time_since_epoch()).count();
    return e;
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
        if (auto e = entry(line); e && filter.matches(e->line, e->subsystem))
        {
            out->add(std::move(e->line));
        }
    };

    const auto neverStop = [] {};
    const auto o = m_tools.stream(kLog, only(std::move(args), filter.level), collectEntry, neverStop, stop);
    return !o.started ? "unsupported" : o.cancelled ? std::string() : reason(o);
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
        if (auto e = entry(line); e && filter.matches(e->line, e->subsystem))
        {
            sink.line(std::move(e->line));
        }
    };

    const auto live = m_tools.stream(
        kLog, only({ "stream", "--level", filter.level == LogLevel::Debug ? "debug" : "default" }, filter.level), passEntry,
        sink.flush, sink.stopped);
    return sink.stopped() ? "" : live.ok() ? "log-ended" : reason(live);
}

} // namespace updraft::agent
