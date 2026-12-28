#include "ConfigReader.h"

#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/DiskImage.h"
#include "updraft/agent/HyperVHost.h"
#include "updraft/agent/LibvirtHost.h"
#include "updraft/agent/ProductConfig.h"
#include "updraft/agent/ProxmoxHost.h"
#include "updraft/agent/QemuHost.h"
#include "updraft/agent/TartHost.h"
#include "updraft/agent/VirtualBoxHost.h"
#include "updraft/agent/WakeLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Idn.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/certs/Certificate.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/fleet/Collect.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/fleet/ManageGrant.h"
#include "updraft/fleet/Packages.h"
#include "updraft/fleet/Script.h"
#include "updraft/fleet/TerminalGrant.h"
#include "updraft/fleet/Wake.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/manage/Limits.h"
#include "updraft/model/EnrolCode.h"
#include "updraft/model/SettingsKeeper.h"
#include "Urls.h"
#include "Value.h"

#include <algorithm>

namespace updraft::agent
{

std::optional<AgentConfig> ConfigReader::read(std::string* error)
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

bool ConfigReader::scope()
{
    const std::string text = Value::str(m_o["scope"], "system");

    if (text != "system" && text != "user")
    {
        return fail("scope must be 'system' or 'user'");
    }

    m_c.scope = text == "user" ? Scope::User : Scope::System;

    std::string bad;

    SettingsKeeper::locksOf(m_o, &bad);

    if (!bad.empty())
    {
        return fail(bad);
    }

    m_c.stateDir = Value::str(m_o["state_dir"], base::AppPaths::stateDir(m_c.scope));
    return true;
}

bool ConfigReader::source()
{
    if (!m_o.contains("source"))
    {
        return true;
    }

    const base::Json& so = m_o["source"];

    m_c.source.kind = Value::str(so["kind"], m_c.source.kind);

    if (m_c.source.kind != "github" && m_c.source.kind != "https")
    {
        return fail("source.kind must be 'github' or 'https'");
    }

    if (m_c.source.kind != "https")
    {
        return true;
    }

    const auto url = base::Url::parse(Value::str(so["url"]));

    // credentials go in "authorization", never in the URL (which is shown in status and logs)
    if (url && !url->userInfo().empty())
    {
        return fail("source.url must not contain a user name or password; use source.authorization");
    }

    if (!url || !(url->scheme() == "https" || url->scheme() == "file" || Urls::loopbackHttp(*url)) || url->hasQuery() ||
        url->hasFragment())
    {
        return fail("source.url must be an https URL (or file:/// for a local mirror), without ?query or #fragment");
    }

    m_c.source.url = url->toString();
    m_c.source.authorization = Value::str(so["authorization"]);

    if (!Value::oneLine(m_c.source.authorization))
    {
        return fail("source.authorization must be a single line");
    }

    return true;
}

bool ConfigReader::readLive(const base::Json& v, AgentConfig::Report* r)
{
    if (!v.isArray())
    {
        r->live = Value::flag(v, false);
        return v.isNull() || v.isBool();
    }

    r->live = v.size() > 0;
    r->liveTransports.clear();

    for (const base::Json& n : v.array())
    {
        const auto name = live::Transports::fromName(n.asString());

        if (!name)
        {
            return false;
        }

        r->liveTransports.push_back(*name);
    }

    return true;
}

bool ConfigReader::report()
{
    if (!m_o.contains("report"))
    {
        return true;
    }

    const base::Json& ro = m_o["report"];
    const auto url = base::Url::parse(Value::str(ro["url"]));

    if (url && !url->userInfo().empty())
    {
        return fail("report.url must not contain a user name or password");
    }

    if (!url || !(url->scheme() == "https" || Urls::loopbackHttp(*url)))
    {
        return fail("report.url must be an https URL");
    }

    AgentConfig::Report& report = m_c.report;
    report.url = url->toString();
    report.state = Value::flag(ro["state"], true);
    report.telemetry = Value::flag(ro["telemetry"], false);
    report.posture = Value::flag(ro["posture"], false);
    report.disks = Value::flag(ro["disks"], false);
    report.accounts = Value::flag(ro["accounts"], false);
    report.identify = Value::flag(ro["identify"], false);
    report.details = Value::flag(ro["details"], report.identify);
    report.commands = Value::flag(ro["commands"], false);

    if (!readLive(ro["live"], &report))
    {
        return fail("report.live must be true, false or a list of \"websocket\", \"sse\" and \"poll\"");
    }

    if (report.live && !report.commands)
    {
        return fail("report.live needs report.commands");
    }

    if (report.live && WakeLine::urlFor(report.url).empty())
    {
        return fail("report.live needs a report.url that ends in /v1/report");
    }

    report.installLogs = Value::flag(ro["install_logs"], false);
    report.software = Value::flag(ro["software"], false);
    report.requests = Value::flag(ro["requests"], false);

    if (ro.contains("wake"))
    {
        report.wakeNetwork = ro["wake"]["network"].asString();

        if (!fleet::Wake::validNetwork(report.wakeNetwork))
        {
            return fail("report.wake.network must be a name of 1 to 40 letters, digits, . _ or -");
        }
    }

    report.label = Value::str(ro["label"]);

    if (base::Text::utf16Length(report.label) > 60 || report.label.find('\n') != std::string::npos)
    {
        return fail("report.label must be one line of at most 60 characters");
    }

    return true;
}

bool ConfigReader::external()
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

bool ConfigReader::scripts()
{
    if (!m_o.contains("scripts"))
    {
        return true;
    }

    const base::Json& so = m_o["scripts"];
    AgentConfig::Scripts& sc = m_c.scripts;
    sc.enabled = Value::flag(so["enabled"], false);

    const auto& known = fleet::Script::interpreters();
    for (const std::string& i : Value::strings(so["interpreters"]))
    {
        if (std::ranges::find(known, i) == known.end())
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

bool ConfigReader::downloads()
{
    AgentConfig::Downloads& downloads = m_c.downloads;
    downloads.dir = m_c.stateDir + "/downloads";

    if (!m_o.contains("downloads"))
    {
        return true;
    }

    const base::Json& dl = m_o["downloads"];

    downloads.enabled = Value::flag(dl["enabled"], false);

    const std::string dir = Value::str(dl["dir"], {});

    if (!dir.empty() && !base::Fs::isAbsolute(dir))
    {
        return fail("downloads.dir must be an absolute path");
    }

    if (!dir.empty())
    {
        downloads.dir = dir;
    }

    for (const std::string& h : Value::strings(dl["hosts"]))
    {
        const auto ascii = base::Idn::toAscii(h);

        if (!ascii || !Value::name(*ascii, 253, ".-"))
        {
            return fail("downloads.hosts must be host names (no scheme, port or path)");
        }

        downloads.hosts.push_back(*ascii);
    }

    const int gib = Value::whole(dl["max_gib"], downloads.maxGib);

    if (gib < 1 || gib > 64)
    {
        return fail("downloads.max_gib must be 1 to 64");
    }

    downloads.maxGib = gib;
    return true;
}

bool ConfigReader::wake()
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

bool ConfigReader::validPatterns(const std::vector<std::string>& paths)
{
    const auto isValid = [](const std::string& path)
    {
        return bundle::OwnFile::validPattern(path);
    };

    return std::ranges::all_of(paths, isValid);
}

bool ConfigReader::collect()
{
    if (!m_o.contains("collect"))
    {
        return true;
    }

    const base::Json& collect = m_o["collect"];
    AgentConfig::Collect& settings = m_c.collect;
    settings.enabled = Value::flag(collect["enabled"], false);
    settings.maxKib = Value::whole(collect["max_kib"], settings.maxKib);

    if (settings.maxKib < 16 || settings.maxKib > AgentConfig::Collect::kMostKib)
    {
        return fail("collect.max_kib must be 16 to 2900");
    }

    if (collect["entries"].size() > 64)
    {
        return fail("collect.entries: at most 64");
    }

    for (const auto& [name, patterns] : collect["entries"].object())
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

        if (!validPatterns(paths))
        {
            return fail("collect.entries." + name + ": absolute paths only, with * and ? in the file name alone");
        }

        settings.entries[name] = paths;
    }

    return true; // on without a list allows nothing: the list is a person's to sign and may come later
}

bool ConfigReader::osPackages()
{
    AgentConfig::OsPackages& packages = m_c.osPackages;

    m_c.guestTools.autoInstall = Value::flag(m_o["guest_tools"]["auto"], false);

    if (!m_o.contains("os_packages"))
    {
        return true;
    }

    const base::Json& osPackages = m_o["os_packages"];

    packages.enabled = Value::flag(osPackages["enabled"], true);
    packages.manager = Value::str(osPackages["manager"], packages.manager);
    packages.remove = Value::flag(osPackages["remove"], true);
    packages.upgrade = Value::flag(osPackages["upgrade"], false);

    static const std::vector<std::string> managers =
    {
        "auto", "apt", "dnf", "yum", "zypper", "brew", "winget", "pkgman"
    };

    if (std::ranges::find(managers, packages.manager) == managers.end())
    {
        return fail("os_packages.manager must be auto, apt, dnf, yum, zypper, brew, winget or pkgman");
    }

    const int minutes = Value::whole(osPackages["timeout_minutes"], packages.timeoutMinutes);

    if (minutes < 1 || minutes > 24 * 60)
    {
        return fail("os_packages.timeout_minutes must be 1 to 1440");
    }

    packages.timeoutMinutes = minutes;
    return true;
}

bool ConfigReader::osUpdates()
{
    const base::Json& osUpdates = m_o["os_updates"];

    m_c.osUpdates.enabled = Value::flag(osUpdates["enabled"], false);

    const int minutes = Value::whole(osUpdates["timeout_minutes"], m_c.osUpdates.timeoutMinutes);

    if (minutes < 1 || minutes > 24 * 60)
    {
        return fail("os_updates.timeout_minutes must be 1 to 1440");
    }

    m_c.osUpdates.timeoutMinutes = minutes;
    m_c.osUpdates.hold = Value::flag(osUpdates["hold"], false);
    m_c.osUpdates.maxHoldDays = Value::whole(osUpdates["max_hold_days"], m_c.osUpdates.maxHoldDays);

    if (m_c.osUpdates.maxHoldDays < 1 || m_c.osUpdates.maxHoldDays > 365)
    {
        return fail("os_updates.max_hold_days must be 1 to 365");
    }

    return true;
}

bool ConfigReader::vms()
{
    AgentConfig::Vms& vms = m_c.vms;
    vms.dir = m_c.stateDir + "/vms";

    if (!m_o.contains("vms"))
    {
        return true;
    }

    const base::Json& json = m_o["vms"];

    vms.enabled = Value::flag(json["enabled"], false);

    for (const std::string& h : Value::strings(json["hypervisors"]))
    {
        if (!fleet::Vms::knownHypervisor(h))
        {
            return fail("vms.hypervisors may list " + fleet::Vms::hypervisorList());
        }

        vms.hypervisors.push_back(h);
    }

    const std::string dir = Value::str(json["dir"], {});

    if (!dir.empty() && !base::Fs::isAbsolute(dir))
    {
        return fail("vms.dir must be an absolute path");
    }

    if (!dir.empty())
    {
        vms.dir = dir;
    }

    for (const auto& [name, t] : json["templates"].object())
    {
        if (!fleet::Vms::validName(name) || !t.isString() || t.asString().empty())
        {
            return fail("vms.templates maps names to a .vmx or .vhdx path, a VM's name or its Proxmox number");
        }

        vms.templates[name] = t.asString();
    }

    return vmImages(json["images"]) && vmNetworks(json["networks"]) && vmLimits(json) && proxmox(json["proxmox"]);
}

bool ConfigReader::proxmox(const base::Json& o)
{
    AgentConfig::Vms& vms = m_c.vms;

    const bool used = std::ranges::find(vms.hypervisors, "proxmox") != vms.hypervisors.end();
    if (!o.isObject())
    {
        return !used || fail("vms.proxmox must say which server to use");
    }

    AgentConfig::Vms::Proxmox& proxmox = vms.proxmox;
    const auto url = base::Url::parse(Value::str(o["url"]));

    const bool plain = url && url->userInfo().empty() && !url->hasQuery() && !url->hasFragment() &&
                       (url->path().empty() || url->path() == "/");
    if (!plain || !(url->scheme() == "https" || Urls::loopbackHttp(*url)))
    {
        return fail("vms.proxmox.url must be https://<host>:8006 and nothing more");
    }

    proxmox.url = url->toString();

    if (proxmox.url.ends_with('/'))
    {
        proxmox.url.pop_back();
    }

    proxmox.node = Value::str(o["node"]);
    proxmox.storage = Value::str(o["storage"]);
    proxmox.pool = Value::str(o["pool"]);
    proxmox.caFile = Value::str(o["ca_file"]);
    proxmox.token = Value::str(o["token"]);

    if (!ProxmoxApi::validId(proxmox.node) || !ProxmoxApi::validId(proxmox.storage))
    {
        return fail("vms.proxmox needs the names of a node and a storage");
    }

    if (!proxmox.pool.empty() && !ProxmoxApi::validId(proxmox.pool))
    {
        return fail("vms.proxmox.pool must be a pool's name");
    }

    if (!proxmox.caFile.empty() && !base::Fs::isAbsolute(proxmox.caFile))
    {
        return fail("vms.proxmox.ca_file must be an absolute path");
    }

    return ProxmoxApi::validToken(proxmox.token) || fail("vms.proxmox.token must be user@realm!name=secret");
}

bool ConfigReader::desktop()
{
    const base::Json& desktop = m_o["desktop"];
    AgentConfig::Desktop& otherDesktop = m_c.desktop;
    otherDesktop.enabled = Value::flag(desktop["enabled"], false);
    otherDesktop.control = Value::flag(desktop["control"], false);
    otherDesktop.macros = Value::flag(desktop["macros"], false);
    otherDesktop.ask = Value::flag(desktop["ask"], true);
    otherDesktop.holdInput = Value::flag(desktop["hold_input"], true);
    otherDesktop.unattended = Value::flag(desktop["unattended"], false);
    otherDesktop.maxMinutes = Value::whole(desktop["max_minutes"], otherDesktop.maxMinutes);
    otherDesktop.maxFps = Value::whole(desktop["max_fps"], otherDesktop.maxFps);

    if (otherDesktop.maxMinutes < 1 || otherDesktop.maxMinutes > fleet::DesktopGrant::kMaxMinutes)
    {
        return fail("desktop.max_minutes must be 1 or more");
    }

    if (otherDesktop.maxFps < 1 || otherDesktop.maxFps > 60)
    {
        return fail("desktop.max_fps must be 1 to 60");
    }

    return true;
}

bool ConfigReader::terminal()
{
    const base::Json& terminal = m_o["terminal"];
    AgentConfig::Terminal& otherTerminal = m_c.terminal;
    otherTerminal.enabled = Value::flag(terminal["enabled"], false);
    otherTerminal.maxMinutes = Value::whole(terminal["max_minutes"], otherTerminal.maxMinutes);
    otherTerminal.shell = Value::str(terminal["shell"], {});

    if (otherTerminal.maxMinutes < 1 || otherTerminal.maxMinutes > fleet::TerminalGrant::kMaxMinutes)
    {
        return fail("terminal.max_minutes must be 1 or more");
    }

    return otherTerminal.shell.empty() || base::Fs::isAbsolute(otherTerminal.shell) ||
           fail("terminal.shell must be an absolute path");
}

bool ConfigReader::manage()
{
    const base::Json& manage = m_o["manage"];
    AgentConfig::Manage& otherManage = m_c.manage;
    otherManage.enabled = Value::flag(manage["enabled"], false);
    otherManage.control = Value::flag(manage["control"], false);
    otherManage.maxMinutes = Value::whole(manage["max_minutes"], otherManage.maxMinutes);

    return (otherManage.maxMinutes >= 1 && otherManage.maxMinutes <= fleet::ManageGrant::kMaxMinutes) ||
           fail("manage.max_minutes must be 1 or more");
}

bool ConfigReader::selfService(const base::Json& o)
{
    AgentConfig::SelfServe& serve = m_c.selfService;
    serve.health = Value::flag(o["health"], serve.health);
    serve.programs = Value::flag(o["programs"], serve.programs);
    serve.help = Value::flag(o["help"], serve.help);
    serve.services = Value::strings(o["services"]);

    const bool named = std::ranges::all_of(serve.services, &manage::Limits::serviceName);
    if (!named || serve.services.size() > AgentConfig::SelfServe::kMostServices)
    {
        return fail("self_service.services: at most 32 names of services");
    }

    const base::Json& admin = o["admin"];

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

        serve.admin[name] = int(*most);
    }

    return true;
}

bool ConfigReader::restart()
{
    AgentConfig::Restart& restart = m_c.restart;
    restart.window = m_c.maintenanceWindow;

    if (!m_o.contains("restart"))
    {
        return true;
    }

    const base::Json& json = m_o["restart"];

    restart.enabled = Value::flag(json["enabled"], false);
    restart.deferHours = Value::whole(json["defer_hours"], restart.deferHours);
    restart.warnMinutes = Value::whole(json["warn_minutes"], restart.warnMinutes);

    if (restart.deferHours < 0 || restart.deferHours > AgentConfig::Restart::kMaxDeferHours)
    {
        return fail("restart.defer_hours must be 0 to 168");
    }

    if (restart.warnMinutes < 1 || restart.warnMinutes > 120)
    {
        return fail("restart.warn_minutes must be 1 to 120");
    }

    if (!json.contains("window"))
    {
        return true;
    }

    std::string why;
    const auto window = MaintenanceWindow::fromJson(json["window"], &why);

    if (!window)
    {
        return fail("restart.window: " + why);
    }

    restart.window = *window;
    return true;
}

bool ConfigReader::vmImages(const base::Json& o)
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

bool ConfigReader::vmNetworks(const base::Json& o)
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

        const auto matches = [](char c)
        {
            return c >= '0' && c <= '9';
        };

        const bool vmnet = net.fusion.starts_with("vmnet") && net.fusion.size() > 5 && net.fusion.size() < 9 &&
                           std::all_of(net.fusion.begin() + 5, net.fusion.end(), matches);

        if (!fleet::Vms::validName(name))
        {
            return fail("vms.networks names must be lower-case words");
        }

        if (!net.fusion.empty() && net.fusion != "nat" && net.fusion != "hostonly" && net.fusion != "bridged" && !vmnet)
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

bool ConfigReader::vmLimits(const base::Json& o)
{
    AgentConfig::Vms& vms = m_c.vms;
    vms.maxVms = Value::whole(o["max_vms"], vms.maxVms);
    vms.maxMemoryMib = Value::whole(o["max_memory_mib"], vms.maxMemoryMib);
    vms.maxDiskGib = Value::whole(o["max_disk_gib"], vms.maxDiskGib);
    vms.maxCpus = Value::whole(o["max_cpus"], vms.maxCpus);

    if (vms.maxVms < 1 || vms.maxVms > 64 || vms.maxMemoryMib < 512 || vms.maxDiskGib < 4 || vms.maxCpus < 1)
    {
        return fail(
            "vms limits: max_vms 1 to 64, max_memory_mib at least 512, max_disk_gib at least 4, max_cpus at least 1");
    }

    vms.pictures = Value::flag(o["pictures"], vms.pictures);
    vms.copyAny = Value::flag(o["copy_any"], vms.copyAny);
    vms.maxSnapshots = Value::whole(o["max_snapshots"], vms.maxSnapshots);
    vms.maxSnapshotGib = Value::whole(o["max_snapshot_gib"], vms.maxSnapshotGib);

    if (vms.maxSnapshots < 0 || vms.maxSnapshots > 16 || vms.maxSnapshotGib < 1)
    {
        return fail("vms limits: max_snapshots 0 to 16, max_snapshot_gib at least 1");
    }

    vms.vmcli = Value::str(o["vmcli"], vms.vmcli);
    vms.vmrun = Value::str(o["vmrun"], vms.vmrun);

    if (!base::Fs::isAbsolute(vms.vmcli) || !base::Fs::isAbsolute(vms.vmrun))
    {
        return fail("vms.vmcli and vms.vmrun must be absolute paths");
    }

    vms.virsh = Value::str(o["virsh"], vms.virsh);
    vms.qemuImg = Value::str(o["qemu_img"], DiskImage::defaultTool());
    vms.powershell = Value::str(o["powershell"], vms.powershell);

    if (!base::Fs::isAbsolute(vms.virsh) || !base::Fs::isAbsolute(vms.qemuImg))
    {
        return fail("vms.virsh and vms.qemu_img must be absolute paths");
    }

    if (!vms.powershell.empty() && !base::Fs::isAbsolute(vms.powershell))
    {
        return fail("vms.powershell must be an absolute path");
    }

    vms.tart = Value::str(o["tart"], vms.tart);
    vms.vboxmanage = Value::str(o["vboxmanage"], vms.vboxmanage);
    vms.qemu = Value::str(o["qemu"], QemuHost::defaultFolder());

    if (!base::Fs::isAbsolute(vms.qemu))
    {
        return fail("vms.qemu must be an absolute path");
    }

    if (!base::Fs::isAbsolute(vms.tart) || (!vms.vboxmanage.empty() && !base::Fs::isAbsolute(vms.vboxmanage)))
    {
        return fail("vms.tart and vms.vboxmanage must be absolute paths");
    }

    return true;
}

bool ConfigReader::netboot()
{
    m_c.netboot.workDir = m_c.stateDir + "-netboot";

    if (!m_o.contains("netboot"))
    {
        return true;
    }

    std::string why;

    return NetbootConfig::read(m_o["netboot"], m_c.stateDir, &m_c.netboot, &why) || fail(why);
}

bool ConfigReader::policy()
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

bool ConfigReader::tuning()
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

bool ConfigReader::schedules()
{
    std::string why;

    if (m_o.contains("install_schedule"))
    {
        const auto schedule = InstallSchedule::fromJson(m_o["install_schedule"], &why);

        if (!schedule)
        {
            return fail("install_schedule: " + why);
        }

        m_c.installSchedule = *schedule;
    }

    if (m_o.contains("maintenance_window"))
    {
        const auto window = MaintenanceWindow::fromJson(m_o["maintenance_window"], &why);

        if (!window)
        {
            return fail(why);
        }

        m_c.maintenanceWindow = *window;
    }

    return true;
}

bool ConfigReader::network()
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
        const auto url = base::Url::parse(api);

        if (!url || (url->scheme() != "https" && !Urls::loopback(*url)))
        {
            return fail("github_api must be an https URL");
        }

        m_c.github.apiBase = url->toString();
    }

    m_c.github.token = Value::str(m_o["github_token"]);
    return true;
}

bool ConfigReader::isProduct(const std::string& name) const
{
    const auto hasName = [&name](const ProductConfig& product)
    {
        return product.name == name;
    };

    return std::ranges::any_of(m_c.products, hasName);
}

bool ConfigReader::products()
{
    for (const base::Json& p : m_o["products"].array())
    {
        if (!product(p))
        {
            return false;
        }
    }

    for (const ProductConfig& product : m_c.packageProducts)
    {
        if (isProduct(product.name))
        {
            return fail(product.name + ": a product and a package product cannot share a name");
        }
    }

    return true;
}

bool ConfigReader::product(const base::Json& p)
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
        const auto schedule = InstallSchedule::fromJson(p["install_schedule"], &why);

        if (!schedule)
        {
            return fail(pc.name + ": install_schedule: " + why);
        }

        pc.installSchedule = *schedule;
    }

    pc.self = Value::flag(p["self"], false);
    pc.selfConfirmMs = std::max(1, Value::whole(p["self_confirm_ms"], pc.selfConfirmMs));
    pc.selfSwapTimeoutMs =
        std::max(pc.selfConfirmMs + 1000, Value::whole(p["self_swap_timeout_ms"], pc.selfSwapTimeoutMs));
    m_c.products.push_back(std::move(pc));
    return true;
}

bool ConfigReader::packageProduct(const base::Json& p, ProductConfig pc)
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
        const auto schedule = InstallSchedule::fromJson(p["install_schedule"], &why);

        if (!schedule)
        {
            return fail(pc.name + ": install_schedule: " + why);
        }

        pc.installSchedule = *schedule;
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

} // namespace updraft::agent
