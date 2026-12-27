// +--------------------------------------------------------------------------------------------------+
// | File:        ApiCalls.h                                                                          |
// | Description: JSON requests to a fleet server, on the caller's HTTP client.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet_client/Export.h"
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpRequest.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <set>
#include <string>

namespace updraft::fleet_client
{

// JSON requests to a fleet server, on the caller's HTTP client. What is in flight ends with this object.
class UPDRAFT_FLEET_CLIENT_EXPORT ApiCalls
{
public:
    struct Call
    {
        // `path` is absolute: "/admin/rules"
        std::string method;
        std::string base;
        std::string path;
        std::string body;
        std::string token;       // "" = not signed in
        bool background = false; // a poll: it does not count as someone using the session
    };

    using Done =
        std::function<void(int status, const base::Json& body)>; // status 0: no answer; body {} unless an object

    explicit ApiCalls(io::HttpClient& http)
        : m_http(http)
    {}

    ~ApiCalls();
    ApiCalls(const ApiCalls&) = delete;
    ApiCalls& operator=(const ApiCalls&) = delete;

    void send(const Call& request, Done done);
    // "" when a password or token may be sent there: https, or http to this machine; else the reason.
    static std::string checkServer(const std::string& base);

private:
    // What has come of an answer so far.
    struct State
    {
        int status = 0;
        std::string body;
        std::weak_ptr<io::HttpCall> call; // m_calls owns it: the call's handlers hold this state, so no cycle
        bool done = false;
    };

    static constexpr std::size_t kMostAnswer = 64 * 1024 * 1024;

    static base::Json objectOf(const std::string& body);
    static io::HttpRequest requestFor(const Call& call, const std::string& url);
    static io::HttpClient::Handlers collecting(const std::shared_ptr<State>& state); // still without onDone
    io::HttpClient& m_http;
    std::set<std::shared_ptr<io::HttpCall>> m_calls;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::fleet_client
