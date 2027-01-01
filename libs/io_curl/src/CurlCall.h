// +--------------------------------------------------------------------------------------------------+
// | File:        CurlCall.h                                                                          |
// | Description: One transfer of the curl HTTP client: sets it up, takes its data and ends it when   |
// |              it stays idle.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CurlHttpClientEngine.h"
#include "EasyFree.h"
#include "ListFree.h"
#include "updraft/io/Detours.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <curl/curl.h>
#include <chrono>
#include <optional>

namespace updraft::io
{

class CurlCall final : public HttpCall, public std::enable_shared_from_this<CurlCall>
{
    using Clock = std::chrono::steady_clock;

public:
    CurlCall(CurlHttpClient::Engine& engine, HttpRequest r, HttpClient::Handlers h)
        : m_engine(&engine),
          m_req(std::move(r)),
          m_h(std::move(h)),
          m_easy(curl_easy_init())
    {}

    ~CurlCall() override { stopIdle(); }

    CURL* easy() const { return m_easy.get(); }

    static void setProxy(CURL* e, const Proxy& p);
    static void choose(CURL* e, const ProxyChoice& c);
    bool configure();
    void finish(CURLcode code);

    void detach()
    {
        m_engine = nullptr;
        m_done = true;
        stopIdle();
    }

    void startIdle();

    void abort() override;

    std::size_t available() const override { return m_buf.size(); }

    std::string read(std::size_t maxBytes) override;

    bool timedOut() const override { return m_timedOut; }

    bool insecure() const override { return m_insecure; }

private:
    static size_t onHeader(char* data, size_t size, size_t n, void* self);
    static size_t onWrite(char* data, size_t size, size_t n, void* self);
    static curl_socket_t onOpen(void* self, curlsocktype purpose, curl_sockaddr* to);
    void keepPublic(CURL* e);
    // The parts of configure(), in this order: a later one may replace what an earlier one set.
    void setConnection(CURL* curl);
    void setTrust(CURL* curl);
    void setRoute(CURL* curl); // straight there, or over which proxy
    void setHeaders(CURL* curl);
    void setMethod(CURL* curl);
    bool head(); // hands the head over once; false = the caller cancelled
    size_t take(std::string_view chunk);

    void touch() { m_lastActivity = Clock::now(); }

    void onIdle();
    void stopIdle();

    CurlHttpClient::Engine* m_engine;
    std::optional<Detours::Way> m_detour; // where the server was found, when that is not where the address says
    HttpRequest m_req;
    HttpClient::Handlers m_h;
    std::unique_ptr<CURL, EasyFree> m_easy;
    std::unique_ptr<curl_slist, ListFree> m_headers;
    char m_error[CURL_ERROR_SIZE] = {};
    HttpResponse m_head;
    std::string m_buf;
    bool m_headSent = false;
    bool m_done = false;
    bool m_cancelled = false;
    bool m_timedOut = false;
    bool m_insecure = false;
    bool m_paused = false;
    Clock::time_point m_lastActivity = Clock::now();
    Reactor::Id m_idle = 0;
};

} // namespace updraft::io
