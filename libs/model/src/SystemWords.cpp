#include "updraft/model/SystemWords.h"

#include "Kind.h"
#include "ReportTables.h"
#include "updraft/model/SystemReport.h"

#include <algorithm>
#include <array>

namespace updraft
{

using Is = SystemState::Is;

bool SystemWords::wrong(Is is)
{
    return is == Is::Differs || is == Is::Failed || is == Is::ChangedBack || is == Is::Restart;
}

std::string SystemWords::name(std::string_view id)
{
    if (const Kind* kind = ReportTables::readyOf(id))
    {
        return std::string(kind->name);
    }

    const Kind* kind = ReportTables::listOf(id);

    return kind ? std::string(kind->name) + " " + shortName(id) : std::string(id);
}

std::string SystemWords::shortName(std::string_view id)
{
    const Kind* kind = ReportTables::listOf(id);

    return kind ? std::string(id.substr(kind->prefix.size())) : name(id);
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

    if (why.starts_with("of-package: "))
    {
        const std::string package = why.substr(12);

        return package == "?" ? "a system package may own the file" : "it belongs to the system package " + package;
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
                         (ReportTables::listOf(id) ? shortName(id) + ": " : "") + line(s));
    }

    const auto isBefore = [](const auto& a, const auto& b)
    {
        return a.first < b.first;
    };

    std::stable_sort(all.begin(), all.end(), isBefore);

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

    const auto matches = [](const auto& s)
    {
        return s.second.is == Is::InPlace;
    };

    const auto good = std::count_if(states.begin(), states.end(), matches);

    return std::size_t(good) == states.size() ? "In place"
                                              : std::to_string(states.size() - std::size_t(good)) + " of " +
                                                    std::to_string(states.size()) + " not in place";
}

} // namespace updraft
