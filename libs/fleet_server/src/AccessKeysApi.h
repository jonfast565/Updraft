// +--------------------------------------------------------------------------------------------------+
// | File:        AccessKeysApi.h                                                                     |
// | Description: Access keys, and the programs that somebody connected: what people let programs do  |
// |              with their account.                                                                 |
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

// Access keys, and the programs that somebody connected: what people let programs do with their account.
class AccessKeysApi
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;
    using Account = updraft::accounts::Account;

    explicit AccessKeysApi(const AccountParts& parts, Callers& callers, SignIns& signIns)
        : m_parts(parts),
          m_callers(callers),
          m_signIns(signIns)
    {}

    void accessKeys(const ResponderPtr& s, const Request& r, const Caller& c);
    void makeAccessKey(const ResponderPtr& s, const Request& r, const Caller& c);
    void endAccessKey(const ResponderPtr& s, const Request& r, const Caller& c);

private:
    Json clientJson(const updraft::accounts::ClientGrant& g, const Caller& c) const;
    bool endClient(const std::string& id, const Request& r, const Caller& c);
    std::string keyProblem(const Json& body, const Account& a,
                           updraft::accounts::AccessKey* k) const; // "" and *k, or why there is none

    const AccountParts& m_parts;
    Callers& m_callers;
    SignIns& m_signIns;
};
