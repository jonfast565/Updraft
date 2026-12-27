#include "updraft/io/SystemProxy.h"

#ifdef __APPLE__
#include <CFNetwork/CFNetwork.h>
#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <cstring>

#include <memory>
#include <type_traits>
#elif defined(_WIN32)
#include <windows.h>
#include <winhttp.h>
#endif

namespace updraft::io
{

#ifdef __APPLE__
namespace
{

// Owns one CoreFoundation reference.
struct CfRelease
{
    void operator()(CFTypeRef r) const
    {
        if (r)
        {
            CFRelease(r);
        }
    }
};

template <typename T>
using Cf = std::unique_ptr<std::remove_pointer_t<T>, CfRelease>;

std::string text(CFTypeRef v)
{
    if (!v || CFGetTypeID(v) != CFStringGetTypeID())
    {
        return {};
    }

    const auto s = static_cast<CFStringRef>(v);

    if (const char* fast = CFStringGetCStringPtr(s, kCFStringEncodingUTF8))
    {
        return fast;
    }

    std::string out(std::size_t(CFStringGetMaximumSizeForEncoding(CFStringGetLength(s), kCFStringEncodingUTF8)) + 1,
                    '\0');

    if (!CFStringGetCString(s, out.data(), CFIndex(out.size()), kCFStringEncodingUTF8))
    {
        return {};
    }

    out.resize(std::strlen(out.c_str()));
    return out;
}

int number(CFTypeRef v)
{
    int n = 0;

    if (v && CFGetTypeID(v) == CFNumberGetTypeID())
    {
        CFNumberGetValue(static_cast<CFNumberRef>(v), kCFNumberIntType, &n);
    }

    return n;
}

Cf<CFStringRef> cfString(const std::string& s)
{
    return Cf<CFStringRef>(CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(s.data()), CFIndex(s.size()),
                                                   kCFStringEncodingUTF8, false));
}

// One of the dictionary's proxies: enabled, with a host and a port.
std::optional<Proxy> entry(CFDictionaryRef d, CFStringRef enable, CFStringRef host, CFStringRef port, bool socks5)
{
    if (!number(CFDictionaryGetValue(d, enable)))
    {
        return std::nullopt;
    }

    Proxy p;
    p.socks5 = socks5;
    p.host = text(CFDictionaryGetValue(d, host));
    p.port = number(CFDictionaryGetValue(d, port));

    if (p.host.empty() || p.port <= 0)
    {
        return std::nullopt;
    }

    return p;
}

// A proxy CFNetwork chose (a PAC result): the first usable one, None meaning direct.
std::optional<ProxyChoice> choiceOf(CFDictionaryRef d)
{
    const CFTypeRef type = CFDictionaryGetValue(d, kCFProxyTypeKey);

    if (!type || CFGetTypeID(type) != CFStringGetTypeID())
    {
        return std::nullopt;
    }

    const auto t = static_cast<CFStringRef>(type);

    if (CFEqual(t, kCFProxyTypeNone))
    {
        return ProxyChoice::direct();
    }

    const bool socks = CFEqual(t, kCFProxyTypeSOCKS);

    if (!socks && !CFEqual(t, kCFProxyTypeHTTP) && !CFEqual(t, kCFProxyTypeHTTPS))
    {
        return std::nullopt; // HTTPS: an HTTP proxy
    }

    Proxy p;
    p.socks5 = socks;
    p.host = text(CFDictionaryGetValue(d, kCFProxyHostNameKey));
    p.port = number(CFDictionaryGetValue(d, kCFProxyPortNumberKey));
    p.user = text(CFDictionaryGetValue(d, kCFProxyUsernameKey));
    p.password = text(CFDictionaryGetValue(d, kCFProxyPasswordKey));

    if (p.host.empty() || p.port <= 0)
    {
        return std::nullopt;
    }

    return ProxyChoice::via(std::move(p));
}

struct PacRun
{
    bool done = false;
    Cf<CFArrayRef> proxies;
};

void pacDone(void* client, CFArrayRef proxies, CFErrorRef)
{
    auto* run = static_cast<PacRun*>(client);
    run->done = true;

    if (proxies)
    {
        run->proxies.reset(static_cast<CFArrayRef>(CFRetain(proxies)));
    }
}

} // namespace

ProxySettings SystemProxy::fromDictionary(const void* cfDictionary)
{
    ProxySettings s;

    if (!cfDictionary || CFGetTypeID(cfDictionary) != CFDictionaryGetTypeID())
    {
        return s;
    }

    const auto d = static_cast<CFDictionaryRef>(cfDictionary);
    s.http = entry(d, kCFNetworkProxiesHTTPEnable, kCFNetworkProxiesHTTPProxy, kCFNetworkProxiesHTTPPort, false);
    s.https = entry(d, kCFNetworkProxiesHTTPSEnable, kCFNetworkProxiesHTTPSProxy, kCFNetworkProxiesHTTPSPort, false);
    s.socks = entry(d, kCFNetworkProxiesSOCKSEnable, kCFNetworkProxiesSOCKSProxy, kCFNetworkProxiesSOCKSPort, true);
    s.excludeSimpleHosts = number(CFDictionaryGetValue(d, kCFNetworkProxiesExcludeSimpleHostnames)) != 0;

    if (number(CFDictionaryGetValue(d, kCFNetworkProxiesProxyAutoConfigEnable)))
    {
        s.pacUrl = text(CFDictionaryGetValue(d, kCFNetworkProxiesProxyAutoConfigURLString));
    }

    const CFTypeRef list = CFDictionaryGetValue(d, kCFNetworkProxiesExceptionsList);
    if (list && CFGetTypeID(list) == CFArrayGetTypeID())
    {
        const auto a = static_cast<CFArrayRef>(list);
        for (CFIndex i = 0; i < CFArrayGetCount(a); ++i)
        {
            if (std::string e = text(CFArrayGetValueAtIndex(a, i)); !e.empty())
            {
                s.exceptions.push_back(std::move(e));
            }
        }
    }

    return s;
}

ProxyChoice SystemProxy::runPac(const std::string& pacUrl, const std::string& url, std::chrono::milliseconds timeout)
{
    const auto pacStr = cfString(pacUrl), urlStr = cfString(url);
    const Cf<CFURLRef> pac(pacStr ? CFURLCreateWithString(nullptr, pacStr.get(), nullptr) : nullptr);
    const Cf<CFURLRef> target(urlStr ? CFURLCreateWithString(nullptr, urlStr.get(), nullptr) : nullptr);

    if (!pac || !target)
    {
        return ProxyChoice::direct();
    }

    PacRun run;
    CFStreamClientContext ctx{ 0, &run, nullptr, nullptr, nullptr };
    const Cf<CFRunLoopSourceRef> source(
        CFNetworkExecuteProxyAutoConfigurationURL(pac.get(), target.get(), &pacDone, &ctx));

    if (!source)
    {
        return ProxyChoice::direct();
    }

    const CFStringRef mode = CFSTR("updraftPacMode");
    CFRunLoopAddSource(CFRunLoopGetCurrent(), source.get(), mode);

    const auto end = std::chrono::steady_clock::now() + timeout;
    while (!run.done && std::chrono::steady_clock::now() < end)
    {
        const auto left = std::chrono::duration<double>(end - std::chrono::steady_clock::now()).count();
        CFRunLoopRunInMode(mode, std::max(left, 0.0), true);
    }

    CFRunLoopRemoveSource(CFRunLoopGetCurrent(), source.get(), mode);
    CFRunLoopSourceInvalidate(source.get()); // a late answer goes nowhere

    if (!run.proxies)
    {
        return ProxyChoice::direct();
    }

    for (CFIndex i = 0; i < CFArrayGetCount(run.proxies.get()); ++i)
    {
        const CFTypeRef d = CFArrayGetValueAtIndex(run.proxies.get(), i);

        if (CFGetTypeID(d) != CFDictionaryGetTypeID())
        {
            continue;
        }

        if (const auto c = choiceOf(static_cast<CFDictionaryRef>(d)))
        {
            return *c;
        }
    }

    return ProxyChoice::direct();
}

ProxyChoice SystemProxy::forUrl(const std::string& url)
{
    const std::string host = ProxyRules::hostOf(url);

    if (ProxyRules::isLocal(host))
    {
        return ProxyChoice::direct();
    }

    const Cf<CFDictionaryRef> dict(CFNetworkCopySystemProxySettings());

    if (!dict)
    {
        return ProxyChoice::direct();
    }

    const ProxySettings s = fromDictionary(dict.get());

    if (ProxyRules::excluded(s, host))
    {
        return ProxyChoice::direct();
    }

    if (!s.pacUrl.empty())
    {
        return runPac(s.pacUrl, url, kPacTimeout);
    }

    return ProxyRules::choose(s, url);
}

#elif defined(_WIN32)
// ---------- Windows (untested) ----------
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

std::wstring widen(const std::string& s)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring out(std::size_t(n > 0 ? n : 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
    out.resize(std::size_t(n > 0 ? n - 1 : 0));
    return out;
}

// Takes a WinHTTP string and frees it.
std::string take(LPWSTR& w)
{
    std::string s = narrow(w);

    if (w)
    {
        GlobalFree(w);
    }

    w = nullptr;
    return s;
}

struct Session
{
    HINTERNET h = nullptr;

    ~Session()
    {
        if (h)
        {
            WinHttpCloseHandle(h);
        }
    }
};

// WPAD or the PAC script for `url`; nullopt when neither answered (the static settings apply).
std::optional<ProxyChoice> autoProxy(const std::string& url, bool autoDetect, const std::string& pacUrl)
{
    Session s;
    s.h = WinHttpOpen(L"Updraft proxy lookup", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                      WINHTTP_NO_PROXY_BYPASS, 0);

    if (!s.h)
    {
        return std::nullopt;
    }

    const int ms = int(SystemProxy::kPacTimeout.count());
    WinHttpSetTimeouts(s.h, ms, ms, ms, ms);
    const std::wstring wurl = widen(url.substr(0, 2083)), wpac = widen(pacUrl);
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
    bool ok = WinHttpGetProxyForUrl(s.h, wurl.c_str(), &opt, &info);

    if (!ok && autoDetect && !pacUrl.empty() && GetLastError() == ERROR_WINHTTP_AUTODETECTION_FAILED)
    {
        opt = {};
        opt.dwFlags = WINHTTP_AUTOPROXY_CONFIG_URL;
        opt.lpszAutoConfigUrl = wpac.c_str();
        ok = WinHttpGetProxyForUrl(s.h, wurl.c_str(), &opt, &info);
    }

    if (!ok)
    {
        return std::nullopt;
    }

    const std::string list = take(info.lpszProxy), bypass = take(info.lpszProxyBypass);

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

} // namespace

ProxyChoice SystemProxy::forUrl(const std::string& url)
{
    const std::string host = ProxyRules::hostOf(url);

    if (ProxyRules::isLocal(host))
    {
        return ProxyChoice::direct();
    }

    WINHTTP_CURRENT_USER_IE_PROXY_CONFIG ie{};
    std::string list, bypass, pac;
    const bool hasUser = WinHttpGetIEProxyConfigForCurrentUser(&ie);

    if (hasUser)
    {
        pac = take(ie.lpszAutoConfigUrl);
        list = take(ie.lpszProxy);
        bypass = take(ie.lpszProxyBypass);
    }

    if (list.empty() && bypass.empty())
    { // no user settings (a service): the machine's WinHTTP default
        WINHTTP_PROXY_INFO def{};
        if (WinHttpGetDefaultProxyConfiguration(&def))
        {
            std::string l = take(def.lpszProxy), b = take(def.lpszProxyBypass);
            if (def.dwAccessType == WINHTTP_ACCESS_TYPE_NAMED_PROXY)
            {
                list = std::move(l);
                bypass = std::move(b);
            }
        }
    }

    if ((hasUser && ie.fAutoDetect) || !pac.empty())
    {
        if (const auto c = autoProxy(url, hasUser && ie.fAutoDetect, pac))
        {
            return *c;
        }
    }

    const ProxySettings s = ProxyRules::fromWindows(list, bypass);

    if (ProxyRules::excluded(s, host))
    {
        return ProxyChoice::direct();
    }

    return ProxyRules::choose(s, url);
}

#else
ProxyChoice SystemProxy::forUrl(const std::string& url)
{
    if (ProxyRules::isLocal(ProxyRules::hostOf(url)))
    {
        return ProxyChoice::direct();
    }

    return ProxyChoice::environment();
}
#endif

} // namespace updraft::io
