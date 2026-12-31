#include "WindowsProxy.h"
#include "../Session.h"
#include "updraft/io/ProxyRules.h"
#include "updraft/io/SystemProxy.h"

#include <windows.h>
#include <winhttp.h>
#include <optional>
#include <utility>

namespace updraft::io
{

namespace
{

std::string narrow(const wchar_t* w)
{
    if (!w || !*w)
    {
        return {};
    }

    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string out(std::size_t(n > 0 ? n : 1), '\0');

    WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
    out.resize(std::size_t(n > 0 ? n - 1 : 0));
    return out;
}

// Takes a WinHTTP string and frees it.
std::string take(LPWSTR& w)
{
    std::string text = narrow(w);

    if (w)
    {
        GlobalFree(w);
    }

    w = nullptr;
    return text;
}

}

std::wstring WindowsProxy::widen(const std::string& s)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring out(std::size_t(n > 0 ? n : 1), L'\0');

    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
    out.resize(std::size_t(n > 0 ? n - 1 : 0));
    return out;
}

// WPAD or the PAC script for `url`; nullopt when neither answered (the static settings apply).
std::optional<ProxyChoice> WindowsProxy::autoProxy(const std::string& url, bool autoDetect, const std::string& pacUrl)
{
    Session session;
    session.h = WinHttpOpen(L"Updraft proxy lookup", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                            WINHTTP_NO_PROXY_BYPASS, 0);

    if (!session.h)
    {
        return std::nullopt;
    }

    const int ms = int(SystemProxy::kPacTimeout.count());

    WinHttpSetTimeouts(session.h, ms, ms, ms, ms);

    const std::wstring wurl = widen(url.substr(0, 2083));
    const std::wstring wpac = widen(pacUrl);
    WINHTTP_AUTOPROXY_OPTIONS opt{};

    // auto-detect first, then the script, as Qt does (both at once tries WPAD on every URL)
    if (autoDetect)
    {
        opt.dwFlags = WINHTTP_AUTOPROXY_AUTO_DETECT;
        opt.dwAutoDetectFlags = WINHTTP_AUTO_DETECT_TYPE_DHCP | WINHTTP_AUTO_DETECT_TYPE_DNS_A;
    }
    else
    {
        opt.dwFlags = WINHTTP_AUTOPROXY_CONFIG_URL;
        opt.lpszAutoConfigUrl = wpac.c_str();
    }

    WINHTTP_PROXY_INFO info{};
    bool ok = WinHttpGetProxyForUrl(session.h, wurl.c_str(), &opt, &info);

    if (!ok && autoDetect && !pacUrl.empty() && GetLastError() == ERROR_WINHTTP_AUTODETECTION_FAILED)
    {
        opt = {};
        opt.dwFlags = WINHTTP_AUTOPROXY_CONFIG_URL;
        opt.lpszAutoConfigUrl = wpac.c_str();
        ok = WinHttpGetProxyForUrl(session.h, wurl.c_str(), &opt, &info);
    }

    if (!ok)
    {
        return std::nullopt;
    }

    const std::string list = take(info.lpszProxy);
    const std::string bypass = take(info.lpszProxyBypass);

    if (info.dwAccessType == WINHTTP_ACCESS_TYPE_NO_PROXY)
    {
        return ProxyChoice::direct();
    }

    const ProxySettings found = ProxyRules::fromWindows(list, bypass);

    if (ProxyRules::excluded(found, ProxyRules::hostOf(url)))
    {
        return ProxyChoice::direct();
    }

    return ProxyRules::choose(found, url);
}

ProxyChoice WindowsProxy::forUrl(const std::string& url)
{
    const std::string host = ProxyRules::hostOf(url);

    if (ProxyRules::isLocal(host))
    {
        return ProxyChoice::direct();
    }

    WINHTTP_CURRENT_USER_IE_PROXY_CONFIG ie{};
    std::string list;
    std::string bypass;
    std::string pac;
    const bool hasUser = WinHttpGetIEProxyConfigForCurrentUser(&ie);

    if (hasUser)
    {
        pac = take(ie.lpszAutoConfigUrl);
        list = take(ie.lpszProxy);
        bypass = take(ie.lpszProxyBypass);
    }

    // no user settings (a service): the machine's WinHTTP default
    WINHTTP_PROXY_INFO def{};
    if (list.empty() && bypass.empty() && WinHttpGetDefaultProxyConfiguration(&def))
    {
        std::string defaultList = take(def.lpszProxy);
        std::string defaultBypass = take(def.lpszProxyBypass);
        if (def.dwAccessType == WINHTTP_ACCESS_TYPE_NAMED_PROXY)
        {
            list = std::move(defaultList);
            bypass = std::move(defaultBypass);
        }
    }

    if ((hasUser && ie.fAutoDetect) || !pac.empty())
    {
        if (const auto choice = autoProxy(url, hasUser && ie.fAutoDetect, pac))
        {
            return *choice;
        }
    }

    const ProxySettings settings = ProxyRules::fromWindows(list, bypass);

    if (ProxyRules::excluded(settings, host))
    {
        return ProxyChoice::direct();
    }

    return ProxyRules::choose(settings, url);
}

} // namespace updraft::io
