// +--------------------------------------------------------------------------------------------------+
// | File:        SignIns.h                                                                           |
// | Description: Signing in and out: by password or through the company, the code that may be owed   |
// |              after it, and the sessions that come of it, with their renewal.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AccountParts.h"
#include "Callers.h"
#include "ClientGrants.h"

#include "updraft/base/Json.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>

// Signing in and out: by password or through the company, the code that may be owed after it, and the sessions that
// come of it, with their renewal. Also the pages on which a program connects (OAuthDoor).
class SignIns
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;
    using Account = updraft::accounts::Account;

    explicit SignIns(const AccountParts& parts, Callers& callers)
        : m_parts(parts),
          m_callers(callers),
          m_logLimits(parts.opt.clock)
    {}

    void signInOptions(const ResponderPtr& s, const Request& r, const Caller& c);
    void signIn(const ResponderPtr& s, const Request& r, const Caller& c);
    void signInCode(const ResponderPtr& s, const Request& r, const Caller& c);
    void ssoStart(const ResponderPtr& s, const Request& r, const Caller& c);
    void ssoFinish(const ResponderPtr& s, const Request& r, const Caller& c);
    void renew(const ResponderPtr& s, const Request& r, const Caller& c);
    void signOut(const ResponderPtr& s, const Request& r, const Caller& c);
    void whoAmI(const ResponderPtr& s, const Request& r, const Caller& c);

    void startCompany(const Request& r, const std::string& challenge,
                      std::function<void(updraft::accounts::SsoSignIn::Started)> done);
    std::string
    connectProblem(const std::string& token) const; // why whoever just signed in can't connect a program, "" = they can
    // Ends that session and hands its place to a program.
    ClientGrants::Allowed connect(const std::string& token, const ClientGrants::Asked& asked,
                                  const std::string& address);
    void closeSession(const std::string& token, const std::string& network); // as signing out does

    // For what a signed-in person changes about their account.
    // The current password, then `then`, still inside the lock; a wrong one is answered here.
    void withPassword(const ResponderPtr& s, const Request& r, const Caller& c, const char* field,
                      std::function<void(const Json& body, const Account& a)> then);
    // An authenticator or recovery code of `a`, used up when right; "" or the message.
    std::string useCode(const Account& a, const std::string& typed, const std::string& device, const Request& r,
                        bool recoveryToo, std::string* detail);
    // After a change that ended every session: a new one of the same kind, no longer and no stronger than the one
    // before.
    void replaceSession(const Caller& before, const std::string& detail, const ResponderPtr& s, const Request& r);
    // A refused try. Anyone can cause any number of them, so only some are recorded one by one and the rest as a count.
    void refusedTry(const std::string& actor, const std::string& subject, const std::string& detail, const Request& r,
                    bool countOnly = false);

    void countRefused(); // now and then: what refusedTry() only counted

    bool isRenewing(const std::string& session) const { return m_renewing.contains(session); }

private:
    using SignInMethod = updraft::accounts::SignInMethod;

    struct Challenge
    {
        std::string account;
        std::string device;
        std::string network;
        std::string client;
        std::string row; // its row in auth_sessions: gone when the account's sessions were ended meanwhile
        std::uint64_t order = 0;
        std::int64_t until = 0;
        int tries = 0;
    };

    static std::string providerToken(const updraft::accounts::Session& session,
                                     const std::string& token); // the company's refresh token of a session, "" = none
    void signInWith(SignInMethod& method, const ResponderPtr& s, const Request& r);
    void answered(SignInMethod& method, const SignInMethod::Result& result, const ResponderPtr& s, const Request& r);
    static void failed(const ResponderPtr& s, const SignInMethod::Result& result);
    void dropOldestChallenge(const std::string& account);
    void challenge(const Account& a, const SignInMethod::Result& result, const ResponderPtr& s, const Request& r);
    void openSession(const Account& a, const std::string& method, const SignInMethod::Result& result,
                     const std::string& client, const ResponderPtr& s, const Request& r, Json extra = Json::Object());
    void recordUncounted();
    Json describe(const Caller& c) const;

    const AccountParts& m_parts;
    Callers& m_callers;
    std::map<std::string, Challenge> m_challenges; // by the hash of the challenge
    std::uint64_t m_challengesMade = 0;
    updraft::accounts::RateLimiter m_logLimits;
    std::uint64_t m_unrecorded = 0; // refused tries since the last count
    std::int64_t m_countAt = 0;
    std::set<std::string> m_renewing; // sessions being renewed
};
