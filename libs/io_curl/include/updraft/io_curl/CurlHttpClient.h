// +--------------------------------------------------------------------------------------------------+
// | File:        CurlHttpClient.h                                                                    |
// | Description: io::HttpClient on libcurl's multi interface, driven by an io::Reactor: an           |
// |              io::EventLoop, or io::QtReactor under Qt (not owned; it must outlive this client).  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpRequest.h"
#include "updraft/io/Proxy.h"
#include "updraft/io/ProxyChoice.h"
#include "updraft/io/Reactor.h"
#include "updraft/io_curl/Export.h"

#include <functional>
#include <map>
#include <memory>

namespace updraft::io
{

// io::HttpClient on libcurl's multi interface, driven by an io::Reactor: an io::EventLoop, or io::QtReactor under Qt
// (not owned; it must outlive this client).
// Everything, the handlers included, runs on the loop's thread. Redirects are never followed; file: URLs are read
// locally (200 / 403 / 404, like the Qt backend). Destroying the client aborts what is still in flight, so no
// handler runs after its owner is gone; do not destroy it from inside one of its own handlers.
class UPDRAFT_IO_CURL_EXPORT CurlHttpClient : public HttpClient
{
public:
    explicit CurlHttpClient(Reactor& loop);
    ~CurlHttpClient() override;
    CurlHttpClient(const CurlHttpClient&) = delete;
    CurlHttpClient& operator=(const CurlHttpClient&) = delete;
    std::shared_ptr<HttpCall> send(HttpRequest request, Handlers handlers) override;
    // Every later request goes through `proxy`. Without one, curl's own defaults apply (the http_proxy / https_proxy /
    // no_proxy environment variables).
    void setProxy(const Proxy& proxy);
    // Without an explicit proxy, each request (each redirect too) asks `resolver` which way it goes, e.g.
    // io::SystemProxy::forUrl. Direct overrides the environment variables as well.
    using ProxyResolver = std::function<ProxyChoice(const std::string& url)>;
    void setProxyResolver(ProxyResolver resolver);
    // Tests: trust the certificates in this PEM file instead of the system's.
    void setCaFile(const std::string& file);
    // The TLS library curl uses, as curl names it (e.g. "SecureTransport"). On macOS it is the system one when the
    // linked libcurl has it, so certificates are checked against the system trust store (keychain and MDM roots),
    // as the Qt backend did, rather than a CA bundle file.
    static std::string tlsBackend();

    class Engine; // the curl multi handle and its sockets and timer on the loop (src/CurlHttpClient.cpp)

private:
    static void initCurl();

    std::unique_ptr<Engine> m_engine;
};

} // namespace updraft::io
