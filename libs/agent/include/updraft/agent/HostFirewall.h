#pragma once
// The system's firewall, for SystemKeeper. It is switched on only when that cuts nobody off: whoever waits for connections that people or the
// fleet need (remote sign-in, Updraft's own servers) must have a rule that lets it in.

#include "updraft/agent/Export.h"
#include "updraft/agent/SystemHost.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

// A program that waits for connections from other computers.
struct UPDRAFT_AGENT_EXPORT Listener
{
    std::string program, path; // path: where it is, when that is known
    int port = 0;
    bool udp = false;
    std::uint64_t pid = 0;
    bool remote = false; // known to be the way to this machine's screen

    std::string words() const { return program + " (" + std::to_string(port) + (udp ? "/udp)" : "/tcp)"); }

    // Whether it must not be cut off. `more`: programs that work for Updraft on this machine.
    bool needed(const std::vector<std::string>& more) const;
    // "22", "80,443", "6000:6007" or "6000-6007"
    static bool holds(std::string_view ports, int port);
    static std::vector<Listener> fromSs(std::string_view text);   // ss -H -l -n -t -u -p
    static std::vector<Listener> fromLsof(std::string_view text); // lsof -nP -iTCP -sTCP:LISTEN -F pcn
};

class UPDRAFT_AGENT_EXPORT LinuxFirewall : public SystemPart
{
public:
    LinuxFirewall(SystemHost host, std::vector<std::string> ours)
        : m_host(std::move(host)),
          m_ours(std::move(ours))
    {}

    Seen look(const SystemItem&) override;
    Done apply(const SystemItem&, const base::Json& now) override;
    Done restore(const SystemItem&, const base::Json& before) override;
    static bool ufwLets(const std::string& rules, const std::function<std::string(const std::string&)>& app,
                        const Listener& l); // rules: ufw show added

private:
    std::string tool() const; // "firewalld", "ufw" or ""
    std::string cutOff(const std::string& tool) const;
    std::string setTo(const std::string& tool, bool on) const;
    std::function<bool(const Listener&)> ufw() const;
    std::function<bool(const Listener&)> firewalld() const;
    SystemHost m_host;
    std::vector<std::string> m_ours;
};

class UPDRAFT_AGENT_EXPORT MacFirewall : public SystemPart
{
public:
    explicit MacFirewall(SystemHost host)
        : m_host(std::move(host))
    {}

    Seen look(const SystemItem&) override;
    Done apply(const SystemItem&, const base::Json& now) override;
    Done restore(const SystemItem&, const base::Json& before) override;

private:
    std::string cutOff() const;
    Done setTo(bool on) const;
    SystemHost m_host;
};

// Windows' firewall as far as it matters here. What asks Windows is in FirewallWindows.cpp.
class UPDRAFT_AGENT_EXPORT WindowsFirewall : public SystemPart
{
public:
    struct Rule
    {
        std::string ports, program, service;
        bool tcp = true, udp = true;
        int profiles = 0;
        bool block = false;
    }; // enabled ones for what comes in; "" and "*" = any

    struct Api
    {
        std::function<std::optional<std::vector<bool>>()> profiles; // domain, private, public
        std::function<std::string(const std::vector<bool>&)> set;   // "" or why not
        std::function<int()> current;                               // the profiles of the networks it is on, as bits
        std::function<std::optional<std::vector<Rule>>()> rules;
        std::function<std::optional<std::vector<Listener>>()> listeners;
        std::function<std::optional<bool>()> policy; // a group policy says that it is on, or off
    };

    WindowsFirewall(Api api, std::vector<std::string> ours)
        : m_api(std::move(api)),
          m_ours(std::move(ours))
    {}

    static std::shared_ptr<SystemPart> here(std::vector<std::string> ours);
    Seen look(const SystemItem&) override;
    Done apply(const SystemItem&, const base::Json& now) override;
    Done restore(const SystemItem&, const base::Json& before) override;
    // As in Windows, one rule that blocks beats all that allow. One that may be about this program counts as blocking it.
    static bool lets(const std::vector<Rule>& rules, const Listener& l, int profiles);

private:
    static bool fits(const Rule& r, const Listener& l);
    std::string cutOff() const;
    Api m_api;
    std::vector<std::string> m_ours;
};

} // namespace updraft::agent
