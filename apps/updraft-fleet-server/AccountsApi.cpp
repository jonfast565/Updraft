#include "AccountsApi.h"

#include "updraft/accounts/AccountRules.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Text.h"
#include "updraft/base/TextCodec.h"
#include "updraft/base/Time.h"
#include "updraft/base/Totp.h"

#include <algorithm>

using namespace updraft::accounts;
using updraft::base::Json;
using updraft::base::Secret;
using updraft::base::Text;
using updraft::base::Totp;
using updraft::http::HttpServer;
using Outcome = SignInMethod::Outcome;

namespace
{

constexpr std::int64_t kChallengeLife = 300, kTouchEvery = 60;
constexpr std::int64_t kRenewalGrace = 300;
constexpr std::size_t kMaxChallenges = 500, kChallengesEach = 5, kMaxBody = 64 * 1024;
constexpr std::int64_t kCountEvery = 600;
const RateLimiter::Rule kLogSite{ 20, std::chrono::seconds(30) }, kLogAll{ 200, std::chrono::seconds(3) };
const std::string kRefreshPurpose = "updraft fleet: refresh token of a session";

std::string iso(std::int64_t seconds)
{
    return seconds ? updraft::base::Time::toIso(updraft::base::TimePoint(std::chrono::seconds(seconds)))
                   : std::string();
}

std::string bearer(const updraft::http::Request& r)
{
    const std::string h = r.header("authorization");
    return h.starts_with("Bearer ") ? h.substr(7) : std::string();
}

Json bodyOf(const updraft::http::Request& r)
{
    return HttpServer::parseObject(r.body).value_or(Json(Json::Object()));
}

} // namespace

AccountsApi::AccountsApi(updraft::db::Database& db, Options o, SignInMethod::Exclusive exclusive)
    : m_opt(
          [&]
          {
              if (!o.now)
              {
                  o.now = []
                  {
                      return std::int64_t(std::chrono::duration_cast<std::chrono::seconds>(
                                              updraft::base::Time::now().time_since_epoch())
                                              .count());
                  };
              }

              return std::move(o);
          }()),
      m_store(db),
      m_keys(db),
      m_admin(m_store, m_opt.events, m_opt.now),
      m_guard(m_opt.clock),
      m_logLimits(m_opt.clock),
      m_clients(
      {
          m_store,
          m_admin,
          [this]
          {
              return m_sso.get();
          },
          [this](const Account& a)
          {
              return passwordAllowed(a);
          },
          [this](const Account& a)
          {
              return owedBy(a);
          },
          m_opt.now
      }),
      m_password(std::make_unique<PasswordSignIn>(m_store, m_guard, exclusive, m_opt.now, m_opt.passwordCost))
{
    if (m_opt.sso)
    {
        m_sso =
            std::make_unique<SsoSignIn>(*m_opt.sso, m_opt.fetch, m_store, m_admin, exclusive, m_opt.now, m_opt.clock);
    }
}

bool AccountsApi::start(std::string* err)
{
    return m_store.createTables(err);
}

const std::map<std::string, AccountsApi::Handler>& AccountsApi::handlers()
{
    using A = AccountsApi;

    static const std::map<std::string, Handler> h =
    {
        {
            "GET /admin/sign-in",
            &A::signInOptions
        },
        {
            "POST /admin/session",
            &A::signIn
        },
        {
            "POST /admin/session/code",
            &A::signInCode
        },
        {
            "POST /admin/session/sso/start",
            &A::ssoStart
        },
        {
            "POST /admin/session/sso/finish",
            &A::ssoFinish
        },
        {
            "POST /admin/session/renew",
            &A::renew
        },
        {
            "DELETE /admin/session",
            &A::signOut
        },
        {
            "GET /admin/session",
            &A::whoAmI
        },
        {
            "POST /admin/session/password",
            &A::changePassword
        },
        {
            "POST /admin/session/confirm",
            &A::confirm
        },
        {
            "POST /admin/session/two-factor",
            &A::beginSecondFactor
        },
        {
            "POST /admin/session/two-factor/confirm",
            &A::confirmSecondFactor
        },
        {
            "POST /admin/session/two-factor/remove",
            &A::removeSecondFactor
        },
        {
            "POST /admin/session/two-factor/recovery-codes",
            &A::freshRecoveryCodes
        },
        {
            "PUT /admin/session/operator-key",
            &A::setOwnKey
        },
        {
            "GET /admin/access-keys",
            &A::accessKeys
        },
        {
            "POST /admin/access-keys",
            &A::makeAccessKey
        },
        {
            "DELETE /admin/access-keys/*",
            &A::endAccessKey
        },
        {
            "GET /admin/session/all",
            &A::ownSessions
        },
        {
            "DELETE /admin/session/all/*",
            &A::endOwnSession
        },
        {
            "GET /admin/accounts",
            &A::listAccounts
        },
        {
            "POST /admin/accounts",
            &A::createAccount
        },
        {
            "PUT /admin/accounts/*",
            &A::changeAccount
        },
        {
            "POST /admin/accounts/*/password",
            &A::resetPassword
        },
        {
            "POST /admin/accounts/*/reset-two-factor",
            &A::resetSecondFactor
        },
        {
            "POST /admin/accounts/*/link",
            &A::linkAccount
        },
        {
            "GET /admin/accounts/*/sessions",
            &A::accountSessions
        },
        {
            "DELETE /admin/accounts/*/sessions/*",
            &A::endAccountSession
        },
        {
            "GET /admin/settings",
            &A::settings
        },
        {
            "PUT /admin/settings",
            &A::changeSettings
        },
    };

    return h;
}

void AccountsApi::refuse(const ResponderPtr& s, int status, const std::string& message, Json extra)
{
    s->sendJson(status, extra.set("message", message).set("ok", false));
}

void AccountsApi::done(const ResponderPtr& s, Json body)
{
    s->sendJson(200, body.set("ok", true), { { "Cache-Control", "no-store" } });
}

void AccountsApi::settle(const ResponderPtr& s, const std::string& why, Json body)
{
    if (why.empty())
    {
        return done(s, std::move(body));
    }

    refuse(s, 409, why);
}

std::string AccountsApi::idIn(const Request& r, std::size_t segment)
{
    const auto parts = Text::split(r.path, '/');
    return segment < parts.size() ? parts[segment] : std::string();
}

std::string AccountsApi::clientLabel(const Json& body)
{
    const std::string& c = body["client"].asString();
    return AccountRules::checkDisplayName(c).empty() ? c : std::string();
}

void AccountsApi::record(const std::string& kind, const Request& r, const std::string& subject,
                         const std::string& detail) const
{
    m_admin.record(kind, { whoIs(r).label(), r.client.address }, subject, detail);
}

// ---- who, and may they ----

bool AccountsApi::passwordAllowed(const Account& a) const
{
    return !m_admin.ssoOnly() || a.localAdmin();
}

Caller AccountsApi::personFor(const std::string& token) const
{
    const auto session = m_store.sessionByToken(token);
    const std::int64_t now = m_opt.now();

    if (!session || now >= session->expires || now >= session->lastUsed + m_opt.idleSeconds)
    {
        return {};
    }

    const bool byPassword = session->method == "password";

    if (!byPassword && session->method != "sso")
    {
        return {}; // a half-finished sign-in, which opens nothing
    }

    const auto account = m_store.byId(session->account);

    if (!account || !account->enabled || (byPassword && !passwordAllowed(*account)) || (!byPassword && !m_sso))
    {
        return {};
    }

    Caller c
    {
        Caller::Kind::Person,
        *account,
        *session,
        {}
    };

    if (session->renewBy != 0 && now >= session->renewBy)
    {
        c.kind = Caller::Kind::Lapsed;
    }

    if (byPassword)
    {
        c.owes = owedBy(*account);
    }

    return c;
}

MayApprove AccountsApi::mayApprove(const Caller& c) const
{
    const bool may = c.kind == Caller::Kind::Person || (c.kind == Caller::Kind::Program && c.key.may(KeyScope::Sign));
    if (!may || !c.owes.empty() || !Roles::covers(c.role(), Role::Admin))
    {
        return {};
    }

    const auto no = unsure(c);
    return no ? MayApprove{ false, no->message, no->extra } : MayApprove{ true, {} };
}

// A company sign-in counts when the provider said how the person signed in and that is a second factor: it is asked again by itself (renew()).
std::optional<AccountsApi::Unsure> AccountsApi::unsure(const Caller& c) const
{
    if (c.kind == Caller::Kind::Program)
    {
        return std::nullopt;
    }

    const bool company = c.session.method == "sso";

    if (company && m_sso && m_sso->config().provesSecondFactor(c.session.amr))
    {
        return std::nullopt;
    }

    if (c.account.secondFactor())
    {
        const auto at = m_confirmed.find(c.session.id);
        if (at != m_confirmed.end() && m_opt.now() - at->second < kFresh)
        {
            return std::nullopt;
        }

        return Unsure
        {
            "This needs a code from your authenticator app.",
            Json().set("confirm", true)
        };
    }

    if (company && c.account.password.empty())
    {
        return Unsure
        {
            "Your company sign-in did not confirm a second factor. Use an admin account with a password and a second factor, or make one on the server: updraftfleetd user add."
        };
    }

    return Unsure
    {
        "This needs a second factor. Set one up under My account.",
        Json().set("set_up", true)
    };
}

bool AccountsApi::sure(const ResponderPtr& s, const Caller& c) const
{
    const auto no = unsure(c);

    if (no)
    {
        refuse(s, 403, no->message, no->extra);
    }

    return !no;
}

void AccountsApi::confirmedNow(const std::string& session)
{
    const std::int64_t now = m_opt.now();
    std::erase_if(m_confirmed,
                  [now](const auto& e)
                  {
                      return now - e.second >= kFresh;
                  });
    m_confirmed[session] = now;
}

std::string AccountsApi::owedBy(const Account& a) const
{
    if (a.mustChange)
    {
        return "password";
    }

    return !a.secondFactor() && m_admin.secondFactorRequired(a.role) ? "two-factor" : "";
}

Caller AccountsApi::whoIs(const Request& r) const
{
    if (HttpServer::bearerMatches(r, m_opt.adminToken))
    {
        return m_admin.sharedTokenOn() ? Caller{ Caller::Kind::SharedToken, {}, {}, {} } : Caller{};
    }

    return safeChannel(r) ? personFor(bearer(r)) : Caller{};
}

// Accounts that sign in through the company have no keys: one would go on after the company let somebody go. They can connect a program, as then the
// company is asked again.
Caller AccountsApi::program(const Request& r) const
{
    if (bearer(r).starts_with(ClientGrantStore::kAccess))
    {
        const auto held = safeChannel(r) ? m_clients.holder(bearer(r)) : std::nullopt;

        if (!held)
        {
            return {};
        }

        Caller c;
        c.kind = Caller::Kind::Program;
        c.client = true;
        c.account = held->second;

        c.key =
        {
            held->first.id, held->first.account, held->first.name, held->first.scopes, held->first.created,
            held->first.lastUsed, held->first.expires
        };

        c.owes = held->first.method == "password" ? owedBy(c.account) : std::string();
        return c;
    }

    const auto key = safeChannel(r) && m_admin.accessKeysOn() ? m_keys.bySecret(bearer(r)) : std::nullopt;
    const std::int64_t now = m_opt.now();

    if (!key || now >= key->expires)
    {
        return {};
    }

    const auto account = m_store.byId(key->account);

    if (!account || !account->enabled || !account->issuer.empty() || account->password.empty() ||
        !passwordAllowed(*account))
    {
        return {};
    }

    if (now - key->lastUsed >= kTouchEvery)
    {
        m_keys.used(key->id, now);
    }

    Caller c;
    c.kind = Caller::Kind::Program;
    c.account = *account;
    c.key = *key;
    c.owes = owedBy(*account);
    return c;
}

bool AccountsApi::stillAllowed(Role role, const std::string& account, const std::string& session) const
{
    if (account.empty())
    {
        return m_admin.sharedTokenOn();
    }

    const auto a = m_store.byId(account);

    if (!a || !a->enabled || !Roles::covers(a->role, role))
    {
        return false;
    }

    const std::int64_t now = m_opt.now();
    for (const Session& s : m_store.sessions(account))
    {
        if (s.id != session)
        {
            continue;
        }

        // a company sign-in is confirmed again by the console's next request, so a little late is not yet gone
        const bool confirmed = s.renewBy == 0 || now < s.renewBy + kRenewalGrace;
        return now < s.expires && now < s.lastUsed + m_opt.idleSeconds && confirmed &&
               ((s.method == "password" && passwordAllowed(*a) && owedBy(*a).empty()) ||
                (s.method == "sso" && m_sso != nullptr)); // a code step opens nothing
    }

    return false;
}

bool AccountsApi::admit(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (m_unrecorded > 0 && m_opt.now() >= m_countAt)
    {
        recordUncounted();
    }

    for (const char* own :
    {
        "/admin/session", "/admin/accounts", "/admin/settings", "/admin/access-keys"
    }) // before anything reads it; commands and rules may be larger
    {
        if (r.path.starts_with(own) && r.body.size() > kMaxBody)
        {
            return refuse(s, 413, "request too large"), false;
        }
    }

    const auto match = EndpointTable::find(r.method, r.path);
    const bool open = match.endpoint && match.endpoint->access == Access::Open;

    if (c.kind == Caller::Kind::Nobody && !open && m_opt.refused)
    {
        m_opt.refused(r, false, "not signed in, or a wrong token");
    }

    if (c.kind == Caller::Kind::Nobody && !open)
    {
        return refuse(s, 401, "sign in first (or the session has ended)"), false;
    }

    if (!match.endpoint)
    {
        return match.pathKnown ? refuse(s, 405, "method not allowed") : refuse(s, 404, "not found"), false;
    }

    if (!allowed(s, r, *match.endpoint, c))
    {
        return false;
    }

    // the console's own polling says so in a header: it does not keep an unattended session alive
    const bool person = c.kind == Caller::Kind::Person && r.header("x-updraft-background").empty() &&
                        match.endpoint->access != Access::Renewal;
    if (person && m_opt.now() - c.session.lastUsed >= kTouchEvery)
    {
        m_store.touch(c.session.id, m_opt.now());
    }

    const auto own = handlers().find(std::string(match.endpoint->method) + " " + std::string(match.endpoint->pattern));

    if (own == handlers().end())
    {
        return true;
    }

    (this->*own->second)(s, r, c);
    return false;
}

// What a program may do with somebody's key: what the key is for, and never more than its owner may do now. It has no way to accounts, sign-in
// settings or keys, so one that leaked can't become a lasting way in.
std::string AccountsApi::programProblem(const Endpoint& e, const Caller& c)
{
    const auto needs = KeyScopes::of(e);
    const std::string what = c.client ? "connection" : "access key";

    if (!needs || handlers().contains(std::string(e.method) + " " + std::string(e.pattern)))
    {
        return "Only a person can do this, not an access key or a connected program.";
    }

    if (!c.owes.empty())
    {
        return "The owner of this " + what + " has to sign in and settle something first.";
    }

    if (!c.key.may(*needs))
    {
        return "This " + what + " was not made for that: it needs '" + KeyScopes::name(*needs) + "'.";
    }

    const Role role = e.access == Access::Viewer     ? Role::Viewer
                      : e.access == Access::Operator ? Role::Operator
                                                     : Role::Admin;
    return Roles::covers(c.role(), role)
               ? std::string()
               : std::string("This needs the ") + Roles::name(role) + " role; the owner of this " + what + " is " +
                     Roles::name(c.role()) + ".";
}

bool AccountsApi::programAllowed(const ResponderPtr& s, const Request& r, const Endpoint& e, const Caller& c) const
{
    const std::string why = programProblem(e, c);

    if (why.empty())
    {
        return true;
    }

    if (m_opt.refused)
    {
        m_opt.refused(r, true, why);
    }

    refuse(s, 403, why);
    return false;
}

bool AccountsApi::allowed(const ResponderPtr& s, const Request& r, const Endpoint& e, const Caller& c) const
{
    if (c.kind == Caller::Kind::Program)
    {
        return programAllowed(s, r, e, c);
    }

    if (e.access == Access::Open)
    {
        // Browsers put an Origin on what a page sends; our programs never do. Without this, any page open on the server's
        // machine could guess passwords from loopback, or at least use up its tries.
        if (r.method != "GET" && !r.header("origin").empty())
        {
            return refuse(s, 403, "Sign in with the console or updraftctl, not from a web page."), false;
        }

        if (r.method == "GET" || safeChannel(r))
        {
            return true;
        }

        return refuse(
                   s, 403,
                   "Signing in needs https (or this very machine): a password must not cross the network in the clear."),
               false;
    }

    if (e.access == Access::Renewal)
    {
        return true;
    }

    if (e.access == Access::Automatic)
    {
        return refuse(
                   s, 403,
                   "Only an access key made for that can do this. A person approves a command with a key of their own."),
               false;
    }

    if (c.kind == Caller::Kind::Lapsed)
    {
        return refuse(s, 401, "the company sign-in is due for renewal", Json().set("renew", true)), false;
    }

    if (e.access == Access::SignedIn)
    {
        return true;
    }

    const bool person = c.kind == Caller::Kind::Person;

    if (e.access >= Access::OwnAccount && e.access <= Access::OwnAccountFull && !person)
    {
        return refuse(s, 403, "The shared admin token has no account. Sign in with a user name."), false;
    }

    if (e.access == Access::OwnAccount)
    {
        return true;
    }

    if (!c.owes.empty())
    {
        return refuse(s, 403, c.owes == "password" ? "Choose a new password first." : "Set up a second factor first.",
                      Json().set("owes", c.owes)),
               false;
    }

    if (e.access == Access::OwnAccountFull)
    {
        return true;
    }

    if (e.access >= Access::Admin && !person)
    {
        return refuse(s, 403, "This needs a person's admin account, not the shared admin token."), false;
    }

    const Role needs = e.access == Access::Viewer     ? Role::Viewer
                       : e.access == Access::Operator ? Role::Operator
                                                      : Role::Admin;

    if (Roles::covers(c.role(), needs))
    {
        return e.access != Access::Approving || sure(s, c);
    }

    if (m_opt.refused)
    {
        m_opt.refused(r, true, std::string("needs the ") + Roles::name(needs) + " role");
    }

    refuse(s, 403,
           std::string("This needs the ") + Roles::name(needs) + " role; yours is " + Roles::name(c.role()) + ".",
           Json().set("needs", Roles::name(needs)));
    return false;
}

// ---- signing in ----

void AccountsApi::signInOptions(const ResponderPtr& s, const Request&, const Caller&)
{
    Json out;
    out.set("password", true).set("sso_only", m_admin.ssoOnly()).set("sso", Json());

    if (m_sso)
    {
        Json ports = Json::Array{};

        for (const int p : m_sso->config().redirectPorts)
        {
            ports.push(p);
        }

        out.set("sso", Json().set("name", m_sso->config().name).set("redirect_ports", std::move(ports)));
    }

    done(s, std::move(out));
}

void AccountsApi::signIn(const ResponderPtr& s, const Request& r, const Caller&)
{
    signInWith(*m_password, s, r);
}

void AccountsApi::ssoFinish(const ResponderPtr& s, const Request& r, const Caller&)
{
    if (!m_sso)
    {
        return refuse(s, 404, "This server has no company sign-in.");
    }

    signInWith(*m_sso, s, r);
}

void AccountsApi::ssoStart(const ResponderPtr& s, const Request& r, const Caller&)
{
    if (!m_sso)
    {
        return refuse(s, 404, "This server has no company sign-in.");
    }

    m_sso->start({ bodyOf(r), r.client.network, r.client.address, r.client.site },
                 [s](const SsoSignIn::Started& st)
                 {
                     if (st.outcome != Outcome::Ok)
                     {
                         return failed(
                             s, { .outcome = st.outcome, .message = st.message, .wait = std::chrono::seconds(15) });
                     }

                     done(s, Json().set("url", st.url).set("state", st.state));
                 });
}

void AccountsApi::signInWith(SignInMethod& method, const ResponderPtr& s, const Request& r)
{
    method.verify({ bodyOf(r), r.client.network, r.client.address, r.client.site },
                  [this, &method, s, r](const SignInMethod::Result& result)
                  {
                      answered(method, result, s, r);
                  });
}

void AccountsApi::failed(const ResponderPtr& s, const SignInMethod::Result& result)
{
    Json body;
    body.set("ok", false).set("message", result.message);
    updraft::http::Headers headers;

    if (result.outcome == Outcome::TooMany)
    {
        headers.emplace_back("Retry-After", std::to_string(std::max<std::int64_t>(1, result.wait.count())));
    }

    const int status = result.outcome == Outcome::BadRequest ? 400
                       : result.outcome == Outcome::TooMany  ? 429
                       : result.outcome == Outcome::Refused  ? 401
                                                             : 503;
    s->sendJson(status, body, headers);
}

// The part every method shares: the record, the second factor, the session.
void AccountsApi::answered(SignInMethod& method, const SignInMethod::Result& result, const ResponderPtr& s,
                           const Request& r)
{
    const auto account = result.outcome == Outcome::Ok ? m_store.byId(result.account) : std::nullopt;

    if (!account || !account->enabled)
    {
        const bool turnedAway = result.outcome == Outcome::TooMany || result.outcome == Outcome::Busy;
        if (result.outcome != Outcome::BadRequest)
        {
            refusedTry("", result.subject, std::string(method.name()) + ": " + result.detail, r, turnedAway);
        }

        return failed(s, account ? SignInMethod::Result{ .message = "The user name or password is wrong." } : result);
    }

    if (!result.ownSecondFactor && !passwordAllowed(*account))
    {
        refusedTry("", account->name, "password: company sign-in only", r);
        return refuse(s, 403, "This server accepts company sign-in only.");
    }

    if (!result.ownSecondFactor && account->secondFactor())
    {
        return challenge(*account, result, s, r);
    }

    openSession(*account, method.name(), result, clientLabel(bodyOf(r)), s, r);
}

void AccountsApi::refusedTry(const std::string& actor, const std::string& subject, const std::string& detail,
                             const Request& r, bool countOnly)
{
    const std::string site = "log " + (r.client.site.empty() ? r.client.network : r.client.site);
    if (!countOnly && m_logLimits.take(site, kLogSite) && m_logLimits.take("log all", kLogAll))
    {
        return m_admin.record("sign-in-failed", { actor, r.client.address }, subject, detail);
    }

    if (m_unrecorded++ == 0)
    {
        m_countAt = m_opt.now() + kCountEvery;
    }
}

void AccountsApi::recordUncounted()
{
    m_admin.record("sign-in-failed", { "", "" }, {},
                   std::to_string(m_unrecorded) + " more refused tries, not listed one by one");
    m_unrecorded = 0;
}

void AccountsApi::dropOldestChallenge(const std::string& account)
{
    auto oldest = m_challenges.end();

    for (auto it = m_challenges.begin(); it != m_challenges.end(); ++it)
    {
        if (it->second.account == account && (oldest == m_challenges.end() || it->second.order < oldest->second.order))
        {
            oldest = it;
        }
    }

    if (oldest == m_challenges.end())
    {
        return;
    }

    m_store.endSession(account, oldest->second.row);
    m_challenges.erase(oldest);
}

// The password was right; a code is still owed. The step also has a row among the account's sessions, under a method that
// opens nothing: whatever ends those (a new password, another role, disabling, the local command) ends it too.
void AccountsApi::challenge(const Account& a, const SignInMethod::Result& result, const ResponderPtr& s,
                            const Request& r)
{
    const std::int64_t now = m_opt.now();
    std::erase_if(m_challenges,
                  [now](const auto& c)
                  {
                      return c.second.until <= now;
                  });
    std::map<std::string, std::size_t> each;

    for (const auto& [key, c] : m_challenges)
    {
        ++each[c.account];
    }

    if (each[a.id] >= kChallengesEach)
    {
        dropOldestChallenge(a.id);
        refusedTry("", a.name,
                   "password: more than " + std::to_string(kChallengesEach) +
                       " sign-ins waiting for a code, the oldest was dropped",
                   r);
    }
    else if (m_challenges.size() >= kMaxChallenges)
    { // whoever holds the most gives way
        dropOldestChallenge(std::max_element(each.begin(), each.end(),
                                             [](const auto& x, const auto& y)
                                             {
                                                 return x.second < y.second;
                                             })
                                ->first);
    }

    m_store.dropExpired(now, now - m_opt.idleSeconds);
    const std::string token = AccountStore::newToken();
    const std::string row = m_store.addSession(
    {
        .account = a.id, .method = "code", .address = r.client.address, .created = now, .lastUsed = now,
        .expires = now + kChallengeLife
    },
                                               token);

    if (row.empty())
    {
        return refuse(s, 503, "The sign-in could not be stored. Try again.");
    }

    m_challenges[AccountStore::hashOf(token)] =
    {
        a.id, result.device, r.client.network, clientLabel(bodyOf(r)), row, ++m_challengesMade, now + kChallengeLife, 0
    };

    done(s, Json().set("code_required", true).set("challenge", token));
}

std::string AccountsApi::useCode(const Account& a, const std::string& typed, const std::string& device,
                                 const Request& r, bool recoveryToo, std::string* detail)
{
    const auto ticket = m_guard.code({ a.id, r.client.network, device });

    if (!ticket.allowed)
    {
        *detail = "too many codes";
        return "Too many wrong codes. Wait " + std::to_string(ticket.wait.count() / 60 + 1) + " min and try again.";
    }

    std::string digits;

    for (const char c : typed.substr(0, 64))
    {
        if (c != ' ' && c != '-')
        {
            digits += c;
        }
    }

    const auto step = digits.size() == Totp::kDigits
                          ? Totp::match(a.totpSecret, digits, m_opt.now(), m_store.lastStep(a.id))
                          : std::nullopt;
    bool ok = step && m_store.useStep(a.id, *step);
    *detail = "authenticator code";

    if (!ok && recoveryToo)
    {
        const std::string plain = AccountAdmin::plainRecoveryCode(typed);
        ok = !plain.empty() && m_store.useRecoveryCode(a.id, plain);

        if (ok)
        {
            *detail = "recovery code";
        }
    }

    if (!ok)
    {
        *detail = "wrong code";
        return "That code is wrong, or was used already.";
    }

    m_guard.succeeded(ticket);
    return {};
}

void AccountsApi::signInCode(const ResponderPtr& s, const Request& r, const Caller&)
{
    const Json body = bodyOf(r);
    const auto it = m_challenges.find(AccountStore::hashOf(body["challenge"].asString()));
    const auto row = it != m_challenges.end() ? m_store.sessionByToken(body["challenge"].asString()) : std::nullopt;
    const auto account = row && row->id == it->second.row && it->second.until > m_opt.now()
                             ? m_store.byId(it->second.account)
                             : std::nullopt;

    if (!account && it != m_challenges.end())
    {
        m_challenges.erase(it);
    }

    if (!account || !account->enabled || !account->secondFactor())
    {
        return refuse(s, 401, "This sign-in has run out. Start again.", Json().set("restart", true));
    }

    std::string detail;

    const std::string why = useCode(*account, body["code"].asString(), it->second.device, r, true, &detail);
    if (!why.empty())
    {
        refusedTry("", account->name, "password: " + detail, r);
        const bool last = ++it->second.tries >= 5;

        if (last)
        {
            m_store.endSession(account->id, it->second.row);
        }

        if (last)
        {
            m_challenges.erase(it);
        }

        return refuse(s, detail == "too many codes" ? 429 : 401, why, Json().set("restart", last));
    }

    const Challenge c = it->second;
    m_store.endSession(account->id, c.row);
    m_challenges.erase(it);
    openSession(*account, "password",
                { .account = account->id, .detail = detail, .device = c.device, .confirmed = true }, c.client, s, r);
}

void AccountsApi::openSession(const Account& a, const std::string& method, const SignInMethod::Result& result,
                              const std::string& client, const ResponderPtr& s, const Request& r, Json extra)
{
    const std::int64_t now = m_opt.now(), span = m_sso ? m_sso->config().sessionMinutes * 60 : 0;
    m_store.dropExpired(now, now - m_opt.idleSeconds);
    const std::string token = AccountStore::newToken();

    Session n
    {
        .account = a.id,
        .method = method,
        .address = r.client.address,
        .client = client,
        .amr = result.amr,
        .created = now,
        .lastUsed = now,
        .expires = now + m_opt.absoluteSeconds
    };

    // Without a refresh token the provider cannot be asked again, so the session is simply short.
    if (method == "sso" && result.refresh.empty())
    {
        n.expires = now + span;
    }

    if (method == "sso" && !result.refresh.empty())
    {
        n.renewBy = now + span;
        n.refresh = updraft::base::Crypto::toBase64(
            Secret::seal(result.refresh, Secret::deriveKey(token, kRefreshPurpose), a.id));
    }

    if (m_store.addSession(n, token).empty())
    {
        return refuse(s, 503, "The session could not be stored. Try again.");
    }

    if (result.confirmed)
    {
        confirmedNow(personFor(token).session.id);
    }

    m_store.signedIn(a.id, now);
    m_admin.record("sign-in", { a.name, r.client.address }, a.name,
                   method + (result.detail.empty() ? "" : ", " + result.detail) +
                       (result.amr.empty() ? "" : " (" + result.amr + ")"));
    Json out = describe(personFor(token));
    out.set("token", token);

    if (method == "password" && result.device.empty())
    {
        out.set("device", m_store.addDevice(a.id, now));
    }

    for (const auto& [k, v] : extra.object())
    {
        out.set(k, v);
    }

    done(s, std::move(out));
}

void AccountsApi::replaceSession(const Caller& before, const std::string& detail, const ResponderPtr& s,
                                 const Request& r)
{
    const Account a = *m_store.byId(before.account.id);

    if (before.session.method == "password")
    {
        return openSession(a, "password", { .detail = detail, .device = "kept" }, before.session.client, s, r);
    }

    // A company session stays one: the provider goes on being asked, with the refresh token sealed under the new token.
    const std::string token = AccountStore::newToken();
    Session n = before.session;
    n.lastUsed = m_opt.now();

    if (!n.refresh.empty())
    {
        const auto sealed = updraft::base::Crypto::fromBase64Up(n.refresh, 32 * 1024);
        const auto refresh =
            sealed ? Secret::open(*sealed, Secret::deriveKey(bearer(r), kRefreshPurpose), a.id) : std::nullopt;

        if (!refresh)
        {
            return refuse(s, 401, "Done. Sign in again.");
        }

        n.refresh =
            updraft::base::Crypto::toBase64(Secret::seal(*refresh, Secret::deriveKey(token, kRefreshPurpose), a.id));
    }

    if (m_store.addSession(n, token).empty())
    {
        return refuse(s, 503, "Done, but the session could not be stored. Sign in again.");
    }

    Json out = describe(personFor(token));
    done(s, out.set("token", token));
}

Json AccountsApi::describe(const Caller& c) const
{
    Json o;

    if (c.kind == Caller::Kind::SharedToken)
    {
        return o.set("shared", true)
            .set("user", "")
            .set("display_name", "Shared admin token")
            .set("role", "admin")
            .set("owes", "");
    }

    const Account& a = c.account;
    const std::int64_t now = m_opt.now();
    o.set("shared", false)
        .set("user", a.name)
        .set("display_name", a.displayName)
        .set("role", Roles::name(a.role))
        .set("owes", c.owes)
        .set("method", c.session.method)
        .set("two_factor", a.secondFactor())
        .set("recovery_codes_left", m_store.recoveryCodesLeft(a.id))
        .set("has_password", !a.password.empty())
        .set("operator_key", a.operatorKey)
        .set("expires", iso(c.session.expires))
        .set("session", c.session.id);

    if (c.session.renewBy)
    {
        o.set("renew_in", std::max<std::int64_t>(0, c.session.renewBy - now));
    }

    if (!c.session.amr.empty())
    {
        o.set("amr", c.session.amr);
    }

    return o;
}

void AccountsApi::whoAmI(const ResponderPtr& s, const Request&, const Caller& c)
{
    done(s, describe(c));
}

void AccountsApi::signOut(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (c.kind == Caller::Kind::SharedToken)
    {
        return refuse(s, 403, "The shared admin token has no session to end.");
    }

    closeSession(bearer(r), r.client.network);
    m_admin.record("sign-out", by(r, c), c.account.name, c.session.method);
    Json out;

    const std::string url = c.session.method == "sso" && m_sso ? m_sso->signOutUrl() : std::string();
    if (!url.empty())
    {
        out.set("sign_out_url", url);
    }

    done(s, std::move(out));
}

std::string AccountsApi::providerToken(const Session& session, const std::string& token)
{
    const auto sealed = updraft::base::Crypto::fromBase64Up(session.refresh, 32 * 1024);
    return sealed ? Secret::open(*sealed, Secret::deriveKey(token, kRefreshPurpose), session.account)
                        .value_or(std::string())
                  : std::string();
}

void AccountsApi::closeSession(const std::string& token, const std::string& network)
{
    const auto session = m_store.sessionByToken(token);

    if (!session)
    {
        return;
    }

    m_store.endSession(session->account, session->id);

    const std::string refresh = session->method == "sso" && m_sso ? providerToken(*session, token) : std::string();
    if (!refresh.empty())
    {
        m_sso->revoke(refresh, network);
    }
}

// ---- connecting a program ----

void AccountsApi::startCompany(const Request& r, const std::string& challenge,
                               std::function<void(SsoSignIn::Started)> done)
{
    m_sso->start(
    {
        Json().set("challenge", challenge).set("redirect_uri", m_sso->config().pageRedirect()), r.client.network,
        r.client.address, r.client.site
    },
                 std::move(done), SsoSignIn::Way::Page);
}

std::string AccountsApi::connectProblem(const std::string& token) const
{
    const Caller c = personFor(token);

    if (c.kind != Caller::Kind::Person || !c.owes.empty())
    {
        return "This sign-in is over. Start again in the program.";
    }

    if (!m_admin.accessKeysOn())
    {
        return "An admin has turned off access for programs.";
    }

    if (c.session.method == "password" && !c.account.issuer.empty())
    {
        return "This account signs in through the company. Start again in the program, and use that.";
    }

    return {};
}

ClientGrants::Allowed AccountsApi::connect(const std::string& token, const ClientGrants::Asked& asked,
                                           const std::string& address)
{
    if (std::string why = connectProblem(token); !why.empty())
    {
        return { {}, std::move(why) };
    }

    const Caller c = personFor(token);

    if (asked.scopes.contains(KeyScope::Sign))
    {
        if (const auto no = unsure(c))
        {
            return
            {
                {},
                no->extra["confirm"].asBool() ? "Signing in took too long. Start again in the program."
                                              : no->message
            };
        }
    }

    const auto allowed =
        m_clients.allow(c.account, c.session,
                        c.session.method == "sso" ? providerToken(c.session, token) : std::string(), asked, address);

    if (!allowed.code.empty())
    {
        m_store.endSession(c.account.id, c.session.id);
    }

    return allowed;
}

// The provider is asked with the refresh token, which only the session's own token opens: a copy of the database cannot.
void AccountsApi::renew(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (c.kind == Caller::Kind::SharedToken || c.session.renewBy == 0)
    {
        return done(s, describe(c));
    }

    const std::int64_t now = m_opt.now(), span = m_sso->config().sessionMinutes * 60;

    if (c.session.renewBy - now > span / 2)
    {
        return done(s, describe(c)); // fresh enough: the provider is not bothered
    }

    const std::string key = Secret::deriveKey(bearer(r), kRefreshPurpose), id = c.session.id;
    const auto sealed = updraft::base::Crypto::fromBase64Up(c.session.refresh, 32 * 1024);
    const auto refresh = sealed ? Secret::open(*sealed, key, c.account.id) : std::nullopt;

    if (!refresh)
    {
        return refuse(s, 401, "sign in again");
    }

    if (!m_renewing.insert(id).second)
    {
        return refuse(s, 503,
                      "This session is being renewed already."); // a provider may accept each refresh token once
    }

    m_sso->renew(c.session, c.account, *refresh,
                 [this, s, r, c, id, key, old = *refresh, span](const SignInMethod::Result& result)
                 {
                     m_renewing.erase(id);

                     if (result.outcome == Outcome::Refused)
                     {
                         m_store.endSession(c.account.id, id);
                         m_admin.record("session-ended", { "company sign-in", r.client.address }, c.account.name,
                                        result.detail);
                     }

                     const std::string keep = updraft::base::Crypto::toBase64(
                         Secret::seal(result.refresh.empty() ? old : result.refresh, key, c.account.id));

                     // The provider may have replaced the token before something else failed: kept for the next try, and the session's time stays as it was.
                     if (result.outcome == Outcome::Unavailable && !result.refresh.empty())
                     {
                         m_store.renewed(id, c.session.renewBy, keep, c.session.amr);
                     }

                     if (result.outcome != Outcome::Ok)
                     {
                         return failed(s, result);
                     }

                     if (!m_store.renewed(id, m_opt.now() + span, keep, result.amr))
                     {
                         return refuse(s, 401, "sign in first (or the session has ended)");
                     }

                     done(s, describe(personFor(bearer(r))));
                 });
}

// ---- one's own account ----

void AccountsApi::withPassword(const ResponderPtr& s, const Request& r, const Caller& c, const char* field,
                               std::function<void(const Json&, const Account&)> then)
{
    const Json body = bodyOf(r);

    if (c.account.password.empty())
    {
        return refuse(s, 409, "This account signs in through the company and has no password here.");
    }

    m_password->recheck(
        c.account, body[field].asString(), r.client.network,
        [this, s, r, body, session = c.session.id, then = std::move(then)](const SignInMethod::Result& result)
        {
            if (result.outcome == Outcome::Refused)
            {
                refusedTry(result.subject, result.subject, "password asked again: " + result.detail, r);
                return refuse(s, 403, "The current password is wrong."); // not 401: the session itself is fine
            }

            const auto a = result.outcome == Outcome::Ok ? m_store.byId(result.account) : std::nullopt;

            if (!a)
            {
                return failed(s, result);
            }

            const Caller now = whoIs(r);
            if (now.kind != Caller::Kind::Person || now.session.id != session)
            {
                return refuse(s, 401, "sign in first (or the session has ended)");
            }

            then(body, *a);
        });
}

void AccountsApi::confirm(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (!c.account.secondFactor())
    {
        return refuse(s, 409, "There is no second factor to confirm. Set one up under My account.",
                      Json().set("set_up", true));
    }

    std::string detail;

    if (const std::string why =
            useCode(c.account, bodyOf(r)["code"].asString(), "session " + c.session.id, r, true, &detail);
        !why.empty())
    {
        refusedTry(c.account.name, c.account.name, "code asked again: " + detail, r);

        if (++m_wrong[c.session.id] < kWrongCodes)
        {
            return refuse(s, 400, why);
        }

        m_wrong.erase(c.session.id);
        m_store.endSession(c.account.id, c.session.id);
        m_admin.record("session-ended", by(r, c), c.account.name, "too many wrong codes");
        return refuse(s, 401, "Too many wrong codes. Sign in again.");
    }

    m_wrong.erase(c.session.id);
    confirmedNow(c.session.id);
    m_admin.record("confirmed", by(r, c), c.account.name, detail);
    done(s);
}

// ---- access keys for programs ----

void AccountsApi::accessKeys(const ResponderPtr& s, const Request&, const Caller& c)
{
    const bool admin = Roles::covers(c.role(), Role::Admin);
    Json list = Json::Array{};

    for (const AccessKey& k : m_keys.of(admin ? std::string() : c.account.id))
    {
        const auto owner = m_store.byId(k.account);
        Json scopes = Json::Array{};

        for (const KeyScope scope : k.scopes)
        {
            scopes.push(KeyScopes::name(scope));
        }

        list.push(Json()
                      .set("id", k.id)
                      .set("name", k.name)
                      .set("client", "")
                      .set("user", owner ? owner->name : std::string())
                      .set("mine", k.account == c.account.id)
                      .set("scopes", std::move(scopes))
                      .set("created", iso(k.created))
                      .set("last_used", iso(k.lastUsed))
                      .set("expires", iso(k.expires))
                      .set("ended", m_opt.now() >= k.expires));
    }

    for (const ClientGrant& g : m_clients.store().of(admin ? std::string() : c.account.id))
    {
        list.push(clientJson(g, c));
    }

    done(s, Json()
                .set("keys", std::move(list))
                .set("on", m_admin.accessKeysOn())
                .set("mcp", m_opt.mcp)
                .set("sign_in_at", m_opt.signInAt));
}

// A connected program, beside the keys: "client" is its id, the address of its description.
Json AccountsApi::clientJson(const ClientGrant& g, const Caller& c) const
{
    const auto owner = m_store.byId(g.account);
    Json scopes = Json::Array{};

    for (const KeyScope scope : g.scopes)
    {
        scopes.push(KeyScopes::name(scope));
    }

    return Json()
        .set("id", g.id)
        .set("name", g.name)
        .set("client", g.client)
        .set("back_to", g.backTo)
        .set("user", owner ? owner->name : std::string())
        .set("mine", g.account == c.account.id)
        .set("scopes", std::move(scopes))
        .set("created", iso(g.created))
        .set("last_used", iso(g.lastUsed))
        .set("expires", iso(std::min(g.expires, g.lastUsed + ClientGrant::kIdle)))
        .set("ended", g.over(m_opt.now()));
}

bool AccountsApi::endClient(const std::string& id, const Request& r, const Caller& c)
{
    const auto g = m_clients.store().byId(id);

    if (!g || (g->account != c.account.id && !Roles::covers(c.role(), Role::Admin)) || !m_clients.store().remove(id))
    {
        return false;
    }

    const auto owner = m_store.byId(g->account);
    m_admin.record("client-ended", by(r, c), owner ? owner->name : std::string(), g->name);
    return true;
}

std::string AccountsApi::keyProblem(const Json& body, const Account& a, AccessKey* k) const
{
    k->name = Text::trimmedUnicode(body["name"].asString());

    if (const std::string why = AccountRules::checkKeyName(k->name); !why.empty())
    {
        return why;
    }

    if (!a.issuer.empty())
    {
        return "Accounts that sign in through the company can't have access keys.";
    }

    const auto days = body["days"].integer();

    if (!days || *days < 1 || *days > AccessKey::kLongest / (24 * 3600))
    {
        return "An access key lasts 1 to 366 days.";
    }

    for (const Json& one : body["scopes"].array())
    {
        const auto scope = KeyScopes::parse(one.asString());

        if (!scope)
        {
            return "scopes are read, private, change, approve and run";
        }

        if (!Roles::covers(a.role, KeyScopes::least(*scope)))
        {
            return std::string("Your role can't hand on '") + KeyScopes::name(*scope) + "'.";
        }

        k->scopes.insert(*scope);
    }

    if (!k->may(KeyScope::Read))
    {
        return "An access key can at least read.";
    }

    const auto mine = m_keys.of(a.id);

    if (mine.size() >= AccessKey::kMaxEach)
    {
        return "You have too many access keys. End one first.";
    }

    if (std::any_of(mine.begin(), mine.end(),
                    [&](const AccessKey& o)
                    {
                        return o.name == k->name;
                    }))
    {
        return "You have an access key with that name.";
    }

    k->account = a.id;
    k->created = m_opt.now();
    k->expires = k->created + *days * 24 * 3600;
    return {};
}

void AccountsApi::makeAccessKey(const ResponderPtr& s, const Request& r, const Caller& c)
{
    AccessKey asked;

    if (const std::string why = keyProblem(bodyOf(r), c.account, &asked); !why.empty())
    {
        return refuse(s, 400, why); // before the password is used up
    }

    if ((asked.may(KeyScope::Sign) || asked.may(KeyScope::Run)) && !sure(s, c))
    {
        return;
    }

    withPassword(s, r, c, "password",
                 [this, s, r, c](const Json& body, const Account& a)
                 {
                     AccessKey k;

                     if (const std::string why = keyProblem(body, a, &k); !why.empty())
                     {
                         return refuse(s, 400, why);
                     }

                     const std::string secret = AccessKey::newSecret(), id = m_keys.add(k, secret);

                     if (id.empty())
                     {
                         return refuse(s, 503, "The access key could not be stored. Try again.");
                     }

                     m_admin.record("access-key-made", by(r, c), a.name,
                                    k.name + ": " + AccessKey::scopesText(k.scopes) + ", until " + iso(k.expires));
                     done(s, Json().set("id", id).set("key", secret).set("expires", iso(k.expires)));
                 });
}

void AccountsApi::endAccessKey(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (endClient(idIn(r, 3), r, c))
    {
        return done(s);
    }

    const auto k = m_keys.byId(idIn(r, 3));

    if (!k || (k->account != c.account.id && !Roles::covers(c.role(), Role::Admin)))
    {
        return refuse(s, 404, "There is no such access key.");
    }

    if (!m_keys.remove(k->id))
    {
        return refuse(s, 503, "The access key could not be removed. Try again.");
    }

    const auto owner = m_store.byId(k->account);
    m_admin.record("access-key-ended", by(r, c), owner ? owner->name : std::string(), k->name);
    done(s);
}

void AccountsApi::changePassword(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const Json body = bodyOf(r);
    const std::string fresh = AccountRules::normalPassword(body["new"].asString());

    if (const std::string why = AccountRules::checkPassword(fresh, c.account.name); !why.empty())
    {
        return refuse(s, 400, why);
    }

    if (body["new"].asString() == body["current"].asString())
    {
        return refuse(s, 400, "the new password is the old one");
    }

    withPassword(s, r, c, "current",
                 [this, s, r, c, fresh](const Json&, const Account& a)
                 {
                     const bool taken = m_password->hash(
                         c.account.id, fresh,
                         [this, s, r, c, id = a.id](const std::string& hash)
                         {
                             const Caller now = whoIs(r); // as it is by now: a renewal may have changed it

                             if (now.kind != Caller::Kind::Person || now.session.id != c.session.id)
                             {
                                 return refuse(s, 401, "sign in first (or the session has ended)");
                             }

                             if (m_renewing.contains(now.session.id))
                             {
                                 return refuse(s, 503, "Your company sign-in is being renewed. Try again in a moment.");
                             }

                             if (const std::string why = m_admin.setPassword(id, hash, false, by(r, c)); !why.empty())
                             {
                                 return refuse(s, 409, why);
                             }

                             replaceSession(now, "after a password change", s, r);
                         });
                     if (!taken)
                     {
                         refuse(s, 503, "The server is busy. Try again in a moment.");
                     }
                 });
}

void AccountsApi::beginSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c)
{
    withPassword(s, r, c, "password",
                 [this, s](const Json&, const Account& a)
                 {
                     const std::string secret = Totp::newSecret();

                     if (const std::string why = m_admin.startSecondFactor(a.id, secret); !why.empty())
                     {
                         return refuse(s, 409, why);
                     }

                     done(s, Json()
                                 .set("secret", updraft::base::Base32::encode(secret))
                                 .set("uri", Totp::uri(secret, "Updraft Fleet", a.name)));
                 });
}

void AccountsApi::confirmSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (c.account.totpSecret.empty() || c.account.totpConfirmed)
    {
        return refuse(s, 409, "Start setting up the second factor first.");
    }

    std::string detail;
    if (const std::string why = useCode(c.account, bodyOf(r)["code"].asString(), {}, r, false, &detail); !why.empty())
    {
        return refuse(s, 400, why);
    }

    const auto codes = AccountAdmin::freshRecoveryCodes();

    if (const std::string why = m_admin.confirmSecondFactor(c.account.id, codes, c.session.id, by(r, c)); !why.empty())
    {
        return refuse(s, 409, why);
    }

    confirmedNow(c.session.id);
    Json list = Json::Array{};

    for (const std::string& code : codes)
    {
        list.push(code);
    }

    done(s, Json().set("recovery_codes", std::move(list)));
}

void AccountsApi::removeSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (m_admin.secondFactorRequired(c.account.role))
    {
        return refuse(s, 409, "The owner requires a second factor for your role.");
    }

    withPassword(s, r, c, "password",
                 [this, s, r, c](const Json& body, const Account& a)
                 {
                     std::string detail;
                     const Caller now = whoIs(r);

                     if (!a.secondFactor())
                     {
                         return refuse(s, 409, "There is no second factor to turn off.");
                     }

                     if (m_renewing.contains(now.session.id))
                     {
                         return refuse(s, 503, "Your company sign-in is being renewed. Try again in a moment.");
                     }

                     if (const std::string why = useCode(a, body["code"].asString(), {}, r, true, &detail);
                         !why.empty())
                     {
                         return refuse(s, 400, why);
                     }

                     if (const std::string why = m_admin.clearSecondFactor(a.id, by(r, c)); !why.empty())
                     {
                         return refuse(s, 409, why);
                     }

                     replaceSession(now, "after turning the second factor off", s, r);
                 });
}

void AccountsApi::freshRecoveryCodes(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (c.account.secondFactor() && !sure(s, c))
    {
        return; // or the password alone would make a second factor
    }

    withPassword(s, r, c, "password",
                 [this, s, r, c](const Json&, const Account& a)
                 {
                     const auto codes = AccountAdmin::freshRecoveryCodes();

                     if (const std::string why = m_admin.newRecoveryCodes(a.id, codes, by(r, c)); !why.empty())
                     {
                         return refuse(s, 409, why);
                     }

                     Json list = Json::Array{};

                     for (const std::string& code : codes)
                     {
                         list.push(code);
                     }

                     done(s, Json().set("recovery_codes", std::move(list)));
                 });
}

void AccountsApi::setOwnKey(const ResponderPtr& s, const Request& r, const Caller& c)
{
    settle(s, m_admin.setOperatorKey(c.account.id, bodyOf(r)["operator_key"].asString(), by(r, c)));
}

Json AccountsApi::sessionsJson(const std::string& account, const std::string& current) const
{
    Json list = Json::Array{};

    const std::int64_t now = m_opt.now();
    for (const Session& x : m_store.sessions(account))
    {
        if (x.method == "code" || now >= x.expires || now >= x.lastUsed + m_opt.idleSeconds)
        {
            continue;
        }

        list.push(Json()
                      .set("id", x.id)
                      .set("method", x.method)
                      .set("address", x.address)
                      .set("client", x.client)
                      .set("amr", x.amr)
                      .set("created", iso(x.created))
                      .set("last_used", iso(x.lastUsed))
                      .set("expires", iso(x.expires))
                      .set("current", x.id == current));
    }

    return Json().set("sessions", std::move(list));
}

void AccountsApi::ownSessions(const ResponderPtr& s, const Request&, const Caller& c)
{
    done(s, sessionsJson(c.account.id, c.session.id));
}

void AccountsApi::endOwnSession(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (!m_store.endSession(c.account.id, idIn(r, 4)))
    {
        return refuse(s, 404, "There is no such session.");
    }

    m_admin.record("session-ended", by(r, c), c.account.name, "revoked");
    done(s);
}

// ---- accounts and settings, for admins ----

Json AccountsApi::accountJson(const Account& a)
{
    Json o;
    return o.set("id", a.id)
        .set("user", a.name)
        .set("display_name", a.displayName)
        .set("role", Roles::name(a.role))
        .set("role_pinned", a.rolePinned)
        .set("enabled", a.enabled)
        .set("two_factor", a.secondFactor())
        .set("has_password", !a.password.empty())
        .set("must_change", a.mustChange)
        .set("issuer", a.issuer)
        .set("subject", a.subject)
        .set("operator_key", a.operatorKey)
        .set("created", iso(a.created))
        .set("last_sign_in", iso(a.lastSignIn));
}

void AccountsApi::listAccounts(const ResponderPtr& s, const Request&, const Caller&)
{
    Json list = Json::Array{};

    for (const Account& a : m_store.all())
    {
        list.push(accountJson(a));
    }

    done(s, Json().set("accounts", std::move(list)));
}

// The admin chooses a first password and hands it over; it must be changed at the first sign-in.
void AccountsApi::createAccount(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const Json body = bodyOf(r);
    const auto role = Roles::parse(body["role"].asString());
    const std::string user = AccountRules::userName(body["user"].asString()),
                      password = AccountRules::normalPassword(body["password"].asString());

    if (!role)
    {
        return refuse(s, 400, "role must be viewer, operator or admin");
    }

    if (user.empty())
    {
        return refuse(
            s, 400, "a user name is 1 to 64 of the letters a-z, digits and . _ - @ +, starting with a letter or digit");
    }

    if (const std::string why = AccountRules::checkPassword(password, user); !why.empty())
    {
        return refuse(s, 400, why);
    }

    if (*role == Role::Admin && !sure(s, c))
    {
        return;
    }

    const bool taken =
        m_password->hash(c.account.id, password,
                         [this, s, r, c, body, user, role](const std::string& hash)
                         {
                             std::string id;

                             if (hash.empty())
                             {
                                 return refuse(s, 503, "The password could not be stored. Try again.");
                             }

                             if (!stillAdmin(r))
                             {
                                 return refuse(s, 401, "sign in first (or the session has ended)");
                             }

                             const std::string why = m_admin.create(
                                 { user, body["display_name"].asString(), hash, *role, true }, by(r, c), &id);
                             settle(s, why, Json().set("id", id));
                         });
    if (!taken)
    {
        refuse(s, 503, "The server is busy. Try again in a moment.");
    }
}

bool AccountsApi::stillAdmin(const Request& r) const
{
    const Caller c = whoIs(r);
    return c.kind == Caller::Kind::Person && c.owes.empty() && c.role() == Role::Admin;
}

// One change per request, so each is done or not: {"role"} or {"enabled"} or {"display_name"} or {"operator_key"} or {"unlink": true}
void AccountsApi::changeAccount(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const Json body = bodyOf(r);
    const std::string id = idIn(r, 3);
    const auto target = m_store.byId(id);

    if (!target)
    {
        return refuse(s, 404, "There is no such account.");
    }

    if (body.size() != 1)
    {
        return refuse(s, 400, "send one change at a time");
    }

    const auto role = Roles::parse(body["role"].asString());

    // Demoting counts, too: the password of who is no admin now can be set without a code, and it stays when the role comes back. Disabling is free.
    const bool wasAdmin = target->role == Role::Admin;
    if ((role == Role::Admin || (role && wasAdmin) || (body["enabled"].asBool() && wasAdmin)) && !sure(s, c))
    {
        return;
    }

    if (role)
    {
        return settle(s, m_admin.setRole(id, *role, by(r, c)));
    }

    if (body["enabled"].isBool())
    {
        return settle(s, m_admin.setEnabled(id, body["enabled"].asBool(), by(r, c)));
    }

    if (body["display_name"].isString())
    {
        return settle(s, m_admin.setDisplayName(id, body["display_name"].asString(), by(r, c)));
    }

    if (body["operator_key"].isString())
    {
        return settle(s, m_admin.setOperatorKey(id, body["operator_key"].asString(), by(r, c)));
    }

    if (body["unlink"].asBool())
    {
        return settle(s, m_admin.unlink(id, by(r, c)));
    }

    refuse(s, 400, "expected role, enabled, display_name, operator_key or unlink");
}

void AccountsApi::resetPassword(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const std::string id = idIn(r, 3), password = AccountRules::normalPassword(bodyOf(r)["password"].asString());
    const auto a = m_store.byId(id);

    if (!a)
    {
        return refuse(s, 404, "There is no such account.");
    }

    if (id == c.account.id)
    {
        return refuse(s, 409, "Change your own password under My account, with the current one.");
    }

    if (a->role == Role::Admin && !sure(s, c))
    {
        return; // whoever has it could sign as them
    }

    if (const std::string why = AccountRules::checkPassword(password, a->name); !why.empty())
    {
        return refuse(s, 400, why);
    }

    const bool taken = m_password->hash(c.account.id, password,
                                        [this, s, r, c, id](const std::string& hash)
                                        {
                                            if (!stillAdmin(r))
                                            {
                                                return refuse(s, 401, "sign in first (or the session has ended)");
                                            }

                                            settle(s, m_admin.setPassword(id, hash, true, by(r, c)));
                                        });
    if (!taken)
    {
        refuse(s, 503, "The server is busy. Try again in a moment.");
    }
}

void AccountsApi::resetSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const std::string id = idIn(r, 3);

    if (id == c.account.id)
    {
        return refuse(s, 409, "Turn your own second factor off under My account, with a code.");
    }

    if (const auto a = m_store.byId(id); a && a->role == Role::Admin && !sure(s, c))
    {
        return;
    }

    settle(s, m_admin.clearSecondFactor(id, by(r, c)));
}

void AccountsApi::linkAccount(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const std::string from = bodyOf(r)["from"].asString();

    for (const std::string& id : { idIn(r, 3), from })
    {
        if (const auto a = m_store.byId(id); a && a->role == Role::Admin && !sure(s, c))
        {
            return;
        }
    }

    settle(s, m_admin.link(idIn(r, 3), from, by(r, c)));
}

void AccountsApi::accountSessions(const ResponderPtr& s, const Request& r, const Caller& c)
{
    done(s, sessionsJson(idIn(r, 3), c.session.id));
}

void AccountsApi::endAccountSession(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const auto a = m_store.byId(idIn(r, 3));

    if (!a || !m_store.endSession(a->id, idIn(r, 5)))
    {
        return refuse(s, 404, "There is no such session.");
    }

    m_admin.record("session-ended", by(r, c), a->name, "revoked");
    done(s);
}

void AccountsApi::settings(const ResponderPtr& s, const Request&, const Caller&)
{
    Json o;
    o.set("shared_token", m_admin.sharedTokenOn() && !m_opt.adminToken.empty())
        .set("shared_token_configured", !m_opt.adminToken.empty())
        .set("sso_only", m_admin.ssoOnly())
        .set("access_keys", m_admin.accessKeysOn());

    for (const Role role : { Role::Viewer, Role::Operator, Role::Admin })
    {
        o.set(std::string("require_2fa_") + Roles::name(role), m_admin.secondFactorRequired(role));
    }

    o.set("sso", Json());

    if (m_sso)
    {
        o.set("sso", Json()
                         .set("name", m_sso->config().name)
                         .set("issuer", m_sso->config().issuer)
                         .set("session_minutes", m_sso->config().sessionMinutes)
                         .set("public_url", m_sso->config().publicUrl)
                         .set("redirect_uri", "http://127.0.0.1" + m_sso->config().redirectPath()));
    }

    done(s, std::move(o));
}

bool AccountsApi::loosens(const std::map<std::string, bool>& settings) const
{
    const auto to = [&](const std::string& name, bool open, bool now)
    {
        const auto at = settings.find(name);
        return at != settings.end() && at->second == open && now != open;
    };

    if (to("access_keys", true, m_admin.accessKeysOn()) || to("shared_token", true, m_admin.sharedTokenOn()) ||
        to("sso_only", false, m_admin.ssoOnly()))
    {
        return true;
    }

    for (const Role role : { Role::Viewer, Role::Operator, Role::Admin })
    {
        if (to(std::string("require_2fa_") + Roles::name(role), false, m_admin.secondFactorRequired(role)))
        {
            return true;
        }
    }

    return false;
}

void AccountsApi::changeSettings(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const Json body = bodyOf(r);
    std::map<std::string, bool> values;

    for (const auto& [k, v] : body.object())
    {
        if (!v.isBool())
        {
            return refuse(s, 400, "each setting is true or false");
        }

        values[k] = v.asBool();
    }

    if (values.empty())
    {
        return refuse(s, 400, "expected settings to change");
    }

    if (values.contains("sso_only") && values["sso_only"] && !m_sso)
    {
        return refuse(s, 409, "company sign-in is not set up in the server's config file");
    }

    if (loosens(values) && !sure(s, c))
    {
        return;
    }

    if (const std::string why = m_admin.setSettings(values, by(r, c)); !why.empty())
    {
        return refuse(s, 409, why);
    }

    settings(s, r, c);
}
