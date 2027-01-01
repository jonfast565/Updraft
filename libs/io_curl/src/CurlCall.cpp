#include "CurlCall.h"

#include "updraft/base/Platform.h"
#include "updraft/io/Detours.h"
#include "updraft/io/PublicAddress.h"

#include <curl/curl.h>
#include <chrono>
#include <cstdlib>

namespace updraft::io
{

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

void CurlCall::abort()
{
    if (m_done)
    {
        return;
    }

    m_done = true;
    stopIdle();

    if (m_engine)
    {
        m_engine->drop(easy());
    }
}

// The proxy options of one transfer. curl copies the strings.
void CurlCall::setProxy(CURL* e, const Proxy& p)
{
    curl_easy_setopt(e, CURLOPT_PROXY, p.host.c_str());
    curl_easy_setopt(e, CURLOPT_PROXYPORT, long(p.port));
    curl_easy_setopt(e, CURLOPT_PROXYTYPE, long(p.socks5 ? CURLPROXY_SOCKS5_HOSTNAME : CURLPROXY_HTTP));
    curl_easy_setopt(e, CURLOPT_NOPROXY, ""); // every host, local ones too, like Qt with an explicit proxy

    if (p.user.empty())
    {
        return;
    }

    curl_easy_setopt(e, CURLOPT_PROXYUSERNAME, p.user.c_str());
    curl_easy_setopt(e, CURLOPT_PROXYPASSWORD, p.password.c_str());
}

void CurlCall::choose(CURL* e, const ProxyChoice& c)
{
    if (c.kind == ProxyChoice::Kind::Via)
    {
        return setProxy(e, c.proxy);
    }

    if (c.kind == ProxyChoice::Kind::Direct)
    {
        curl_easy_setopt(e, CURLOPT_PROXY, ""); // also ignores *_proxy variables
    }
}

bool CurlCall::configure()
{
    CURL* curl = easy();

    if (!curl)
    {
        return false;
    }

    m_detour = m_req.publicOnly ? std::nullopt : Detours::forUrl(m_req.url);
    setConnection(curl);
    setTrust(curl);
    setRoute(curl);
    setHeaders(curl);
    setMethod(curl);
    return true;
}

void CurlCall::setConnection(CURL* curl)
{
    curl_easy_setopt(curl, CURLOPT_PRIVATE, this);
    curl_easy_setopt(curl, CURLOPT_URL, m_detour ? m_detour->url.c_str() : m_req.url.c_str());
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, m_error);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE,
                     1L); // a router may forget a connection that is quiet for a minute
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPIDLE, 30L);
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPINTVL, 30L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L); // redirect policy belongs to the caller

#ifdef _WIN32
    // The Windows trust store (OpenSSL builds have no CA bundle there). Schannel's revocation check fails hard when a
    // CA publishes no CRL (lab and private CAs): best effort still refuses a certificate that is revoked.
    curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, long(CURLSSLOPT_NATIVE_CA | CURLSSLOPT_REVOKE_BEST_EFFORT));
#endif
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
#else
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, long(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, &CurlCall::onHeader);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, this);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &CurlCall::onWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, this);
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION,
                     long(m_req.allowHttp2 ? CURL_HTTP_VERSION_2TLS : CURL_HTTP_VERSION_1_1));

    if (m_req.newConnection)
    {
        curl_easy_setopt(curl, CURLOPT_FRESH_CONNECT, 1L);
    }

    if (m_req.header("Accept-Encoding").empty())
    {
        curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, ""); // what curl can decode
    }

    if (m_req.timeoutMs > 0)
    {
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, long(m_req.timeoutMs));
    }
}

void CurlCall::setTrust(CURL* curl)
{
    if (m_detour && !m_detour->tls.empty())
    {
        // The fleet's own word for this server's key takes the place of a certificate authority's for its name.
        curl_easy_setopt(curl, CURLOPT_PINNEDPUBLICKEY, Detours::pin(m_detour->tls).c_str());
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
        return;
    }

    if (!m_engine->caFile.empty())
    {
        curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, 0L); // not the system's as well
        curl_easy_setopt(curl, CURLOPT_CAINFO, m_engine->caFile.c_str());
    }
#ifdef __HAIKU__
    else if (std::string roots = base::Platform::rootCertificates(); !roots.empty())
    {
        curl_blob blob{ roots.data(), roots.size(), CURL_BLOB_COPY };

        curl_easy_setopt(curl, CURLOPT_CAINFO_BLOB, &blob);
    }
#endif
}

void CurlCall::setRoute(CURL* curl)
{
    if (m_req.publicOnly)
    {
        keepPublic(curl);
    }

    if (m_req.direct || m_req.publicOnly || m_detour)
    {
        // a proxy would hide where it goes, and what was found is on this network
        choose(curl, ProxyChoice::direct());
    }
    else if (const auto& px = m_engine->proxy)
    {
        setProxy(curl, *px);
    }
    else if (m_engine->resolver)
    {
        choose(curl, m_engine->resolver(m_req.url));
    }
}

void CurlCall::setHeaders(CURL* curl)
{
    curl_slist* list = curl_slist_append(nullptr, "Expect:"); // no 100-continue round trip

    for (const HttpHeader& header : m_req.headers)
    {
        if (!header.value.empty())
        {
            list = curl_slist_append(list, (header.name + ": " + header.value).c_str());
        }
    }

    m_headers.reset(list);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list);
}

void CurlCall::setMethod(CURL* curl)
{
    if (m_req.method == "HEAD")
    {
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    }

    if (!m_req.body.empty() || m_req.method == "POST" || m_req.method == "PUT")
    {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, m_req.body.data());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, curl_off_t(m_req.body.size()));
    }

    if (m_req.method != "GET" && m_req.method != "HEAD" && m_req.method != "POST")
    {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, m_req.method.c_str());
    }
}

// Asked with each address right before it is connected to, so what a name says a moment later makes no difference.
curl_socket_t CurlCall::onOpen(void*, curlsocktype, curl_sockaddr* to)
{
    return PublicAddress::is(&to->addr) ? ::socket(to->family, to->socktype, to->protocol) : CURL_SOCKET_BAD;
}

void CurlCall::keepPublic(CURL* e)
{
    curl_easy_setopt(e, CURLOPT_OPENSOCKETFUNCTION, &CurlCall::onOpen);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(e, CURLOPT_PROTOCOLS_STR, "https");
#else
    curl_easy_setopt(e, CURLOPT_PROTOCOLS, long(CURLPROTO_HTTPS));
#endif
}

// A status line starts a header block (100 Continue, then the real one); the blank line ends it.
size_t CurlCall::onHeader(char* data, size_t size, size_t n, void* self)
{
    auto* call = static_cast<CurlCall*>(self);
    const std::string_view line(data, size * n);

    call->touch();

    if (line.rfind("HTTP/", 0) == 0)
    {
        const std::size_t sp = line.find(' ');

        call->m_head.status = sp == std::string_view::npos ? 0 : std::atoi(std::string(line.substr(sp + 1, 3)).c_str());
        call->m_head.headers.clear();
        return size * n;
    }

    if (line == "\r\n" || line == "\n")
    {
        return call->m_head.status >= 200 && !call->head() ? 0 : size * n;
    }

    const std::size_t colon = line.find(':');

    if (colon == std::string_view::npos)
    {
        return size * n;
    }

    std::string_view value = line.substr(colon + 1);

    while (!value.empty() && (value.front() == ' ' || value.front() == '\t'))
    {
        value.remove_prefix(1);
    }

    while (!value.empty() && (value.back() == '\r' || value.back() == '\n' || value.back() == ' '))
    {
        value.remove_suffix(1);
    }

    call->m_head.headers.push_back({ std::string(line.substr(0, colon)), std::string(value) });
    return size * n;
}

bool CurlCall::head()
{
    if (m_headSent)
    {
        return !m_cancelled;
    }

    m_headSent = true;

    char* url = nullptr;

    curl_easy_getinfo(easy(), CURLINFO_EFFECTIVE_URL, &url);
    m_head.url = url ? url : m_req.url;

    if (!m_done && m_h.onResponse && !m_h.onResponse(m_head))
    {
        m_cancelled = true;
    }

    return !m_cancelled;
}

size_t CurlCall::onWrite(char* data, size_t size, size_t n, void* self)
{
    auto* call = static_cast<CurlCall*>(self);

    call->touch();

    if (!call->head() || call->m_done)
    {
        return 0;
    }

    return call->take(std::string_view(data, size * n));
}

// Push: straight to the caller. Pull: into the buffer, or pause the transfer while the buffer is full; curl hands the
// same bytes over again once resumed.
size_t CurlCall::take(std::string_view chunk)
{
    if (m_h.onData)
    {
        if (m_h.onData(chunk))
        {
            return chunk.size();
        }

        m_cancelled = true;
        return 0;
    }

    const std::size_t cap = m_req.readBufferBytes;
    if (cap > 0 && !m_buf.empty() && m_buf.size() + chunk.size() > cap)
    {
        m_paused = true;
        return CURL_WRITEFUNC_PAUSE;
    }

    m_buf.append(chunk);

    if (m_h.onReadable)
    {
        m_h.onReadable();
    }

    return chunk.size();
}

std::string CurlCall::read(std::size_t maxBytes)
{
    std::string out = m_buf.substr(0, maxBytes);

    m_buf.erase(0, out.size());

    const std::size_t cap = m_req.readBufferBytes;
    if (m_paused && !m_done && m_engine && (cap == 0 || m_buf.size() < cap))
    {
        m_paused = false;

        auto path = [self = std::weak_ptr<CurlCall>(shared_from_this())]
        {
            if (auto held = self.lock(); held && !held->m_done && held->m_engine)
            {
                held->touch();
                held->m_engine->pauseCont(held->easy());
            }
        };

        m_engine->loop.post(std::move(path));
    }

    return out;
}

// The inactivity timeout: no header or body bytes for timeoutMs. Time paused for a slow reader does not count.
void CurlCall::startIdle()
{
    if (m_req.timeoutMs <= 0 || !m_engine)
    {
        return;
    }

    const auto callback = [this]
    {
        onIdle();
    };

    m_idle = m_engine->loop.after(std::chrono::milliseconds(m_req.timeoutMs), callback);
}

void CurlCall::onIdle()
{
    m_idle = 0;

    if (m_done)
    {
        return;
    }

    const auto quiet = Clock::now() - m_lastActivity;
    const auto limit = std::chrono::milliseconds(m_req.timeoutMs);
    if (m_paused || quiet < limit)
    {
        if (m_paused)
        {
            touch();
        }

        const auto callback = [this]
        {
            onIdle();
        };

        m_idle = m_engine->loop.after(
            m_paused ? limit : std::chrono::duration_cast<std::chrono::milliseconds>(limit - quiet) + 1ms, callback);
        return;
    }

    m_timedOut = true;

    const auto keep = shared_from_this();

    m_engine->drop(easy()); // off the multi handle (we are on a timer, not inside curl), then report it
    finish(CURLE_OPERATION_TIMEDOUT);
}

void CurlCall::stopIdle()
{
    if (m_idle && m_engine)
    {
        m_engine->loop.cancel(m_idle);
    }

    m_idle = 0;
}

void CurlCall::finish(CURLcode code)
{
    if (m_done)
    {
        return;
    }

    stopIdle();

    if (code == CURLE_OK && m_head.status >= 200)
    {
        head();
    }

    if (!m_h.onData && !m_buf.empty() && m_h.onReadable && !m_cancelled)
    {
        m_h.onReadable();
    }

    if (m_done)
    {
        return; // aborted from onReadable
    }

    m_done = true;

    if (!m_h.onDone)
    {
        return;
    }

    if (m_cancelled)
    {
        const base::Error error(base::Error::Kind::Cancelled, "cancelled");

        return m_h.onDone(&error);
    }

    if (code == CURLE_OK)
    {
        return m_h.onDone(nullptr);
    }

    m_insecure =
        code == CURLE_SSL_CONNECT_ERROR || code == CURLE_PEER_FAILED_VERIFICATION || code == CURLE_SSL_CACERT_BADFILE;

    const std::string text = m_timedOut ? "timed out" : (m_error[0] ? m_error : curl_easy_strerror(code));
    const base::Error error(base::Error::Kind::Network, text, m_head.status);

    m_h.onDone(&error);
}

} // namespace updraft::io
