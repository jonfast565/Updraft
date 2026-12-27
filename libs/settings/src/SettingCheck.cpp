#include "updraft/settings/SettingCheck.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/fleet/Vms.h"
#include "updraft/fleet/Wake.h"
#include "updraft/model/InstallSchedule.h"
#include "updraft/settings/SettingShape.h"
#ifndef UPDRAFT_SETTINGS_PLAIN // the old clients have neither these libraries nor the settings they check
#include "updraft/base/Idn.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/github/Release.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/manage/Items.h"
#endif

#include <algorithm>
#include <functional>
#include <map>

namespace updraft::settings
{

using base::Json;
using base::Text;
using base::Url;

namespace
{

bool digit(char c)
{
    return c >= '0' && c <= '9';
}

bool letter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool drive(std::string_view p)
{
    return p.size() > 2 && letter(p[0]) && p[1] == ':' && (p[2] == '\\' || p[2] == '/');
}

bool share(std::string_view p)
{
    return p.size() > 2 && p[0] == '\\' && p[1] == '\\' && p[2] != '\\';
}

constexpr const char* kPath = "The whole path, such as /var/log or C:\\Logs.";

// Numeric addresses, as the agent's own functions of the system take them.
class Numeric
{
public:
    static bool four(const std::string& t, bool* any)
    {
        const auto parts = Text::split(t, '.');
        *any = t == "0.0.0.0";
        return parts.size() == 4 && std::all_of(parts.begin(), parts.end(),
                                                [](const std::string& p)
                                                {
                                                    return !p.empty() && p.size() <= 3 &&
                                                           std::all_of(p.begin(), p.end(), digit) &&
                                                           (p.size() == 1 || p[0] != '0') && std::stoi(p) <= 255;
                                                });
    }

    static bool six(const std::string& t, bool* any)
    {
        const std::size_t gap = t.find("::");

        if (gap != std::string::npos && t.find("::", gap + 1) != std::string::npos)
        {
            return false;
        }

        std::vector<int> head, tail;
        bool good = groups(gap == std::string::npos ? t : t.substr(0, gap), &head);

        if (gap != std::string::npos)
        {
            good = good && groups(t.substr(gap + 2), &tail);
        }

        const std::size_t count = head.size() + tail.size();
        if (!good || (gap == std::string::npos ? count != 8 : count > 7))
        {
            return false;
        }

        head.resize(8 - tail.size());
        head.insert(head.end(), tail.begin(), tail.end());
        const bool nothing = std::all_of(head.begin(), head.begin() + 5,
                                         [](int g)
                                         {
                                             return g == 0;
                                         }) &&
                             head[6] == 0 && head[7] == 0;
        *any = nothing && (head[5] == 0 || head[5] == 0xffff);
        return true;
    }

private:
    static bool groups(const std::string& t, std::vector<int>* out)
    {
        if (t.empty())
        {
            return true;
        }

        const auto parts = Text::split(t, ':');
        for (std::size_t i = 0; i < parts.size(); ++i)
        {
            const std::string& p = parts[i];

            bool ignored = false;
            if (i + 1 == parts.size() && four(p, &ignored))
            {
                const auto n = Text::split(p, '.');
                out->push_back(std::stoi(n[0]) * 256 + std::stoi(n[1]));
                out->push_back(std::stoi(n[2]) * 256 + std::stoi(n[3]));
                continue;
            }

            const bool hex = !p.empty() && p.size() <= 4 &&
                             std::all_of(p.begin(), p.end(),
                                         [](char c)
                                         {
                                             return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
                                         });
            if (!hex)
            {
                return false;
            }

            out->push_back(std::stoi(p, nullptr, 16));
        }

        return true;
    }
};

std::string program(const std::string& t)
{
    return SettingCheck::path(t);
}

std::string service(const std::string& t)
{
#ifndef UPDRAFT_SETTINGS_PLAIN
    if (manage::Limits::serviceName(t))
    {
        return {};
    }
#else
    if (!t.empty() && t.size() <= 200 && t[0] != '-' && t.find_first_of("/\\") == std::string::npos)
    {
        return {};
    }
#endif

    return "One line of at most 200 characters.";
}

std::string api(const std::string& t)
{
    const auto u = Url::parse(t);
    const bool here = u && (u->host() == "127.0.0.1" || u->host() == "localhost");
    return u && u->userInfo().empty() && (u->scheme() == "https" || here) ? "" : "An https address.";
}

std::string interfaceName(const std::string& t)
{
    return t.size() <= 15 && SettingCheck::word(t, "._-", 15, "._-") ? ""
                                                                     : "The name of a network interface, such as en0.";
}

} // namespace

std::string SettingCheck::sentence(std::string why)
{
    if (why.empty())
    {
        return why;
    }

    if (why[0] >= 'a' && why[0] <= 'z')
    {
        why[0] = char(why[0] - 'a' + 'A');
    }

    return why + '.';
}

bool SettingCheck::word(std::string_view t, std::string_view more, std::size_t most, std::string_view first)
{
    if (t.empty() || t.size() > most)
    {
        return false;
    }

    if (!letter(t[0]) && !digit(t[0]) && first.find(t[0]) == std::string_view::npos)
    {
        return false;
    }

    return std::all_of(t.begin(), t.end(),
                       [&](char c)
                       {
                           return letter(c) || digit(c) || more.find(c) != std::string_view::npos;
                       });
}

bool SettingCheck::absolute(const std::string& p)
{
    return p.starts_with('/') || drive(p) || share(p);
}

std::string SettingCheck::path(const std::string& p)
{
    return absolute(p) ? "" : kPath;
}

// The parser reads paths as the system it runs on does, so a Windows path is shown to it in the other spelling.
std::string SettingCheck::pattern(const std::string& p)
{
#ifndef UPDRAFT_SETTINGS_PLAIN
    std::string plain = p;

    if (drive(p) || share(p))
    {
        plain = "/" + Text::replaceAll(p.substr(drive(p) ? 3 : 2), "\\", "/");
    }

    return absolute(p) && bundle::OwnFile::validPattern(plain) ? ""
                                                               : "The whole path, with * and ? in the file name alone.";
#else
    (void)p;
    return {}; // legacy::Config knows how paths are written there
#endif
}

std::string SettingCheck::time(const std::string& t)
{
    return MaintenanceWindow::fromJson(Json().set("start", t).set("end", "00:00"), nullptr) ? "" : "A time like 22:00.";
}

std::string SettingCheck::moment(const std::string& t)
{
    return InstallSchedule::parseTime(t) ? "" : "A date and time like 2026-12-20T02:00.";
}

std::string SettingCheck::address(const std::string& t)
{
    bool any = false;
    return (Numeric::four(t, &any) || Numeric::six(t, &any)) && !any ? "" : "One IP address of that machine.";
}

std::string SettingCheck::ipv4(const std::string& t)
{
    bool any = false;
    return Numeric::four(t, &any) ? "" : "An address like 192.168.1.10.";
}

std::string SettingCheck::peer(const std::string& t)
{
    const auto u = Url::parse(t);
    const bool plain = u && (u->scheme() == "http" || u->scheme() == "https") && !u->host().empty() &&
                       u->userInfo().empty() && (u->path().empty() || u->path() == "/") && !u->hasQuery() &&
                       !u->hasFragment() && u->port() != 0;
    return plain ? "" : "An address like http://10.0.0.5:8071.";
}

std::string SettingCheck::repo(const std::string& t)
{
#ifndef UPDRAFT_SETTINGS_PLAIN
    if (RepoRef::parse(t).isValid())
    {
        return {};
    }
#endif

    return "As owner/name.";
}

std::string SettingCheck::source(const std::string& t)
{
    const auto u = Url::parse(t);

    if (u && !u->userInfo().empty())
    {
        return "Without a user name or password.";
    }

    const bool here = u && u->scheme() == "http" && (u->host() == "127.0.0.1" || u->host() == "localhost");
    return u && (u->scheme() == "https" || u->scheme() == "file" || here) && !u->hasQuery() && !u->hasFragment()
               ? ""
               : "An https address, without ? or #.";
}

std::string SettingCheck::host(const std::string& t)
{
#ifndef UPDRAFT_SETTINGS_PLAIN
    const auto ascii = base::Idn::toAscii(t);
    if (ascii && word(*ascii, ".-", 253, ".-"))
    {
        return {};
    }
#else
    if (word(t, ".-", 253, ".-"))
    {
        return {};
    }
#endif

    return "A host name, without https, port or path.";
}

std::string SettingCheck::segment(const std::string& t)
{
#ifndef UPDRAFT_SETTINGS_PLAIN
    return StaticLayout::validSegment(t) ? "" : "A name without / \\ ? # and %.";
#else
    return !t.empty() && t.size() <= 80 && t.find_first_of("/\\?#%:*\"<>|") == std::string::npos
               ? ""
               : "A name that can be a folder's name.";
#endif
}

std::string SettingCheck::text(const std::string& path, const std::string& one, SettingsFor whom)
{
    if (whom == SettingsFor::OldClients && path == "source.url")
    {
        return {}; // legacy::Address says it
    }

    using Rule = std::function<std::string(const std::string&)>;

    static const std::map<std::string, Rule> rules
    {
        {
            "source.url",
            &SettingCheck::source
        },
        {
            "policy_repo",
            &SettingCheck::repo
        },
        {
            "downloads.hosts",
            &SettingCheck::host
        },
        {
            "downloads.dir",
            &SettingCheck::path
        },
        {
            "terminal.shell",
            &program
        },
        {
            "vms.dir",
            &SettingCheck::path
        },
        {
            "vms.vmcli",
            &program
        },
        {
            "vms.vmrun",
            &program
        },
        {
            "vms.virsh",
            &program
        },
        {
            "vms.qemu_img",
            &program
        },
        {
            "vms.powershell",
            &program
        },
        {
            "vms.tart",
            &program
        },
        {
            "vms.qemu",
            &program
        },
        {
            "vms.vboxmanage",
            &program
        },
        {
            "netboot.dnsmasq",
            &program
        },
        {
            "netboot.work_dir",
            &SettingCheck::path
        },
        {
            "netboot.interface",
            &interfaceName
        },
        {
            "netboot.address",
            &SettingCheck::ipv4
        },
        {
            "netboot.serve_as",
            &SettingCheck::ipv4
        },
        {
            "netboot.netmask",
            &SettingCheck::ipv4
        },
        {
            "netboot.router",
            &SettingCheck::ipv4
        },
        {
            "netboot.dns",
            &SettingCheck::ipv4
        },
        {
            "github_api",
            &api
        },
        {
            "self_service.services",
            &service
        },
        {
            "report.wake.network",
            [](const std::string& t)
            {
                return std::string(fleet::Wake::validNetwork(t) ? "" : "1 to 40 letters, digits, . _ or -.");
            }
        },
        {
            "vms.hypervisors",
            [](const std::string& t)
            {
                return fleet::Vms::knownHypervisor(t) ? std::string() : "One of " + fleet::Vms::hypervisorList() + ".";
            }
        },
        {
            "scripts.interpreters",
            [](const std::string& t)
            {
                return std::string(fleet::ScriptLanguages::find(t) ? "" : "No script language is called that.");
            }
        }
    };

    const auto it = rules.find(path);
    return it == rules.end() ? std::string() : it->second(one);
}

std::string SettingCheck::value(const std::string& path, const Json& v, SettingsFor whom)
{
    if (const SettingShape* shape = SettingShape::of(path, whom))
    {
        return shape->problem(v);
    }

    for (const Json& one : v.array())
    {
        if (const std::string why = text(path, one.asString(), whom); !why.empty())
        {
            return why;
        }
    }

    return v.isString() ? text(path, v.asString(), whom) : std::string();
}

std::vector<std::string> SettingCheck::known(const SettingsSchema::Entry& e)
{
    const std::string path = e.path;
    return path == "vms.hypervisors"        ? fleet::Vms::hypervisors()
           : path == "scripts.interpreters" ? fleet::ScriptLanguages::ids()
                                            : e.choices;
}

std::vector<std::string> SettingCheck::choices(const SettingsSchema::Entry& e, SettingsFor whom)
{
    std::vector<std::string> all = e.choices;

    if (whom == SettingsFor::OldClients && std::string_view(e.path) == "install_mode")
    {
        std::erase(all, "download-only");
    }

    return all;
}

std::string SettingCheck::hint(const std::string& path, SettingsFor whom)
{
    if (whom == SettingsFor::OldClients && path == "source.url")
    {
        return "A folder or a server: file:///..., http://... or gopher://...";
    }

    if (whom == SettingsFor::OldClients && path == "self_service.services")
    {
        return "As this computer calls them.";
    }

    static const std::map<std::string, const char*> hints
    {
        {
            "max_bytes_per_sec",
            "0: no limit."
        },
        {
            "source.url",
            "The https address of an update server."
        },
        {
            "policy_repo",
            "As owner/name."
        },
        {
            "self_service.services",
            "As the machine calls them. Services and logs on a machine has them to choose from."
        },
        {
            "downloads.hosts",
            "Host names, without https."
        },
        {
            "terminal.shell",
            "The whole path of a program there."
        },
        {
            "min_policy_serial",
            "An older policy is never taken, whoever approved it."
        },
        {
            "policy_path",
            "“channels.json” when empty."
        },
        {
            "github_api",
            "Only for GitHub on a server of your own."
        },
        {
            "machine_id",
            "Empty: the system's own."
        },
        {
            "source.authorization",
            "Sent as the Authorization header, such as “Bearer …”."
        },
        {
            "github_token",
            "For repositories that are not public."
        },
        {
            "netboot.address",
            "This computer's address on that network."
        },
        {
            "netboot.serve_as",
            "Empty: the same address."
        },
        {
            "netboot.router",
            "Empty: this computer."
        },
        {
            "netboot.dns",
            "None: the router."
        },
        {
            "netboot.agent_config",
            "A file saved in the console: Machines, Joining, New code…."
        },
        {
            "applications",
            "Empty: the system's own."
        }
    };

    const auto it = hints.find(path);
    return it == hints.end() ? std::string() : it->second;
}

} // namespace updraft::settings
