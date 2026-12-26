#pragma once
#include "updraft/io/Export.h"
#include "updraft/base/Result.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::io {

struct UPDRAFT_IO_EXPORT HttpHeader {
    std::string name;
    std::string value;
};

struct UPDRAFT_IO_EXPORT HttpRequest {
    std::string method = "GET";
    std::string url;                       // http, https or file (tests, local mirrors)
    std::vector<HttpHeader> headers;       // sent as given; a header with an empty value is not sent
    std::string body;
    int timeoutMs = 0;                     // inactivity timeout; 0 = the backend's default
    std::size_t readBufferBytes = 0;       // pull mode: how much the backend buffers before it stops reading; 0 = no cap
    bool direct = false;                   // never through a proxy, whatever the client is set to (the curl backend)
    bool publicOnly = false;               // for an address a stranger named: https only, straight to a PublicAddress or not at all (the curl backend)
    bool newConnection = false;            // not over one that is open already: what let that one through may be gone (the curl backend)
    bool allowHttp2 = true;                // off for paced downloads (one connection, one stream)

    std::string header(std::string_view name) const;     // case-insensitive; "" if absent
    void setHeader(std::string name, std::string value); // replaces any header of that name
};

struct UPDRAFT_IO_EXPORT HttpResponse {
    int status = 0;                        // HTTP status; file URLs map to 200 / 403 / 404
    std::string url;                       // the URL this response came from
    std::vector<HttpHeader> headers;

    std::string header(std::string_view name) const;     // case-insensitive; "" if absent
};

// A proxy every request of a client goes through. SOCKS5 resolves host names on the proxy, as Qt's client does;
// credentials, when given, are sent to the proxy only.
struct Proxy {
    bool socks5 = false;   // else an HTTP proxy (CONNECT for https)
    std::string host;
    int port = 0;
    std::string user, password;
    bool operator==(const Proxy &) const = default;
};

// A request in flight. abort() ends it silently: no handler runs afterwards. In pull mode the body is read from here;
// whatever is still buffered when onDone runs must be read inside onDone (a backend may release it afterwards).
class UPDRAFT_IO_EXPORT HttpCall {
public:
    virtual ~HttpCall() = default;
    virtual void abort() = 0;
    virtual std::size_t available() const = 0;
    virtual std::string read(std::size_t maxBytes) = 0;
    // After onDone: whether it ended because the server went quiet past the inactivity timeout (a Network error).
    virtual bool timedOut() const = 0;
    // After onDone: whether there was no secure connection, for instance because the certificate is not trusted.
    virtual bool insecure() const { return false; }
};

// Callbacks run on the thread that called send() (the backend's event loop). Backends never follow redirects: a 3xx
// arrives like any other response, so redirect policy (origin checks, dropping credentials) stays with the caller.
// Transport failures (refused, reset, timed out, closed early) end in onDone with Error::Kind::Network, also when a
// status had already arrived (httpStatus is then set); an HTTP error status is a response, not an error.
class UPDRAFT_IO_EXPORT HttpClient {
public:
    struct Handlers {
        std::function<bool(const HttpResponse &)> onResponse;   // headers are in; false aborts (Cancelled)
        // Push mode: body bytes as they come; false aborts (Cancelled). Without onData the call is in pull mode:
        // onReadable says bytes are waiting and the caller reads them from the HttpCall (at its own pace).
        std::function<bool(std::string_view chunk)> onData;
        std::function<void()> onReadable;
        std::function<void(const base::Error *error)> onDone;   // exactly once (unless aborted); nullptr = complete
    };

    virtual ~HttpClient() = default;
    virtual std::shared_ptr<HttpCall> send(HttpRequest request, Handlers handlers) = 0;

    static bool headerNameEquals(std::string_view a, std::string_view b);
};

} // namespace updraft::io
