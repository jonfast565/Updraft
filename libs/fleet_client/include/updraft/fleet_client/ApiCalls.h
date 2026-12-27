#pragma once
#include "updraft/fleet_client/Export.h"
#include "updraft/base/Json.h"
#include "updraft/io/Http.h"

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
        std::string method, base, path, body; // `path` is absolute: "/admin/rules"
        std::string token;                    // "" = not signed in
        bool background = false;              // a poll: it does not count as someone using the session
    };

    using Done =
        std::function<void(int status, const base::Json& body)>; // status 0: no answer; body {} unless an object

    explicit ApiCalls(io::HttpClient& http)
        : m_http(http)
    {}

    ~ApiCalls();
    ApiCalls(const ApiCalls&) = delete;
    ApiCalls& operator=(const ApiCalls&) = delete;

    void send(const Call& call, Done done);
    // "" when a password or token may be sent there: https, or http to this machine; else the reason.
    static std::string checkServer(const std::string& base);

private:
    static base::Json objectOf(const std::string& body);
    io::HttpClient& m_http;
    std::set<std::shared_ptr<io::HttpCall>> m_calls;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::fleet_client
