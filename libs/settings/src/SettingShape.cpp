#include "updraft/settings/SettingShape.h"

#include "BootRules.h"
#include "Make.h"
#include "PoolForm.h"
#include "ProxmoxRules.h"
#include "SystemForms.h"
#include "updraft/base/NetNames.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/fleet/Collect.h"
#include "updraft/model/InstallSchedule.h"
#include "updraft/model/MaintenanceWindow.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/rule_lang/Packages.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingCheck.h"
#include "updraft/settings/SettingPart.h"
#include "VmRules.h"
#include "Words.h"

#include <algorithm>
#include <map>

namespace updraft::settings
{

using base::Json;
using base::Text;
using Part = SettingPart;
using Rules = SettingCheck;
using Check = SettingPart::Check;

namespace
{

template <class T>
std::string parsed(const Json& v)
{
    std::string why;

    return T::fromJson(v, &why) ? std::string() : Rules::sentence(why);
}

SettingShape schedule()
{
    SettingShape shape;
    shape.parts = Make::schedule({});
    shape.problem = &parsed<InstallSchedule>;
    shape.words = &Words::schedule;

    return shape;
}

// What has to be there, by the names of the fields.
std::string missing(const std::vector<Part>& parts, const Json& o)
{
    for (const Part& p : parts)
    {
        if (p.has && !p.has(o))
        {
            continue;
        }

        if (p.needed && !p.isSet(o))
        {
            return "Fill in: " + p.label;
        }

        const Json at = p.key.empty() ? o : SettingsSchema::at(o, p.key);
        if (const std::string why = p.problem(p.kind == Part::Secret ? at.asString() : p.read(o)); !why.empty())
        {
            return p.label + ": " + why;
        }
    }

    return {};
}

SettingShape filled(std::vector<Part> parts, std::function<std::string(const Json&)> words)
{
    SettingShape shape;
    shape.parts = parts;

    shape.problem = [parts = std::move(parts)](const Json& o)
    {
        return missing(parts, o);
    };

    shape.words = std::move(words);
    return shape;
}

SettingShape proxmox()
{
    Part ca = Make::text("ca_file", "Its certificate authority", &Rules::path, "A .pem file. Empty: the system's own.");
    ca.file = true;

    const auto words = [](const Json& o)
    {
        return o["url"].asString();
    };

    return filled(
    {
        Make::text("url", "Address", &ProxmoxRules::url, "https://<host>:8006", true),
        Make::text("page", "Address for browsers", &ProxmoxRules::page, "Empty: the fleet isn't told one."),
        Make::text("node", "Node", &ProxmoxRules::id, "", true),
        Make::text("storage", "Storage", &ProxmoxRules::id, "", true),
        Make::text("pool", "Pool", &ProxmoxRules::id, "Empty: none."),
        Make::secret("token", "Token", &ProxmoxRules::token, "As user@realm!name=secret.", true), ca
    },
                  words);
}

}

std::string SettingShape::nothing(const Json&)
{
    return {};
}

SettingShape SettingShape::window()
{
    SettingShape shape;
    Part when = Make::choice("", "Installs", { "At certain hours", "At any time" }, {});

    when.which = [](const Json& o)
    {
        return o.size() == 0 ? 1 : 0;
    };

    when.pick = [](Json* o, int i)
    {
        *o = i == 1 ? Json(Json::Object{}) : o->size() > 0 ? *o : Json().set("start", "").set("end", "");
    };

    const auto hours = [](const Json& o)
    {
        return o.size() > 0;
    };

    Part from = Make::text("start", "From", &Rules::time, "Such as 22:00, the machine's own time.", true);
    Part to = Make::text("end", "Until", &Rules::time, "Earlier than the start: the next morning.", true);
    Part on = Make::days("days");

    for (Part* p : { &from, &to, &on })
    {
        p->has = hours;
    }

    shape.parts = { when, from, to, on };
    shape.fresh = Json().set("start", "").set("end", "");
    shape.problem = &parsed<MaintenanceWindow>;
    shape.words = &Words::window;
    return shape;
}

std::string SettingShape::nearbyProblem(const Json& o)
{
    if (o.size() == 0)
    {
        return "Fill in one of them.";
    }

    if (o.contains("serve") && !o["serve"]["enabled"].isBool())
    {
        return "Say whether it hands them out.";
    }

    if (o["serve"]["enabled"].asBool() && o["serve"]["bind"].asString().empty())
    {
        return "Fill in: Its address";
    }

    return o["from"].size() > 8 ? "At most 8 addresses." : "";
}

SettingShape SettingShape::nearby()
{
    SettingShape shape;

    shape.parts =
    {
        Make::choice("serve.enabled", "Hands updates to others", { "Not set", "Yes", "No" },
                     { Json(), Json(true), Json(false) }),
        Make::text("serve.bind", "Its address", &Rules::address,
                   "One IP address of that machine, so this is best set for one machine."),
        Make::number("serve.port", "Port", 1, 65535),
        Make::lines("from", "Gets updates from", &Rules::peer,
                    "One address a line, such as http://10.0.0.5:8071. At most 8.")
    };

    shape.problem = &nearbyProblem;

    shape.words = [](const Json& o)
    {
        std::vector<std::string> out;

        if (o["serve"]["enabled"].asBool())
        {
            out.push_back("hands out at " + o["serve"]["bind"].asString());
        }

        if (o["from"].size() > 0)
        {
            out.push_back("from " + o["from"][0].asString() + Words::more(o["from"].size()));
        }

        return out.empty() ? std::string("Off") : Words::upper(Text::join(out, "; "));
    };

    return shape;
}

bool SettingShape::isPackage(const Json& p)
{
    return p.contains("package");
}

Part SettingShape::productKind()
{
    Part part = Make::choice("", "Comes from", { "Releases", "The system's packages" }, {},
                             "Releases: the place under “Where updates come from”.");

    part.which = [](const Json& o)
    {
        return isPackage(o) ? 1 : 0;
    };

    part.pick = [](Json* o, int i)
    {
        for (const char* key :
        {
            "repo", "tag_prefix", "install_mode", "install_dir", "self", "self_confirm_ms", "self_swap_timeout_ms",
            "package"
        })
        {
            o->erase(key);
        }

        if (i == 1)
        {
            o->set("package", Json().set("name", ""));
        }
    };

    return part;
}

std::string SettingShape::productProblem(const Json& p)
{
    const std::string& name = p["name"].asString();

    if (name.empty())
    {
        return "Fill in: Name";
    }

    if (isPackage(p) && p["package"]["name"].asString().empty())
    {
        return "Fill in: Package";
    }

    if (isPackage(p) || !p.contains("repo"))
    {
        if (const std::string why = Rules::segment(name); !why.empty())
        {
            return why;
        }
    }

    return p.contains("install_schedule") ? parsed<InstallSchedule>(p["install_schedule"]) : std::string();
}

std::string SettingShape::productsProblem(const Json& all)
{
    std::vector<std::string> names;
    std::vector<std::string> packages;

    const auto twice = [](std::vector<std::string>* seen, const std::string& one)
    {
        const bool had = std::find(seen->begin(), seen->end(), one) != seen->end();

        seen->push_back(one);
        return had;
    };

    for (const Json& p : all.array())
    {
        const std::string& called = p["name"].asString();

        if (const std::string why = productProblem(p); !why.empty())
        {
            return called.empty() ? why : called + ": " + why;
        }

        if (twice(&names, called) || (isPackage(p) && twice(&packages, p["package"]["name"].asString())))
        {
            return called + " is there twice.";
        }
    }

    return {};
}

SettingShape SettingShape::productList(std::vector<Part> parts)
{
    SettingShape shape;
    shape.layout = SettingShape::List;
    shape.entry = "Product";
    shape.parts = std::move(parts);
    shape.problem = &productsProblem;

    shape.words = [](const Json& p)
    {
        return isPackage(p)         ? "Package " + p["package"]["name"].asString()
               : p.contains("repo") ? p["repo"].asString()
                                    : std::string("Releases");
    };

    return shape;
}

SettingShape SettingShape::products()
{
    Part repo = Make::text("repo", "GitHub repository", &Rules::repo, "As owner/name. Only for updates from GitHub.");
    Part tag = Make::text("tag_prefix", "Tags start with");
    Part dir = Make::text("install_dir", "Folder", &Rules::path, "Empty: the usual place.");

    const auto check = [](const std::string& t)
    {
        return std::string(fleet::Packages::validName(t) ? "" : "A package's name.");
    };

    Part package = Make::text("package.name", "Package", check, "", true);
    Part mode =
        Make::choice("install_mode", "Install", { "As on the machine", "By itself", "Ask first", "Only download" },
                     { Json(), "auto", "ask", "download-only" });
    Part self = Make::choice("self", "It is the agent itself", { "No", "Yes" }, { Json(), true });
    Part confirm = Make::number("self_confirm_ms", "Confirmed after (ms)", 1, 86400000);
    Part swap = Make::number("self_swap_timeout_ms", "Given up after (ms)", 1, 86400000);
    package.has = &isPackage;

    for (Part* p : { &repo, &tag, &dir, &mode, &self })
    {
        p->has = [](const Json& o)
        {
            return !isPackage(o);
        };
    }

    for (Part* p : { &confirm, &swap })
    {
        p->has = [](const Json& o)
        {
            return o["self"].asBool();
        };
    }

    std::vector<Part> parts =
    {
        Make::text("name", "Name", {}, "", true),
        productKind(),
        repo,
        package,
        Make::text("channel", "Channel", {}, "“stable” when empty."),
        tag,
        mode,
        dir,
        Make::lines("health_check", "Check afterwards", {},
                    "A program and its arguments, one a line."),
        Make::number("health_check_timeout_ms", "The check may take (ms)", 1, 86400000)
    };

    for (Part& p : Make::schedule("install_schedule."))
    {
        parts.push_back(std::move(p));
    }

    for (Part* p : { &self, &confirm, &swap })
    {
        parts.push_back(*p);
    }

    return productList(std::move(parts));
}

// What legacy::Config takes: releases of an update server alone.
SettingShape SettingShape::oldProducts()
{
    std::vector<Part> parts =
    {
        Make::text("name", "Name", &Rules::segment, "", true),
        Make::text("channel", "Channel", {}, "“stable” when empty."),
        Make::text("tag_prefix", "Tags start with"),
        Make::choice("install_mode", "Install", { "As on the machine", "By itself", "Ask first" },
                     { Json(), "auto", "ask" }),
        Make::lines("health_check", "Check afterwards", {}, "A program and its arguments, one a line."),
        Make::number("health_check_timeout_ms", "The check may take (ms)", 1000, 3600000)
    };

    for (Part& p : Make::schedule("install_schedule."))
    {
        parts.push_back(std::move(p));
    }

    parts.push_back(Make::choice("self", "It is the agent itself", { "No", "Yes" }, { Json(), true }));
    return productList(std::move(parts));
}

SettingShape SettingShape::entries(Check pattern)
{
    SettingShape shape;
    shape.layout = SettingShape::Named;
    shape.entry = "Collection";
    shape.most = 64;
    shape.fresh = Json(Json::Array{});

    shape.nameProblem = [](const std::string& n)
    {
        return std::string(fleet::Collect::validName(n) ? "" : "At most 40 lower-case letters, digits, - and _.");
    };

    shape.parts =
    {
        Make::lines("", "Files", std::move(pattern),
                    "One path a line; * and ? in the file name. At most 32.", true)
    };

    shape.problem = [](const Json& all)
    {
        for (const auto& [name, paths] : all.object())
        {
            if (paths.size() < 1 || paths.size() > 32)
            {
                return name + ": 1 to 32 paths.";
            }
        }

        return std::string();
    };

    shape.words = [](const Json& paths)
    {
        return paths[0].asString() + Words::more(paths.size());
    };

    return shape;
}

SettingShape SettingShape::templates()
{
    SettingShape shape;
    shape.layout = SettingShape::Named;
    shape.entry = "Template";
    shape.fresh = Json("");
    shape.nameProblem = &VmRules::name;

    shape.parts =
    {
        Make::text("", "Where it is", {},
                   "The path of a .vmx or .vhdx, a VM's name, or its Proxmox number.", true)
    };

    shape.problem = &nothing;

    shape.words = [](const Json& t)
    {
        return t.asString();
    };

    return shape;
}

std::string SettingShape::imagesProblem(const Json& all)
{
    for (const auto& [name, image] : all.object())
    {
        const std::string file = image["file"].asString();

        if (file.empty() && image["proxmox"].asString().empty())
        {
            return name + ": Fill in: File";
        }

        if (!file.empty() && image["format"].asString().empty() &&
            !VmRules::ends(file, { ".qcow2", ".raw", ".vmdk", ".vhdx" }))
        {
            return name + ": Its name does not say the format.";
        }
    }

    return {};
}

SettingShape SettingShape::images()
{
    SettingShape shape;
    shape.layout = SettingShape::Named;
    shape.entry = "Disk image";
    shape.nameProblem = &VmRules::name;

    shape.parts =
    {
        Make::text("file", "File", &Rules::path,
                   "On the machine with the hypervisor: .qcow2, .raw, .vmdk or .vhdx."),
        Make::choice("format", "Format", { "As its name says", "qcow2", "raw", "vmdk", "vhdx" },
                     { Json(), "qcow2", "raw", "vmdk", "vhdx" }, "For a name like .img."),
        Make::text("seed", "First start (cloud-init)", &Rules::path,
                   "A user-data file, such as one that lets you sign in. Empty: none."),
        Make::text("proxmox", "On Proxmox", &VmRules::volume, "<storage>:import/<file>")
    };

    for (const int i : { 0, 2 })
    {
        shape.parts[std::size_t(i)].file = true;
    }

    shape.problem = &imagesProblem;

    shape.words = [](const Json& i)
    {
        return i["file"].asString().empty() ? i["proxmox"].asString() : i["file"].asString();
    };

    return shape;
}

// A network's name on each hypervisor, by the rules of the agent's hosts.
std::vector<Part> SettingShape::networkParts()
{
    struct Def
    {
        const char* key;
        const char* label;
        bool (*good)(const std::string&);
        const char* hint;
    };

    static const std::vector<Def> all
    {
        {
            "fusion",
            "VMware Fusion",
            &VmRules::fusion,
            "nat, hostonly, bridged or vmnet and a number."
        },
        {
            "utm",
            "UTM",
            &VmRules::utm,
            "shared, host or bridged:<interface>."
        },
        {
            "libvirt",
            "libvirt",
            &VmRules::libvirt,
            "user or bridge:<interface>."
        },
        {
            "hyperv",
            "Hyper-V",
            &VmRules::hyperv,
            "The name of a virtual switch."
        },
        {
            "tart",
            "Tart",
            &VmRules::tart,
            "shared, host or bridged:<interface>."
        },
        {
            "virtualbox",
            "VirtualBox",
            &VmRules::virtualbox,
            "nat, or natnetwork:, hostonly:, hostonlynet: or bridged: and a name."
        },
        {
            "proxmox",
            "Proxmox",
            &VmRules::proxmox,
            "A bridge, or <bridge>:<vlan tag>."
        },
        {
            "qemu",
            "QEMU",
            &VmRules::qemu,
            "user, the only one there is."
        }
    };

    std::vector<Part> parts;

    for (const Def& d : all)
    {
        auto check = [d](const std::string& t)
        {
            return std::string(t.size() <= 140 && d.good(t) ? "" : d.hint);
        };

        parts.push_back(Make::text(d.key, d.label, std::move(check), d.hint));
    }

    return parts;
}

SettingShape SettingShape::networks()
{
    SettingShape shape;
    shape.layout = SettingShape::Named;
    shape.entry = "Network";
    shape.nameProblem = &VmRules::name;
    shape.parts = networkParts();

    shape.problem = [](const Json& all)
    {
        for (const auto& [name, net] : all.object())
        {
            if (net.size() == 0)
            {
                return name + ": Say what it is on one hypervisor.";
            }
        }

        return std::string();
    };

    shape.words = [parts = shape.parts](const Json& net)
    {
        std::vector<std::string> out;

        for (const Part& p : parts)
        {
            if (const std::string content = p.read(net); !content.empty())
            {
                out.push_back(p.label + " " + content);
            }
        }

        return Text::join(out, ", ");
    };

    return shape;
}

SettingShape SettingShape::proxy(bool old)
{
    Part kind = old ? Make::choice("kind", "Kind", { "HTTP", "None, not the system's either" }, { "http", "none" })
                    : Make::choice("kind", "Kind", { "HTTP", "HTTPS", "SOCKS 5", "None, not the system's either" },
                                   { "http", "https", "socks5", "none" });

    const auto used = [](const Json& o)
    {
        return o["kind"].asString() != "none";
    };

    const auto hostProblem = [](const std::string& t)
    {
        return Rules::word(t, ".-:", 253, ".-:") ? std::string() : Rules::host(t);
    };

    Part host = Make::text("host", "Host", hostProblem, "", true);
    Part port = Make::number("port", "Port", 1, 65535);
    Part user = Make::text("user", "User name");
    Part password = Make::secret("password", "Password", {});

    for (Part* p : { &host, &port, &user })
    {
        p->has = used;
    }

    password.has = [used](const Json& o)
    {
        return used(o) && !o["user"].asString().empty();
    };

    auto words = [used](const Json& o)
    {
        if (!used(o))
        {
            return std::string("None");
        }

        return o["host"].asString() + (o["port"].integer() ? ":" + std::to_string(*o["port"].integer()) : "") +
               (o["user"].asString().empty() ? "" : ", signed in as " + o["user"].asString());
    };

    SettingShape shape = filled({ kind, host, port, user, password }, std::move(words));
    shape.fresh = Json().set("kind", "http");

    return shape;
}

SettingShape SettingShape::bootFile()
{
    const auto words = [](const Json& o)
    {
        return o["name"].asString();
    };

    return filled(
    {
        Make::text("name", "File", &BootRules::file, "In the downloads folder.", true),
        Make::text("sha256", "SHA-256", &BootRules::hash, "So that no other file is handed out.", true)
    },
                  words);
}

SettingShape SettingShape::addressRange()
{
    const auto words = [](const Json& o)
    {
        return o["first"].asString() + " to " + o["last"].asString();
    };

    return filled(
        { Make::text("first", "From", &Rules::ipv4, "", true), Make::text("last", "To", &Rules::ipv4, "", true) },
        words);
}

SettingShape SettingShape::windowsShare()
{
    std::vector<Part> parts =
    {
        Make::text("share", "Share with Windows", &BootRules::share, "As \\\\host\\name.",
                   true),
        Make::number("share_port", "Port", 1, 65535, "Empty: the usual one."),
        Make::text("share_user", "User name", &BootRules::plain, "", true),
        Make::secret("share_password", "Password", &BootRules::plain, "", true)
    };

    for (const char* arch : { "amd64", "arm64" })
    {
        const std::string key = std::string("wimboot_") + arch;

        parts.push_back(Make::text(key + ".name", arch[1] == 'm' ? "wimboot, x64" : "wimboot, ARM", &BootRules::file,
                                   "In the downloads folder."));
        parts.push_back(
            Make::text(key + ".sha256", arch[1] == 'm' ? "Its SHA-256, x64" : "Its SHA-256, ARM", &BootRules::hash));
    }

    const auto words = [](const Json& o)
    {
        return o["share"].asString();
    };

    SettingShape shape = filled(parts, words);

    shape.problem = [parts = std::move(parts)](const Json& o)
    {
        if (const std::string why = missing(parts, o); !why.empty())
        {
            return why;
        }

        const Json& wimbootAmd64 = o["wimboot_amd64"];
        const Json& arm = o["wimboot_arm64"];

        for (const Json* one : { &wimbootAmd64, &arm })
        {
            if (one->size() == 1)
            {
                return std::string("A wimboot needs its name and its SHA-256.");
            }
        }

        return std::string(wimbootAmd64.size() + arm.size() == 0 ? "Fill in: wimboot, x64" : "");
    };

    return shape;
}

SettingShape SettingShape::admins()
{
    SettingShape shape;
    shape.layout = SettingShape::Named;
    shape.entry = "Account";
    shape.most = 32;
    shape.fresh = Json(60);
    shape.nameProblem = &fleet::AccountChange::nameProblem;

    shape.parts =
    {
        Make::number("", "At most, each time (minutes)", fleet::AccountChange::kLeastMinutes,
                     fleet::AccountChange::kMostMinutes,
                     "Accounts on a machine has them to choose from.")
    };

    shape.problem = [](const Json& all)
    {
        for (const auto& [name, most] : all.object())
        {
            if (!most.integer())
            {
                return name + ": Say for how long at most.";
            }
        }

        return std::string();
    };

    shape.words = [](const Json& most)
    {
        return fleet::AccountChange::howLong(int(most.asInt()));
    };

    return shape;
}

const std::map<std::string, SettingShape>& SettingShape::shapes()
{
    static const std::map<std::string, SettingShape> all
    {
        {
            "maintenance_window",
            window()
        },
        {
            "restart.window",
            window()
        },
        {
            "install_schedule",
            schedule()
        },
        {
            "nearby",
            nearby()
        },
        {
            "products",
            products()
        },
        {
            "collect.entries",
            entries(&Rules::pattern)
        },
        {
            "vms.templates",
            templates()
        },
        {
            "vms.networks",
            networks()
        },
        {
            "vms.images",
            images()
        },
        {
            "vms.pools",
            PoolForm::shape()
        },
        {
            "vms.proxmox",
            proxmox()
        },
        {
            "self_service.admin",
            admins()
        },
        {
            "proxy",
            proxy(false)
        },
        {
            "netboot.dhcp_range",
            addressRange()
        },
        {
            "netboot.ipxe.bios",
            bootFile()
        },
        {
            "netboot.ipxe.efi",
            bootFile()
        },
        {
            "netboot.ipxe.arm64",
            bootFile()
        },
        {
            "netboot.windows",
            windowsShare()
        },
        {
            "system.services",
            SystemForms::services()
        },
        {
            "system.files",
            SystemForms::files()
        },
        {
            "system.registry",
            SystemForms::registry()
        },
        {
            "system.preferences",
            SystemForms::preferences()
        }
    };

    return all;
}

const SettingShape* SettingShape::of(const std::string& path, For whom)
{
    static const std::map<std::string, SettingShape> old
    {
        {
            "products",
            oldProducts()
        },
        {
            "collect.entries",
            entries({})
        },
        {
            "proxy",
            proxy(true)
        }
    };

    if (const auto it = old.find(path); whom == For::OldClients && it != old.end())
    {
        return &it->second;
    }

    const auto it = shapes().find(path);

    return it == shapes().end() ? nullptr : &it->second;
}

std::vector<std::string> SettingShape::paths()
{
    std::vector<std::string> all;

    for (const auto& [path, shape] : shapes())
    {
        all.push_back(path);
    }

    return all;
}

std::string SettingShape::summary(const Json& value) const
{
    if (layout == One)
    {
        return words(value);
    }

    std::vector<std::string> names;

    if (layout == List)
    {
        for (const Json& one : value.array())
        {
            names.push_back(one["name"].asString());
        }
    }
    else
    {
        for (const auto& [name, one] : value.object())
        {
            names.push_back(name);
        }
    }

    return names.empty() ? "None" : base::Text::join(names, ", ");
}

} // namespace updraft::settings
