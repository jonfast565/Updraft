#include "updraft/boot_helper/HelperSetup.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Plist.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Process.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/boot_net/Ipv4.h"
#include "updraft/boot_net/MachO.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <thread>

#ifndef _WIN32
#include <grp.h>
#include <pwd.h>
#include <unistd.h>
#endif

namespace updraft::boot_helper
{

using base::Fs;
using base::Json;
using boot_net::BootNetwork;
using boot_net::DnsmasqProgram;
namespace fs = std::filesystem;

namespace
{

constexpr std::size_t kMaxProgram = 64 * 1024 * 1024, kMaxLoader = 16 * 1024 * 1024;

bool fail(std::string* why, const std::string& msg)
{
    if (why)
    {
        *why = msg;
    }

    return false;
}

std::string sum(const std::string& bytes)
{
    return base::Crypto::sha256Hex(bytes);
}

std::string nameOf(const std::string& path)
{
    return Fs::utf8(Fs::path(path).filename());
}

#ifndef _WIN32
// This process with another account's rights for files, until this goes away.
class RightsOf
{
public:
    explicit RightsOf(std::int64_t uid)
        : m_gid(::getegid())
    {
        const passwd* p = ::getpwuid(uid_t(uid));

        if (!p)
        {
            return;
        }

        const gid_t gid = p->pw_gid;
        m_changed = true;
        m_ok = ::setgroups(1, &gid) == 0 && ::setegid(gid) == 0 && ::seteuid(uid_t(uid)) == 0;
    }

    ~RightsOf()
    {
        if (!m_changed)
        {
            return;
        }

        // Root's other groups are not put back: setup needs none, and a Mac's root is in more than setgroups() takes.
        // Going on with half of the rights would be worse than ending here.
        if (::seteuid(0) != 0 || ::setegid(m_gid) != 0 || ::setgroups(1, &m_gid) != 0)
        {
            std::abort();
        }
    }

    RightsOf(const RightsOf&) = delete;
    RightsOf& operator=(const RightsOf&) = delete;

    bool ok() const { return m_ok; }

private:
    gid_t m_gid;
    bool m_changed = false, m_ok = false;
};
#endif

} // namespace

HelperSetup::System HelperSetup::System::real()
{
    System s;
    s.self = base::Process::executablePath();
    s.programs = DnsmasqProgram(DnsmasqProgram::Places{}); // what root would run, also when a user asks for the status
#ifndef __APPLE__
    s.launchd = false;
#endif
    s.agentIsSystems = Fs::existsAny(s.launchd ? "/Library/LaunchDaemons/com.updraft.agent.plist"
                                               : "/etc/systemd/system/updraftd.service");
    s.run = [](const std::vector<std::string>& c)
    {
        base::Process::Options o;
        o.timeoutMs = 60 * 1000;
        return base::Process::run(c.front(), { c.begin() + 1, c.end() }, o).ok();
    };

    s.uidOf = [](const std::string& user) -> std::optional<std::int64_t>
    {
#ifndef _WIN32
        if (const passwd* p = ::getpwnam(user.c_str()))
        {
            return std::int64_t(p->pw_uid);
        }
#endif

        return std::nullopt;
    };

    s.readAs = [](std::int64_t uid, const std::string& path, std::string* why) -> std::optional<std::string>
    {
#ifndef _WIN32
        const RightsOf rights(uid);
        if (rights.ok())
        {
            return Fs::readRegular(path, kMaxLoader, why);
        }
#endif

        fail(why, "cannot take on that account's rights");
        return std::nullopt;
    };

    s.ask = &base::CommandLine::confirmed;
    s.say = [](const std::string& line)
    {
        std::cout << line << "\n";
    };

    s.carries = &boot_net::Ipv4::onInterface;
    return s;
}

bool HelperSetup::install(const Request& request, std::string* why)
{
    Plan plan;

    if (!gather(request, &plan, why))
    {
        return false;
    }

    show(plan);

    if (!m_s.ask("Install it?"))
    {
        return fail(why, "nothing was changed");
    }

    const bool hadCopy = Fs::existsAny(m_s.programs.copyPath());
    const std::string service = Fs::readFile(m_s.places.serviceFile, 64 * 1024).value_or(std::string());
    stopService();
    std::string problem;

    if (setAside(&problem) && write(plan, &problem) && startService(&problem))
    {
        Fs::removeTree(before());
        m_s.say("The boot helper runs. In the agent's config: \"netboot\": {\"enabled\": true, \"dhcp\": \"helper\"}");
        return true;
    }

    return fail(why, problem + "; " + takeBack(service, hadCopy));
}

bool HelperSetup::setAside(std::string* why) const
{
    if (!Fs::existsAny(m_s.places.config()))
    {
        return true;
    }

    std::error_code ec;

    if (Fs::removeTree(before()))
    {
        fs::rename(Fs::path(m_s.places.folder), Fs::path(before()), ec);
    }

    return (!ec && !Fs::existsAny(m_s.places.folder)) || fail(why, "cannot set the earlier boot helper aside");
}

std::string HelperSetup::takeBack(const std::string& service, bool hadCopy) const
{
    const bool aside = Fs::existsAny(before());

    if (!aside && Fs::existsAny(m_s.places.config()) && !service.empty()) // it was never moved
    {
        return startService(nullptr) ? "the one from before runs again"
                                     : "the one from before is still there, but did not start";
    }

    stopService();
    removeAll(!hadCopy);

    if (!aside)
    {
        return "the boot helper was removed again";
    }

    std::error_code ec;
    fs::rename(Fs::path(before()), Fs::path(m_s.places.folder), ec);
    const bool back = !ec && put(m_s.places.serviceFile, service, false, nullptr) && startService(nullptr);
    return back ? "the one from before runs again" : "the one from before could not be started again";
}

bool HelperSetup::gather(const Request& r, Plan* out, std::string* why) const
{
    const auto uid = m_s.uidOf(r.user);

    if (!uid)
    {
        return fail(why, "there is no account " + r.user);
    }

    if (*uid <= 0)
    {
        return fail(why, "--user must be the account the agent runs as; an agent of root's needs no helper");
    }

    std::string err;
    const auto self = Fs::readRegular(m_s.self, kMaxProgram, &err);

    if (!self)
    {
        return fail(why, "cannot read this program: " + err);
    }

    const std::string foreign = m_s.launchd ? boot_net::MachO::foreign(*self) : std::string();
    if (!foreign.empty())
    {
        return fail(why, "this build of the helper must not run as root: " + foreign);
    }

    out->program = *self;

    if (!gatherFiles(r, *uid, out, why))
    {
        return false;
    }

    Json pins = Json::Object(), network = r.network;

    for (const auto& [key, path] :
         { std::pair{ "bios", &r.iPxeBios }, std::pair{ "efi", &r.iPxeEfi }, std::pair{ "arm64", &r.iPxeArm64 } })
    {
        const auto it = std::find_if(out->files.begin(), out->files.end(),
                                     [&](const File& f)
                                     {
                                         return f.path == *path;
                                     });
        Json pin = Json::Object();
        if (it != out->files.end())
        {
            pins.set(key, pin.set("name", it->name).set("sha256", sum(it->bytes)));
        }
    }

    network.set("ipxe", std::move(pins));
    Json config = Json::Object();
    config.set("uid", *uid).set("user", r.user).set("network", std::move(network));

    if (!HelperConfig::read(config, &out->config, why))
    {
        return false;
    }

    const BootNetwork& n = out->config.network;
    if (!m_s.carries(n.interfaceName, n.address))
    {
        return fail(why, n.interfaceName + " does not carry " + n.address);
    }

    return gatherDnsmasq(r, out, why);
}

bool HelperSetup::gatherFiles(const Request& r, std::int64_t uid, Plan* out, std::string* why) const
{
    for (const std::string& path : { r.iPxeBios, r.iPxeEfi, r.iPxeArm64 })
    {
        if (path.empty())
        {
            continue;
        }

        const std::string name = nameOf(path);

        if (std::any_of(out->files.begin(), out->files.end(),
                        [&](const File& f)
                        {
                            return f.name == name;
                        }))
        {
            return fail(why, "two iPXE files are called " + name + ": rename one");
        }

        std::string err;
        auto bytes = m_s.readAs(uid, path, &err);

        if (!bytes)
        {
            return fail(why, r.user + " cannot read " + path + ": " + err);
        }

        out->files.push_back({ path, name, std::move(*bytes) });
    }

    return true;
}

// The one root may run already, or one to copy: when a person names it, when there is none, and when the copy has fallen behind.
bool HelperSetup::gatherDnsmasq(const Request& r, Plan* out, std::string* why) const
{
    out->runs = m_s.programs.find("");

    const bool behind = out->runs == m_s.programs.copyPath() && m_s.programs.copy() == DnsmasqProgram::Copy::Older;
    if (r.dnsmasq.empty() && !out->runs.empty() && !behind)
    {
        return true;
    }

    if (!m_s.launchd)
    {
        return fail(why, "install the system's dnsmasq package first (Debian: dnsmasq-base)");
    }

    out->dnsmasq = m_s.programs.candidate(r.dnsmasq, why);
    return out->dnsmasq.has_value();
}

void HelperSetup::show(const Plan& p) const
{
    const BootNetwork& n = p.config.network;
    const bool proxy = n.dhcp == BootNetwork::Dhcp::Proxy;
    m_s.say("Network:  " + n.interfaceName + ", " + n.address);
    m_s.say("DHCP:     " + (proxy ? std::string("the network's own server stays; this adds where to boot from")
                                  : "this computer gives out " + n.rangeFirst + " to " + n.rangeLast));
    m_s.say("Account:  " + p.config.user);

    for (const File& f : p.files)
    {
        m_s.say("iPXE:     " + f.path + " (" + std::to_string(f.bytes.size()) + " bytes)" + "\n  SHA-256 " +
                sum(f.bytes));
    }

    m_s.say("dnsmasq:  " + (p.dnsmasq ? p.dnsmasq->described() + "  copied to " + m_s.programs.copyPath() : p.runs));
    m_s.say("\nWhoever controls the account " + p.config.user +
            " will decide what machines on this network start from.");

    if (!proxy)
    {
        m_s.say("A network must have only one DHCP server: use this on a network of its own.");
    }
}

bool HelperSetup::put(const std::string& path, const std::string& bytes, bool program, std::string* why) const
{
    std::string err;
    if (!Fs::writeFileAtomic(path, bytes, Fs::Access::Private, &err))
    {
        return fail(why, "cannot write " + path + ": " + err);
    }

    std::error_code ec;
    fs::permissions(Fs::path(path), fs::perms(program ? 0755 : 0644), fs::perm_options::replace, ec);
    return !ec || fail(why, "cannot set the rights of " + path);
}

bool HelperSetup::write(const Plan& p, std::string* why) const
{
    const HelperPlaces& at = m_s.places;

    for (const std::string& dir : { at.folder, at.files(), at.work })
    {
        std::string err;
        if (!Fs::makeDirs(dir, &err))
        {
            return fail(why, "cannot make " + dir + ": " + err);
        }

        base::TrustedPath::shareReadOnly(dir, nullptr);

        if (at.changeable(dir))
        {
            return fail(why, dir + " can be changed by people who are no administrators");
        }
    }

    if (p.dnsmasq && !m_s.programs.keep(*p.dnsmasq, why))
    {
        return false;
    }

    for (const File& f : p.files)
    {
        if (!put(at.files() + "/" + f.name, f.bytes, false, why))
        {
            return false;
        }
    }

    const std::string service = m_s.launchd ? launchdPlist(at) : systemdUnit(at);
    return put(at.program(), p.program, true, why) && put(at.config(), p.config.toJson().dump() + "\n", false, why) &&
           put(at.serviceFile, service, false, why);
}

bool HelperSetup::startService(std::string* why) const
{
    if (!m_s.launchd)
    {
        const bool ok = m_s.run({ "systemctl", "daemon-reload" }) && m_s.run({ "systemctl", "enable", "--now", kUnit });
        return ok || fail(why, "systemd did not start the service (journalctl -u " + std::string(kUnit) + ")");
    }

    // launchd may still be ending the one that was there before.
    for (int i = 0; i < 10; ++i)
    {
        if (m_s.run({ "/bin/launchctl", "bootstrap", "system", m_s.places.serviceFile }))
        {
            return true;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    return fail(why, "launchd did not start the service (" + m_s.places.logFile + ")");
}

void HelperSetup::stopService() const
{
    if (!Fs::existsAny(m_s.places.serviceFile))
    {
        return;
    }

    if (m_s.launchd)
    {
        m_s.run({ "/bin/launchctl", "bootout", std::string("system/") + kLabel });
    }
    else
    {
        m_s.run({ "systemctl", "disable", "--now", kUnit });
    }
}

bool HelperSetup::runs() const
{
    return m_s.launchd ? m_s.run({ "/bin/launchctl", "print", std::string("system/") + kLabel })
                       : m_s.run({ "systemctl", "is-active", "--quiet", kUnit });
}

// Each part is tried, also when one before it could not be removed.
bool HelperSetup::removeAll(bool dnsmasqToo) const
{
    const HelperPlaces& at = m_s.places;
    bool gone = Fs::remove(at.serviceFile);
    gone = Fs::removeTree(at.folder) && gone;
    gone = Fs::removeTree(at.work) && gone;

    if (!at.logFile.empty())
    {
        gone = Fs::remove(at.logFile) && gone;
    }

    if (!m_s.launchd)
    {
        m_s.run({ "systemctl", "daemon-reload" });
    }

    if (dnsmasqToo && !m_s.agentIsSystems)
    {
        gone = m_s.programs.forget() && gone;
    }

    return gone;
}

bool HelperSetup::uninstall(std::string* why)
{
    const bool kept = m_s.agentIsSystems && Fs::existsAny(m_s.programs.copyPath());
    stopService();

    const bool rest = Fs::removeTree(before());
    if (!removeAll(true) || !rest)
    {
        return fail(why,
                    "not everything could be removed: look at " + m_s.places.folder + " and " + m_s.places.serviceFile);
    }

    m_s.say("The boot helper is gone." +
            (kept ? " The copy of dnsmasq stays for the machine-wide agent." : std::string()));
    return true;
}

bool HelperSetup::status()
{
    std::string why;
    const auto c = HelperConfig::load(m_s.places, &why);

    if (!c)
    {
        m_s.say(why);
        return false;
    }

    const bool up = runs();
    const BootNetwork& n = c->network;
    m_s.say(std::string(up ? "Runs" : "Installed, but does not run") + ": " + n.interfaceName + ", " + n.address +
            ", for " + c->user);

    if (!m_s.carries(n.interfaceName, n.address))
    {
        m_s.say("  " + n.interfaceName + " does not carry " + n.address + " now");
    }

    const std::string dnsmasq = m_s.programs.find("");
    m_s.say(dnsmasq.empty() ? "  no dnsmasq that root may run" : "  dnsmasq: " + dnsmasq);

    if (const std::string w = m_s.programs.warning(""); !w.empty())
    {
        m_s.say("  " + w + ": install again to renew it");
    }

    const auto mine = Fs::readRegular(m_s.self, kMaxProgram), its = Fs::readRegular(m_s.places.program(), kMaxProgram);
    if (mine && its && *mine != *its)
    {
        m_s.say("  the helper is another version than this program: install again to renew it");
    }

    return up;
}

std::string HelperSetup::launchdPlist(const HelperPlaces& p)
{
    using base::Plist;
    // Unlike the agent's, without AbandonProcessGroup: dnsmasq must not outlive the helper.
    return Plist(Plist::Dict
    {
        { "Label", kLabel },
        { "ProgramArguments", Plist::strings({ p.program(), "run" }) },
        { "RunAtLoad", Plist::boolean(true) },
        { "KeepAlive", Plist::boolean(true) },
        { "Umask", Plist::integer(18) },
        { "StandardOutPath", p.logFile },
        { "StandardErrorPath", p.logFile }
    })
        .toXml(nullptr);
}

std::string HelperSetup::systemdUnit(const HelperPlaces& p)
{
    return "[Unit]\nDescription=Updraft boot helper\nAfter=network-online.target\nWants=network-online.target\n\n"
           "[Service]\nType=simple\nExecStart=" +
           p.program() +
           " run\nRestart=always\nRestartSec=10\nUMask=0022\nProtectHome=yes\n\n"
           "[Install]\nWantedBy=multi-user.target\n";
}

} // namespace updraft::boot_helper
