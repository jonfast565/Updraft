#include "updraft/model/HelpRequest.h"

#include "updraft/base/Text.h"
#include "updraft/model/AccountReport.h"

#include <algorithm>

namespace updraft
{

using base::Json;
using base::Text;
using base::Time;

bool HelpRequest::control(char c, bool lines)
{
    return (static_cast<unsigned char>(c) < 0x20 && !(lines && c == '\n')) || c == 0x7f;
}

bool HelpRequest::plain(const std::string& s, std::size_t most, bool lines)
{
    auto matches = [lines](char c)
    {
        return control(c, lines);
    };

    return std::none_of(s.begin(), s.end(), std::move(matches)) && Text::sanitizeUtf8(s) == s &&
           Text::utf16Length(s) <= most;
}

const std::vector<HelpRequest::Subject>& HelpRequest::subjects()
{
    static const std::vector<Subject> all
    {
        {
            "slow",
            "The computer is slow"
        },
        {
            "program",
            "A program doesn't work"
        },
        {
            "device",
            "Printer or another device"
        },
        {
            "network",
            "Network or internet"
        },
        {
            "account",
            "Password or signing in"
        },
        {
            "other",
            "Something else"
        }
    };

    return all;
}

std::string HelpRequest::subjectText(std::string_view code)
{
    for (const Subject& s : subjects())
    {
        if (code == s.code)
        {
            return s.text;
        }
    }

    if (code == kRights)
    {
        return "Administrator rights";
    }

    return {};
}

bool HelpRequest::validId(std::string_view id)
{
    const auto matches = [](char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    };

    return id.size() >= 16 && id.size() <= 32 && std::all_of(id.begin(), id.end(), matches);
}

HelpRequest::Problem HelpRequest::problemLine(const std::string& at, const std::string& text)
{
    std::string clean = Text::sanitizeUtf8(text);

    const auto matches = [](char c)
    {
        return control(c, false);
    };

    std::replace_if(clean.begin(), clean.end(), matches, ' ');
    return { at, Text::leftUtf16(clean, kProblemText) };
}

std::string HelpRequest::problem() const
{
    if (!validId(id))
    {
        return "id";
    }

    if (!Time::parseIso(at))
    {
        return "at";
    }

    if (subjectText(subject).empty())
    {
        return "subject";
    }

    if (forRights() ? !AccountReport::validName(account) || minutes < kLeastMinutes || minutes > kMostMinutes
                    : !account.empty() || minutes != 0)
    {
        return "rights";
    }

    if (!plain(note, kNote, true))
    {
        return "note";
    }

    if ((subject == "other" || forRights()) && Text::trimmed(note).empty())
    {
        return "note-missing";
    }

    const auto matches = [](const Problem& p)
    {
        return Time::parseIso(p.at) && !p.text.empty() && plain(p.text, kProblemText, false);
    };

    const bool lines = std::all_of(problems.begin(), problems.end(), matches);

    return lines && problems.size() <= kProblems ? std::string() : "problems";
}

Json HelpRequest::toJson() const
{
    Json json = Json().set("id", id).set("at", at).set("subject", subject).set("note", note);

    if (forRights())
    {
        json.set("rights", Json().set("account", account).set("minutes", minutes));
    }

    if (problems.empty())
    {
        return json;
    }

    Json list
    {
        Json::Array{}
    };

    for (const Problem& p : problems)
    {
        list.push(Json().set("at", p.at).set("text", p.text));
    }

    return json.set("problems", std::move(list));
}

std::optional<HelpRequest> HelpRequest::read(const Json& j)
{
    for (const char* key : { "id", "at", "subject", "note" })
    {
        if (!j[key].isString())
        {
            return std::nullopt;
        }
    }

    HelpRequest request
    {
        j["id"].asString(),
        j["at"].asString(),
        j["subject"].asString(),
        j["note"].asString(),
        {},
        j["rights"]["account"].asString(),
        j["rights"]["minutes"].asInt()
    };

    const Json& list = j["problems"];

    if ((!list.isNull() && !list.isArray()) || list.size() > kProblems)
    {
        return std::nullopt;
    }

    for (const Json& p : list.array())
    {
        if (!p["at"].isString() || !p["text"].isString())
        {
            return std::nullopt;
        }

        request.problems.push_back({ p["at"].asString(), p["text"].asString() });
    }

    return request.problem().empty() ? std::optional(std::move(request)) : std::nullopt;
}

} // namespace updraft
