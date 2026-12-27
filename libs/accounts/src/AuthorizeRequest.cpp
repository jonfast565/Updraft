#include "updraft/accounts/AuthorizeRequest.h"

#include "updraft/accounts/ClientGrant.h"
#include "updraft/accounts/ClientMetadata.h"
#include "updraft/base/FormFields.h"
#include "updraft/base/Text.h"
#include "updraft/base/TextCodec.h"
#include "updraft/base/Url.h"

namespace updraft::accounts
{

using base::Url;

std::string OAuthAddress::issuer(const std::string& url)
{
    const auto u = Url::parse(url);

    if (!u || !u->hasAuthority() || u->host().empty() || !u->userInfo().empty() || u->hasQuery() || u->hasFragment() ||
        (!u->path().empty() && u->path() != "/"))
    {
        return {};
    }

    const bool local = u->scheme() == "http" && (u->host() == "127.0.0.1" || u->host() == "localhost");

    if (u->scheme() != "https" && !local)
    {
        return {};
    }

    const int usual = local ? 80 : 443;
    return u->scheme() + "://" + u->host() +
           (u->effectivePort() == usual ? std::string() : ":" + std::to_string(u->effectivePort()));
}

bool OAuthAddress::isResource(const std::string& asked, const std::string& issuer)
{
    const auto u = Url::parse(asked), mine = Url::parse(issuer);
    return u && mine && Url::sameOrigin(*u, *mine) && u->path() == "/mcp" && u->userInfo().empty() && !u->hasQuery() &&
           !u->hasFragment();
}

void AuthorizeRequest::refuse(const char* code, const char* reason)
{
    if (!error.empty())
    {
        return; // the first one is told
    }

    error = code;
    why = reason;
}

void AuthorizeRequest::takeScopes(const std::string& text)
{
    scopes.insert(KeyScope::Read);

    for (const std::string& word : base::Text::split(text, ' '))
    {
        if (word.empty() || word == "offline_access")
        {
            continue; // whether there is a refresh token is ours to say
        }

        const auto s = KeyScopes::parse(word);

        if (s == KeyScope::Run)
        {
            return refuse("invalid_scope",
                          "Running commands without a person needs an access key that an admin made for it.");
        }

        if (!s || !ClientGrant::offered().contains(*s))
        {
            return refuse("invalid_scope", "The scopes are read, private, change and approve.");
        }

        scopes.insert(*s);
    }
}

AuthorizeRequest AuthorizeRequest::parse(std::string_view query, const std::string& issuer)
{
    AuthorizeRequest r;
    const auto f = query.size() <= 8 * 1024 ? base::FormFields::parse(query, &r.unusable) : std::nullopt;

    if (!f)
    {
        if (r.unusable.empty())
        {
            r.unusable = "it asked for too much at once";
        }

        return r;
    }

    r.client = f->value("client_id");
    r.redirect = f->value("redirect_uri");
    r.state = f->value("state");
    r.unusable = ClientMetadata::idProblem(r.client);

    if (r.unusable.empty() && !ClientMetadata::redirectOk(r.redirect))
    {
        r.unusable = "it doesn't say where the answer goes, or not in a safe way";
    }

    if (!r.unusable.empty())
    {
        return r;
    }

    r.challenge = f->value("code_challenge");
    const auto challenge = base::Base64Url::decode(r.challenge, 32);

    if (f->value("response_type") != "code")
    {
        r.refuse("unsupported_response_type", "response_type has to be code.");
    }

    if (r.state.size() > 2048)
    {
        r.refuse("invalid_request", "state is too long.");
    }

    if (f->value("code_challenge_method") != "S256" || !challenge || challenge->size() != 32)
    {
        r.refuse("invalid_request", "A PKCE code_challenge with the method S256 is needed.");
    }

    if (!OAuthAddress::isResource(f->value("resource"), issuer))
    {
        r.refuse("invalid_target", "resource has to be this server's address of /mcp.");
    }

    r.takeScopes(f->value("scope"));
    return r;
}

} // namespace updraft::accounts
