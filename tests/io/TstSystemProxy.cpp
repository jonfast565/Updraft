// io::ProxyRules (Qt's rules for system proxy settings), io::SystemProxy (the OS readers: macOS here; the Windows
// strings through the shared parser) and PAC scripts served by libs/httpserver.
#include "support/Test.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"
#include "updraft/io/ProxyRules.h"
#include "updraft/io/SystemProxy.h"
#ifdef __APPLE__
#include "updraft/io/MacProxy.h"
#endif
#ifdef __APPLE__
#include "support/ElapsedTimer.h"
#endif

#include <mutex>
#ifdef __APPLE__
#include <CFNetwork/CFNetwork.h>
#include <CoreFoundation/CoreFoundation.h>
#endif

using namespace updraft;
using io::Proxy;
using io::ProxyChoice;
using io::ProxyRules;
using io::ProxySettings;

namespace
{

Proxy httpProxy(std::string host, int port)
{
    return Proxy
    {
        false,
        std::move(host),
        port,
        {},
        {}
    };
}

Proxy socks(std::string host, int port)
{
    return Proxy
    {
        true,
        std::move(host),
        port,
        {},
        {}
    };
}

}

class TstSystemProxy
{
    std::unique_ptr<http::HttpServer> m_server;
    std::mutex m_lock;
    std::vector<http::ResponderPtr> m_held; // /slow.pac never answers

    std::string url(const char* path) const { return "http://127.0.0.1:" + std::to_string(m_server->port()) + path; }

public:
    void initTestCase()
    {
        const auto answerRequest = [this](const http::ResponderPtr& s, const http::Request& r)
        {
            if (r.path == "/proxy.pac")
            {
                return s->send(200, R"(function FindProxyForURL(url, host) {
                    if (host == "via.example") return "PROXY 10.1.2.3:3128";
                    if (host == "socks.example") return "SOCKS 10.1.2.4:1080";
                    return "DIRECT";
                })",
                               { { "Content-Type", "application/x-ns-proxy-autoconfig" } });
            }

            if (r.path == "/slow.pac")
            {
                std::lock_guard guard(m_lock);

                return m_held.push_back(s);
            }

            s->send(404, "nope");
        };

        m_server = std::make_unique<http::HttpServer>(http::HttpServer::Options{}, answerRequest);

        std::string err;

        REQUIRE_MESSAGE(m_server->start(&err), err.c_str());
    }

    void cleanupTestCase() { m_server.reset(); }

    void localHostsNeverUseAProxy()
    {
        for (const char* h : { "localhost", "localhost.localdomain", "127.0.0.1", "127.4.5.6", "::1" })
        {
            REQUIRE_MESSAGE(ProxyRules::isLocal(h), h);
        }

        for (const char* h : { "example.com", "128.0.0.1", "::2", "mylocalhost" })
        {
            REQUIRE_MESSAGE(!ProxyRules::isLocal(h), h);
        }

        ProxySettings settings;
        settings.http = httpProxy("p", 1);

        UPDRAFT_COMPARE(ProxyRules::choose(settings, "http://127.0.0.1:8080/x"), ProxyChoice::direct());
        UPDRAFT_COMPARE(ProxyRules::choose(settings, "http://[::1]/x"), ProxyChoice::direct());
        UPDRAFT_COMPARE(io::SystemProxy::forUrl("http://localhost:1/"), ProxyChoice::direct());
    }

    void wildcardsAndSubnets()
    {
        REQUIRE(ProxyRules::wildcardMatch("*.local", "printer.LOCAL"));
        REQUIRE(!ProxyRules::wildcardMatch("*.local", "local"));
        REQUIRE(ProxyRules::wildcardMatch("intra?.corp", "intra1.corp"));
        REQUIRE(ProxyRules::wildcardMatch("*", "anything"));
        REQUIRE(!ProxyRules::wildcardMatch("a*b", "acd"));
        REQUIRE(ProxyRules::inSubnet("169.254.3.4", "169.254/16"));
        REQUIRE(!ProxyRules::inSubnet("169.255.3.4", "169.254/16"));
        REQUIRE(ProxyRules::inSubnet("10.9.8.7", "10.0.0.0/8"));
        REQUIRE(ProxyRules::inSubnet("192.168.1.5", "192.168.1.5"));
        REQUIRE(!ProxyRules::inSubnet("192.168.1.6", "192.168.1.5"));
        REQUIRE(ProxyRules::inSubnet("fe80::1", "fe80::/10"));
        REQUIRE(!ProxyRules::inSubnet("10.0.0.1", "fe80::/10")); // families differ

        for (const char* bad : { "10.0.0.0/33", "10.0.0.0/x", "300.1/8", "", "not-a-net" })
        {
            REQUIRE_MESSAGE(!ProxyRules::inSubnet("10.0.0.1", bad), bad);
        }

        REQUIRE(!ProxyRules::inSubnet("host.example", "10.0.0.0/8"));
    }

    void eachSchemeGetsItsProxy()
    {
        ProxySettings settings;
        settings.http = httpProxy("h", 3128);
        settings.https = httpProxy("s", 3129);

        UPDRAFT_COMPARE(ProxyRules::choose(settings, "http://example.com/"), ProxyChoice::via(httpProxy("h", 3128)));
        UPDRAFT_COMPARE(ProxyRules::choose(settings, "https://example.com/"), ProxyChoice::via(httpProxy("s", 3129)));
        settings.http.reset(); // http falls back to SOCKS, then to the HTTPS proxy
        UPDRAFT_COMPARE(ProxyRules::choose(settings, "http://example.com/"), ProxyChoice::via(httpProxy("s", 3129)));
        settings.socks = socks("k", 1080);
        UPDRAFT_COMPARE(ProxyRules::choose(settings, "http://example.com/"), ProxyChoice::via(socks("k", 1080)));

        ProxySettings onlyHttp;
        onlyHttp.http = httpProxy("h", 3128);

        UPDRAFT_COMPARE(ProxyRules::choose(onlyHttp, "https://example.com/"), ProxyChoice::direct()); // as Qt on macOS
        UPDRAFT_COMPARE(ProxyRules::choose(ProxySettings{}, "https://example.com/"), ProxyChoice::direct());
    }

    void windowsStrings()
    {
        const ProxySettings all = ProxyRules::fromWindows("proxy.corp:8888", "");

        UPDRAFT_COMPARE(all.http, std::optional(httpProxy("proxy.corp", 8888)));
        UPDRAFT_COMPARE(all.https, std::optional(httpProxy("proxy.corp", 8888)));

        const ProxySettings tagged =
            ProxyRules::fromWindows("http=a:1;https=b:2 socks=s:3", "<local>;*.corp;10.0.0.0/8");

        UPDRAFT_COMPARE(tagged.http, std::optional(httpProxy("a", 1)));
        UPDRAFT_COMPARE(tagged.https, std::optional(httpProxy("b", 2)));
        UPDRAFT_COMPARE(tagged.socks, std::optional(socks("s", 3)));
        REQUIRE(tagged.excludeSimpleHosts);
        UPDRAFT_COMPARE(tagged.exceptions, (std::vector<std::string>{ "*.corp", "10.0.0.0/8" }));

        // no entry tagged for https: Qt hands over the whole list, so the first one
        UPDRAFT_COMPARE(ProxyRules::fromWindows("http=a:1", "").https, std::optional(httpProxy("a", 1)));

        // default ports, explicit schemes, and entries Qt skips
        UPDRAFT_COMPARE(ProxyRules::fromWindows("socks=s", "").socks, std::optional(socks("s", 1080)));
        UPDRAFT_COMPARE(ProxyRules::fromWindows("http=socks5://s:9", "").http, std::optional(socks("s", 9)));
        UPDRAFT_COMPARE(ProxyRules::fromWindows("h", "").http, std::optional(httpProxy("h", 8080)));

        const ProxySettings skipped = ProxyRules::fromWindows("ftp=f:21;http=bad:99999;http=:1;https=ok:443", "");

        UPDRAFT_COMPARE(skipped.https, std::optional(httpProxy("ok", 443)));
        UPDRAFT_COMPARE(skipped.http, std::optional(httpProxy("ok", 443)));
        UPDRAFT_COMPARE(ProxyRules::fromWindows("", ""), ProxySettings{});
    }

#ifdef __APPLE__
    void macDictionaries()
    {
        const auto num = [](int v)
        {
            return CFNumberCreate(nullptr, kCFNumberIntType, &v);
        };

        const auto str = [](const char* s)
        {
            return CFStringCreateWithCString(nullptr, s, kCFStringEncodingUTF8);
        };

        CFMutableDictionaryRef dictionary =
            CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);

        const auto put = [&](CFStringRef k, CFTypeRef v)
        {
            CFDictionarySetValue(dictionary, k, v);
            CFRelease(v);
        };

        put(kCFNetworkProxiesHTTPEnable, num(1));
        put(kCFNetworkProxiesHTTPProxy, str("web.corp"));
        put(kCFNetworkProxiesHTTPPort, num(3128));
        put(kCFNetworkProxiesHTTPSEnable, num(0)); // disabled: ignored
        put(kCFNetworkProxiesHTTPSProxy, str("off.corp"));
        put(kCFNetworkProxiesHTTPSPort, num(1));
        put(kCFNetworkProxiesSOCKSEnable, num(1));
        put(kCFNetworkProxiesSOCKSProxy, str("socks.corp"));
        put(kCFNetworkProxiesSOCKSPort, num(1080));
        put(kCFNetworkProxiesExcludeSimpleHostnames, num(1));

        const void* items[] = { str("*.local"), str("169.254/16") };

        put(kCFNetworkProxiesExceptionsList, CFArrayCreate(nullptr, items, 2, &kCFTypeArrayCallBacks));
        CFRelease(items[0]);
        CFRelease(items[1]);

        const ProxySettings settings = io::MacProxy::fromDictionary(dictionary);

        CFRelease(dictionary);
        UPDRAFT_COMPARE(settings.http, std::optional(httpProxy("web.corp", 3128)));
        REQUIRE(!settings.https);
        UPDRAFT_COMPARE(settings.socks, std::optional(socks("socks.corp", 1080)));
        REQUIRE(settings.excludeSimpleHosts);
        UPDRAFT_COMPARE(settings.exceptions, (std::vector<std::string>{ "*.local", "169.254/16" }));
        REQUIRE(settings.pacUrl.empty());
        UPDRAFT_COMPARE(ProxyRules::choose(settings, "https://example.com/"),
                        ProxyChoice::via(socks("socks.corp", 1080)));
        UPDRAFT_COMPARE(io::MacProxy::fromDictionary(nullptr), ProxySettings{});
    }

    // This machine's own settings, whatever they are, decide consistently with the rules.
    void macLiveSettings()
    {
        const CFDictionaryRef dictionary = CFNetworkCopySystemProxySettings();

        REQUIRE(dictionary);

        const ProxySettings settings = io::MacProxy::fromDictionary(dictionary);

        CFRelease(dictionary);

        const ProxyChoice live = io::SystemProxy::forUrl("https://example.com/");

        REQUIRE(live.kind != ProxyChoice::Kind::Environment);

        if (settings.pacUrl.empty())
        {
            UPDRAFT_COMPARE(live, ProxyRules::choose(settings, "https://example.com/"));
        }

        if (ProxyRules::excluded(settings, "printer.local"))
        {
            UPDRAFT_COMPARE(io::SystemProxy::forUrl("http://printer.local/"), ProxyChoice::direct());
        }
    }

    void pacScripts()
    {
        const std::string pac = url("/proxy.pac");

        UPDRAFT_COMPARE(io::MacProxy::runPac(pac, "http://via.example/a", std::chrono::seconds(10)),
                        ProxyChoice::via(httpProxy("10.1.2.3", 3128)));
        UPDRAFT_COMPARE(io::MacProxy::runPac(pac, "https://socks.example/a", std::chrono::seconds(10)),
                        ProxyChoice::via(socks("10.1.2.4", 1080)));
        UPDRAFT_COMPARE(io::MacProxy::runPac(pac, "http://other.example/", std::chrono::seconds(10)),
                        ProxyChoice::direct());
        UPDRAFT_COMPARE(io::MacProxy::runPac(url("/missing.pac"), "http://via.example/", std::chrono::seconds(10)),
                        ProxyChoice::direct());
        UPDRAFT_COMPARE(io::MacProxy::runPac("not a url", "http://via.example/", std::chrono::seconds(10)),
                        ProxyChoice::direct());
    }

    void aPacThatNeverAnswersTimesOut()
    {
        ::updraft::test::ElapsedTimer t;

        t.start();
        UPDRAFT_COMPARE(io::MacProxy::runPac(url("/slow.pac"), "http://via.example/", std::chrono::milliseconds(300)),
                        ProxyChoice::direct());
        REQUIRE_MESSAGE(t.elapsed() < 3000, (std::to_string(t.elapsed())).c_str());
    }
#endif

    void exceptionsAndSimpleNames()
    {
        ProxySettings settings;
        settings.exceptions = { "*.local", "169.254/16" };

        REQUIRE(ProxyRules::excluded(settings, "printer.local"));
        REQUIRE(ProxyRules::excluded(settings, "169.254.10.20"));
        REQUIRE(!ProxyRules::excluded(settings, "example.com"));
        REQUIRE(!ProxyRules::excluded(settings, "intranet")); // simple names only with the option
        settings.excludeSimpleHosts = true;
        REQUIRE(ProxyRules::excluded(settings, "intranet"));
        REQUIRE(ProxyRules::excluded(settings, "")); // no host: nothing to proxy
    }
};

UPDRAFT_CASE(TstSystemProxy, localHostsNeverUseAProxy)
UPDRAFT_CASE(TstSystemProxy, wildcardsAndSubnets)
UPDRAFT_CASE(TstSystemProxy, eachSchemeGetsItsProxy)
UPDRAFT_CASE(TstSystemProxy, windowsStrings)
#ifdef __APPLE__
UPDRAFT_CASE(TstSystemProxy, macDictionaries)
UPDRAFT_CASE(TstSystemProxy, macLiveSettings)
UPDRAFT_CASE(TstSystemProxy, pacScripts)
UPDRAFT_CASE(TstSystemProxy, aPacThatNeverAnswersTimesOut)
#endif
UPDRAFT_CASE(TstSystemProxy, exceptionsAndSimpleNames)
