#include "updraft/settings/SettingShape.h"

#include "updraft/base/NetNames.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/fleet/Collect.h"
#include "updraft/fleet/Packages.h"
#include "updraft/fleet/Vms.h"
#include "updraft/model/InstallSchedule.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/model/SystemItems.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingCheck.h"

#include <algorithm>
#include <map>

namespace updraft::settings
{

using base::Json;
using base::Text;
using base::Url;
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

// Sentences about a value, for lists and summaries.
class Words
{
public:
    static std::vector<std::string> days(const Json& days)
    {
        std::vector<std::string> out;

        for (const Json& d : days.array())
        {
            out.push_back(Text::lower(d.asString().substr(0, 3)));
        }

        return out;
    }

    static std::string dayNames(const Json& list)
    {
        static const std::vector<std::string> known{ "mon", "tue", "wed", "thu", "fri", "sat", "sun" };
        std::vector<std::string> out;

        for (const std::string& d : days(list))
        {
            if (std::find(known.begin(), known.end(), d) != known.end())
            {
                out.push_back(upper(d));
            }
        }

        return out.empty() ? "Every day" : Text::join(out, ", ");
    }

    static std::string upper(std::string s)
    {
        if (!s.empty() && s[0] >= 'a' && s[0] <= 'z')
        {
            s[0] = char(s[0] - 'a' + 'A');
        }

        return s;
    }

    static std::string window(const Json& w)
    {
        return w.size() == 0 ? "At any time"
                             : dayNames(w["days"]) + ", " + w["start"].asString() + " to " + w["end"].asString();
    }

    static std::string schedule(const Json& s)
    {
        std::vector<std::string> out;

        if (s.contains("install_at"))
        {
            out.push_back("not before " + Text::replaceAll(s["install_at"].asString(), "T", " "));
        }

        if (s.contains("at"))
        {
            out.push_back(dayNames(s["days"]) + " at " + s["at"].asString() + ", for " +
                          std::to_string(s["duration_minutes"].asInt(120)) + " min");
        }

        return upper(Text::join(out, "; "));
    }

    static std::string more(std::size_t count)
    {
        return count > 1 ? " and " + std::to_string(count - 1) + " more" : "";
    }
};

// The fields shapes are made of.
class Make
{
public:
    static Part text(const std::string& key, const char* label, Check check = {}, const char* hint = "",
                     bool needed = false)
    {
        Part p;
        p.key = key;
        p.label = label;
        p.hint = hint;
        p.check = std::move(check);
        p.needed = needed;
        return p;
    }

    static Part number(const std::string& key, const char* label, std::int64_t least, std::int64_t most,
                       const char* hint = "")
    {
        Part p = text(key, label, {}, hint);
        p.kind = Part::Number;
        p.least = least;
        p.most = most;
        return p;
    }

    static Part choice(const std::string& key, const char* label, std::vector<std::string> words,
                       std::vector<Json> values, const char* hint = "")
    {
        Part p = text(key, label, {}, hint);
        p.kind = Part::Choice;
        p.choices = std::move(words);
        p.values = std::move(values);
        return p;
    }

    static Part lines(const std::string& key, const char* label, Check check, const char* hint, bool needed = false)
    {
        Part p = text(key, label, std::move(check), hint, needed);
        p.kind = Part::Lines;
        return p;
    }

    static Part days(const std::string& key)
    {
        Part p = text(key, "Days", {}, "None ticked: every day.");
        p.kind = Part::Days;
        return p;
    }

    static Part secret(const std::string& key, const char* label, Check check, const char* hint = "",
                       bool needed = false)
    {
        Part p = text(key, label, std::move(check), hint, needed);
        p.kind = Part::Secret;
        return p;
    }

    // "at", "days", ... of a schedule that is the setting itself, or a part of a product.
    static std::vector<Part> schedule(const std::string& under)
    {
        return
        {
            text(under + "at", "Starts at", &Rules::time, "Such as 02:30, the machine's own time."),
            days(under + "days"), number(under + "duration_minutes", "For (min)", 1, 1439, "120 when empty."),
            text(under + "install_at", "Not before", &Rules::moment, "Such as 2026-12-20T02:00.")
        };
    }
};

std::string nothing(const Json&)
{
    return {};
}

SettingShape window()
{
    SettingShape s;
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

    Part from = Make::text("start", "From", &Rules::time, "Such as 22:00, the machine's own time.", true),
         to = Make::text("end", "Until", &Rules::time, "Earlier than the start: the next morning.", true),
         on = Make::days("days");

    for (Part* p : { &from, &to, &on })
    {
        p->has = hours;
    }

    s.parts = { when, from, to, on };
    s.fresh = Json().set("start", "").set("end", "");
    s.problem = &parsed<MaintenanceWindow>;
    s.words = &Words::window;
    return s;
}

SettingShape schedule()
{
    SettingShape s;
    s.parts = Make::schedule({});
    s.problem = &parsed<InstallSchedule>;
    s.words = &Words::schedule;
    return s;
}

std::string nearbyProblem(const Json& o)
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

SettingShape nearby()
{
    SettingShape s;

    s.parts =
    {
        Make::choice("serve.enabled", "Hands updates to others", { "Not set", "Yes", "No" },
                     { Json(), Json(true), Json(false) }),
        Make::text("serve.bind", "Its address", &Rules::address,
                   "One IP address of that machine, so this is best set for one machine."),
        Make::number("serve.port", "Port", 1, 65535),
        Make::lines("from", "Gets updates from", &Rules::peer,
                    "One address a line, such as http://10.0.0.5:8071. At most 8.")
    };

    s.problem = &nearbyProblem;
    s.words = [](const Json& o)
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

    return s;
}

// ---- products

bool isPackage(const Json& p)
{
    return p.contains("package");
}

Part productKind()
{
    Part p = Make::choice("", "Comes from", { "Releases", "The system's packages" }, {},
                          "Releases: the place under “Where updates come from”.");
    p.which = [](const Json& o)
    {
        return isPackage(o) ? 1 : 0;
    };

    p.pick = [](Json* o, int i)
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

    return p;
}

std::string productProblem(const Json& p)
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

std::string productsProblem(const Json& all)
{
    std::vector<std::string> names, packages;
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

SettingShape productList(std::vector<Part> parts)
{
    SettingShape s;
    s.layout = SettingShape::List;
    s.entry = "Product";
    s.parts = std::move(parts);
    s.problem = &productsProblem;
    s.words = [](const Json& p)
    {
        return isPackage(p)         ? "Package " + p["package"]["name"].asString()
               : p.contains("repo") ? p["repo"].asString()
                                    : std::string("Releases");
    };

    return s;
}

SettingShape products()
{
    Part repo = Make::text("repo", "GitHub repository", &Rules::repo, "As owner/name. Only for updates from GitHub."),
         tag = Make::text("tag_prefix", "Tags start with"),
         dir = Make::text("install_dir", "Folder", &Rules::path, "Empty: the usual place.");
    Part package = Make::text(
        "package.name", "Package",
        [](const std::string& t)
        {
            return std::string(fleet::Packages::validName(t) ? "" : "A package's name.");
        },
        "", true);
    Part mode =
        Make::choice("install_mode", "Install", { "As on the machine", "By itself", "Ask first", "Only download" },
                     { Json(), "auto", "ask", "download-only" });
    Part self = Make::choice("self", "It is the agent itself", { "No", "Yes" }, { Json(), true }),
         confirm = Make::number("self_confirm_ms", "Confirmed after (ms)", 1, 86400000),
         swap = Make::number("self_swap_timeout_ms", "Given up after (ms)", 1, 86400000);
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
SettingShape oldProducts()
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

// ---- files

SettingShape entries(Check pattern)
{
    SettingShape s;
    s.layout = SettingShape::Named;
    s.entry = "Collection";
    s.most = 64;
    s.fresh = Json(Json::Array{});
    s.nameProblem = [](const std::string& n)
    {
        return std::string(fleet::Collect::validName(n) ? "" : "At most 40 lower-case letters, digits, - and _.");
    };

    s.parts =
    {
        Make::lines("", "Files", std::move(pattern), "One path a line; * and ? in the file name. At most 32.",
                    true)
    };

    s.problem = [](const Json& all)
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

    s.words = [](const Json& paths)
    {
        return paths[0].asString() + Words::more(paths.size());
    };

    return s;
}

// ---- virtual machines, by the rules the agent reads them with (AgentConfig)

class VmRules
{
public:
    static std::string name(const std::string& n)
    {
        return fleet::Vms::validName(n) ? "" : "At most 40 lower-case letters, digits and -, starting with a letter.";
    }

    static bool ends(const std::string& file, std::initializer_list<const char*> with)
    {
        const std::string low = Text::lower(file);
        return std::any_of(with.begin(), with.end(),
                           [&](const char* e)
                           {
                               return low.ends_with(e);
                           });
    }

    static std::string volume(const std::string& t)
    {
        const std::size_t at = t.find(":import/");
        const std::string file = at == std::string::npos ? "" : t.substr(at + 8);
        const bool image = file.ends_with(".qcow2") || file.ends_with(".raw") || file.ends_with(".vmdk");
        const std::size_t dot = file.rfind('.');
        const bool good = image && word(t.substr(0, at)) && word(file.substr(0, dot));
        return good ? "" : "<storage>:import/<file>, a .qcow2, .raw or .vmdk.";
    }

    static bool word(std::string_view t, std::size_t most = 1000) { return Rules::word(t, "_.-", most, "_"); }

    static bool letters(std::string_view t) { return Rules::word(t, "", 15, ""); }

    // `prefix` and a name of `most` characters without control characters.
    static bool named(const std::string& t, const std::string& prefix, std::size_t most)
    {
        if (!t.starts_with(prefix))
        {
            return false;
        }

        const std::string rest = t.substr(prefix.size());
        return !rest.empty() && rest.size() <= most &&
               std::none_of(rest.begin(), rest.end(),
                            [](char c)
                            {
                                return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
                            });
    }

    static bool numberTo(const std::string& t, int most)
    {
        std::int64_t n = 0;
        return !t.empty() && t.size() <= 4 && Text::toInt64(t, &n) && n >= 0 && n <= most && t[0] != '+' && t[0] != '-';
    }

    static bool fusion(const std::string& t)
    {
        return t == "nat" || t == "hostonly" || t == "bridged" ||
               (t.starts_with("vmnet") && t.size() <= 8 && numberTo(t.substr(5), 999));
    }

    static bool utm(const std::string& t)
    {
        return t == "shared" || t == "host" || (t.starts_with("bridged:") && letters(t.substr(8)));
    }

    static bool libvirt(const std::string& t)
    {
        return t == "user" || (t.starts_with("bridge:") && word(t.substr(7), 15));
    }

    static bool hyperv(const std::string& t)
    {
        return named(t, "", 64) && t.find_first_of("*?[]`") == std::string::npos;
    }

    static bool tart(const std::string& t) { return utm(t) && t != "bridged:list"; }

    static bool virtualbox(const std::string& t)
    {
        return t == "nat" || named(t, "natnetwork:", 128) || named(t, "hostonly:", 128) ||
               named(t, "hostonlynet:", 128) || named(t, "bridged:", 128);
    }

    static bool proxmox(const std::string& t)
    {
        const std::size_t colon = t.find(':');
        const std::string tag = colon == std::string::npos ? "1" : t.substr(colon + 1);
        return word(t.substr(0, colon), 15) && tag[0] != '0' && numberTo(tag, 4094);
    }

    static bool qemu(const std::string& t) { return t == "user"; }
};

SettingShape templates()
{
    SettingShape s;
    s.layout = SettingShape::Named;
    s.entry = "Template";
    s.fresh = Json("");
    s.nameProblem = &VmRules::name;

    s.parts =
    {
        Make::text("", "Where it is", {}, "The path of a .vmx or .vhdx, a VM's name, or its Proxmox number.",
                   true)
    };

    s.problem = &nothing;
    s.words = [](const Json& t)
    {
        return t.asString();
    };

    return s;
}

std::string imagesProblem(const Json& all)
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

SettingShape images()
{
    SettingShape s;
    s.layout = SettingShape::Named;
    s.entry = "Disk image";
    s.nameProblem = &VmRules::name;

    s.parts =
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
        s.parts[std::size_t(i)].file = true;
    }

    s.problem = &imagesProblem;
    s.words = [](const Json& i)
    {
        return i["file"].asString().empty() ? i["proxmox"].asString() : i["file"].asString();
    };

    return s;
}

// A network's name on each hypervisor, by the rules of the agent's hosts.
std::vector<Part> networkParts()
{
    struct Def
    {
        const char *key, *label;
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
        parts.push_back(Make::text(
            d.key, d.label,
            [d](const std::string& t)
            {
                return std::string(t.size() <= 140 && d.good(t) ? "" : d.hint);
            },
            d.hint));
    }

    return parts;
}

SettingShape networks()
{
    SettingShape s;
    s.layout = SettingShape::Named;
    s.entry = "Network";
    s.nameProblem = &VmRules::name;
    s.parts = networkParts();
    s.problem = [](const Json& all)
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

    s.words = [parts = s.parts](const Json& net)
    {
        std::vector<std::string> out;

        for (const Part& p : parts)
        {
            if (const std::string t = p.read(net); !t.empty())
            {
                out.push_back(p.label + " " + t);
            }
        }

        return Text::join(out, ", ");
    };

    return s;
}

class ProxmoxRules
{
public:
    static std::string url(const std::string& t)
    {
        const auto u = Url::parse(t);
        const bool plain = u && !u->host().empty() && u->userInfo().empty() && !u->hasQuery() && !u->hasFragment() &&
                           (u->path().empty() || u->path() == "/");
        const bool here = u && u->scheme() == "http" && (u->host() == "127.0.0.1" || u->host() == "localhost");
        return plain && (u->scheme() == "https" || here) ? "" : "An address like https://pve.example.org:8006.";
    }

    static std::string id(const std::string& t)
    {
        return Rules::word(t, "-_.", 64, "_") ? "" : "A name of letters, digits, - _ and .";
    }

    static std::string token(const std::string& t)
    {
        const std::size_t at = t.find('@'), bang = t.find('!'), equals = t.find('=');
        const bool order = at != std::string::npos && bang != std::string::npos && equals != std::string::npos &&
                           at < bang && bang < equals;
        const bool good = order && Rules::word(t.substr(0, at), "-_.+", 64, "-_.+") &&
                          Rules::word(t.substr(at + 1, bang - at - 1), "-_.", 32, "-_.") &&
                          Rules::word(t.substr(bang + 1, equals - bang - 1), "-_.", 64, "-_.") &&
                          Rules::word(t.substr(equals + 1), "-", 128, "-");
        return good ? "" : "As user@realm!name=secret.";
    }
};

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
    SettingShape s;
    s.parts = parts;
    s.problem = [parts = std::move(parts)](const Json& o)
    {
        return missing(parts, o);
    };

    s.words = std::move(words);
    return s;
}

SettingShape proxmox()
{
    Part ca = Make::text("ca_file", "Its certificate authority", &Rules::path, "A .pem file. Empty: the system's own.");
    ca.file = true;
    return filled(
    {
        Make::text("url", "Address", &ProxmoxRules::url, "https://<host>:8006", true),
        Make::text("node", "Node", &ProxmoxRules::id, "", true),
        Make::text("storage", "Storage", &ProxmoxRules::id, "", true),
        Make::text("pool", "Pool", &ProxmoxRules::id, "Empty: none."),
        Make::secret("token", "Token", &ProxmoxRules::token, "As user@realm!name=secret.", true), ca
    },
                  [](const Json& o)
                  {
                      return o["url"].asString();
                  });
}

// ---- the way to updates

SettingShape proxy(bool old)
{
    Part kind = old ? Make::choice("kind", "Kind", { "HTTP", "None, not the system's either" }, { "http", "none" })
                    : Make::choice("kind", "Kind", { "HTTP", "HTTPS", "SOCKS 5", "None, not the system's either" },
                                   { "http", "https", "socks5", "none" });
    const auto used = [](const Json& o)
    {
        return o["kind"].asString() != "none";
    };

    Part host = Make::text(
             "host", "Host",
             [](const std::string& t)
             {
                 return Rules::word(t, ".-:", 253, ".-:") ? std::string() : Rules::host(t);
             },
             "", true),
         port = Make::number("port", "Port", 1, 65535);
    Part user = Make::text("user", "User name"), password = Make::secret("password", "Password", {});

    for (Part* p : { &host, &port, &user })
    {
        p->has = used;
    }

    password.has = [used](const Json& o)
    {
        return used(o) && !o["user"].asString().empty();
    };

    SettingShape s = filled({ kind, host, port, user, password },
                            [used](const Json& o)
                            {
                                if (!used(o))
                                {
                                    return std::string("None");
                                }

                                return o["host"].asString() +
                                       (o["port"].integer() ? ":" + std::to_string(*o["port"].integer()) : "") +
                                       (o["user"].asString().empty() ? "" : ", signed in as " + o["user"].asString());
                            });
    s.fresh = Json().set("kind", "http");
    return s;
}

// ---- the boot server

class BootRules
{
public:
    static std::string file(const std::string& n)
    {
        return n[0] != '.' && Rules::word(n, "._-+", 255, "_-+") ? "" : "The name of a file in the downloads folder.";
    }

    static std::string hash(const std::string& h)
    {
        return base::NetNames::sha256(h) ? "" : "64 digits and letters a to f.";
    }

    static std::string share(const std::string& t)
    {
        const std::size_t slash = t.size() > 2 ? t.find('\\', 2) : std::string::npos;
        const bool good = t.starts_with("\\\\") && slash != std::string::npos &&
                          Rules::word(t.substr(2, slash - 2), ".-", 253, ".-") &&
                          Rules::word(t.substr(slash + 1), "-_.$", 80, "-_.$");
        return good ? "" : "As \\\\host\\name.";
    }

    static std::string plain(const std::string& t)
    {
        const bool good =
            t.size() <= 128 && std::all_of(t.begin(), t.end(),
                                           [](char c)
                                           {
                                               return c > 0x20 && c < 0x7f &&
                                                      std::string_view("\"'%^&|<>!`").find(c) == std::string_view::npos;
                                           });
        return good ? "" : "Without spaces, quotes and % ^ & | < > !";
    }
};

SettingShape bootFile()
{
    return filled(
    {
        Make::text("name", "File", &BootRules::file, "In the downloads folder.", true),
        Make::text("sha256", "SHA-256", &BootRules::hash, "So that no other file is handed out.", true)
    },
                  [](const Json& o)
                  {
                      return o["name"].asString();
                  });
}

SettingShape addressRange()
{
    return filled(
        { Make::text("first", "From", &Rules::ipv4, "", true), Make::text("last", "To", &Rules::ipv4, "", true) },
        [](const Json& o)
        {
            return o["first"].asString() + " to " + o["last"].asString();
        });
}

SettingShape windowsShare()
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

    SettingShape s = filled(parts,
                            [](const Json& o)
                            {
                                return o["share"].asString();
                            });
    s.problem = [parts = std::move(parts)](const Json& o)
    {
        if (const std::string why = missing(parts, o); !why.empty())
        {
            return why;
        }

        const Json &x = o["wimboot_amd64"], &arm = o["wimboot_arm64"];

        for (const Json* one : { &x, &arm })
        {
            if (one->size() == 1)
            {
                return std::string("A wimboot needs its name and its SHA-256.");
            }
        }

        return std::string(x.size() + arm.size() == 0 ? "Fill in: wimboot, x64" : "");
    };

    return s;
}

SettingShape admins()
{
    SettingShape s;
    s.layout = SettingShape::Named;
    s.entry = "Account";
    s.most = 32;
    s.fresh = Json(60);
    s.nameProblem = &fleet::AccountChange::nameProblem;

    s.parts =
    {
        Make::number("", "At most, each time (minutes)", fleet::AccountChange::kLeastMinutes,
                     fleet::AccountChange::kMostMinutes, "Accounts on a machine has them to choose from.")
    };

    s.problem = [](const Json& all)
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

    s.words = [](const Json& most)
    {
        return fleet::AccountChange::howLong(int(most.asInt()));
    };

    return s;
}

// ---- the operating system

class SystemForms
{
public:
    static SettingShape services()
    {
        return list("Service", "system.services",
                    {
                        system({ "windows", "macos", "linux" }),
                        Make::text("service", "Service", &SystemItems::serviceProblem, "As the machine calls it.", true),
                        Make::choice("state", "Is", { "Running", "Off" }, { "running", "off" })
                    },
                    Json().set("system", "linux").set("state", "running"),
                    [](const Json& o)
                    {
                        return o["service"].asString() + (o["state"].asString() == "off" ? ": off" : ": running");
                    });
    }

    static SettingShape files()
    {
        Part text = Make::text("text", "Text", &SystemItems::textProblem,
                               "Not secret: the fleet server can read it. At most 16 KiB.");
        text.kind = Part::Block;
        return list("File", "system.files",
                    {
                        system(SystemItems::systems()), Make::text("path", "Path", &path, "The whole path there.", true),
                        text,
                        Make::choice("readers", "Who may read it",
                                     { "As it is; a new one everybody", "Everybody", "Only administrators" },
                                     { Json(), "everyone", "admins" }),
                        Make::text("restart", "Then restart", &SystemItems::serviceProblem,
                                   "A service that reads this file. Empty: none.")
                    },
                    Json().set("system", "linux").set("text", ""),
                    [](const Json& o)
                    {
                        return o["path"].asString();
                    });
    }

    static SettingShape registry()
    {
        return list(
            "Value", "system.registry",
            {
                Make::text("key", "Key in HKEY_LOCAL_MACHINE", &SystemItems::registryKeyProblem,
                           "Such as SOFTWARE\\Example.", true),
                Make::text("name", "Value name", &SystemItems::wordProblem, "Empty: the key's default value."),
                Make::choice("type", "Type",
                             { "Text", "Text with %variables%", "Number, 32 bits", "Number, 64 bits", "Several lines" },
                             { "sz", "expand", "dword", "qword", "multi" }),
                value()
            },
            Json().set("type", "sz").set("value", ""),
            [](const Json& o)
            {
                return o["key"].asString() + "\\" + o["name"].asString() + " = " + o["value"].asString();
            });
    }

    static SettingShape preferences()
    {
        return list("Preference", "system.preferences",
                    {
                        Make::text("file", "File in /Library/Preferences", &SystemItems::preferenceFileProblem,
                                   "Such as com.example.app.", true),
                        Make::text("key", "Key", &SystemItems::wordProblem, "", true), kinds(), typed(), answer()
                    },
                    Json().set("type", "text").set("value", ""),
                    [](const Json& o)
                    {
                        return o["file"].asString() + " " + o["key"].asString() + " = " + o["value"].asString();
                    });
    }

private:
    static bool left(const Json& o) { return o["leave"].asBool(); }

    static std::string path(const std::string& t)
    {
        return SystemItems::pathProblem("linux", t).empty() || SystemItems::pathProblem("windows", t).empty()
                   ? ""
                   : "The whole path of a file there.";
    }

    static bool yesNo(const Json& o) { return o["type"].asString() == "yesno"; }

    static Part value()
    {
        Part p = Make::text("value", "Value");
        p.kind = Part::Block;
        return p;
    }

    static Part typed()
    {
        Part p = value();
        p.has = [](const Json& o)
        {
            return !yesNo(o);
        };

        return p;
    }

    static Part answer()
    {
        Part p = Make::choice("yes", "Value", { "Yes", "No" }, {});
        p.which = [](const Json& o)
        {
            return o["value"].asString() == "yes" ? 0 : 1;
        };

        p.pick = [](Json* o, int i)
        {
            o->set("value", i == 0 ? "yes" : "no");
        };

        p.has = &yesNo;
        return p;
    }

    // A value of another type means nothing, so it goes.
    static Part kinds()
    {
        static const std::vector<std::string> types{ "text", "number", "yesno" };
        Part p = Make::choice("type", "Type", { "Text", "Number", "Yes or no" }, {});
        p.which = [](const Json& o)
        {
            return int(std::max<std::ptrdiff_t>(0, std::find(types.begin(), types.end(), o["type"].asString()) -
                                                       types.begin()) %
                       std::ptrdiff_t(types.size()));
        };

        p.pick = [](Json* o, int i)
        {
            o->set("type", types[std::size_t(std::clamp(i, 0, 2))]).set("value", i == 2 ? "no" : "");
        };

        return p;
    }

    static Part system(const std::vector<std::string>& which)
    {
        static const std::map<std::string, std::string> names
        {
            {
                "windows",
                "Windows"
            },
            {
                "macos",
                "macOS"
            },
            {
                "linux",
                "Linux"
            },
            {
                "haiku",
                "Haiku"
            }
        };

        std::vector<std::string> words;
        std::vector<Json> values;

        for (const std::string& s : which)
        {
            words.push_back(names.at(s));
            values.emplace_back(s);
        }

        return Make::choice("system", "On", words, values);
    }

    // Entries of several layers come together by their names; one that says "leave" takes the entry of an earlier layer away.
    static SettingShape list(const char* entry, const char* setting, std::vector<Part> parts, Json fresh,
                             std::function<std::string(const Json&)> words)
    {
        for (Part& p : parts)
        {
            p.has = [more = p.has](const Json& o)
            {
                return !left(o) && (!more || more(o));
            };
        }

        Part what = Make::choice("leave", "Here", { "As below", "Leave alone, whatever is set for more machines" }, {});
        what.which = [](const Json& o)
        {
            return left(o) ? 1 : 0;
        };

        what.pick = [fresh](Json* o, int i)
        {
            if ((i == 1) != left(*o))
            {
                *o = i == 1 ? Json().set("leave", true) : fresh;
            }
        };

        parts.insert(parts.begin(), std::move(what));
        SettingShape s;
        s.layout = SettingShape::Named;
        s.entry = entry;
        s.most = int(SystemItems::kMost);
        s.fresh = std::move(fresh);
        s.nameProblem = [](const std::string& n)
        {
            return std::string(SystemItems::validName(n) ? "" : "At most 40 lower-case letters, digits, - and _.");
        };

        s.parts = std::move(parts);
        s.problem = [setting](const Json& all)
        {
            return SystemItems::listProblem(setting, all);
        };

        s.words = [words = std::move(words)](const Json& o)
        {
            return left(o) ? std::string("Left alone") : words(o);
        };

        return s;
    }
};

const std::map<std::string, SettingShape>& shapes()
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

} // namespace

// ---- one field

std::string SettingPart::read(const Json& entry) const
{
    const Json v = key.empty() ? entry : SettingsSchema::at(entry, key);

    if (kind == Secret)
    {
        return {};
    }

    if (kind == Number)
    {
        return v.integer() ? std::to_string(*v.integer()) : std::string();
    }

    if (kind == Days)
    {
        return base::Text::join(Words::days(v), " ");
    }

    if (kind == Text || kind == Block)
    {
        return v.asString();
    }

    if (kind == Lines)
    {
        std::vector<std::string> all;

        for (const Json& one : v.array())
        {
            all.push_back(one.asString());
        }

        return base::Text::join(all, "\n");
    }

    const auto it = std::find(values.begin(), values.end(), v);
    return std::to_string(which ? which(entry) : it == values.end() ? 0 : int(it - values.begin()));
}

bool SettingPart::isSet(const Json& entry) const
{
    const Json v = key.empty() ? entry : SettingsSchema::at(entry, key);
    return kind == Secret ? LocalSettings::isKept(v) || !v.asString().empty() : !read(entry).empty();
}

std::string SettingPart::problem(const std::string& typed) const
{
    const std::string whole = base::Text::trimmed(typed);
    if (kind == Number && !whole.empty())
    {
        std::int64_t n = 0;
        return base::Text::toInt64(whole, &n) && n >= least && n <= most
                   ? std::string()
                   : "A number from " + std::to_string(least) + " to " + std::to_string(most) + ".";
    }

    if (check && kind == Block)
    {
        return check(typed);
    }

    if (!check || (kind != Text && kind != Lines && kind != Secret))
    {
        return {};
    }

    for (const std::string& line : base::Text::split(typed, '\n'))
    {
        if (const std::string one = base::Text::trimmed(line); !one.empty())
        {
            if (const std::string why = check(one); !why.empty())
            {
                return why;
            }
        }
    }

    return {};
}

void SettingPart::write(Json* entry, const std::string& typed) const
{
    const std::string one = base::Text::trimmed(typed);
    std::int64_t n = 0;

    if (kind == Choice || kind == Number)
    {
        base::Text::toInt64(one, &n);
    }

    if (pick)
    {
        return pick(entry, int(n));
    }

    if (kind == Secret && one.empty())
    {
        return;
    }

    if (kind == Block)
    {
        return SettingsSchema::set(entry, key, problem(typed).empty() ? Json(typed) : Json(""));
    }

    Json v;

    if (kind == Choice)
    {
        v = values.at(std::size_t(std::clamp<std::int64_t>(n, 0, std::int64_t(values.size()) - 1)));
    }
    else if (one.empty() || !problem(typed).empty())
    {
        v = Json();
    }
    else if (kind == Text || kind == Secret)
    {
        v = Json(one);
    }
    else if (kind == Number)
    {
        v = Json(n);
    }
    else
    {
        v = Json(Json::Array{});

        for (const std::string& line : base::Text::split(one, kind == Days ? ' ' : '\n'))
        {
            if (const std::string l = base::Text::trimmed(line); !l.empty())
            {
                v.push(l);
            }
        }
    }

    if (!key.empty())
    {
        return SettingsSchema::set(entry, key, std::move(v));
    }

    *entry = !v.isNull() ? std::move(v) : kind == Lines ? Json(Json::Array{}) : Json("");
}

// ---- a setting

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
