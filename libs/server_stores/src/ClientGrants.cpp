#include "ClientGrants.h"

#include "updraft/accounts/AuthorizeRequest.h"
#include "updraft/accounts/OAuthAddress.h"
#include "updraft/accounts/Roles.h"
#include "updraft/base/Base64Url.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Result.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Text.h"

#include <algorithm>

using namespace updraft::accounts;
using updraft::base::Crypto;
using updraft::base::Json;
using updraft::base::Secret;
using updraft::base::Text;
using Outcome = SignInMethod::Outcome;

namespace
{

const std::string kPurpose = "updraft fleet: company refresh token of a connected program";
constexpr std::int64_t kRememberCode = 600;
constexpr std::int64_t kTouchEvery = 60;
constexpr const char* kDead = "This connection has ended. Connect again.";

}

ClientGrants::ClientGrants(Around around)
    : m_around(std::move(around)),
      m_grants(m_around.store.db())
{}

ClientGrants::Answer ClientGrants::refused(const char* error, const std::string& why, int status)
{
    return { status, Json().set("error", error).set("error_description", why) };
}

std::string ClientGrants::sealed(const std::string& provider, const std::string& under, const std::string& account)
{
    return provider.empty() ? provider
                            : Crypto::toBase64(Secret::seal(provider, Secret::deriveKey(under, kPurpose), account));
}

std::string ClientGrants::opened(const std::string& sealed, const std::string& under, const std::string& account)
{
    const auto raw = sealed.empty() ? std::nullopt : Crypto::fromBase64Up(sealed, 32 * 1024);

    return raw ? Secret::open(*raw, Secret::deriveKey(under, kPurpose), account).value_or(std::string())
               : std::string();
}

// The same as for the person's own sessions: whatever closes those closes this.
std::optional<ClientGrants::Account> ClientGrants::accountOf(const ClientGrant& g) const
{
    const auto found = m_around.admin.accessKeysOn() ? m_around.store.byId(g.account) : std::nullopt;

    if (!found || !found->enabled)
    {
        return std::nullopt;
    }

    if (g.method == "sso")
    {
        return m_around.company() && found->issuer == m_around.company()->config().issuer ? found : std::nullopt;
    }

    return g.method == "password" && found->issuer.empty() && !found->password.empty() &&
                   m_around.passwordAllowed(*found)
               ? found
               : std::nullopt;
}

std::optional<std::pair<ClientGrants::ClientGrant, ClientGrants::Account>>
ClientGrants::holder(const std::string& access) const
{
    const std::int64_t now = m_around.now();
    const auto found = m_grants.byAccess(access, now);
    const auto account = found ? accountOf(*found) : std::nullopt;

    if (!account)
    {
        return std::nullopt;
    }

    if (now - found->lastUsed >= kTouchEvery)
    {
        m_grants.used(found->id, now);
    }

    return std::pair(*found, *account);
}

void ClientGrants::end(const ClientGrant& g, const std::string& who, const std::string& why, const From& from)
{
    m_grants.remove(g.id);

    const auto found = m_around.store.byId(g.account);

    m_around.admin.record("client-ended", { who, from.address }, found ? found->name : std::string(),
                          g.name + ": " + why);
}

ClientGrants::Allowed ClientGrants::allow(const Account& a, const Session& s, const std::string& provider,
                                          const Asked& asked, const std::string& address)
{
    const std::int64_t now = m_around.now();

    if (!ClientGrant::allowed(asked.scopes))
    {
        return { {}, "That can't be allowed here." };
    }

    const auto matches = [&](KeyScope k)
    {
        return !Roles::covers(a.role, KeyScopes::least(k));
    };

    if (std::ranges::any_of(asked.scopes, matches))
    {
        return { {}, "Your role can't allow that." };
    }

    m_grants.dropOver(now);

    auto has = [now](const auto& c)
    {
        return c.second.until + kRememberCode <= now;
    };

    std::erase_if(m_codes, std::move(has));

    auto mine = m_grants.of(a.id);

    const auto byLastUsed = [](const ClientGrant& x, const ClientGrant& y)
    {
        return x.lastUsed > y.lastUsed;
    };

    std::ranges::sort(mine, byLastUsed);

    for (std::size_t i = ClientGrant::kMaxEach - 1; i < mine.size(); ++i)
    {
        end(mine[i], a.name, "made room for another", { address, {} });
    }

    const std::string code = AccountStore::newToken();

    ClientGrant grant
    {
        .account = a.id, .client = asked.client, .name = asked.name, .backTo = asked.backTo, .method = s.method,
        .amr = s.amr, .scopes = asked.scopes, .created = now, .lastUsed = now, .expires = now + kCodeLife,
        .refresh = sealed(provider, code, a.id)
    };

    grant.id = m_grants.add(grant);

    if (grant.id.empty())
    {
        return { {}, "The connection could not be stored. Try again." };
    }

    const std::int64_t confirmed = s.method != "sso" ? 0 : s.renewBy ? s.renewBy : s.expires;
    m_codes[AccountStore::hashOf(code)] =
    {
        grant.id, asked.client, asked.redirect, asked.challenge, now + kCodeLife, confirmed, asked.refreshes, false
    };

    m_around.admin.record("client-connected", { a.name, address }, a.name,
                          grant.name + ": " + AccessKey::scopesText(grant.scopes) + ", back to " + grant.backTo);
    return { code, {} };
}

void ClientGrants::token(const FormFields& f, const From& from, const std::string& issuer,
                         std::function<void(Answer)> done)
{
    if (f.has("client_secret") || f.has("client_assertion"))
    {
        return done(refused("invalid_client", "Programs have no secret here.", 401));
    }

    if (f.has("resource") && !OAuthAddress::isResource(f.value("resource"), issuer))
    {
        return done(refused("invalid_target", "resource has to be this server's address of /mcp."));
    }

    const std::string type = f.value("grant_type");

    if (type == "authorization_code")
    {
        return redeem(f, from, done);
    }

    if (type == "refresh_token")
    {
        return refresh(f, from, done);
    }

    done(refused(type.empty() ? "invalid_request" : "unsupported_grant_type",
                 "grant_type is authorization_code or refresh_token."));
}

void ClientGrants::redeem(const FormFields& f, const From& from, const Done& done)
{
    const auto it = m_codes.find(AccountStore::hashOf(f.value("code")));

    if (it == m_codes.end())
    {
        return done(refused("invalid_grant", "This code is unknown or was used long ago."));
    }

    Code& code = it->second;
    const auto found = m_grants.byId(code.grant);

    if (std::exchange(code.used, true))
    {
        // somebody else has it too
        if (found)
        {
            end(*found, "server", "its code was used twice", from);
        }

        return done(refused("invalid_grant", "This code was used already."));
    }

    const std::string verifier = f.value("code_verifier");
    const bool shape = verifier.size() >= 43 && verifier.size() <= 128;
    const bool same =
        f.value("client_id") == code.client && (!f.has("redirect_uri") || f.value("redirect_uri") == code.redirect);
    const bool proven =
        shape && Secret::equal(updraft::base::Base64Url::encode(Crypto::sha256(verifier)), code.challenge);
    const std::int64_t now = m_around.now();

    if (!same || !proven || now >= code.until)
    {
        if (found)
        {
            end(*found, "server", now >= code.until ? "its code ran out" : "its code came from another program", from);
        }

        return done(refused("invalid_grant",
                            now >= code.until ? "This code has run out." : "This code was made for another program."));
    }

    const auto account = found ? accountOf(*found) : std::nullopt;

    if (!account)
    {
        return done(refused("invalid_grant", kDead));
    }

    const std::string provider = opened(found->refresh, f.value("code"), account->id);
    const bool lasts = code.refreshes && (found->method != "sso" || !provider.empty());

    if (!lasts && !provider.empty())
    {
        m_around.company()->revoke(provider, from.network);
    }

    ClientGrant fresh = *found;
    fresh.expires = now + ClientGrant::kLongest;

    done(issue(std::move(fresh), lasts ? ClientGrantStore::newFamily() : std::string(),
               lasts ? provider : std::string(), code.confirmed));
}

ClientGrants::Answer ClientGrants::issue(ClientGrant g, const std::string& refresh, const std::string& provider,
                                         std::int64_t confirmed)
{
    const std::int64_t now = m_around.now();
    std::int64_t until = std::min(now + ClientGrant::kAccessLife, g.expires);

    if (confirmed)
    {
        until = std::min(until, confirmed); // the company's word counts no longer than that
    }

    if (until <= now && refresh.empty())
    {
        return refused("invalid_grant", kDead);
    }

    until = std::max(until, now + 1);

    if (refresh.empty())
    {
        g.expires = until;
    }

    g.lastUsed = now;
    g.refresh = sealed(provider, refresh, g.account);

    const std::string access = ClientGrantStore::newAccess();

    if (!m_grants.issue(g, access, until, refresh))
    {
        return refused("temporarily_unavailable", "The tokens could not be stored. Try again.", 503);
    }

    Json out;

    out.set("access_token", access)
        .set("token_type", "Bearer")
        .set("expires_in", until - now)
        .set("scope", AccessKey::scopesText(g.scopes));

    if (!refresh.empty())
    {
        out.set("refresh_token", refresh);
    }

    return { 200, std::move(out) };
}

void ClientGrants::refresh(const FormFields& f, const From& from, const Done& done)
{
    const std::string token = f.value("refresh_token");

    m_grants.dropOver(m_around.now());

    const auto shown = m_grants.byRefresh(token);

    if (!shown || shown->grant.client != f.value("client_id"))
    {
        return done(refused("invalid_grant", kDead));
    }

    const ClientGrant& grant = shown->grant;

    if (!shown->current)
    {
        // two have it: the program and somebody else
        end(grant, "server", "a used refresh token came again", from);
        return done(refused("invalid_grant", kDead));
    }

    const auto account = accountOf(grant);

    if (!account)
    {
        return done(refused("invalid_grant", kDead));
    }

    AuthorizeRequest again; // the same words as when it asked first

    again.takeScopes(f.value("scope"));

    const bool more = !again.error.empty() || !std::includes(grant.scopes.begin(), grant.scopes.end(),
                                                             again.scopes.begin(), again.scopes.end());
    if (more)
    {
        return done(refused("invalid_scope", "That was not allowed. Connect again to ask for more."));
    }

    if (grant.method == "sso")
    {
        return askCompany(grant, *account, token, from, done);
    }

    done(issue(grant, ClientGrantStore::nextTurn(token), {}, 0));
}

void ClientGrants::askCompany(const ClientGrant& g, const Account& a, const std::string& token, const From& from,
                              const Done& done)
{
    const std::string provider = opened(g.refresh, token, a.id);

    if (provider.empty())
    {
        return done(refused("invalid_grant", kDead));
    }

    if (!m_renewing.insert(g.id).second)
    {
        return done(refused("temporarily_unavailable", "This connection is being renewed already.",
                            503)); // a provider may take each token once
    }

    Session session;
    session.method = g.method;
    session.amr = g.amr;
    const std::int64_t span = m_around.company()->config().sessionMinutes * 60;

    auto checked = [this, g, token, from, done, provider, span](const SignInMethod::Result& r)
    {
        m_renewing.erase(g.id);

        const auto now = m_grants.byRefresh(token); // it may have ended meanwhile

        if (r.outcome == Outcome::Refused)
        {
            if (now)
            {
                end(now->grant, "company sign-in", r.detail, from);
            }

            return done(refused("invalid_grant", r.message));
        }

        if (!now || !now->current || !accountOf(now->grant))
        {
            return done(refused("invalid_grant", kDead));
        }

        if (r.outcome == Outcome::Unavailable && !r.refresh.empty())
        {
            m_grants.keepProviders(g.id,
                                   sealed(r.refresh, token, g.account)); // it was replaced before something else failed
        }

        if (r.outcome != Outcome::Ok)
        {
            return done(refused("temporarily_unavailable", r.message, 503));
        }

        const SsoConfig& config = m_around.company()->config();
        if (g.scopes.contains(KeyScope::Sign) && config.provesSecondFactor(g.amr) && !config.provesSecondFactor(r.amr))
        {
            end(now->grant, "company sign-in", "no second factor from the provider any more", from);
            return done(refused("invalid_grant", kDead));
        }

        done(issue(now->grant, ClientGrantStore::nextTurn(token), r.refresh.empty() ? provider : r.refresh,
                   m_around.now() + span));
    };

    m_around.company()->renew(session, a, provider, std::move(checked));
}

void ClientGrants::revoke(const FormFields& f, const From& from)
{
    const std::string token = f.value("token");
    const auto shown = m_grants.byRefresh(token);
    const auto optional = shown ? std::optional(shown->grant) : m_grants.byAccess(token, m_around.now());

    if (!optional || (f.has("client_id") && f.value("client_id") != optional->client))
    {
        return;
    }

    if (const std::string provider = shown ? opened(optional->refresh, token, optional->account) : std::string();
        !provider.empty() && m_around.company())
    {
        m_around.company()->revoke(provider, from.network);
    }

    end(*optional, optional->name, "signed out", from);
}
