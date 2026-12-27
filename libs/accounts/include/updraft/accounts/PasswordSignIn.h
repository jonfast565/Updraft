// +--------------------------------------------------------------------------------------------------+
// | File:        PasswordSignIn.h                                                                    |
// | Description: Sign-in with a user name and password: {"user", "password", "device"?}.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Account.h"
#include "updraft/accounts/AccountStore.h"
#include "updraft/accounts/SignInGuard.h"
#include "updraft/accounts/SignInMethod.h"
#include "updraft/accounts/WorkQueue.h"
#include "updraft/base/PasswordHash.h"

#include <cstdint>
#include <functional>
#include <string>

namespace updraft::accounts
{

// Sign-in with a user name and password: {"user", "password", "device"?}. An unknown name, a disabled account and a
// wrong password take the same path: one Argon2 run and one answer. The runs happen on a worker, one at a time, and too
// many waiting are turned away.
class UPDRAFT_ACCOUNTS_EXPORT PasswordSignIn : public SignInMethod
{
public:
    PasswordSignIn(AccountStore& store, SignInGuard& guard, Exclusive exclusive, std::function<std::int64_t()> now,
                   base::PasswordHash::Cost cost);

    const char* name() const override { return "password"; }

    void verify(Attempt attempt, Done done) override;

    // The password of someone already signed in, typed again before a change to the account.
    void recheck(const Account& a, const std::string& password, const std::string& network, Done done);
    // The hash of a new password, for the signed-in account `by`; "" when it could not be made. False: too much is
    // waiting (done is not called).
    bool hash(const std::string& by, std::string password, std::function<void(std::string hash)> done);

private:
    static SignInMethod::Result busy();
    static SignInMethod::Result tooMany(std::chrono::seconds wait);

    void run(const SignInGuard::Ticket& ticket, const WorkQueue::From& from, std::string hash, std::string password,
             Result ifRight, std::string wrong, Done done);

    AccountStore& m_store;
    SignInGuard& m_guard;
    Exclusive m_exclusive;
    std::function<std::int64_t()> m_now;
    base::PasswordHash::Cost m_cost;
    std::string m_nobody; // a hash no password matches in practice, for names that do not exist
    WorkQueue m_queue
    {
        {
            .threads = 1,
            .queued = 16,
            .perKey = 4,
            .perSite = 8,
            .reserved = 4
        }
    }; // last: its worker uses the rest
};

} // namespace updraft::accounts
