// +--------------------------------------------------------------------------------------------------+
// | File:        StaticHost.h                                                                        |
// | Description: A static web server over a folder, like an S3 bucket or a CDN in front of one: GET  |
// |              and HEAD only, strong ETags (If-None-Match -> 304), single byte ranges (Range ->    |
// |              206), and fault injection.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TestHttpServer.h"
#include "Url.h"

#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace updraft::test
{

// A static web server over a folder, like an S3 bucket or a CDN in front of one: GET and HEAD only, strong ETags
// (If-None-Match -> 304), single byte ranges (Range -> 206), and fault injection. Every request is recorded. It serves
// on its own thread; set redirectSuffix / redirectTo before the requests that use them.
class StaticHost
{
public:
    struct Recorded
    {
        std::string method;
        std::string target;
        std::unordered_map<std::string, std::string> headers; // lower-case names
    };

    explicit StaticHost(std::string root);
    ~StaticHost();
    StaticHost(const StaticHost&) = delete;
    StaticHost& operator=(const StaticHost&) = delete;
    bool start();
    Url baseUrl() const; // http://127.0.0.1:port/

    std::atomic<int> failNext{ 0 };           // the next N requests answer 503
    std::atomic<bool> hold{ false };          // requests wait (up to 10 s) while this is set, as on a slow link
    std::atomic<std::size_t> stallAfter{ 0 }; // a whole-file GET sends this many body bytes, then nothing for 30 s
    std::string redirectSuffix;               // requests whose path ends with this answer 302 ...
    Url redirectTo;                           // ... to the same path on this base (another origin)

    std::vector<Recorded> requests() const; // a copy: the server may be recording more
    std::vector<Recorded> requestsMatching(std::string_view part) const;

private:
    using Conn = std::shared_ptr<TestHttpServer::Connection>;
    void handle(Conn c,
                const TestHttpServer::Request& r); // by value: a write to a closed socket drops the server's reference
    bool stall(const Conn& c, int status, std::string_view body, const std::string& headers, bool head);
    static void reply(const Conn& c, int status, std::string_view body,
                      const std::vector<std::pair<std::string, std::string>>& headers = {}, bool head = false);

    std::string m_root;
    std::unique_ptr<TestHttpServer> m_server;
    mutable std::mutex m_mutex;
    std::vector<Recorded> m_requests;
};

} // namespace updraft::test
