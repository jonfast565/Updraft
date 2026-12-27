// +--------------------------------------------------------------------------------------------------+
// | File:        McpDoor.h                                                                           |
// | Description: POST /mcp: the console API as tools for AI clients (Model Context Protocol), off    |
// |              unless --mcp is given.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AccountsApi.h"
#include "Caller.h"
#include "McpTools.h"
#include "updraft/accounts/RateLimiter.h"
#include "updraft/mcp/Protocol.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

// POST /mcp: the console API as tools for AI clients (Model Context Protocol), off unless --mcp is given. A program
// shows an access key that a person made (accounts::AccessKey), or a token it got when a person allowed it on the
// sign-in page (OAuthDoor.h); sessions and the shared token don't work here, and those nowhere else.
//
// A call becomes one request of the console API, made as that person with that key (Caller::Kind::Program), and passes
// the same door as everybody's: AccountsApi::admit(). Used under the server's lock.
class McpDoor
{
public:
    using Request = updraft::http::Request;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Json = updraft::base::Json;
    static constexpr const char* kPath = "/mcp";
    static constexpr std::size_t kMaxBody = 1024 * 1024;

    struct Around
    {
        std::function<void(const ResponderPtr&, const Request&, const Caller&)>
            handle; // the server's door for somebody who is known
        std::function<std::optional<std::string>(const std::string& name)> published; // a file of the update folder
        std::function<void(const Request&, const std::string& why)> refused;          // for the record
        std::function<std::string(bool badToken)>
            challenge; // where to sign in (OAuthDoor.h); empty: with an access key only
    };

    McpDoor(const AccountsApi& accounts, Around around, updraft::accounts::RateLimiter::Clock clock);
    void serve(const ResponderPtr& s, const Request& r);

    // The tools this caller may use now.
    static std::vector<updraft::mcp::Tool> toolsFor(const Caller& c);

private:
    static void refuse(const ResponderPtr& s, int status, const std::string& why, updraft::http::Headers more = {});
    McpTools::Outcome run(const updraft::mcp::Protocol::Call& call, const Request& outer, const Caller& c) const;
    // The request as the server's door answers it, at once: no tool is for an endpoint that answers later.
    McpTools::Reply ask(Request inner, const Request& outer, const Caller& c) const;

    const AccountsApi& m_accounts;
    Around m_around;
    updraft::accounts::RateLimiter m_limits;
    updraft::mcp::Protocol m_protocol;
};
