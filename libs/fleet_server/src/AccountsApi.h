// +--------------------------------------------------------------------------------------------------+
// | File:        AccountsApi.h                                                                       |
// | Description: The fleet server's front door: every /admin/ request passes admit() before a        |
// |              handler sees it, checked against accounts::EndpointTable.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AccessKeysApi.h"
#include "AccountAdminApi.h"
#include "AccountParts.h"
#include "AccountsOptions.h"
#include "Caller.h"
#include "Callers.h"
#include "ClientGrants.h"
#include "MayApprove.h"
#include "OwnAccountApi.h"
#include "SignIns.h"

#include "updraft/accounts/AccessKeyStore.h"
#include "updraft/accounts/AccountAdmin.h"
#include "updraft/accounts/AccountStore.h"
#include "updraft/accounts/Endpoint.h"
#include "updraft/accounts/PasswordSignIn.h"
#include "updraft/accounts/SignInGuard.h"
#include "updraft/accounts/SsoSignIn.h"
#include "updraft/db/Database.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

// The fleet server's front door: every /admin/ request passes admit() before a handler sees it, checked against
// accounts::EndpointTable. It answers the sign-in, session, account and settings endpoints itself:
//
//   GET  /admin/sign-in                     {"password": bool, "sso": {"name"} | null}     (open)
//   POST /admin/session                     {"user", "password", "device"?, "client"?} -> a session, or
//   {"code_required", "challenge"} POST /admin/session/code                {"challenge", "code"}                     ->
//   a session (a code or a recovery code) POST /admin/session/sso/start|finish    see accounts::SsoSignIn
//   POST /admin/session/renew               asks the company's provider again          -> {"renew_in"}
//   GET|DELETE /admin/session               who is signed in; sign out                 -> {"sign_out_url"?}
//   POST /admin/session/password            {"current", "new"}: ends every session     -> a new session
//   POST /admin/session/confirm             {"code"}: a second factor for the next 15 minutes, for whatever makes the
//   server sign POST /admin/session/two-factor[/confirm|/remove|/recovery-codes], PUT /admin/session/operator-key
//   GET|POST /admin/access-keys, DELETE /admin/access-keys/<id>: {"password", "name", "scopes": ["read"], "days"} ->
//   {"id", "key"}, shown this once GET  /admin/session/all, DELETE /admin/session/all/<id>
//   GET|POST /admin/accounts, PUT /admin/accounts/<id> (one change), POST
//   /admin/accounts/<id>/password|reset-two-factor|link, GET  /admin/accounts/<id>/sessions, DELETE
//   //admin/accounts/<id>/sessions/<id>, GET|PUT /admin/settings
//
// A session is {"token", "device"?, "user", "role", "owes", "renew_in", ...}; the token goes in "Authorization:
// Bearer". Signing in decides who may use this API. Agents go by signatures and never see an account, a role or a
// session; what a sign-in can cause is a signature by the server's own account (ServerApprover).
//
// Not thread-safe: everything runs inside the server's lock (Exclusive), the workers' last steps too.
class AccountsApi
{
public:
    using Request = updraft::http::Request;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Options = AccountsOptions;
    using Unsure = Callers::Unsure;
    static constexpr std::int64_t kFresh = Callers::kFresh;
    static constexpr int kWrongCodes = OwnAccountApi::kWrongCodes;

    AccountsApi(updraft::db::Database& db, Options o, updraft::accounts::SignInMethod::Exclusive exclusive);
    bool start(std::string* err);

    // True: the caller may, and the handler goes on. False: it was answered here.
    bool admit(const ResponderPtr& s, const Request& r) { return admit(s, r, whoIs(r)); }

    bool admit(const ResponderPtr& s, const Request& r,
               const Caller& c); // `c`: from whoIs() or program(), for this very request
    // Why a program with this key may not use that endpoint, "" = it may.
    static std::string programProblem(const updraft::accounts::Endpoint& e, const Caller& c);
    void record(const std::string& kind, const Request& r, const std::string& subject, const std::string& detail) const;

    // Who asks, and what they may (Callers.h).
    Caller whoIs(const Request& r) const { return m_callers.whoIs(r); }

    Caller program(const Request& r) const { return m_callers.program(r); }

    Caller personFor(const std::string& token) const { return m_callers.personFor(token); }

    bool safeChannel(const Request& r) const { return m_callers.safeChannel(r); }

    bool stillAllowed(updraft::accounts::Role role, const std::string& account, const std::string& session) const
    {
        return m_callers.stillAllowed(role, account, session);
    }

    MayApprove mayApprove(const Caller& c) const { return m_callers.mayApprove(c); }

    std::optional<Unsure> unsure(const Caller& c) const { return m_callers.unsure(c); }

    // For the pages on which programs connect.
    SignIns& signIns() { return m_signIns; }

    const updraft::accounts::SsoConfig* company() const { return m_sso ? &m_sso->config() : nullptr; }

    bool companyOnly() const { return m_sso && m_admin.ssoOnly(); }

    ClientGrants& clients() { return m_clients; }

    updraft::accounts::AccountStore& store() { return m_store; }

private:
    using Json = updraft::base::Json;
    using Account = updraft::accounts::Account;
    using Handler = void (*)(AccountsApi& self, const ResponderPtr&, const Request&, const Caller&);

    // One entry of handlers(): which of the parts below answers, and with what.
    template <auto Part, auto Function>
    static void pass(AccountsApi& self, const ResponderPtr& s, const Request& r, const Caller& c)
    {
        ((self.*Part).*Function)(s, r, c);
    }

    static const std::map<std::string, Handler>& handlers();
    bool allowed(const ResponderPtr& responder, const Request& request, const updraft::accounts::Endpoint& endpoint,
                 const Caller& caller) const;
    // The parts of allowed(): what needs no sign-in, and what needs a role.
    bool openAllowed(const ResponderPtr& responder, const Request& request) const;
    bool roleAllowed(const ResponderPtr& responder, const Request& request, const updraft::accounts::Endpoint& endpoint,
                     const Caller& caller) const;
    bool programAllowed(const ResponderPtr& s, const Request& r, const updraft::accounts::Endpoint& e,
                        const Caller& c) const;

    Options m_opt;
    updraft::accounts::AccountStore m_store;
    updraft::accounts::AccessKeyStore m_keys;
    updraft::accounts::AccountAdmin m_admin;
    updraft::accounts::SignInGuard m_guard;
    ClientGrants m_clients;
    AccountParts m_parts;
    Callers m_callers;
    SignIns m_signIns;
    OwnAccountApi m_own;
    AccessKeysApi m_accessKeys;
    AccountAdminApi m_people;
    // The two ways in; last, as their workers use the rest.
    std::unique_ptr<updraft::accounts::PasswordSignIn> m_password;
    std::unique_ptr<updraft::accounts::SsoSignIn> m_sso; // null without a provider
};
