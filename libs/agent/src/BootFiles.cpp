#include "updraft/agent/BootFiles.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::agent {

using base::Json;
using fleet::BootProfile;

namespace {

struct StepName { NetbootPlan::Step s; const char *name; };
const StepName kSteps[] = {{NetbootPlan::Step::Waiting, "waiting"}, {NetbootPlan::Step::Booted, "booted"},
                           {NetbootPlan::Step::Config, "config"}, {NetbootPlan::Step::Done, "done"},
                           {NetbootPlan::Step::TimedOut, "timeout"}};

std::optional<NetbootPlan::Step> stepFromName(std::string_view name)
{
    for (const auto &e : kSteps)
        if (name == e.name) return e.s;
    return std::nullopt;
}

bool validToken(std::string_view t)
{
    return t.size() == 32 && std::all_of(t.begin(), t.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// The answer file names of each installer kind.
struct KindFiles { BootProfile::Kind kind; const char *config; const char *extra; };
const KindFiles kFiles[] = {{BootProfile::Kind::Ubuntu, "user-data", "meta-data"}, {BootProfile::Kind::Debian, "preseed.cfg", nullptr},
                            {BootProfile::Kind::Rhel, "ks.cfg", nullptr}};

const KindFiles &filesOf(BootProfile::Kind k)
{
    return *std::find_if(std::begin(kFiles), std::end(kFiles), [k](const KindFiles &f) { return f.kind == k; });
}

} // namespace

NetbootPlan NetbootPlan::make(const std::string &commandId, base::TimePoint expires, const fleet::Netboot &netboot)
{
    NetbootPlan p;
    p.commandId = commandId;
    p.expires = expires;
    p.netboot = netboot;
    for (std::size_t i = 0; i < netboot.profiles.size(); ++i) {
        p.tokens.push_back(base::Crypto::toHex(base::Crypto::randomBytes(16)));
        p.steps.push_back(Step::Waiting);
    }
    return p;
}

int NetbootPlan::indexOfMac(std::string_view mac) const
{
    for (std::size_t i = 0; i < netboot.profiles.size(); ++i)
        if (netboot.profiles[i].mac == mac) return int(i);
    return -1;
}

int NetbootPlan::indexOfToken(std::string_view token) const
{
    if (!validToken(token)) return -1;
    for (std::size_t i = 0; i < tokens.size(); ++i)
        if (tokens[i] == token) return int(i);
    return -1;
}

bool NetbootPlan::installs(int index, base::TimePoint now) const
{
    if (index < 0 || std::size_t(index) >= steps.size() || !verified || now >= expires) return false;
    return steps[std::size_t(index)] != Step::Done && steps[std::size_t(index)] != Step::TimedOut;
}

bool NetbootPlan::finished() const
{
    return std::all_of(steps.begin(), steps.end(), [](Step s) { return s == Step::Done; });
}

std::vector<std::string> NetbootPlan::unfinished() const
{
    std::vector<std::string> out;
    for (std::size_t i = 0; i < steps.size(); ++i)
        if (steps[i] != Step::Done) out.push_back(netboot.profiles[i].hostname);
    return out;
}

std::string NetbootPlan::stepName(Step s)
{
    for (const auto &e : kSteps)
        if (e.s == s) return e.name;
    return {};
}

Json NetbootPlan::toJson() const
{
    Json steps_ = Json::Array{}, tokens_ = Json::Array{};
    for (const Step s : steps) steps_.push(stepName(s));
    for (const std::string &t : tokens) tokens_.push(t);
    Json o;
    return o.set("command", commandId).set("expires", base::Time::toIso(expires)).set("profiles", fleet::Netboot::toJson(netboot))
        .set("tokens", std::move(tokens_)).set("steps", std::move(steps_)).set("seq", seq);
}

// The plan as saved by this agent; anything that does not read back is dropped rather than half-used.
std::optional<NetbootPlan> NetbootPlan::fromJson(const Json &o)
{
    NetbootPlan p;
    const auto expires = base::Time::parseIso(o["expires"].asString());
    if (!o.isObject() || !expires || !fleet::Netboot::read(o["profiles"], &p.netboot, nullptr)) return std::nullopt;
    p.commandId = o["command"].asString();
    p.expires = *expires;
    p.seq = o["seq"].integer().value_or(0);
    const Json &tokens = o["tokens"], &steps = o["steps"];
    const std::size_t n = p.netboot.profiles.size();
    if (p.commandId.empty() || !tokens.isArray() || !steps.isArray() || tokens.size() != n || steps.size() != n) return std::nullopt;
    for (std::size_t i = 0; i < n; ++i) {
        const auto step = stepFromName(steps.array()[i].asString());
        const std::string token = tokens.array()[i].asString();
        if (!step || !validToken(token)) return std::nullopt;
        p.tokens.push_back(token);
        p.steps.push_back(*step);
    }
    return p;
}

std::string BootFiles::dnsmasqConfig(const NetbootConfig &c, const Paths &p)
{
    std::string dns;
    for (const std::string &d : c.dns) dns += (dns.empty() ? "" : ",") + d;
    const std::string boot = baseUrl(c) + "/boot.ipxe";
    std::string out = "# written by updraftd for the boot server role; changes here are replaced\n";
    out += "port=0\n";   // no DNS service
    out += "interface=" + c.interfaceName + "\nbind-interfaces\n";
    out += "dhcp-range=" + c.rangeFirst + ',' + c.rangeLast + ',' + c.netmask + ',' + std::to_string(c.leaseMinutes) + "m\n";
    out += "dhcp-option=option:router," + c.router + "\ndhcp-option=option:dns-server," + dns + "\n";
    out += "dhcp-authoritative\n";
    out += "dhcp-leasefile=" + p.leaseFile + "\npid-file=" + p.pidFile + "\n";
    out += "dhcp-hostsfile=" + p.hostsFile + "\n";
    out += "enable-tftp\ntftp-root=" + p.tftpRoot + "\n";
    out += "dhcp-match=set:efi64,option:client-arch,7\ndhcp-match=set:efi64,option:client-arch,9\n";
    out += "dhcp-userclass=set:ipxe,iPXE\n";
    if (!c.ipxeBios.empty()) out += "dhcp-boot=tag:!ipxe,tag:!efi64,undionly.kpxe\n";
    if (!c.ipxeEfi.empty()) out += "dhcp-boot=tag:!ipxe,tag:efi64,ipxe.efi\n";
    out += "dhcp-boot=tag:ipxe," + boot + "\n";
    out += "log-facility=-\n";
    return out;
}

std::string BootFiles::hostsFile(const fleet::Netboot &n)
{
    std::string out;
    for (const BootProfile &p : n.profiles) out += p.mac + ',' + p.hostname + '\n';
    return out;
}

std::string BootFiles::baseUrl(const NetbootConfig &c) { return "http://" + c.serveAs + ':' + std::to_string(c.httpPort); }

std::string BootFiles::chainScript(const NetbootConfig &c)
{
    return "#!ipxe\nchain " + baseUrl(c) + "/boot/${netX/mac:hexhyp}.ipxe\n";
}

std::string BootFiles::localBootScript()
{
    return "#!ipxe\necho Updraft: nothing to install here; booting the local disk\n"
           "iseq ${platform} efi && exit ||\nsanboot --no-describe --drive 0x80\n";
}

std::string BootFiles::bootScript(const NetbootConfig &c, const NetbootPlan *plan, std::string_view mac, base::TimePoint now)
{
    const int i = plan ? plan->indexOfMac(mac) : -1;
    if (!plan || !plan->installs(i, now)) return localBootScript();
    const BootProfile &p = plan->netboot.profiles[std::size_t(i)];
    const std::string base = baseUrl(c);
    return "#!ipxe\necho Updraft: installing " + p.hostname + " (" + fleet::Netboot::kindName(p.kind) + ")\n" +
           "kernel " + base + "/f/" + p.kernel.name + " initrd=" + p.initrd.name + ' ' + kernelArgs(c, p, plan->tokens[std::size_t(i)]) + '\n' +
           "initrd " + base + "/f/" + p.initrd.name + "\nboot\n";
}

std::string BootFiles::kernelArgs(const NetbootConfig &c, const BootProfile &p, const std::string &token)
{
    const std::string base = baseUrl(c), config = base + "/c/" + token + '/';
    std::string args;
    switch (p.kind) {
    case BootProfile::Kind::Ubuntu: args = "ip=dhcp url=" + base + "/f/" + p.iso.name + " cloud-config-url=/dev/null autoinstall ds=nocloud-net;s=" + config; break;
    case BootProfile::Kind::Debian: args = "auto=true priority=critical url=" + config + "preseed.cfg hostname=" + p.hostname + " domain="; break;
    case BootProfile::Kind::Rhel: args = "ip=dhcp inst.ks=" + config + "ks.cfg"; break;
    }
    return p.cmdline.empty() ? args : args + ' ' + p.cmdline;
}

std::optional<std::string> BootFiles::answerFile(const NetbootConfig &c, const BootProfile &p, const std::string &token, std::string_view name)
{
    const KindFiles &files = filesOf(p.kind);
    if (files.extra && name == files.extra) return "instance-id: updraft-" + token.substr(0, 8) + "\nlocal-hostname: " + p.hostname + '\n';
    if (name != files.config) return std::nullopt;
    std::string out = p.config;
    const std::pair<const char *, std::string> values[] = {{"{{hostname}}", p.hostname}, {"{{mac}}", p.mac},
                                                           {"{{server}}", baseUrl(c)}, {"{{done_url}}", baseUrl(c) + "/done/" + token}};
    for (const auto &[key, value] : values) out = base::Text::replaceAll(out, key, value);
    return out;
}

std::string BootFiles::macFromHyphens(std::string_view hexhyp)
{
    std::string mac = base::Text::lower(std::string(hexhyp));
    std::replace(mac.begin(), mac.end(), '-', ':');
    return fleet::Netboot::validMac(mac) ? mac : std::string();
}

// "dnsmasq-dhcp[81]: 2743 DHCPACK(bridge100) 10.20.0.150 52:54:00:12:34:56 web01" (the number and the name are optional)
std::optional<DhcpLease> BootFiles::leaseFromLog(std::string_view line)
{
    const std::size_t at = line.find("DHCPACK(");
    if (at == std::string_view::npos) return std::nullopt;
    const std::size_t close = line.find(')', at);
    if (close == std::string_view::npos) return std::nullopt;
    std::vector<std::string> words;
    std::string rest(line.substr(close + 1));
    for (std::size_t i = 0; i < rest.size();) {
        const std::size_t s = rest.find_first_not_of(" \t\r\n", i);
        if (s == std::string::npos) break;
        const std::size_t e = std::min(rest.find_first_of(" \t\r\n", s), rest.size());
        words.push_back(rest.substr(s, e - s));
        i = e;
    }
    if (words.size() < 2 || !Ipv4::parse(words[0]) || !fleet::Netboot::validMac(words[1])) return std::nullopt;
    return DhcpLease{words[1], words[0], words.size() > 2 && fleet::Netboot::validHostname(words[2]) ? words[2] : std::string()};
}

} // namespace updraft::agent
