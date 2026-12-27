#include "updraft/fleet/ChangeWords.h"

#include "updraft/model/SystemReport.h"
#include "updraft/model/SystemWords.h"

#include <map>

namespace updraft::fleet
{

std::string_view ChangeWords::listOf(std::string_view item)
{
    return item.substr(0, item.find('.'));
}

std::string_view ChangeWords::partOf(std::string_view item)
{
    return item.find('.') == std::string_view::npos ? std::string_view() : item.substr(item.find('.') + 1);
}

std::string ChangeWords::name(std::string_view item)
{
    static const std::map<std::string_view, const char*> words =
    {
        {
            "agent",
            "Agent"
        },
        {
            "label",
            "Label"
        },
        {
            "hostname",
            "Name"
        },
        {
            "os.version",
            "System"
        },
        {
            "memory.total_gb",
            "Memory"
        },
        {
            "computer.name",
            "Name"
        },
        {
            "computer.system",
            "System"
        },
        {
            "computer.maker",
            "Maker"
        },
        {
            "computer.model",
            "Model"
        },
        {
            "computer.serial",
            "Serial number"
        },
        {
            "computer.processor",
            "Processor"
        },
        {
            "security.disk_encryption",
            "Disk encryption"
        },
        {
            "security.firewall",
            "Firewall"
        },
        {
            "security.secure_boot",
            "Secure Boot"
        },
        {
            "security.sip",
            "System Integrity (SIP)"
        },
        {
            "security.gatekeeper",
            "Gatekeeper"
        },
    };

    static const std::map<std::string_view, const char*> lists =
    {
        {
            "disk",
            "Disk"
        },
        {
            "address",
            "Address"
        },
        {
            "admin",
            "Administrator"
        },
        {
            "rights",
            "Administrator for a time"
        }
    };

    if (listOf(item) == "kept")
    {
        return SystemWords::name(partOf(item));
    }

    if (const auto it = words.find(item); it != words.end())
    {
        return it->second;
    }

    if (const auto it = lists.find(listOf(item)); it != lists.end())
    {
        return it->second;
    }

    return std::string(partOf(item).empty() ? item : partOf(item));
}

std::string ChangeWords::value(std::string_view list, std::string_view of, const std::string& v)
{
    if (const auto is = list == "kept" ? SystemState::of(v) : std::nullopt)
    {
        return SystemWords::state(*is);
    }

    if (list == "security")
    {
        return v == "on" ? "On" : v == "off" ? "Off" : v;
    }

    return list == "disk" || list == "address" || list == "admin" ? std::string(of) : v;
}

std::string ChangeWords::text(std::string_view item, const std::string& before, const std::string& after)
{
    const std::string_view list = listOf(item);
    const std::string_view of = partOf(item);

    if (list == "disk" && !before.empty() && !after.empty())
    {
        return std::string(of) + (after == "failing" ? ": failing" : after == "good" ? ": good again" : ": " + after);
    }

    if (list == "rights")
    {
        return std::string(of) + (before.empty() ? " " : ": ") + after;
    }

    const std::string was = value(list, of, before);
    const std::string is = value(list, of, after);

    if (list == "kept" && before.empty())
    {
        return SystemReport::tells(after) ? SystemWords::event(after) : is;
    }

    if (list == "kept" && after.empty())
    {
        return "Not kept any longer";
    }

    if (before.empty())
    {
        return "Added: " + is;
    }

    if (after.empty())
    {
        return was == of ? "Removed: " + was : "Removed, was " + was;
    }

    return was + " to " + is;
}

} // namespace updraft::fleet
