#include "updraft/rule_lang/RuleSchema.h"

#include "OpDef.h"
#include "updraft/base/Text.h"
#include "updraft/rule_lang/FieldDef.h"
#include "updraft/rule_lang/FieldType.h"
#include "updraft/rule_lang/MachineTags.h"
#include "updraft/rule_lang/ObjectDef.h"
#include "updraft/rule_lang/ResolvedField.h"
#include "updraft/rule_lang/Unit.h"

#include <algorithm>

namespace updraft::fleet
{

const std::vector<ObjectDef>& RuleSchema::objects()
{
    static const std::vector<std::string> kOnOff{ "on", "off" };
    static const std::vector<std::string> kYesNo{ "yes", "no" };
    static const std::vector<std::string> kInstalled{ "installed", "absent" };

    static const std::vector<std::string> kStates
    {
        "in-place", "differs", "failed", "changed-back", "elsewhere", "impossible", "restart"
    };

    static const std::vector<ObjectDef> defs =
    {
        {
            "agent",
            "The update agent on the machine",
            false,
            {
                { "version", FieldType::Version, "agent.version", {}, "Agent release" },
                { "uptime", FieldType::Duration, "agent.uptime_s", "s", "Time since the agent started" },
                {
                    "check_interval", FieldType::Duration, "agent.check_interval_min", "m",
                    "How often it looks for updates"
                }
            }
        },
        {
            "reports",
            "The agent's outgoing reports",
            false,
            { { "queued", FieldType::Number, "reports.queued", {}, "Reports waiting to be sent" } }
        },
        {
            "os",
            "The operating system",
            false,
            {
                { "version", FieldType::Text, "os.version", {}, "Product name and version, e.g. macOS 27.2" },
                { "kernel", FieldType::Text, "os.kernel", {}, "Kernel version" },
                {
                    "package_manager",
                    FieldType::Text,
                    "os.package_manager",
                    {},
                    "apt, dnf, yum, zypper, brew, winget, pkgman or none (with os_packages on)"
                },
                {
                    "reboot_pending",
                    FieldType::Choice,
                    "os.reboot_pending",
                    {},
                    "Whether the system waits for a restart to finish an update (with report.posture on)",
                    true,
                    kYesNo
                },
                {
                    "updates_pending",
                    FieldType::Number,
                    "os.updates_pending",
                    {},
                    "Updates the OS already knows of and has not installed (with report.posture on)",
                    true
                },
                {
                    "updates_waiting",
                    FieldType::Text,
                    "os.updates_waiting",
                    {},
                    "The KB numbers of those, or none (Windows, with report.posture on)",
                    true
                },
                {
                    "updates_on_hold",
                    FieldType::Choice,
                    "os.updates_on_hold",
                    {},
                    "Whether anybody holds Windows' updates back (Windows, with report.posture on)",
                    true,
                    kYesNo
                },
                {
                    "updates_held",
                    FieldType::Text,
                    "os.updates_held",
                    {},
                    "The KB numbers this agent holds back, all, or none (Windows, with report.posture on)",
                    true
                },
                {
                    "last_boot", FieldType::Duration, "os.last_boot", "s",
                    "How long ago the system started, as of the report (with report.posture on)", true
                }
            }
        },
        {
            "computer",
            "What the computer is, with report.details on",
            false,
            {
                { "name", FieldType::Text, "computer.name", {}, "What it is called on its network" },
                { "maker", FieldType::Text, "computer.maker", {}, "Who built it" },
                { "model", FieldType::Text, "computer.model", {}, "Its model, e.g. OptiPlex 7010" },
                { "serial", FieldType::Text, "computer.serial", {}, "Its serial number" },
                { "processor", FieldType::Text, "computer.processor", {}, "Its processor" },
                { "user", FieldType::Text, "computer.user", {}, "The account of who is signed in" }
            }
        },
        {
            "security",
            "The machine's protection settings, with report.posture on",
            false,
            {
                {
                    "disk_encryption",
                    FieldType::Choice,
                    "security.disk_encryption",
                    {},
                    "The whole system volume is encrypted (FileVault, BitLocker, LUKS)",
                    true,
                    kOnOff
                },
                {
                    "firewall",
                    FieldType::Choice,
                    "security.firewall",
                    {},
                    "The OS firewall filters incoming connections",
                    true,
                    kOnOff
                },
                {
                    "secure_boot",
                    FieldType::Choice,
                    "security.secure_boot",
                    {},
                    "UEFI Secure Boot (always unknown on macOS)",
                    true,
                    kOnOff
                },
                { "sip", FieldType::Choice, "security.sip", {}, "System Integrity Protection (macOS only)", true, kOnOff },
                {
                    "gatekeeper",
                    FieldType::Choice,
                    "security.gatekeeper",
                    {},
                    "Gatekeeper's app assessments (macOS only)",
                    true,
                    kOnOff
                }
            }
        },
        {
            "machine",
            "The machine itself",
            false,
            {
                { "platform", FieldType::Text, "platform", {}, "Platform id, e.g. macos-arm64" },
                {
                    "hypervisor",
                    FieldType::Text,
                    "machine.hypervisor",
                    {},
                    "vmware, qemu, apple, hyperv, virtualbox, none or unknown"
                },
                {
                    "guest_tools",
                    FieldType::Text,
                    "machine.guest_tools",
                    {},
                    "The hypervisor's guest tools: running, absent or unknown"
                }
            }
        },
        {
            "disk",
            "Storage the agent uses",
            false,
            {
                { "free", FieldType::Size, "disk.free_gb", "GB", "Free space where the agent keeps its state" },
                { "used", FieldType::Size, "disk.used_gb", "GB", "Used space of the volume that holds the agent's state" },
                { "total", FieldType::Size, "disk.total_gb", "GB", "Size of that volume" }
            }
        },
        {
            "disks",
            "All local disks and volumes together, with report.disks on",
            false,
            {
                {
                    "fullest_percent",
                    FieldType::Number,
                    "disks.fullest_percent",
                    {},
                    "Used share of the fullest volume, 0 to 100"
                },
                {
                    "failing",
                    FieldType::Choice,
                    "disks.failing",
                    {},
                    "Whether a disk says that it is failing; unknown unless every disk could be asked",
                    true,
                    kYesNo
                }
            }
        },
        {
            "vms",
            "Virtual machines the agent runs, with vms.enabled on",
            false,
            {
                { "count", FieldType::Number, "vms.count", {}, "How many VMs its commands made or took over" },
                {
                    "pools_stopped",
                    FieldType::Number,
                    "vms.pools_stopped",
                    {},
                    "Build pools that stopped after failures; unknown without a pool"
                },
                {
                    "pool_runner_days",
                    FieldType::Number,
                    "vms.pool_runner_days",
                    {},
                    "Days until GitHub gives the runner in the build VMs no more jobs; below 0 it has ended"
                }
            }
        },
        {
            "accounts",
            "The local accounts people can sign in with, without root, with report.accounts on",
            false,
            {
                {
                    "admins",
                    FieldType::Number,
                    "accounts.admins",
                    {},
                    "How many of them are administrators; unknown unless that is certain of each",
                    true
                },
                {
                    "enabled",
                    FieldType::Number,
                    "accounts.enabled",
                    {},
                    "How many of them are not locked; unknown unless that is certain of each",
                    true
                }
            }
        },
        {
            "kept",
            "The settings of the operating system that the fleet keeps, with system.apply not off",
            false,
            {
                {
                    "differing",
                    FieldType::Number,
                    "kept.differing",
                    {},
                    "How many of them are not as they should be; unknown unless that is certain of each. Those that are managed elsewhere or not possible there don't count",
                    true
                }
            }
        },
        {
            "setting",
            "One of them, written setting.<name>.state: setting.firewall.state, setting.service.web.state",
            true,
            { { "state", FieldType::Choice, "setting.%1.state", {}, "How it stands there", true, kStates } }
        },
        {
            "volume",
            "One local volume, with report.disks on, written volume.<name>.<field>; the system's is always called system",
            true,
            {
                { "free", FieldType::Size, "volume.%1.free_gb", "GB", "Free space" },
                { "total", FieldType::Size, "volume.%1.total_gb", "GB", "Its size" },
                { "used_percent", FieldType::Number, "volume.%1.used_percent", {}, "Used share, 0 to 100" }
            }
        },
        {
            "memory",
            "Physical memory",
            false,
            {
                {
                    "used", FieldType::Size, "memory.used_gb", "GB",
                    "Memory in use, not counting what the system can reclaim"
                },
                { "total", FieldType::Size, "memory.total_gb", "GB", "Installed memory" }
            }
        },
        {
            "cpu",
            "Processor load",
            false,
            {
                {
                    "percent",
                    FieldType::Number,
                    "cpu.percent",
                    {},
                    "Busy share of the time since the agent's previous telemetry report, 0 to 100"
                }
            }
        },
        {
            "package",
            "An OS package the catalogue has a grant for, written package.<name>.<field>",
            true,
            {
                {
                    "version",
                    FieldType::Package,
                    "package.%1.version",
                    {},
                    "Installed version as the package manager writes it; missing when not installed"
                },
                { "state", FieldType::Choice, "package.%1.state", {}, "Whether it is installed", true, kInstalled }
            }
        },
        {
            "product",
            "A product managed by the agent, written product.<name>.<field>",
            true,
            {
                { "installed", FieldType::Version, "product.%1.installed", {}, "Installed version" },
                { "channel", FieldType::Text, "product.%1.channel", {}, "Update channel" },
                { "ready", FieldType::Version, "product.%1.ready", {}, "Version downloaded and waiting to install" }
            }
        },
        {
            "tag",
            "A tag operators gave the machine, written tag.<name>.<field>",
            true,
            {
                {
                    "set",
                    FieldType::Bool,
                    "tag.%1.set",
                    {},
                    "Whether the machine has the tag; a machine without it is a definite no"
                }
            }
        },
    };

    return defs;
}

const std::vector<Unit>& RuleSchema::sizeUnits()
{
    // factor = how many GB one of the unit is
    static const std::vector<Unit> units =
    {
        {
            "B",
            1.0 / (1024.0 * 1024 * 1024)
        },
        {
            "KB",
            1.0 / (1024.0 * 1024)
        },
        {
            "MB",
            1.0 / 1024.0
        },
        {
            "GB",
            1.0
        },
        {
            "TB",
            1024.0
        }
    };

    return units;
}

const std::vector<Unit>& RuleSchema::durationUnits()
{
    // factor = how many seconds one of the unit is; converted to the field's base unit when used
    static const std::vector<Unit> units =
    {
        {
            "s",
            1
        },
        {
            "m",
            60
        },
        {
            "h",
            3600
        },
        {
            "d",
            86400
        }
    };

    return units;
}

std::vector<std::string> RuleSchema::keywords()
{
    return
    {
        "rule", "for", "group", "and", "or", "not", "exists", "missing", "contains", "startswith", "true", "false"
    };
}

namespace
{

using base::Text;
const OpDef kCompare[] =
{
    {
        "==",
        RuleOp::Eq
    },
    {
        "!=",
        RuleOp::Ne
    },
    {
        "<",
        RuleOp::Lt
    },
    {
        "<=",
        RuleOp::Le
    },
    {
        ">",
        RuleOp::Gt
    },
    {
        ">=",
        RuleOp::Ge
    }
};

const OpDef kVersion[] =
{
    {
        "==",
        RuleOp::Eq
    },
    {
        "!=",
        RuleOp::Ne
    },
    {
        "<",
        RuleOp::VersionLt
    },
    {
        "<=",
        RuleOp::VersionLe
    },
    {
        ">",
        RuleOp::VersionGt
    },
    {
        ">=",
        RuleOp::VersionGe
    }
};

const OpDef kPackage[] =
{
    {
        "==",
        RuleOp::Eq
    },
    {
        "!=",
        RuleOp::Ne
    },
    {
        "<",
        RuleOp::PackageLt
    },
    {
        "<=",
        RuleOp::PackageLe
    },
    {
        ">",
        RuleOp::PackageGt
    },
    {
        ">=",
        RuleOp::PackageGe
    },
    {
        "contains",
        RuleOp::Contains
    },
    {
        "startswith",
        RuleOp::StartsWith
    }
};

const OpDef kText[] =
{
    {
        "==",
        RuleOp::Eq
    },
    {
        "!=",
        RuleOp::Ne
    },
    {
        "contains",
        RuleOp::Contains
    },
    {
        "startswith",
        RuleOp::StartsWith
    }
};

const OpDef kBool[] =
{
    {
        "==",
        RuleOp::Eq
    },
    {
        "!=",
        RuleOp::Ne
    }
};

template <size_t N>
std::vector<OpDef> list(const OpDef (&a)[N])
{
    return std::vector<OpDef>(a, a + N);
}

std::vector<OpDef> defsFor(FieldType t)
{
    switch (t)
    {
    case FieldType::Text:
        return list(kText);
    case FieldType::Bool:
    case FieldType::Choice:
        return list(kBool);
    case FieldType::Version:
        return list(kVersion);
    case FieldType::Package:
        return list(kPackage);
    case FieldType::Number:
    case FieldType::Size:
    case FieldType::Duration:
        break;
    }

    return list(kCompare);
}

}

// Edit distance in UTF-16 units, small strings only.
int RuleSchema::distance(const std::u16string& a, const std::u16string& word)
{
    std::vector<int> prev(word.size() + 1);
    std::vector<int> cur(word.size() + 1);

    for (size_t j = 0; j <= word.size(); ++j)
    {
        prev[j] = int(j);
    }

    for (size_t i = 1; i <= a.size(); ++i)
    {
        cur[0] = int(i);

        for (size_t j = 1; j <= word.size(); ++j)
        {
            cur[j] = std::min({ prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] == word[j - 1] ? 0 : 1) });
        }

        std::swap(prev, cur);
    }

    return prev[word.size()];
}

std::string RuleSchema::nearest(std::string_view word, const std::vector<std::string>& choices)
{
    const std::u16string wide = Text::toUtf16(word);
    std::string best;

    int bestD = 3; // farther than 2 edits is not a typo
    for (const std::string& c : choices)
    {
        if (const int currentDistance = distance(Text::toUtf16(c), wide); currentDistance < bestD)
        {
            bestD = currentDistance;
            best = c;
        }
    }

    return best;
}

std::string RuleSchema::suggest(std::string_view word, const std::vector<std::string>& choices)
{
    const std::string text = nearest(word, choices);

    return text.empty() ? "; choices are " + Text::join(choices, ", ") : "; did you mean '" + text + "'?";
}

bool RuleSchema::startsWith(std::string_view s, std::string_view p)
{
    return s.substr(0, p.size()) == p;
}

bool RuleSchema::endsWith(std::string_view s, std::string_view p)
{
    return s.size() >= p.size() && s.substr(s.size() - p.size()) == p;
}

std::vector<std::string> RuleSchema::unitNames(const std::vector<Unit>& units)
{
    std::vector<std::string> list;

    for (const Unit& u : units)
    {
        list.push_back(u.name);
    }

    return list;
}

std::vector<std::string> RuleSchema::operatorsFor(FieldType t)
{
    std::vector<std::string> out;

    for (const OpDef& d : defsFor(t))
    {
        out.emplace_back(d.text);
    }

    return out;
}

bool RuleSchema::allows(FieldType t, std::string_view op)
{
    const auto ops = operatorsFor(t);

    return std::find(ops.begin(), ops.end(), op) != ops.end();
}

RuleOp RuleSchema::ruleOp(FieldType t, std::string_view op)
{
    for (const OpDef& d : defsFor(t))
    {
        if (op == d.text)
        {
            return d.op;
        }
    }

    return RuleOp::Eq;
}

std::string RuleSchema::opText(FieldType t, RuleOp op)
{
    for (const OpDef& d : defsFor(t))
    {
        if (d.op == op)
        {
            return d.text;
        }
    }

    return {};
}

std::string RuleSchema::typeName(FieldType t)
{
    switch (t)
    {
    case FieldType::Text:
        return "text";
    case FieldType::Number:
        return "number";
    case FieldType::Bool:
        return "bool";
    case FieldType::Version:
        return "version";
    case FieldType::Size:
        return "size";
    case FieldType::Duration:
        return "duration";
    case FieldType::Choice:
        return "choice";
    case FieldType::Package:
        return "package version";
    }

    return {};
}

std::optional<ResolvedField> RuleSchema::resolve(std::string_view path, std::string* why)
{
    const auto fail = [&](const std::string& m)
    {
        if (why)
        {
            *why = m;
        }

        return std::optional<ResolvedField>();
    };

    const std::vector<std::string> parts = Text::split(path, '.');
    std::vector<std::string> objectNames;

    for (const ObjectDef& o : objects())
    {
        objectNames.push_back(o.name);
    }

    const ObjectDef* obj = nullptr;

    for (const ObjectDef& o : objects())
    {
        if (o.name == parts.front())
        {
            obj = &o;
        }
    }

    if (!obj)
    {
        return fail("unknown object '" + parts.front() + "'" + suggest(parts.front(), objectNames));
    }

    ResolvedField field;
    field.object = obj;
    size_t next = 1;

    if (obj->keyed)
    {
        if (parts.size() < 3 || parts[1].empty())
        {
            return fail("'" + obj->name + "' needs a name: " + obj->name + ".<name>.<field>");
        }

        field.objectKey = Text::join(std::vector<std::string>(parts.begin() + 1, parts.end() - 1),
                                     "."); // a name may have dots: python3.11
        next = parts.size() - 1;

        if (obj->name == "tag" && !MachineTags::valid(field.objectKey))
        {
            return fail(MachineTags::kTagRule);
        }
    }

    std::vector<std::string> fieldNames;

    for (const FieldDef& f : obj->fields)
    {
        fieldNames.push_back(f.name);
    }

    if (parts.size() != next + 1 || parts.back().empty())
    {
        return fail("'" + std::string(path) + "' is not a field; " + obj->name + " has " +
                    Text::join(fieldNames, ", "));
    }

    for (const FieldDef& f : obj->fields)
    {
        if (f.name == parts.back())
        {
            field.field = &f;
            field.factKey = obj->keyed ? Text::replaceAll(f.factKey, "%1", field.objectKey) : f.factKey;
            return field;
        }
    }

    return fail(obj->name + " has no field '" + parts.back() + "'" + suggest(parts.back(), fieldNames));
}

std::string RuleSchema::pathOf(const ObjectDef& object, const FieldDef& field, std::string_view factKey)
{
    if (!object.keyed)
    {
        return field.factKey == factKey ? object.name + "." + field.name : std::string();
    }

    const size_t mark = field.factKey.find("%1");
    const std::string_view pre = std::string_view(field.factKey).substr(0, mark);
    const std::string_view post = std::string_view(field.factKey).substr(mark + 2);

    if (!startsWith(factKey, pre) || !endsWith(factKey, post) || factKey.size() <= pre.size() + post.size())
    {
        return {};
    }

    return object.name + "." + std::string(factKey.substr(pre.size(), factKey.size() - pre.size() - post.size())) +
           "." + field.name;
}

std::string RuleSchema::pathIn(const ObjectDef& object, std::string_view factKey)
{
    for (const FieldDef& field : object.fields)
    {
        if (std::string path = pathOf(object, field, factKey); !path.empty())
        {
            return path;
        }
    }

    return {};
}

std::string RuleSchema::pathFor(std::string_view factKey)
{
    for (const ObjectDef& object : objects())
    {
        if (std::string path = pathIn(object, factKey); !path.empty())
        {
            return path;
        }
    }

    return {};
}

bool RuleSchema::saysUnknown(std::string_view factKey, const base::Json& fact)
{
    const std::string path = pathFor(factKey);
    const auto nullopt = path.empty() ? std::nullopt : resolve(path);

    if (!nullopt || !nullopt->field->mayBeUnknown)
    {
        return false;
    }

    if (nullopt->field->type != FieldType::Choice)
    {
        return !fact.isNumber();
    }

    const std::vector<std::string>& choices = nullopt->field->choices;

    return !fact.isString() || std::find(choices.begin(), choices.end(), fact.asString()) == choices.end();
}

const Unit* RuleSchema::findUnit(FieldType t, std::string_view name)
{
    if (t != FieldType::Size && t != FieldType::Duration)
    {
        return nullptr;
    }

    for (const Unit& u : t == FieldType::Size ? sizeUnits() : durationUnits())
    {
        if (u.name == name)
        {
            return &u;
        }
    }

    return nullptr;
}

std::string RuleSchema::markdown()
{
    std::string md = "| Object | Field | Type | Fact it reads | Allowed operators |\n|---|---|---|---|---|\n";

    for (const ObjectDef& o : objects())
    {
        for (const FieldDef& f : o.fields)
        {
            const std::string path = o.keyed ? o.name + ".<name>." + f.name : o.name + "." + f.name;

            md += "| `" + path + "` | " + f.description + " | " + typeName(f.type) +
                  (f.choices.empty() ? std::string() : " (`\"" + Text::join(f.choices, "\"`, `\"") + "\"`)") +
                  (f.baseUnit.empty() ? std::string() : " (reported in " + f.baseUnit + ")") + " | `" +
                  Text::replaceAll(f.factKey, "%1", "<name>") + "` | `" + Text::join(operatorsFor(f.type), "`, `") +
                  "`, `exists`, `missing` |\n";
        }
    }

    md += "\nSize units: " + Text::join(unitNames(sizeUnits()), ", ") +
          ". Duration units: " + Text::join(unitNames(durationUnits()), ", ") + ".\n";
    return md;
}

} // namespace updraft::fleet
