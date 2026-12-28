#include "updraft/accounts/SsoSignIn.h"

#include "updraft/accounts/AccountRules.h"
#include "updraft/base/Base64Url.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Origin.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

#include <algorithm>

namespace updraft::accounts
{

using base::Json;
using Kind = OidcProvider::Tokens::Kind;
using namespace std::chrono_literals;

namespace
{

constexpr RateLimiter::Rule kStarts
{
    20,
    15s
};
constexpr RateLimiter::Rule kSiteStarts
{
    60,
    5s
};

} // namespace

SignInMethod::Result SsoSignIn::busy()
{
    return
    {
        .outcome = SignInMethod::Outcome::Busy,
        .message = "The server is busy. Try again in a moment."
    };
}

SignInMethod::Result SsoSignIn::refused(std::string message, std::string detail)
{
    return
    {
        .outcome = SignInMethod::Outcome::Refused,
        .message = std::move(message),
        .detail = std::move(detail)
    };
}

SsoSignIn::SsoSignIn(SsoConfig config, OidcProvider::Fetch fetch, AccountStore &store, AccountAdmin &admin, Exclusive exclusive, std::function<std::int64_t()> now,
                     RateLimiter::Clock clock)
    : m_store(store), m_admin(admin), m_exclusive(std::move(exclusive)), m_now(now), m_limits(std::move(clock)),
      m_provider(std::move(config), fetch ? std::move(fetch) : [this](io::HttpRequest r) { return BoundedFetch::run(std::move(r), {}, &m_queue.stopping()); }, now)
{}

// A S256 challenge, and a redirect to this very machine, made for this server.
std::string SsoSignIn::checkStart(const Json& body, Way way) const
{
    const auto challenge = base::Base64Url::decode(body["challenge"].asString(), 32);
    if (!challenge || challenge->size() != 32)
    {
        return "expected a PKCE S256 challenge";
    }

    const std::string& redirect = body["redirect_uri"].asString();

    if (way == Way::Page)
    {
        return redirect == config().pageRedirect() ? std::string() : "that is not this server's page";
    }

    const auto url = base::Url::parse(redirect);
    const std::string here = url ? "http://127.0.0.1:" + std::to_string(url->port()) : std::string();

    const bool local = url && url->port() >= 1024 && url->port() <= 65535 && redirect.starts_with(here + "/callback") &&
                       redirect.find_first_of("?#") == std::string::npos;
    if (!local)
    {
        return "the redirect must be http://127.0.0.1:<port>/callback/<tag>";
    }

    if (redirect != here + config().redirectPath())
    {
        return "Company sign-in works only at this server's own address, " + config().publicUrl + ". Use that one.";
    }

    const auto& ports = config().redirectPorts;

    return ports.empty() || std::ranges::find(ports, url->port()) != ports.end()
               ? std::string()
               : "that redirect port is not one the owner allows";
}

void SsoSignIn::start(Attempt attempt, std::function<void(Started)> done, Way way)
{
    if (const std::string why = checkStart(attempt.body, way); !why.empty())
    {
        return done({ Outcome::BadRequest, why, {}, {} });
    }

    const std::string site = attempt.site.empty() ? attempt.network : attempt.site;

    if (!m_limits.take(attempt.network, kStarts) || !m_limits.take("site " + site, kSiteStarts))
    {
        return done({ Outcome::TooMany, "Too many tries. Wait a moment and try again.", {}, {} });
    }

    const std::string state = base::Base64Url::encode(base::Crypto::randomBytes(32));

    const Pending pending
    {
        base::Base64Url::encode(base::Crypto::randomBytes(32)),
        attempt.body["challenge"].asString(),
        attempt.body["redirect_uri"].asString(),
        attempt.network,
        site,
        m_now() + kPendingLife,
        0
    };

    auto body = [this, state, pending, done, way]
    {
        std::string why;
        const auto url = m_provider.authorizeUrl(
            { state, pending.nonce, pending.challenge, pending.redirect, way == Way::Page }, &why);

        const auto startSignIn = [&]
        {
            if (!url)
            {
                return done(
                    { Outcome::Unavailable, config().name + " sign-in is not available: " + why + ".", {}, {} });
            }

            m_pending.keep(AccountStore::hashOf(state), pending, m_now());
            done({ Outcome::Ok, {}, *url, state });
        };

        m_exclusive(startSignIn);
    };

    const bool taken = m_queue.post({ attempt.network, site }, std::move(body));
    if (!taken)
    {
        done({ Outcome::Busy, "The server is busy. Try again in a moment.", {}, {} });
    }
}

void SsoSignIn::verify(Attempt attempt, Done done)
{
    const std::string& code = attempt.body["code"].asString();
    const std::string& verifier = attempt.body["verifier"].asString();
    const std::string key = AccountStore::hashOf(attempt.body["state"].asString());
    Pending* const waiting = m_pending.find(key, m_now());

    if (!waiting)
    {
        return done(refused("This sign-in has run out. Start again.", "unknown or expired state"));
    }

    const bool shape = verifier.size() >= 43 && verifier.size() <= 128 && !code.empty() && code.size() <= 4096;
    if (!shape || !base::Secret::equal(base::Base64Url::encode(base::Crypto::sha256(verifier)), waiting->challenge))
    {
        if (++waiting->wrong >= 3)
        {
            m_pending.erase(key);
        }

        return done(refused("This sign-in was started by another program. Start again.", "wrong PKCE verifier"));
    }

    if (!verifier.ends_with("." + base::Origin::digest(config().publicUrl)))
    {
        m_pending.erase(key);
        return done(refused("This sign-in was made for another fleet server. Use this one's own address, " +
                                config().publicUrl + ".",
                            "PKCE verifier made for another server"));
    }

    const Pending pending = *waiting;

    m_pending.erase(key); // once, whatever comes of it

    auto body = [this, pending, code, verifier, done]
    {
        const auto tokens = m_provider.redeem(code, verifier, pending.redirect, pending.nonce);
        bool in = false;

        const auto admitPerson = [&]
        {
            const Result result = admit(tokens);

            in = result.outcome == Outcome::Ok;
            done(result);
        };

        m_exclusive(admitPerson);

        if (!in && !tokens.refresh.empty())
        {
            m_provider.revoke(tokens.refresh); // nobody will use it here
        }
    };

    const bool taken = m_queue.post({ attempt.network, pending.site }, std::move(body));
    if (!taken)
    {
        done(busy());
    }
}

// From verified claims to an account: by issuer and subject only, never by e-mail address or name.
SignInMethod::Result SsoSignIn::admit(const OidcProvider::Tokens& t)
{
    if (t.kind == Kind::Unavailable)
    {
        return
        {
            .outcome = Outcome::Unavailable,
            .message = config().name + " sign-in is not available: " + t.why + ".",
            .detail = t.why
        };
    }

    if (t.kind == Kind::Refused)
    {
        return refused("The sign-in was refused: " + t.why + ".", t.why);
    }

    const auto decision = config().decide(t.claims);

    if (!decision.role)
    {
        return refused("Your company account does not open this fleet server: " + decision.why + ".", decision.why);
    }

    if (config().requireSecondFactor && !config().provesSecondFactor(t.claims))
    {
        return refused("This server needs a second factor, and " + config().name + " did not say you used one.",
                       "no second factor from the provider");
    }

    const std::string& subject = t.claims["sub"].asString();
    Result result = provision(subject, t.claims, *decision.role);
    result.ownSecondFactor = true;
    result.amr = SsoConfig::amrOf(t.claims);
    result.refresh = t.refresh;

    return result;
}

SignInMethod::Result SsoSignIn::provision(const std::string& subject, const Json& claims, Role role)
{
    auto found = m_store.byIdentity(config().issuer, subject);

    if (found && !found->enabled)
    {
        return
        {
            .outcome = Outcome::Refused,
            .message = "This account is disabled.",
            .subject = found->name,
            .detail = "account is disabled"
        };
    }

    if (found)
    {
        const std::string why =
            found->rolePinned || found->role == role ? std::string() : m_admin.setRoleFromProvider(found->id, role);
        if (!why.empty())
        {
            return
            {
                .outcome = Outcome::Refused,
                .message = "Your role could not be updated: " + why + ".",
                .subject = found->name,
                .detail = "role not updated"
            };
        }

        return { .outcome = Outcome::Ok, .account = found->id, .subject = found->name };
    }

    Account account;
    account.id = AccountStore::newId();
    account.name = freeName(claims);
    account.displayName = claims["name"].asString();

    if (!AccountRules::checkDisplayName(account.displayName).empty())
    {
        account.displayName.clear();
    }

    account.role = role;
    account.issuer = config().issuer;
    account.subject = subject;
    account.created = m_now();

    if (!m_store.add(account))
    {
        return
        {
            .outcome = Outcome::Unavailable,
            .message = "The account could not be made. Try again.",
            .detail = "account not stored"
        };
    }

    m_admin.record("account-created", { "company sign-in", "" }, account.name,
                   std::string("role ") + Roles::name(role));

    return
    {
        .outcome = Outcome::Ok,
        .account = account.id,
        .subject = account.name
    };
}

// A readable user name that nobody has: a label only. The number keeps a newcomer from taking the look of someone else.
std::string SsoSignIn::freeName(const Json& claims) const
{
    const bool verified = claims["email_verified"].asBool() || claims["email_verified"].asString() == "true";
    std::string base =
        AccountRules::userName(verified ? claims["email"].asString() : claims["preferred_username"].asString());

    if (base.empty() || base.size() > 50)
    {
        base = "sso";
    }

    if (base != "sso" && !m_store.byName(base))
    {
        return base;
    }

    for (;;)
    {
        const std::string text = base + "-" + base::Crypto::toHex(base::Crypto::randomBytes(4));
        if (!m_store.byName(text))
        {
            return text;
        }
    }
}

std::string SsoSignIn::whyEnded(const Session& s, const Account& a, const OidcProvider::Tokens& renewed)
{
    const auto decision =
        renewed.kind == Kind::Ok ? config().decide(renewed.claims) : SsoConfig::Decision{ std::nullopt, renewed.why };
    const auto now = m_store.byId(a.id);
    std::string why = decision.why;

    if (decision.role && (!now || !now->enabled))
    {
        why = "account is disabled";
    }

    // a renewed token often does not say how the person signed in: then what the first one said still counts
    const bool second =
        decision.role && (SsoConfig::saysHow(renewed.claims) ? config().provesSecondFactor(renewed.claims)
                                                             : config().provesSecondFactor(s.amr));
    if (decision.role && why.empty() && config().requireSecondFactor && !second)
    {
        why = "no second factor from the provider";
    }

    if (decision.role && why.empty() && !now->rolePinned && now->role != *decision.role)
    {
        m_admin.setRoleFromProvider(a.id, *decision.role);
        why = "the role changed";
    }

    return why;
}

void SsoSignIn::renew(const Session& s, const Account& a, std::string refreshToken, Done done)
{
    auto body = [this, s, a, refreshToken = std::move(refreshToken), done]() mutable
    {
        const auto renewed = m_provider.renew(refreshToken, a.subject);
        bool ended = false;

        const auto renewSession = [&]
        {
            if (renewed.kind == Kind::Unavailable)
            {
                return done(
                {
                    .outcome = Outcome::Unavailable,
                    .message = config().name + " cannot be asked right now: " + renewed.why + ".",
                    .account = a.id,
                    .subject = a.name,
                    .detail = renewed.why,
                    .refresh = renewed.refresh
                });
            }

            const std::string why = whyEnded(s, a, renewed);

            ended = !why.empty();

            if (ended)
            {
                return done(
                {
                    .outcome = Outcome::Refused,
                    .message = "Your company sign-in has ended: " + why + ". Sign in again.",
                    .account = a.id,
                    .subject = a.name,
                    .detail = why
                });
            }

            done(
            {
                .outcome = Outcome::Ok,
                .account = a.id,
                .subject = a.name,
                .amr = SsoConfig::saysHow(renewed.claims) ? SsoConfig::amrOf(renewed.claims) : s.amr,
                .refresh = renewed.refresh
            });
        };

        m_exclusive(renewSession);

        if (ended)
        {
            m_provider.revoke(renewed.refresh.empty() ? refreshToken : renewed.refresh);
        }

        base::Secret::wipe(refreshToken);
    };

    const bool taken = m_queue.post({ a.id, {}, true }, std::move(body));
    if (!taken)
    {
        done(busy());
    }
}

void SsoSignIn::revoke(std::string refreshToken, const std::string& network)
{
    auto body = [this, t = std::move(refreshToken)]
    {
        m_provider.revoke(t);
    };

    m_queue.post({ network, {}, true },
                 std::move(body)); // best effort: the session is gone already
}

} // namespace updraft::accounts
