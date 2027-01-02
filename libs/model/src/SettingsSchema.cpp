#include "updraft/model/SettingsSchema.h"

#include "updraft/base/Text.h"
#include "updraft/model/AssignedSoftware.h"
#include "updraft/model/Grant.h"
#include "updraft/model/SystemItems.h"

#include <algorithm>
#include <functional>

namespace updraft
{

using base::Json;
using base::Text;

namespace
{

constexpr std::int64_t kMostMinutes = 10 * 366 * 24 * 60; // fleet::SessionGrant::kMaxMinutes
constexpr std::size_t kMostTexts = 256;
constexpr std::size_t kLongestText = 260;
constexpr std::size_t kLargestObject = 64 * 1024;

bool under(std::string_view path, std::string_view group)
{
    return path.size() > group.size() && path.starts_with(group) && path[group.size()] == '.';
}

}

std::vector<std::string> SettingsSchema::packageManagers()
{
    std::vector<std::string> all = Grant::managers();

    all.insert(all.begin(), "auto");

    return all;
}

const std::vector<SettingsSchema::Entry>& SettingsSchema::entries()
{
    constexpr auto everyday = Part::Everyday;
    constexpr auto P = Part::Protected;
    constexpr auto software = Part::Software;
    using T = Type;

    static const std::vector<Entry> all =
    {
        {
            "host_groups",
            everyday,
            T::Texts
        },
        {
            "categories",
            everyday,
            T::Texts
        }, // "role.kiosk": the server adds them itself
        // when and how updates are installed
        {
            "install_mode",
            everyday,
            T::Choice,
            0,
            0,
            { "auto", "ask", "download-only" }
        },
        {
            "check_interval_minutes",
            everyday,
            T::Number,
            5,
            7 * 24 * 60
        },
        {
            "jitter_percent",
            everyday,
            T::Number,
            0,
            50
        },
        {
            "defer_on_metered",
            everyday,
            T::Flag
        },
        {
            "max_bytes_per_sec",
            everyday,
            T::Number,
            0,
            std::int64_t(1) << 40
        },
        {
            "keep_packages",
            everyday,
            T::Number,
            1,
            100
        },
        {
            "undo_window_hours",
            everyday,
            T::Number,
            0,
            10000
        },
        {
            "maintenance_window",
            everyday,
            T::Object
        },
        {
            "install_schedule",
            everyday,
            T::Object
        },
        // what a machine tells about itself
        {
            "report.state",
            everyday,
            T::Flag
        },
        {
            "report.telemetry",
            everyday,
            T::Flag
        },
        {
            "report.posture",
            everyday,
            T::Flag
        },
        {
            "report.disks",
            everyday,
            T::Flag
        },
        {
            "report.accounts",
            everyday,
            T::Flag
        },
        {
            "report.identify",
            everyday,
            T::Flag
        },
        {
            "report.details",
            everyday,
            T::Flag
        },
        {
            "report.label",
            everyday,
            T::Text,
            0,
            60
        },
        {
            "report.commands",
            everyday,
            T::Flag
        },
        {
            "report.live",
            everyday,
            T::Flag
        },
        {
            "report.install_logs",
            everyday,
            T::Flag
        },
        {
            "report.software",
            everyday,
            T::Flag
        },
        {
            "report.requests",
            everyday,
            T::Flag
        },
        {
            "report.wake.network",
            everyday,
            T::Text,
            0,
            40
        },
        // software: which may be installed at all is said by the grants in the catalogue
        {
            "portal.enabled",
            everyday,
            T::Flag
        },
        {
            "external_installers.enabled",
            everyday,
            T::Flag
        },
        {
            "external_installers.without_grant",
            P,
            T::Flag
        }, // it runs a vendor's code that nobody granted
        // what whoever sits there may see and do for themselves
        {
            "self_service.health",
            everyday,
            T::Flag
        },
        {
            "self_service.programs",
            everyday,
            T::Flag
        },
        {
            "self_service.help",
            everyday,
            T::Flag
        },
        {
            "self_service.admin",
            P,
            T::Object
        },   // who may become an administrator without asking
        {
            "self_service.services",
            P,
            T::Texts
        }, // what whoever sits there may restart with the agent's rights
        {
            "os_packages.enabled",
            everyday,
            T::Flag
        },
        {
            "os_packages.remove",
            everyday,
            T::Flag
        },
        {
            "os_packages.timeout_minutes",
            everyday,
            T::Number,
            1,
            1440
        },
        // what signed commands may do; each still needs a person's signature
        {
            "scripts.enabled",
            everyday,
            T::Flag
        },
        {
            "scripts.interpreters",
            everyday,
            T::Texts
        },
        {
            "scripts.max_output_kib",
            everyday,
            T::Number,
            1,
            4096
        },
        {
            "terminal.enabled",
            everyday,
            T::Flag
        },
        {
            "terminal.max_minutes",
            everyday,
            T::Number,
            1,
            kMostMinutes
        },
        {
            "log.level",
            everyday,
            T::Choice,
            0,
            0,
            { "error", "warning", "info" }
        },
        {
            "manage.enabled",
            everyday,
            T::Flag
        },
        {
            "manage.control",
            everyday,
            T::Flag
        }, // as the mouse and keyboard: still a person's right and signature
        {
            "manage.max_minutes",
            everyday,
            T::Number,
            1,
            kMostMinutes
        },
        {
            "files.at_once",
            everyday,
            T::Number,
            1,
            16
        },
        {
            "files.max_minutes",
            everyday,
            T::Number,
            1,
            kMostMinutes
        },
        {
            "files.max_gib",
            everyday,
            T::Number,
            1,
            1024
        },
        {
            "desktop.enabled",
            everyday,
            T::Flag
        },
        {
            "desktop.control",
            everyday,
            T::Flag
        },
        {
            "desktop.macros",
            everyday,
            T::Flag
        },
        {
            "desktop.sound",
            everyday,
            T::Flag
        },
        {
            "desktop.microphone",
            P,
            T::Flag
        }, // it hears the room, not the computer: a person signs that
        {
            "desktop.ask",
            everyday,
            T::Flag
        },
        {
            "desktop.hold_input",
            everyday,
            T::Flag
        },
        {
            "desktop.unattended",
            P,
            T::Flag
        }, // it opens a locked machine: a person signs that
        {
            "desktop.max_minutes",
            everyday,
            T::Number,
            1,
            kMostMinutes
        },
        {
            "desktop.max_fps",
            everyday,
            T::Number,
            1,
            60
        },
        {
            "restart.enabled",
            everyday,
            T::Flag
        },
        {
            "restart.defer_hours",
            everyday,
            T::Number,
            0,
            168
        },
        {
            "restart.warn_minutes",
            everyday,
            T::Number,
            1,
            120
        },
        {
            "restart.window",
            everyday,
            T::Object
        },
        {
            "messages.enabled",
            everyday,
            T::Flag
        },
        {
            "accounts.enabled",
            P,
            T::Flag
        },        // it makes administrators, and locks people out
        {
            "automation.enabled",
            P,
            T::Flag
        },      // commands run there that no person signed
        {
            "automation.build_folder",
            P,
            T::Text
        }, // and put files there
        {
            "self_update.enabled",
            everyday,
            T::Flag
        },
        {
            "wake.send",
            everyday,
            T::Flag
        },
        {
            "os_updates.enabled",
            everyday,
            T::Flag
        },
        {
            "os_updates.timeout_minutes",
            everyday,
            T::Number,
            1,
            1440
        },
        {
            "os_updates.hold",
            everyday,
            T::Flag
        },
        {
            "os_updates.max_hold_days",
            everyday,
            T::Number,
            1,
            365
        },
        {
            "downloads.enabled",
            everyday,
            T::Flag
        },
        {
            "downloads.max_gib",
            everyday,
            T::Number,
            1,
            64
        },
        {
            "collect.enabled",
            everyday,
            T::Flag
        },
        {
            "collect.max_kib",
            everyday,
            T::Number,
            16,
            2900
        },
        {
            "vms.enabled",
            everyday,
            T::Flag
        },
        {
            "vms.max_vms",
            everyday,
            T::Number,
            1,
            64
        },
        {
            "vms.max_memory_mib",
            everyday,
            T::Number,
            512,
            1 << 20
        },
        {
            "vms.max_disk_gib",
            everyday,
            T::Number,
            4,
            1 << 16
        },
        {
            "vms.max_cpus",
            everyday,
            T::Number,
            1,
            256
        },
        {
            "vms.max_snapshots",
            everyday,
            T::Number,
            0,
            16
        },
        {
            "vms.max_snapshot_gib",
            everyday,
            T::Number,
            1,
            1 << 16
        },
        {
            "vms.pictures",
            everyday,
            T::Flag
        },
        // where software comes from, and which may run
        {
            "products",
            P,
            T::Object
        },
        {
            "source.kind",
            P,
            T::Choice,
            0,
            0,
            { "github", "https" }
        },
        {
            "source.url",
            P,
            T::Text,
            0,
            2000
        },
        {
            "policy_repo",
            P,
            T::Text,
            0,
            200
        },
        {
            "policy_ref",
            P,
            T::Text,
            0,
            200
        },
        {
            "os_packages.manager",
            P,
            T::Choice,
            0,
            0,
            packageManagers()
        },
        {
            "os_packages.upgrade",
            P,
            T::Flag
        },
        {
            "guest_tools.auto",
            P,
            T::Flag
        },
        {
            "nearby",
            P,
            T::Object
        },
        // programs and paths
        {
            "downloads.hosts",
            P,
            T::Texts
        },
        {
            "downloads.dir",
            P,
            T::Text,
            0,
            1000
        },
        {
            "collect.entries",
            P,
            T::Object
        },
        {
            "files.enabled",
            P,
            T::Flag
        }, // the agent reads what root reads: password files, too
        {
            "files.change",
            P,
            T::Flag
        },
        {
            "files.folders",
            P,
            T::Texts
        },
        {
            "terminal.shell",
            P,
            T::Text,
            0,
            1000
        },
        {
            "vms.hypervisors",
            P,
            T::Texts
        },
        {
            "vms.dir",
            P,
            T::Text,
            0,
            1000
        },
        {
            "vms.templates",
            P,
            T::Object
        },
        {
            "vms.images",
            P,
            T::Object
        },
        {
            "vms.copy_any",
            P,
            T::Flag
        },
        {
            "vms.manage_others",
            P,
            T::Flag
        },
        {
            "vms.networks",
            P,
            T::Object
        },
        {
            "vms.pools",
            P,
            T::Object
        },
        // how the operating system is to be (SystemItems). What the server may sign can only make a machine stricter:
        // there is no value to loosen anything
        {
            "system.apply",
            P,
            T::Choice,
            0,
            0,
            { "off", "watch", "keep" }
        },
        {
            "system.firewall",
            everyday,
            T::Choice,
            0,
            0,
            { "on", "leave" }
        },
        {
            "system.screen_lock",
            everyday,
            T::Choice,
            0,
            0,
            { "1", "2", "3", "5", "10", "15", "20", "30", "60", "leave" }
        },
        {
            "system.updates",
            everyday,
            T::Choice,
            0,
            0,
            { "automatic", "leave" }
        },
        {
            "system.give_back",
            P,
            T::Texts,
            0,
            0,
            { "firewall", "screen_lock", "updates" }
        },
        {
            "system.services",
            P,
            T::Object,
            0,
            0,
            {},
            true
        },
        {
            "system.files",
            P,
            T::Object,
            0,
            0,
            {},
            true
        },
        {
            "system.registry",
            P,
            T::Object,
            0,
            0,
            {},
            true
        },
        {
            "system.preferences",
            P,
            T::Object,
            0,
            0,
            {},
            true
        },
        // the server works these out for each machine (AssignedSoftware)
        {
            "assigned",
            software,
            T::Object
        },
        {
            "declined",
            software,
            T::Texts
        }, // packages somebody there asked for and doesn't get
    };

    return all;
}

const SettingsSchema::Entry* SettingsSchema::find(std::string_view path)
{
    const auto& all = entries();

    const auto matches = [&](const Entry& e)
    {
        return path == e.path;
    };

    const auto it = std::find_if(all.begin(), all.end(), matches);

    return it == all.end() ? nullptr : &*it;
}

const char* SettingsSchema::partName(Part part)
{
    return part == Part::Everyday ? "everyday" : part == Part::Protected ? "protected" : "software";
}

const std::vector<SettingsSchema::Part>& SettingsSchema::parts()
{
    static const std::vector<Part> all = { Part::Everyday, Part::Protected, Part::Software };

    return all;
}

std::string SettingsSchema::valueProblem(const Entry& e, const Json& v)
{
    const std::string name = e.path;

    const auto word = [](const Json& one, std::int64_t most)
    {
        return one.isString() && Text::utf16Length(one.asString()) <= std::size_t(most) &&
               one.asString().find_first_of("\r\n") == std::string::npos;
    };

    if (std::string why; name == "assigned")
    {
        return AssignedSoftware::parse(v, &why) ? "" : why;
    }

    if (SystemItems::lists(name))
    {
        return v.isObject() ? SystemItems::listProblem(name, v) : name + " must be an object";
    }

    const auto listed = [&e](const Json& one)
    {
        return std::find(e.choices.begin(), e.choices.end(), one.asString()) != e.choices.end();
    };

    switch (e.type)
    {
    case Type::Flag:
        return v.isBool() ? "" : name + " must be true or false";
    case Type::Number:
    {
        const auto number = v.integer();

        return number && *number >= e.least && *number <= e.most
                   ? ""
                   : name + " must be a whole number from " + std::to_string(e.least) + " to " + std::to_string(e.most);
    }
    case Type::Choice:
        return v.isString() && listed(v) ? "" : name + " must be " + Text::join(e.choices, " or ");
    case Type::Text:
        return word(v, e.most) ? "" : name + " must be one line of at most " + std::to_string(e.most) + " characters";
    case Type::Texts:
    {
        const auto matches = [&](const Json& one)
        {
            return word(one, kLongestText) && !one.asString().empty() && (e.choices.empty() || listed(one));
        };

        const bool ok =
            v.isArray() && v.size() <= kMostTexts && std::all_of(v.array().begin(), v.array().end(), matches);

        return ok ? "" : name + " must be a list of words";
    }
    case Type::Object:
        return (v.isObject() || v.isArray()) && v.dump().size() <= kLargestObject
                   ? ""
                   : name + " must be a list or an object";
    }

    return name + " can't be set";
}

// Walks `settings` down to the entries of the table. `each` is called with every value that has a name in it; the first
// path without one ends it.
std::string SettingsSchema::walk(const Json& settings, const std::string& before,
                                 const std::function<std::string(const SettingsSchema::Entry&, const Json&)>& each)
{
    for (const auto& [key, value] : settings.object())
    {
        const std::string path = before.empty() ? key : before + "." + key;
        std::string why;

        const auto isUnderPath = [&](const auto& one)
        {
            return under(one.path, path);
        };

        if (const auto* found = SettingsSchema::find(path))
        {
            why = each(*found, value);
        }
        else if (value.isObject() && value.size() > 0 &&
                 std::any_of(SettingsSchema::entries().begin(), SettingsSchema::entries().end(), isUnderPath))
        {
            why = walk(value, path, each);
        }
        else
        {
            why = "'" + path + "' can't be set for a machine from here";
        }

        if (!why.empty())
        {
            return why;
        }
    }

    return {};
}

std::string SettingsSchema::problem(const Json& settings, Part part)
{
    if (!settings.isObject())
    {
        return "settings must be an object";
    }

    auto each = [part](const Entry& e, const Json& v)
    {
        if (e.part != part)
        {
            return std::string("'") + e.path +
                   (e.part == Part::Protected  ? "' needs a person's approval"
                    : e.part == Part::Everyday ? "' belongs to the everyday settings"
                                               : "' is worked out by the fleet server");
        }

        return valueProblem(e, v);
    };

    return walk(settings, {}, std::move(each));
}

std::vector<const SettingsSchema::Entry*> SettingsSchema::in(const Json& settings)
{
    std::vector<const Entry*> found;

    for (const Entry& e : entries())
    {
        if (!at(settings, e.path).isNull())
        {
            found.push_back(&e);
        }
    }

    return found;
}

Json SettingsSchema::at(const Json& settings, std::string_view path)
{
    const auto dot = path.find('.');
    const Json& here = settings[std::string(path.substr(0, dot))];

    return dot == std::string_view::npos ? here : at(here, path.substr(dot + 1));
}

void SettingsSchema::set(Json* settings, std::string_view path, Json value)
{
    const auto dot = path.find('.');
    const std::string key(path.substr(0, dot));
    Json::Object object = settings->object();

    if (dot != std::string_view::npos)
    {
        Json inner = object.contains(key) && object[key].isObject() ? object[key] : Json(Json::Object{});

        set(&inner, path.substr(dot + 1), std::move(value));
        value = inner.size() > 0 ? std::move(inner) : Json();
    }

    if (value.isNull())
    {
        object.erase(key);
    }
    else
    {
        object[key] = std::move(value);
    }

    *settings = Json(std::move(object));
}

Json SettingsSchema::byName(const Json& below, Json value)
{
    if (!below.isObject())
    {
        return value;
    }

    Json both = below;

    for (const auto& [name, one] : value.object())
    {
        both.set(name, one);
    }

    return both;
}

Json SettingsSchema::overlay(const Json& beneath, const Json& over, const std::vector<std::string>& locks)
{
    Json out = beneath.isObject() ? beneath : Json(Json::Object{});

    for (const Entry* entry : in(over))
    {
        if (locked(entry->path, locks))
        {
            continue;
        }

        Json value = at(over, entry->path);

        if (entry->byName)
        {
            value = byName(at(out, entry->path), std::move(value));
        }

        set(&out, entry->path, std::move(value));
    }

    return out;
}

bool SettingsSchema::validLock(std::string_view lock)
{
    const auto matches = [&](const Entry& e)
    {
        return lock == e.path || under(e.path, lock);
    };

    return lock == "*" || std::any_of(entries().begin(), entries().end(), matches);
}

bool SettingsSchema::locked(std::string_view path, const std::vector<std::string>& locks)
{
    const auto matches = [&](const std::string& l)
    {
        return l == "*" || l == path || under(path, l);
    };

    return std::any_of(locks.begin(), locks.end(), matches);
}

} // namespace updraft
