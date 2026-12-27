#include "updraft/accounts/SsoSignIn.h"

#include "updraft/accounts/AccountRules.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Origin.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Text.h"
#include "updraft/base/TextCodec.h"
#include "updraft/base/Url.h"

#include <algorithm>

namespace updraft::accounts
{

using base::Json;
using Kind = OidcProvider::Tokens::Kind;
using namespace std::chrono_literals;

namespace
{

constexpr RateLimiter::Rule kStarts{ 20, 15s }, kSiteStarts{ 60, 5s };

SignInMethod::Result busy()
{
    return { .outcome = SignInMethod::Outcome::Busy, .message = "The server is busy. Try again in a moment." };
}

SignInMethod::Result refused(std::string message, std::string detail)
{
    return { .outcome = SignInMethod::Outcome::Refused, .message = std::move(message), .detail = std::move(detail) };
}

} // namespace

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

    const auto u = base::Url::parse(redirect);
    const std::string here = u ? "http://127.0.0.1:" + std::to_string(u->port()) : std::string();

    const bool local = u && u->port() >= 1024 && u->port() <= 65535 && redirect.starts_with(here + "/callback") &&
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
    return ports.empty() || std::find(ports.begin(), ports.end(), u->port()) != ports.end()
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

    const Pending p
    {
        base::Base64Url::encode(base::Crypto::randomBytes(32)),
        attempt.body["challenge"].asString(),
        attempt.body["redirect_uri"].asString(),
        attempt.network,
        site,
        m_now() + kPendingLife,
        0
    };

    const bool taken =
        m_queue.post({ attempt.network, site },
                     [this, state, p, done, way]
                     {
                         std::string why;
                         const auto url = m_provider.authorizeUrl(
                             { state, p.nonce, p.challenge, p.redirect, way == Way::Page }, &why);
                         m_exclusive(
                             [&]
                             {
                                 if (!url)
                                 {
                                     return done(
                                     {
                                         Outcome::Unavailable,
                                         config().name + " sign-in is not available: " + why + ".",
                                         {},
                                         {}
                                     });
                                 }

                                 m_pending.keep(AccountStore::hashOf(state), p, m_now());
                                 done({ Outcome::Ok, {}, *url, state });
                             });
                     });
    if (!taken)
    {
        done({ Outcome::Busy, "The server is busy. Try again in a moment.", {}, {} });
    }
}

void SsoSignIn::verify(Attempt attempt, Done done)
{
    const std::string &code = attempt.body["code"].asString(), &verifier = attempt.body["verifier"].asString();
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

    const Pending p = *waiting;
    m_pending.erase(key); // once, whatever comes of it

    const bool taken = m_queue.post({ attempt.network, p.site },
                                    [this, p, code, verifier, done]
                                    {
                                        const auto tokens = m_provider.redeem(code, verifier, p.redirect, p.nonce);
                                        bool in = false;
                                        m_exclusive(
                                            [&]
                                            {
                                                const Result r = admit(tokens);
                                                in = r.outcome == Outcome::Ok;
                                                done(r);
                                            });

                                        if (!in && !tokens.refresh.empty())
                                        {
                                            m_provider.revoke(tokens.refresh); // nobody will use it here
                                        }
                                    });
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
            .outcome = Outcome::Unavailable, .message = config().name + " sign-in is not available: " + t.why + ".",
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
    Result r = provision(subject, t.claims, *decision.role);
    r.ownSecondFactor = true;
    r.amr = SsoConfig::amrOf(t.claims);
    r.refresh = t.refresh;
    return r;
}

SignInMethod::Result SsoSignIn::provision(const std::string& subject, const Json& claims, Role role)
{
    auto a = m_store.byIdentity(config().issuer, subject);

    if (a && !a->enabled)
    {
        return
        {
            .outcome = Outcome::Refused, .message = "This account is disabled.", .subject = a->name,
            .detail = "account is disabled"
        };
    }

    if (a)
    {
        const std::string why =
            a->rolePinned || a->role == role ? std::string() : m_admin.setRoleFromProvider(a->id, role);
        if (!why.empty())
        {
            return
            {
                .outcome = Outcome::Refused, .message = "Your role could not be updated: " + why + ".",
                .subject = a->name, .detail = "role not updated"
            };
        }

        return { .outcome = Outcome::Ok, .account = a->id, .subject = a->name };
    }

    Account n;
    n.id = AccountStore::newId();
    n.name = freeName(claims);
    n.displayName = claims["name"].asString();

    if (!AccountRules::checkDisplayName(n.displayName).empty())
    {
        n.displayName.clear();
    }

    n.role = role;
    n.issuer = config().issuer;
    n.subject = subject;
    n.created = m_now();

    if (!m_store.add(n))
    {
        return
        {
            .outcome = Outcome::Unavailable, .message = "The account could not be made. Try again.",
            .detail = "account not stored"
        };
    }

    m_admin.record("account-created", { "company sign-in", "" }, n.name, std::string("role ") + Roles::name(role));
    return { .outcome = Outcome::Ok, .account = n.id, .subject = n.name };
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
        const std::string n = base + "-" + base::Crypto::toHex(base::Crypto::randomBytes(4));
        if (!m_store.byName(n))
        {
            return n;
        }
    }
}

void SsoSignIn::renew(const Session& s, const Account& a, std::string refreshToken, Done done)
{
    const bool taken = m_queue.post(
        { a.id, {}, true },
        [this, s, a, refreshToken = std::move(refreshToken), done]() mutable
        {
            const auto t = m_provider.renew(refreshToken, a.subject);
            bool ended = false;
            m_exclusive(
                [&]
                {
                    if (t.kind == Kind::Unavailable)
                    {
                        return done(
                        {
                            .outcome = Outcome::Unavailable,
                            .message = config().name + " cannot be asked right now: " + t.why + ".", .account = a.id,
                            .subject = a.name, .detail = t.why, .refresh = t.refresh
                        });
                    }

                    const auto decision =
                        t.kind == Kind::Ok ? config().decide(t.claims) : SsoConfig::Decision{ std::nullopt, t.why };
                    const auto now = m_store.byId(a.id);
                    std::string why = decision.why;

                    if (decision.role && (!now || !now->enabled))
                    {
                        why = "account is disabled";
                    }

                    // a renewed token often does not say how the person signed in: then what the first one said still counts
                    const bool second =
                        decision.role && (SsoConfig::saysHow(t.claims) ? config().provesSecondFactor(t.claims)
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

                    ended = !why.empty();

                    if (ended)
                    {
                        return done(
                        {
                            .outcome = Outcome::Refused,
                            .message = "Your company sign-in has ended: " + why + ". Sign in again.", .account = a.id,
                            .subject = a.name, .detail = why
                        });
                    }

                    done(
                    {
                        .outcome = Outcome::Ok, .account = a.id, .subject = a.name,
                        .amr = SsoConfig::saysHow(t.claims) ? SsoConfig::amrOf(t.claims) : s.amr, .refresh = t.refresh
                    });
                });

            if (ended)
            {
                m_provider.revoke(t.refresh.empty() ? refreshToken : t.refresh);
            }

            base::Secret::wipe(refreshToken);
        });
    if (!taken)
    {
        done(busy());
    }
}

void SsoSignIn::revoke(std::string refreshToken, const std::string& network)
{
    m_queue.post({ network, {}, true },
                 [this, t = std::move(refreshToken)]
                 {
                     m_provider.revoke(t);
                 }); // best effort: the session is gone already
}

} // namespace updraft::accounts
