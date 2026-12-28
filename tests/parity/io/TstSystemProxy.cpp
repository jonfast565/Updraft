// io::ProxyRules (Qt's rules for system proxy settings), io::SystemProxy (the OS readers: macOS here; the Windows
// strings through the shared parser) and PAC scripts served by libs/httpserver.
#include "support/Test.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"
#include "updraft/io/ProxyRules.h"
#include "updraft/io/SystemProxy.h"

#include <QtCore>
#include <mutex>
#ifdef __APPLE__
#include <CFNetwork/CFNetwork.h>
#include <CoreFoundation/CoreFoundation.h>
#endif

using namespace updraft;
using io::ProxyRules;
using io::ProxySettings;

class TstSystemProxy : public QObject
{
    std::unique_ptr<http::HttpServer> m_server;
    std::mutex m_lock;
    std::vector<http::ResponderPtr> m_held; // /slow.pac never answers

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

    void exclusionsFollowQt()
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

#ifdef __APPLE__

#endif
};

UPDRAFT_CASE(TstSystemProxy, exclusionsFollowQt)
