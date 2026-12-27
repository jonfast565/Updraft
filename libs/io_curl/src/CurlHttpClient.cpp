#include "updraft/io_curl/CurlHttpClient.h"

#include "FileCall.h"
#include "updraft/base/Platform.h"
#include "updraft/io/PublicAddress.h"

#include <curl/curl.h>

#include <chrono>
#include <optional>
#include <mutex>
#include <vector>

namespace updraft::io
{

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

namespace
{

class CurlCall;

// Owning handles for the curl objects a call makes.
struct EasyFree
{
    void operator()(CURL* e) const { curl_easy_cleanup(e); }
};

struct ListFree
{
    void operator()(curl_slist* l) const { curl_slist_free_all(l); }
};

} // namespace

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

namespace
{

class CurlCall final : public HttpCall, public std::enable_shared_from_this<CurlCall>
{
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

    void abort() override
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

    std::size_t available() const override { return m_buf.size(); }

    std::string read(std::size_t maxBytes) override;

    bool timedOut() const override { return m_timedOut; }

    bool insecure() const override { return m_insecure; }

private:
    static size_t onHeader(char* data, size_t size, size_t n, void* self);
    static size_t onWrite(char* data, size_t size, size_t n, void* self);
    static curl_socket_t onOpen(void* self, curlsocktype purpose, curl_sockaddr* to);
    void keepPublic(CURL* e);
    bool head(); // hands the head over once; false = the caller cancelled
    size_t take(std::string_view chunk);

    void touch() { m_lastActivity = Clock::now(); }

    void onIdle();
    void stopIdle();

    CurlHttpClient::Engine* m_engine;
    HttpRequest m_req;
    HttpClient::Handlers m_h;
    std::unique_ptr<CURL, EasyFree> m_easy;
    std::unique_ptr<curl_slist, ListFree> m_headers;
    char m_error[CURL_ERROR_SIZE] = {};
    HttpResponse m_head;
    std::string m_buf;
    bool m_headSent = false, m_done = false, m_cancelled = false, m_timedOut = false, m_insecure = false,
         m_paused = false;
    Clock::time_point m_lastActivity = Clock::now();
    Reactor::Id m_idle = 0;
};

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
    CURL* e = easy();

    if (!e)
    {
        return false;
    }

    curl_easy_setopt(e, CURLOPT_PRIVATE, this);
    curl_easy_setopt(e, CURLOPT_URL, m_req.url.c_str());
    curl_easy_setopt(e, CURLOPT_ERRORBUFFER, m_error);
    curl_easy_setopt(e, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(e, CURLOPT_TCP_KEEPALIVE, 1L); // a router may forget a connection that is quiet for a minute
    curl_easy_setopt(e, CURLOPT_TCP_KEEPIDLE, 30L);
    curl_easy_setopt(e, CURLOPT_TCP_KEEPINTVL, 30L);
    curl_easy_setopt(e, CURLOPT_FOLLOWLOCATION, 0L); // redirect policy belongs to the caller
#ifdef _WIN32
    // The Windows trust store (OpenSSL builds have no CA bundle there). Schannel's revocation check fails hard when a
    // CA publishes no CRL (lab and private CAs): best effort still refuses a certificate that is revoked.
    curl_easy_setopt(e, CURLOPT_SSL_OPTIONS, long(CURLSSLOPT_NATIVE_CA | CURLSSLOPT_REVOKE_BEST_EFFORT));
#endif
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(e, CURLOPT_PROTOCOLS_STR, "http,https");
#else
    curl_easy_setopt(e, CURLOPT_PROTOCOLS, long(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif
    curl_easy_setopt(e, CURLOPT_HEADERFUNCTION, &CurlCall::onHeader);
    curl_easy_setopt(e, CURLOPT_HEADERDATA, this);
    curl_easy_setopt(e, CURLOPT_WRITEFUNCTION, &CurlCall::onWrite);
    curl_easy_setopt(e, CURLOPT_WRITEDATA, this);
    curl_easy_setopt(e, CURLOPT_HTTP_VERSION, long(m_req.allowHttp2 ? CURL_HTTP_VERSION_2TLS : CURL_HTTP_VERSION_1_1));

    if (m_req.newConnection)
    {
        curl_easy_setopt(e, CURLOPT_FRESH_CONNECT, 1L);
    }

    if (m_req.header("Accept-Encoding").empty())
    {
        curl_easy_setopt(e, CURLOPT_ACCEPT_ENCODING, ""); // what curl can decode
    }

    if (m_req.timeoutMs > 0)
    {
        curl_easy_setopt(e, CURLOPT_CONNECTTIMEOUT_MS, long(m_req.timeoutMs));
    }

    if (!m_engine->caFile.empty())
    {
        curl_easy_setopt(e, CURLOPT_SSL_OPTIONS, 0L); // not the system's as well
        curl_easy_setopt(e, CURLOPT_CAINFO, m_engine->caFile.c_str());
    }
#ifdef __HAIKU__
    else if (std::string roots = base::Platform::rootCertificates(); !roots.empty())
    {
        curl_blob blob{ roots.data(), roots.size(), CURL_BLOB_COPY };
        curl_easy_setopt(e, CURLOPT_CAINFO_BLOB, &blob);
    }
#endif

    if (m_req.publicOnly)
    {
        keepPublic(e);
    }

    if (m_req.direct || m_req.publicOnly)
    {
        choose(e, ProxyChoice::direct()); // a proxy would hide where it goes
    }
    else if (const auto& px = m_engine->proxy)
    {
        setProxy(e, *px);
    }
    else if (m_engine->resolver)
    {
        choose(e, m_engine->resolver(m_req.url));
    }

    curl_slist* list = curl_slist_append(nullptr, "Expect:"); // no 100-continue round trip

    for (const HttpHeader& h : m_req.headers)
    {
        if (!h.value.empty())
        {
            list = curl_slist_append(list, (h.name + ": " + h.value).c_str());
        }
    }

    m_headers.reset(list);
    curl_easy_setopt(e, CURLOPT_HTTPHEADER, list);

    if (m_req.method == "HEAD")
    {
        curl_easy_setopt(e, CURLOPT_NOBODY, 1L);
    }

    if (!m_req.body.empty() || m_req.method == "POST" || m_req.method == "PUT")
    {
        curl_easy_setopt(e, CURLOPT_POSTFIELDS, m_req.body.data());
        curl_easy_setopt(e, CURLOPT_POSTFIELDSIZE_LARGE, curl_off_t(m_req.body.size()));
    }

    if (m_req.method != "GET" && m_req.method != "HEAD" && m_req.method != "POST")
    {
        curl_easy_setopt(e, CURLOPT_CUSTOMREQUEST, m_req.method.c_str());
    }

    return true;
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
    auto* c = static_cast<CurlCall*>(self);
    const std::string_view line(data, size * n);
    c->touch();

    if (line.rfind("HTTP/", 0) == 0)
    {
        const std::size_t sp = line.find(' ');
        c->m_head.status = sp == std::string_view::npos ? 0 : std::atoi(std::string(line.substr(sp + 1, 3)).c_str());
        c->m_head.headers.clear();
        return size * n;
    }

    if (line == "\r\n" || line == "\n")
    {
        return c->m_head.status >= 200 && !c->head() ? 0 : size * n;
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

    c->m_head.headers.push_back({ std::string(line.substr(0, colon)), std::string(value) });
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
    auto* c = static_cast<CurlCall*>(self);
    c->touch();

    if (!c->head() || c->m_done)
    {
        return 0;
    }

    return c->take(std::string_view(data, size * n));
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
        m_engine->loop.post(
            [self = std::weak_ptr<CurlCall>(shared_from_this())]
            {
                if (auto c = self.lock(); c && !c->m_done && c->m_engine)
                {
                    c->touch();
                    c->m_engine->pauseCont(c->easy());
                }
            });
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

    m_idle = m_engine->loop.after(std::chrono::milliseconds(m_req.timeoutMs),
                                  [this]
                                  {
                                      onIdle();
                                  });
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

        m_idle = m_engine->loop.after(
            m_paused ? limit : std::chrono::duration_cast<std::chrono::milliseconds>(limit - quiet) + 1ms,
            [this]
            {
                onIdle();
            });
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
        const base::Error e(base::Error::Kind::Cancelled, "cancelled");
        return m_h.onDone(&e);
    }

    if (code == CURLE_OK)
    {
        return m_h.onDone(nullptr);
    }

    m_insecure =
        code == CURLE_SSL_CONNECT_ERROR || code == CURLE_PEER_FAILED_VERIFICATION || code == CURLE_SSL_CACERT_BADFILE;
    const std::string text = m_timedOut ? "timed out" : (m_error[0] ? m_error : curl_easy_strerror(code));
    const base::Error e(base::Error::Kind::Network, text, m_head.status);
    m_h.onDone(&e);
}

std::once_flag g_curlInit;

void initCurl()
{
#ifdef __APPLE__
    // Before curl_global_init, once per process; a libcurl without Secure Transport keeps its default.
    curl_global_sslset(CURLSSLBACKEND_SECURETRANSPORT, nullptr, nullptr);
#endif
    curl_global_init(CURL_GLOBAL_DEFAULT);
}

} // namespace

std::string CurlHttpClient::tlsBackend()
{
    std::call_once(g_curlInit, &initCurl);
    const char* v = curl_version_info(CURLVERSION_NOW)->ssl_version;
    const std::string s = v ? v : "";
    return s.substr(0, s.find_first_of(" /"));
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
        loop.post(
            [call]
            {
                call->finish(CURLE_FAILED_INIT);
            });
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
    auto* e = static_cast<Engine*>(self);
    const auto it = e->m_sockets.find(s);

    if (what == CURL_POLL_REMOVE)
    {
        if (it != e->m_sockets.end())
        {
            e->loop.unwatch(it->second);
        }

        if (it != e->m_sockets.end())
        {
            e->m_sockets.erase(it);
        }

        return 0;
    }

    const int events = ((what & CURL_POLL_IN) ? Reactor::Read : 0) | ((what & CURL_POLL_OUT) ? Reactor::Write : 0);

    if (it != e->m_sockets.end())
    {
        e->loop.modify(it->second, events);
        return 0;
    }

    e->m_sockets[s] = e->loop.watch(int(s), events,
                                    [e, s](int ready)
                                    {
                                        e->act(s, ((ready & Reactor::Read) ? CURL_CSELECT_IN : 0) |
                                                      ((ready & Reactor::Write) ? CURL_CSELECT_OUT : 0));
                                    });
    return 0;
}

int CurlHttpClient::Engine::onTimer(CURLM*, long ms, void* self)
{
    auto* e = static_cast<Engine*>(self);

    if (e->m_timer)
    {
        e->loop.cancel(e->m_timer);
    }

    e->m_timer = 0;

    if (ms < 0)
    {
        return 0;
    }

    e->m_timer = e->loop.after(std::chrono::milliseconds(ms),
                               [e]
                               {
                                   e->m_timer = 0;
                                   e->act(CURL_SOCKET_TIMEOUT, 0);
                               });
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
