#include "updraft/fleet/Removed.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;

Json Removed::toJson() const
{
    Json json;

    json.set("at", at).set("reason", reason == Reason::Age ? "age" : "cap");
    json.set(reason == Reason::Age ? "days" : "cap_bytes", limit);

    if (unfinished > 0)
    {
        json.set("unfinished", unfinished);
    }

    return answered ? json : json.set("answered", false);
}

std::optional<Removed> Removed::fromJson(const Json& j)
{
    const std::string& reason = j["reason"].asString();

    if (reason != "age" && reason != "cap")
    {
        return std::nullopt;
    }

    Removed removed;
    removed.at = j["at"].asString();
    removed.reason = reason == "age" ? Reason::Age : Reason::Cap;
    const auto limit = j[removed.reason == Reason::Age ? "days" : "cap_bytes"].integer();

    if (!limit || *limit < 0 || !base::Time::parseIso(removed.at))
    {
        return std::nullopt;
    }

    removed.limit = *limit;
    removed.unfinished = std::max<std::int64_t>(j["unfinished"].asInt(), 0);
    removed.answered = j["answered"].asBool(true);
    return removed;
}

std::string Removed::days(std::int64_t n)
{
    return std::to_string(n) + (n == 1 ? " day" : " days");
}

std::string Removed::text() const
{
    std::string text = reason == Reason::Age
                           ? "removed after " + days(limit)
                           : "removed to keep stored output under " + base::Text::bytesIec(double(limit));

    if (!answered)
    {
        return text + "; no machine ever answered";
    }

    if (unfinished > 0)
    {
        text += "; " + std::to_string(unfinished) + (unfinished == 1 ? " machine" : " machines") + " never finished";
    }

    return text;
}

} // namespace updraft::fleet
