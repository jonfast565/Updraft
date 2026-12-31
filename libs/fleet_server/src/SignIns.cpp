#include "SignIns.h"

#include "Asked.h"
#include "Replies.h"
#include "updraft/accounts/Roles.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Totp.h"

#include <algorithm>

using namespace updraft::accounts;
using updraft::base::Json;
using updraft::base::Secret;
using updraft::base::Totp;
using Outcome = SignInMethod::Outcome;

namespace
{

constexpr std::int64_t kChallengeLife = 300;
constexpr std::size_t kMaxChallenges = 500;
constexpr std::size_t kChallengesEach = 5;
constexpr std::int64_t kCountEvery = 600;
const RateLimiter::Rule kLogSite
{
    20,
    std::chrono::seconds(30)
};
const RateLimiter::Rule kLogAll
{
    200,
    std::chrono::seconds(3)
};
const std::string kRefreshPurpose = "updraft fleet: refresh token of a session";

} // namespace

void SignIns::countRefused()
{
    if (m_unrecorded > 0 && m_parts.opt.now() >= m_countAt)
    {
        recordUncounted();
    }
}

void SignIns::signInOptions(const ResponderPtr& s, const Request&, const Caller&)
{
    Json out;

    out.set("password", true).set("sso_only", m_parts.admin.ssoOnly()).set("sso", Json());

    if (m_parts.sso)
    {
        Json ports = Json::Array{};

        for (const int p : m_parts.sso->config().redirectPorts)
        {
            ports.push(p);
        }

        out.set("sso", Json().set("name", m_parts.sso->config().name).set("redirect_ports", std::move(ports)));
    }

    Replies::done(s, std::move(out));
}

void SignIns::signIn(const ResponderPtr& s, const Request& r, const Caller&)
{
    signInWith(*m_parts.password, s, r);
}

void SignIns::ssoFinish(const ResponderPtr& s, const Request& r, const Caller&)
{
    if (!m_parts.sso)
    {
        return Replies::refuse(s, 404, "This server has no company sign-in.");
    }

    signInWith(*m_parts.sso, s, r);
}

void SignIns::ssoStart(const ResponderPtr& s, const Request& r, const Caller&)
{
    if (!m_parts.sso)
    {
        return Replies::refuse(s, 404, "This server has no company sign-in.");
    }

    auto err = [s](const SsoSignIn::Started& st)
    {
        if (st.outcome != Outcome::Ok)
        {
            return failed(s,
            {
                .outcome = st.outcome,
                .message = st.message,
                .wait = std::chrono::seconds(15)
            });
        }

        Replies::done(s, Json().set("url", st.url).set("state", st.state));
    };

    m_parts.sso->start({ Asked::body(r), r.client.network, r.client.address, r.client.site }, std::move(err));
}

void SignIns::signInWith(SignInMethod& method, const ResponderPtr& s, const Request& r)
{
    auto done = [this, &method, s, r](const SignInMethod::Result& result)
    {
        answered(method, result, s, r);
    };

    method.verify({ Asked::body(r), r.client.network, r.client.address, r.client.site }, std::move(done));
}

void SignIns::failed(const ResponderPtr& s, const SignInMethod::Result& result)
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
void SignIns::answered(SignInMethod& method, const SignInMethod::Result& result, const ResponderPtr& s,
                       const Request& r)
{
    const auto account = result.outcome == Outcome::Ok ? m_parts.store.byId(result.account) : std::nullopt;

    if (!account || !account->enabled)
    {
        const bool turnedAway = result.outcome == Outcome::TooMany || result.outcome == Outcome::Busy;
        if (result.outcome != Outcome::BadRequest)
        {
            refusedTry("", result.subject, std::string(method.name()) + ": " + result.detail, r, turnedAway);
        }

        return failed(s, account ? SignInMethod::Result{ .message = "The user name or password is wrong." } : result);
    }

    if (!result.ownSecondFactor && !m_callers.passwordAllowed(*account))
    {
        refusedTry("", account->name, "password: company sign-in only", r);
        return Replies::refuse(s, 403, "This server accepts company sign-in only.");
    }

    if (!result.ownSecondFactor && account->secondFactor())
    {
        return challenge(*account, result, s, r);
    }

    openSession(*account, method.name(), result, Asked::client(Asked::body(r)), s, r);
}

void SignIns::refusedTry(const std::string& actor, const std::string& subject, const std::string& detail,
                         const Request& r, bool countOnly)
{
    const std::string site = "log " + (r.client.site.empty() ? r.client.network : r.client.site);
    if (!countOnly && m_logLimits.take(site, kLogSite) && m_logLimits.take("log all", kLogAll))
    {
        return m_parts.admin.record("sign-in-failed", { actor, r.client.address }, subject, detail);
    }

    if (m_unrecorded++ == 0)
    {
        m_countAt = m_parts.opt.now() + kCountEvery;
    }
}

void SignIns::recordUncounted()
{
    m_parts.admin.record("sign-in-failed", { "", "" }, {},
                         std::to_string(m_unrecorded) + " more refused tries, not listed one by one");
    m_unrecorded = 0;
}

void SignIns::dropOldestChallenge(const std::string& account)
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

    m_parts.store.endSession(account, oldest->second.row);
    m_challenges.erase(oldest);
}

// The password was right; a code is still owed. The step also has a row among the account's sessions, under a method
// that opens nothing: whatever ends those (a new password, another role, disabling, the local command) ends it too.
void SignIns::challenge(const Account& a, const SignInMethod::Result& result, const ResponderPtr& s, const Request& r)
{
    const std::int64_t now = m_parts.opt.now();

    auto matches = [now](const auto& c)
    {
        return c.second.until <= now;
    };

    std::erase_if(m_challenges, std::move(matches));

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
    {
        // whoever holds the most gives way
        const auto isBefore = [](const auto& x, const auto& y)
        {
            return x.second < y.second;
        };

        dropOldestChallenge(std::ranges::max_element(each, isBefore)->first);
    }

    m_parts.store.dropExpired(now, now - m_parts.opt.idleSeconds);

    const std::string token = AccountStore::newToken();
    const std::string row = m_parts.store.addSession(
    {
        .account = a.id,
        .method = "code",
        .address = r.client.address,
        .created = now,
        .lastUsed = now,
        .expires = now + kChallengeLife
    },
                                                     token);

    if (row.empty())
    {
        return Replies::refuse(s, 503, "The sign-in could not be stored. Try again.");
    }

    m_challenges[AccountStore::hashOf(token)] =
    {
        a.id, result.device, r.client.network, Asked::client(Asked::body(r)), row, ++m_challengesMade,
        now + kChallengeLife, 0
    };

    Replies::done(s, Json().set("code_required", true).set("challenge", token));
}

std::string SignIns::useCode(const Account& a, const std::string& typed, const std::string& device, const Request& r,
                             bool recoveryToo, std::string* detail)
{
    const auto ticket = m_parts.guard.code({ a.id, r.client.network, device });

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
                          ? Totp::match(a.totpSecret, digits, m_parts.opt.now(), m_parts.store.lastStep(a.id))
                          : std::nullopt;
    bool ok = step && m_parts.store.useStep(a.id, *step);
    *detail = "authenticator code";

    if (!ok && recoveryToo)
    {
        const std::string plain = AccountAdmin::plainRecoveryCode(typed);

        ok = !plain.empty() && m_parts.store.useRecoveryCode(a.id, plain);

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

    m_parts.guard.succeeded(ticket);
    return {};
}

void SignIns::signInCode(const ResponderPtr& s, const Request& r, const Caller&)
{
    const Json body = Asked::body(r);
    const auto it = m_challenges.find(AccountStore::hashOf(body["challenge"].asString()));
    const auto row =
        it != m_challenges.end() ? m_parts.store.sessionByToken(body["challenge"].asString()) : std::nullopt;
    const auto account = row && row->id == it->second.row && it->second.until > m_parts.opt.now()
                             ? m_parts.store.byId(it->second.account)
                             : std::nullopt;

    if (!account && it != m_challenges.end())
    {
        m_challenges.erase(it);
    }

    if (!account || !account->enabled || !account->secondFactor())
    {
        return Replies::refuse(s, 401, "This sign-in has run out. Start again.", Json().set("restart", true));
    }

    std::string detail;

    const std::string why = useCode(*account, body["code"].asString(), it->second.device, r, true, &detail);
    if (!why.empty())
    {
        refusedTry("", account->name, "password: " + detail, r);

        const bool last = ++it->second.tries >= 5;

        if (last)
        {
            m_parts.store.endSession(account->id, it->second.row);
        }

        if (last)
        {
            m_challenges.erase(it);
        }

        return Replies::refuse(s, detail == "too many codes" ? 429 : 401, why, Json().set("restart", last));
    }

    const Challenge challenge = it->second;

    m_parts.store.endSession(account->id, challenge.row);
    m_challenges.erase(it);
    openSession(*account, "password",
                {
                    .account = account->id,
                    .detail = detail,
                    .device = challenge.device,
                    .confirmed = true
                },
                challenge.client, s, r);
}

void SignIns::openSession(const Account& a, const std::string& method, const SignInMethod::Result& result,
                          const std::string& client, const ResponderPtr& s, const Request& r, Json extra)
{
    const std::int64_t now = m_parts.opt.now();
    const std::int64_t span = m_parts.sso ? m_parts.sso->config().sessionMinutes * 60 : 0;

    m_parts.store.dropExpired(now, now - m_parts.opt.idleSeconds);

    const std::string token = AccountStore::newToken();

    Session session
    {
        .account = a.id,
        .method = method,
        .address = r.client.address,
        .client = client,
        .amr = result.amr,
        .created = now,
        .lastUsed = now,
        .expires = now + m_parts.opt.absoluteSeconds
    };

    // Without a refresh token the provider cannot be asked again, so the session is simply short.
    if (method == "sso" && result.refresh.empty())
    {
        session.expires = now + span;
    }

    if (method == "sso" && !result.refresh.empty())
    {
        session.renewBy = now + span;
        session.refresh = updraft::base::Crypto::toBase64(
            Secret::seal(result.refresh, Secret::deriveKey(token, kRefreshPurpose), a.id));
    }

    if (m_parts.store.addSession(session, token).empty())
    {
        return Replies::refuse(s, 503, "The session could not be stored. Try again.");
    }

    if (result.confirmed)
    {
        m_callers.confirmedNow(m_callers.personFor(token).session.id);
    }

    m_parts.store.signedIn(a.id, now);
    m_parts.admin.record("sign-in", { a.name, r.client.address }, a.name,
                         method + (result.detail.empty() ? "" : ", " + result.detail) +
                             (result.amr.empty() ? "" : " (" + result.amr + ")"));

    Json out = describe(m_callers.personFor(token));

    out.set("token", token);

    if (method == "password" && result.device.empty())
    {
        out.set("device", m_parts.store.addDevice(a.id, now));
    }

    for (const auto& [k, v] : extra.object())
    {
        out.set(k, v);
    }

    Replies::done(s, std::move(out));
}

void SignIns::replaceSession(const Caller& before, const std::string& detail, const ResponderPtr& s, const Request& r)
{
    const Account account = *m_parts.store.byId(before.account.id);

    if (before.session.method == "password")
    {
        return openSession(account, "password",
        {
            .detail = detail,
            .device = "kept"
        }, before.session.client, s, r);
    }

    // A company session stays one: the provider goes on being asked, with the refresh token sealed under the new token.
    const std::string token = AccountStore::newToken();
    Session session = before.session;
    session.lastUsed = m_parts.opt.now();

    if (!session.refresh.empty())
    {
        const auto sealed = updraft::base::Crypto::fromBase64Up(session.refresh, 32 * 1024);
        const auto refresh =
            sealed ? Secret::open(*sealed, Secret::deriveKey(Asked::bearer(r), kRefreshPurpose), account.id)
                   : std::nullopt;

        if (!refresh)
        {
            return Replies::refuse(s, 401, "Done. Sign in again.");
        }

        session.refresh = updraft::base::Crypto::toBase64(
            Secret::seal(*refresh, Secret::deriveKey(token, kRefreshPurpose), account.id));
    }

    if (m_parts.store.addSession(session, token).empty())
    {
        return Replies::refuse(s, 503, "Done, but the session could not be stored. Sign in again.");
    }

    Json out = describe(m_callers.personFor(token));

    Replies::done(s, out.set("token", token));
}

Json SignIns::describe(const Caller& c) const
{
    Json json;

    const Account& account = c.account;
    const std::int64_t now = m_parts.opt.now();

    json.set("user", account.name)
        .set("display_name", account.displayName)
        .set("role", Roles::name(account.role))
        .set("owes", c.owes)
        .set("method", c.session.method)
        .set("two_factor", account.secondFactor())
        .set("recovery_codes_left", m_parts.store.recoveryCodesLeft(account.id))
        .set("has_password", !account.password.empty())
        .set("operator_key", account.operatorKey)
        .set("expires", Replies::iso(c.session.expires))
        .set("session", c.session.id);

    if (c.session.renewBy)
    {
        json.set("renew_in", std::max<std::int64_t>(0, c.session.renewBy - now));
    }

    if (!c.session.amr.empty())
    {
        json.set("amr", c.session.amr);
    }

    return json;
}

void SignIns::whoAmI(const ResponderPtr& s, const Request&, const Caller& c)
{
    Replies::done(s, describe(c));
}

void SignIns::signOut(const ResponderPtr& s, const Request& r, const Caller& c)
{
    closeSession(Asked::bearer(r), r.client.network);
    m_parts.admin.record("sign-out", Asked::by(r, c), c.account.name, c.session.method);

    Json out;

    const std::string url = c.session.method == "sso" && m_parts.sso ? m_parts.sso->signOutUrl() : std::string();
    if (!url.empty())
    {
        out.set("sign_out_url", url);
    }

    Replies::done(s, std::move(out));
}

std::string SignIns::providerToken(const Session& session, const std::string& token)
{
    const auto sealed = updraft::base::Crypto::fromBase64Up(session.refresh, 32 * 1024);

    return sealed ? Secret::open(*sealed, Secret::deriveKey(token, kRefreshPurpose), session.account)
                        .value_or(std::string())
                  : std::string();
}

void SignIns::closeSession(const std::string& token, const std::string& network)
{
    const auto session = m_parts.store.sessionByToken(token);

    if (!session)
    {
        return;
    }

    m_parts.store.endSession(session->account, session->id);

    const std::string refresh =
        session->method == "sso" && m_parts.sso ? providerToken(*session, token) : std::string();
    if (!refresh.empty())
    {
        m_parts.sso->revoke(refresh, network);
    }
}

void SignIns::startCompany(const Request& r, const std::string& challenge, std::function<void(SsoSignIn::Started)> done)
{
    m_parts.sso->start(
    {
        Json().set("challenge", challenge).set("redirect_uri", m_parts.sso->config().pageRedirect()), r.client.network,
        r.client.address, r.client.site
    },
                       std::move(done), SsoSignIn::Way::Page);
}

std::string SignIns::connectProblem(const std::string& token) const
{
    const Caller caller = m_callers.personFor(token);

    if (caller.kind != Caller::Kind::Person || !caller.owes.empty())
    {
        return "This sign-in is over. Start again in the program.";
    }

    if (!m_parts.admin.accessKeysOn())
    {
        return "An admin has turned off access for programs.";
    }

    if (caller.session.method == "password" && !caller.account.issuer.empty())
    {
        return "This account signs in through the company. Start again in the program, and use that.";
    }

    return {};
}

ClientGrants::Allowed SignIns::connect(const std::string& token, const ClientGrants::Asked& asked,
                                       const std::string& address)
{
    if (std::string why = connectProblem(token); !why.empty())
    {
        return { {}, std::move(why) };
    }

    const Caller caller = m_callers.personFor(token);

    if (asked.scopes.contains(KeyScope::Sign))
    {
        if (const auto no = m_callers.unsure(caller))
        {
            return
            {
                {},
                no->extra["confirm"].asBool() ? "Signing in took too long. Start again in the program."
                                              : no->message
            };
        }
    }

    const auto allowed = m_parts.clients.allow(
        caller.account, caller.session,
        caller.session.method == "sso" ? providerToken(caller.session, token) : std::string(), asked, address);

    if (!allowed.code.empty())
    {
        m_parts.store.endSession(caller.account.id, caller.session.id);
    }

    return allowed;
}

// The provider is asked with the refresh token, which only the session's own token opens: a copy of the database
// cannot.
void SignIns::renew(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (c.session.renewBy == 0)
    {
        return Replies::done(s, describe(c));
    }

    const std::int64_t now = m_parts.opt.now();
    const std::int64_t span = m_parts.sso->config().sessionMinutes * 60;

    if (c.session.renewBy - now > span / 2)
    {
        return Replies::done(s, describe(c)); // fresh enough: the provider is not bothered
    }

    const std::string key = Secret::deriveKey(Asked::bearer(r), kRefreshPurpose);
    const std::string id = c.session.id;
    const auto sealed = updraft::base::Crypto::fromBase64Up(c.session.refresh, 32 * 1024);
    const auto refresh = sealed ? Secret::open(*sealed, key, c.account.id) : std::nullopt;

    if (!refresh)
    {
        return Replies::refuse(s, 401, "sign in again");
    }

    if (!m_renewing.insert(id).second)
    {
        return Replies::refuse(
            s, 503,
            "This session is being renewed already."); // a provider may accept each refresh token once
    }

    auto finish = [this, s, r, c, id, key, old = *refresh, span](const SignInMethod::Result& result)
    {
        m_renewing.erase(id);

        if (result.outcome == Outcome::Refused)
        {
            m_parts.store.endSession(c.account.id, id);
            m_parts.admin.record("session-ended", { "company sign-in", r.client.address }, c.account.name,
                                 result.detail);
        }

        const std::string keep = updraft::base::Crypto::toBase64(
            Secret::seal(result.refresh.empty() ? old : result.refresh, key, c.account.id));

        // The provider may have replaced the token before something else failed: kept for the next try,
        // and the session's time stays as it was.
        if (result.outcome == Outcome::Unavailable && !result.refresh.empty())
        {
            m_parts.store.renewed(id, c.session.renewBy, keep, c.session.amr);
        }

        if (result.outcome != Outcome::Ok)
        {
            return failed(s, result);
        }

        if (!m_parts.store.renewed(id, m_parts.opt.now() + span, keep, result.amr))
        {
            return Replies::refuse(s, 401, "sign in first (or the session has ended)");
        }

        Replies::done(s, describe(m_callers.personFor(Asked::bearer(r))));
    };

    m_parts.sso->renew(c.session, c.account, *refresh, std::move(finish));
}

void SignIns::withPassword(const ResponderPtr& s, const Request& r, const Caller& c, const char* field,
                           std::function<void(const Json&, const Account&)> then)
{
    const Json body = Asked::body(r);

    if (c.account.password.empty())
    {
        return Replies::refuse(s, 409, "This account signs in through the company and has no password here.");
    }

    auto goOn = [this, s, r, body, session = c.session.id, then = std::move(then)](const SignInMethod::Result& result)
    {
        if (result.outcome == Outcome::Refused)
        {
            refusedTry(result.subject, result.subject, "password asked again: " + result.detail, r);
            return Replies::refuse(s, 403, "The current password is wrong."); // not 401: the session itself is fine
        }

        const auto a = result.outcome == Outcome::Ok ? m_parts.store.byId(result.account) : std::nullopt;

        if (!a)
        {
            return failed(s, result);
        }

        const Caller now = m_callers.whoIs(r);
        if (now.kind != Caller::Kind::Person || now.session.id != session)
        {
            return Replies::refuse(s, 401, "sign in first (or the session has ended)");
        }

        then(body, *a);
    };

    m_parts.password->recheck(c.account, body[field].asString(), r.client.network, std::move(goOn));
}
