#include "AccountAdminApi.h"

#include "Asked.h"
#include "Replies.h"
#include "updraft/accounts/AccountRules.h"
#include "updraft/accounts/Roles.h"

using namespace updraft::accounts;
using updraft::base::Json;

Json AccountAdminApi::accountJson(const Account& a)
{
    Json json;

    return json.set("id", a.id)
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
        .set("created", Replies::iso(a.created))
        .set("last_sign_in", Replies::iso(a.lastSignIn));
}

void AccountAdminApi::listAccounts(const ResponderPtr& s, const Request&, const Caller&)
{
    Json list = Json::Array{};

    for (const Account& a : m_parts.store.all())
    {
        list.push(accountJson(a));
    }

    Replies::done(s, Json().set("accounts", std::move(list)));
}

// The admin chooses a first password and hands it over; it must be changed at the first sign-in.
void AccountAdminApi::createAccount(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const Json body = Asked::body(r);
    const auto role = Roles::parse(body["role"].asString());
    const std::string user = AccountRules::userName(body["user"].asString());
    const std::string password = AccountRules::normalPassword(body["password"].asString());

    if (!role)
    {
        return Replies::refuse(s, 400, "role must be viewer, operator or admin");
    }

    if (user.empty())
    {
        return Replies::refuse(
            s, 400, "a user name is 1 to 64 of the letters a-z, digits and . _ - @ +, starting with a letter or digit");
    }

    if (const std::string why = AccountRules::checkPassword(password, user); !why.empty())
    {
        return Replies::refuse(s, 400, why);
    }

    if (*role == Role::Admin && !m_callers.sure(s, c))
    {
        return;
    }

    auto done = [this, s, r, c, body, user, role](const std::string& hash)
    {
        std::string id;

        if (hash.empty())
        {
            return Replies::refuse(s, 503, "The password could not be stored. Try again.");
        }

        if (!m_callers.stillAdmin(r))
        {
            return Replies::refuse(s, 401, "sign in first (or the session has ended)");
        }

        const std::string why =
            m_parts.admin.create({ user, body["display_name"].asString(), hash, *role, true }, Asked::by(r, c), &id);

        Replies::settle(s, why, Json().set("id", id));
    };

    const bool taken = m_parts.password->hash(c.account.id, password, std::move(done));
    if (!taken)
    {
        Replies::refuse(s, 503, "The server is busy. Try again in a moment.");
    }
}

// One change per request, so each is done or not: {"role"} or {"enabled"} or {"display_name"} or {"operator_key"} or
// {"unlink": true}
void AccountAdminApi::changeAccount(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const Json body = Asked::body(r);
    const std::string id = Asked::part(r, 3);
    const auto target = m_parts.store.byId(id);

    if (!target)
    {
        return Replies::refuse(s, 404, "There is no such account.");
    }

    if (body.size() != 1)
    {
        return Replies::refuse(s, 400, "send one change at a time");
    }

    const auto role = Roles::parse(body["role"].asString());

    // Demoting counts, too: the password of who is no admin now can be set without a code, and it stays when the role
    // comes back. Disabling is free.
    const bool wasAdmin = target->role == Role::Admin;
    if ((role == Role::Admin || (role && wasAdmin) || (body["enabled"].asBool() && wasAdmin)) && !m_callers.sure(s, c))
    {
        return;
    }

    if (role)
    {
        return Replies::settle(s, m_parts.admin.setRole(id, *role, Asked::by(r, c)));
    }

    if (body["enabled"].isBool())
    {
        return Replies::settle(s, m_parts.admin.setEnabled(id, body["enabled"].asBool(), Asked::by(r, c)));
    }

    if (body["display_name"].isString())
    {
        return Replies::settle(s, m_parts.admin.setDisplayName(id, body["display_name"].asString(), Asked::by(r, c)));
    }

    if (body["operator_key"].isString())
    {
        return Replies::settle(s, m_parts.admin.setOperatorKey(id, body["operator_key"].asString(), Asked::by(r, c)));
    }

    if (body["unlink"].asBool())
    {
        return Replies::settle(s, m_parts.admin.unlink(id, Asked::by(r, c)));
    }

    Replies::refuse(s, 400, "expected role, enabled, display_name, operator_key or unlink");
}

void AccountAdminApi::resetPassword(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const std::string id = Asked::part(r, 3);
    const std::string password = AccountRules::normalPassword(Asked::body(r)["password"].asString());
    const auto found = m_parts.store.byId(id);

    if (!found)
    {
        return Replies::refuse(s, 404, "There is no such account.");
    }

    if (id == c.account.id)
    {
        return Replies::refuse(s, 409, "Change your own password under My account, with the current one.");
    }

    if (found->role == Role::Admin && !m_callers.sure(s, c))
    {
        return; // whoever has it could sign as them
    }

    if (const std::string why = AccountRules::checkPassword(password, found->name); !why.empty())
    {
        return Replies::refuse(s, 400, why);
    }

    auto done = [this, s, r, c, id](const std::string& hash)
    {
        if (!m_callers.stillAdmin(r))
        {
            return Replies::refuse(s, 401, "sign in first (or the session has ended)");
        }

        Replies::settle(s, m_parts.admin.setPassword(id, hash, true, Asked::by(r, c)));
    };

    const bool taken = m_parts.password->hash(c.account.id, password, std::move(done));
    if (!taken)
    {
        Replies::refuse(s, 503, "The server is busy. Try again in a moment.");
    }
}

void AccountAdminApi::resetSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const std::string id = Asked::part(r, 3);

    if (id == c.account.id)
    {
        return Replies::refuse(s, 409, "Turn your own second factor off under My account, with a code.");
    }

    if (const auto found = m_parts.store.byId(id); found && found->role == Role::Admin && !m_callers.sure(s, c))
    {
        return;
    }

    Replies::settle(s, m_parts.admin.clearSecondFactor(id, Asked::by(r, c)));
}

void AccountAdminApi::linkAccount(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const std::string from = Asked::body(r)["from"].asString();

    for (const std::string& id : { Asked::part(r, 3), from })
    {
        if (const auto found = m_parts.store.byId(id); found && found->role == Role::Admin && !m_callers.sure(s, c))
        {
            return;
        }
    }

    Replies::settle(s, m_parts.admin.link(Asked::part(r, 3), from, Asked::by(r, c)));
}

void AccountAdminApi::accountSessions(const ResponderPtr& s, const Request& r, const Caller& c)
{
    Replies::done(s, m_callers.sessionsJson(Asked::part(r, 3), c.session.id));
}

void AccountAdminApi::endAccountSession(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const auto found = m_parts.store.byId(Asked::part(r, 3));

    if (!found || !m_parts.store.endSession(found->id, Asked::part(r, 5)))
    {
        return Replies::refuse(s, 404, "There is no such session.");
    }

    m_parts.admin.record("session-ended", Asked::by(r, c), found->name, "revoked");
    Replies::done(s);
}

void AccountAdminApi::settings(const ResponderPtr& s, const Request&, const Caller&)
{
    Json json;

    json.set("sso_only", m_parts.admin.ssoOnly()).set("access_keys", m_parts.admin.accessKeysOn());

    for (const Role role : { Role::Viewer, Role::Operator, Role::Admin })
    {
        json.set(std::string("require_2fa_") + Roles::name(role), m_parts.admin.secondFactorRequired(role));
    }

    json.set("sso", Json());

    if (m_parts.sso)
    {
        json.set("sso", Json()
                            .set("name", m_parts.sso->config().name)
                            .set("issuer", m_parts.sso->config().issuer)
                            .set("session_minutes", m_parts.sso->config().sessionMinutes)
                            .set("public_url", m_parts.sso->config().publicUrl)
                            .set("redirect_uri", "http://127.0.0.1" + m_parts.sso->config().redirectPath()));
    }

    Replies::done(s, std::move(json));
}

bool AccountAdminApi::loosens(const std::map<std::string, bool>& settings) const
{
    const auto to = [&](const std::string& name, bool open, bool now)
    {
        const auto at = settings.find(name);

        return at != settings.end() && at->second == open && now != open;
    };

    if (to("access_keys", true, m_parts.admin.accessKeysOn()) || to("sso_only", false, m_parts.admin.ssoOnly()))
    {
        return true;
    }

    for (const Role role : { Role::Viewer, Role::Operator, Role::Admin })
    {
        if (to(std::string("require_2fa_") + Roles::name(role), false, m_parts.admin.secondFactorRequired(role)))
        {
            return true;
        }
    }

    return false;
}

void AccountAdminApi::changeSettings(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const Json body = Asked::body(r);
    std::map<std::string, bool> values;

    for (const auto& [k, v] : body.object())
    {
        if (!v.isBool())
        {
            return Replies::refuse(s, 400, "each setting is true or false");
        }

        values[k] = v.asBool();
    }

    if (values.empty())
    {
        return Replies::refuse(s, 400, "expected settings to change");
    }

    if (values.contains("sso_only") && values["sso_only"] && !m_parts.sso)
    {
        return Replies::refuse(s, 409, "company sign-in is not set up in the server's config file");
    }

    if (loosens(values) && !m_callers.sure(s, c))
    {
        return;
    }

    if (const std::string why = m_parts.admin.setSettings(values, Asked::by(r, c)); !why.empty())
    {
        return Replies::refuse(s, 409, why);
    }

    settings(s, r, c);
}
