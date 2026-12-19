// io::ProxyRules (Qt's rules for system proxy settings), io::SystemProxy (the OS readers: macOS here; the Windows
// strings through the shared parser) and PAC scripts served by libs/httpserver.
#include "updraft/httpserver/HttpServer.h"
#include "updraft/io/SystemProxy.h"

#include <QtTest>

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

namespace {
Proxy httpProxy(std::string host, int port) { return Proxy{false, std::move(host), port, {}, {}}; }
Proxy socks(std::string host, int port) { return Proxy{true, std::move(host), port, {}, {}}; }
} // namespace

class TstSystemProxy : public QObject {
    Q_OBJECT
    std::unique_ptr<http::HttpServer> m_server;
    std::mutex m_lock;
    std::vector<http::ResponderPtr> m_held;   // /slow.pac never answers
    std::string url(const char *path) const { return "http://127.0.0.1:" + std::to_string(m_server->port()) + path; }

private slots:
    void initTestCase()
    {
        m_server = std::make_unique<http::HttpServer>(http::HttpServer::Options{}, [this](const http::ResponderPtr &s, const http::Request &r) {
            if (r.path == "/proxy.pac")
                return s->send(200, R"(function FindProxyForURL(url, host) {
                    if (host == "via.example") return "PROXY 10.1.2.3:3128";
                    if (host == "socks.example") return "SOCKS 10.1.2.4:1080";
                    return "DIRECT";
                })", {{"Content-Type", "application/x-ns-proxy-autoconfig"}});
            if (r.path == "/slow.pac") {
                std::lock_guard g(m_lock);
                return m_held.push_back(s);
            }
            s->send(404, "nope");
        });
        std::string err;
        QVERIFY2(m_server->start(&err), err.c_str());
    }
    void cleanupTestCase() { m_server.reset(); }

    void localHostsNeverUseAProxy()
    {
        for (const char *h : {"localhost", "localhost.localdomain", "127.0.0.1", "127.4.5.6", "::1"}) QVERIFY2(ProxyRules::isLocal(h), h);
        for (const char *h : {"example.com", "128.0.0.1", "::2", "mylocalhost"}) QVERIFY2(!ProxyRules::isLocal(h), h);
        ProxySettings s;
        s.http = httpProxy("p", 1);
        QCOMPARE(ProxyRules::choose(s, "http://127.0.0.1:8080/x"), ProxyChoice::direct());
        QCOMPARE(ProxyRules::choose(s, "http://[::1]/x"), ProxyChoice::direct());
        QCOMPARE(io::SystemProxy::forUrl("http://localhost:1/"), ProxyChoice::direct());
    }

    void wildcardsAndSubnets()
    {
        QVERIFY(ProxyRules::wildcardMatch("*.local", "printer.LOCAL"));
        QVERIFY(!ProxyRules::wildcardMatch("*.local", "local"));
        QVERIFY(ProxyRules::wildcardMatch("intra?.corp", "intra1.corp"));
        QVERIFY(ProxyRules::wildcardMatch("*", "anything"));
        QVERIFY(!ProxyRules::wildcardMatch("a*b", "acd"));
        QVERIFY(ProxyRules::inSubnet("169.254.3.4", "169.254/16"));
        QVERIFY(!ProxyRules::inSubnet("169.255.3.4", "169.254/16"));
        QVERIFY(ProxyRules::inSubnet("10.9.8.7", "10.0.0.0/8"));
        QVERIFY(ProxyRules::inSubnet("192.168.1.5", "192.168.1.5"));
        QVERIFY(!ProxyRules::inSubnet("192.168.1.6", "192.168.1.5"));
        QVERIFY(ProxyRules::inSubnet("fe80::1", "fe80::/10"));
        QVERIFY(!ProxyRules::inSubnet("10.0.0.1", "fe80::/10"));   // families differ
        for (const char *bad : {"10.0.0.0/33", "10.0.0.0/x", "300.1/8", "", "not-a-net"}) QVERIFY2(!ProxyRules::inSubnet("10.0.0.1", bad), bad);
        QVERIFY(!ProxyRules::inSubnet("host.example", "10.0.0.0/8"));
    }

    void exclusionsFollowQt()
    {
        ProxySettings s;
        s.exceptions = {"*.local", "169.254/16"};
        QVERIFY(ProxyRules::excluded(s, "printer.local"));
        QVERIFY(ProxyRules::excluded(s, "169.254.10.20"));
        QVERIFY(!ProxyRules::excluded(s, "example.com"));
        QVERIFY(!ProxyRules::excluded(s, "intranet"));   // simple names only with the option
        s.excludeSimpleHosts = true;
        QVERIFY(ProxyRules::excluded(s, "intranet"));
        QVERIFY(ProxyRules::excluded(s, ""));   // no host: nothing to proxy
    }

    void eachSchemeGetsItsProxy()
    {
        ProxySettings s;
        s.http = httpProxy("h", 3128);
        s.https = httpProxy("s", 3129);
        QCOMPARE(ProxyRules::choose(s, "http://example.com/"), ProxyChoice::via(httpProxy("h", 3128)));
        QCOMPARE(ProxyRules::choose(s, "https://example.com/"), ProxyChoice::via(httpProxy("s", 3129)));
        s.http.reset();   // http falls back to SOCKS, then to the HTTPS proxy
        QCOMPARE(ProxyRules::choose(s, "http://example.com/"), ProxyChoice::via(httpProxy("s", 3129)));
        s.socks = socks("k", 1080);
        QCOMPARE(ProxyRules::choose(s, "http://example.com/"), ProxyChoice::via(socks("k", 1080)));
        ProxySettings onlyHttp;
        onlyHttp.http = httpProxy("h", 3128);
        QCOMPARE(ProxyRules::choose(onlyHttp, "https://example.com/"), ProxyChoice::direct());   // as Qt on macOS
        QCOMPARE(ProxyRules::choose(ProxySettings{}, "https://example.com/"), ProxyChoice::direct());
    }

    void windowsStrings()
    {
        const ProxySettings all = ProxyRules::fromWindows("proxy.corp:8888", "");
        QCOMPARE(all.http, std::optional(httpProxy("proxy.corp", 8888)));
        QCOMPARE(all.https, std::optional(httpProxy("proxy.corp", 8888)));
        const ProxySettings tagged = ProxyRules::fromWindows("http=a:1;https=b:2 socks=s:3", "<local>;*.corp;10.0.0.0/8");
        QCOMPARE(tagged.http, std::optional(httpProxy("a", 1)));
        QCOMPARE(tagged.https, std::optional(httpProxy("b", 2)));
        QCOMPARE(tagged.socks, std::optional(socks("s", 3)));
        QVERIFY(tagged.excludeSimpleHosts);
        QCOMPARE(tagged.exceptions, (std::vector<std::string>{"*.corp", "10.0.0.0/8"}));
        // no entry tagged for https: Qt hands over the whole list, so the first one
        QCOMPARE(ProxyRules::fromWindows("http=a:1", "").https, std::optional(httpProxy("a", 1)));
        // default ports, explicit schemes, and entries Qt skips
        QCOMPARE(ProxyRules::fromWindows("socks=s", "").socks, std::optional(socks("s", 1080)));
        QCOMPARE(ProxyRules::fromWindows("http=socks5://s:9", "").http, std::optional(socks("s", 9)));
        QCOMPARE(ProxyRules::fromWindows("h", "").http, std::optional(httpProxy("h", 8080)));
        const ProxySettings skipped = ProxyRules::fromWindows("ftp=f:21;http=bad:99999;http=:1;https=ok:443", "");
        QCOMPARE(skipped.https, std::optional(httpProxy("ok", 443)));
        QCOMPARE(skipped.http, std::optional(httpProxy("ok", 443)));
        QCOMPARE(ProxyRules::fromWindows("", ""), ProxySettings{});
    }

#ifdef __APPLE__
    void macDictionaries()
    {
        const auto num = [](int v) { return CFNumberCreate(nullptr, kCFNumberIntType, &v); };
        const auto str = [](const char *s) { return CFStringCreateWithCString(nullptr, s, kCFStringEncodingUTF8); };
        CFMutableDictionaryRef d = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        const auto put = [&](CFStringRef k, CFTypeRef v) { CFDictionarySetValue(d, k, v); CFRelease(v); };
        put(kCFNetworkProxiesHTTPEnable, num(1));
        put(kCFNetworkProxiesHTTPProxy, str("web.corp"));
        put(kCFNetworkProxiesHTTPPort, num(3128));
        put(kCFNetworkProxiesHTTPSEnable, num(0));   // disabled: ignored
        put(kCFNetworkProxiesHTTPSProxy, str("off.corp"));
        put(kCFNetworkProxiesHTTPSPort, num(1));
        put(kCFNetworkProxiesSOCKSEnable, num(1));
        put(kCFNetworkProxiesSOCKSProxy, str("socks.corp"));
        put(kCFNetworkProxiesSOCKSPort, num(1080));
        put(kCFNetworkProxiesExcludeSimpleHostnames, num(1));
        const void *items[] = {str("*.local"), str("169.254/16")};
        put(kCFNetworkProxiesExceptionsList, CFArrayCreate(nullptr, items, 2, &kCFTypeArrayCallBacks));
        CFRelease(items[0]);
        CFRelease(items[1]);
        const ProxySettings s = io::SystemProxy::fromDictionary(d);
        CFRelease(d);
        QCOMPARE(s.http, std::optional(httpProxy("web.corp", 3128)));
        QVERIFY(!s.https);
        QCOMPARE(s.socks, std::optional(socks("socks.corp", 1080)));
        QVERIFY(s.excludeSimpleHosts);
        QCOMPARE(s.exceptions, (std::vector<std::string>{"*.local", "169.254/16"}));
        QVERIFY(s.pacUrl.empty());
        QCOMPARE(ProxyRules::choose(s, "https://example.com/"), ProxyChoice::via(socks("socks.corp", 1080)));
        QCOMPARE(io::SystemProxy::fromDictionary(nullptr), ProxySettings{});
    }

    // This machine's own settings, whatever they are, decide consistently with the rules.
    void macLiveSettings()
    {
        const CFDictionaryRef d = CFNetworkCopySystemProxySettings();
        QVERIFY(d);
        const ProxySettings s = io::SystemProxy::fromDictionary(d);
        CFRelease(d);
        const ProxyChoice live = io::SystemProxy::forUrl("https://example.com/");
        QVERIFY(live.kind != ProxyChoice::Kind::Environment);
        if (s.pacUrl.empty()) QCOMPARE(live, ProxyRules::choose(s, "https://example.com/"));
        if (ProxyRules::excluded(s, "printer.local")) QCOMPARE(io::SystemProxy::forUrl("http://printer.local/"), ProxyChoice::direct());
    }

    void pacScripts()
    {
        const std::string pac = url("/proxy.pac");
        QCOMPARE(io::SystemProxy::runPac(pac, "http://via.example/a", std::chrono::seconds(10)), ProxyChoice::via(httpProxy("10.1.2.3", 3128)));
        QCOMPARE(io::SystemProxy::runPac(pac, "https://socks.example/a", std::chrono::seconds(10)), ProxyChoice::via(socks("10.1.2.4", 1080)));
        QCOMPARE(io::SystemProxy::runPac(pac, "http://other.example/", std::chrono::seconds(10)), ProxyChoice::direct());
        QCOMPARE(io::SystemProxy::runPac(url("/missing.pac"), "http://via.example/", std::chrono::seconds(10)), ProxyChoice::direct());
        QCOMPARE(io::SystemProxy::runPac("not a url", "http://via.example/", std::chrono::seconds(10)), ProxyChoice::direct());
    }

    void aPacThatNeverAnswersTimesOut()
    {
        QElapsedTimer t;
        t.start();
        QCOMPARE(io::SystemProxy::runPac(url("/slow.pac"), "http://via.example/", std::chrono::milliseconds(300)), ProxyChoice::direct());
        QVERIFY2(t.elapsed() < 3000, qPrintable(QString::number(t.elapsed())));
    }
#endif
};

QTEST_GUILESS_MAIN(TstSystemProxy)
#include "tst_system_proxy.moc"
