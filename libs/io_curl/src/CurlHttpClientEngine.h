// +--------------------------------------------------------------------------------------------------+
// | File:        CurlHttpClientEngine.h                                                              |
// | Description: The multi handle, the sockets curl wants watched and its one timer, all on the      |
// |              loop. curl is never re-entered from its own callbacks: removals asked for there     |
// |              wait until it returns.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io_curl/CurlHttpClient.h"

#include <curl/curl.h>
#include <optional>
#include <vector>

namespace updraft::io
{

class CurlCall;

// The multi handle, the sockets curl wants watched and its one timer, all on the loop. curl is never re-entered
// from its own callbacks: removals asked for there wait until it returns.
class CurlHttpClient::Engine
{
public:
    explicit Engine(Reactor& loop);
    ~Engine();
    std::shared_ptr<HttpCall> send(HttpRequest request, Handlers handlers);
    void drop(CURL* easy);      // abort: off the multi handle, no handler runs again
    void pauseCont(CURL* easy); // resume a paused transfer (pull mode)
    Reactor& loop;
    std::optional<Proxy> proxy;
    CurlHttpClient::ProxyResolver resolver;
    std::string caFile;

private:
    static int onSocket(CURL*, curl_socket_t s, int what, void* self, void*);
    static int onTimer(CURLM*, long ms, void* self);
    void act(curl_socket_t s, int flags);
    void settle(); // deferred removals, then finished transfers
    void remove(CURL* easy);

    CURLM* m_multi;
    std::map<curl_socket_t, Reactor::Id> m_sockets;
    Reactor::Id m_timer = 0;
    std::map<CURL*, std::shared_ptr<CurlCall>> m_calls;
    std::vector<CURL*> m_dead;
    bool m_inCurl = false;
};

} // namespace updraft::io
