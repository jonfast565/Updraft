// io::ProxyRules (Qt's rules for system proxy settings), io::SystemProxy (the OS readers: macOS here; the Windows
// strings through the shared parser) and PAC scripts served by libs/httpserver.
#include "updraft/httpserver/HttpServer.h"
#include "updraft/io/SystemProxy.h"

#include "Test.h"
#include <QtCore>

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

} // namespace

class TstSystemProxy : public QObject
{
    std::unique_ptr<http::HttpServer> m_server;
    std::mutex m_lock;
    std::vector<http::ResponderPtr> m_held; // /slow.pac never answers

public:
    void initTestCase()
    {
        m_server = std::make_unique<http::HttpServer>(
            http::HttpServer::Options{},
            [this](const http::ResponderPtr& s, const http::Request& r)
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
                    std::lock_guard g(m_lock);
                    return m_held.push_back(s);
                }

                s->send(404, "nope");
            });
        std::string err;
        REQUIRE_MESSAGE(m_server->start(&err), err.c_str());
    }

    void cleanupTestCase() { m_server.reset(); }

    void exclusionsFollowQt()
    {
        ProxySettings s;
        s.exceptions = { "*.local", "169.254/16" };
        REQUIRE(ProxyRules::excluded(s, "printer.local"));
        REQUIRE(ProxyRules::excluded(s, "169.254.10.20"));
        REQUIRE(!ProxyRules::excluded(s, "example.com"));
        REQUIRE(!ProxyRules::excluded(s, "intranet")); // simple names only with the option
        s.excludeSimpleHosts = true;
        REQUIRE(ProxyRules::excluded(s, "intranet"));
        REQUIRE(ProxyRules::excluded(s, "")); // no host: nothing to proxy
    }

#ifdef __APPLE__

#endif
};

UPDRAFT_CASE(TstSystemProxy, exclusionsFollowQt)
