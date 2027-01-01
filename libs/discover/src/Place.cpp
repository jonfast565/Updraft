#include "updraft/discover/Place.h"

#include "updraft/base/Url.h"

#include <algorithm>

namespace updraft::discover
{

using base::Json;
using base::Url;

namespace
{

constexpr std::size_t kMaxUrl = 120;

}

// A server and nothing else; `secure`: it may be https
bool Place::isServer(const std::string& text, bool secure)
{
    const auto url = text.size() <= kMaxUrl ? Url::parse(text) : std::nullopt;

    return url && url->isPlainServer() && url->path().empty() && url->userInfo().empty() &&
           (secure || url->scheme() == "http");
}

bool Place::validKey(const std::string& sha256)
{
    const auto isHex = [](char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    };

    return sha256.size() == 64 && std::ranges::all_of(sha256, isHex);
}

Json Place::toJson() const
{
    Json json = Json::Object{};

    for (const auto& [name, value] :
         { std::pair<const char*, const std::string*>{ "url", &url }, { "tls", &tls }, { "old", &old } })
    {
        if (!value->empty())
        {
            json.set(name, *value);
        }
    }

    return json;
}

std::optional<Place> Place::read(const Json& json)
{
    Place place
    {
        json["url"].asString(),
        json["tls"].asString(),
        json["old"].asString()
    };

    const bool secure = place.url.starts_with("https://");
    const bool good = (!place.url.empty() || !place.old.empty()) && (place.url.empty() || isServer(place.url, true)) &&
                      (place.old.empty() || isServer(place.old, false)) &&
                      (place.tls.empty() || (secure && validKey(place.tls)));

    return good ? std::optional(std::move(place)) : std::nullopt;
}

} // namespace updraft::discover
