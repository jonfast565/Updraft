#include "updraft/settings/LocalSettings.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/settings/SettingCheck.h"

#include <algorithm>
#include <map>

namespace updraft::settings
{

using base::Json;
using base::Url;
using Entry = LocalSettings::Entry;

namespace
{

constexpr auto P = SettingsSchema::Part::Protected;
using T = SettingsSchema::Type;

constexpr const char* kJoined = "Set when this computer joins a fleet.";
constexpr const char* kInstalled = "Set when Updraft is installed.";

Entry one(const char* path, T type, std::int64_t least = 0, std::int64_t most = 0,
          std::vector<std::string> choices = {})
{
    return { { path, P, type, least, most, std::move(choices) }, false, "" };
}

Entry secret(const char* path, T type, std::int64_t most = 0)
{
    return { { path, P, type, 0, most, {} }, true, "" };
}

Entry fixed(const char* path, const char* why)
{
    return { { path, P, T::Text, 0, 2000, {} }, false, why };
}

// http://user:password@host:port and socks5://..., in parts.
class ProxyAddress
{
public:
    static Json parts(const std::string& address)
    {
        if (address.empty())
        {
            return {};
        }

        if (address == "none")
        {
            return Json().set("kind", "none");
        }

        const auto u = Url::parse(address);

        if (!u || u->host().empty())
        {
            return Json().set("kind", "http").set("host", ""); // it is wrong in the file: to be filled in again
        }

        Json o = Json().set("kind", u->scheme()).set("host", u->host());

        if (u->port() >= 0)
        {
            o.set("port", u->port());
        }

        const std::string& info = u->userInfo();
        const std::size_t colon = info.find(':');

        if (const std::string user = Url::percentDecode(info.substr(0, colon)); !user.empty())
        {
            o.set("user", user);
        }

        if (colon != std::string::npos)
        {
            o.set("password", Url::percentDecode(info.substr(colon + 1)));
        }

        return o;
    }

    static std::string address(const Json& o)
    {
        const std::string &kind = o["kind"].asString(), &host = o["host"].asString();

        if (kind == "none")
        {
            return "none";
        }

        std::string who;

        if (o["user"].isString())
        {
            who = encoded(o["user"].asString()) +
                  (o["password"].isString() ? ":" + encoded(o["password"].asString()) : "") + "@";
        }

        const std::string at = host.find(':') == std::string::npos || host.starts_with('[') ? host : "[" + host + "]";
        return kind + "://" + who + at + (o["port"].integer() ? ":" + std::to_string(*o["port"].integer()) : "");
    }

private:
    static std::string encoded(const std::string& s)
    {
        static constexpr char kHex[] = "0123456789ABCDEF";
        std::string out;

        for (const char ch : s)
        {
            const auto c = static_cast<unsigned char>(ch);
            const bool plain = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' ||
                               c == '.' || c == '_' || c == '~';
            if (plain)
            {
                out += ch;
            }
            else
            {
                (out += '%').append({ kHex[c >> 4], kHex[c & 15] });
            }
        }

        return out;
    }
};

} // namespace

const std::vector<Entry>& LocalSettings::entries()
{
    static const std::vector<Entry> all =
    {
        // which fleet, and what this machine is to it
        fixed("report.url", kJoined),
        fixed("root_certificate", kJoined),
        one("machine_id", T::Text, 0, 200),
        // the way to updates
        one("proxy", T::Object),
        secret("source.authorization", T::Text, 4000),
        secret("github_token", T::Text, 1000),
        one("github_api", T::Text, 0, 2000),
        one("policy_path", T::Text, 0, 200),
        one("min_policy_serial", T::Number, 0, std::int64_t(1) << 52),
        // this machine as a boot server
        one("netboot.enabled", T::Flag),
        one("netboot.dhcp", T::Choice, 0, 0, { "dnsmasq", "proxy", "none", "helper" }),
        one("netboot.interface", T::Text, 0, 15),
        one("netboot.address", T::Text, 0, 15),
        one("netboot.serve_as", T::Text, 0, 15),
        one("netboot.netmask", T::Text, 0, 15),
        one("netboot.dhcp_range", T::Object),
        one("netboot.router", T::Text, 0, 15),
        one("netboot.dns", T::Texts),
        one("netboot.lease_minutes", T::Number, 2, 1440),
        one("netboot.http_port", T::Number, 1, 65535),
        one("netboot.ipxe.bios", T::Object),
        one("netboot.ipxe.efi", T::Object),
        one("netboot.ipxe.arm64", T::Object),
        one("netboot.dnsmasq", T::Text, 0, 1000),
        one("netboot.work_dir", T::Text, 0, 1000),
        one("netboot.report_clients", T::Flag),
        secret("netboot.agent_config", T::Object),
        one("netboot.windows", T::Object),
        // the hypervisors' programs, and the Proxmox server
        one("vms.proxmox", T::Object),
        one("vms.vmcli", T::Text, 0, 1000),
        one("vms.vmrun", T::Text, 0, 1000),
        one("vms.virsh", T::Text, 0, 1000),
        one("vms.qemu_img", T::Text, 0, 1000),
        one("vms.powershell", T::Text, 0, 1000),
        one("vms.tart", T::Text, 0, 1000),
        one("vms.qemu", T::Text, 0, 1000),
        one("vms.vboxmanage", T::Text, 0, 1000),
        // old Macs
        one("applications", T::Text, 0, 200),
        // where the agent itself is
        fixed("scope", kInstalled),
        fixed("state_dir", kInstalled),
        fixed("ipc_name", kInstalled),
        fixed("platform", kInstalled),
    };

    return all;
}

const std::vector<LocalSettings::Hidden>& LocalSettings::hidden()
{
    static const std::vector<Hidden> all =
    {
        {
            "locks",
            "every setting says for itself whether the fleet may change it"
        },
        {
            "enrol_code",
            "it is asked for when a computer joins, and used once"
        },
        {
            "swap_helper",
            "for tests and installers"
        },
        {
            "self_restart_command",
            "for tests and installers"
        },
        {
            "self_stop_command",
            "for tests and installers"
        },
    };

    return all;
}

const Entry* LocalSettings::find(std::string_view path)
{
    const auto& all = entries();
    const auto it = std::find_if(all.begin(), all.end(),
                                 [&](const Entry& e)
                                 {
                                     return path == e.schema.path;
                                 });
    return it == all.end() ? nullptr : &*it;
}

const LocalSettings::Schema* LocalSettings::any(std::string_view path)
{
    if (const Entry* e = find(path))
    {
        return &e->schema;
    }

    return SettingsSchema::find(path);
}

std::vector<const LocalSettings::Schema*> LocalSettings::all()
{
    std::vector<const Schema*> out;

    for (const Schema& e : SettingsSchema::entries())
    {
        if (std::string_view(e.path) != "declined")
        {
            out.push_back(&e); // an answer, not a setting
        }
    }

    for (const Entry& e : entries())
    {
        out.push_back(&e.schema);
    }

    return out;
}

LocalSettings::Look LocalSettings::look(std::string_view path)
{
    static const std::map<std::string, Look, std::less<>> all =
    {
        {
            "downloads.dir",
            Look::Folder
        },
        {
            "vms.dir",
            Look::Folder
        },
        {
            "vms.qemu",
            Look::Folder
        },
        {
            "netboot.work_dir",
            Look::Folder
        },
        {
            "applications",
            Look::Folder
        },
        {
            "terminal.shell",
            Look::File
        },
        {
            "netboot.dnsmasq",
            Look::File
        },
        {
            "netboot.agent_config",
            Look::File
        },
        {
            "vms.vmcli",
            Look::File
        },
        {
            "vms.vmrun",
            Look::File
        },
        {
            "vms.virsh",
            Look::File
        },
        {
            "vms.qemu_img",
            Look::File
        },
        {
            "vms.powershell",
            Look::File
        },
        {
            "vms.tart",
            Look::File
        },
        {
            "vms.vboxmanage",
            Look::File
        }
    };

    const auto it = all.find(path);
    return it == all.end() ? Look::No : it->second;
}

namespace
{

// The member of an object that nobody gets to see.
const char* secretIn(std::string_view path)
{
    return path == "proxy"             ? "password"
           : path == "vms.proxmox"     ? "token"
           : path == "netboot.windows" ? "share_password"
                                       : nullptr;
}

}

Json LocalSettings::shown(std::string_view path, const Json& stored)
{
    if (stored.isNull())
    {
        return {};
    }

    if (const Entry* e = find(path); e && e->secret)
    {
        return stored.asString().empty() && !stored.isObject() ? Json() : kept();
    }

    if (path == "report.live" && stored.isArray())
    {
        return stored.size() > 0; // the ways it may take stay in the file
    }

    Json v = path == "proxy" ? ProxyAddress::parts(stored.asString()) : stored;

    if (path == "netboot.dhcp_range" && stored.isArray())
    {
        v = Json().set("first", stored[0].asString()).set("last", stored[1].asString());
    }

    if (const char* key = secretIn(path); key && v.contains(key))
    {
        v.set(key, kept());
    }

    return v;
}

Json LocalSettings::stored(std::string_view path, const Json& given, const Json& before, std::string* why)
{
    const Entry* e = find(path);
    const auto fail = [&](const std::string& reason)
    {
        *why = std::string(path) + ": " + reason;
        return Json();
    };

    if (e && e->secret && isKept(given))
    {
        return before.isNull() ? fail("there is nothing to keep") : before;
    }

    if (path == "report.live" && before.isArray() && before.size() > 0 && given.asBool())
    {
        return before;
    }

    if (path == "proxy")
    {
        Json o = given;

        const Json was = ProxyAddress::parts(before.asString());
        if (isKept(o["password"]))
        {
            o.set("password", was["password"]);
        }

        if (o["user"].asString().empty())
        {
            o.erase("password");
        }

        if (o.contains("password") && !o["password"].isString())
        {
            return fail("there is no password to keep");
        }

        return ProxyAddress::address(o);
    }

    if (path == "netboot.dhcp_range")
    {
        return Json(Json::Array{ given["first"], given["last"] });
    }

    Json v = given;

    if (const char* key = secretIn(path); key && isKept(v[key]))
    {
        if (before[key].isNull())
        {
            return fail(std::string("there is no ") + key + " to keep");
        }

        v.set(key, before[key]);
    }

    return v;
}

std::string LocalSettings::problem(std::string_view path, const Json& given, SettingsFor whom)
{
    const Entry* own = find(path);
    const Schema* e = any(path);

    if (!e)
    {
        return "'" + std::string(path) + "' is no setting";
    }

    if (own && *own->fixed)
    {
        return "'" + std::string(path) + "' can't be changed here";
    }

    if (own && own->secret && isKept(given))
    {
        return {};
    }

    if (const std::string why = SettingsSchema::valueProblem(*e, given); !why.empty())
    {
        return why;
    }

    const std::string why = SettingCheck::value(e->path, given, whom);
    return why.empty() ? why : std::string(path) + ": " + why;
}

} // namespace updraft::settings
