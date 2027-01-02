#include "updraft/agent_work/ProxmoxSetup.h"

#include "Role.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/boot_net/Ipv4.h"
#include "updraft/vm_hosts/ProxmoxApi.h"
#include "updraft/vm_hosts/ProxmoxHost.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using base::Fs;
using base::Json;
using base::Text;
namespace fs = std::filesystem;

namespace
{

constexpr const char* kPlaceholder = "agent@pve!updraft=placeholder";
constexpr Role kVms
{
    "UpdraftVms",
    "VM.Allocate VM.Audit VM.Clone VM.Config.CPU VM.Config.Disk VM.Config.HWType VM.Config.Memory "
    "VM.Config.Network VM.Config.Options VM.PowerMgmt VM.Snapshot"
};

constexpr Role kStore
{
    "UpdraftStore",
    "Datastore.AllocateSpace"
};

constexpr Role kNet
{
    "UpdraftNet",
    "SDN.Use"
};

}

// A guest's end of a card, as Proxmox names them; anything else on a bridge leads out of this machine.
bool ProxmoxSetup::guestPort(const std::string& name)
{
    const auto starts = [&](const char* p)
    {
        return name.starts_with(p);
    };

    return starts("tap") || starts("veth") || starts("fwpr") || starts("fwln");
}

std::string ProxmoxSetup::failure(const std::string& what, const base::Process::Outcome& o)
{
    const std::string said = Text::trimmed(o.errorOutput.empty() ? o.output : o.errorOutput);

    return what + ": " +
           (!o.error.empty() ? o.error
            : said.empty()   ? "failed"
                             : Text::leftUtf16(Text::sanitizeUtf8(said), 300));
}

std::optional<std::string> ProxmoxSetup::small(const std::string& file)
{
    return Fs::readFile(file, 1 << 20);
}

bool ProxmoxSetup::isBridgeName(const std::string& s)
{
    return !s.empty() && s.size() <= 15 && !Text::contains(s, ":") && vm_hosts::ProxmoxHost::validNetwork(s);
}

// The IPv4 name servers this server uses, for the machines behind it.
Json ProxmoxSetup::nameServers(const std::string& file)
{
    Json out = Json::Array{};

    for (const std::string& line : Text::split(small(file).value_or(""), '\n'))
    {
        if (!line.starts_with("nameserver "))
        {
            continue;
        }

        const std::string at = Text::trimmed(line.substr(11));
        if (boot_net::Ipv4::parse(at) && !at.starts_with("127."))
        {
            out.push(at);
        }
    }

    return out;
}

std::optional<ProxmoxSetup::Subnet> ProxmoxSetup::subnetFrom(const std::string& address)
{
    const std::size_t slash = address.find('/');
    std::int64_t bits = 0;

    if (slash == std::string::npos || !Text::toInt64(address.substr(slash + 1), &bits) || bits < 16 || bits > 28)
    {
        return std::nullopt;
    }

    const auto own = boot_net::Ipv4::parse(address.substr(0, slash));

    if (!own)
    {
        return std::nullopt;
    }

    const std::uint32_t otherOwn = *own;
    const std::uint32_t mask = ~std::uint32_t(0) << (32 - bits);
    const std::uint32_t net = otherOwn & mask;
    const std::uint32_t last = net | ~mask;

    const bool isPrivate = (otherOwn >> 24) == 10 || (otherOwn >> 20) == 0xac1 || (otherOwn >> 16) == 0xc0a8;
    if (!isPrivate || otherOwn == net || otherOwn == last)
    {
        return std::nullopt;
    }

    // The upper half for DHCP, or the lower one when this server's own address is up there.
    const std::uint32_t half = net + (last - net) / 2 + 1;
    const bool upper = otherOwn < half;
    return Subnet
    {
        otherOwn,
        mask,
        boot_net::Ipv4::text(otherOwn),
        boot_net::Ipv4::text(net) + "/" + std::to_string(bits),
        boot_net::Ipv4::text(mask),
        boot_net::Ipv4::text(upper ? half : net + 1),
        boot_net::Ipv4::text(upper ? last - 1 : half - 1)
    };
}

// As Proxmox's own documentation writes a bridge behind NAT.
std::string ProxmoxSetup::stanza(const std::string& bridge, const Subnet& net, const std::string& natOut)
{
    std::string out = "\nauto " + bridge + "\niface " + bridge + " inet static\n\taddress " + net.own +
                      net.text.substr(net.text.find('/')) + "\n\tbridge-ports none\n\tbridge-stp off\n\tbridge-fd 0\n";

    if (natOut.empty())
    {
        return out;
    }

    const std::string rule = " POSTROUTING -s '" + net.text + "' -o " + natOut + " -j MASQUERADE\n";

    return out + "\tpost-up   echo 1 > /proc/sys/net/ipv4/ip_forward\n\tpost-up   iptables -t nat -A" + rule +
           "\tpost-down iptables -t nat -D" + rule;
}

std::optional<std::string> ProxmoxSetup::run(const std::string& config, std::string* why)
{
    const auto parsed = Json::parse(config, why);

    if (!parsed || !parsed->isObject())
    {
        *why = "the agent's config is not a JSON object";

        return std::nullopt;
    }

    m_config = *parsed;

    for (const auto check :
    {
        &ProxmoxSetup::checkOptions, &ProxmoxSetup::checkServer, &ProxmoxSetup::checkBridge,
        &ProxmoxSetup::checkNetboot, &ProxmoxSetup::checkToken
    })
    {
        if (*why = (this->*check)(); !why->empty())
        {
            return std::nullopt;
        }
    }

    // The agent itself says whether it would take the result, before this server is changed for it.
    if (!AgentConfig::fromJson(merged(m_token.empty() ? kPlaceholder : m_token).dump(), why))
    {
        return std::nullopt;
    }

    for (const auto step : { &ProxmoxSetup::makeBridge, &ProxmoxSetup::copyLoaders, &ProxmoxSetup::makeRights })
    {
        if (*why = (this->*step)(); !why->empty())
        {
            return std::nullopt;
        }
    }

    std::string token = m_token;

    if (token.empty())
    {
        if (*why = makeToken(&token); !why->empty())
        {
            return std::nullopt;
        }
    }

    return merged(token).dump(2) + "\n";
}

std::string ProxmoxSetup::checkOptions()
{
    if (!isBridgeName(m_opt.bridge))
    {
        return "--bridge must name a bridge, such as vmbr1";
    }

    if (!vm_hosts::ProxmoxApi::validId(m_opt.storage) || !vm_hosts::ProxmoxApi::validId(m_opt.pool))
    {
        return "--storage and --pool must be names as Proxmox has them";
    }

    if (!m_opt.address.empty() && !(m_net = subnetFrom(m_opt.address)))
    {
        return "--address must be this server's private address on the new bridge, with a /16 to /28, such as 10.20.0.1/24";
    }

    if (!m_opt.natOut.empty() && (m_opt.address.empty() || !isBridgeName(m_opt.natOut) || m_opt.natOut == m_opt.bridge))
    {
        return "--nat names the bridge a new one (--address) reaches out through, such as vmbr0";
    }

    if (m_opt.netboot && m_opt.address.empty())
    {
        return "--netboot needs the bridge's address too (--address)";
    }

    if (m_opt.netboot && m_config["scope"].isString() && m_config["scope"].asString() != "system")
    {
        return "--netboot needs a system agent (\"scope\": \"system\")";
    }

    return {};
}

std::string ProxmoxSetup::checkServer()
{
    std::error_code ec;

    m_node = Fs::utf8(fs::read_symlink(Fs::path(m_opt.pveDir + "/local"), ec).filename());

    if (ec || !vm_hosts::ProxmoxApi::validId(m_node))
    {
        return "this is not a Proxmox VE server (no " + m_opt.pveDir + "/local)";
    }

    const bool ownCertificate = Fs::existsAny(m_opt.pveDir + "/local/pveproxy-ssl.pem");

    if (ownCertificate && m_opt.url.empty())
    {
        return "this server has a certificate of its own: give the address it is for, --url https://NAME:8006";
    }

    m_url = m_opt.url.empty() ? "https://localhost:8006" : m_opt.url;
    m_caFile = ownCertificate ? "" : m_opt.pveDir + "/pve-root-ca.pem";

    const auto storage = m_exec("pvesm", { "status", "--storage", m_opt.storage, "--content", "images" });

    if (!storage.ok())
    {
        return failure("storage " + m_opt.storage, storage);
    }

    return Text::contains(storage.output, m_opt.storage) ? "" : "storage " + m_opt.storage + " does not take VM disks";
}

std::string ProxmoxSetup::checkBridge()
{
    const std::string at = m_opt.sysNet + "/" + m_opt.bridge;

    if (!Fs::existsAny(at))
    {
        return m_opt.address.empty() ? "there is no bridge " + m_opt.bridge + "; --address makes one"
                                     : checkNewBridge();
    }

    if (!Fs::existsAny(at + "/bridge"))
    {
        return m_opt.bridge + " is not a bridge";
    }

    if (!m_net)
    {
        return {};
    }

    const auto shown = m_exec("ip", { "-o", "-4", "addr", "show", "dev", m_opt.bridge });

    if (!shown.ok())
    {
        return failure("ip", shown);
    }

    const std::string want = " " + m_net->own + m_net->text.substr(m_net->text.find('/')) + " ";

    if (!m_opt.natOut.empty() && !Text::contains(small(m_opt.interfaces).value_or(""),
                                                 "-s '" + m_net->text + "' -o " + m_opt.natOut + " -j MASQUERADE"))
    {
        return m_opt.bridge + " is there already without NAT; --nat only sets up a bridge this command makes";
    }

    if (!Text::contains(shown.output, want))
    {
        return m_opt.bridge + " is there already and does not have the address " + m_opt.address;
    }

    return {};
}

// Nothing here may take an address range or a pending change away from the owner.
std::string ProxmoxSetup::checkNewBridge()
{
    if (Fs::existsAny(m_opt.interfaces + ".new"))
    {
        return "network changes made in Proxmox's page wait to be applied: apply or drop them first";
    }

    const auto text = small(m_opt.interfaces);

    if (!text)
    {
        return "cannot read " + m_opt.interfaces;
    }

    if (Text::contains(*text, "iface " + m_opt.bridge + " "))
    {
        return m_opt.bridge + " is in " + m_opt.interfaces + " but not up: bring it up first (ifup " + m_opt.bridge +
               ")";
    }

    if (!m_opt.natOut.empty() && !Fs::existsAny(m_opt.sysNet + "/" + m_opt.natOut))
    {
        return "there is no bridge " + m_opt.natOut;
    }

    const auto routes = m_exec("ip", { "-o", "-4", "route", "show", "table", "main" });

    if (!routes.ok())
    {
        return failure("ip", routes);
    }

    for (const std::string& line : Text::split(routes.output, '\n'))
    {
        const std::string to = line.substr(0, line.find(' '));
        const std::size_t slash = to.find('/');
        const auto net = boot_net::Ipv4::parse(to.substr(0, slash));
        std::int64_t bits = 32;

        if (!net || (slash != std::string::npos && !Text::toInt64(to.substr(slash + 1), &bits)) || bits < 1 ||
            bits > 32)
        {
            continue;
        }

        const std::uint32_t common = m_net->mask & (~std::uint32_t(0) << (32 - bits));
        if ((*net & common) == (m_net->address & common))
        {
            return m_net->text + " is in use here already (" + to + ")";
        }
    }

    return {};
}

std::string ProxmoxSetup::wayOut() const
{
    std::error_code ec;
    for (const auto& port : fs::directory_iterator(Fs::path(m_opt.sysNet + "/" + m_opt.bridge + "/brif"), ec))
    {
        if (std::string name = Fs::utf8(port.path().filename()); !guestPort(name))
        {
            return name;
        }
    }

    return {};
}

// The boot server answers DHCP: never on a bridge with a way out of this machine.
std::string ProxmoxSetup::checkNetboot()
{
    if (!m_opt.netboot)
    {
        return {};
    }

    if (const std::string port = wayOut(); !port.empty())
    {
        return m_opt.bridge + " has the port " + port +
               ": a boot server answers DHCP, so it needs a bridge without one";
    }

    const Json& old = m_config["netboot"];
    if (old.isObject() && old["interface"].asString() != m_opt.bridge)
    {
        return "the config has a boot server on " + old["interface"].asString() + " already";
    }

    if (!Fs::existsAny(m_opt.dnsmasq))
    {
        return "--netboot needs dnsmasq and iPXE: apt install --no-install-recommends dnsmasq-base ipxe";
    }

    const std::string state = m_config["state_dir"].isString() ? m_config["state_dir"].asString() : "/var/lib/updraft";

    m_downloads =
        m_config["downloads"]["dir"].isString() ? m_config["downloads"]["dir"].asString() : state + "/downloads";
    findLoaders();
    return m_loaders.empty() ? "--netboot needs dnsmasq and iPXE: apt install --no-install-recommends dnsmasq-base ipxe"
                             : "";
}

// The first of each kind that is there.
void ProxmoxSetup::findLoaders()
{
    struct Known
    {
        const char* key;
        const char* file;
        const char* name;
    };

    for (const Known& known :
         {
             Known
             {
                 "bios",
                 "undionly.kpxe",
                 "undionly.kpxe"
             },
             Known
             {
                 "efi",
                 "ipxe-amd64.efi",
                 "ipxe-amd64.efi"
             },
             Known
             {
                 "efi",
                 "ipxe.efi",
                 "ipxe-amd64.efi"
             },
             Known
             {
                 "arm64",
                 "ipxe-arm64.efi",
                 "ipxe-arm64.efi"
             }
         })
    {
        const std::string from = m_opt.loaders + "/" + known.file;

        const auto hasKey = [&](const Loader& loader)
        {
            return loader.key == known.key;
        };

        const bool have = std::ranges::any_of(m_loaders, hasKey);
        const auto digest = have ? std::nullopt : base::Sha256::file(from);
        if (digest)
        {
            m_loaders.push_back({ known.key, from, known.name, base::Crypto::toHex(*digest) });
        }
    }
}

// A token is shown once, when it is made. One the config does not hold may be another agent's.
std::string ProxmoxSetup::checkToken()
{
    const std::string id = std::string(kUser) + "!" + kTokenName;

    const std::string held = m_config["vms"]["proxmox"]["token"].asString();
    if (held.starts_with(id + "=") && vm_hosts::ProxmoxApi::validToken(held))
    {
        m_token = held;
    }

    std::string why;
    const bool user = lists({ "user", "list" }, "userid", kUser, &why);
    const bool there = why.empty() && user && lists({ "user", "token", "list", kUser }, "tokenid", kTokenName, &why);

    if (!why.empty())
    {
        return why;
    }

    if (!there || m_opt.newToken)
    {
        m_token.clear();
    }

    if (there && m_token.empty() && !m_opt.newToken)
    {
        return "the token " + id +
               " is there, but not in this config: --new-token replaces it, which locks out whoever has the old one";
    }

    return {};
}

bool ProxmoxSetup::lists(const std::vector<std::string>& args, const char* key, const std::string& value,
                         std::string* why) const
{
    std::vector<std::string> all = args;

    all.insert(all.end(), { "--output-format", "json" });

    const auto result = m_exec("pveum", all);
    const auto list = result.ok() ? Json::parse(result.output) : std::nullopt;

    if (!list || !list->isArray())
    {
        *why = failure("pveum " + args[0] + " list", result);

        return false;
    }

    const auto matches = [&](const Json& e)
    {
        return e[key].asString() == value;
    };

    return std::any_of(list->array().begin(), list->array().end(), matches);
}

std::string ProxmoxSetup::change(const std::string& program, const std::vector<std::string>& args, std::string* output)
{
    m_log(program + " " + Text::join(args, " "));

    if (m_opt.dryRun)
    {
        return {};
    }

    const auto result = m_exec(program, args);

    if (output)
    {
        *output = result.output;
    }

    return result.ok() ? "" : failure(program + " " + args[0], result);
}

// Only this bridge is brought up; the file is put back when that fails.
std::string ProxmoxSetup::makeBridge()
{
    if (Fs::existsAny(m_opt.sysNet + "/" + m_opt.bridge))
    {
        return {};
    }

    const auto text = small(m_opt.interfaces);

    if (!text)
    {
        return "cannot read " + m_opt.interfaces;
    }

    m_log("add " + m_opt.bridge + " (" + m_net->own + ", no physical port" +
          (m_opt.natOut.empty() ? "" : ", NAT out through " + m_opt.natOut) + ") to " + m_opt.interfaces);

    std::string why;

    if (!m_opt.dryRun &&
        (!Fs::writeFileAtomic(m_opt.interfaces + ".before-updraft", *text, Fs::Access::KeepOrShared, &why) ||
         !Fs::writeFileAtomic(m_opt.interfaces, *text + stanza(m_opt.bridge, *m_net, m_opt.natOut),
                              Fs::Access::KeepOrShared, &why)))
    {
        return "cannot write " + m_opt.interfaces + ": " + why;
    }

    why = change("ifup", { m_opt.bridge });

    if (!why.empty())
    {
        Fs::writeFileAtomic(m_opt.interfaces, *text, Fs::Access::KeepOrShared);
    }

    return why;
}

std::string ProxmoxSetup::copyLoaders()
{
    for (const Loader& l : m_loaders)
    {
        m_log("copy " + l.from + " to " + m_downloads);

        if (m_opt.dryRun)
        {
            continue;
        }

        std::string why;
        const auto bytes = Fs::readFile(l.from, 16 * 1024 * 1024);
        if (!bytes || !Fs::makeDirs(m_downloads, &why) ||
            !Fs::writeFileAtomic(m_downloads + "/" + l.name, *bytes, &why))
        {
            return "cannot copy " + l.from + ": " + why;
        }
    }

    return {};
}

std::string ProxmoxSetup::makeRights()
{
    std::string why;

    if (!lists({ "pool", "list" }, "poolid", m_opt.pool, &why) && why.empty())
    {
        why = change("pveum", { "pool", "add", m_opt.pool });
    }

    if (why.empty() && !lists({ "user", "list" }, "userid", kUser, &why) && why.empty())
    {
        why = change("pveum", { "user", "add", kUser, "--comment", "Updraft agent" });
    }

    for (const auto& [role, path] :
         {
             std::pair{ kVms, "/pool/" + m_opt.pool },
             std::pair{ kStore, "/storage/" + m_opt.storage },
             std::pair{ kNet, "/sdn/zones/localnetwork/" + m_opt.bridge }
         })
    {
        if (!why.empty())
        {
            return why;
        }

        const bool have = lists({ "role", "list" }, "roleid", role.name, &why);
        if (why.empty())
        {
            why = change("pveum", { "role", have ? "modify" : "add", role.name, "--privs", role.rights });
        }

        if (why.empty())
        {
            why = change("pveum", { "acl", "modify", path, "--users", kUser, "--roles", role.name });
        }
    }

    return why;
}

std::string ProxmoxSetup::makeToken(std::string* token)
{
    std::string why;
    std::string out;

    if (m_opt.newToken && lists({ "user", "list" }, "userid", kUser, &why) &&
        lists({ "user", "token", "list", kUser }, "tokenid", kTokenName, &why))
    {
        why = change("pveum", { "user", "token", "remove", kUser, kTokenName });
    }

    if (why.empty())
    {
        why = change("pveum",
                     { "user", "token", "add", kUser, kTokenName, "--privsep", "0", "--output-format", "json" }, &out);
    }

    if (!why.empty())
    {
        return why;
    }

    *token = kPlaceholder;

    if (m_opt.dryRun)
    {
        return {};
    }

    const auto made = Json::parse(out);
    *token = made ? (*made)["full-tokenid"].asString() + "=" + (*made)["value"].asString() : "";

    return vm_hosts::ProxmoxApi::validToken(*token)
               ? ""
               : "Proxmox made a token but did not show it as expected; run this again with --new-token";
}

Json ProxmoxSetup::merged(const std::string& token) const
{
    Json out = m_config;
    Json vms = m_config["vms"];
    Json server;

    server.set("url", m_url)
        .set("node", m_node)
        .set("storage", m_opt.storage)
        .set("pool", m_opt.pool)
        .set("token", token);

    if (!m_caFile.empty())
    {
        server.set("ca_file", m_caFile);
    }

    Json on = vms["hypervisors"].isArray() ? vms["hypervisors"] : Json(Json::Array{});

    const auto hasAsString = [](const Json& h)
    {
        return h.asString() == "proxmox";
    };

    if (std::none_of(on.array().begin(), on.array().end(), hasAsString))
    {
        on.push("proxmox");
    }

    Json networks = vms["networks"];
    Json network = networks[m_opt.network];

    networks.set(m_opt.network, network.set("proxmox", m_opt.bridge));
    out.set("vms", vms.set("enabled", true).set("hypervisors", on).set("networks", networks).set("proxmox", server));

    if (!m_opt.netboot)
    {
        return out;
    }

    Json downloads = m_config["downloads"];

    if (!downloads.isObject())
    {
        downloads.set("hosts", Json::Array{ "deb.debian.org" });
    }

    return out.set("downloads", downloads.set("enabled", true)).set("netboot", netbootPart());
}

Json ProxmoxSetup::netbootPart() const
{
    Json netboot = m_config["netboot"];
    Json ipxe = netboot["ipxe"];

    for (const Loader& l : m_loaders)
    {
        ipxe.set(l.key, Json().set("name", l.name).set("sha256", l.sha256));
    }

    netboot.set("enabled", true)
        .set("interface", m_opt.bridge)
        .set("address", m_net->own)
        .set("netmask", m_net->netmask)
        .set("ipxe", ipxe);

    if (!netboot.contains("dhcp_range"))
    {
        netboot.set("dhcp_range", Json::Array{ m_net->first, m_net->last });
    }

    if (const Json dns = nameServers(m_opt.resolvConf);
        !netboot.contains("dns") && !m_opt.natOut.empty() && dns.size() > 0)
    {
        netboot.set("dns", dns);
    }

    return netboot;
}

} // namespace updraft::agent
