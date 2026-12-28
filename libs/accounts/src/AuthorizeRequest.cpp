#include "updraft/accounts/AuthorizeRequest.h"

#include "updraft/accounts/ClientGrant.h"
#include "updraft/accounts/ClientMetadata.h"
#include "updraft/accounts/KeyScopes.h"
#include "updraft/accounts/OAuthAddress.h"
#include "updraft/base/Base64Url.h"
#include "updraft/base/FormFields.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

namespace updraft::accounts
{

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

        const auto parsedScopes = KeyScopes::parse(word);

        if (parsedScopes == KeyScope::Run)
        {
            return refuse("invalid_scope",
                          "Running commands without a person needs an access key that an admin made for it.");
        }

        if (!parsedScopes || !ClientGrant::offered().contains(*parsedScopes))
        {
            return refuse("invalid_scope", "The scopes are read, private, change and approve.");
        }

        scopes.insert(*parsedScopes);
    }
}

AuthorizeRequest AuthorizeRequest::parse(std::string_view query, const std::string& issuer)
{
    AuthorizeRequest request;
    const auto f = query.size() <= 8 * 1024 ? base::FormFields::parse(query, &request.unusable) : std::nullopt;

    if (!f)
    {
        if (request.unusable.empty())
        {
            request.unusable = "it asked for too much at once";
        }

        return request;
    }

    request.client = f->value("client_id");
    request.redirect = f->value("redirect_uri");
    request.state = f->value("state");
    request.unusable = ClientMetadata::idProblem(request.client);

    if (request.unusable.empty() && !ClientMetadata::redirectOk(request.redirect))
    {
        request.unusable = "it doesn't say where the answer goes, or not in a safe way";
    }

    if (!request.unusable.empty())
    {
        return request;
    }

    request.challenge = f->value("code_challenge");

    const auto challenge = base::Base64Url::decode(request.challenge, 32);

    if (f->value("response_type") != "code")
    {
        request.refuse("unsupported_response_type", "response_type has to be code.");
    }

    if (request.state.size() > 2048)
    {
        request.refuse("invalid_request", "state is too long.");
    }

    if (f->value("code_challenge_method") != "S256" || !challenge || challenge->size() != 32)
    {
        request.refuse("invalid_request", "A PKCE code_challenge with the method S256 is needed.");
    }

    if (!OAuthAddress::isResource(f->value("resource"), issuer))
    {
        request.refuse("invalid_target", "resource has to be this server's address of /mcp.");
    }

    request.takeScopes(f->value("scope"));
    return request;
}

} // namespace updraft::accounts
