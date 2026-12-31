#include "OwnAccountApi.h"

#include "Asked.h"
#include "Replies.h"
#include "updraft/accounts/AccountRules.h"
#include "updraft/base/Base32.h"
#include "updraft/base/Totp.h"

using namespace updraft::accounts;
using updraft::base::Json;
using updraft::base::Totp;

void OwnAccountApi::confirm(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (!c.account.secondFactor())
    {
        return Replies::refuse(s, 409, "There is no second factor to confirm. Set one up under My account.",
                               Json().set("set_up", true));
    }

    std::string detail;

    if (const std::string why = m_signIns.useCode(c.account, Asked::body(r)["code"].asString(),
                                                  "session " + c.session.id, r, true, &detail);
        !why.empty())
    {
        m_signIns.refusedTry(c.account.name, c.account.name, "code asked again: " + detail, r);

        if (++m_wrong[c.session.id] < kWrongCodes)
        {
            return Replies::refuse(s, 400, why);
        }

        m_wrong.erase(c.session.id);
        m_parts.store.endSession(c.account.id, c.session.id);
        m_parts.admin.record("session-ended", Asked::by(r, c), c.account.name, "too many wrong codes");
        return Replies::refuse(s, 401, "Too many wrong codes. Sign in again.");
    }

    m_wrong.erase(c.session.id);
    m_callers.confirmedNow(c.session.id);
    m_parts.admin.record("confirmed", Asked::by(r, c), c.account.name, detail);
    Replies::done(s);
}

void OwnAccountApi::changePassword(const ResponderPtr& s, const Request& r, const Caller& c)
{
    const Json body = Asked::body(r);
    const std::string fresh = AccountRules::normalPassword(body["new"].asString());

    if (const std::string why = AccountRules::checkPassword(fresh, c.account.name); !why.empty())
    {
        return Replies::refuse(s, 400, why);
    }

    if (body["new"].asString() == body["current"].asString())
    {
        return Replies::refuse(s, 400, "the new password is the old one");
    }

    auto then = [this, s, r, c, fresh](const Json&, const Account& a)
    {
        auto done = [this, s, r, c, id = a.id](const std::string& hash)
        {
            const Caller now = m_callers.whoIs(r); // as it is by now: a renewal may have changed it

            if (now.kind != Caller::Kind::Person || now.session.id != c.session.id)
            {
                return Replies::refuse(s, 401, "sign in first (or the session has ended)");
            }

            if (m_signIns.isRenewing(now.session.id))
            {
                return Replies::refuse(s, 503, "Your company sign-in is being renewed. Try again in a moment.");
            }

            if (const std::string why = m_parts.admin.setPassword(id, hash, false, Asked::by(r, c)); !why.empty())
            {
                return Replies::refuse(s, 409, why);
            }

            m_signIns.replaceSession(now, "after a password change", s, r);
        };

        const bool taken = m_parts.password->hash(c.account.id, fresh, std::move(done));
        if (!taken)
        {
            Replies::refuse(s, 503, "The server is busy. Try again in a moment.");
        }
    };

    m_signIns.withPassword(s, r, c, "current", std::move(then));
}

void OwnAccountApi::beginSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c)
{
    auto then = [this, s](const Json&, const Account& a)
    {
        const std::string secret = Totp::newSecret();

        if (const std::string why = m_parts.admin.startSecondFactor(a.id, secret); !why.empty())
        {
            return Replies::refuse(s, 409, why);
        }

        Replies::done(s, Json()
                             .set("secret", updraft::base::Base32::encode(secret))
                             .set("uri", Totp::uri(secret, "Updraft Fleet", a.name)));
    };

    m_signIns.withPassword(s, r, c, "password", std::move(then));
}

void OwnAccountApi::confirmSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (c.account.totpSecret.empty() || c.account.totpConfirmed)
    {
        return Replies::refuse(s, 409, "Start setting up the second factor first.");
    }

    std::string detail;
    if (const std::string why = m_signIns.useCode(c.account, Asked::body(r)["code"].asString(), {}, r, false, &detail);
        !why.empty())
    {
        return Replies::refuse(s, 400, why);
    }

    const auto codes = AccountAdmin::freshRecoveryCodes();

    if (const std::string why = m_parts.admin.confirmSecondFactor(c.account.id, codes, c.session.id, Asked::by(r, c));
        !why.empty())
    {
        return Replies::refuse(s, 409, why);
    }

    m_callers.confirmedNow(c.session.id);

    Json list = Json::Array{};

    for (const std::string& code : codes)
    {
        list.push(code);
    }

    Replies::done(s, Json().set("recovery_codes", std::move(list)));
}

void OwnAccountApi::removeSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (m_parts.admin.secondFactorRequired(c.account.role))
    {
        return Replies::refuse(s, 409, "The owner requires a second factor for your role.");
    }

    auto then = [this, s, r, c](const Json& body, const Account& a)
    {
        std::string detail;
        const Caller now = m_callers.whoIs(r);

        if (!a.secondFactor())
        {
            return Replies::refuse(s, 409, "There is no second factor to turn off.");
        }

        if (m_signIns.isRenewing(now.session.id))
        {
            return Replies::refuse(s, 503, "Your company sign-in is being renewed. Try again in a moment.");
        }

        if (const std::string why = m_signIns.useCode(a, body["code"].asString(), {}, r, true, &detail); !why.empty())
        {
            return Replies::refuse(s, 400, why);
        }

        if (const std::string why = m_parts.admin.clearSecondFactor(a.id, Asked::by(r, c)); !why.empty())
        {
            return Replies::refuse(s, 409, why);
        }

        m_signIns.replaceSession(now, "after turning the second factor off", s, r);
    };

    m_signIns.withPassword(s, r, c, "password", std::move(then));
}

void OwnAccountApi::freshRecoveryCodes(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (c.account.secondFactor() && !m_callers.sure(s, c))
    {
        return; // or the password alone would make a second factor
    }

    auto then = [this, s, r, c](const Json&, const Account& a)
    {
        const auto codes = AccountAdmin::freshRecoveryCodes();

        if (const std::string why = m_parts.admin.newRecoveryCodes(a.id, codes, Asked::by(r, c)); !why.empty())
        {
            return Replies::refuse(s, 409, why);
        }

        Json list = Json::Array{};

        for (const std::string& code : codes)
        {
            list.push(code);
        }

        Replies::done(s, Json().set("recovery_codes", std::move(list)));
    };

    m_signIns.withPassword(s, r, c, "password", std::move(then));
}

void OwnAccountApi::setOwnKey(const ResponderPtr& s, const Request& r, const Caller& c)
{
    Replies::settle(
        s, m_parts.admin.setOperatorKey(c.account.id, Asked::body(r)["operator_key"].asString(), Asked::by(r, c)));
}

void OwnAccountApi::ownSessions(const ResponderPtr& s, const Request&, const Caller& c)
{
    Replies::done(s, m_callers.sessionsJson(c.account.id, c.session.id));
}

void OwnAccountApi::endOwnSession(const ResponderPtr& s, const Request& r, const Caller& c)
{
    if (!m_parts.store.endSession(c.account.id, Asked::part(r, 4)))
    {
        return Replies::refuse(s, 404, "There is no such session.");
    }

    m_parts.admin.record("session-ended", Asked::by(r, c), c.account.name, "revoked");
    Replies::done(s);
}
