#include "updraft/agent/NetbootConfig.h"
#include "updraft/certs/Certificate.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet/Command.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <filesystem>

#ifndef _WIN32
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#endif

namespace updraft::agent {

using base::Json;
namespace fs = std::filesystem;

namespace {

bool reject(std::string *why, const std::string &msg) { if (why) *why = msg; return false; }

std::string str(const Json &v, const std::string &def = {}) { return v.isString() ? v.asString() : def; }

// The reader of the "netboot" object, one part per step.
class NetbootReader {
public:
    NetbootReader(const Json &o, NetbootConfig *c, std::string *why) : m_o(o), m_c(c), m_why(why) {}

    bool read()
    {
        using Step = bool (NetbootReader::*)();
        static const Step steps[] = {&NetbootReader::network, &NetbootReader::range, &NetbootReader::services,
                                                          &NetbootReader::ipxe, &NetbootReader::agent, &NetbootReader::windows};
        return std::all_of(std::begin(steps), std::end(steps), [this](auto step) { return (this->*step)(); });
    }

private:
    bool network()
    {
        m_c->interfaceName = str(m_o["interface"]);
        const auto ok = [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '_' || ch == '-'; };
        const std::string &i = m_c->interfaceName;
        if (i.empty() || i.size() > 15 || !std::all_of(i.begin(), i.end(), ok)) return reject(m_why, "netboot.interface must name the lab network's interface");
        m_c->address = str(m_o["address"]);
        m_c->netmask = str(m_o["netmask"], m_c->netmask);
        const auto mask = Ipv4::parse(m_c->netmask);
        if (!mask || !Ipv4::isNetmask(*mask) || *mask == 0) return reject(m_why, "netboot.netmask must be a netmask such as 255.255.255.0");
        if (!Ipv4::parse(m_c->address)) return reject(m_why, "netboot.address must be this host's IPv4 address on the lab network");
        m_c->serveAs = str(m_o["serve_as"], m_c->address);
        if (!Ipv4::parse(m_c->serveAs)) return reject(m_why, "netboot.serve_as must be an IPv4 address");
        const std::string dhcp = str(m_o["dhcp"], "dnsmasq");
        if (dhcp != "dnsmasq" && dhcp != "proxy" && dhcp != "none") return reject(m_why, "netboot.dhcp must be dnsmasq, proxy or none");
        m_c->dhcp = dhcp == "none" ? NetbootConfig::Dhcp::None : dhcp == "proxy" ? NetbootConfig::Dhcp::Proxy : NetbootConfig::Dhcp::Dnsmasq;
        return true;
    }

    bool range()
    {
        if (m_c->dhcp != NetbootConfig::Dhcp::Dnsmasq) return true;
        const Json &r = m_o["dhcp_range"];
        if (!r.isArray() || r.size() != 2) return reject(m_why, "netboot.dhcp_range must be [first, last]");
        m_c->rangeFirst = str(r.array()[0]);
        m_c->rangeLast = str(r.array()[1]);
        m_c->router = str(m_o["router"], m_c->address);
        for (const Json &d : m_o["dns"].isArray() ? m_o["dns"].array() : Json::Array{}) m_c->dns.push_back(str(d));
        if (m_c->dns.empty()) m_c->dns.push_back(m_c->router);
        const std::uint32_t mask = *Ipv4::parse(m_c->netmask), self = *Ipv4::parse(m_c->address);
        const auto first = Ipv4::parse(m_c->rangeFirst), last = Ipv4::parse(m_c->rangeLast), router = Ipv4::parse(m_c->router);
        const auto inSubnet = [&](std::optional<std::uint32_t> a) { return a && (*a & mask) == (self & mask); };
        if (!inSubnet(first) || !inSubnet(last) || *first > *last) return reject(m_why, "netboot.dhcp_range must be two addresses in netboot.address's subnet, in order");
        if (self >= *first && self <= *last) return reject(m_why, "netboot.dhcp_range must not include netboot.address");
        if (!inSubnet(router)) return reject(m_why, "netboot.router must be in netboot.address's subnet");
        if (!std::all_of(m_c->dns.begin(), m_c->dns.end(), [](const std::string &d) { return Ipv4::parse(d).has_value(); }))
            return reject(m_why, "netboot.dns must list IPv4 addresses");
        return true;
    }

    bool services()
    {
        m_c->leaseMinutes = m_o["lease_minutes"].isNumber() ? int(m_o["lease_minutes"].integer().value_or(0)) : m_c->leaseMinutes;
        m_c->httpPort = m_o["http_port"].isNumber() ? int(m_o["http_port"].integer().value_or(0)) : m_c->httpPort;
        m_c->dnsmasq = str(m_o["dnsmasq"]);
        m_c->reportClients = m_o["report_clients"].isBool() && m_o["report_clients"].asBool();
        if (m_c->leaseMinutes < 2 || m_c->leaseMinutes > 24 * 60) return reject(m_why, "netboot.lease_minutes must be 2 to 1440");
        if (m_c->httpPort < 1 || m_c->httpPort > 65535) return reject(m_why, "netboot.http_port must be a port number");
        if (!m_c->dnsmasq.empty() && !base::Fs::isAbsolute(m_c->dnsmasq)) return reject(m_why, "netboot.dnsmasq must be an absolute path");
        return true;
    }

    bool ipxe()
    {
        const Json &x = m_o["ipxe"];
        if (!file(x["bios"], &m_c->ipxeBios) || !file(x["efi"], &m_c->ipxeEfi) || !file(x["arm64"], &m_c->ipxeArm64))
            return reject(m_why, "netboot.ipxe.bios, .efi and .arm64 must be {name, sha256} of files in the downloads folder");
        const bool pinned = !m_c->ipxeBios.empty() || !m_c->ipxeEfi.empty() || !m_c->ipxeArm64.empty();
        if (m_c->runsDnsmasq() && !pinned)
            return reject(m_why, "netboot.ipxe must pin bios (undionly.kpxe), efi and/or arm64 (ipxe.efi) for dnsmasq to hand out");
        return true;
    }

    bool agent()
    {
        const Json &a = m_o["agent_config"];
        if (a.isNull()) return true;
        if (!a.isObject() || !certs::Certificate::parseRootText(a["root_certificate"].asString(), nullptr))
            return reject(m_why, "netboot.agent_config must be an agent config object with its root_certificate");
        m_c->agentConfig = a;
        return true;
    }

    bool windows()
    {
        const Json &w = m_o["windows"];
        if (w.isNull()) return true;
        WindowsSource &s = m_c->windows;
        if (!w.isObject() || !file(w["wimboot_arm64"], &s.wimbootArm64) || !file(w["wimboot_amd64"], &s.wimbootAmd64))
            return reject(m_why, "netboot.windows.wimboot_arm64 and .wimboot_amd64 must be {name, sha256} of files in the downloads folder");
        if (s.wimbootArm64.empty() && s.wimbootAmd64.empty()) return reject(m_why, "netboot.windows must pin wimboot_arm64 and/or wimboot_amd64");
        s.share = str(w["share"]);
        s.shareUser = str(w["share_user"]);
        s.sharePassword = str(w["share_password"]);
        s.sharePort = w["share_port"].isNumber() ? int(w["share_port"].integer().value_or(-1)) : 0;
        if (!WindowsSource::validShare(s.share)) return reject(m_why, "netboot.windows.share must be \\\\host\\name");
        if (s.sharePort < 0 || s.sharePort > 65535) return reject(m_why, "netboot.windows.share_port must be a port number");
        if (s.shareUser.empty() || s.sharePassword.empty() || !WindowsSource::cmdSafe(s.shareUser) || !WindowsSource::cmdSafe(s.sharePassword))
            return reject(m_why, "netboot.windows.share_user and .share_password must be set, without spaces, quotes or any of % ^ & | < > !");
        return true;
    }

    static bool file(const Json &f, fleet::FileRef *out)
    {
        if (f.isNull()) return true;
        if (!f.isObject()) return false;
        *out = {str(f["name"]), str(f["sha256"])};
        const auto hex = [](char ch) { return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'); };
        return fleet::Fetch::validName(out->name) && out->sha256.size() == 64 && std::all_of(out->sha256.begin(), out->sha256.end(), hex);
    }

    const Json &m_o;
    NetbootConfig *m_c;
    std::string *m_why;
};

} // namespace

bool WindowsSource::cmdSafe(std::string_view text)
{
    constexpr std::string_view banned = "\"'%^&|<>!` ";
    return !text.empty() && text.size() <= 128 &&
           std::all_of(text.begin(), text.end(), [&](char c) { return c > 0x20 && c < 0x7f && banned.find(c) == std::string_view::npos; });
}

// \\host\name: a host name or IPv4 address, then one share name.
bool WindowsSource::validShare(std::string_view unc)
{
    if (!unc.starts_with("\\\\")) return false;
    unc.remove_prefix(2);
    const std::size_t slash = unc.find('\\');
    if (slash == std::string_view::npos || slash == 0) return false;
    const std::string_view host = unc.substr(0, slash), name = unc.substr(slash + 1);
    const auto hostChar = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '.'; };
    const auto nameChar = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.' || c == '$'; };
    return host.size() <= 253 && std::all_of(host.begin(), host.end(), hostChar) && !name.empty() && name.size() <= 80 &&
           std::all_of(name.begin(), name.end(), nameChar);
}

std::optional<std::uint32_t> Ipv4::parse(std::string_view dotted)
{
    std::uint32_t out = 0;
    for (int part = 0; part < 4; ++part) {
        const std::size_t end = part < 3 ? dotted.find('.') : dotted.size();
        if (end == std::string_view::npos || end == 0 || end > 3) return std::nullopt;
        const std::string_view digits = dotted.substr(0, end);
        unsigned value = 0;
        const auto r = std::from_chars(digits.data(), digits.data() + digits.size(), value);
        if (r.ptr != digits.data() + digits.size() || value > 255 || (digits.size() > 1 && digits[0] == '0')) return std::nullopt;
        out = (out << 8) | value;
        dotted.remove_prefix(part < 3 ? end + 1 : end);
    }
    return out;
}

std::string Ipv4::text(std::uint32_t a)
{
    return std::to_string(a >> 24) + '.' + std::to_string((a >> 16) & 255) + '.' + std::to_string((a >> 8) & 255) + '.' + std::to_string(a & 255);
}

bool Ipv4::isNetmask(std::uint32_t mask) { return (~mask & (~mask + 1)) == 0; }

bool Ipv4::onInterface(const std::string &interfaceName, const std::string &address)
{
#ifdef _WIN32
    (void)interfaceName;
    (void)address;
    return false;
#else
    const auto want = parse(address);
    ifaddrs *list = nullptr;
    if (!want || getifaddrs(&list) != 0) return false;
    bool found = false;
    for (const ifaddrs *i = list; i && !found; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || interfaceName != i->ifa_name) continue;
        found = ntohl(reinterpret_cast<const sockaddr_in *>(i->ifa_addr)->sin_addr.s_addr) == *want;
    }
    freeifaddrs(list);
    return found;
#endif
}

bool NetbootConfig::read(const Json &o, const std::string &stateDir, NetbootConfig *out, std::string *why)
{
    NetbootConfig c;
    c.workDir = str(o["work_dir"], stateDir + "-netboot");
    c.enabled = o["enabled"].isBool() && o["enabled"].asBool();
    if (!o.isObject()) return reject(why, "netboot must be an object");
    if (!c.enabled) {   // nothing else matters while it is off, but nothing else is taken either
        *out = c;
        return true;
    }
    if (!base::Fs::isAbsolute(c.workDir) || c.workDir == stateDir) return reject(why, "netboot.work_dir must be an absolute path outside state_dir");
    if (!NetbootReader(o, &c, why).read()) return false;
    *out = c;
    return true;
}

} // namespace updraft::agent
