#include "Callers.h"

#include "Asked.h"
#include "Replies.h"
#include "updraft/accounts/AccessKey.h"
#include "updraft/accounts/ClientGrantStore.h"
#include "updraft/accounts/EndpointTable.h"
#include "updraft/accounts/KeyScopes.h"
#include "updraft/accounts/Roles.h"

using namespace updraft::accounts;
using updraft::base::Json;

namespace
{

constexpr std::int64_t kTouchEvery = 60;
constexpr std::int64_t kRenewalGrace = 300;

} // namespace

bool Callers::passwordAllowed(const Account& a) const
{
    return !m_parts.admin.ssoOnly() || a.localAdmin();
}

Caller Callers::personFor(const std::string& token) const
{
    const auto session = m_parts.store.sessionByToken(token);
    const std::int64_t now = m_parts.opt.now();

    if (!session || now >= session->expires || now >= session->lastUsed + m_parts.opt.idleSeconds)
    {
        return {};
    }

    const bool byPassword = session->method == "password";

    if (!byPassword && session->method != "sso")
    {
        return {}; // a half-finished sign-in, which opens nothing
    }

    const auto account = m_parts.store.byId(session->account);

    if (!account || !account->enabled || (byPassword && !passwordAllowed(*account)) || (!byPassword && !m_parts.sso))
    {
        return {};
    }

    Caller caller
    {
        Caller::Kind::Person,
        *account,
        *session,
        {}
    };

    if (session->renewBy != 0 && now >= session->renewBy)
    {
        caller.kind = Caller::Kind::Lapsed;
    }

    if (byPassword)
    {
        caller.owes = owedBy(*account);
    }

    return caller;
}

MayApprove Callers::mayApprove(const Caller& c) const
{
    const bool may = c.kind == Caller::Kind::Person || (c.kind == Caller::Kind::Program && c.key.may(KeyScope::Sign));
    if (!may || !c.owes.empty() || !Roles::covers(c.role(), Role::Admin))
    {
        return {};
    }

    const auto no = unsure(c);

    return no ? MayApprove{ false, no->message, no->extra } : MayApprove{ true, {} };
}

// A company sign-in counts when the provider said how the person signed in and that is a second factor: it is asked
// again by itself (renew()).
std::optional<Callers::Unsure> Callers::unsure(const Caller& c) const
{
    if (c.kind == Caller::Kind::Program)
    {
        return std::nullopt;
    }

    const bool company = c.session.method == "sso";

    if (company && m_parts.sso && m_parts.sso->config().provesSecondFactor(c.session.amr))
    {
        return std::nullopt;
    }

    if (c.account.secondFactor())
    {
        const auto at = m_confirmed.find(c.session.id);
        if (at != m_confirmed.end() && m_parts.opt.now() - at->second < kFresh)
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

bool Callers::sure(const ResponderPtr& s, const Caller& c) const
{
    const auto no = unsure(c);

    if (no)
    {
        Replies::refuse(s, 403, no->message, no->extra);
    }

    return !no;
}

void Callers::confirmedNow(const std::string& session)
{
    const std::int64_t now = m_parts.opt.now();

    auto matches = [now](const auto& e)
    {
        return now - e.second >= kFresh;
    };

    std::erase_if(m_confirmed, std::move(matches));
    m_confirmed[session] = now;
}

std::string Callers::owedBy(const Account& a) const
{
    if (a.mustChange)
    {
        return "password";
    }

    return !a.secondFactor() && m_parts.admin.secondFactorRequired(a.role) ? "two-factor" : "";
}

Caller Callers::whoIs(const Request& r) const
{
    if (!Asked::bearer(r).starts_with(AccessKey::kPrefix))
    {
        return safeChannel(r) ? personFor(Asked::bearer(r)) : Caller{};
    }

    const auto at = EndpointTable::find(r.method, r.path);
    const bool build = at.endpoint && KeyScopes::forBuildSteps(*at.endpoint);
    Caller caller = build ? program(r) : Caller{};

    return caller.key.may(KeyScope::Run) ? caller : Caller{};
}

// Accounts that sign in through the company have no keys: one would go on after the company let somebody go. They can
// connect a program, as then the company is asked again.
Caller Callers::program(const Request& r) const
{
    if (Asked::bearer(r).starts_with(ClientGrantStore::kAccess))
    {
        const auto held = safeChannel(r) ? m_parts.clients.holder(Asked::bearer(r)) : std::nullopt;

        if (!held)
        {
            return {};
        }

        Caller caller;
        caller.kind = Caller::Kind::Program;
        caller.client = true;
        caller.account = held->second;

        caller.key =
        {
            held->first.id, held->first.account, held->first.name, held->first.scopes, held->first.created,
            held->first.lastUsed, held->first.expires
        };

        caller.owes = held->first.method == "password" ? owedBy(caller.account) : std::string();
        return caller;
    }

    const auto key =
        safeChannel(r) && m_parts.admin.accessKeysOn() ? m_parts.keys.bySecret(Asked::bearer(r)) : std::nullopt;
    const std::int64_t now = m_parts.opt.now();

    if (!key || now >= key->expires)
    {
        return {};
    }

    const auto account = m_parts.store.byId(key->account);

    if (!account || !account->enabled || !account->issuer.empty() || account->password.empty() ||
        !passwordAllowed(*account))
    {
        return {};
    }

    if (now - key->lastUsed >= kTouchEvery)
    {
        m_parts.keys.used(key->id, now);
    }

    Caller caller;
    caller.kind = Caller::Kind::Program;
    caller.account = *account;
    caller.key = *key;
    caller.owes = owedBy(*account);

    return caller;
}

bool Callers::stillAllowed(Role role, const std::string& account, const std::string& session) const
{
    const auto found = m_parts.store.byId(account);

    if (!found || !found->enabled || !Roles::covers(found->role, role))
    {
        return false;
    }

    const std::int64_t now = m_parts.opt.now();
    for (const Session& s : m_parts.store.sessions(account))
    {
        if (s.id != session)
        {
            continue;
        }

        // a company sign-in is confirmed again by the console's next request, so a little late is not yet gone
        const bool confirmed = s.renewBy == 0 || now < s.renewBy + kRenewalGrace;

        return now < s.expires && now < s.lastUsed + m_parts.opt.idleSeconds && confirmed &&
               ((s.method == "password" && passwordAllowed(*found) && owedBy(*found).empty()) ||
                (s.method == "sso" && m_parts.sso != nullptr)); // a code step opens nothing
    }

    return false;
}

bool Callers::stillAdmin(const Request& r) const
{
    const Caller caller = whoIs(r);

    return caller.kind == Caller::Kind::Person && caller.owes.empty() && caller.role() == Role::Admin;
}

Json Callers::sessionsJson(const std::string& account, const std::string& current) const
{
    Json list = Json::Array{};

    const std::int64_t now = m_parts.opt.now();
    for (const Session& x : m_parts.store.sessions(account))
    {
        if (x.method == "code" || now >= x.expires || now >= x.lastUsed + m_parts.opt.idleSeconds)
        {
            continue;
        }

        list.push(Json()
                      .set("id", x.id)
                      .set("method", x.method)
                      .set("address", x.address)
                      .set("client", x.client)
                      .set("amr", x.amr)
                      .set("created", Replies::iso(x.created))
                      .set("last_used", Replies::iso(x.lastUsed))
                      .set("expires", Replies::iso(x.expires))
                      .set("current", x.id == current));
    }

    return Json().set("sessions", std::move(list));
}
