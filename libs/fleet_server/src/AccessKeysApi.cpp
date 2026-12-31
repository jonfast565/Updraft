#include "AccessKeysApi.h"

#include "Asked.h"
#include "Replies.h"
#include "updraft/accounts/AccessKey.h"
#include "updraft/accounts/AccountRules.h"
#include "updraft/accounts/KeyScopes.h"
#include "updraft/accounts/Roles.h"
#include "updraft/base/Text.h"

#include <algorithm>

using namespace updraft::accounts;
using updraft::base::Json;
using updraft::base::Text;

void AccessKeysApi::accessKeys(const ResponderPtr& s, const Request&, const Caller& c)
{
    const bool admin = Roles::covers(c.role(), Role::Admin);
    Json list = Json::Array{};

    for (const AccessKey& k : m_parts.keys.of(admin ? std::string() : c.account.id))
    {
        const auto owner = m_parts.store.byId(k.account);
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
                      .set("created", Replies::iso(k.created))
                      .set("last_used", Replies::iso(k.lastUsed))
                      .set("expires", Replies::iso(k.expires))
                      .set("ended", m_parts.opt.now() >= k.expires));
    }

    for (const ClientGrant& g : m_parts.clients.store().of(admin ? std::string() : c.account.id))
    {
        list.push(clientJson(g, c));
    }

    Replies::done(s, Json()
                         .set("keys", std::move(list))
                         .set("on", m_parts.admin.accessKeysOn())
                         .set("mcp", m_parts.opt.mcp)
                         .set("sign_in_at", m_parts.opt.signInAt));
}

// A connected program, beside the keys: "client" is its id, the address of its description.
Json AccessKeysApi::clientJson(const ClientGrant& g, const Caller& c) const
{
    const auto owner = m_parts.store.byId(g.account);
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
        .set("created", Replies::iso(g.created))
        .set("last_used", Replies::iso(g.lastUsed))
        .set("expires", Replies::iso(std::min(g.expires, g.lastUsed + ClientGrant::kIdle)))
        .set("ended", g.over(m_parts.opt.now()));
}

bool AccessKeysApi::endClient(const std::string& id, const Request& r, const Caller& c)
{
    const auto found = m_parts.clients.store().byId(id);

    if (!found || (found->account != c.account.id && !Roles::covers(c.role(), Role::Admin)) ||
        !m_parts.clients.store().remove(id))
    {
        return false;
    }

    const auto owner = m_parts.store.byId(found->account);

    m_parts.admin.record("client-ended", Asked::by(r, c), owner ? owner->name : std::string(), found->name);
    return true;
}

std::string AccessKeysApi::keyProblem(const Json& body, const Account& a, AccessKey* k) const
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

    const auto mine = m_parts.keys.of(a.id);

    if (mine.size() >= AccessKey::kMaxEach)
    {
        return "You have too many access keys. End one first.";
    }

    const auto hasName = [&](const AccessKey& o)
    {
        return o.name == k->name;
    };

    if (std::ranges::any_of(mine, hasName))
    {
        return "You have an access key with that name.";
    }

    k->account = a.id;
    k->created = m_parts.opt.now();
    k->expires = k->created + *days * 24 * 3600;
    return {};
}

void AccessKeysApi::makeAccessKey(const ResponderPtr& s, const Request& r, const Caller& c)
{
    AccessKey asked;

    if (const std::string why = keyProblem(Asked::body(r), c.account, &asked); !why.empty())
    {
        return Replies::refuse(s, 400, why); // before the password is used up
    }

    if ((asked.may(KeyScope::Sign) || asked.may(KeyScope::Run)) && !m_callers.sure(s, c))
    {
        return;
    }

    auto then = [this, s, r, c](const Json& body, const Account& a)
    {
        AccessKey key;

        if (const std::string why = keyProblem(body, a, &key); !why.empty())
        {
            return Replies::refuse(s, 400, why);
        }

        const std::string secret = AccessKey::newSecret();
        const std::string id = m_parts.keys.add(key, secret);

        if (id.empty())
        {
            return Replies::refuse(s, 503, "The access key could not be stored. Try again.");
        }

        m_parts.admin.record("access-key-made", Asked::by(r, c), a.name,
                             key.name + ": " + AccessKey::scopesText(key.scopes) + ", until " +
                                 Replies::iso(key.expires));
        Replies::done(s, Json().set("id", id).set("key", secret).set("expires", Replies::iso(key.expires)));
    };

    m_signIns.withPassword(s, r, c, "password", std::move(then));
}

void AccessKeysApi::endAccessKey(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (endClient(Asked::part(r, 3), r, c))
    {
        return Replies::done(s);
    }

    const auto found = m_parts.keys.byId(Asked::part(r, 3));

    if (!found || (found->account != c.account.id && !Roles::covers(c.role(), Role::Admin)))
    {
        return Replies::refuse(s, 404, "There is no such access key.");
    }

    if (!m_parts.keys.remove(found->id))
    {
        return Replies::refuse(s, 503, "The access key could not be removed. Try again.");
    }

    const auto owner = m_parts.store.byId(found->account);

    m_parts.admin.record("access-key-ended", Asked::by(r, c), owner ? owner->name : std::string(), found->name);
    Replies::done(s);
}
