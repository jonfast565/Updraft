#include "updraft/io_curl/CurlHttpClient.h"

#include "CurlCall.h"
#include "CurlHttpClientEngine.h"
#include "FileCall.h"
#include "updraft/io/PublicAddress.h"

#include <curl/curl.h>
#include <chrono>
#include <mutex>
#include <utility>

namespace updraft::io
{

namespace
{

std::once_flag g_curlInit;

}

void CurlHttpClient::initCurl()
{
#ifdef __APPLE__
    // Before curl_global_init, once per process; a libcurl without Secure Transport keeps its default.
    curl_global_sslset(CURLSSLBACKEND_SECURETRANSPORT, nullptr, nullptr);
#endif
    curl_global_init(CURL_GLOBAL_DEFAULT);
}

std::string CurlHttpClient::tlsBackend()
{
    std::call_once(g_curlInit, &initCurl);

    const char* v = curl_version_info(CURLVERSION_NOW)->ssl_version;
    const std::string text = v ? v : "";

    return text.substr(0, text.find_first_of(" /"));
}

CurlHttpClient::Engine::Engine(Reactor& l)
    : loop(l)
{
    std::call_once(g_curlInit, &initCurl);
    m_multi = curl_multi_init();
    curl_multi_setopt(m_multi, CURLMOPT_SOCKETFUNCTION, &Engine::onSocket);
    curl_multi_setopt(m_multi, CURLMOPT_SOCKETDATA, this);
    curl_multi_setopt(m_multi, CURLMOPT_TIMERFUNCTION, &Engine::onTimer);
    curl_multi_setopt(m_multi, CURLMOPT_TIMERDATA, this);
}

CurlHttpClient::Engine::~Engine()
{
    for (auto& [easy, call] : m_calls)
    {
        call->detach();
        curl_multi_remove_handle(m_multi, easy);
    }

    m_calls.clear();

    for (const auto& [s, id] : m_sockets)
    {
        loop.unwatch(id);
    }

    if (m_timer)
    {
        loop.cancel(m_timer);
    }

    curl_multi_cleanup(m_multi);
}

std::shared_ptr<HttpCall> CurlHttpClient::Engine::send(HttpRequest request, Handlers handlers)
{
    if (request.url.rfind("file:", 0) == 0 && !request.publicOnly)
    {
        return FileCall::start(loop, std::move(request), std::move(handlers));
    }

    auto call = std::make_shared<CurlCall>(*this, std::move(request), std::move(handlers));

    if (!call->configure())
    {
        auto path = [call]
        {
            call->finish(CURLE_FAILED_INIT);
        };

        loop.post(std::move(path));
        return call;
    }

    const auto add = [this, call]
    {
        m_calls.emplace(call->easy(), call);
        call->startIdle();
        curl_multi_add_handle(m_multi, call->easy());
    };

    if (m_inCurl)
    {
        loop.post(add); // from a handler inside a curl callback
    }
    else
    {
        add();
    }

    return call;
}

void CurlHttpClient::Engine::drop(CURL* easy)
{
    if (m_inCurl)
    {
        m_dead.push_back(easy);
        return;
    }

    remove(easy);
}

void CurlHttpClient::Engine::remove(CURL* easy)
{
    const auto it = m_calls.find(easy);

    if (it == m_calls.end())
    {
        return;
    }

    const auto keep = it->second; // the call may be gone once it leaves the map

    m_calls.erase(it);
    curl_multi_remove_handle(m_multi, easy);
}

void CurlHttpClient::Engine::pauseCont(CURL* easy)
{
    m_inCurl = true;
    curl_easy_pause(easy, CURLPAUSE_CONT); // may deliver the held bytes right here
    m_inCurl = false;
    settle();
}

int CurlHttpClient::Engine::onSocket(CURL*, curl_socket_t s, int what, void* self, void*)
{
    auto* engine = static_cast<Engine*>(self);
    const auto it = engine->m_sockets.find(s);

    if (what == CURL_POLL_REMOVE)
    {
        if (it != engine->m_sockets.end())
        {
            engine->loop.unwatch(it->second);
        }

        if (it != engine->m_sockets.end())
        {
            engine->m_sockets.erase(it);
        }

        return 0;
    }

    const int events = ((what & CURL_POLL_IN) ? Reactor::Read : 0) | ((what & CURL_POLL_OUT) ? Reactor::Write : 0);

    if (it != engine->m_sockets.end())
    {
        engine->loop.modify(it->second, events);
        return 0;
    }

    auto callback = [engine, s](int ready)
    {
        engine->act(s, ((ready & Reactor::Read) ? CURL_CSELECT_IN : 0) |
                           ((ready & Reactor::Write) ? CURL_CSELECT_OUT : 0));
    };

    engine->m_sockets[s] = engine->loop.watch(int(s), events, std::move(callback));
    return 0;
}

int CurlHttpClient::Engine::onTimer(CURLM*, long ms, void* self)
{
    auto* engine = static_cast<Engine*>(self);

    if (engine->m_timer)
    {
        engine->loop.cancel(engine->m_timer);
    }

    engine->m_timer = 0;

    if (ms < 0)
    {
        return 0;
    }

    auto callback = [engine]
    {
        engine->m_timer = 0;
        engine->act(CURL_SOCKET_TIMEOUT, 0);
    };

    engine->m_timer = engine->loop.after(std::chrono::milliseconds(ms), std::move(callback));
    return 0;
}

void CurlHttpClient::Engine::act(curl_socket_t s, int flags)
{
    int running = 0;

    m_inCurl = true;
    curl_multi_socket_action(m_multi, s, flags, &running);
    m_inCurl = false;
    settle();
}

void CurlHttpClient::Engine::settle()
{
    for (CURL* easy : std::exchange(m_dead, {}))
    {
        remove(easy);
    }

    int left = 0;
    while (CURLMsg* msg = curl_multi_info_read(m_multi, &left))
    {
        if (msg->msg != CURLMSG_DONE)
        {
            continue;
        }

        CURL* easy = msg->easy_handle;
        const CURLcode code = msg->data.result;
        const auto it = m_calls.find(easy);

        if (it == m_calls.end())
        {
            continue;
        }

        const auto call = it->second;

        m_calls.erase(it);
        curl_multi_remove_handle(m_multi, easy);
        call->finish(code); // may send() again: we are outside curl here
    }
}

CurlHttpClient::CurlHttpClient(Reactor& loop)
    : m_engine(std::make_unique<Engine>(loop))
{}

CurlHttpClient::~CurlHttpClient() = default;

std::shared_ptr<HttpCall> CurlHttpClient::send(HttpRequest request, Handlers handlers)
{
    return m_engine->send(std::move(request), std::move(handlers));
}

void CurlHttpClient::setProxyResolver(ProxyResolver resolver)
{
    m_engine->resolver = std::move(resolver);
}

void CurlHttpClient::setCaFile(const std::string& file)
{
    m_engine->caFile = file;
}

void CurlHttpClient::setProxy(const Proxy& proxy)
{
    m_engine->proxy = proxy;
}

} // namespace updraft::io
