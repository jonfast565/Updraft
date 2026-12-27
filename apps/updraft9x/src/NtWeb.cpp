#include "NtWeb.h"

#include "NtFeatures.h"
#include "SystemDll.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include <winhttp.h>

namespace updraft::win9x
{

namespace
{

class WinHttp
{
public:
    static const WinHttp* get()
    {
        static WinHttp w;
        static const bool there = UPDRAFT_NT_WEB && w.load();
        return there ? &w : nullptr;
    }

    decltype(::WinHttpOpen)* open = nullptr;
    decltype(::WinHttpConnect)* connect = nullptr;
    decltype(::WinHttpOpenRequest)* openRequest = nullptr;
    decltype(::WinHttpSetOption)* setOption = nullptr;
    decltype(::WinHttpSetTimeouts)* setTimeouts = nullptr;
    decltype(::WinHttpSendRequest)* send = nullptr;
    decltype(::WinHttpReceiveResponse)* receive = nullptr;
    decltype(::WinHttpQueryHeaders)* headers = nullptr;
    decltype(::WinHttpSetCredentials)* credentials = nullptr;
    decltype(::WinHttpReadData)* read = nullptr;
    decltype(::WinHttpCloseHandle)* close = nullptr;
    decltype(::WinHttpGetIEProxyConfigForCurrentUser)* settings = nullptr;
    decltype(::WinHttpGetProxyForUrl)* proxyForUrl = nullptr;

private:
    bool load()
    {
        const auto find = [](auto*& f, const char* name)
        {
            return SystemDll::find(f, "winhttp.dll", name);
        };

        return find(open, "WinHttpOpen") && find(connect, "WinHttpConnect") &&
               find(openRequest, "WinHttpOpenRequest") && find(setOption, "WinHttpSetOption") &&
               find(setTimeouts, "WinHttpSetTimeouts") && find(send, "WinHttpSendRequest") &&
               find(receive, "WinHttpReceiveResponse") && find(headers, "WinHttpQueryHeaders") &&
               find(credentials, "WinHttpSetCredentials") && find(read, "WinHttpReadData") &&
               find(close, "WinHttpCloseHandle") && find(settings, "WinHttpGetIEProxyConfigForCurrentUser") &&
               find(proxyForUrl, "WinHttpGetProxyForUrl");
    }
};

class Wide
{
public:
    static std::wstring of(const std::string& s)
    {
        return std::wstring(s.begin(), s.end());
    } // addresses and names are ASCII
};

// Closed with this object.
class Handle
{
public:
    Handle(const WinHttp& w, HINTERNET h)
        : m_w(w),
          m_h(h)
    {}

    ~Handle()
    {
        if (m_h)
        {
            m_w.close(m_h);
        }
    }

    Handle(Handle&& o) noexcept
        : m_w(o.m_w),
          m_h(std::exchange(o.m_h, nullptr))
    {}

    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    operator HINTERNET() const { return m_h; }

private:
    const WinHttp& m_w;
    HINTERNET m_h;
};

struct Freer
{
    wchar_t* p = nullptr;

    ~Freer()
    {
        if (p)
        {
            GlobalFree(p);
        }
    }
};

// One question to a server, up to its answer.
class Request
{
public:
    Request(const WinHttp& w, const legacy::Address& file, const std::optional<legacy::Proxy>& own, int patience)
        : m_w(w),
          m_file(file),
          m_own(own),
          m_session(w, w.open(L"Updraft", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0)),
          m_server(w, m_session ? w.connect(m_session, Wide::of(file.server()).c_str(), INTERNET_PORT(file.port()), 0)
                                : nullptr),
          m_request(w, m_server
                           ? w.openRequest(m_server, L"GET", Wide::of(file.path().empty() ? "/" : file.path()).c_str(),
                                           nullptr, nullptr, nullptr,
                                           file.kind() == legacy::Address::Kind::Https ? WINHTTP_FLAG_SECURE : 0)
                           : nullptr)
    {
        if (!m_request)
        {
            return;
        }

        const int ms = patience * 1000;
        w.setTimeouts(m_request, ms, ms, ms, ms);
        // The computer says nothing about itself: no Windows logon, no cookies; and no detours.
        DWORD off = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS, high = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
        m_safe = w.setOption(m_request, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off) &&
                 w.setOption(m_request, WINHTTP_OPTION_AUTOLOGON_POLICY, &high, sizeof high);
        modernTls();
        chooseProxy();
    }

    bool ask(std::string* why)
    {
        if (!m_request || !m_safe)
        {
            *why = "Windows could not ask for it";
            return false;
        }

        if (!once(why))
        {
            return false;
        }

        if (status() == 407 && m_own && !m_own->user.empty())
        {
            m_w.credentials(m_request, WINHTTP_AUTH_TARGET_PROXY, WINHTTP_AUTH_SCHEME_BASIC,
                            Wide::of(m_own->user).c_str(), Wide::of(m_own->password).c_str(), nullptr);

            if (!once(why))
            {
                return false;
            }
        }

        const DWORD code = status();

        if (code == 200)
        {
            return true;
        }

        *why = code == 404   ? "it does not have that file"
               : code == 407 ? "the proxy asks for a name and password: Settings, Network, Proxy"
               : code / 100 == 3
                   ? "it sends the client elsewhere (" + std::to_string(code) + "): put the final address in source.url"
                   : "it answered " + std::to_string(code);
        return false;
    }

    std::int64_t length() const
    {
        wchar_t text[24] = {};
        DWORD size = sizeof text - sizeof text[0];
        return m_w.headers(m_request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, text, &size,
                           WINHTTP_NO_HEADER_INDEX)
                   ? wcstoll(text, nullptr, 10)
                   : -1;
    }

    std::string elsewhere() const
    {
        wchar_t text[4097] = {};

        DWORD size = sizeof text - sizeof text[0];
        if (!m_request || !m_w.headers(m_request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, text, &size,
                                       WINHTTP_NO_HEADER_INDEX))
        {
            return {};
        }

        std::string out;

        for (const wchar_t* c = text; *c; ++c)
        {
            out += *c < 0x7f ? char(*c) : ' '; // a space is refused as an address
        }

        return out;
    }

    std::ptrdiff_t read(char* to, std::size_t max) const
    {
        DWORD n = 0;
        return m_w.read(m_request, to, DWORD(std::min<std::size_t>(max, 16 * 1024)), &n) ? std::ptrdiff_t(n) : -1;
    }

private:
    // Windows decides which of these it has; the ones before TLS are never asked for.
    void modernTls() const
    {
        constexpr DWORD kTls10 = 0x80, kTls11 = 0x200, kTls12 = 0x800;
        DWORD all = kTls10 | kTls11 | kTls12, oldest = kTls10;
        if (!m_w.setOption(m_session, WINHTTP_OPTION_SECURE_PROTOCOLS, &all, sizeof all))
        {
            m_w.setOption(m_session, WINHTTP_OPTION_SECURE_PROTOCOLS, &oldest, sizeof oldest);
        }
    }

    // The settings' own; else what Internet Options say, script first; else WinHTTP's (proxycfg, netsh winhttp).
    void chooseProxy()
    {
        if (legacy::ProxySettings::loopback(m_file.server()) || (m_own && m_own->none()))
        {
            return use({ WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr });
        }

        if (m_own)
        {
            std::wstring name = Wide::of(m_own->text());
            return use({ WINHTTP_ACCESS_TYPE_NAMED_PROXY, name.data(), nullptr });
        }

        WINHTTP_CURRENT_USER_IE_PROXY_CONFIG c = {};

        if (!m_w.settings(&c))
        {
            return;
        }

        const Freer script{ c.lpszAutoConfigUrl }, servers{ c.lpszProxy }, bypass{ c.lpszProxyBypass };

        if ((c.fAutoDetect || script.p) && byScript(script.p))
        {
            return;
        }

        if (servers.p)
        {
            use({ WINHTTP_ACCESS_TYPE_NAMED_PROXY, servers.p, bypass.p });
        }
    }

    bool byScript(const wchar_t* script)
    {
        WINHTTP_AUTOPROXY_OPTIONS o = {};
        o.dwFlags = script ? WINHTTP_AUTOPROXY_CONFIG_URL : WINHTTP_AUTOPROXY_AUTO_DETECT;
        o.dwAutoDetectFlags = script ? 0 : WINHTTP_AUTO_DETECT_TYPE_DHCP | WINHTTP_AUTO_DETECT_TYPE_DNS_A;
        o.lpszAutoConfigUrl = script;
        WINHTTP_PROXY_INFO found = {};

        if (!m_w.proxyForUrl(m_session, Wide::of(m_file.text()).c_str(), &o, &found))
        {
            return false;
        }

        const Freer servers{ found.lpszProxy }, bypass{ found.lpszProxyBypass };
        use(found);
        return true;
    }

    void use(WINHTTP_PROXY_INFO info) const { m_w.setOption(m_request, WINHTTP_OPTION_PROXY, &info, sizeof info); }

    bool once(std::string* why) const
    {
        if (m_w.send(m_request, nullptr, 0, nullptr, 0, 0, 0) && m_w.receive(m_request, nullptr))
        {
            return true;
        }

        const DWORD e = GetLastError();
        *why = e == ERROR_WINHTTP_SECURE_FAILURE
                   ? "Windows does not trust its certificate, or cannot speak its kind of https"
               : e == ERROR_WINHTTP_NAME_NOT_RESOLVED ? "that name is not known"
               : e == ERROR_WINHTTP_CANNOT_CONNECT    ? "nobody answers on port " + std::to_string(m_file.port())
               : e == ERROR_WINHTTP_TIMEOUT ? "no answer"
                                            : "the connection failed (Windows error " + std::to_string(e) + ")";
        return false;
    }

    DWORD status() const
    {
        DWORD code = 0, size = sizeof code;
        m_w.headers(m_request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                    &code, &size, WINHTTP_NO_HEADER_INDEX);
        return code;
    }

    const WinHttp& m_w;
    legacy::Address m_file;
    std::optional<legacy::Proxy> m_own;
    Handle m_session, m_server, m_request;
    bool m_safe = false;
};

class Answer : public legacy::Stream
{
public:
    explicit Answer(std::unique_ptr<Request> r)
        : m_r(std::move(r))
    {}

    std::ptrdiff_t read(char* to, std::size_t max) override { return m_r->read(to, max); }

    bool write(const char*, std::size_t) override { return false; }

    bool finish() override { return true; }

private:
    std::unique_ptr<Request> m_r;
};

} // namespace

bool NtWeb::there()
{
    return WinHttp::get() != nullptr;
}

std::unique_ptr<legacy::Stream> NtWeb::fetch(const legacy::Address& file, const std::optional<legacy::Proxy>& own,
                                             int patience, legacy::Host::Answer* answer, std::string* why)
{
    const WinHttp* w = WinHttp::get();

    if (!w)
    {
        *why = "this Windows cannot fetch that";
        return nullptr;
    }

    auto request = std::make_unique<Request>(*w, file, own, patience);

    if (!request->ask(why))
    {
        answer->elsewhere = request->elsewhere();
        return nullptr;
    }

    answer->length = request->length();
    return std::make_unique<Answer>(std::move(request));
}

} // namespace updraft::win9x
