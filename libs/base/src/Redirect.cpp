#include "updraft/base/Redirect.h"

#include "updraft/base/Url.h"

namespace updraft::base
{

Redirect::Decision Redirect::check(std::string_view origin, std::string_view from, std::string_view location)
{
    Decision decision;

    if (location.empty())
    {
        decision.reason = "redirect without Location";
        return decision;
    }

    const auto fromUrl = Url::parse(from);
    const auto target = fromUrl ? Url::resolve(*fromUrl, location) : std::nullopt;

    if (!target || target->host().empty() || (target->scheme() != "http" && target->scheme() != "https"))
    {
        decision.reason = "refusing redirect to " + std::string(location);
        return decision;
    }

    if (fromUrl->scheme() == "https" && target->scheme() != "https")
    {
        decision.reason = "refusing https -> http downgrade";
        return decision;
    }

    const auto originUrl = Url::parse(origin);

    decision.allowed = true;
    decision.target = target->toString();
    decision.stripAuth = !originUrl || !Url::sameOrigin(*originUrl, *target);
    return decision;
}

} // namespace updraft::base
