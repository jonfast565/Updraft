#include "updraft/accounts/AccountAdmin.h"

#include "updraft/accounts/AccountRules.h"
#include "updraft/accounts/ClientGrantStore.h"
#include "updraft/base/Base32.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/db/Transaction.h"

#include <algorithm>

namespace updraft::accounts
{

AccountAdmin::AccountAdmin(AccountStore& store, AccountEventSink sink, std::function<std::int64_t()> now)
    : m_store(store),
      m_sink(std::move(sink)),
      m_now(std::move(now))
{
    if (!m_now)
    {
        m_now = []
        {
            return std::int64_t(
                std::chrono::duration_cast<std::chrono::seconds>(base::Time::now().time_since_epoch()).count());
        };
    }
}

void AccountAdmin::record(const std::string& kind, const By& by, const std::string& subject,
                          const std::string& detail) const
{
    if (m_sink)
    {
        m_sink({ base::TimePoint(std::chrono::seconds(m_now())), kind, by.actor, subject, by.address, detail });
    }
}

int AccountAdmin::localAdmins() const
{
    int n = 0;

    for (const Account& a : m_store.all())
    {
        n += a.localAdmin();
    }

    return n;
}

std::string AccountAdmin::broken(bool hadAdmin) const
{
    if (ssoOnly() && localAdmins() == 0)
    {
        return "company sign-in only needs one enabled admin with a password, as a way in when the provider is down";
    }

    if (localAdmins() > 0)
    {
        return {};
    }

    if (hadAdmin)
    {
        return "this is the last enabled admin with a password; add another first";
    }

    return sharedTokenOn() ? std::string()
                           : "without the shared admin token there must be an enabled admin with a password";
}

std::string AccountAdmin::guarded(const std::function<std::string()>& change)
{
    db::Transaction tx(m_store.db());

    if (!tx.started() || !m_store.setSetting("guard", ""))
    {
        return "the database is busy; try again"; // the write that makes others wait
    }

    const bool hadAdmin = localAdmins() > 0;

    if (const std::string why = change(); !why.empty())
    {
        return why;
    }

    if (const std::string why = broken(hadAdmin); !why.empty())
    {
        return why;
    }

    return tx.commit() ? std::string() : "the database did not take the change";
}

std::string AccountAdmin::edit(const std::string& id, const By& by, const std::string& detail,
                               const std::function<std::string(Account&)>& change, bool endSessions)
{
    std::string name;

    const auto changeAccount = [&]() -> std::string
    {
        auto found = m_store.byId(id);

        if (!found)
        {
            return "there is no such account";
        }

        name = found->name;

        if (std::string refused = change(*found); !refused.empty())
        {
            return refused;
        }

        if (!m_store.save(*found))
        {
            return "the database did not take the change";
        }

        if (endSessions)
        {
            return endAll(id);
        }

        return {};
    };

    const std::string why = guarded(changeAccount);

    if (why.empty() && !detail.empty())
    {
        record("account-changed", by, name, detail);
    }

    return why;
}

std::string AccountAdmin::endAll(const std::string& id, const std::string& keep) const
{
    m_store.endSessions(id, keep);
    return AccessKeyStore(m_store.db()).removeAll(id) && ClientGrantStore(m_store.db()).removeAll(id)
               ? std::string()
               : std::string("the database did not take the change");
}

std::string AccountAdmin::create(const NewAccount& n, const By& by, std::string* id)
{
    Account account;
    account.id = AccountStore::newId();
    account.name = AccountRules::userName(n.name);
    account.displayName = base::Text::trimmedUnicode(n.displayName);
    account.role = n.role;
    account.rolePinned = true;
    account.password = n.passwordHash;
    account.mustChange = n.mustChange;
    account.created = m_now();

    if (account.name.empty())
    {
        return "a user name is 1 to 64 of the letters a-z, digits and . _ - @ +, starting with a letter or digit";
    }

    if (std::string why = AccountRules::checkDisplayName(account.displayName); !why.empty())
    {
        return why;
    }

    const auto change = [&]() -> std::string
    {
        return m_store.add(account) ? std::string() : "that user name is taken";
    };

    const std::string why = guarded(change);
    if (!why.empty())
    {
        return why;
    }

    if (id)
    {
        *id = account.id;
    }

    record("account-created", by, account.name, std::string("role ") + Roles::name(account.role));
    return {};
}

std::string AccountAdmin::setEnabled(const std::string& id, bool on, const By& by)
{
    auto change = [on](Account& a)
    {
        a.enabled = on;
        return std::string();
    };

    return edit(id, by, on ? "enabled" : "disabled", std::move(change), true);
}

std::string AccountAdmin::setRole(const std::string& id, Role role, const By& by)
{
    auto change = [role](Account& a)
    {
        a.role = role;
        a.rolePinned = true;
        return std::string();
    };

    return edit(id, by, std::string("role ") + Roles::name(role), std::move(change), true);
}

std::string AccountAdmin::setRoleFromProvider(const std::string& id, Role role)
{
    auto change = [role](Account& a)
    {
        a.role = role;
        return std::string();
    };

    return edit(id, { "company sign-in", "" }, std::string("role ") + Roles::name(role), std::move(change), true);
}

std::string AccountAdmin::setDisplayName(const std::string& id, const std::string& name, const By& by)
{
    const std::string clean = base::Text::trimmedUnicode(name);

    if (std::string why = AccountRules::checkDisplayName(clean); !why.empty())
    {
        return why;
    }

    const auto change = [&](Account& a)
    {
        a.displayName = clean;
        return std::string();
    };

    return edit(id, by, "display name", change);
}

std::string AccountAdmin::setOperatorKey(const std::string& id, const std::string& fingerprint, const By& by)
{
    if (std::string why = AccountRules::checkFingerprint(fingerprint); !why.empty())
    {
        return why;
    }

    const auto change = [&](Account& a)
    {
        a.operatorKey = fingerprint;
        return std::string();
    };

    return edit(id, by, "operator key fingerprint", change);
}

std::string AccountAdmin::setPassword(const std::string& id, const std::string& hash, bool mustChange, const By& by)
{
    if (hash.empty())
    {
        return "the password could not be stored";
    }

    const auto change = [&](Account& a)
    {
        a.password = hash;
        a.mustChange = mustChange;
        return std::string();
    };

    return edit(id, by, mustChange ? "password reset" : "password changed", change, true);
}

std::string AccountAdmin::clearSecondFactor(const std::string& id, const By& by)
{
    const auto change = [&](Account& a)
    {
        a.totpSecret.clear();
        a.totpConfirmed = false;
        return m_store.setRecoveryCodes(id, {}) ? std::string() : std::string("the database did not take the change");
    };

    return edit(id, by, "second factor turned off", change, true);
}

std::string AccountAdmin::startSecondFactor(const std::string& id, const std::string& secret)
{
    const auto change = [&](Account& a)
    {
        if (a.secondFactor())
        {
            return std::string("a second factor is already on; turn it off first");
        }

        if (a.password.empty())
        {
            return std::string("this account signs in through the company, which asks for its own second factor");
        }

        a.totpSecret = secret;
        a.totpConfirmed = false;
        return std::string();
    };

    return edit(id, {}, {}, change);
}

std::string AccountAdmin::confirmSecondFactor(const std::string& id, const std::vector<std::string>& recovery,
                                              const std::string& keep, const By& by)
{
    const auto change = [&](Account& a)
    {
        if (a.totpSecret.empty() || a.totpConfirmed)
        {
            return std::string("start setting up the second factor first");
        }

        a.totpConfirmed = true;

        if (!keepRecoveryCodes(id, recovery))
        {
            return std::string("the database did not take the change");
        }

        return endAll(id, keep); // also what somebody made or connected who knew only the password
    };

    return edit(id, by, "second factor turned on", change);
}

std::string AccountAdmin::newRecoveryCodes(const std::string& id, const std::vector<std::string>& recovery,
                                           const By& by)
{
    const auto change = [&](Account& a)
    {
        if (!a.secondFactor())
        {
            return std::string("there is no second factor to recover");
        }

        return keepRecoveryCodes(id, recovery) ? std::string() : std::string("the database did not take the change");
    };

    return edit(id, by, "new recovery codes", change);
}

std::string AccountAdmin::link(const std::string& id, const std::string& from, const By& by)
{
    std::string fromName;

    const auto change = [&](Account& a) -> std::string
    {
        auto other = m_store.byId(from);

        if (!other || from == id || other->issuer.empty())
        {
            return "choose an account that signed in through the company";
        }

        if (!a.issuer.empty())
        {
            return "this account already has a company identity";
        }

        fromName = other->name;
        a.issuer = other->issuer;
        a.subject = other->subject;
        a.rolePinned = true; // it keeps the role it has here
        other->issuer.clear();
        other->subject.clear();
        other->enabled = false;

        if (!m_store.save(*other))
        {
            return "the database did not take the change";
        }

        return endAll(from);
    };

    const std::string why = edit(id, by, "company identity linked", change, true);

    if (why.empty())
    {
        record("account-changed", by, fromName, "disabled; its company identity moved to another account");
    }

    return why;
}

std::string AccountAdmin::unlink(const std::string& id, const By& by)
{
    const auto change = [](Account& a) -> std::string
    {
        if (a.issuer.empty())
        {
            return "this account has no company identity";
        }

        if (a.password.empty())
        {
            return "without the company identity this account could not sign in; disable it instead";
        }

        a.issuer.clear();
        a.subject.clear();
        return {};
    };

    return edit(id, by, "company identity removed", change, true);
}

std::string AccountAdmin::setSettings(const std::map<std::string, bool>& values, const By& by)
{
    static const std::vector<std::string> known =
    {
        "shared_token", "access_keys", "sso_only", "require_2fa_viewer", "require_2fa_operator", "require_2fa_admin"
    };

    std::string detail;

    const auto change = [&]() -> std::string
    {
        for (const auto& [name, on] : values)
        {
            if (std::ranges::find(known, name) == known.end())
            {
                return "unknown setting '" + name + "'";
            }

            if (!m_store.setSetting(name, on ? "on" : "off"))
            {
                return "the database did not take the change";
            }

            detail += (detail.empty() ? "" : ", ") + name + (on ? " on" : " off");
        }

        return {};
    };

    const std::string why = guarded(change);

    if (why.empty() && !detail.empty())
    {
        record("settings-changed", by, {}, detail);
    }

    return why;
}

bool AccountAdmin::keepRecoveryCodes(const std::string& id, const std::vector<std::string>& codes) const
{
    std::vector<std::string> plain;

    for (const std::string& c : codes)
    {
        plain.push_back(plainRecoveryCode(c));
    }

    return m_store.setRecoveryCodes(id, plain);
}

std::vector<std::string> AccountAdmin::freshRecoveryCodes()
{
    std::vector<std::string> out;

    for (int i = 0; i < 10; ++i)
    {
        const std::string lower = base::Text::lower(base::Base32::encode(base::Crypto::randomBytes(10)));

        out.push_back(lower.substr(0, 4) + "-" + lower.substr(4, 4) + "-" + lower.substr(8, 4) + "-" +
                      lower.substr(12, 4));
    }

    return out;
}

std::string AccountAdmin::plainRecoveryCode(const std::string& typed)
{
    const auto raw = typed.size() > 40 ? std::nullopt : base::Base32::decode(typed);

    return raw && raw->size() == 10 ? base::Text::lower(base::Base32::encode(*raw)) : std::string();
}

} // namespace updraft::accounts
