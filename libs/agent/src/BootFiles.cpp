#include "updraft/agent/BootFiles.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <map>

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
                            {BootProfile::Kind::Rhel, "ks.cfg", nullptr}, {BootProfile::Kind::Windows, "autounattend.xml", nullptr},
                            {BootProfile::Kind::Proxmox, "answer.toml", "first-boot"}};

std::string xmlEscape(const std::string &text)
{
    std::string out;
    for (const char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&apos;"; break;
        default: out += c;
        }
    }
    return out;
}

std::string crlf(const std::string &text) { return base::Text::replaceAll(text, "\n", "\r\n"); }

// The share's host, for waiting until the network is up.
std::string shareHost(const std::string &unc) { return unc.substr(2, unc.find('\\', 2) - 2); }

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

// Windows and Proxmox restart from their own disk before they are done.
bool NetbootPlan::bootsInstaller(int index, base::TimePoint now) const
{
    if (!installs(index, now)) return false;
    const BootProfile &p = netboot.profiles[std::size_t(index)];
    return !(p.windows() || p.proxmox()) || int(steps[std::size_t(index)]) < int(Step::Config);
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

// Beside the network's own DHCP server: only answers to PXE clients, about where to boot from. A proxy names the first
// file as a PXE service, by the client's architecture; iPXE takes the plain boot file.
std::string BootFiles::proxyConfig(const NetbootConfig &c)
{
    const std::uint32_t mask = Ipv4::parse(c.netmask).value_or(0);
    std::string out = "dhcp-range=" + Ipv4::text(Ipv4::parse(c.address).value_or(0) & mask) + ",proxy," + c.netmask + "\n";
    const auto service = [&](const char *arch, const char *file) { out += std::string("pxe-service=tag:!ipxe,") + arch + ",Updraft," + file + "\n"; };
    if (!c.ipxeBios.empty()) service("x86PC", "undionly.kpxe");
    out += "pxe-service=tag:ipxe,x86PC,Updraft," + baseUrl(c) + "/pxe.ipxe\n";   // on BIOS a proxy sends iPXE no plain boot file
    for (const char *arch : {"BC_EFI", "X86-64_EFI"})
        if (!c.ipxeEfi.empty()) service(arch, "ipxe.efi");
    if (!c.ipxeArm64.empty()) service("ARM64_EFI", "ipxe-arm64.efi");
    return out;
}

std::string BootFiles::addressConfig(const NetbootConfig &c, const Paths &p)
{
    std::string dns, out;
    for (const std::string &d : c.dns) dns += (dns.empty() ? "" : ",") + d;
    out += "dhcp-range=" + c.rangeFirst + ',' + c.rangeLast + ',' + c.netmask + ',' + std::to_string(c.leaseMinutes) + "m\n";
    out += "dhcp-option=option:router," + c.router + "\ndhcp-option=option:dns-server," + dns + "\n";
    out += "dhcp-authoritative\n";
    out += "dhcp-leasefile=" + p.leaseFile + "\n";
    out += "dhcp-hostsfile=" + p.hostsFile + "\n";
    out += "dhcp-match=set:efi64,option:client-arch,7\ndhcp-match=set:efi64,option:client-arch,9\n";
    out += "dhcp-match=set:arm64,option:client-arch,11\n";
    if (!c.ipxeBios.empty()) out += "dhcp-boot=tag:!ipxe,tag:!efi64,tag:!arm64,undionly.kpxe\n";
    if (!c.ipxeEfi.empty()) out += "dhcp-boot=tag:!ipxe,tag:efi64,ipxe.efi\n";
    if (!c.ipxeArm64.empty()) out += "dhcp-boot=tag:!ipxe,tag:arm64,ipxe-arm64.efi\n";
    return out;
}

std::string BootFiles::dnsmasqConfig(const NetbootConfig &c, const Paths &p)
{
    std::string out = "# written by updraftd for the boot server role; changes here are replaced\n";
    out += "port=0\n";   // no DNS service
    out += "interface=" + c.interfaceName + "\nbind-interfaces\n";
    out += "pid-file=" + p.pidFile + "\nenable-tftp\ntftp-root=" + p.tftpRoot + "\n";
    out += "dhcp-userclass=set:ipxe,iPXE\n";
    out += c.dhcp == NetbootConfig::Dhcp::Proxy ? proxyConfig(c) : addressConfig(c, p);
    out += "dhcp-boot=tag:ipxe," + baseUrl(c) + "/pxe.ipxe\n";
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

// UEFI goes on to its next boot entry only when this one fails; success brings up its boot menu.
std::string BootFiles::networkScript(const NetbootConfig &c)
{
    return "#!ipxe\nchain " + baseUrl(c) + "/boot/${netX/mac:hexhyp}.ipxe ||\nexit 1\n";
}

std::string BootFiles::localBootScript()
{
    return "#!ipxe\necho Updraft: nothing to install here; booting the local disk\n"
           "iseq ${platform} efi && exit ||\nsanboot --no-describe --drive 0x80\n";
}

std::string BootFiles::bootScript(const NetbootConfig &c, const NetbootPlan *plan, std::string_view mac, base::TimePoint now)
{
    const int i = plan ? plan->indexOfMac(mac) : -1;
    if (!plan || !plan->bootsInstaller(i, now)) return localBootScript();
    const BootProfile &p = plan->netboot.profiles[std::size_t(i)];
    if (p.windows()) return windowsBootScript(c, p, plan->tokens[std::size_t(i)]);
    const std::string base = baseUrl(c);
    return "#!ipxe\necho Updraft: installing " + p.hostname + " (" + fleet::Netboot::kindName(p.kind) + ")\n" +
           "kernel " + base + "/f/" + p.kernel.name + " initrd=" + p.initrd.name + ' ' + kernelArgs(c, p, plan->tokens[std::size_t(i)]) + '\n' +
           "initrd " + base + "/f/" + p.initrd.name + "\n" +
           (p.proxmox() ? "initrd " + base + "/f/" + p.iso.name + " proxmox.iso\n" : std::string()) + "boot\n";
}

std::string BootFiles::kernelArgs(const NetbootConfig &c, const BootProfile &p, const std::string &token)
{
    const std::string base = baseUrl(c), config = base + "/c/" + token + '/';
    std::string args;
    switch (p.kind) {
    case BootProfile::Kind::Ubuntu: args = "ip=dhcp url=" + base + "/f/" + p.iso.name + " cloud-config-url=/dev/null autoinstall ds=nocloud-net;s=" + config; break;
    case BootProfile::Kind::Debian: args = "auto=true priority=critical url=" + config + "preseed.cfg hostname=" + p.hostname + " domain="; break;
    case BootProfile::Kind::Rhel: args = "ip=dhcp inst.ks=" + config + "ks.cfg"; break;
    case BootProfile::Kind::Proxmox: args = "ramdisk_size=16777216 rw quiet splash=silent proxmox-start-auto-installer"; break;
    case BootProfile::Kind::Windows: return {};
    }
    return p.cmdline.empty() ? args : args + ' ' + p.cmdline;
}

const fleet::FileRef &BootFiles::wimbootFor(const NetbootConfig &c, const BootProfile &p)
{
    return p.arch == BootProfile::Arch::Arm64 ? c.windows.wimbootArm64 : c.windows.wimbootAmd64;
}

// wimboot places every initrd in WinPE's System32 under its -n name; BCD, boot.sdi and boot.wim are its own.
std::string BootFiles::windowsBootScript(const NetbootConfig &c, const BootProfile &p, const std::string &token)
{
    const std::string base = baseUrl(c), files = base + "/f/", config = base + "/c/" + token + '/';
    std::string out = "#!ipxe\necho Updraft: installing " + p.hostname + " (windows)\n";
    out += "kernel " + files + wimbootFor(c, p).name + "\n";
    out += "initrd -n BCD " + files + p.bcd.name + "\n";
    out += "initrd -n boot.sdi " + files + p.bootSdi.name + "\n";
    out += "initrd -n boot.wim " + files + p.bootWim.name + "\n";
    for (const char *name : {"winpeshl.ini", "updraft.cmd", "autounattend.xml"}) out += std::string("initrd -n ") + name + ' ' + config + name + "\n";
    for (const fleet::FileRef &d : p.drivers) out += "initrd -n " + d.name + ' ' + files + d.name + "\n";
    return out + "boot\n";
}

std::string BootFiles::winpeShell()
{
    return crlf("[LaunchApps]\n%SYSTEMROOT%\\System32\\cmd.exe, /k %SYSTEMROOT%\\System32\\updraft.cmd\n");
}

// Every value here was checked for cmd: host names, file names, the owner's share and account (WindowsSource::cmdSafe).
std::string BootFiles::winpeScript(const NetbootConfig &c, const BootProfile &p)
{
    const WindowsSource &w = c.windows;
    std::string out = "@echo off\nsetlocal\necho Updraft: installing " + p.hostname + " from " + w.share + "\nwpeinit\n";
    out += "mkdir X:\\updraft\\drivers\n";
    for (const fleet::FileRef &d : p.drivers) out += "copy /y X:\\Windows\\System32\\" + d.name + " X:\\updraft\\drivers\\ >nul\n";
    for (const fleet::FileRef &d : p.drivers)
        if (base::Text::lower(d.name).ends_with(".inf")) out += "drvload X:\\updraft\\drivers\\" + d.name + "\n";
    out += "wpeutil InitializeNetwork\n";
    out += "for /l %%i in (1,1,90) do ping -n 1 -w 1000 " + shareHost(w.share) + " >nul && goto :net\n";
    out += "echo Updraft: no network; is a driver for this network card in the profile? & goto :eof\n:net\n";
    // the network can answer ping before SMB connects: try for a minute
    out += "for /l %%i in (1,1,12) do net use S: " + w.share + " /user:" + w.shareUser + ' ' + w.sharePassword +
           (w.sharePort ? " /TCPPORT:" + std::to_string(w.sharePort) : std::string()) + " /persistent:no >nul 2>&1 && goto :mapped || ping -n 6 127.0.0.1 >nul\n";
    out += "echo Updraft: cannot map " + w.share + " & goto :eof\n:mapped\n";
    if (p.hypervisor != BootProfile::Hypervisor::None)   // Windows 11's TPM and Secure Boot checks, for lab VMs only
        out += "for %%k in (BypassTPMCheck BypassSecureBootCheck BypassRAMCheck BypassStorageCheck BypassCPUCheck) do "
               "reg add HKLM\\SYSTEM\\Setup\\LabConfig /v %%k /t REG_DWORD /d 1 /f >nul\n";
    out += "set best=\nset bestmb=0\n(echo list disk) > X:\\updraft\\list.txt\n";
    // WinPE has no findstr: :consider skips every line of diskpart's output but "Disk <n> <status> <size> <unit>"
    out += "for /f \"tokens=1,2,4,5\" %%a in ('diskpart /s X:\\updraft\\list.txt') do call :consider %%a %%b %%c %%d\n";
    out += "if \"%best%\"==\"\" (echo Updraft: no disk to install to & goto :eof)\n";
    out += "echo Updraft: installing to disk %best% (%bestmb% MB)\n";
    // each line is read with delayed expansion off and written with it on, so the "!" of <!-- --> survives
    out += "(for /f \"usebackq eol=| delims=\" %%l in (\"X:\\Windows\\System32\\autounattend.xml\") do (set \"l=%%l\" & setlocal enabledelayedexpansion & "
           "echo(!l:{{disk}}=%best%!& endlocal)) > X:\\updraft\\unattend.xml\n";
    out += "S:\\sources\\setup.exe /unattend:X:\\updraft\\unattend.xml\ngoto :eof\n";
    out += ":consider\nif /i not \"%1\"==\"Disk\" goto :eof\nif \"%2\"==\"###\" goto :eof\nset mb=0\n"
           "if /i \"%4\"==\"MB\" set /a mb=%3\nif /i \"%4\"==\"GB\" set /a mb=%3*1024\nif /i \"%4\"==\"TB\" set /a mb=%3*1048576\n"
           "if %mb% gtr %bestmb% (set best=%2& set bestmb=%mb%)\ngoto :eof\n";
    return crlf(out);
}

std::string BootFiles::windowsGuestTools(const NetbootConfig &c, const BootProfile &p)
{
    if (!p.guestTools || p.tools.empty()) return "rem no guest tools";
    const std::string zip = "%TEMP%\\updraft-tools.zip", dir = "%TEMP%\\updraft-tools";
    std::string out = "curl.exe -fsS -o \"" + zip + "\" " + baseUrl(c) + "/f/" + p.tools.name + " && mkdir \"" + dir + "\" & tar -xf \"" + zip +
                      "\" -C \"" + dir + "\" && ";
    if (p.hypervisor == BootProfile::Hypervisor::Vmware) return out + "\"" + dir + "\\setup.exe\" /S /v\"/qn REBOOT=R\"";
    return out + "pnputil /add-driver \"" + dir + "\\*.inf\" /subdirs /install";
}

std::optional<std::string> BootFiles::answerFile(const NetbootConfig &c, const BootProfile &p, const std::string &token, std::string_view name)
{
    if (p.windows() && name == "updraft.cmd") return winpeScript(c, p);
    if (p.windows() && name == "winpeshl.ini") return winpeShell();
    const KindFiles &files = filesOf(p.kind);
    if (p.proxmox() && name == "first-boot") return proxmoxFirstBoot(c, p, token);
    if (files.extra && name == files.extra) return "instance-id: updraft-" + token.substr(0, 8) + "\nlocal-hostname: " + p.hostname + '\n';
    if (name != files.config) return std::nullopt;
    std::string out = p.config;
    // by fleet::BootPlaceholders' names; WinPE fills in {{disk}} itself (winpeScript)
    const std::map<std::string, std::string> values{
        {"hostname", p.hostname}, {"mac", p.mac}, {"server", baseUrl(c)}, {"done_url", baseUrl(c) + "/done/" + token}, {"first_boot_url", baseUrl(c) + "/c/" + token + "/first-boot"},
        {"guest_tools", p.windows() ? windowsGuestTools(c, p) : p.guestTools ? base::Text::join(fleet::GuestTools::packages(p.hypervisor), " ") : std::string()},
        {"agent_install", agentInstall(c, p, token)}};
    for (const auto &placeholder : fleet::BootPlaceholders::of(p.kind))
        if (const auto it = values.find(placeholder.name); it != values.end())
            out = base::Text::replaceAll(out, "{{" + it->first + "}}", p.windows() ? xmlEscape(it->second) : it->second);
    return out;
}

// What a new Proxmox VE server runs at its first start. It says it is done only when every step worked. apt-get update
// fails without a subscription, for Proxmox's own packages; Debian's lists are there then all the same.
std::string BootFiles::proxmoxFirstBoot(const NetbootConfig &c, const BootProfile &p, const std::string &token)
{
    std::string out = "#!/bin/sh\nset -e\nexport DEBIAN_FRONTEND=noninteractive\n";
    if (!p.agent.empty() && c.agentConfig.isObject())
        out += "apt-get update || true\n" + agentInstall(c, p, token) + "\n"
               "STORAGE=local-lvm\nif pvesm status --storage local-zfs >/dev/null 2>&1; then STORAGE=local-zfs; fi\n"
               "updraftd proxmox-setup --bridge vmbr0 --storage \"$STORAGE\"\nsystemctl restart updraftd\n";
    return out + "curl -fsS -X POST " + baseUrl(c) + "/done/" + token + "\n";
}

// The installer posts what the machine is made of; its network cards say which profile it is.
std::vector<std::string> BootFiles::proxmoxMacs(std::string_view body)
{
    std::vector<std::string> out;
    const auto o = Json::parse(body);
    if (!o || !(*o)["network_interfaces"].isArray()) return out;
    for (const Json &n : (*o)["network_interfaces"].array())
        if (const std::string mac = base::Text::lower(n["mac"].asString()); fleet::Netboot::validMac(mac)) out.push_back(mac);
    return out;
}

// One shell line, without single quotes (the starters wrap it in sh -c '...'): the config first, so the package's own
// sample never takes its place, then the package, through apt or dnf so its dependencies come too. "true" when the
// profile names no agent.
// On windows a cmd line: the zip into %ProgramFiles%\Updraft; prepare-state locks %ProgramData%\Updraft down and
// writes the config there owner-only; then the service. A zip that carries the tray app (updraft.exe) has it start at
// every logon, and now. An .msi does all of that itself, its CONFIG the owner's config.
std::string BootFiles::agentInstall(const NetbootConfig &c, const BootProfile &p, const std::string &token)
{
    if (p.agent.empty() || !c.agentConfig.isObject()) return p.windows() ? "rem no agent" : "true";
    const std::string at = baseUrl(c) + "/c/" + token + "/";
    if (p.windows() && p.agent.name.ends_with(".msi"))
        return "curl.exe -fsS -o \"%TEMP%\\updraft-agent.json\" " + at + "agent.json && curl.exe -fsS -o \"%TEMP%\\updraft-agent.msi\" " + at +
               "agent.msi && msiexec /i \"%TEMP%\\updraft-agent.msi\" /qn /l*v \"%WINDIR%\\Temp\\updraft-agent-msi.log\" "
               "CONFIG=\"%TEMP%\\updraft-agent.json\" ADDLOCAL=ALL && del \"%TEMP%\\updraft-agent.json\"";
    if (p.windows())
        return "mkdir \"%ProgramFiles%\\Updraft\" 2>nul & curl.exe -fsS -o \"%TEMP%\\updraft-agent.json\" " + at +
               "agent.json && curl.exe -fsS -o \"%TEMP%\\updraft-agent.zip\" " + at + "agent.zip && tar -xf \"%TEMP%\\updraft-agent.zip\" -C "
               "\"%ProgramFiles%\\Updraft\" && \"%ProgramFiles%\\Updraft\\updraftd.exe\" prepare-state --state-dir \"%ProgramData%\\Updraft\" "
               "--config \"%ProgramData%\\Updraft\\agent.json\" --sample \"%TEMP%\\updraft-agent.json\" && del \"%TEMP%\\updraft-agent.json\" "
               "&& \"%ProgramFiles%\\Updraft\\updraftd.exe\" install-service --config \"%ProgramData%\\Updraft\\agent.json\" --system"
               " && if exist \"%ProgramFiles%\\Updraft\\updraft.exe\" start \"\" \"%ProgramFiles%\\Updraft\\updraft.exe\"";
    const std::string ext = p.agent.name.ends_with(".rpm") ? "rpm" : "deb";
    const std::string pkg = "/tmp/updraft-agent." + ext;
    return "curl -fsS -o /tmp/updraft-agent.json " + at + "agent.json && install -D -m 600 /tmp/updraft-agent.json /etc/updraft/agent.json"
           " && rm -f /tmp/updraft-agent.json && curl -fsS -o " + pkg + ' ' + at + "agent." + ext + " && " + (ext == "rpm" ? "dnf -y install " : "apt-get install -y -q ") + pkg;
}

// The owner's template with this machine's label: its host name.
// The owner's agent config with the machine's label. A Windows machine keeps its own state folder: the owner's config
// is written for the lab's Linux machines, whose paths mean nothing there.
std::string BootFiles::agentConfigFile(const NetbootConfig &c, const BootProfile &p)
{
    base::Json o = c.agentConfig;
    o.set("label", p.hostname);
    if (p.windows()) o.erase("state_dir");
    return o.dump(2) + '\n';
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
