#include "updraft/settings/LocalSettings.h"

#include "ProxyAddress.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/settings/SettingCheck.h"

#include <algorithm>
#include <functional>
#include <map>

namespace updraft::settings
{

using base::Json;
using Entry = LocalSettings::Entry;

namespace
{

constexpr auto P = SettingsSchema::Part::Protected;
using T = SettingsSchema::Type;
constexpr const char* kJoined = "Set when this computer joins a fleet.";
constexpr const char* kInstalled = "Set when Updraft is installed.";

Entry secret(const char* path, T type, std::int64_t most = 0)
{
    return { { path, P, type, 0, most, {} }, true, "" };
}

Entry fixed(const char* path, const char* why)
{
    return { { path, P, T::Text, 0, 2000, {} }, false, why };
}

}

Entry LocalSettings::one(const char* path, T type, std::int64_t least, std::int64_t most,
                         std::vector<std::string> choices)
{
    return { { path, P, type, least, most, std::move(choices) }, false, "" };
}

const std::vector<Entry>& LocalSettings::entries()
{
    static const std::vector<Entry> all =
    {
        // which fleet, and what this machine is to it
        fixed("report.url", kJoined),
        one("report.find", T::Flag),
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
            "enroll_code",
            "it is asked for when a computer joins, and used once"
        },
        {
            "vms.github",
            "updraftd github-setup tries it with GitHub before it writes it down"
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

    const auto matches = [&](const Entry& e)
    {
        return path == e.schema.path;
    };

    const auto it = std::find_if(all.begin(), all.end(), matches);

    return it == all.end() ? nullptr : &*it;
}

const LocalSettings::Schema* LocalSettings::any(std::string_view path)
{
    if (const Entry* entry = find(path))
    {
        return &entry->schema;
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

// The member of an object that nobody gets to see.
const char* LocalSettings::secretIn(std::string_view path)
{
    return path == "proxy"             ? "password"
           : path == "vms.proxmox"     ? "token"
           : path == "netboot.windows" ? "share_password"
                                       : nullptr;
}

Json LocalSettings::shown(std::string_view path, const Json& stored)
{
    if (stored.isNull())
    {
        return {};
    }

    if (const Entry* entry = find(path); entry && entry->secret)
    {
        return stored.asString().empty() && !stored.isObject() ? Json() : kept();
    }

    if (path == "report.live" && stored.isArray())
    {
        return stored.size() > 0; // the ways it may take stay in the file
    }

    Json json = path == "proxy" ? ProxyAddress::parts(stored.asString()) : stored;

    if (path == "netboot.dhcp_range" && stored.isArray())
    {
        json = Json().set("first", stored[0].asString()).set("last", stored[1].asString());
    }

    if (const char* key = secretIn(path); key && json.contains(key))
    {
        json.set(key, kept());
    }

    return json;
}

Json LocalSettings::stored(std::string_view path, const Json& given, const Json& before, std::string* why)
{
    const Entry* entry = find(path);

    const auto fail = [&](const std::string& reason)
    {
        *why = std::string(path) + ": " + reason;

        return Json();
    };

    if (entry && entry->secret && isKept(given))
    {
        return before.isNull() ? fail("there is nothing to keep") : before;
    }

    if (path == "report.live" && before.isArray() && before.size() > 0 && given.asBool())
    {
        return before;
    }

    if (path == "proxy")
    {
        Json json = given;

        const Json was = ProxyAddress::parts(before.asString());
        if (isKept(json["password"]))
        {
            json.set("password", was["password"]);
        }

        if (json["user"].asString().empty())
        {
            json.erase("password");
        }

        if (json.contains("password") && !json["password"].isString())
        {
            return fail("there is no password to keep");
        }

        return ProxyAddress::address(json);
    }

    if (path == "netboot.dhcp_range")
    {
        return Json(Json::Array{ given["first"], given["last"] });
    }

    Json json = given;

    if (const char* key = secretIn(path); key && isKept(json[key]))
    {
        if (before[key].isNull())
        {
            return fail(std::string("there is no ") + key + " to keep");
        }

        json.set(key, before[key]);
    }

    return json;
}

std::string LocalSettings::problem(std::string_view path, const Json& given, SettingsFor whom)
{
    const Entry* own = find(path);
    const Schema* schema = any(path);

    if (!schema)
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

    if (const std::string why = SettingsSchema::valueProblem(*schema, given); !why.empty())
    {
        return why;
    }

    const std::string why = SettingCheck::value(schema->path, given, whom);

    return why.empty() ? why : std::string(path) + ": " + why;
}

} // namespace updraft::settings
