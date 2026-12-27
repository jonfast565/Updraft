#pragma once
#include "MayApprove.h"
#include "ClientGrants.h"
#include "updraft/accounts/AccessKey.h"
#include "updraft/accounts/AccountAdmin.h"
#include "updraft/accounts/EndpointTable.h"
#include "updraft/accounts/PasswordSignIn.h"
#include "updraft/accounts/SignInGuard.h"
#include "updraft/accounts/SsoSignIn.h"
#include "updraft/httpserver/HttpServer.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>

// Who is making a request.
struct Caller
{
    enum class Kind
    {
        Nobody,
        SharedToken,
        Person,
        Lapsed,
        Program
    }; // Lapsed: a company sign-in the provider must confirm again. Program: with a person's access key or connected by them, at /mcp only
    Kind kind = Kind::Nobody;
    updraft::accounts::Account account; // Person, Lapsed and Program: whose key it is
    updraft::accounts::Session session;
    updraft::accounts::AccessKey key; // Program
    bool client = false;              // Program: connected on the sign-in page (ClientGrants.h), not with an access key
    std::string owes;                 // "password" or "two-factor": what must be settled before anything else

    updraft::accounts::Role role() const
    {
        return kind == Kind::SharedToken ? updraft::accounts::Role::Admin : account.role;
    }

    // Whether they may read what is for operators: script texts, output.
    bool readsScripts() const
    {
        return updraft::accounts::Roles::covers(role(), updraft::accounts::Role::Operator) &&
               (kind != Kind::Program || key.may(updraft::accounts::KeyScope::Private));
    }

    // How an action is attributed: the user name, "alex via key laptop", "alex via client Claude Code (claude.ai)", or "shared admin token".
    std::string label() const
    {
        return kind == Kind::SharedToken ? "shared admin token"
               : kind == Kind::Program   ? account.name + (client ? " via client " : " via key ") + key.name
                                         : account.name;
    }
};

// The fleet server's front door: every /admin/ request passes admit() before a handler sees it, checked against
// accounts::EndpointTable. It answers the sign-in, session, account and settings endpoints itself:
//
//   GET  /admin/sign-in                     {"password": bool, "sso": {"name"} | null}     (open)
//   POST /admin/session                     {"user", "password", "device"?, "client"?} -> a session, or {"code_required", "challenge"}
//   POST /admin/session/code                {"challenge", "code"}                     -> a session (a code or a recovery code)
//   POST /admin/session/sso/start|finish    see accounts::SsoSignIn
//   POST /admin/session/renew               asks the company's provider again          -> {"renew_in"}
//   GET|DELETE /admin/session               who is signed in; sign out                 -> {"sign_out_url"?}
//   POST /admin/session/password            {"current", "new"}: ends every session     -> a new session
//   POST /admin/session/confirm             {"code"}: a second factor for the next 15 minutes, for whatever makes the server sign
//   POST /admin/session/two-factor[/confirm|/remove|/recovery-codes], PUT /admin/session/operator-key
//   GET|POST /admin/access-keys, DELETE /admin/access-keys/<id>: {"password", "name", "scopes": ["read"], "days"} -> {"id", "key"}, shown this once
//   GET  /admin/session/all, DELETE /admin/session/all/<id>
//   GET|POST /admin/accounts, PUT /admin/accounts/<id> (one change), POST /admin/accounts/<id>/password|reset-two-factor|link,
//   GET  /admin/accounts/<id>/sessions, DELETE /admin/accounts/<id>/sessions/<id>, GET|PUT /admin/settings
//
// A session is {"token", "device"?, "user", "role", "owes", "renew_in", ...}; the token goes in "Authorization: Bearer".
// Signing in decides who may use this API. Agents go by signatures and never see an account, a role or a session;
// what a sign-in can cause is a signature by the server's own account (ServerApprover).
//
// Not thread-safe: everything runs inside the server's lock (Exclusive), the workers' last steps too.
class AccountsApi
{
public:
    using Request = updraft::http::Request;
    using ResponderPtr = updraft::http::ResponderPtr;

    struct Options
    {
        std::string adminToken; // the shared one; "" = none
        bool https = false;     // else sign-in and sessions work from this machine only
        bool mcp = false;       // filled in by the server: whether /mcp is there, for whoever makes a key
        std::string signInAt;   // the same: the address of /mcp that programs can sign in to, "" = only with a key
        std::optional<updraft::accounts::SsoConfig> sso;
        updraft::accounts::AccountEventSink events; // sign-ins, failures, changes
        std::function<void(const Request&, bool signedIn, const std::string& why)>
            refused; // turned away: not signed in, or not that role
        updraft::base::PasswordHash::Cost passwordCost;
        std::int64_t idleSeconds = 12 * 3600, absoluteSeconds = 7 * 24 * 3600;
        // tests
        std::function<std::int64_t()> now; // Unix seconds
        updraft::accounts::RateLimiter::Clock clock;
        updraft::accounts::OidcProvider::Fetch fetch;
    };

    AccountsApi(updraft::db::Database& db, Options o, updraft::accounts::SignInMethod::Exclusive exclusive);
    bool start(std::string* err);

    // True: the caller may, and the handler goes on. False: it was answered here.
    bool admit(const ResponderPtr& s, const Request& r) { return admit(s, r, whoIs(r)); }

    bool admit(const ResponderPtr& s, const Request& r,
               const Caller& c); // `c`: from whoIs() or program(), for this very request
    // The one place that says who is making a request; for attribution and for anything derived from a session.
    Caller whoIs(const Request& r) const;
    // Whose access key or connection a program shows. Nowhere but at /mcp: whoIs() knows neither, and this knows no session and no shared token.
    Caller program(const Request& r) const;
    // Why a program with this key may not use that endpoint, "" = it may.
    static std::string programProblem(const updraft::accounts::Endpoint& e, const Caller& c);

    bool safeChannel(const Request& r) const { return (m_opt.https || r.peer.loopback) && !r.openBefore; }

    // Whether whoever made something earlier may still use it: a session that goes on, of an account with that role or more,
    // or (both "") the shared token.
    bool stillAllowed(updraft::accounts::Role role, const std::string& account, const std::string& session) const;
    void record(const std::string& kind, const Request& r, const std::string& subject, const std::string& detail) const;

    // Whether this caller may cause a signature of the server (Access::Approving), for what is only sometimes that.
    MayApprove mayApprove(const Caller& c) const;

    // A signature needs a second factor, shown within kFresh. A program's key had its own yes when it was made.
    struct Unsure
    {
        std::string message;
        updraft::base::Json extra = updraft::base::Json::Object();
    }; // extra: "confirm": true = a code is enough, "set_up": true = there is no factor

    std::optional<Unsure> unsure(const Caller& c) const;
    static constexpr std::int64_t kFresh = 15 * 60;
    static constexpr int kWrongCodes = 5; // in a row, and the session ends: a stolen one is not for guessing

    updraft::accounts::AccountStore& store() { return m_store; }

    // ---- for the sign-in page of programs (OAuthDoor.h) ----
    Caller personFor(const std::string& token) const; // whose session that is

    const updraft::accounts::SsoConfig* company() const { return m_sso ? &m_sso->config() : nullptr; }

    bool companyOnly() const { return m_sso && m_admin.ssoOnly(); }

    void startCompany(const Request& r, const std::string& challenge,
                      std::function<void(updraft::accounts::SsoSignIn::Started)> done);
    std::string
    connectProblem(const std::string& token) const; // why whoever just signed in can't connect a program, "" = they can
    // Ends that session and hands its place to a program.
    ClientGrants::Allowed connect(const std::string& token, const ClientGrants::Asked& asked,
                                  const std::string& address);
    void closeSession(const std::string& token, const std::string& network); // as signing out does

    ClientGrants& clients() { return m_clients; }

private:
    std::string owedBy(const updraft::accounts::Account& a)
        const; // what a password sign-in must do first: "password", "two-factor" or nothing
    using Json = updraft::base::Json;
    using Account = updraft::accounts::Account;
    using SignInMethod = updraft::accounts::SignInMethod;
    using Handler = void (AccountsApi::*)(const ResponderPtr&, const Request&, const Caller&);

    struct Challenge
    {
        std::string account, device, network, client;
        std::string row; // its row in auth_sessions: gone when the account's sessions were ended meanwhile
        std::uint64_t order = 0;
        std::int64_t until = 0;
        int tries = 0;
    };

    static const std::map<std::string, Handler>& handlers();
    static void refuse(const ResponderPtr& s, int status, const std::string& message, Json extra = Json::Object());
    static void done(const ResponderPtr& s, Json body = Json::Object());
    static void settle(const ResponderPtr& s, const std::string& why,
                       Json body = Json::Object()); // "" = done, else 409

    static updraft::accounts::AccountAdmin::By by(const Request& r, const Caller& c)
    {
        return { c.label(), r.client.address };
    }

    static std::string providerToken(const updraft::accounts::Session& session,
                                     const std::string& token); // the company's refresh token of a session, "" = none
    static std::string idIn(const Request& r, std::size_t segment);
    static std::string clientLabel(const Json& body);

    bool allowed(const ResponderPtr& s, const Request& r, const updraft::accounts::Endpoint& e, const Caller& c) const;
    bool stillAdmin(const Request& r) const;      // after a worker ran: the session may have ended meanwhile
    bool passwordAllowed(const Account& a) const; // under company sign-in only

    void signInOptions(const ResponderPtr& s, const Request& r, const Caller& c);
    void signIn(const ResponderPtr& s, const Request& r, const Caller& c);
    void signInCode(const ResponderPtr& s, const Request& r, const Caller& c);
    void ssoStart(const ResponderPtr& s, const Request& r, const Caller& c);
    void ssoFinish(const ResponderPtr& s, const Request& r, const Caller& c);
    void renew(const ResponderPtr& s, const Request& r, const Caller& c);
    void signOut(const ResponderPtr& s, const Request& r, const Caller& c);
    void whoAmI(const ResponderPtr& s, const Request& r, const Caller& c);
    void changePassword(const ResponderPtr& s, const Request& r, const Caller& c);
    void confirm(const ResponderPtr& s, const Request& r, const Caller& c);
    // Answers when somebody who is not sure enough would let another person sign.
    bool sure(const ResponderPtr& s, const Caller& c) const;
    void confirmedNow(const std::string& session);
    bool loosens(const std::map<std::string, bool>& settings) const; // one of them lets more in than now
    void beginSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c);
    void confirmSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c);
    void removeSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c);
    void freshRecoveryCodes(const ResponderPtr& s, const Request& r, const Caller& c);
    void setOwnKey(const ResponderPtr& s, const Request& r, const Caller& c);
    void accessKeys(const ResponderPtr& s, const Request& r, const Caller& c);
    void makeAccessKey(const ResponderPtr& s, const Request& r, const Caller& c);
    Json clientJson(const updraft::accounts::ClientGrant& g, const Caller& c) const;
    bool endClient(const std::string& id, const Request& r, const Caller& c);
    void endAccessKey(const ResponderPtr& s, const Request& r, const Caller& c);
    std::string keyProblem(const Json& body, const Account& a,
                           updraft::accounts::AccessKey* k) const; // "" and *k, or why there is none
    bool programAllowed(const ResponderPtr& s, const Request& r, const updraft::accounts::Endpoint& e,
                        const Caller& c) const;
    void ownSessions(const ResponderPtr& s, const Request& r, const Caller& c);
    void endOwnSession(const ResponderPtr& s, const Request& r, const Caller& c);
    void listAccounts(const ResponderPtr& s, const Request& r, const Caller& c);
    void createAccount(const ResponderPtr& s, const Request& r, const Caller& c);
    void changeAccount(const ResponderPtr& s, const Request& r, const Caller& c);
    void resetPassword(const ResponderPtr& s, const Request& r, const Caller& c);
    void resetSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c);
    void linkAccount(const ResponderPtr& s, const Request& r, const Caller& c);
    void accountSessions(const ResponderPtr& s, const Request& r, const Caller& c);
    void endAccountSession(const ResponderPtr& s, const Request& r, const Caller& c);
    void settings(const ResponderPtr& s, const Request& r, const Caller& c);
    void changeSettings(const ResponderPtr& s, const Request& r, const Caller& c);

    void signInWith(SignInMethod& method, const ResponderPtr& s, const Request& r);
    void answered(SignInMethod& method, const SignInMethod::Result& result, const ResponderPtr& s, const Request& r);
    static void failed(const ResponderPtr& s, const SignInMethod::Result& result);
    void dropOldestChallenge(const std::string& account);
    void challenge(const Account& a, const SignInMethod::Result& result, const ResponderPtr& s, const Request& r);
    void openSession(const Account& a, const std::string& method, const SignInMethod::Result& result,
                     const std::string& client, const ResponderPtr& s, const Request& r, Json extra = Json::Object());
    // After a change that ended every session: a new one of the same kind, no longer and no stronger than the one before.
    void replaceSession(const Caller& before, const std::string& detail, const ResponderPtr& s, const Request& r);
    // A refused try. Anyone can cause any number of them, so only some are recorded one by one and the rest as a count.
    void refusedTry(const std::string& actor, const std::string& subject, const std::string& detail, const Request& r,
                    bool countOnly = false);
    void recordUncounted();
    Json describe(const Caller& c) const;
    static Json accountJson(const Account& a);
    Json sessionsJson(const std::string& account, const std::string& current) const;
    // The current password, then `then`, still inside the lock; a wrong one is answered here.
    void withPassword(const ResponderPtr& s, const Request& r, const Caller& c, const char* field,
                      std::function<void(const Json& body, const Account& a)> then);
    // An authenticator or recovery code of `a`, used up when right; "" or the message.
    std::string useCode(const Account& a, const std::string& typed, const std::string& device, const Request& r,
                        bool recoveryToo, std::string* detail);

    Options m_opt;
    updraft::accounts::AccountStore m_store;
    updraft::accounts::AccessKeyStore m_keys;
    updraft::accounts::AccountAdmin m_admin;
    updraft::accounts::SignInGuard m_guard;
    std::map<std::string, Challenge> m_challenges; // by the hash of the challenge
    std::uint64_t m_challengesMade = 0;
    updraft::accounts::RateLimiter m_logLimits;
    std::uint64_t m_unrecorded = 0; // refused tries since the last count
    std::int64_t m_countAt = 0;
    std::map<std::string, int> m_wrong;              // session -> wrong codes in a row
    std::map<std::string, std::int64_t> m_confirmed; // session -> when a code was shown; a restart asks again
    std::set<std::string> m_renewing;                // sessions being renewed
    ClientGrants m_clients;
    // The two ways in; last, as their workers use the rest.
    std::unique_ptr<updraft::accounts::PasswordSignIn> m_password;
    std::unique_ptr<updraft::accounts::SsoSignIn> m_sso; // null without a provider
};
