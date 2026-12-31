// +--------------------------------------------------------------------------------------------------+
// | File:        OwnAccountApi.h                                                                     |
// | Description: What people change about their own account: password, second factor, approval key   |
// |              and sessions.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AccountParts.h"
#include "Callers.h"
#include "SignIns.h"

#include "updraft/base/Json.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>

// What people change about their own account: password, second factor, approval key and sessions.
class OwnAccountApi
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;
    using Account = updraft::accounts::Account;

    explicit OwnAccountApi(const AccountParts& parts, Callers& callers, SignIns& signIns)
        : m_parts(parts),
          m_callers(callers),
          m_signIns(signIns)
    {}

    void confirm(const ResponderPtr& s, const Request& r, const Caller& c);
    void changePassword(const ResponderPtr& s, const Request& r, const Caller& c);
    void beginSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c);
    void confirmSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c);
    void removeSecondFactor(const ResponderPtr& s, const Request& r, const Caller& c);
    void freshRecoveryCodes(const ResponderPtr& s, const Request& r, const Caller& c);
    void setOwnKey(const ResponderPtr& s, const Request& r, const Caller& c);
    void ownSessions(const ResponderPtr& s, const Request& r, const Caller& c);
    void endOwnSession(const ResponderPtr& s, const Request& r, const Caller& c);

    static constexpr int kWrongCodes = 5; // in a row, and the session ends: a stolen one is not for guessing

private:
    const AccountParts& m_parts;
    Callers& m_callers;
    SignIns& m_signIns;
    std::map<std::string, int> m_wrong; // session -> wrong codes in a row
};
