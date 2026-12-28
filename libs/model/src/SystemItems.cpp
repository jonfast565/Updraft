#include "updraft/model/SystemItems.h"

#include "ItemTables.h"
#include "List.h"
#include "Ready.h"
#include "updraft/base/Text.h"
#include "updraft/model/SystemItem.h"

#include <algorithm>
#include <limits>
#include <map>

namespace updraft
{

using base::Json;
using base::Text;
using Kind = SystemItem::Kind;

namespace
{

bool among(std::string_view one, std::initializer_list<std::string_view> all)
{
    return std::find(all.begin(), all.end(), one) != all.end();
}

// The object has these members and no others.
bool only(const Json& o, std::initializer_list<std::string_view> names)
{
    const auto matches = [&](const auto& m)
    {
        return among(m.first, names);
    };

    return std::all_of(o.object().begin(), o.object().end(), matches);
}

}

bool SystemItems::controls(std::string_view s)
{
    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
    };

    return std::any_of(s.begin(), s.end(), matches);
}

bool SystemItems::line(std::string_view s, std::size_t most)
{
    return Text::utf16Length(s) <= most && !controls(s) && Text::sanitizeUtf8(s) == s;
}

// One or more parts between `sep`, none of them empty, "." or "..".
bool SystemItems::plainParts(std::string_view path, char sep)
{
    const auto parts = Text::split(path, sep);

    const auto matches = [](const std::string& p)
    {
        return !p.empty() && p != "." && p != "..";
    };

    return std::all_of(parts.begin(), parts.end(), matches);
}

const std::vector<std::string>& SystemItems::systems()
{
    static const std::vector<std::string> all = { "windows", "macos", "linux", "haiku" };

    return all;
}

bool SystemItems::validName(std::string_view n)
{
    const auto matches = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    };

    return !n.empty() && n.size() <= 40 && std::all_of(n.begin(), n.end(), matches);
}

std::string SystemItems::pathProblem(std::string_view system, std::string_view path)
{
    if (!line(path, 1000))
    {
        return "One line of at most 1000 characters.";
    }

    if (system == "windows")
    {
        // A colon after the drive would name another stream of the file, and a dot or space at an end is dropped by
        // Windows: two names, one file.
        std::string replaced = Text::replaceAll(path, "/", "\\");

        const bool drive = replaced.size() > 3 &&
                           ((replaced[0] >= 'A' && replaced[0] <= 'Z') || (replaced[0] >= 'a' && replaced[0] <= 'z')) &&
                           replaced[1] == ':' && replaced[2] == '\\';
        if (!drive || !plainParts(std::string_view(replaced).substr(3), '\\') ||
            replaced.find_first_of(":*?\"<>|", 3) != std::string::npos)
        {
            return "The whole path of a file, such as C:\\ProgramData\\app\\app.ini.";
        }

        const auto parts = Text::split(std::string_view(replaced).substr(3), '\\');

        const auto matches = [](const std::string& s)
        {
            return s.back() == '.' || s.back() == ' ' || s.find('~') != std::string::npos;
        };

        const bool ends = std::any_of(parts.begin(), parts.end(), matches);

        return ends ? "Without ~, and no name may end in a dot or a space." : "";
    }

    return path.size() > 1 && path[0] == '/' && plainParts(path.substr(1), '/')
               ? ""
               : "The whole path of a file, such as /etc/motd.";
}

std::string SystemItems::serviceProblem(std::string_view n)
{
    if (n.empty() || !line(n, 256) || n[0] == '-' || n.find('/') != std::string_view::npos)
    {
        return "The name of a service, as the machine calls it.";
    }

    const std::string low = Text::lower(n);

    return low.starts_with("updraft") || low.starts_with("com.updraft") ? "Updraft's own services stay as they are."
                                                                        : "";
}

std::string SystemItems::textProblem(std::string_view t)
{
    if (t.size() > SystemItem::kMostText)
    {
        return "At most 16 KiB.";
    }

    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 && c != '\n' && c != '\r' && c != '\t';
    };

    const bool odd = std::any_of(t.begin(), t.end(), matches);

    return odd || Text::sanitizeUtf8(t) != t ? "Only text can be sent." : "";
}

std::string SystemItems::registryKeyProblem(std::string_view key)
{
    const std::string low = Text::lower(key);

    if (key.empty() || !line(key, 400) || key.find('/') != std::string_view::npos || !plainParts(key, '\\'))
    {
        return "A key below HKEY_LOCAL_MACHINE, such as SOFTWARE\\Example.";
    }

    if (!low.starts_with("software\\") && !low.starts_with("system\\currentcontrolset\\"))
    {
        return "Below SOFTWARE or SYSTEM\\CurrentControlSet.";
    }

    if (low.starts_with("system\\currentcontrolset\\services\\updraft"))
    {
        return "Updraft's own service stays as it is.";
    }

    if (low.starts_with("software\\updraft") || low.starts_with("software\\wow6432node\\updraft"))
    {
        return "Updraft's own settings stay as they are.";
    }

    return "";
}

std::string SystemItems::registryValueProblem(std::string_view type, std::string_view text)
{
    if (!among(type, { "sz", "expand", "dword", "qword", "multi" }))
    {
        return "The type is sz, expand, dword, qword or multi.";
    }

    if (type == "dword" || type == "qword")
    {
        std::uint64_t n = 0;
        const bool number = Text::toUInt64(text, &n) && std::to_string(n) == text;

        return number && (type == "qword" || n <= std::numeric_limits<std::uint32_t>::max()) ? ""
                                                                                             : "A whole number from 0.";
    }

    if (text.size() > 4096)
    {
        return "At most 4096 characters.";
    }

    return type == "multi" ? textProblem(text) : line(text, 4096) ? "" : "One line of text.";
}

std::string SystemItems::preferenceFileProblem(std::string_view f)
{
    const auto matches = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ||
               c == '_';
    };

    const bool plain = !f.empty() && f.size() <= 200 && f[0] != '.' && std::all_of(f.begin(), f.end(), matches);
    if (!plain || Text::lower(f).ends_with(".plist"))
    {
        return "A name in /Library/Preferences, without .plist, such as com.example.app.";
    }

    return Text::lower(f).starts_with("com.updraft") ? "Updraft's own settings stay as they are." : "";
}

std::string SystemItems::preferenceValueProblem(std::string_view type, std::string_view text)
{
    if (type == "yesno")
    {
        return among(text, { "yes", "no" }) ? "" : "Yes or no.";
    }

    if (type == "text")
    {
        return line(text, 4096) ? "" : "One line of at most 4096 characters.";
    }

    std::int64_t n = 0;
    if (type == "number")
    {
        return Text::toInt64(text, &n) && std::to_string(n) == text ? "" : "A whole number.";
    }

    return "The type is text, number or yesno.";
}

std::string SystemItems::wordProblem(std::string_view n)
{
    return !n.empty() && line(n, 255) ? "" : "One line of at most 255 characters.";
}

namespace
{

std::string service(const Json& o, SystemItem* i)
{
    const std::string& state = o["state"].asString();

    i->service = o["service"].asString();
    i->running = state == "running";

    if (!only(o, { "system", "service", "state" }) || !among(state, { "running", "off" }))
    {
        return "It is running or off.";
    }

    return SystemItems::serviceProblem(i->service);
}

std::string file(const Json& o, SystemItem* i)
{
    const std::string& readers = o["readers"].asString();

    i->path = o["path"].asString();
    i->text = o["text"].asString();
    i->service = o["restart"].asString();
    i->readers = readers == "everyone" ? SystemItem::Readers::Everyone
                 : readers == "admins" ? SystemItem::Readers::Admins
                                       : SystemItem::Readers::AsItIs;

    if (!only(o, { "system", "path", "text", "readers", "restart" }) || !o["text"].isString() ||
        !among(readers, { "", "everyone", "admins" }))
    {
        return "A file has a path, its text and who may read it.";
    }

    if (const std::string bad = SystemItems::pathProblem(i->system, i->path); !bad.empty())
    {
        return bad;
    }

    if (const std::string bad = o.contains("restart") ? SystemItems::serviceProblem(i->service) : ""; !bad.empty())
    {
        return bad;
    }

    return SystemItems::textProblem(i->text);
}

}

// The keys the ready-made settings use: two entries would take turns changing them.
std::string SystemItems::takenProblem(const SystemItem& i)
{
    const std::string path = Text::lower(i.path);
    const std::string key = Text::lower(i.key);

    if (i.kind == Kind::Preference && path == "com.apple.softwareupdate")
    {
        return "Automatic updates have a setting of their own.";
    }

    if (i.kind == Kind::Preference && path == "com.apple.alf")
    {
        return "The firewall has a setting of its own.";
    }

    if (i.kind != Kind::Registry)
    {
        return "";
    }

    if (path == "software\\microsoft\\windows\\currentversion\\policies\\system" && key == "inactivitytimeoutsecs")
    {
        return "The screen lock has a setting of its own.";
    }

    if ((path + "\\").starts_with("software\\policies\\microsoft\\windows\\windowsupdate\\"))
    {
        return "Automatic updates have a setting of their own.";
    }

    if ((path + "\\").starts_with("software\\policies\\microsoft\\windowsfirewall\\") ||
        (path + "\\").starts_with("system\\currentcontrolset\\services\\sharedaccess\\"))
    {
        return "The firewall has a setting of its own.";
    }

    return "";
}

std::string SystemItems::registry(const Json& o, SystemItem* i)
{
    i->system = "windows";
    i->path = o["key"].asString();
    i->key = o["name"].asString();

    if (!only(o, { "key", "name", "type", "value" }) || !o["value"].isString())
    {
        return "A registry value has a key, a name, a type and a value.";
    }

    if (const std::string bad = SystemItems::registryKeyProblem(i->path); !bad.empty())
    {
        return bad;
    }

    if (const std::string bad = i->key.empty() ? "" : SystemItems::wordProblem(i->key); !bad.empty())
    {
        return bad;
    }

    return SystemItems::registryValueProblem(i->type, i->text);
}

std::string SystemItems::preference(const Json& o, SystemItem* i)
{
    i->system = "macos";
    i->path = o["file"].asString();
    i->key = o["key"].asString();

    if (!only(o, { "file", "key", "type", "value" }) || !o["value"].isString())
    {
        return "A preference has a file, a key, a type and a value.";
    }

    if (const std::string bad = SystemItems::preferenceFileProblem(i->path); !bad.empty())
    {
        return bad;
    }

    if (const std::string bad = SystemItems::wordProblem(i->key); !bad.empty())
    {
        return bad;
    }

    if (i->key[0] == '-')
    {
        return "A key can't start with a dash.";
    }

    return SystemItems::preferenceValueProblem(i->type, i->text);
}

std::optional<SystemItem> SystemItems::entry(Kind kind, const std::string& name, const Json& o, std::string* why)
{
    using Read = std::string (*)(const Json&, SystemItem*);

    static const std::map<Kind, Read> readers
    {
        {
            Kind::Service,
            &service
        },
        {
            Kind::File,
            &file
        },
        {
            Kind::Registry,
            &registry
        },
        {
            Kind::Preference,
            &preference
        }
    };

    SystemItem item;
    item.kind = kind;
    item.name = name;
    item.system = o["system"].asString();

    if (kind == Kind::Registry || kind == Kind::Preference)
    {
        item.type = o["type"].asString();
        item.text = o["value"].asString();
    }

    const bool named = kind == Kind::Registry || kind == Kind::Preference ||
                       std::find(systems().begin(), systems().end(), item.system) != systems().end();
    std::string bad = !validName(name) ? "A name has at most 40 lower-case letters, digits, - and _."
                      : !o.isObject()  ? "It has no fields."
                      : !named         ? "Say for which system it is."
                                       : readers.at(kind)(o, &item);

    if (bad.empty())
    {
        bad = takenProblem(item);
    }

    if (bad.empty())
    {
        return item;
    }

    *why = name.substr(0, 40) + ": " + bad;

    return std::nullopt;
}

bool SystemItems::lists(std::string_view path)
{
    const auto matches = [&](const List& l)
    {
        return path == std::string("system.") + l.path;
    };

    return std::any_of(ItemTables::kLists.begin(), ItemTables::kLists.end(), matches);
}

std::string SystemItems::listProblem(std::string_view path, const Json& value)
{
    std::string why;

    if (!lists(path))
    {
        return "";
    }

    const std::string key(path.substr(7));

    return parse(Json().set(key, value), &why) ? "" : why;
}

// {"leave": true}: a later layer says that this one is not for these machines.
bool SystemItems::leftAlone(const Json& o)
{
    return o.isObject() && o.size() == 1 && o["leave"].asBool();
}

bool SystemItems::refuse(std::string* why, std::string reason)
{
    *why = std::move(reason);

    return false;
}

bool SystemItems::readReady(const Json& o, std::string* why)
{
    for (const Ready& ready : ItemTables::kReady)
    {
        const Json& one = o[ready.name];

        if (one.isNull() || one.asString() == "leave")
        {
            continue;
        }

        SystemItem item;
        item.kind = ready.kind;
        item.name = ready.name;
        std::int64_t minutes = 0;

        const bool good = ready.kind == Kind::Firewall ? one.asString() == "on"
                          : ready.kind == Kind::Updates
                              ? one.asString() == "automatic"
                              : Text::toInt64(one.asString(), &minutes) && minutes >= 1 && minutes <= 60;
        if (!good)
        {
            return refuse(why, std::string("system.") + ready.name + " can't be that");
        }

        item.minutes = int(minutes);
        items.push_back(std::move(item));
    }

    return true;
}

bool SystemItems::readGiveBack(const Json& list, std::string* why)
{
    for (const Json& one : list.array())
    {
        const auto isNamed = [&](const Ready& ready)
        {
            return one.asString() == ready.name;
        };

        if (!std::any_of(ItemTables::kReady.begin(), ItemTables::kReady.end(), isNamed))
        {
            return refuse(why, "system.give_back names firewall, screen_lock or updates");
        }

        giveBack.push_back(one.asString());
    }

    return true;
}

bool SystemItems::readEntries(Kind kind, const Json& list, std::map<std::string, std::string>* taken, std::string* why)
{
    for (const auto& [name, one] : list.object())
    {
        if (validName(name) && leftAlone(one))
        {
            continue;
        }

        const auto item = entry(kind, name, one, why);

        if (!item)
        {
            return false;
        }

        const auto [first, isNew] = taken->emplace(item->about(), name);
        if (!isNew)
        {
            return refuse(why, name + ": " + first->second + " is about the same.");
        }

        items.push_back(*item);
    }

    return true;
}

bool SystemItems::readLists(const Json& o, std::string* why)
{
    std::map<std::string, std::string> taken; // what an entry is about, and its name
    for (const List& known : ItemTables::kLists)
    {
        const Json& list = o[known.path];

        if (list.isNull())
        {
            continue;
        }

        if (!list.isObject() || list.size() > kMost)
        {
            return refuse(why, std::string("system.") + known.path + " must name at most " + std::to_string(kMost) +
                                   " entries");
        }

        if (known.kind == Kind::File && list.dump().size() > kMostFiles)
        {
            return refuse(why, "All files together may have at most 48 KiB.");
        }

        if (!readEntries(known.kind, list, &taken, why))
        {
            return false;
        }
    }

    return true;
}

std::optional<SystemItems> SystemItems::parse(const Json& o, std::string* why)
{
    std::string ignored;
    std::string* say = why ? why : &ignored;
    SystemItems all;

    if (o.isNull())
    {
        return all;
    }

    if (!o.isObject() || !only(o,
    {
        "apply", "firewall", "screen_lock", "updates", "give_back", "services", "files", "registry", "preferences"
    }))
    {
        *say = "system has something in it that is not known here";

        return std::nullopt;
    }

    const std::string apply = o["apply"].isNull() ? "off" : o["apply"].asString();

    if (!among(apply, { "off", "watch", "keep" }))
    {
        *say = "system.apply must be off, watch or keep";

        return std::nullopt;
    }

    all.apply = apply == "keep" ? Apply::Keep : apply == "watch" ? Apply::Watch : Apply::Off;

    if (!all.readReady(o, say) || !all.readGiveBack(o["give_back"], say) || !all.readLists(o, say))
    {
        return std::nullopt;
    }

    return all;
}

} // namespace updraft
