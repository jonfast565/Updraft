// +--------------------------------------------------------------------------------------------------+
// | File:        CallbackListener.h                                                                  |
// | Description: Receives the browser's one answer after a company sign-in (RFC 8252 section 7.3): a |
// |              loopback address, only while a sign-in waits, and only the request that carries     |
// |              this sign-in's state.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::fleet_client
{

// Receives the browser's one answer after a company sign-in (RFC 8252 section 7.3): a loopback address, only while a
// sign-in waits, and only the request that carries this sign-in's state. Anything else gets a 404 and changes nothing.
class CallbackListener
{
public:
    struct Answer
    {
        std::string code; // "" when the provider sent the person back without one
        bool refused = false;
    };

    // `path` names the fleet server this sign-in is with (base::Origin::tag): the provider sends the browser only to
    // the redirect a sign-in was started with, so a code meant for another server does not arrive here.
    // `answered` runs once, on the listener's own thread.
    CallbackListener(std::string path, std::function<void(Answer)> answered)
        : m_path(std::move(path)),
          m_answered(std::move(answered))
    {}

    bool start(const std::vector<int>& ports, std::string* why); // the first free one; any free one when empty
    std::string redirectUri() const;
    void expect(const std::string& state);

private:
    void serve(const http::ResponderPtr& s, const http::Request& r);
    static void page(const http::ResponderPtr& s, int status, const char* text);

    std::string m_path;
    std::function<void(Answer)> m_answered;
    std::mutex m_lock;
    std::string m_state; // "" = nothing is expected (yet, or any more)
    std::unique_ptr<http::HttpServer> m_server;
};

} // namespace updraft::fleet_client
