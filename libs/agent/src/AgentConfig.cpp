#include "updraft/agent/AgentConfig.h"

#include "updraft/fleet/AccountChange.h"
#include "updraft/agent/DiskImage.h"
#include "updraft/agent/HyperVHost.h"
#include "updraft/agent/LibvirtHost.h"
#include "updraft/agent/ProxmoxHost.h"
#include "updraft/agent/QemuHost.h"
#include "updraft/agent/TartHost.h"
#include "updraft/agent/VirtualBoxHost.h"
#include "updraft/agent/WakeLine.h"

#include "updraft/bundle/OwnFile.h"
#include "updraft/fleet/Collect.h"
#include "updraft/fleet/Wake.h"
#include "updraft/manage/Items.h"
#include "updraft/model/EnrolCode.h"
#include "updraft/model/MachineSettings.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Idn.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/certs/Certificate.h"
#include "updraft/fleet/Command.h"
#include "updraft/github/ReleaseSource.h"

#include <filesystem>
#include <algorithm>
#include <limits>

namespace updraft::agent
{

using base::Idn;
using base::Json;
using base::Text;

namespace
{

// Reads with the defaults the config format always had: a value of another type counts as absent.
class Value
{
public:
    static std::string str(const Json& v, const std::string& def = {}) { return v.isString() ? v.asString() : def; }

    static bool flag(const Json& v, bool def) { return v.isBool() ? v.asBool() : def; }

    // A whole number in int range, else def (2.5, 1e10 and "3" are def).
    static int whole(const Json& v, int def)
    {
        const auto i = v.integer();
        return i && *i >= std::numeric_limits<int>::min() && *i <= std::numeric_limits<int>::max() ? int(*i) : def;
    }

    // Truncated toward zero, 0 below zero, the largest int64 past it.
    static std::int64_t bytes(const Json& v)
    {
        const double d = v.asNumber(0);

        if (!(d > 0))
        {
            return 0;
        }

        if (d >= 9.2e18)
        {
            return std::numeric_limits<std::int64_t>::max();
        }

        return std::int64_t(d);
    }

    // Each element as a string ("" for one of another type).
    static std::vector<std::string> strings(const Json& v)
    {
        std::vector<std::string> out;

        for (const Json& x : v.array())
        {
            out.push_back(x.asString());
        }

        return out;
    }

    // 1..max characters from `allowed` (ASCII letters and digits always), nothing else.
    static bool name(const std::string& s, std::size_t max, std::string_view allowed)
    {
        if (s.empty() || s.size() > max)
        {
            return false;
        }

        return std::all_of(s.begin(), s.end(),
                           [&](char ch)
                           {
                               const auto c = static_cast<unsigned char>(ch);
                               return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                                      allowed.find(ch) != std::string_view::npos;
                           });
    }

    static bool oneLine(const std::string& s)
    {
        return s.find('\r') == std::string::npos && s.find('\n') == std::string::npos;
    }
};

class Urls
{
public:
    static bool loopbackHttp(const base::Url& u) { return u.scheme() == "http" && loopback(u); }

    static bool loopback(const base::Url& u) { return u.host() == "127.0.0.1" || u.host() == "localhost"; }
};

// The parser, one section per method. Each returns false with the reason in `m_error`.
class ConfigReader
{
public:
    explicit ConfigReader(const Json& o)
        : m_o(o)
    {}

    std::optional<AgentConfig> read(std::string* error)
    {
        static const std::vector<bool (ConfigReader::*)()> steps =
        {
            &ConfigReader::scope, &ConfigReader::source, &ConfigReader::report, &ConfigReader::external,
            &ConfigReader::scripts, &ConfigReader::downloads, &ConfigReader::collect, &ConfigReader::wake,
            &ConfigReader::osPackages, &ConfigReader::osUpdates, &ConfigReader::vms, &ConfigReader::desktop,
            &ConfigReader::terminal, &ConfigReader::manage, &ConfigReader::log, &ConfigReader::netboot,
            &ConfigReader::nearby, &ConfigReader::policy, &ConfigReader::tuning, &ConfigReader::schedules,
            &ConfigReader::restart, &ConfigReader::network, &ConfigReader::selfUpdate, &ConfigReader::products
        };

        for (const auto step : steps)
        {
            if ((this->*step)())
            {
                continue;
            }

            if (error)
            {
                *error = m_error;
            }

            return std::nullopt;
        }

        return m_c;
    }

private:
    bool fail(std::string m)
    {
        m_error = std::move(m);
        return false;
    }

    static bool validMode(const std::string& m) { return m == "auto" || m == "ask" || m == "download-only"; }

    bool scope()
    {
        const std::string s = Value::str(m_o["scope"], "system");

        if (s != "system" && s != "user")
        {
            return fail("scope must be 'system' or 'user'");
        }

        m_c.scope = s == "user" ? Scope::User : Scope::System;
        std::string bad;
        SettingsKeeper::locksOf(m_o, &bad);

        if (!bad.empty())
        {
            return fail(bad);
        }

        m_c.stateDir = Value::str(m_o["state_dir"], base::AppPaths::stateDir(m_c.scope));
        return true;
    }

    bool source()
    {
        if (!m_o.contains("source"))
        {
            return true;
        }

        const Json& so = m_o["source"];
        m_c.source.kind = Value::str(so["kind"], m_c.source.kind);

        if (m_c.source.kind != "github" && m_c.source.kind != "https")
        {
            return fail("source.kind must be 'github' or 'https'");
        }

        if (m_c.source.kind != "https")
        {
            return true;
        }

        const auto u = base::Url::parse(Value::str(so["url"]));

        // credentials go in "authorization", never in the URL (which is shown in status and logs)
        if (u && !u->userInfo().empty())
        {
            return fail("source.url must not contain a user name or password; use source.authorization");
        }

        if (!u || !(u->scheme() == "https" || u->scheme() == "file" || Urls::loopbackHttp(*u)) || u->hasQuery() ||
            u->hasFragment())
        {
            return fail(
                "source.url must be an https URL (or file:/// for a local mirror), without ?query or #fragment");
        }

        m_c.source.url = u->toString();
        m_c.source.authorization = Value::str(so["authorization"]);

        if (!Value::oneLine(m_c.source.authorization))
        {
            return fail("source.authorization must be a single line");
        }

        return true;
    }

    // true, false, or the transports the line may use: an older platform or a strict network may want fewer.
    static bool readLive(const Json& v, AgentConfig::Report* r)
    {
        if (!v.isArray())
        {
            r->live = Value::flag(v, false);
            return v.isNull() || v.isBool();
        }

        r->live = v.size() > 0;
        r->liveTransports.clear();

        for (const Json& n : v.array())
        {
            const auto t = live::Transports::fromName(n.asString());

            if (!t)
            {
                return false;
            }

            r->liveTransports.push_back(*t);
        }

        return true;
    }

    bool report()
    {
        if (!m_o.contains("report"))
        {
            return true;
        }

        const Json& ro = m_o["report"];
        const auto u = base::Url::parse(Value::str(ro["url"]));

        if (u && !u->userInfo().empty())
        {
            return fail("report.url must not contain a user name or password");
        }

        if (!u || !(u->scheme() == "https" || Urls::loopbackHttp(*u)))
        {
            return fail("report.url must be an https URL");
        }

        AgentConfig::Report& r = m_c.report;
        r.url = u->toString();
        r.state = Value::flag(ro["state"], true);
        r.telemetry = Value::flag(ro["telemetry"], false);
        r.posture = Value::flag(ro["posture"], false);
        r.disks = Value::flag(ro["disks"], false);
        r.accounts = Value::flag(ro["accounts"], false);
        r.identify = Value::flag(ro["identify"], false);
        r.details = Value::flag(ro["details"], r.identify);
        r.commands = Value::flag(ro["commands"], false);

        if (!readLive(ro["live"], &r))
        {
            return fail("report.live must be true, false or a list of \"websocket\", \"sse\" and \"poll\"");
        }

        if (r.live && !r.commands)
        {
            return fail("report.live needs report.commands");
        }

        if (r.live && WakeLine::urlFor(r.url).empty())
        {
            return fail("report.live needs a report.url that ends in /v1/report");
        }

        r.installLogs = Value::flag(ro["install_logs"], false);
        r.software = Value::flag(ro["software"], false);
        r.requests = Value::flag(ro["requests"], false);

        if (ro.contains("wake"))
        {
            r.wakeNetwork = ro["wake"]["network"].asString();

            if (!fleet::Wake::validNetwork(r.wakeNetwork))
            {
                return fail("report.wake.network must be a name of 1 to 40 letters, digits, . _ or -");
            }
        }

        r.label = Value::str(ro["label"]);

        if (Text::utf16Length(r.label) > 60 || r.label.find('\n') != std::string::npos)
        {
            return fail("report.label must be one line of at most 60 characters");
        }

        return true;
    }

    bool external()
    {
        m_c.externalInstallers.enabled = Value::flag(m_o["external_installers"]["enabled"], true);
        m_c.externalInstallers.withoutGrant = Value::flag(m_o["external_installers"]["without_grant"], false);
        m_c.portal.enabled = Value::flag(m_o["portal"]["enabled"], true);

        if (!selfService(m_o["self_service"]))
        {
            return false;
        }

        m_c.ownUpdate.enabled = Value::flag(m_o["self_update"]["enabled"], true);
        m_c.messagesEnabled = Value::flag(m_o["messages"]["enabled"], true);
        m_c.accountsEnabled = Value::flag(m_o["accounts"]["enabled"], false);
        m_c.automationEnabled = Value::flag(m_o["automation"]["enabled"], false);
        std::string why;
        const auto system = SystemItems::parse(m_o["system"], &why);

        if (!system)
        {
            return fail("system: " + why);
        }

        m_c.systemItems = *system;
        return true;
    }

    bool scripts()
    {
        if (!m_o.contains("scripts"))
        {
            return true;
        }

        const Json& so = m_o["scripts"];
        AgentConfig::Scripts& sc = m_c.scripts;
        sc.enabled = Value::flag(so["enabled"], false);

        const auto& known = fleet::Script::interpreters();
        for (const std::string& i : Value::strings(so["interpreters"]))
        {
            if (std::find(known.begin(), known.end(), i) == known.end())
            {
                return fail("scripts.interpreters: unknown interpreter '" + i + "'");
            }

            sc.interpreters.push_back(i);
        }

        const int kib = Value::whole(so["max_output_kib"], sc.maxOutputKib);

        if (kib < 1 || kib > 4096)
        {
            return fail("scripts.max_output_kib must be 1 to 4096");
        }

        sc.maxOutputKib = kib;
        return true;
    }

    bool downloads()
    {
        AgentConfig::Downloads& d = m_c.downloads;
        d.dir = m_c.stateDir + "/downloads";

        if (!m_o.contains("downloads"))
        {
            return true;
        }

        const Json& dl = m_o["downloads"];
        d.enabled = Value::flag(dl["enabled"], false);
        const std::string dir = Value::str(dl["dir"], {});

        if (!dir.empty() && !base::Fs::isAbsolute(dir))
        {
            return fail("downloads.dir must be an absolute path");
        }

        if (!dir.empty())
        {
            d.dir = dir;
        }

        for (const std::string& h : Value::strings(dl["hosts"]))
        {
            const auto ascii = Idn::toAscii(h);

            if (!ascii || !Value::name(*ascii, 253, ".-"))
            {
                return fail("downloads.hosts must be host names (no scheme, port or path)");
            }

            d.hosts.push_back(*ascii);
        }

        const int gib = Value::whole(dl["max_gib"], d.maxGib);

        if (gib < 1 || gib > 64)
        {
            return fail("downloads.max_gib must be 1 to 64");
        }

        d.maxGib = gib;
        return true;
    }

    bool wake()
    {
        if (!m_o.contains("wake"))
        {
            return true;
        }

        if (!m_o["wake"]["send"].isBool())
        {
            return fail("wake.send must be true or false");
        }

        m_c.wakeSend = m_o["wake"]["send"].asBool();

        if (m_c.wakeSend && (m_c.report.wakeNetwork.empty() || !m_c.report.commands))
        {
            return fail("wake.send needs report.commands and report.wake.network");
        }

        return true;
    }

    bool collect()
    {
        if (!m_o.contains("collect"))
        {
            return true;
        }

        const Json& o = m_o["collect"];
        AgentConfig::Collect& c = m_c.collect;
        c.enabled = Value::flag(o["enabled"], false);
        c.maxKib = Value::whole(o["max_kib"], c.maxKib);

        if (c.maxKib < 16 || c.maxKib > AgentConfig::Collect::kMostKib)
        {
            return fail("collect.max_kib must be 16 to 2900");
        }

        if (o["entries"].size() > 64)
        {
            return fail("collect.entries: at most 64");
        }

        for (const auto& [name, patterns] : o["entries"].object())
        {
            if (!fleet::Collect::validName(name))
            {
                return fail("collect.entries: a name may have lower-case letters, digits, - and _");
            }

            const auto paths = Value::strings(patterns);

            if (paths.empty() || paths.size() > 32 || paths.size() != patterns.size())
            {
                return fail("collect.entries." + name + " must list 1 to 32 paths");
            }

            for (const std::string& p : paths)
            {
                if (!bundle::OwnFile::validPattern(p))
                {
                    return fail("collect.entries." + name +
                                ": absolute paths only, with * and ? in the file name alone");
                }
            }

            c.entries[name] = paths;
        }

        return true; // on without a list allows nothing: the list is a person's to sign and may come later
    }

    bool osPackages()
    {
        AgentConfig::OsPackages& p = m_c.osPackages;
        m_c.guestTools.autoInstall = Value::flag(m_o["guest_tools"]["auto"], false);

        if (!m_o.contains("os_packages"))
        {
            return true;
        }

        const Json& o = m_o["os_packages"];
        p.enabled = Value::flag(o["enabled"], true);
        p.manager = Value::str(o["manager"], p.manager);
        p.remove = Value::flag(o["remove"], true);
        p.upgrade = Value::flag(o["upgrade"], false);

        static const std::vector<std::string> managers =
        {
            "auto", "apt", "dnf", "yum", "zypper", "brew", "winget", "pkgman"
        };

        if (std::find(managers.begin(), managers.end(), p.manager) == managers.end())
        {
            return fail("os_packages.manager must be auto, apt, dnf, yum, zypper, brew, winget or pkgman");
        }

        const int minutes = Value::whole(o["timeout_minutes"], p.timeoutMinutes);

        if (minutes < 1 || minutes > 24 * 60)
        {
            return fail("os_packages.timeout_minutes must be 1 to 1440");
        }

        p.timeoutMinutes = minutes;
        return true;
    }

    bool osUpdates()
    {
        const Json& o = m_o["os_updates"];
        m_c.osUpdates.enabled = Value::flag(o["enabled"], false);
        const int minutes = Value::whole(o["timeout_minutes"], m_c.osUpdates.timeoutMinutes);

        if (minutes < 1 || minutes > 24 * 60)
        {
            return fail("os_updates.timeout_minutes must be 1 to 1440");
        }

        m_c.osUpdates.timeoutMinutes = minutes;
        m_c.osUpdates.hold = Value::flag(o["hold"], false);
        m_c.osUpdates.maxHoldDays = Value::whole(o["max_hold_days"], m_c.osUpdates.maxHoldDays);

        if (m_c.osUpdates.maxHoldDays < 1 || m_c.osUpdates.maxHoldDays > 365)
        {
            return fail("os_updates.max_hold_days must be 1 to 365");
        }

        return true;
    }

    bool vms()
    {
        AgentConfig::Vms& v = m_c.vms;
        v.dir = m_c.stateDir + "/vms";

        if (!m_o.contains("vms"))
        {
            return true;
        }

        const Json& o = m_o["vms"];
        v.enabled = Value::flag(o["enabled"], false);

        for (const std::string& h : Value::strings(o["hypervisors"]))
        {
            if (!fleet::Vms::knownHypervisor(h))
            {
                return fail("vms.hypervisors may list " + fleet::Vms::hypervisorList());
            }

            v.hypervisors.push_back(h);
        }

        const std::string dir = Value::str(o["dir"], {});

        if (!dir.empty() && !base::Fs::isAbsolute(dir))
        {
            return fail("vms.dir must be an absolute path");
        }

        if (!dir.empty())
        {
            v.dir = dir;
        }

        for (const auto& [name, t] : o["templates"].object())
        {
            if (!fleet::Vms::validName(name) || !t.isString() || t.asString().empty())
            {
                return fail("vms.templates maps names to a .vmx or .vhdx path, a VM's name or its Proxmox number");
            }

            v.templates[name] = t.asString();
        }

        return vmImages(o["images"]) && vmNetworks(o["networks"]) && vmLimits(o) && proxmox(o["proxmox"]);
    }

    bool proxmox(const Json& o)
    {
        AgentConfig::Vms& v = m_c.vms;

        const bool used = std::find(v.hypervisors.begin(), v.hypervisors.end(), "proxmox") != v.hypervisors.end();
        if (!o.isObject())
        {
            return !used || fail("vms.proxmox must say which server to use");
        }

        AgentConfig::Vms::Proxmox& p = v.proxmox;
        const auto u = base::Url::parse(Value::str(o["url"]));

        const bool plain = u && u->userInfo().empty() && !u->hasQuery() && !u->hasFragment() &&
                           (u->path().empty() || u->path() == "/");
        if (!plain || !(u->scheme() == "https" || Urls::loopbackHttp(*u)))
        {
            return fail("vms.proxmox.url must be https://<host>:8006 and nothing more");
        }

        p.url = u->toString();

        if (p.url.ends_with('/'))
        {
            p.url.pop_back();
        }

        p.node = Value::str(o["node"]);
        p.storage = Value::str(o["storage"]);
        p.pool = Value::str(o["pool"]);
        p.caFile = Value::str(o["ca_file"]);
        p.token = Value::str(o["token"]);

        if (!ProxmoxApi::validId(p.node) || !ProxmoxApi::validId(p.storage))
        {
            return fail("vms.proxmox needs the names of a node and a storage");
        }

        if (!p.pool.empty() && !ProxmoxApi::validId(p.pool))
        {
            return fail("vms.proxmox.pool must be a pool's name");
        }

        if (!p.caFile.empty() && !base::Fs::isAbsolute(p.caFile))
        {
            return fail("vms.proxmox.ca_file must be an absolute path");
        }

        return ProxmoxApi::validToken(p.token) || fail("vms.proxmox.token must be user@realm!name=secret");
    }

    bool desktop()
    {
        const Json& o = m_o["desktop"];
        AgentConfig::Desktop& d = m_c.desktop;
        d.enabled = Value::flag(o["enabled"], false);
        d.control = Value::flag(o["control"], false);
        d.macros = Value::flag(o["macros"], false);
        d.ask = Value::flag(o["ask"], true);
        d.holdInput = Value::flag(o["hold_input"], true);
        d.unattended = Value::flag(o["unattended"], false);
        d.maxMinutes = Value::whole(o["max_minutes"], d.maxMinutes);
        d.maxFps = Value::whole(o["max_fps"], d.maxFps);

        if (d.maxMinutes < 1 || d.maxMinutes > fleet::DesktopGrant::kMaxMinutes)
        {
            return fail("desktop.max_minutes must be 1 or more");
        }

        if (d.maxFps < 1 || d.maxFps > 60)
        {
            return fail("desktop.max_fps must be 1 to 60");
        }

        return true;
    }

    bool terminal()
    {
        const Json& o = m_o["terminal"];
        AgentConfig::Terminal& t = m_c.terminal;
        t.enabled = Value::flag(o["enabled"], false);
        t.maxMinutes = Value::whole(o["max_minutes"], t.maxMinutes);
        t.shell = Value::str(o["shell"], {});

        if (t.maxMinutes < 1 || t.maxMinutes > fleet::TerminalGrant::kMaxMinutes)
        {
            return fail("terminal.max_minutes must be 1 or more");
        }

        return t.shell.empty() || base::Fs::isAbsolute(t.shell) || fail("terminal.shell must be an absolute path");
    }

    bool log()
    {
        m_c.log.level = Value::str(m_o["log"]["level"], m_c.log.level);
        return AgentConfig::Log::valid(m_c.log.level) || fail("log.level must be error, warning or info");
    }

    bool manage()
    {
        const Json& o = m_o["manage"];
        AgentConfig::Manage& m = m_c.manage;
        m.enabled = Value::flag(o["enabled"], false);
        m.control = Value::flag(o["control"], false);
        m.maxMinutes = Value::whole(o["max_minutes"], m.maxMinutes);
        return (m.maxMinutes >= 1 && m.maxMinutes <= fleet::ManageGrant::kMaxMinutes) ||
               fail("manage.max_minutes must be 1 or more");
    }

    bool selfService(const Json& o)
    {
        AgentConfig::SelfServe& s = m_c.selfService;
        s.health = Value::flag(o["health"], s.health);
        s.programs = Value::flag(o["programs"], s.programs);
        s.help = Value::flag(o["help"], s.help);
        s.services = Value::strings(o["services"]);

        const bool named = std::all_of(s.services.begin(), s.services.end(), &manage::Limits::serviceName);
        if (!named || s.services.size() > AgentConfig::SelfServe::kMostServices)
        {
            return fail("self_service.services: at most 32 names of services");
        }

        const Json& admin = o["admin"];

        if (!admin.isNull() && (!admin.isObject() || admin.size() > AgentConfig::SelfServe::kMostAdmins))
        {
            return fail("self_service.admin: at most 32 accounts, each with its longest time in minutes");
        }

        for (const auto& [name, minutes] : admin.object())
        {
            const auto most = minutes.integer();

            if (!AccountReport::validName(name) || !most || !fleet::AccountChange::validMinutes(*most))
            {
                return fail("self_service.admin: " + (AccountReport::validName(name)
                                                          ? name + " needs a number of minutes from 15"
                                                          : "that is not the name of a local account"));
            }

            s.admin[name] = int(*most);
        }

        return true;
    }

    // After schedules(): without a window of its own it keeps to the maintenance window.
    bool restart()
    {
        AgentConfig::Restart& r = m_c.restart;
        r.window = m_c.maintenanceWindow;

        if (!m_o.contains("restart"))
        {
            return true;
        }

        const Json& o = m_o["restart"];
        r.enabled = Value::flag(o["enabled"], false);
        r.deferHours = Value::whole(o["defer_hours"], r.deferHours);
        r.warnMinutes = Value::whole(o["warn_minutes"], r.warnMinutes);

        if (r.deferHours < 0 || r.deferHours > AgentConfig::Restart::kMaxDeferHours)
        {
            return fail("restart.defer_hours must be 0 to 168");
        }

        if (r.warnMinutes < 1 || r.warnMinutes > 120)
        {
            return fail("restart.warn_minutes must be 1 to 120");
        }

        if (!o.contains("window"))
        {
            return true;
        }

        std::string why;
        const auto w = MaintenanceWindow::fromJson(o["window"], &why);

        if (!w)
        {
            return fail("restart.window: " + why);
        }

        r.window = *w;
        return true;
    }

    bool vmImages(const Json& o)
    {
        for (const auto& [name, i] : o.object())
        {
            AgentConfig::Vms::Image image
            {
                Value::str(i["file"], {}),
                Value::str(i["format"], {}),
                Value::str(i["seed"], {}),
                Value::str(i["proxmox"], {})
            };

            const std::string at = "vms.images." + name;

            if (!fleet::Vms::validName(name))
            {
                return fail("vms.images names must be lower-case words");
            }

            if (image.file.empty() && image.proxmox.empty())
            {
                return fail(at + " needs a file, or proxmox");
            }

            if ((!image.file.empty() && !base::Fs::isAbsolute(image.file)) ||
                (!image.seed.empty() && !base::Fs::isAbsolute(image.seed)))
            {
                return fail(at + ".file and .seed must be absolute paths");
            }

            if (image.format.empty())
            {
                image.format = DiskImage::formatOf(image.file);
            }

            if (!image.file.empty() && !DiskImage::knownFormat(image.format))
            {
                return fail(at + ".format must say qcow2, raw, vmdk or vhdx");
            }

            if (!image.proxmox.empty() && !ProxmoxHost::validImage(image.proxmox))
            {
                return fail(at + ".proxmox must be <storage>:import/<file>, a .qcow2, .raw or .vmdk");
            }

            m_c.vms.images[name] = image;
        }

        return true;
    }

    bool vmNetworks(const Json& o)
    {
        for (const auto& [name, n] : o.object())
        {
            AgentConfig::Vms::Network net
            {
                Value::str(n["fusion"], {}),
                Value::str(n["utm"], {}),
                Value::str(n["libvirt"], {}),
                Value::str(n["hyperv"], {}),
                Value::str(n["tart"], {}),
                Value::str(n["virtualbox"], {}),
                Value::str(n["proxmox"], {}),
                Value::str(n["qemu"], {})
            };

            const bool vmnet = net.fusion.starts_with("vmnet") && net.fusion.size() > 5 && net.fusion.size() < 9 &&
                               std::all_of(
                                   net.fusion.begin() + 5, net.fusion.end(),
                                   [](char c)
                                   {
                                       return c >= '0' && c <= '9';
                                   });

            if (!fleet::Vms::validName(name))
            {
                return fail("vms.networks names must be lower-case words");
            }

            if (!net.fusion.empty() && net.fusion != "nat" && net.fusion != "hostonly" && net.fusion != "bridged" &&
                !vmnet)
            {
                return fail("vms.networks." + name + ".fusion must be nat, hostonly, bridged or vmnetN");
            }

            const bool bridged = net.utm.starts_with("bridged:") && Value::name(net.utm.substr(8), 15, "");
            if (!net.utm.empty() && net.utm != "shared" && net.utm != "host" && !bridged)
            {
                return fail("vms.networks." + name + ".utm must be shared, host or bridged:<interface>");
            }

            if (!net.libvirt.empty() && !LibvirtHost::validNetwork(net.libvirt))
            {
                return fail("vms.networks." + name + ".libvirt must be user or bridge:<interface>");
            }

            if (!net.hyperv.empty() && !HyperVHost::validSwitch(net.hyperv))
            {
                return fail("vms.networks." + name + ".hyperv must be a virtual switch's name");
            }

            if (!net.tart.empty() && !TartHost::validNetwork(net.tart))
            {
                return fail("vms.networks." + name + ".tart must be shared, host or bridged:<interface>");
            }

            if (!net.virtualbox.empty() && !VirtualBoxHost::validNetwork(net.virtualbox))
            {
                return fail("vms.networks." + name +
                            ".virtualbox must be nat, or natnetwork:, hostonly:, hostonlynet: or bridged: and a name");
            }

            if (!net.proxmox.empty() && !ProxmoxHost::validNetwork(net.proxmox))
            {
                return fail("vms.networks." + name + ".proxmox must be a bridge, or <bridge>:<vlan tag>");
            }

            if (!net.qemu.empty() && !QemuHost::validNetwork(net.qemu))
            {
                return fail("vms.networks." + name + ".qemu must be user");
            }

            m_c.vms.networks[name] = net;
        }

        return true;
    }

    bool vmLimits(const Json& o)
    {
        AgentConfig::Vms& v = m_c.vms;
        v.maxVms = Value::whole(o["max_vms"], v.maxVms);
        v.maxMemoryMib = Value::whole(o["max_memory_mib"], v.maxMemoryMib);
        v.maxDiskGib = Value::whole(o["max_disk_gib"], v.maxDiskGib);
        v.maxCpus = Value::whole(o["max_cpus"], v.maxCpus);

        if (v.maxVms < 1 || v.maxVms > 64 || v.maxMemoryMib < 512 || v.maxDiskGib < 4 || v.maxCpus < 1)
        {
            return fail(
                "vms limits: max_vms 1 to 64, max_memory_mib at least 512, max_disk_gib at least 4, max_cpus at least 1");
        }

        v.pictures = Value::flag(o["pictures"], v.pictures);
        v.copyAny = Value::flag(o["copy_any"], v.copyAny);
        v.maxSnapshots = Value::whole(o["max_snapshots"], v.maxSnapshots);
        v.maxSnapshotGib = Value::whole(o["max_snapshot_gib"], v.maxSnapshotGib);

        if (v.maxSnapshots < 0 || v.maxSnapshots > 16 || v.maxSnapshotGib < 1)
        {
            return fail("vms limits: max_snapshots 0 to 16, max_snapshot_gib at least 1");
        }

        v.vmcli = Value::str(o["vmcli"], v.vmcli);
        v.vmrun = Value::str(o["vmrun"], v.vmrun);

        if (!base::Fs::isAbsolute(v.vmcli) || !base::Fs::isAbsolute(v.vmrun))
        {
            return fail("vms.vmcli and vms.vmrun must be absolute paths");
        }

        v.virsh = Value::str(o["virsh"], v.virsh);
        v.qemuImg = Value::str(o["qemu_img"], DiskImage::defaultTool());
        v.powershell = Value::str(o["powershell"], v.powershell);

        if (!base::Fs::isAbsolute(v.virsh) || !base::Fs::isAbsolute(v.qemuImg))
        {
            return fail("vms.virsh and vms.qemu_img must be absolute paths");
        }

        if (!v.powershell.empty() && !base::Fs::isAbsolute(v.powershell))
        {
            return fail("vms.powershell must be an absolute path");
        }

        v.tart = Value::str(o["tart"], v.tart);
        v.vboxmanage = Value::str(o["vboxmanage"], v.vboxmanage);
        v.qemu = Value::str(o["qemu"], QemuHost::defaultFolder());

        if (!base::Fs::isAbsolute(v.qemu))
        {
            return fail("vms.qemu must be an absolute path");
        }

        if (!base::Fs::isAbsolute(v.tart) || (!v.vboxmanage.empty() && !base::Fs::isAbsolute(v.vboxmanage)))
        {
            return fail("vms.tart and vms.vboxmanage must be absolute paths");
        }

        return true;
    }

    bool netboot()
    {
        m_c.netboot.workDir = m_c.stateDir + "-netboot";

        if (!m_o.contains("netboot"))
        {
            return true;
        }

        std::string why;
        return NetbootConfig::read(m_o["netboot"], m_c.stateDir, &m_c.netboot, &why) || fail(why);
    }

    bool nearby()
    {
        std::string why;
        return !m_o.contains("nearby") || NearbyConfig::read(m_o["nearby"], &m_c.nearby, &why) || fail(why);
    }

    bool policy()
    {
        m_c.policyRepo = RepoRef::parse(Value::str(m_o["policy_repo"]));

        if (m_c.source.kind == "github" && !m_c.policyRepo.isValid())
        {
            return fail("policy_repo must be 'owner/repo'");
        }

        m_c.policyPath = Value::str(m_o["policy_path"], m_c.policyPath);
        m_c.policyRef = Value::str(m_o["policy_ref"], m_c.policyRef);

        if (m_o.contains("min_policy_serial"))
        {
            const auto least = m_o["min_policy_serial"].integer();

            if (!least || *least < 0)
            {
                return fail("min_policy_serial must be a whole number, 0 or more");
            }

            m_c.minPolicySerial = *least;
        }

        if (TrustFile::beside(m_c.policyPath) == m_c.policyPath)
        {
            return fail("policy_path can't be the trust file");
        }

        std::string why;
        const auto root = certs::Certificate::parseRootText(Value::str(m_o["root_certificate"]), &why);

        if (!root)
        {
            return fail("root_certificate must be the fleet's root certificate: " + why);
        }

        m_c.rootCertificate = root->der();
        m_c.enrolCode = Value::str(m_o["enrol_code"]);

        if (!m_c.enrolCode.empty() && !EnrolCode::parse(m_c.enrolCode, &why))
        {
            return fail("enrol_code: " + why);
        }

        m_c.machineId = Value::str(m_o["machine_id"], base::Platform::machineId());
        m_c.hostGroups = Value::strings(m_o["host_groups"]);
        m_c.categories = Value::strings(m_o["categories"]);
        m_c.platform = Value::str(m_o["platform"], base::Platform::currentPlatformId());
        return true;
    }

    bool tuning()
    {
        m_c.keepPackages = std::max(1, Value::whole(m_o["keep_packages"], m_c.keepPackages));
        m_c.undoWindowHours = std::max(0, Value::whole(m_o["undo_window_hours"], m_c.undoWindowHours));
        m_c.checkIntervalMinutes = std::max(1, Value::whole(m_o["check_interval_minutes"], m_c.checkIntervalMinutes));
        m_c.jitterPercent = std::clamp(Value::whole(m_o["jitter_percent"], m_c.jitterPercent), 0, 50);
        m_c.deferOnMetered = Value::flag(m_o["defer_on_metered"], m_c.deferOnMetered);
        m_c.installMode = Value::str(m_o["install_mode"], m_c.installMode);

        if (!validMode(m_c.installMode))
        {
            return fail("install_mode must be auto, ask or download-only");
        }

        m_c.maxBytesPerSec = Value::bytes(m_o["max_bytes_per_sec"]);
        return true;
    }

    bool schedules()
    {
        std::string why;

        if (m_o.contains("install_schedule"))
        {
            const auto s = InstallSchedule::fromJson(m_o["install_schedule"], &why);

            if (!s)
            {
                return fail("install_schedule: " + why);
            }

            m_c.installSchedule = *s;
        }

        if (m_o.contains("maintenance_window"))
        {
            const auto w = MaintenanceWindow::fromJson(m_o["maintenance_window"], &why);

            if (!w)
            {
                return fail(why);
            }

            m_c.maintenanceWindow = *w;
        }

        return true;
    }

    bool network()
    {
        std::string why;
        m_c.noProxy = Value::str(m_o["proxy"]) == "none";

        if (m_o.contains("proxy") && !m_c.noProxy)
        {
            const auto px = ProxySpec::parse(Value::str(m_o["proxy"]), &why);

            if (!px)
            {
                return fail(why);
            }

            m_c.proxy = px;
        }

        m_c.ipcName = Value::str(m_o["ipc_name"], base::AppPaths::ipcSocketName(m_c.scope));

        if (const std::string api = Value::str(m_o["github_api"]); !api.empty())
        {
            const auto u = base::Url::parse(api);

            if (!u || (u->scheme() != "https" && !Urls::loopback(*u)))
            {
                return fail("github_api must be an https URL");
            }

            m_c.github.apiBase = u->toString();
        }

        m_c.github.token = Value::str(m_o["github_token"]);
        return true;
    }

    bool selfUpdate()
    {
        m_c.swapHelper = Value::str(m_o["swap_helper"]);
        m_c.selfRestartCommand = Value::strings(m_o["self_restart_command"]);
        m_c.selfStopCommand = Value::strings(m_o["self_stop_command"]);
        return true;
    }

    bool products()
    {
        for (const Json& p : m_o["products"].array())
        {
            if (!product(p))
            {
                return false;
            }
        }

        for (const ProductConfig& pp : m_c.packageProducts)
        {
            for (const ProductConfig& pc : m_c.products)
            {
                if (pc.name == pp.name)
                {
                    return fail(pp.name + ": a product and a package product cannot share a name");
                }
            }
        }

        return true;
    }

    bool product(const Json& p)
    {
        const bool github = m_c.source.kind == "github";
        ProductConfig pc;
        pc.name = Value::str(p["name"]);

        if (p.contains("package"))
        {
            return packageProduct(p, std::move(pc));
        }

        pc.repo = RepoRef::parse(Value::str(p["repo"]));

        if (pc.name.empty() || (github && !pc.repo.isValid()))
        {
            return fail("every product needs a name and a repo ('owner/repo')");
        }

        if (!github && !StaticLayout::validSegment(pc.name))
        {
            return fail("product name '" + pc.name + "' cannot be used in an update server path");
        }

        pc.channel = Value::str(p["channel"], pc.channel);
        pc.installDir = Value::str(p["install_dir"]);
        pc.tagPrefix = Value::str(p["tag_prefix"], pc.tagPrefix);
        pc.healthCheck = Value::strings(p["health_check"]);
        pc.healthCheckTimeoutMs = Value::whole(p["health_check_timeout_ms"], pc.healthCheckTimeoutMs);
        pc.installMode = Value::str(p["install_mode"]);

        if (!pc.installMode.empty() && !validMode(pc.installMode))
        {
            return fail(pc.name + ": install_mode must be auto, ask or download-only");
        }

        if (p.contains("install_schedule"))
        {
            std::string why;
            const auto s = InstallSchedule::fromJson(p["install_schedule"], &why);

            if (!s)
            {
                return fail(pc.name + ": install_schedule: " + why);
            }

            pc.installSchedule = *s;
        }

        pc.self = Value::flag(p["self"], false);
        pc.selfConfirmMs = std::max(1, Value::whole(p["self_confirm_ms"], pc.selfConfirmMs));
        pc.selfSwapTimeoutMs =
            std::max(pc.selfConfirmMs + 1000, Value::whole(p["self_swap_timeout_ms"], pc.selfSwapTimeoutMs));
        m_c.products.push_back(std::move(pc));
        return true;
    }

    // { "name": "vm-tools", "package": {"name": "open-vm-tools"}, "channel": "stable", "health_check": [...] }
    bool packageProduct(const Json& p, ProductConfig pc)
    {
        pc.package = Value::str(p["package"]["name"]);

        if (pc.name.empty() || !StaticLayout::validSegment(pc.name))
        {
            return fail("every product needs a plain name");
        }

        if (p.contains("repo") || p.contains("self"))
        {
            return fail(pc.name + ": a package product has no repo and cannot be the agent itself");
        }

        if (!fleet::Packages::validName(pc.package))
        {
            return fail(pc.name + ": package.name must be a package name");
        }

        if (!m_c.osPackages.enabled)
        {
            return fail(pc.name + ": os_packages is off");
        }

        pc.channel = Value::str(p["channel"], pc.channel);
        pc.healthCheck = Value::strings(p["health_check"]);
        pc.healthCheckTimeoutMs = Value::whole(p["health_check_timeout_ms"], pc.healthCheckTimeoutMs);

        if (p.contains("install_schedule"))
        {
            std::string why;
            const auto s = InstallSchedule::fromJson(p["install_schedule"], &why);

            if (!s)
            {
                return fail(pc.name + ": install_schedule: " + why);
            }

            pc.installSchedule = *s;
        }

        for (const ProductConfig& o : m_c.packageProducts)
        {
            if (o.name == pc.name || o.package == pc.package)
            {
                return fail(pc.name + ": a package product's name and package must be unique");
            }
        }

        m_c.packageProducts.push_back(std::move(pc));
        return true;
    }

    const Json& m_o;
    AgentConfig m_c;
    std::string m_error;
};

} // namespace

// Anything but an object reads as an empty one (and then fails for what is missing).
std::optional<AgentConfig> AgentConfig::fromJson(std::string_view json, std::string* error)
{
    std::string why;
    const auto doc = Json::parse(json, &why);

    if (!doc)
    {
        if (error)
        {
            *error = "config is not valid JSON: " + why;
        }

        return std::nullopt;
    }

    const Json root = doc->isObject() ? *doc : Json(Json::Object{});
    return ConfigReader(root).read(error);
}

std::vector<std::string> AgentConfig::audiences() const
{
    std::vector<std::string> all = hostGroups;
    all.insert(all.end(), categories.begin(), categories.end());
    return all;
}

const std::string& AgentConfig::Vms::Network::on(const std::string& hypervisor) const
{
    static const std::string none;

    if (hypervisor == "fusion")
    {
        return fusion;
    }

    if (hypervisor == "utm")
    {
        return utm;
    }

    if (hypervisor == "libvirt")
    {
        return libvirt;
    }

    if (hypervisor == "hyperv")
    {
        return hyperv;
    }

    if (hypervisor == "tart")
    {
        return tart;
    }

    if (hypervisor == "virtualbox")
    {
        return virtualbox;
    }

    if (hypervisor == "qemu")
    {
        return qemu;
    }

    return hypervisor == "proxmox" ? proxmox : none;
}

} // namespace updraft::agent
