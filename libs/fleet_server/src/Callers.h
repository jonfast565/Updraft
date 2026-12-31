// +--------------------------------------------------------------------------------------------------+
// | File:        Callers.h                                                                           |
// | Description: Who makes a request, and what that person or program may do now: the one place that |
// |              says so.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AccountParts.h"
#include "Caller.h"
#include "MayApprove.h"

#include "updraft/base/Json.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>

// Who makes a request, and what that person or program may do now: the one place that says so. The rights themselves
// are in accounts::EndpointTable.
class Callers
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;
    using Account = updraft::accounts::Account;

    explicit Callers(const AccountParts& parts)
        : m_parts(parts)
    {}

    // For attribution and for anything derived from a session.
    Caller whoIs(const Request& r) const;
    Caller personFor(const std::string& token) const; // whose session that is
    // Whose access key or connection a program shows. Nowhere but at /mcp: whoIs() knows neither, and this knows no
    // session.
    Caller program(const Request& r) const;

    bool safeChannel(const Request& r) const { return (m_parts.opt.https || r.peer.loopback) && !r.openBefore; }

    // Whether whoever made something earlier may still use it: a session that goes on, of an account with that role or
    // more. What nobody's account made ("") is not allowed.
    bool stillAllowed(updraft::accounts::Role role, const std::string& account, const std::string& session) const;
    bool stillAdmin(const Request& r) const;      // after a worker ran: the session may have ended meanwhile
    bool passwordAllowed(const Account& a) const; // under company sign-in only
    std::string
    owedBy(const Account& a) const; // what a password sign-in must do first: "password", "two-factor" or nothing

    // Whether this caller may cause a signature of the server (Access::Approving), for what is only sometimes that.
    MayApprove mayApprove(const Caller& c) const;

    // A signature needs a second factor, shown within kFresh. A program's key had its own yes when it was made.
    struct Unsure
    {
        std::string message;
        Json extra = Json::Object();
    }; // extra: "confirm": true = a code is enough, "set_up": true = there is no factor

    static constexpr std::int64_t kFresh = 15 * 60;

    std::optional<Unsure> unsure(const Caller& c) const;
    // Answers when somebody who is not sure enough would let another person sign.
    bool sure(const ResponderPtr& s, const Caller& c) const;
    void confirmedNow(const std::string& session);

    Json sessionsJson(const std::string& account, const std::string& current) const;

private:
    const AccountParts& m_parts;
    std::map<std::string, std::int64_t> m_confirmed; // session -> when a code was shown; a restart asks again
};
