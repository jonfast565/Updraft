// +--------------------------------------------------------------------------------------------------+
// | File:        SsoSignIn.h                                                                         |
// | Description: Sign-in through a company's OpenID Connect provider: the authorization code flow    |
// |              with PKCE, as RFC 8252 describes for native apps.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/AccountAdmin.h"
#include "updraft/accounts/OidcProvider.h"
#include "updraft/accounts/RateLimiter.h"
#include "updraft/accounts/SignInMethod.h"
#include "updraft/accounts/Waiting.h"
#include "updraft/accounts/WorkQueue.h"
#include "updraft/base/Result.h"

#include <cstdint>
#include <functional>
#include <string>

namespace updraft::accounts
{

// Sign-in through a company's OpenID Connect provider: the authorization code flow with PKCE, as RFC 8252 describes for
// native apps. The program the person uses (the console, updraftctl) makes a secret verifier and listens on loopback:
//
//   start   {"challenge", "redirect_uri"}  -> {"url", "state"}; the program opens the url in the system browser
//   finish  {"state", "code", "verifier"}  -> a session
//
// The server redeems the code: a client secret stays on it, and the ID token comes to it straight from the provider.
// The verifier ties the two: only the program that started a sign-in can finish it, so a code seen in a browser's
// history or sent to someone is worth nothing. A state works once and for ten minutes.
//
// A sign-in is also tied to this server's address (SsoConfig::publicUrl), or another fleet server that someone signs in
// to could pass the steps on to this one and keep the session:
//   - the redirect is http://127.0.0.1:<port>/callback/<tag of the address the program talks to>. The provider sends
//     the browser only where the request said, and gives tokens only for that same redirect, so a code meant for this
//     server never reaches a program that talks to another;
//   - the verifier ends in the digest of that address, so one made for another server is refused here.
class UPDRAFT_ACCOUNTS_EXPORT SsoSignIn : public SignInMethod
{
public:
    SsoSignIn(SsoConfig config, OidcProvider::Fetch fetch, AccountStore& store, AccountAdmin& admin,
              Exclusive exclusive, std::function<std::int64_t()> now, RateLimiter::Clock clock);

    const char* name() const override { return "sso"; }

    const SsoConfig& config() const { return m_provider.config(); }

    struct Started
    {
        Outcome outcome = Outcome::Unavailable;
        std::string message;
        std::string url;
        std::string state;
    };
    // Page: the sign-in page of this server is the program (AI clients, /mcp). It holds the verifier, and the answer
    // goes to SsoConfig::pageRedirect(). Only the server itself says so, never a request.
    enum class Way
    {
        Program,
        Page
    };
    void start(Attempt attempt, std::function<void(Started)> done, Way way = Way::Program);
    void verify(Attempt attempt, Done done) override; // finish

    // Asks the provider about a session's person again. Ok: `refresh` is the token to keep. Refused: the session ends.
    void renew(const Session& s, const Account& a, std::string refreshToken, Done done);
    void revoke(std::string refreshToken, const std::string& network);

    std::string signOutUrl() const { return m_provider.signOutUrl(); }

private:
    struct Pending
    {
        std::string nonce;
        std::string challenge;
        std::string redirect;
        std::string network;
        std::string site;
        std::int64_t until = 0;
        int wrong = 0;
    };

    static constexpr std::int64_t kPendingLife = 600;

    static SignInMethod::Result busy();
    static SignInMethod::Result refused(std::string message, std::string detail);

    std::string checkStart(const base::Json& body, Way way) const;
    // Why a session ends after its renewal, "" when it goes on. An account takes the role that the provider gives now.
    std::string whyEnded(const Session& s, const Account& a, const OidcProvider::Tokens& renewed);
    Result admit(const OidcProvider::Tokens& t);
    Result provision(const std::string& subject, const base::Json& claims, Role role);
    std::string freeName(const base::Json& claims) const;

    AccountStore& m_store;
    AccountAdmin& m_admin;
    Exclusive m_exclusive;
    std::function<std::int64_t()> m_now;
    RateLimiter m_limits;
    OidcProvider m_provider;
    Waiting<Pending> m_pending
    {
        {
            .perNetwork = 5,
            .perSite = 20,
            .most = 500
        }
    }; // by the hash of the state
    WorkQueue m_queue
    {
        {
            .threads = 2,
            .queued = 32,
            .perKey = 4,
            .perSite = 8,
            .reserved = 8
        }
    }; // last: its workers use the rest
};

} // namespace updraft::accounts
