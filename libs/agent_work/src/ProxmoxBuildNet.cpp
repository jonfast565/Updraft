#include "updraft/agent_work/ProxmoxBuildNet.h"

#include "NewBridge.h"
#include "PveChanges.h"
#include "Role.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/boot_net/Ipv4.h"

#include <algorithm>

namespace updraft::agent
{

using base::Fs;
using base::Json;
using base::Text;

namespace
{

constexpr Role kNet
{
    "UpdraftNet",
    "SDN.Use"
};

// The rules are in chains of their own, which are made anew each time, and come before everybody else's. What a VM
// starts is let through to the internet; what somebody else starts never gets to a VM.
constexpr const char* kScript = R"sh(#!/bin/sh
# Made by updraftd proxmox-setup --builds. Who changes the network runs that again.
set -eu
bridge=@BRIDGE@
net=@NET@
chain=UPDRAFT-$bridge
run=/run/updraft-$bridge

jump() { # table chain match...: once, and first
    table=$1 from=$2; shift 2
    while iptables -w -t "$table" -D "$from" "$@" 2>/dev/null; do :; done
    [ "$action" = down ] || iptables -w -t "$table" -I "$from" 1 "$@"
}

jump6() {
    from=$1; shift
    while ip6tables -w -D "$from" "$@" 2>/dev/null; do :; done
    [ "$action" = down ] || ip6tables -w -I "$from" 1 "$@"
}

jumps() {
    jump filter FORWARD -i "$bridge" -j "$chain-OUT"
    jump filter FORWARD -o "$bridge" -j "$chain-IN"
    jump filter INPUT -i "$bridge" -j "$chain-HOST"
    jump nat POSTROUTING -s "$net" ! -o "$bridge" -j MASQUERADE
    # No IPv6 on it at all: every rule above is about IPv4.
    jump6 FORWARD -i "$bridge" -j DROP
    jump6 FORWARD -o "$bridge" -j DROP
    jump6 INPUT -i "$bridge" -j DROP
}

addresses() {
    if [ -f "$run.pid" ]; then
        kill "$(cat "$run.pid")" 2>/dev/null || true
        rm -f "$run.pid"
    fi
    [ "$action" = down ] || @DNSMASQ@ --conf-file=/dev/null --interface="$bridge" --except-interface=lo \
        --bind-interfaces --port=0 --dhcp-authoritative --dhcp-range=@FIRST@,@LAST@,@MASK@,5m \
        --dhcp-option=option:router,@OWN@ --dhcp-option=option:dns-server,@DNS@ \
        --dhcp-leasefile="$run.leases" --pid-file="$run.pid"
}

action=${1:-}
case "$action" in
up)
    iptables-restore -w --noflush <<RULES
*filter
:$chain-OUT - [0:0]
:$chain-IN - [0:0]
:$chain-HOST - [0:0]
-A $chain-OUT ! -s $net -j DROP
-A $chain-OUT -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT
@REACH_OUT@-A $chain-OUT -d 0.0.0.0/8 -j DROP
-A $chain-OUT -d 10.0.0.0/8 -j DROP
-A $chain-OUT -d 100.64.0.0/10 -j DROP
-A $chain-OUT -d 127.0.0.0/8 -j DROP
-A $chain-OUT -d 169.254.0.0/16 -j DROP
-A $chain-OUT -d 172.16.0.0/12 -j DROP
-A $chain-OUT -d 192.168.0.0/16 -j DROP
-A $chain-OUT -d 224.0.0.0/3 -j DROP
-A $chain-OUT -o @OUT@ -j ACCEPT
-A $chain-OUT -j DROP
-A $chain-IN -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT
-A $chain-IN -j DROP
-A $chain-HOST -p udp --sport 68 --dport 67 -j ACCEPT
@REACH_HOST@-A $chain-HOST -j DROP
COMMIT
RULES
    jumps
    [ ! -e /proc/sys/net/ipv6 ] || echo 1 > "/proc/sys/net/ipv6/conf/$bridge/disable_ipv6"
    addresses
    echo 1 > /proc/sys/net/ipv4/ip_forward # last: nothing is passed on before the rules are there
    ;;
down)
    addresses
    jumps
    for part in OUT IN HOST; do
        iptables -w -F "$chain-$part" 2>/dev/null || true
        iptables -w -X "$chain-$part" 2>/dev/null || true
    done
    ;;
*)
    echo "usage: $0 up|down" >&2
    exit 2
    ;;
esac
)sh";

}

std::string ProxmoxBuildNet::checkReach()
{
    if (m_opt.reach.empty())
    {
        return {};
    }

    const std::size_t colon = m_opt.reach.find(':');
    const auto address = boot_net::Ipv4::parse(m_opt.reach.substr(0, colon));
    std::int64_t port = 0;

    if (colon == std::string::npos || !address || !Text::toInt64(m_opt.reach.substr(colon + 1), &port) || port < 1 ||
        port > 65535)
    {
        return "--reach takes one address and port, such as 192.168.1.5:8443";
    }

    m_reach = Reach
    {
        boot_net::Ipv4::text(*address),
        port
    };

    return {};
}

std::string ProxmoxBuildNet::check()
{
    if (!ProxmoxSetup::isBridgeName(m_opt.bridge) || m_opt.bridge.size() > 15)
    {
        return "--builds must name a new bridge, such as vmbr2";
    }

    if (!(m_net = ProxmoxSetup::subnetFrom(m_opt.address)))
    {
        return "--address must be this server's private address on the new bridge, with a /16 to /28, such as 10.30.0.1/24";
    }

    if (!ProxmoxSetup::isBridgeName(m_opt.natOut) || m_opt.natOut == m_opt.bridge)
    {
        return "--nat must name the bridge that leads to the internet, such as vmbr0";
    }

    for (const std::string& one : Text::split(m_opt.dns, ','))
    {
        const auto server = boot_net::Ipv4::parse(one);

        if (!server)
        {
            return "--dns takes addresses of name servers, such as 1.1.1.1,9.9.9.9";
        }

        m_dns.push_back(boot_net::Ipv4::text(*server));
    }

    if (const std::string why = checkReach(); !why.empty())
    {
        return why;
    }

    if (Fs::existsAny(m_opt.sysNet + "/" + m_opt.bridge))
    {
        return m_opt.bridge + " is there already: --builds makes a bridge of its own";
    }

    if (!Fs::existsAny(m_opt.dnsmasq))
    {
        return "--builds needs dnsmasq: apt install --no-install-recommends dnsmasq-base";
    }

    return NewBridge(m_opt.bridge, m_opt.interfaces, m_opt.sysNet).check(*m_net, m_opt.natOut, m_exec);
}

std::string ProxmoxBuildNet::script() const
{
    std::string reachOut;
    std::string reachHost;

    if (m_reach) // it may be this server itself
    {
        const std::string rule =
            " -d " + m_reach->address + " -p tcp --dport " + std::to_string(m_reach->port) + " -j ACCEPT\n";

        reachOut = "-A $chain-OUT" + rule;
        reachHost = "-A $chain-HOST" + rule;
    }

    std::string out = kScript;

    for (const auto& [name, value] :
         std::vector<std::pair<std::string, std::string>>
         {
             { "@BRIDGE@", m_opt.bridge },
             { "@NET@", m_net->text },
             { "@OUT@", m_opt.natOut },
             { "@OWN@", m_net->own },
             { "@FIRST@", m_net->first },
             { "@LAST@", m_net->last },
             { "@MASK@", m_net->netmask },
             { "@DNS@", Text::join(m_dns, ",") },
             { "@DNSMASQ@", m_opt.dnsmasq },
             { "@REACH_OUT@", reachOut },
             { "@REACH_HOST@", reachHost }
         })
    {
        out = Text::replaceAll(out, name, value);
    }

    return out;
}

std::string ProxmoxBuildNet::stanza() const
{
    return ProxmoxSetup::stanza(m_opt.bridge, *m_net, "") + "\tpost-up   sh " + scriptFile() + " up\n\tpre-down  sh " +
           scriptFile() + " down\n";
}

std::optional<std::string> ProxmoxBuildNet::guestRights(std::string* why) const
{
    const auto version = m_exec("pveversion", {});
    const std::string start = "pve-manager/";
    const std::size_t at = version.output.find(start);
    std::int64_t major = 0;

    if (version.ok() && at != std::string::npos)
    {
        const std::string rest = version.output.substr(at + start.size());

        (void)Text::toInt64(rest.substr(0, rest.find('.')), &major);
    }

    if (major < 8)
    {
        *why = "this needs Proxmox VE 8 or newer, and pveversion doesn't say that it is";

        return std::nullopt;
    }

    return major == 8 ? "VM.Monitor" : "VM.GuestAgent.Audit VM.GuestAgent.FileWrite";
}

std::string ProxmoxBuildNet::make(const std::string& user, const std::string& pool)
{
    std::string why;
    const auto rights = guestRights(&why);

    if (!rights)
    {
        return why;
    }

    m_log("write " + scriptFile());

    if (!m_opt.dryRun && !Fs::writeFileAtomic(scriptFile(), script(), Fs::Access::Private, &why))
    {
        return "cannot write " + scriptFile() + ": " + why;
    }

    m_log("add " + m_opt.bridge + " (" + m_net->own + ", no physical port, out through " + m_opt.natOut + ") to " +
          m_opt.interfaces);

    PveChanges changes(m_exec, m_log, m_opt.dryRun);

    if (why = NewBridge(m_opt.bridge, m_opt.interfaces, m_opt.sysNet).add(stanza(), changes, m_opt.dryRun);
        !why.empty())
    {
        return why;
    }

    const Role guest
    {
        "UpdraftGuest",
        rights->c_str()
    };

    for (const auto& [role, path] :
         { std::pair{ kNet, "/sdn/zones/localnetwork/" + m_opt.bridge }, std::pair{ guest, "/pool/" + pool } })
    {
        if (why = changes.role(role); why.empty())
        {
            why = changes.allow(role, path, user);
        }

        if (!why.empty())
        {
            return why;
        }
    }

    return {};
}

std::optional<std::string> ProxmoxBuildNet::run(const std::string& config, std::string* why)
{
    const auto parsed = AgentConfig::fromJson(config, why);

    if (!parsed)
    {
        return std::nullopt;
    }

    const auto& server = parsed->vms.proxmox;
    const std::string user = server.token.substr(0, server.token.find('!'));

    if (server.token.empty() || server.pool.empty() || user.starts_with("root@"))
    {
        *why = "the agent has no user and pool of its own on this server yet: run proxmox-setup with --bridge first";

        return std::nullopt;
    }

    Json out = *Json::parse(config);
    Json vms = out["vms"];
    Json networks = vms["networks"];
    Json network = networks[m_opt.network];

    networks.set(m_opt.network, network.set("proxmox", m_opt.bridge));
    out.set("vms", vms.set("networks", networks));

    if (*why = check(); !why->empty() || !AgentConfig::fromJson(out.dump(), why))
    {
        return std::nullopt;
    }

    if (*why = make(user, server.pool); !why->empty())
    {
        return std::nullopt;
    }

    return out.dump(2) + "\n";
}

} // namespace updraft::agent
