#include "updraft/fleet/Removed.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;

Json Removed::toJson() const
{
    Json o;
    o.set("at", at).set("reason", reason == Reason::Age ? "age" : "cap");
    o.set(reason == Reason::Age ? "days" : "cap_bytes", limit);

    if (unfinished > 0)
    {
        o.set("unfinished", unfinished);
    }

    return answered ? o : o.set("answered", false);
}

std::optional<Removed> Removed::fromJson(const Json& j)
{
    const std::string& reason = j["reason"].asString();

    if (reason != "age" && reason != "cap")
    {
        return std::nullopt;
    }

    Removed r;
    r.at = j["at"].asString();
    r.reason = reason == "age" ? Reason::Age : Reason::Cap;
    const auto limit = j[r.reason == Reason::Age ? "days" : "cap_bytes"].integer();

    if (!limit || *limit < 0 || !base::Time::parseIso(r.at))
    {
        return std::nullopt;
    }

    r.limit = *limit;
    r.unfinished = std::max<std::int64_t>(j["unfinished"].asInt(), 0);
    r.answered = j["answered"].asBool(true);
    return r;
}

std::string Removed::days(std::int64_t n)
{
    return std::to_string(n) + (n == 1 ? " day" : " days");
}

std::string Removed::text() const
{
    std::string s = reason == Reason::Age
                        ? "removed after " + days(limit)
                        : "removed to keep stored output under " + base::Text::bytesIec(double(limit));

    if (!answered)
    {
        return s + "; no machine ever answered";
    }

    if (unfinished > 0)
    {
        s += "; " + std::to_string(unfinished) + (unfinished == 1 ? " machine" : " machines") + " never finished";
    }

    return s;
}

} // namespace updraft::fleet
