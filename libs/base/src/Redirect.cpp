#include "updraft/base/Redirect.h"

#include "updraft/base/Url.h"

namespace updraft::base
{

Redirect::Decision Redirect::check(std::string_view origin, std::string_view from, std::string_view location)
{
    Decision d;

    if (location.empty())
    {
        d.reason = "redirect without Location";
        return d;
    }

    const auto fromUrl = Url::parse(from);
    const auto target = fromUrl ? Url::resolve(*fromUrl, location) : std::nullopt;

    if (!target || target->host().empty() || (target->scheme() != "http" && target->scheme() != "https"))
    {
        d.reason = "refusing redirect to " + std::string(location);
        return d;
    }

    if (fromUrl->scheme() == "https" && target->scheme() != "https")
    {
        d.reason = "refusing https -> http downgrade";
        return d;
    }

    const auto originUrl = Url::parse(origin);
    d.allowed = true;
    d.target = target->toString();
    d.stripAuth = !originUrl || !Url::sameOrigin(*originUrl, *target);
    return d;
}

} // namespace updraft::base
