#include "updraft/model/SystemItems.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <array>
#include <limits>

namespace updraft
{

using base::Json;
using base::Text;
using Kind = SystemItem::Kind;

namespace
{

struct List
{
    const char *path, *prefix;
    Kind kind;
};

constexpr std::array<List, 4> kLists
{
    {
        { "services", "service", Kind::Service },
        { "files", "file", Kind::File },
        { "registry", "registry", Kind::Registry },
        { "preferences", "preference", Kind::Preference }
    }
};

struct Ready
{
    const char* name;
    Kind kind;
};

constexpr std::array<Ready, 3> kReady
{
    { { "firewall", Kind::Firewall }, { "screen_lock", Kind::ScreenLock }, { "updates", Kind::Updates } }
};

bool among(std::string_view one, std::initializer_list<std::string_view> all)
{
    return std::find(all.begin(), all.end(), one) != all.end();
}

bool controls(std::string_view s)
{
    return std::any_of(s.begin(), s.end(),
                       [](char c)
                       {
                           return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
                       });
}

bool line(std::string_view s, std::size_t most)
{
    return Text::utf16Length(s) <= most && !controls(s) && Text::sanitizeUtf8(s) == s;
}

// The object has these members and no others.
bool only(const Json& o, std::initializer_list<std::string_view> names)
{
    return std::all_of(o.object().begin(), o.object().end(),
                       [&](const auto& m)
                       {
                           return among(m.first, names);
                       });
}

// One or more parts between `sep`, none of them empty, "." or "..".
bool plainParts(std::string_view path, char sep)
{
    const auto parts = Text::split(path, sep);
    return std::all_of(parts.begin(), parts.end(),
                       [](const std::string& p)
                       {
                           return !p.empty() && p != "." && p != "..";
                       });
}

} // namespace

// ---- the rules for single fields ------------------------------------------------------------------------------------------------

const std::vector<std::string>& SystemItems::systems()
{
    static const std::vector<std::string> all = { "windows", "macos", "linux", "haiku" };
    return all;
}

bool SystemItems::validName(std::string_view n)
{
    return !n.empty() && n.size() <= 40 &&
           std::all_of(n.begin(), n.end(),
                       [](char c)
                       {
                           return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
                       });
}

std::string SystemItems::pathProblem(std::string_view system, std::string_view path)
{
    if (!line(path, 1000))
    {
        return "One line of at most 1000 characters.";
    }

    if (system == "windows")
    {
        // A colon after the drive would name another stream of the file, and a dot or space at an end is dropped by Windows: two names, one file.
        std::string p = Text::replaceAll(path, "/", "\\");

        const bool drive = p.size() > 3 && ((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) &&
                           p[1] == ':' && p[2] == '\\';
        if (!drive || !plainParts(std::string_view(p).substr(3), '\\') ||
            p.find_first_of(":*?\"<>|", 3) != std::string::npos)
        {
            return "The whole path of a file, such as C:\\ProgramData\\app\\app.ini.";
        }

        const auto parts = Text::split(std::string_view(p).substr(3), '\\');
        const bool ends = std::any_of(parts.begin(), parts.end(),
                                      [](const std::string& s)
                                      {
                                          return s.back() == '.' || s.back() == ' ' || s.find('~') != std::string::npos;
                                      });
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

    const bool odd = std::any_of(t.begin(), t.end(),
                                 [](char c)
                                 {
                                     return static_cast<unsigned char>(c) < 0x20 && c != '\n' && c != '\r' && c != '\t';
                                 });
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
    const bool plain = !f.empty() && f.size() <= 200 && f[0] != '.' &&
                       std::all_of(f.begin(), f.end(),
                                   [](char c)
                                   {
                                       return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                              (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
                                   });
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

// ---- one entry ------------------------------------------------------------------------------------------------------------------

std::string SystemItem::id() const
{
    for (const List& l : kLists)
    {
        if (l.kind == kind)
        {
            return std::string(l.prefix) + ":" + name;
        }
    }

    return name;
}

Json SystemItem::wanted() const
{
    switch (kind)
    {
    case Kind::Firewall:
    case Kind::Updates:
        return true;
    case Kind::ScreenLock:
        return minutes;
    case Kind::Service:
        return Json().set("service", service).set("running", running);
    case Kind::File:
        return Json().set("path", path).set("text", text).set("readers", int(readers)).set("restart", service);
    case Kind::Registry:
    case Kind::Preference:
        return Json().set("path", path).set("key", key).set("type", type).set("text", text);
    }

    return {};
}

namespace
{

// The keys the ready-made settings use: two entries would take turns changing them.
std::string takenProblem(const SystemItem& i)
{
    const std::string path = Text::lower(i.path), key = Text::lower(i.key);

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

std::string registry(const Json& o, SystemItem* i)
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

std::string preference(const Json& o, SystemItem* i)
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

} // namespace

std::string SystemItem::about() const
{
    const bool windows = system == "windows";
    const std::string one = windows             ? Text::lowerUnicode(Text::replaceAll(path, "/", "\\"))
                            : system == "macos" ? Text::lowerUnicode(path)
                                                : path;
    const std::string what = kind == Kind::Service ? (windows ? Text::lowerUnicode(service) : service) : one;
    return std::to_string(int(kind)) + "\n" + system + "\n" + what + "\n" + (windows ? Text::lowerUnicode(key) : key);
}

std::optional<SystemItem> SystemItem::of(const std::string& id, const Json& w, const std::string& system)
{
    SystemItem i;
    i.system = system;
    const std::size_t colon = id.find(':');
    i.name = colon == std::string::npos ? id : id.substr(colon + 1);

    if (colon == std::string::npos)
    {
        const auto ready = std::find_if(kReady.begin(), kReady.end(),
                                        [&](const Ready& r)
                                        {
                                            return id == r.name;
                                        });

        if (ready == kReady.end())
        {
            return std::nullopt;
        }

        i.kind = ready->kind;
        i.minutes = int(w.asInt());
        return i;
    }

    const auto list = std::find_if(kLists.begin(), kLists.end(),
                                   [&](const List& l)
                                   {
                                       return id.substr(0, colon) == l.prefix;
                                   });

    if (list == kLists.end() || !w.isObject())
    {
        return std::nullopt;
    }

    i.kind = list->kind;
    i.path = w["path"].asString();
    i.key = w["key"].asString();
    i.type = w["type"].asString();
    i.text = w["text"].asString();
    i.service = i.kind == Kind::File ? w["restart"].asString() : w["service"].asString();
    i.running = w["running"].asBool();
    i.readers = Readers(std::clamp<std::int64_t>(w["readers"].asInt(), 0, 2));
    return i;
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

    SystemItem i;
    i.kind = kind;
    i.name = name;
    i.system = o["system"].asString();

    if (kind == Kind::Registry || kind == Kind::Preference)
    {
        i.type = o["type"].asString();
        i.text = o["value"].asString();
    }

    const bool named = kind == Kind::Registry || kind == Kind::Preference ||
                       std::find(systems().begin(), systems().end(), i.system) != systems().end();
    std::string bad = !validName(name) ? "A name has at most 40 lower-case letters, digits, - and _."
                      : !o.isObject()  ? "It has no fields."
                      : !named         ? "Say for which system it is."
                                       : readers.at(kind)(o, &i);

    if (bad.empty())
    {
        bad = takenProblem(i);
    }

    if (bad.empty())
    {
        return i;
    }

    *why = name.substr(0, 40) + ": " + bad;
    return std::nullopt;
}

// ---- all of them ----------------------------------------------------------------------------------------------------------------

bool SystemItems::lists(std::string_view path)
{
    return std::any_of(kLists.begin(), kLists.end(),
                       [&](const List& l)
                       {
                           return path == std::string("system.") + l.path;
                       });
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

namespace
{

// {"leave": true}: a later layer says that this one is not for these machines.
bool leftAlone(const Json& o)
{
    return o.isObject() && o.size() == 1 && o["leave"].asBool();
}

} // namespace

std::optional<SystemItems> SystemItems::parse(const Json& o, std::string* why)
{
    std::string ignored;
    std::string* say = why ? why : &ignored;
    const auto refuse = [say](const std::string& reason)
    {
        *say = reason;
        return std::nullopt;
    };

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
        return refuse("system has something in it that is not known here");
    }

    const std::string apply = o["apply"].isNull() ? "off" : o["apply"].asString();

    if (!among(apply, { "off", "watch", "keep" }))
    {
        return refuse("system.apply must be off, watch or keep");
    }

    all.apply = apply == "keep" ? Apply::Keep : apply == "watch" ? Apply::Watch : Apply::Off;

    for (const Ready& r : kReady)
    {
        const Json& v = o[r.name];

        if (v.isNull() || v.asString() == "leave")
        {
            continue;
        }

        SystemItem i;
        i.kind = r.kind;
        i.name = r.name;
        std::int64_t minutes = 0;

        const bool good = r.kind == Kind::Firewall ? v.asString() == "on"
                          : r.kind == Kind::Updates
                              ? v.asString() == "automatic"
                              : Text::toInt64(v.asString(), &minutes) && minutes >= 1 && minutes <= 60;
        if (!good)
        {
            return refuse(std::string("system.") + r.name + " can't be that");
        }

        i.minutes = int(minutes);
        all.items.push_back(std::move(i));
    }

    for (const Json& one : o["give_back"].array())
    {
        if (!std::any_of(kReady.begin(), kReady.end(),
                         [&](const Ready& r)
                         {
                             return one.asString() == r.name;
                         }))
        {
            return refuse("system.give_back names firewall, screen_lock or updates");
        }

        all.giveBack.push_back(one.asString());
    }

    std::map<std::string, std::string> taken;
    for (const List& l : kLists)
    {
        const Json& list = o[l.path];
        const std::string named = std::string("system.") + l.path;

        if (list.isNull())
        {
            continue;
        }

        if (!list.isObject() || list.size() > kMost)
        {
            return refuse(named + " must name at most " + std::to_string(kMost) + " entries");
        }

        if (l.kind == Kind::File && list.dump().size() > kMostFiles)
        {
            return refuse("All files together may have at most 48 KiB.");
        }

        for (const auto& [name, one] : list.object())
        {
            if (validName(name) && leftAlone(one))
            {
                continue;
            }

            const auto i = entry(l.kind, name, one, say);

            if (!i)
            {
                return std::nullopt;
            }

            const auto [other, fresh] = taken.emplace(i->about(), name);
            if (!fresh)
            {
                return refuse(name + ": " + other->second + " is about the same.");
            }

            all.items.push_back(*i);
        }
    }

    return all;
}

// ---- states and the record ------------------------------------------------------------------------------------------------------

namespace
{

constexpr std::array<std::pair<SystemState::Is, const char*>, 8> kStates
{
    {
        { SystemState::Is::InPlace, "in-place" },
        { SystemState::Is::Differs, "differs" },
        { SystemState::Is::Failed, "failed" },
        { SystemState::Is::ChangedBack, "changed-back" },
        { SystemState::Is::Elsewhere, "elsewhere" },
        { SystemState::Is::Impossible, "impossible" },
        { SystemState::Is::Restart, "restart" },
        { SystemState::Is::Unknown, "unknown" }
    }
};

}

const char* SystemState::word(Is is)
{
    return std::find_if(kStates.begin(), kStates.end(),
                        [is](const auto& s)
                        {
                            return s.first == is;
                        })
        ->second;
}

std::optional<SystemState::Is> SystemState::of(std::string_view word)
{
    const auto it = std::find_if(kStates.begin(), kStates.end(),
                                 [word](const auto& s)
                                 {
                                     return s.second == word;
                                 });
    return it == kStates.end() ? std::nullopt : std::optional(it->first);
}

bool SystemRecord::damaged(std::string_view text)
{
    if (text.empty())
    {
        return false;
    }

    const Json o = Json::parse(text).value_or(Json());
    return !o["entries"].isObject() || parse(text).all().size() != o["entries"].size();
}

SystemRecord SystemRecord::parse(std::string_view text)
{
    SystemRecord r;

    const Json o = Json::parse(text).value_or(Json());
    for (const auto& [id, e] : o["entries"].object())
    {
        if (!e.isObject() || id.empty() || id.size() > SystemItems::kMostId)
        {
            continue;
        }

        Entry one
        {
            e["wanted"],
            e["before"],
            e["ours"],
            e["set"].asBool(),
            e["trial"],
            { SystemState::of(e["state"].asString()).value_or(SystemState::Is::Unknown), e["why"].asString() },
            {},
            e["tried"].asInt()
        };

        for (const Json& t : e["changed_back"].array())
        {
            one.changedBack.push_back(t.asInt());
        }

        r.m_entries[id] = std::move(one);
    }

    return r;
}

std::string SystemRecord::dump() const
{
    if (m_entries.empty())
    {
        return {};
    }

    Json all = Json::Object{};

    for (const auto& [id, e] : m_entries)
    {
        Json times = Json::Array{};

        for (const std::int64_t t : e.changedBack)
        {
            times.push(t);
        }

        all.set(id, Json()
                        .set("wanted", e.wanted)
                        .set("before", e.before)
                        .set("ours", e.ours)
                        .set("set", e.set)
                        .set("trial", e.trial)
                        .set("state", SystemState::word(e.state.is))
                        .set("why", e.state.why)
                        .set("changed_back", times)
                        .set("tried", e.tried));
    }

    return Json().set("format", 1).set("entries", all).dump(1) + "\n";
}

SystemRecord::Entry* SystemRecord::find(const std::string& id)
{
    const auto it = m_entries.find(id);
    return it == m_entries.end() ? nullptr : &it->second;
}

const SystemRecord::Entry* SystemRecord::find(const std::string& id) const
{
    return const_cast<SystemRecord*>(this)->find(id);
}

SystemRecord::Entry& SystemRecord::begin(const SystemItem& item, const Json& before, std::int64_t now)
{
    const auto [it, fresh] = m_entries.try_emplace(item.id());
    Entry& e = it->second;

    if (fresh)
    {
        e.before = before;
    }

    e.wanted = item.wanted();
    e.set = false;
    e.tried = now;
    return e;
}

void SystemRecord::rename(const std::string& from, const std::string& to)
{
    auto node = m_entries.extract(from);

    if (node.empty() || m_entries.contains(to))
    {
        return;
    }

    node.key() = to;
    m_entries.insert(std::move(node));
}

bool SystemRecord::mayPutBack(const std::string& id, std::int64_t now)
{
    Entry* e = find(id);

    if (!e)
    {
        return true;
    }

    std::erase_if(e->changedBack,
                  [now](std::int64_t t)
                  {
                      return t > now || now - t >= kDay;
                  }); // a clock that was set back must not block it for ever

    if (int(e->changedBack.size()) >= kFights && now >= e->tried && now - e->tried < kDay)
    {
        return false;
    }

    e->changedBack.push_back(now);
    return true;
}

} // namespace updraft
