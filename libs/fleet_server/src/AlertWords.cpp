#include "AlertWords.h"

#include "updraft/fleet/AuditEntry.h"

#include <algorithm>

std::map<std::string, std::string> AlertWords::titles() const
{
    std::map<std::string, std::string> out;

    const Json rules = m_machines.rules().asJson();
    for (const Json& r : rules["rules"].array())
    {
        out[r["id"].asString()] = r["title"].asString().empty() ? r["id"].asString() : r["title"].asString();
    }

    return out;
}

std::vector<AlertMessage::Line> AlertWords::lines(const std::vector<AlertStore::Alert>& alerts) const
{
    const auto rules = titles();

    std::map<std::string, std::string> names
    {
        {
            "",
            "Fleet server"
        }
    }; // what is about no machine is about itself

    for (const auto& c : m_contacts)
    {
        names[c.id] = c.name;
    }

    std::vector<AlertMessage::Line> out;

    for (const AlertStore::Alert& a : alerts)
    {
        const auto name = names.find(a.machine);
        const auto rule = rules.find(a.rule);
        const std::string title = a.rule.empty()                ? "No contact"
                                  : !eventTitle(a.rule).empty() ? eventTitle(a.rule)
                                  : rule == rules.end()         ? a.rule
                                                                : rule->second;

        out.push_back(
            {
                a, updraft::fleet::AuditEntry::clean(title, 200),
                updraft::fleet::AuditEntry::clean(name == names.end() ? a.machine.substr(0, 12) : name->second, 100)
            });
    }

    return out;
}

std::set<std::string> AlertWords::silenced(TimePoint now) const
{
    std::set<std::string> out;

    const auto all = m_store.silences(now);
    for (const auto& c : m_contacts)
    {
        const auto matches = [&](const AlertStore::Silence& s)
        {
            return s.tag.empty() ? s.machine == c.id : c.tags.contains(s.tag);
        };

        if (std::ranges::any_of(all, matches))
        {
            out.insert(c.id);
        }
    }

    return out;
}

std::string AlertWords::eventTitle(const std::string& rule)
{
    static const std::map<std::string, std::string> kinds
    {
        {
            "help",
            "Asks for help"
        },
        {
            "rights",
            "Administrator for a time"
        },
        {
            "kept",
            "Rights not taken back"
        },
        {
            "added",
            "New administrators"
        },
        {
            "trust",
            "Doesn't take the trust file"
        },
        {
            "certificate",
            "Its certificate ends"
        }
    };

    const auto colon = rule.find(':');
    const auto it = colon == std::string::npos ? kinds.end() : kinds.find(rule.substr(0, colon));

    return it == kinds.end() ? std::string() : it->second;
}
