#include "updraft/accounts/ClientMetadata.h"

#include "updraft/accounts/AccountRules.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

#include <algorithm>
#include <cctype>

namespace updraft::accounts
{

using base::Json;
using base::Text;
using base::Url;

namespace
{

constexpr base::JsonParseOptions kShallow
{
    8,
    true
};
constexpr std::size_t kMaxAddress = 512;
constexpr std::size_t kMaxRedirects = 32;

} // namespace

bool ClientMetadata::localHost(const Url& u)
{
    return u.host() == "127.0.0.1" || u.host() == "localhost" || u.host() == "[::1]";
}

bool ClientMetadata::named(const Json& list, std::string_view v)
{
    auto hasAsString = [v](const Json& e)
    {
        return e.asString() == v;
    };

    return std::any_of(list.array().begin(), list.array().end(), std::move(hasAsString));
}

std::string ClientMetadata::idProblem(const std::string& id)
{
    const auto u = id.size() <= kMaxAddress ? Url::parse(id) : std::nullopt;

    if (!u || u->scheme() != "https" || !u->hasAuthority())
    {
        return "its client id is not an https address";
    }

    if (!u->userInfo().empty() || u->hasQuery() || u->hasFragment() || u->path().size() < 2)
    {
        return "its client id is not a plain address of a document";
    }

    const std::string path = Url::percentDecode(u->path());
    for (const std::string& part : Text::split(path, '/'))
    {
        if (part == "." || part == "..")
        {
            return "its client id is not a plain address of a document";
        }
    }

    // a name with a dot whose last part is no number: neither an address nor a name of the local network
    const std::string& host = u->host();
    const std::size_t dot = host.rfind('.');
    const bool name = dot != std::string::npos && dot + 1 < host.size() &&
                      !std::isdigit(static_cast<unsigned char>(host[dot + 1])) && host.find('[') == std::string::npos;

    return name ? std::string() : "its client id names no host on the internet";
}

bool ClientMetadata::isLocal(const std::string& redirect)
{
    const auto url = Url::parse(redirect);

    return url && url->hasAuthority() && localHost(*url);
}

bool ClientMetadata::redirectOk(const std::string& redirect)
{
    const auto u = redirect.size() <= kMaxAddress ? Url::parse(redirect) : std::nullopt;

    if (!u || !u->hasAuthority() || u->host().empty() || !u->userInfo().empty() || u->hasFragment())
    {
        return false;
    }

    return u->scheme() == "https" || (u->scheme() == "http" && localHost(*u));
}

std::optional<ClientMetadata> ClientMetadata::parse(std::string_view json, const std::string& id, std::string* why)
{
    const auto refuse = [why](const char* text)
    {
        *why = text;

        return std::nullopt;
    };

    const auto j = json.size() <= kMaxBytes ? Json::parse(json, nullptr, kShallow) : std::nullopt;

    if (!j || !j->isObject())
    {
        return refuse("its description is not JSON");
    }

    if ((*j)["client_id"].asString() != id)
    {
        return refuse("its description is about another program");
    }

    if (j->contains("client_secret") || j->contains("client_secret_expires_at"))
    {
        return refuse("its description holds a secret");
    }

    if (j->contains("token_endpoint_auth_method") && (*j)["token_endpoint_auth_method"].asString() != "none")
    {
        return refuse("it wants to prove itself in a way this server doesn't know");
    }

    if (j->contains("grant_types") && !named((*j)["grant_types"], "authorization_code"))
    {
        return refuse("it doesn't sign people in");
    }

    if (j->contains("response_types") && !named((*j)["response_types"], "code"))
    {
        return refuse("it doesn't sign people in");
    }

    ClientMetadata metadata;
    metadata.id = id;
    metadata.host = Url::parse(id)->host();
    metadata.name = Text::trimmedUnicode((*j)["client_name"].asString());
    metadata.refreshes = named((*j)["grant_types"], "refresh_token");

    if (!AccountRules::checkKeyName(metadata.name).empty())
    {
        return refuse("it has no name that can be shown");
    }

    const auto& all = (*j)["redirect_uris"].array();

    if (all.empty() || all.size() > kMaxRedirects)
    {
        return refuse("it doesn't say where answers go");
    }

    for (const Json& one : all) // addresses of an app's own kind ("app://") are for other servers
    {
        if (redirectOk(one.asString()))
        {
            metadata.redirects.push_back(one.asString());
        }
    }

    if (metadata.redirects.empty())
    {
        return refuse("it names no address an answer may go to");
    }

    return metadata;
}

bool ClientMetadata::goesBackTo(const std::string& redirect) const
{
    if (!redirectOk(redirect))
    {
        return false;
    }

    if (std::ranges::find(redirects, redirect) != redirects.end())
    {
        return true;
    }

    const auto asked = Url::parse(redirect);

    if (asked->scheme() != "http")
    {
        return false; // http is only the person's own computer
    }

    const auto matches = [&](const std::string& one)
    {
        const auto url = Url::parse(one);

        return url->scheme() == "http" && url->host() == asked->host() && url->path() == asked->path() &&
               url->hasQuery() == asked->hasQuery() && url->query() == asked->query();
    };

    return std::ranges::any_of(redirects, matches);
}

bool ClientMetadata::onlyLocal() const
{
    return std::ranges::all_of(redirects, isLocal);
}

} // namespace updraft::accounts
