#include "updraft/agent/HostFirewall.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <array>

namespace updraft::agent
{

using base::Json;
using base::Text;
using Is = SystemState::Is;

namespace
{

constexpr const char *kUfw = "/usr/sbin/ufw", *kFirewalld = "/usr/bin/firewall-offline-cmd", *kSs = "/usr/bin/ss",
                     *kMac = "/usr/libexec/ApplicationFirewall/socketfilterfw";

std::vector<std::string> wordsOf(std::string_view line)
{
    std::vector<std::string> out;

    for (std::string& w : Text::split(Text::replaceAll(line, "\t", " "), ' '))
    {
        if (!w.empty())
        {
            out.push_back(std::move(w));
        }
    }

    return out;
}

// "10.0.0.1:22", "[::]:22", "*:22", "127.0.0.53%lo:53": the port, or 0 where only this computer gets there.
int openPort(const std::string& address)
{
    const std::size_t colon = address.rfind(':');
    std::int64_t port = 0;

    if (colon == std::string::npos || !Text::toInt64(address.substr(colon + 1), &port) || port < 1 || port > 65535)
    {
        return 0;
    }

    const std::string host = address.substr(0, colon);
    const bool here = host.starts_with("127.") || host.starts_with("[127.") || host.starts_with("[::1]") ||
                      host.starts_with("[::1%") || host == "::1" || host.ends_with("%lo") ||
                      host.starts_with("[::ffff:127.");
    return here ? 0 : int(port);
}

// The first of them that `lets` says nothing for.
template <class Lets>
std::string firstShutOut(const std::vector<Listener>& all, const std::vector<std::string>& ours, const Lets& lets)
{
    const auto it = std::find_if(all.begin(), all.end(),
                                 [&](const Listener& l)
                                 {
                                     return l.needed(ours) && !lets(l);
                                 });
    return it == all.end() ? "" : "no-rule: " + it->words();
}

} // namespace

// ---- who is listening --------------------------------------------------------------------------------------------------------------------

bool Listener::needed(const std::vector<std::string>& more) const
{
    static constexpr std::array<std::string_view, 11> kRemote
    {
        "sshd", "dropbear", "xrdp", "gnome-remote-de", "krdpserver", "krfb", "x11vnc", "vino", "tigervnc",
        "screensharing", "updraft"
    };

    const std::string low = Text::lower(program);

    if (remote || program == "systemd")
    {
        return true; // systemd waits for the one it starts then, often sshd
    }

    if (!udp && (port == 22 || port == 3389 || port == 5900))
    {
        return true; // whoever holds the socket for them
    }

    if (std::find(more.begin(), more.end(), program) != more.end())
    {
        return true;
    }

    if (udp && port >= 32768)
    {
        return false; // of a question it asked itself
    }

    return std::any_of(kRemote.begin(), kRemote.end(),
                       [&](std::string_view p)
                       {
                           return low.starts_with(p);
                       });
}

bool Listener::holds(std::string_view ports, int port)
{
    for (const std::string& one : Text::split(ports, ','))
    {
        const std::string p = Text::trimmed(one);
        const std::size_t to = p.find_first_of(":-");
        std::int64_t from = 0, until = 0;

        if (!Text::toInt64(p.substr(0, to), &from))
        {
            continue;
        }

        if (to == std::string::npos)
        {
            until = from;
        }
        else if (!Text::toInt64(p.substr(to + 1), &until))
        {
            continue;
        }

        if (port >= from && port <= until)
        {
            return true;
        }
    }

    return false;
}

std::vector<Listener> Listener::fromSs(std::string_view text)
{
    std::vector<Listener> all;

    for (const std::string& line : Text::split(text, '\n'))
    {
        const auto w = wordsOf(line);

        if (w.size() < 6 || (w[0] != "tcp" && w[0] != "udp"))
        {
            continue;
        }

        Listener l;
        l.port = openPort(w[4]);
        l.udp = w[0] == "udp";

        if (l.port == 0)
        {
            continue;
        }

        // users:(("sshd",pid=7,fd=3),("systemd",pid=1,fd=99)): any of them may be the one that matters
        const std::size_t users = line.find("users:(");
        const auto names = Text::split(users == std::string::npos ? "" : line.substr(users), '"');

        for (std::size_t i = 1; i < names.size(); i += 2)
        {
            l.program = names[i];
            all.push_back(l);
        }

        if (names.size() < 2)
        {
            l.program = "port";
            all.push_back(l);
        }
    }

    return all;
}

std::vector<Listener> Listener::fromLsof(std::string_view text)
{
    std::vector<Listener> all;

    Listener now;
    for (const std::string& line : Text::split(text, '\n'))
    {
        if (line.size() < 2)
        {
            continue;
        }

        const std::string value = line.substr(1);
        if (line[0] == 'p')
        {
            now = {};
            Text::toUInt64(value, &now.pid);
        }
        else if (line[0] == 'c')
        {
            now.program = value;
        }
        else if (line[0] == 'n' && (now.port = openPort(value)) != 0)
        {
            all.push_back(now);
        }
    }

    return all;
}

// ---- Linux: ufw or firewalld ------------------------------------------------------------------------------------------------------------

std::string LinuxFirewall::tool() const
{
    return m_host.has(kFirewalld) ? "firewalld" : m_host.has(kUfw) ? "ufw" : "";
}

SystemPart::Seen LinuxFirewall::look(const SystemItem&)
{
    const PostureFact f = PostureCollector::fromRoot(m_host.root(), m_host.exec()).facts["security.firewall"];
    const std::string with = tool();
    const Json now = Json().set("tool", with).set("on", f.known() && f.value.asString() == "on");

    if (now["on"].asBool())
    {
        return { { Is::InPlace, "" }, now };
    }

    if (with.empty())
    {
        return { { Is::Impossible, "no-firewall" }, now };
    }

    // Rules somebody made with nftables or iptables themselves: a second firewall on top would undo or double them.
    if (!f.known() && f.reason != "no-tool")
    {
        return
        {
            { f.reason == "rules" ? Is::Elsewhere : Is::Unknown, f.reason == "rules" ? "own-rules" : f.reason },
            now
        };
    }

    const std::string cut = cutOff(with);
    return { cut.empty() ? SystemState{ Is::Differs, "" } : SystemState{ Is::Failed, cut }, now };
}

std::string LinuxFirewall::cutOff(const std::string& with) const
{
    const auto listening = m_host.ask(kSs, { "-H", "-l", "-n", "-t", "-u", "-p" });

    if (!listening)
    {
        return "listeners-unknown";
    }

    return firstShutOut(Listener::fromSs(*listening), m_ours, with == "ufw" ? ufw() : firewalld());
}

std::function<bool(const Listener&)> LinuxFirewall::ufw() const
{
    std::string why;
    const std::string standard = m_host.text("/etc/default/ufw", &why).asString();
    const bool open = Text::contains(standard, "\nDEFAULT_INPUT_POLICY=\"ACCEPT\"");
    const std::string rules = m_host.ask(kUfw, { "show", "added" }).value_or("");
    const auto app = [this](const std::string& name)
    {
        return m_host.ask(kUfw, { "app", "info", name }).value_or("");
    };

    return [open, rules, app](const Listener& l)
    {
        return open || ufwLets(rules, app, l);
    };
}

namespace
{

// One line of `ufw show added`, as far as it says who may come in.
struct UfwRule
{
    bool in = false, allow = false;
    bool bound = false;     // only for the computer itself
    std::string ports, app; // both empty: every port
    std::string protocol;   // "" = both

    static UfwRule of(const std::string& line)
    {
        UfwRule r;
        auto w = wordsOf(line);

        if (w.size() < 3 || w[0] != "ufw" || w[1] == "route")
        {
            return r;
        }

        r.allow = w[1] == "allow" || w[1] == "limit";
        w.erase(w.begin(), w.begin() + 2);

        if (w[0] == "out")
        {
            return r;
        }

        r.in = true;

        if (w[0] == "in")
        {
            w.erase(w.begin());
        }

        if (w.size() > 1 && w[0] == "on")
        {
            r.bound = w[1] == "lo";
            w.erase(w.begin(), w.begin() + 2);
        }

        if (!w.empty() && w[0].starts_with("log"))
        {
            w.erase(w.begin());
        }

        const auto after = [&w](std::string_view word, std::size_t from)
        {
            for (std::size_t i = from; i + 1 < w.size(); ++i)
            {
                if (w[i] == word)
                {
                    return i + 1;
                }
            }

            return std::size_t(0);
        };

        if (after("from", 0) || after("to", 0))
        {
            const std::size_t to = after("to", 0), port = to ? after("port", to) : 0, app = to ? after("app", to) : 0,
                              proto = after("proto", 0);

            if (port)
            {
                r.ports = w[port];
            }

            if (app)
            {
                r.app = joined(w, app);
            }

            if (proto)
            {
                r.protocol = w[proto];
            }

            return r;
        }

        const std::string what = joined(w, 0);
        const std::size_t slash = what.find('/');
        if (!what.empty() && what[0] >= '0' && what[0] <= '9')
        {
            r.ports = what.substr(0, slash);
            r.protocol = slash == std::string::npos ? "" : what.substr(slash + 1);
        }
        else
        {
            r.app = what;
        }

        return r;
    }

    static std::string joined(const std::vector<std::string>& w, std::size_t from)
    {
        std::string all;

        for (std::size_t i = from; i < w.size() && w[i] != "comment"; ++i)
        {
            all += (all.empty() ? "" : " ") + w[i];
        }

        return Text::replaceAll(all, "'", "");
    }
};

// "80,443/tcp": the ports of a service or an application, in words between spaces
bool listed(const std::string& ports, const Listener& l)
{
    for (const std::string& one : wordsOf(ports))
    {
        const std::size_t slash = one.find('/');
        if (Listener::holds(one.substr(0, slash), l.port) &&
            (slash == std::string::npos || one.substr(slash + 1) == (l.udp ? "udp" : "tcp")))
        {
            return true;
        }
    }

    return false;
}

// The rest of the line that starts with `name:`; `ufw app info` has it on the lines below.
std::string field(const std::string& text, const std::string& name)
{
    std::string out;

    bool in = false;
    for (const std::string& raw : Text::split(text, '\n'))
    {
        const std::string line = Text::trimmed(raw);
        if (const std::size_t colon = line.find(':'); colon != std::string::npos && line.find(' ') > colon)
        {
            in = line.substr(0, colon) == name;

            if (in)
            {
                out += line.substr(colon + 1);
            }
        }
        else if (in)
        {
            out += " " + line;
        }
    }

    return Text::trimmed(out);
}

} // namespace

// The first rule that fits decides, as in ufw. One that lets in only some computers counts: somebody chose them.
bool LinuxFirewall::ufwLets(const std::string& rules, const std::function<std::string(const std::string&)>& app,
                            const Listener& l)
{
    for (const std::string& line : Text::split(rules, '\n'))
    {
        const UfwRule r = UfwRule::of(line);

        if (!r.in || (r.bound && r.allow) ||
            (!r.protocol.empty() && r.protocol != "any" && r.protocol != (l.udp ? "udp" : "tcp")))
        {
            continue;
        }

        const bool fits = !r.app.empty() ? listed(field(app(r.app), "Ports") + " " + field(app(r.app), "Port"), l)
                                         : r.ports.empty() || Listener::holds(r.ports, l.port);
        if (fits)
        {
            return r.allow;
        }
    }

    return false;
}

std::function<bool(const Listener&)> LinuxFirewall::firewalld() const
{
    const std::string zone = m_host.ask(kFirewalld, { "--list-all" }).value_or("");
    std::string ports = field(zone, "ports");

    for (const std::string& service : wordsOf(field(zone, "services")))
    {
        ports += " " + field(m_host.ask(kFirewalld, { "--info-service=" + service }).value_or(""), "ports");
    }

    const bool open = field(zone, "target") == "ACCEPT";
    return [open, ports](const Listener& l)
    {
        return open || listed(ports, l);
    };
}

std::string LinuxFirewall::setTo(const std::string& with, bool on) const
{
    if (with == "firewalld")
    {
        return m_host.setUnit("firewalld.service", on);
    }

    if (with != "ufw")
    {
        return "no-tool";
    }

    if (!on)
    {
        return m_host.tell(kUfw, { "disable" });
    }

    if (const std::string why = m_host.tell(kUfw, { "--force", "enable" }); !why.empty())
    {
        return why;
    }

    return m_host.setUnit(
        "ufw.service",
        true); // also when it starts with the system: right after ufw was installed it does, and hasn't yet
}

SystemPart::Done LinuxFirewall::apply(const SystemItem&, const Json& now)
{
    const std::string why = setTo(now["tool"].asString(), true);
    return { why.empty(), why };
}

SystemPart::Done LinuxFirewall::restore(const SystemItem&, const Json& before)
{
    const std::string why = setTo(before["tool"].asString(), before["on"].asBool());
    return { why.empty(), why };
}

// ---- macOS -------------------------------------------------------------------------------------------------------------------------------

SystemPart::Seen MacFirewall::look(const SystemItem&)
{
    const PostureFact f = PostureCollector::run(m_host.exec(), kMac, { "--getglobalstate" },
                                                [](const auto& o)
                                                {
                                                    return o.exitCode == 0 ? PostureParser::macFirewall(o.output)
                                                                           : PostureFact::unknown("failed");
                                                });

    if (!f.known())
    {
        return { { Is::Unknown, f.reason }, {} };
    }

    const bool on = f.value.asString() == "on";
    const Json now = Json().set("on", on);

    if (on)
    {
        return { { Is::InPlace, "" }, now };
    }

    MacPreferences profiles(m_host);
    if (profiles.managed("com.apple.security.firewall", "EnableFirewall"))
    {
        return { { Is::Elsewhere, "managed" }, now };
    }

    const std::string cut = cutOff();
    return { cut.empty() ? SystemState{ Is::Differs, "" } : SystemState{ Is::Failed, cut }, now };
}

// What comes with macOS is let in while it is switched on in Sharing, unless everything is shut. Our own servers have to be on the list.
std::string MacFirewall::cutOff() const
{
    const auto listening = m_host.exec()("/usr/sbin/lsof", { "-nP", "-iTCP", "-sTCP:LISTEN", "-F", "pcn" });
    const auto all = m_host.ask(kMac, { "--getblockall" });

    if (!listening.started || listening.timedOut || listening.cancelled || !all)
    {
        return "listeners-unknown"; // lsof: 1 when nobody listens
    }

    const bool shut = !Text::contains(Text::lower(*all), "disabled");
    return firstShutOut(
        Listener::fromLsof(listening.output), {},
        [&](const Listener& l)
        {
            if (shut)
            {
                return false;
            }

            if (!Text::lower(l.program).starts_with("updraft"))
            {
                return true;
            }

            const std::string path =
                Text::trimmed(m_host.ask("/bin/ps", { "-p", std::to_string(l.pid), "-o", "comm=" }).value_or(""));
            return path.starts_with('/') &&
                   Text::contains(m_host.ask(kMac, { "--getappblocked", path }).value_or(""), "permitted");
        });
}

SystemPart::Done MacFirewall::setTo(bool on) const
{
    const std::string why = m_host.tell(kMac, { "--setglobalstate", on ? "on" : "off" });
    return { why.empty(), why };
}

SystemPart::Done MacFirewall::apply(const SystemItem&, const Json&)
{
    return setTo(true);
}

SystemPart::Done MacFirewall::restore(const SystemItem&, const Json& before)
{
    return setTo(before["on"].asBool());
}

// ---- Windows -----------------------------------------------------------------------------------------------------------------------------

SystemPart::Seen WindowsFirewall::look(const SystemItem&)
{
    const auto profiles = m_api.profiles();

    if (!profiles)
    {
        return { { Is::Unknown, "failed" }, {} };
    }

    Json now = Json::Array{};

    for (const bool on : *profiles)
    {
        now.push(on);
    }

    if (const auto policy = m_api.policy())
    {
        return { *policy ? SystemState{ Is::InPlace, "" } : SystemState{ Is::Elsewhere, "managed" }, now };
    }

    if (std::all_of(profiles->begin(), profiles->end(),
                    [](bool on)
                    {
                        return on;
                    }))
    {
        return { { Is::InPlace, "" }, now };
    }

    const std::string cut = cutOff();
    return { cut.empty() ? SystemState{ Is::Differs, "" } : SystemState{ Is::Failed, cut }, now };
}

bool WindowsFirewall::fits(const Rule& r, const Listener& l)
{
    if (!(l.udp ? r.udp : r.tcp))
    {
        return false;
    }

    if (!r.ports.empty() && r.ports != "*" && !Listener::holds(r.ports, l.port))
    {
        return false;
    }

    if (!r.block && !r.service.empty() && r.service != "*" && !l.remote && l.port != 3389 && l.port != 22)
    {
        return false; // a rule for one service, and which this is can't be told
    }

    return r.program.empty() || r.program == "System" || Text::lowerUnicode(r.program) == Text::lowerUnicode(l.path);
}

bool WindowsFirewall::lets(const std::vector<Rule>& rules, const Listener& l, int profiles)
{
    if (std::any_of(rules.begin(), rules.end(),
                    [&](const Rule& r)
                    {
                        return r.block && (r.profiles & profiles) != 0 && fits(r, l);
                    }))
    {
        return false;
    }

    return std::any_of(rules.begin(), rules.end(),
                       [&](const Rule& r)
                       {
                           return !r.block && (r.profiles & profiles) == profiles && fits(r, l);
                       });
}

std::string WindowsFirewall::cutOff() const
{
    const auto listening = m_api.listeners();
    const auto rules = m_api.rules();

    if (!listening || !rules)
    {
        return "listeners-unknown";
    }

    const int profiles = m_api.current();
    return firstShutOut(*listening, m_ours,
                        [&](const Listener& l)
                        {
                            return lets(*rules, l, profiles);
                        });
}

SystemPart::Done WindowsFirewall::apply(const SystemItem&, const Json&)
{
    const std::string why = m_api.set({ true, true, true });
    return { why.empty(), why };
}

SystemPart::Done WindowsFirewall::restore(const SystemItem&, const Json& before)
{
    std::vector<bool> was;

    for (const Json& on : before.array())
    {
        was.push_back(on.asBool());
    }

    if (was.size() != 3)
    {
        return { false, "failed" };
    }

    const std::string why = m_api.set(was);
    return { why.empty(), why };
}

#ifndef _WIN32
std::shared_ptr<SystemPart> WindowsFirewall::here(std::vector<std::string>)
{
    return nullptr;
} // FirewallWindows.cpp has the real one
#endif

} // namespace updraft::agent
