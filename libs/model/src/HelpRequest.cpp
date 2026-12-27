#include "updraft/model/HelpRequest.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/model/AccountReport.h"

#include <algorithm>

namespace updraft
{

using base::Json;
using base::Text;
using base::Time;

namespace
{

bool control(char c, bool lines)
{
    return (static_cast<unsigned char>(c) < 0x20 && !(lines && c == '\n')) || c == 0x7f;
}

bool plain(const std::string& s, std::size_t most, bool lines)
{
    return std::none_of(s.begin(), s.end(),
                        [lines](char c)
                        {
                            return control(c, lines);
                        }) &&
           Text::sanitizeUtf8(s) == s && Text::utf16Length(s) <= most;
}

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
    return id.size() >= 16 && id.size() <= 32 &&
           std::all_of(id.begin(), id.end(),
                       [](char c)
                       {
                           return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                       });
}

HelpRequest::Problem HelpRequest::problemLine(const std::string& at, const std::string& text)
{
    std::string s = Text::sanitizeUtf8(text);
    std::replace_if(
        s.begin(), s.end(),
        [](char c)
        {
            return control(c, false);
        },
        ' ');
    return { at, Text::leftUtf16(s, kProblemText) };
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

    const bool lines =
        std::all_of(problems.begin(), problems.end(),
                    [](const Problem& p)
                    {
                        return Time::parseIso(p.at) && !p.text.empty() && plain(p.text, kProblemText, false);
                    });
    return lines && problems.size() <= kProblems ? std::string() : "problems";
}

Json HelpRequest::toJson() const
{
    Json o = Json().set("id", id).set("at", at).set("subject", subject).set("note", note);

    if (forRights())
    {
        o.set("rights", Json().set("account", account).set("minutes", minutes));
    }

    if (problems.empty())
    {
        return o;
    }

    Json list
    {
        Json::Array{}
    };

    for (const Problem& p : problems)
    {
        list.push(Json().set("at", p.at).set("text", p.text));
    }

    return o.set("problems", std::move(list));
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

    HelpRequest r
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

        r.problems.push_back({ p["at"].asString(), p["text"].asString() });
    }

    return r.problem().empty() ? std::optional(std::move(r)) : std::nullopt;
}

// ---------- what became of it ----------

const char* HelpState::name(State s)
{
    return s == State::Sent ? "sent" : s == State::Taken ? "taken" : "closed";
}

std::optional<HelpState::State> HelpState::stateOf(std::string_view text)
{
    for (const State s : { State::Sent, State::Taken, State::Closed })
    {
        if (text == name(s))
        {
            return s;
        }
    }

    return std::nullopt;
}

Json HelpState::toJson() const
{
    return Json().set("id", id).set("state", name(state)).set("at", at);
}

std::optional<std::vector<HelpState>> HelpState::read(const Json& list)
{
    if (!list.isArray() || list.size() > kMost)
    {
        return std::nullopt;
    }

    std::vector<HelpState> out;

    for (const Json& j : list.array())
    {
        const auto s = stateOf(j["state"].asString());

        if (!s || !HelpRequest::validId(j["id"].asString()) || !Time::parseIso(j["at"].asString()))
        {
            return std::nullopt;
        }

        out.push_back({ j["id"].asString(), *s, j["at"].asString() });
    }

    return out;
}

std::string HelpState::seen(const Json& list)
{
    return list.size() == 0 ? std::string() : base::Crypto::sha256Hex(list.dump()).substr(0, 16);
}

} // namespace updraft
