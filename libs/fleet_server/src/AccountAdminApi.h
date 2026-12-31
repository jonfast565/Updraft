// +--------------------------------------------------------------------------------------------------+
// | File:        AccountAdminApi.h                                                                   |
// | Description: What admins change about accounts and how people sign in.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AccountParts.h"
#include "Callers.h"

#include "updraft/base/Json.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>

// What admins change about accounts and how people sign in.
class AccountAdminApi
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;
    using Account = updraft::accounts::Account;

    explicit AccountAdminApi(const AccountParts& parts, Callers& callers)
        : m_parts(parts),
          m_callers(callers)
    {}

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

private:
    static Json accountJson(const Account& a);
    bool loosens(const std::map<std::string, bool>& settings) const; // one of them lets more in than now

    const AccountParts& m_parts;
    Callers& m_callers;
};
