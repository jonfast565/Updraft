#include "updraft/discover/FoundPlace.h"

#include "updraft/base/Json.h"
#include "updraft/base/Url.h"
#include "updraft/discover/Answer.h"

namespace updraft::discover
{

using base::Json;

FoundPlace FoundPlace::parse(std::string_view text)
{
    const auto json = text.size() <= kMaxBytes ? Json::parse(text) : std::nullopt;

    if (!json || !json->isObject())
    {
        return {};
    }

    const Json& files = (*json)["trust"];
    return
    {
        (*json)["instead"].asString(),
        (*json)["answer"].asString(),
        { files["file"].asString(), files["signature"].asString(), files["roots"].asString() }
    };
}

std::string FoundPlace::originOf(std::string_view text)
{
    const auto url = base::Url::parse(std::string(text));

    if (!url || url->host().empty() || (url->scheme() != "https" && url->scheme() != "http"))
    {
        return {};
    }

    const int port = url->port() > 0 ? url->port() : url->scheme() == "https" ? 443 : 80;

    return url->scheme() + "://" + url->host() + ":" + std::to_string(port);
}

std::string FoundPlace::dump() const
{
    if (empty())
    {
        return {};
    }

    Json json = Json().set("instead", m_instead).set("answer", m_answer);

    if (!m_files.trust.empty())
    {
        json.set("trust",
                 Json().set("file", m_files.trust).set("signature", m_files.signature).set("roots", m_files.roots));
    }

    return json.dump();
}

std::optional<Place> FoundPlace::place(std::string_view instead, const Trust& trust, std::string_view machine,
                                       base::TimePoint now) const
{
    const auto answer = !m_instead.empty() && m_instead == originOf(instead) ? Answer::parse(m_answer) : std::nullopt;

    return answer && answer->problem(trust, machine, now).empty() ? std::optional(answer->place()) : std::nullopt;
}

} // namespace updraft::discover
