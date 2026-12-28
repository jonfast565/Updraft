#include "Request.h"

#include "Freer.h"
#include "Wide.h"
#include "WinHttp.h"
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Proxy.h"
#include "updraft/legacy/ProxySettings.h"

#include <cstdio>
#include <cstdlib>
#include <winhttp.h>

namespace updraft::win9x
{

Request::Request(const WinHttp& w, const legacy::Address& file, const std::optional<legacy::Proxy>& own, int patience)
    : m_w(w),
      m_file(file),
      m_own(own),
      m_session(w, w.open(L"Updraft", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0)),
      m_server(w, m_session ? w.connect(m_session, Wide::of(file.server()).c_str(), INTERNET_PORT(file.port()), 0)
                            : nullptr),
      m_request(w, m_server ? w.openRequest(m_server, L"GET", Wide::of(file.path().empty() ? "/" : file.path()).c_str(),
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
    DWORD off = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS;
    DWORD high = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;

    m_safe = w.setOption(m_request, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off) &&
             w.setOption(m_request, WINHTTP_OPTION_AUTOLOGON_POLICY, &high, sizeof high);
    modernTls();
    chooseProxy();
}

bool Request::ask(std::string* why)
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
        m_w.credentials(m_request, WINHTTP_AUTH_TARGET_PROXY, WINHTTP_AUTH_SCHEME_BASIC, Wide::of(m_own->user).c_str(),
                        Wide::of(m_own->password).c_str(), nullptr);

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

std::int64_t Request::length() const
{
    wchar_t text[24] = {};
    DWORD size = sizeof text - sizeof text[0];

    return m_w.headers(m_request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, text, &size,
                       WINHTTP_NO_HEADER_INDEX)
               ? wcstoll(text, nullptr, 10)
               : -1;
}

std::string Request::elsewhere() const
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

void Request::modernTls() const
{
    constexpr DWORD kTls10 = 0x80;
    constexpr DWORD kTls11 = 0x200;
    constexpr DWORD kTls12 = 0x800;
    DWORD all = kTls10 | kTls11 | kTls12;
    DWORD oldest = kTls10;
    if (!m_w.setOption(m_session, WINHTTP_OPTION_SECURE_PROTOCOLS, &all, sizeof all))
    {
        m_w.setOption(m_session, WINHTTP_OPTION_SECURE_PROTOCOLS, &oldest, sizeof oldest);
    }
}

void Request::chooseProxy()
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

    const Freer script
    {
        c.lpszAutoConfigUrl
    };

    const Freer servers
    {
        c.lpszProxy
    };

    const Freer bypass
    {
        c.lpszProxyBypass
    };

    if ((c.fAutoDetect || script.p) && byScript(script.p))
    {
        return;
    }

    if (servers.p)
    {
        use({ WINHTTP_ACCESS_TYPE_NAMED_PROXY, servers.p, bypass.p });
    }
}

bool Request::byScript(const wchar_t* script)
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

    const Freer servers
    {
        found.lpszProxy
    };

    const Freer bypass
    {
        found.lpszProxyBypass
    };

    use(found);
    return true;
}

bool Request::once(std::string* why) const
{
    if (m_w.send(m_request, nullptr, 0, nullptr, 0, 0, 0) && m_w.receive(m_request, nullptr))
    {
        return true;
    }

    const DWORD lastError = GetLastError();
    *why = lastError == ERROR_WINHTTP_SECURE_FAILURE
               ? "Windows does not trust its certificate, or cannot speak its kind of https"
           : lastError == ERROR_WINHTTP_NAME_NOT_RESOLVED ? "that name is not known"
           : lastError == ERROR_WINHTTP_CANNOT_CONNECT    ? "nobody answers on port " + std::to_string(m_file.port())
           : lastError == ERROR_WINHTTP_TIMEOUT
               ? "no answer"
               : "the connection failed (Windows error " + std::to_string(lastError) + ")";

    return false;
}

} // namespace updraft::win9x
