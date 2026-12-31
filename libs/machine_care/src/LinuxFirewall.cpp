#include "updraft/machine_care/LinuxFirewall.h"

#include "FirewallText.h"
#include "UfwRule.h"
#include "updraft/base/Text.h"
#include "updraft/machine_care/Listener.h"

namespace updraft::agent
{

using base::Json;
using base::Text;
using Is = SystemState::Is;

namespace
{

constexpr const char* kUfw = "/usr/sbin/ufw";
constexpr const char* kFirewalld = "/usr/bin/firewall-offline-cmd";
constexpr const char* kSs = "/usr/bin/ss";

}

std::string LinuxFirewall::tool() const
{
    return m_host.has(kFirewalld) ? "firewalld" : m_host.has(kUfw) ? "ufw" : "";
}

SystemPart::Seen LinuxFirewall::look(const SystemItem&)
{
    const PostureFact fact = PostureCollector::fromRoot(m_host.root(), m_host.exec()).facts["security.firewall"];
    const std::string with = tool();
    const Json now = Json().set("tool", with).set("on", fact.known() && fact.value.asString() == "on");

    if (now["on"].asBool())
    {
        return { { Is::InPlace, "" }, now };
    }

    if (with.empty())
    {
        return { { Is::Impossible, "no-firewall" }, now };
    }

    // Rules somebody made with nftables or iptables themselves: a second firewall on top would undo or double them.
    if (!fact.known() && fact.reason != "no-tool")
    {
        return
        {
            {
                fact.reason == "rules" ? Is::Elsewhere : Is::Unknown, fact.reason == "rules" ? "own-rules" : fact.reason
            },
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

    return FirewallText::firstShutOut(Listener::fromSs(*listening), m_ours, with == "ufw" ? ufw() : firewalld());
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

// "80,443/tcp": the ports of a service or an application, in words between spaces
bool LinuxFirewall::listed(const std::string& ports, const Listener& l)
{
    for (const std::string& one : base::Text::words(ports))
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
std::string LinuxFirewall::field(const std::string& text, const std::string& name)
{
    std::string out;

    bool in = false;
    for (const std::string& raw : Text::split(text, '\n'))
    {
        const std::string line = Text::trimmed(raw);
        const std::size_t colon = line.find(':');
        const bool begins = colon != std::string::npos && line.find(' ') > colon;

        if (begins)
        {
            in = line.substr(0, colon) == name;
        }

        if (in)
        {
            out += begins ? line.substr(colon + 1) : " " + line;
        }
    }

    return Text::trimmed(out);
}

// The first rule that fits decides, as in ufw. One that lets in only some computers counts: somebody chose them.
bool LinuxFirewall::ufwLets(const std::string& rules, const std::function<std::string(const std::string&)>& app,
                            const Listener& l)
{
    for (const std::string& line : Text::split(rules, '\n'))
    {
        const UfwRule rule = UfwRule::of(line);

        if (!rule.in || (rule.bound && rule.allow) ||
            (!rule.protocol.empty() && rule.protocol != "any" && rule.protocol != (l.udp ? "udp" : "tcp")))
        {
            continue;
        }

        const bool fits = !rule.app.empty()
                              ? listed(field(app(rule.app), "Ports") + " " + field(app(rule.app), "Port"), l)
                              : rule.ports.empty() || Listener::holds(rule.ports, l.port);
        if (fits)
        {
            return rule.allow;
        }
    }

    return false;
}

std::function<bool(const Listener&)> LinuxFirewall::firewalld() const
{
    const std::string zone = m_host.ask(kFirewalld, { "--list-all" }).value_or("");
    std::string ports = field(zone, "ports");

    for (const std::string& service : base::Text::words(field(zone, "services")))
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

} // namespace updraft::agent
