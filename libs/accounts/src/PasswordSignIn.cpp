#include "updraft/accounts/PasswordSignIn.h"

#include "updraft/accounts/AccountRules.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Secret.h"

namespace updraft::accounts
{

using base::PasswordHash;

PasswordSignIn::PasswordSignIn(AccountStore& store, SignInGuard& guard, Exclusive exclusive,
                               std::function<std::int64_t()> now, PasswordHash::Cost cost)
    : m_store(store),
      m_guard(guard),
      m_exclusive(std::move(exclusive)),
      m_now(std::move(now)),
      m_cost(cost),
      m_nobody(PasswordHash::make(base::Crypto::randomBytes(32), cost))
{}

SignInMethod::Result PasswordSignIn::busy()
{
    return
    {
        .outcome = SignInMethod::Outcome::Busy,
        .message = "The server is busy. Try again in a moment."
    };
}

SignInMethod::Result PasswordSignIn::tooMany(std::chrono::seconds wait)
{
    return
    {
        .outcome = SignInMethod::Outcome::TooMany,
        .message = "Too many tries. Wait a moment and try again.",
        .detail = "too many tries",
        .wait = wait
    };
}

void PasswordSignIn::verify(Attempt attempt, Done done)
{
    const std::string typed = attempt.body["password"].asString();
    const std::string user = AccountRules::userName(attempt.body["user"].asString());

    if (typed.empty() || typed.size() > AccountRules::kMaxPassword)
    {
        return done(
        {
            .outcome = Outcome::BadRequest,
            .message = "Enter a user name and a password."
        });
    }

    const auto account = user.empty() ? std::nullopt : m_store.byName(user);
    const std::string device =
        account ? m_store.deviceOf(account->id, attempt.body["device"].asString(), m_now()) : std::string();
    const auto ticket = m_guard.password({ user, attempt.network, device, attempt.site });

    if (!ticket.allowed)
    {
        return done(tooMany(ticket.wait));
    }

    const bool usable = account && account->enabled && !account->password.empty();

    Result right
    {
        .outcome = usable ? Outcome::Ok : Outcome::Refused,
        .account = usable ? account->id : std::string(),
        .subject = account ? account->name : std::string(),
        .device = device
    };

    const std::string wrong = !account            ? "unknown user name"
                              : !account->enabled ? "account is disabled"
                                                  : "wrong password";
    const WorkQueue::From from =
        device.empty() ? WorkQueue::From{ attempt.network, attempt.site } : WorkQueue::From{ device, {}, true };

    run(ticket, from, usable ? account->password : m_nobody, AccountRules::normalPassword(typed), std::move(right),
        wrong, std::move(done));
}

void PasswordSignIn::recheck(const Account& a, const std::string& password, const std::string& network, Done done)
{
    if (a.password.empty() || password.empty() || password.size() > AccountRules::kMaxPassword)
    {
        return done(
        {
            .outcome = Outcome::Refused,
            .message = "Enter your current password.",
            .subject = a.name,
            .detail = "wrong password"
        });
    }

    const auto ticket =
        m_guard.password({ "again " + a.id, network, "again " + a.id }); // an allowance of its own: they are signed in

    if (!ticket.allowed)
    {
        return done(tooMany(ticket.wait));
    }

    run(ticket, { a.id, {}, true }, a.password, AccountRules::normalPassword(password),
        {
            .outcome = Outcome::Ok,
            .account = a.id,
            .subject = a.name
        }, "wrong password", std::move(done));
}

// The Argon2 run on the worker; its answer inside Exclusive. A hash made with older settings is replaced on the way.
void PasswordSignIn::run(const SignInGuard::Ticket& ticket, const WorkQueue::From& from, std::string hash,
                         std::string password, Result ifRight, std::string wrong, Done done)
{
    auto job = [this, ticket, hash = std::move(hash), password = std::move(password), right = std::move(ifRight),
                wrong = std::move(wrong), done]() mutable
    {
        const bool matches = PasswordHash::matches(hash, password) && right.outcome == Outcome::Ok;
        const std::string better =
            matches && PasswordHash::outdated(hash, m_cost) ? PasswordHash::make(password, m_cost) : std::string();

        base::Secret::wipe(password);

        const auto refuseOrSignIn = [&]
        {
            if (!matches)
            {
                return done(
                {
                    .outcome = Outcome::Refused,
                    .message = "The user name or password is wrong.",
                    .subject = right.subject,
                    .detail = wrong
                });
            }

            const auto now = m_store.byId(right.account);
            if (!now || !now->enabled || now->password != hash) // changed while the worker ran
            {
                return done(
                {
                    .outcome = Outcome::Refused,
                    .message = "The user name or password is wrong.",
                    .subject = right.subject,
                    .detail = "account changed"
                });
            }

            m_guard.succeeded(ticket);

            if (!better.empty())
            {
                m_store.rehashed(right.account, hash, better);
            }

            done(right);
        };

        m_exclusive(refuseOrSignIn);
    };

    if (m_queue.post(from, std::move(job)))
    {
        return;
    }

    m_guard.succeeded(ticket); // nothing was tried
    done(busy());
}

bool PasswordSignIn::hash(const std::string& by, std::string password, std::function<void(std::string)> done)
{
    auto body = [this, password = AccountRules::normalPassword(password), done = std::move(done)]() mutable
    {
        const std::string hash = PasswordHash::make(password, m_cost);

        base::Secret::wipe(password);

        const auto finishRefused = [&]
        {
            done(hash);
        };

        m_exclusive(finishRefused);
    };

    return m_queue.post({ by, {}, true }, std::move(body));
}

} // namespace updraft::accounts
