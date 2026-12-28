#include "updraft/io/SystemProxy.h"

#include "CfRelease.h"
#include "PacRun.h"
#include "Session.h"
#include "updraft/io/ProxyRules.h"

#ifdef __APPLE__
#include <CFNetwork/CFNetwork.h>
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <type_traits>
#endif
#if !(defined(__APPLE__)) && (defined(_WIN32))
#include <windows.h>
#include <winhttp.h>
#endif

namespace updraft::io
{

namespace
{

#ifdef __APPLE__
template <typename T>
using Cf = std::unique_ptr<std::remove_pointer_t<T>, CfRelease>;

std::string text(CFTypeRef v)
{
    if (!v || CFGetTypeID(v) != CFStringGetTypeID())
    {
        return {};
    }

    const auto string = static_cast<CFStringRef>(v);

    if (const char* fast = CFStringGetCStringPtr(string, kCFStringEncodingUTF8))
    {
        return fast;
    }

    std::string out(
        std::size_t(CFStringGetMaximumSizeForEncoding(CFStringGetLength(string), kCFStringEncodingUTF8)) + 1, '\0');

    if (!CFStringGetCString(string, out.data(), CFIndex(out.size()), kCFStringEncodingUTF8))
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

    Proxy proxy;
    proxy.socks5 = socks5;
    proxy.host = text(CFDictionaryGetValue(d, host));
    proxy.port = number(CFDictionaryGetValue(d, port));

    if (proxy.host.empty() || proxy.port <= 0)
    {
        return std::nullopt;
    }

    return proxy;
}

// A proxy CFNetwork chose (a PAC result): the first usable one, None meaning direct.
std::optional<ProxyChoice> choiceOf(CFDictionaryRef d)
{
    const CFTypeRef type = CFDictionaryGetValue(d, kCFProxyTypeKey);

    if (!type || CFGetTypeID(type) != CFStringGetTypeID())
    {
        return std::nullopt;
    }

    const auto string = static_cast<CFStringRef>(type);

    if (CFEqual(string, kCFProxyTypeNone))
    {
        return ProxyChoice::direct();
    }

    const bool socks = CFEqual(string, kCFProxyTypeSOCKS);

    if (!socks && !CFEqual(string, kCFProxyTypeHTTP) && !CFEqual(string, kCFProxyTypeHTTPS))
    {
        return std::nullopt; // HTTPS: an HTTP proxy
    }

    Proxy proxy;
    proxy.socks5 = socks;
    proxy.host = text(CFDictionaryGetValue(d, kCFProxyHostNameKey));
    proxy.port = number(CFDictionaryGetValue(d, kCFProxyPortNumberKey));
    proxy.user = text(CFDictionaryGetValue(d, kCFProxyUsernameKey));
    proxy.password = text(CFDictionaryGetValue(d, kCFProxyPasswordKey));

    if (proxy.host.empty() || proxy.port <= 0)
    {
        return std::nullopt;
    }

    return ProxyChoice::via(std::move(proxy));
}

void pacDone(void* client, CFArrayRef proxies, CFErrorRef)
{
    auto* run = static_cast<PacRun*>(client);
    run->done = true;

    if (proxies)
    {
        run->proxies.reset(static_cast<CFArrayRef>(CFRetain(proxies)));
    }
}

#endif

}

#ifdef __APPLE__
ProxySettings SystemProxy::fromDictionary(const void* cfDictionary)
{
    ProxySettings settings;

    if (!cfDictionary || CFGetTypeID(cfDictionary) != CFDictionaryGetTypeID())
    {
        return settings;
    }

    const auto dictionary = static_cast<CFDictionaryRef>(cfDictionary);

    settings.http =
        entry(dictionary, kCFNetworkProxiesHTTPEnable, kCFNetworkProxiesHTTPProxy, kCFNetworkProxiesHTTPPort, false);
    settings.https =
        entry(dictionary, kCFNetworkProxiesHTTPSEnable, kCFNetworkProxiesHTTPSProxy, kCFNetworkProxiesHTTPSPort, false);
    settings.socks =
        entry(dictionary, kCFNetworkProxiesSOCKSEnable, kCFNetworkProxiesSOCKSProxy, kCFNetworkProxiesSOCKSPort, true);
    settings.excludeSimpleHosts =
        number(CFDictionaryGetValue(dictionary, kCFNetworkProxiesExcludeSimpleHostnames)) != 0;

    if (number(CFDictionaryGetValue(dictionary, kCFNetworkProxiesProxyAutoConfigEnable)))
    {
        settings.pacUrl = text(CFDictionaryGetValue(dictionary, kCFNetworkProxiesProxyAutoConfigURLString));
    }

    settings.exceptions = textsIn(CFDictionaryGetValue(dictionary, kCFNetworkProxiesExceptionsList));
    return settings;
}

std::vector<std::string> SystemProxy::textsIn(const void* cfArray)
{
    std::vector<std::string> texts;

    if (!cfArray || CFGetTypeID(cfArray) != CFArrayGetTypeID())
    {
        return texts;
    }

    const auto array = static_cast<CFArrayRef>(cfArray);
    for (CFIndex i = 0; i < CFArrayGetCount(array); ++i)
    {
        if (std::string one = text(CFArrayGetValueAtIndex(array, i)); !one.empty())
        {
            texts.push_back(std::move(one));
        }
    }

    return texts;
}

ProxyChoice SystemProxy::runPac(const std::string& pacUrl, const std::string& url, std::chrono::milliseconds timeout)
{
    const auto pacStr = cfString(pacUrl);
    const auto urlStr = cfString(url);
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
        const CFTypeRef type = CFArrayGetValueAtIndex(run.proxies.get(), i);

        if (CFGetTypeID(type) != CFDictionaryGetTypeID())
        {
            continue;
        }

        if (const auto choice = choiceOf(static_cast<CFDictionaryRef>(type)))
        {
            return *choice;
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

    const ProxySettings settings = fromDictionary(dict.get());

    if (ProxyRules::excluded(settings, host))
    {
        return ProxyChoice::direct();
    }

    if (!settings.pacUrl.empty())
    {
        return runPac(settings.pacUrl, url, kPacTimeout);
    }

    return ProxyRules::choose(settings, url);
}

#endif

namespace
{

#if !(defined(__APPLE__)) && (defined(_WIN32))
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
    std::string text = narrow(w);

    if (w)
    {
        GlobalFree(w);
    }

    w = nullptr;
    return text;
}

// WPAD or the PAC script for `url`; nullopt when neither answered (the static settings apply).
std::optional<ProxyChoice> autoProxy(const std::string& url, bool autoDetect, const std::string& pacUrl)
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

#endif

}

#if !(defined(__APPLE__)) && (defined(_WIN32))
ProxyChoice SystemProxy::forUrl(const std::string& url)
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

#endif
#if !(defined(__APPLE__)) && !(defined(_WIN32))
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
