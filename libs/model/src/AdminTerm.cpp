#include "updraft/model/AdminTerm.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/model/AccountReport.h"
#include "updraft/model/HelpRequest.h"

#include <algorithm>
#include <set>

namespace updraft
{

using base::Json;
using base::Text;

std::vector<int> AdminTerm::lengths(std::int64_t most)
{
    std::vector<int> out;

    for (const int m : { 15, 30, 60, 2 * 60, 4 * 60, 8 * 60, 24 * 60, 2 * 24 * 60, 7 * 24 * 60, 30 * 24 * 60 })
    {
        if (m < most)
        {
            out.push_back(m);
        }
    }

    if (most >= 15)
    {
        out.push_back(int(most));
    }

    return out;
}

const char* AdminTerm::name(State s)
{
    return s == State::Running ? "running" : s == State::Kept ? "kept" : "ended";
}

bool AdminTerm::validId(std::string_view id)
{
    return HelpRequest::validId(id);
}

std::string AdminTerm::line(std::string_view text)
{
    std::string clean = Text::sanitizeUtf8(text);

    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
    };

    std::replace_if(clean.begin(), clean.end(), matches, ' ');
    return Text::leftUtf16(Text::trimmed(clean), kText);
}

Json AdminTerm::toJson() const
{
    Json json = Json()
                    .set("id", id)
                    .set("account", account)
                    .set("since", since)
                    .set("until", until)
                    .set("minutes", minutes)
                    .set("how", how)
                    .set("state", name(state));

    for (const auto& [key, value] :
         { std::pair{ "by", &by }, { "why", &why }, { "ended", &ended }, { "end", &end }, { "trouble", &trouble } })
    {
        if (!value->empty())
        {
            json.set(key, *value);
        }
    }

    if (added.empty())
    {
        return json;
    }

    Json names
    {
        Json::Array{}
    };

    for (const std::string& n : added)
    {
        names.push(n);
    }

    return json.set("added", std::move(names));
}

bool AdminTerm::hasKnownKeys(const Json& term)
{
    static const std::set<std::string> kKeys
    {
        "id", "account", "since", "until", "minutes", "how", "state", "by", "why", "ended", "end", "trouble", "added"
    };

    if (!term.isObject())
    {
        return false;
    }

    for (const auto& [key, value] : term.object())
    {
        if (!kKeys.contains(key) || (key != "minutes" && key != "added" && !value.isString()))
        {
            return false;
        }
    }

    return true;
}

std::optional<AdminTerm> AdminTerm::read(const Json& j)
{
    static const std::set<std::string> kEnds
    {
        "", "time", "early", "command", "for-good", "account-gone", "interrupted"
    };

    if (!hasKnownKeys(j))
    {
        return std::nullopt;
    }

    AdminTerm term
    {
        j["id"].asString(),
        j["account"].asString(),
        j["since"].asString(),
        j["until"].asString(),
        j["minutes"].asInt(),
        j["how"].asString(),
        j["by"].asString(),
        j["why"].asString(),
        State::Running,
        j["ended"].asString(),
        j["end"].asString(),
        j["trouble"].asString(),
        {}
    };

    const std::string& state = j["state"].asString();

    term.state = state == "kept" ? State::Kept : state == "ended" ? State::Ended : State::Running;

    const auto time = [](const std::string& s)
    {
        return s.size() <= 40 && base::Time::parseIso(s);
    };

    const bool plain = line(term.by) == term.by && line(term.why) == term.why && term.trouble.size() <= 40 &&
                       line(term.trouble) == term.trouble;
    if (state != name(term.state) || !validId(term.id) || !AccountReport::validName(term.account) ||
        !time(term.since) || !time(term.until) || term.minutes < 1 || term.minutes > kMostMinutes ||
        (term.how != "command" && term.how != "ahead") || !plain)
    {
        return std::nullopt;
    }

    if (!kEnds.contains(term.end) || (term.state == State::Ended) != !term.ended.empty() ||
        (!term.ended.empty() && !time(term.ended)) || (!j["added"].isNull() && !j["added"].isArray()) ||
        j["added"].size() > kMostAdded)
    {
        return std::nullopt;
    }

    for (const Json& n : j["added"].array())
    {
        if (!n.isString() || !AccountReport::validName(n.asString()))
        {
            return std::nullopt;
        }

        term.added.push_back(n.asString());
    }

    return term;
}

std::optional<std::vector<AdminTerm>> AdminTerm::readAll(const Json& list)
{
    if (!list.isArray() || list.size() > kMost)
    {
        return std::nullopt;
    }

    std::vector<AdminTerm> out;

    for (const Json& j : list.array())
    {
        auto content = read(j);

        if (!content)
        {
            return std::nullopt;
        }

        out.push_back(std::move(*content));
    }

    return out;
}

} // namespace updraft
