// +--------------------------------------------------------------------------------------------------+
// | File:        AccountAdmin.h                                                                      |
// | Description: Changes to accounts and to the sign-in settings, for the admin API and the local    |
// |              command alike.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/AccessKey.h"
#include "updraft/accounts/AccessKeyStore.h"
#include "updraft/accounts/Account.h"
#include "updraft/accounts/AccountEvent.h"
#include "updraft/accounts/AccountStore.h"
#include "updraft/accounts/KeyScope.h"
#include "updraft/accounts/KeyScopes.h"
#include "updraft/accounts/Roles.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace updraft::accounts
{

// Changes to accounts and to the sign-in settings, for the admin API and the local command alike. Every change runs in
// one transaction that first writes a guard row (so the server and the local command take turns, on PostgreSQL too) and
// is undone if it would leave nobody able to administer the server:
//   - once there is an enabled admin with a password, there is always one;
//   - without the shared token, or with company sign-in only, there is one.
class UPDRAFT_ACCOUNTS_EXPORT AccountAdmin
{
public:
    struct By
    {
        // for the record
        std::string actor;
        std::string address;
    };

    AccountAdmin(AccountStore& store, AccountEventSink sink, std::function<std::int64_t()> now = {});

    // Each returns "" or the reason nothing was changed.
    struct NewAccount
    {
        std::string name;
        std::string displayName;
        std::string passwordHash;
        Role role = Role::Viewer;
        bool mustChange = false;
    };

    std::string create(const NewAccount& n, const By& by, std::string* id = nullptr);
    std::string setEnabled(const std::string& id, bool on, const By& by);
    std::string setRole(const std::string& id, Role role, const By& by);
    std::string setDisplayName(const std::string& id, const std::string& name, const By& by);
    std::string setOperatorKey(const std::string& id, const std::string& fingerprint, const By& by);
    // Ends every session of the account. `mustChange`: someone else chose the password.
    std::string setPassword(const std::string& id, const std::string& hash, bool mustChange, const By& by);
    std::string clearSecondFactor(const std::string& id, const By& by);
    std::string startSecondFactor(const std::string& id, const std::string& secret);
    // Turns the pending secret on, with recovery codes; other sessions than `keep` end.
    std::string confirmSecondFactor(const std::string& id, const std::vector<std::string>& recovery,
                                    const std::string& keep, const By& by);
    std::string newRecoveryCodes(const std::string& id, const std::vector<std::string>& recovery, const By& by);
    // Moves the company identity of the account `from` to `id`, and disables `from`. The only way the two ever meet.
    std::string link(const std::string& id, const std::string& from, const By& by);
    std::string unlink(const std::string& id, const By& by);
    // A role that came from the provider's groups.
    std::string setRoleFromProvider(const std::string& id, Role role);

    bool sharedTokenOn() const { return m_store.isOn("shared_token", true, false); }

    bool ssoOnly() const { return m_store.isOn("sso_only", false, true); }

    bool secondFactorRequired(Role r) const
    {
        return m_store.isOn(std::string("require_2fa_") + Roles::name(r), false, true);
    }

    bool accessKeysOn() const
    {
        return m_store.isOn("access_keys", true, false);
    } // of programs: the switch that stops them all

    // Any of shared_token, access_keys, sso_only, require_2fa_viewer|operator|admin; all or none are changed.
    std::string setSettings(const std::map<std::string, bool>& values, const By& by);

    static std::vector<std::string> freshRecoveryCodes(); // ten of xxxx-xxxx-xxxx-xxxx (80 bits each)
    static std::string
    plainRecoveryCode(const std::string& typed); // as hashed: lower case, no dashes or spaces; "" when it is none

    void record(const std::string& kind, const By& by, const std::string& subject, const std::string& detail) const;

private:
    std::string guarded(const std::function<std::string()>& change);
    std::string edit(const std::string& id, const By& by, const std::string& detail,
                     const std::function<std::string(Account&)>& change, bool endSessions = false);
    std::string endAll(const std::string& id,
                       const std::string& keep = {}) const; // its sessions, access keys and connected clients
    std::string broken(bool hadAdmin) const;
    bool keepRecoveryCodes(const std::string& id, const std::vector<std::string>& codes) const;
    int localAdmins() const;

    AccountStore& m_store;
    AccountEventSink m_sink;
    std::function<std::int64_t()> m_now;
};

} // namespace updraft::accounts
