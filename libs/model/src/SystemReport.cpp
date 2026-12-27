#include "updraft/model/SystemReport.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <array>

namespace updraft
{

using base::Json;
using base::Text;
using Is = SystemState::Is;

namespace
{

struct Kind
{
    std::string_view prefix, path, name;
};

constexpr std::array<Kind, 4> kLists
{
    {
        { "service:", "system.services", "Service" },
        { "file:", "system.files", "File" },
        { "registry:", "system.registry", "Registry value" },
        { "preference:", "system.preferences", "Preference" }
    }
};
constexpr std::array<Kind, 3> kReady
{
    {
        { "firewall", "system.firewall", "Firewall" },
        { "screen_lock", "system.screen_lock", "Screen lock" },
        { "updates", "system.updates", "Updates" }
    }
};

const Kind* listOf(std::string_view id)
{
    const auto it = std::find_if(kLists.begin(), kLists.end(),
                                 [id](const Kind& k)
                                 {
                                     return id.starts_with(k.prefix);
                                 });
    return it == kLists.end() ? nullptr : &*it;
}

const Kind* readyOf(std::string_view id)
{
    const auto it = std::find_if(kReady.begin(), kReady.end(),
                                 [id](const Kind& k)
                                 {
                                     return id == k.prefix;
                                 });
    return it == kReady.end() ? nullptr : &*it;
}

// "22/tcp" is none.
bool isPath(const std::string& word)
{
    const std::size_t cut = word.find_first_of("/\\");
    return cut != std::string::npos && !Text::contains(word, "/tcp") && !Text::contains(word, "/udp");
}

// One line of text without paths; what a tool said may hold anything.
std::string oneLine(const std::string& s)
{
    std::string out = Text::sanitizeUtf8(s);

    for (char& c : out)
    {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f)
        {
            c = ' ';
        }
    }

    auto words = Text::split(out, ' ');

    for (std::string& w : words)
    {
        if (isPath(w))
        {
            w = "...";
        }
    }

    return Text::leftUtf16(Text::trimmed(Text::join(words, " ")), SystemReport::kMostWhy);
}

} // namespace

bool SystemReport::validId(std::string_view id)
{
    const Kind* list = listOf(id);
    return list ? SystemItems::validName(id.substr(list->prefix.size())) : readyOf(id) != nullptr;
}

bool SystemReport::tells(std::string_view what)
{
    return what == "put-back" || what == "taken-back" || what == "given-back" || what == "undone";
}

std::string SystemReport::pathOf(std::string_view id)
{
    const Kind* k = listOf(id);

    if (!k)
    {
        k = readyOf(id);
    }

    return k ? std::string(k->path) : std::string();
}

SystemReport::States SystemReport::below(const States& all, std::string_view path)
{
    States out;

    for (const auto& [id, s] : all)
    {
        if (pathOf(id) == path)
        {
            out.emplace(id, s);
        }
    }

    return out;
}

Json SystemReport::toJson(const States& states)
{
    Json all = Json::Object{};

    for (const auto& [id, s] : states)
    {
        if (!validId(id))
        {
            continue;
        }

        Json one = Json().set("state", SystemState::word(s.is));

        if (const std::string why = oneLine(s.why); !why.empty())
        {
            one.set("why", why);
        }

        all.set(id, std::move(one));
    }

    return all;
}

std::optional<SystemReport::States> SystemReport::statesFrom(const Json& j)
{
    if (!j.isObject() || j.size() > kMostStates)
    {
        return std::nullopt;
    }

    States out;

    for (const auto& [id, one] : j.object())
    {
        const auto is = SystemState::of(one["state"].asString());
        const std::string& why = one["why"].asString();

        if (!validId(id) || !is || (!one["why"].isNull() && !one["why"].isString()) || oneLine(why) != why)
        {
            return std::nullopt;
        }

        out[id] = { *is, why };
    }

    return out;
}

Json SystemReport::toJson() const
{
    Json list = Json::Array{};

    for (const Event& e : events)
    {
        if (validId(e.id) && tells(e.what) && list.size() < kMostEvents)
        {
            list.push(Json().set("id", e.id).set("what", e.what).set("why", oneLine(e.why)));
        }
    }

    return Json().set("at", at).set("states", toJson(states)).set("events", std::move(list));
}

std::optional<SystemReport> SystemReport::read(const Json& j)
{
    auto states = statesFrom(j["states"]);

    if (!states || !j["at"].isString() || j["at"].asString().size() > 40 || !j["events"].isArray() ||
        j["events"].size() > kMostEvents)
    {
        return std::nullopt;
    }

    SystemReport r
    {
        j["at"].asString(),
        std::move(*states),
        {}
    };

    for (const Json& e : j["events"].array())
    {
        Event one
        {
            e["id"].asString(),
            e["what"].asString(),
            e["why"].asString()
        };

        if (!validId(one.id) || !tells(one.what) || oneLine(one.why) != one.why)
        {
            return std::nullopt;
        }

        r.events.push_back(std::move(one));
    }

    return r;
}

std::map<std::string, Json> SystemReport::facts() const
{
    std::map<std::string, Json> out;
    int differing = 0;
    bool sure = true;

    for (const auto& [id, s] : states)
    {
        differing += SystemWords::wrong(s.is);
        sure = sure && s.is != Is::Unknown;
        out["setting." + Text::replaceAll(id, ":", ".") + ".state"] = SystemState::word(s.is);
    }

    out["kept.differing"] = sure ? Json(differing) : Json("unknown");
    return out;
}

// ---- in words ----------------------------------------------------------------------------------------------------------------------------

bool SystemWords::wrong(Is is)
{
    return is == Is::Differs || is == Is::Failed || is == Is::ChangedBack || is == Is::Restart;
}

std::string SystemWords::name(std::string_view id)
{
    if (const Kind* k = readyOf(id))
    {
        return std::string(k->name);
    }

    const Kind* k = listOf(id);
    return k ? std::string(k->name) + " " + shortName(id) : std::string(id);
}

std::string SystemWords::shortName(std::string_view id)
{
    const Kind* k = listOf(id);
    return k ? std::string(id.substr(k->prefix.size())) : name(id);
}

std::string SystemWords::state(Is is)
{
    switch (is)
    {
    case Is::InPlace:
        return "In place";
    case Is::Differs:
        return "Differs";
    case Is::Failed:
        return "Could not be set";
    case Is::ChangedBack:
        return "Something keeps changing it back";
    case Is::Elsewhere:
        return "Managed elsewhere";
    case Is::Impossible:
        return "Not possible";
    case Is::Restart:
        return "Needs a restart";
    case Is::Unknown:
        break;
    }

    return "Not known";
}

std::string SystemWords::reason(const std::string& why)
{
    static const std::map<std::string_view, const char*> words
    {
        {
            "own-user",
            "the updater runs as a user"
        },
        {
            "not-here",
            "this system has nothing like it"
        },
        {
            "no-service",
            "there is no such service"
        },
        {
            "no-file",
            "something else is at that path"
        },
        {
            "a-link",
            "the path goes over a link"
        },
        {
            "own-file",
            "it belongs to Updraft"
        },
        {
            "too-large",
            "the file there is too large"
        },
        {
            "other-kind",
            "what is there could not be put back"
        },
        {
            "managed",
            "a domain, a profile or device management sets it"
        },
        {
            "own-rules",
            "the machine has firewall rules of its own"
        },
        {
            "no-firewall",
            "neither ufw nor firewalld is installed"
        },
        {
            "no-desktop",
            "neither GNOME nor KDE is installed"
        },
        {
            "listeners-unknown",
            "who needs to be let in can't be told"
        },
        {
            "service-off",
            "the service of Windows Update is switched off"
        },
        {
            "no-tool",
            "a program for it is missing"
        },
        {
            "timeout",
            "it took too long"
        },
        {
            "busy",
            "the system was busy"
        },
        {
            "no-restart",
            "a service can't be restarted from here"
        },
        {
            "no-rights",
            "this disk can't say who may read a file"
        },
        {
            "failed",
            "the system refused"
        },
        {
            "unsupported",
            "this system has nothing like it"
        },
        {
            "permission",
            "the updater may not"
        },
        {
            "system-service",
            "the system needs it"
        },
        {
            "own-service",
            "it is Updraft's own"
        },
        {
            "others-need-it",
            "other services need it"
        },
        {
            "not-told",
            "the system doesn't say"
        },
        {
            "did-not-stay",
            "it did not stay"
        },
        {
            "read-only",
            "the file is read-only"
        },
        {
            "others-folder",
            "other people can change its folder"
        },
        {
            "record-damaged",
            "what was there before can't be read"
        },
        {
            "other-first",
            "what had this name before couldn't be given back yet"
        },
        {
            "not-written-down",
            "what was there before could not be written down"
        },
    };

    if (const auto it = words.find(why); it != words.end())
    {
        return it->second;
    }

    if (why.starts_with("no-rule: "))
    {
        return "it would cut off " + why.substr(9);
    }

    if (why.starts_with("needs-package: "))
    {
        return "it needs the package " + why.substr(15);
    }

    return why;
}

std::string SystemWords::line(const SystemState& s)
{
    const std::string why = reason(s.why);
    return state(s.is) + (why.empty() ? "" : ": " + why);
}

std::string SystemWords::event(std::string_view what)
{
    if (what == "put-back")
    {
        return "Changed by something else, and put back";
    }

    if (what == "undone")
    {
        return "Undone: the fleet server could not be reached with it";
    }

    return "As it was before the fleet set it"; // taken-back, given-back
}

std::vector<std::string> SystemWords::lines(const SystemReport::States& states, std::size_t most)
{
    std::vector<std::pair<int, std::string>> all;

    for (const auto& [id, s] : states)
    {
        all.emplace_back(wrong(s.is)           ? 0
                         : s.is == Is::InPlace ? 2
                                               : 1,
                         (listOf(id) ? shortName(id) + ": " : "") + line(s));
    }

    std::stable_sort(all.begin(), all.end(),
                     [](const auto& a, const auto& b)
                     {
                         return a.first < b.first;
                     });
    std::vector<std::string> out;

    for (const auto& [order, text] : all)
    {
        if (out.size() < most)
        {
            out.push_back(text);
        }
    }

    if (all.size() > most && most > 0)
    {
        out.back() = "and " + std::to_string(all.size() - most + 1) + " more";
    }

    return out;
}

std::string SystemWords::tally(const std::map<Is, int>& counts)
{
    static constexpr std::array<std::pair<Is, const char*>, 8> kWords
    {
        {
            { Is::InPlace, "in place on " },
            { Is::Differs, "differs on " },
            { Is::Failed, "could not be set on " },
            { Is::ChangedBack, "changed back on " },
            { Is::Restart, "needs a restart on " },
            { Is::Elsewhere, "managed elsewhere on " },
            { Is::Impossible, "not possible on " },
            { Is::Unknown, "not known on " }
        }
    };

    std::string out;

    for (const auto& [is, word] : kWords)
    {
        if (const auto it = counts.find(is); it != counts.end() && it->second > 0)
        {
            out += (out.empty() ? "" : ", ") + std::string(word) + std::to_string(it->second);
        }
    }

    if (!out.empty())
    {
        out[0] = char(out[0] - 'a' + 'A');
    }

    return out;
}

std::string SystemWords::sum(const SystemReport::States& states)
{
    if (states.empty())
    {
        return {};
    }

    if (states.size() == 1)
    {
        return state(states.begin()->second.is);
    }

    const auto good = std::count_if(states.begin(), states.end(),
                                    [](const auto& s)
                                    {
                                        return s.second.is == Is::InPlace;
                                    });
    return std::size_t(good) == states.size() ? "In place"
                                              : std::to_string(states.size() - std::size_t(good)) + " of " +
                                                    std::to_string(states.size()) + " not in place";
}

} // namespace updraft
